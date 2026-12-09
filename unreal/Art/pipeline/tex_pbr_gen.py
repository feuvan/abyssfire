#!/usr/bin/env python3
"""Abyssfire 3A 2D Painterly & 2K PBR Terrain/VFX Texture Forge (`unreal/Art/pipeline/tex_pbr_gen.py`).

Generates:
1. Seamless 2048x2048 2K PBR Terrain Splat Sets (BC sRGB, N Tangent Normal, ORM AO/Roughness/Metallic, H Height)
   in `unreal/Art/Export/Textures/TerrainPBR/` for all 5 March & Pit surfaces using periodic multi-octave fBM,
   Voronoi fracture/cobble fields, Sobel/Scharr + Poisson/Laplacian frequency-split normal & cavity AO synthesis,
   and ImageMagick dark-fantasy LUT grading.
2. High-res 512x512 painterly dark-fantasy Awakened Hero & Boss portraits in `unreal/Art/Export/Portraits/`.
3. 256x256 3A Combat HUD / Awakening / Elemental Reaction icons in `unreal/Art/Export/Icons/Skills/`.
4. 8x8 GPU VFX flipbook atlases (Pyro, Ice, Lightning) & 512x512 seamless 2D curl-noise field in `unreal/Art/Export/VFX/`.

Updates `unreal/Art/Export/manifest.json` (`terrainPBR`, `ui`, `vfxFlipbooks`).
"""
from __future__ import annotations

import argparse
import math
import sys
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image, ImageDraw, ImageFilter
from scipy import ndimage

HERE = Path(__file__).resolve().parent
if str(HERE.parent) not in sys.path:
    sys.path.insert(0, str(HERE.parent))

from pipeline import (  # noqa: E402
    COLOR_BIBLE,
    EXPORT_DIR,
    MAGICK_BIN,
    load_manifest,
    run_magick,
    save_manifest,
    seed_int,
)

TERRAIN_PBR_DIR = EXPORT_DIR / "Textures" / "TerrainPBR"
PORTRAITS_DIR = EXPORT_DIR / "Portraits"
ICONS_DIR = EXPORT_DIR / "Icons" / "Skills"
W2_UI_ICONS_DIR = EXPORT_DIR / "UI" / "Icons"
W4_UI_PORTRAITS_DIR = EXPORT_DIR / "UI" / "Portraits"
VFX_DIR = EXPORT_DIR / "VFX"


# ---------------------------------------------------------------------------------------------------------------------
# Seamless Periodic Math & Frequency-Split Normal / Cavity AO Synthesis
# ---------------------------------------------------------------------------------------------------------------------
def periodic_fbm(size: int, octaves: list[tuple[int, float]], seed: int) -> np.ndarray:
    """Strictly seamless toroidal multi-octave noise via periodic 2D FFT spectral synthesis.

    Guaranteed mathematically periodic across all 4 borders (edge diff == interior diff to machine precision).
    """
    rng = np.random.default_rng(seed)
    fy = np.fft.fftfreq(size, d=1.0 / size)[:, None]
    fx = np.fft.rfftfreq(size, d=1.0 / size)[None, :]
    r = np.sqrt(fx * fx + fy * fy)

    # Accumulate radial frequency bands matching requested octave center frequencies
    spectrum = np.zeros((size, size // 2 + 1), dtype=np.complex64)
    for freq, amp in octaves:
        sigma = max(1.0, freq * 0.48)
        band = np.exp(-0.5 * ((r - freq) / sigma) ** 2).astype(np.float32)
        band[0, 0] = 0.0
        phase = rng.uniform(0.0, 2.0 * math.pi, size=spectrum.shape).astype(np.float32)
        mag = rng.rayleigh(scale=1.0, size=spectrum.shape).astype(np.float32)
        spectrum += (mag * np.exp(1j * phase)) * (band * amp)

    field = np.fft.irfft2(spectrum, s=(size, size)).astype(np.float32)
    lo, hi = float(np.percentile(field, 0.5)), float(np.percentile(field, 99.5))
    return np.clip((field - lo) / max(hi - lo, 1e-6), 0.0, 1.0)


def _periodic_bilinear_upsample(arr: np.ndarray, size: int) -> np.ndarray:
    """Exact wrap-consistent periodic bilinear upsample (zero border seam discontinuity)."""
    h, w = arr.shape
    ys = (np.arange(size, dtype=np.float32) * (h / float(size))) % h
    xs = (np.arange(size, dtype=np.float32) * (w / float(size))) % w
    y0 = np.floor(ys).astype(np.int32)
    x0 = np.floor(xs).astype(np.int32)
    y1 = (y0 + 1) % h
    x1 = (x0 + 1) % w
    wy = (ys - y0)[:, None]
    wx = (xs - x0)[None, :]
    v00 = arr[y0[:, None], x0[None, :]]
    v01 = arr[y0[:, None], x1[None, :]]
    v10 = arr[y1[:, None], x0[None, :]]
    v11 = arr[y1[:, None], x1[None, :]]
    return (v00 * (1.0 - wx) + v01 * wx) * (1.0 - wy) + (v10 * (1.0 - wx) + v11 * wx) * wy


def periodic_voronoi(size: int, cells: int, jitter: float, seed: int) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Toroidal Voronoi returning (f1_dist, edge_dist = f2 - f1, cell_id_norm) in [0, 1] with exact wrap."""
    rng = np.random.default_rng(seed)
    pts_x = (np.arange(cells)[:, None] + 0.5 + rng.uniform(-jitter, jitter, (cells, cells))) / cells
    pts_y = (np.arange(cells)[None, :] + 0.5 + rng.uniform(-jitter, jitter, (cells, cells))) / cells
    cell_val = rng.uniform(0.0, 1.0, (cells, cells)).astype(np.float32)

    work = min(size, 512)
    ys, xs = np.mgrid[0:work, 0:work].astype(np.float32) / work
    gx = np.floor(xs * cells).astype(np.int32) % cells
    gy = np.floor(ys * cells).astype(np.int32) % cells

    d1 = np.full((work, work), 1e9, dtype=np.float32)
    d2 = np.full((work, work), 1e9, dtype=np.float32)
    cid = np.zeros((work, work), dtype=np.float32)

    for dy in (-1, 0, 1):
        for dx in (-1, 0, 1):
            nx = (gx + dx) % cells
            ny = (gy + dy) % cells
            px = pts_x[nx, ny]
            py = pts_y[nx, ny]
            ddx = xs - px
            ddy = ys - py
            ddx -= np.round(ddx)
            ddy -= np.round(ddy)
            dist = np.sqrt(ddx * ddx + ddy * ddy) * cells
            closer = dist < d1
            d2 = np.where(closer, d1, np.minimum(d2, dist))
            d1 = np.where(closer, dist, d1)
            cid = np.where(closer, cell_val[nx, ny], cid)

    edge = np.clip(d2 - d1, 0.0, 1.0)
    f1 = np.clip(d1, 0.0, 1.0)
    if work != size:
        f1 = _periodic_bilinear_upsample(f1, size)
        edge = _periodic_bilinear_upsample(edge, size)
        cid = _periodic_bilinear_upsample(cid, size)
    return np.clip(f1, 0.0, 1.0), np.clip(edge, 0.0, 1.0), np.clip(cid, 0.0, 1.0)


def frequency_split_normal_and_ao(height: np.ndarray, strength: float = 3.2) -> tuple[np.ndarray, np.ndarray]:
    """Sobel + multi-scale Gaussian/Laplacian frequency-split tangent normal (UE/DirectX Y-down) and cavity AO.

    Convention (Unreal Engine / DirectX tangent space):
      +U (col/axis 1) = +X right  -> nx = -dH/dcol  (corr(R, dH/dcol) < 0)
      +V (row/axis 0) = +Y down   -> ny = -dH/drow  (corr(G, dH/drow) < 0; downward slope tilts normal upward = -Y)
      +Z              = out       -> nz > 0
    """
    h_macro = ndimage.gaussian_filter(height, sigma=6.0, mode="wrap")
    h_meso = ndimage.gaussian_filter(height, sigma=2.0, mode="wrap") - h_macro
    h_micro = height - ndimage.gaussian_filter(height, sigma=2.0, mode="wrap")

    h_grad = h_macro * 1.15 + h_meso * 1.35 + h_micro * 0.95

    # Exact periodic Sobel derivatives (axis 1 = d/dcol, axis 0 = d/drow)
    gx = ndimage.sobel(h_grad, axis=1, mode="wrap") * (strength * 0.25)
    gy = ndimage.sobel(h_grad, axis=0, mode="wrap") * (strength * 0.25)

    nx = -gx
    ny = -gy
    nz = np.ones_like(height)
    inv_len = 1.0 / np.sqrt(nx * nx + ny * ny + nz * nz + 1e-8)
    nx *= inv_len
    ny *= inv_len
    nz *= inv_len

    normal_rgb = np.stack([nx * 0.5 + 0.5, ny * 0.5 + 0.5, nz * 0.5 + 0.5], axis=-1)
    normal_u8 = np.clip(normal_rgb * 255.0 + 0.5, 0, 255).astype(np.uint8)

    local_mean = ndimage.gaussian_filter(height, sigma=14.0, mode="wrap")
    cavity = np.clip((height - local_mean) * 2.4 + 0.82, 0.25, 1.0)
    micro_ao = np.clip(0.88 + h_micro * 0.9, 0.5, 1.0)
    ao = np.clip(cavity * micro_ao * (0.45 + 0.55 * height), 0.18, 1.0)
    return normal_u8, ao.astype(np.float32)


def lut_grade_bc_with_magick(path: Path, saturation: int = 92, contrast: str = "3x50%", tint: str | None = None) -> None:
    """Applies Abyssfire dark-fantasy LUT grading via ImageMagick while preserving tile seams."""
    if not MAGICK_BIN.exists():
        return
    cmd = [
        str(path),
        "-virtual-pixel", "Tile",
        "-modulate", f"100,{saturation},100",
        "-sigmoidal-contrast", contrast,
    ]
    if tint:
        cmd += ["-fill", tint, "-colorize", "6%"]
    cmd += [str(path)]
    run_magick(cmd)


def _mix_rgb(c0: tuple[int, int, int], c1: tuple[int, int, int], t: np.ndarray) -> np.ndarray:
    t3 = np.clip(t, 0.0, 1.0)[..., None]
    a = np.array(c0, dtype=np.float32)
    b = np.array(c1, dtype=np.float32)
    return a * (1.0 - t3) + b * t3


# ---------------------------------------------------------------------------------------------------------------------
# 1. Seamless 2048x2048 2K PBR Terrain Splat Sets (March & Pit)
# ---------------------------------------------------------------------------------------------------------------------
TERRAIN_SPECS: list[dict[str, Any]] = [
    {
        "id": "ScorchedAshEarth",
        "tileIndex": 0,
        "surface": "grass",
        "desc": "Scorched ash-earth with cracked charcoal crust, pale ash drift, and dead ember grit",
    },
    {
        "id": "RuttedMudTrench",
        "tileIndex": 1,
        "surface": "dirt",
        "desc": "Rutted battlefield mud trench with wheel tracks, standing damp slicks, and compacted peat",
    },
    {
        "id": "CathedralFlagstone",
        "tileIndex": 2,
        "surface": "stone",
        "desc": "Cracked dark cathedral flagstones with weathered mortar seams, chipped bevels, and ash dust",
    },
    {
        "id": "BloodTarSeep",
        "tileIndex": 3,
        "surface": "water",
        "desc": "Dark viscous blood-tar seep with glossy obsidian pools, crimson mineral veins, and oily sheen",
    },
    {
        "id": "CharredCampCobble",
        "tileIndex": 5,
        "surface": "camp",
        "desc": "Charred camp cobblestones with soot-blackened crevices, worn granite tops, and ember soot",
    },
    {
        "id": "LabyrinthObsidian",
        "tileIndex": 6,
        "surface": "obsidian",
        "desc": "Cracked dark Labyrinth obsidian basalt slabs with glassy volcanic facets and glowing ember-ash fissure seams",
    },
    {
        "id": "HangingWoodMoss",
        "tileIndex": 7,
        "surface": "moss",
        "desc": "Damp Hanging Wood mossy roots, dark hemlock needles, peat hollows, and moonlit wet slate stones",
    },
]


def synthesize_terrain_surface(spec_id: str, size: int) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    """Returns (bc_u8, n_u8, orm_u8, h_u8) all seamless size x size."""
    s = seed_int("terrain_pbr", spec_id)
    n_macro = periodic_fbm(size, [(4, 0.55), (8, 0.3), (16, 0.15)], s + 1)
    n_meso = periodic_fbm(size, [(16, 0.45), (32, 0.35), (64, 0.20)], s + 2)
    n_micro = periodic_fbm(size, [(64, 0.5), (128, 0.32), (256, 0.18)], s + 3)

    if spec_id == "ScorchedAshEarth":
        # Surface-true scorched ash-earth: wind-drifted ash mounds, baked mud hairline cracks, charred cinders (no cobbles)
        ridge = 1.0 - np.abs(n_meso * 2.0 - 1.0)
        hairline = np.clip((ridge - 0.86) / 0.14, 0.0, 1.0)
        cinders = np.clip((n_micro - 0.72) / 0.28, 0.0, 1.0) ** 1.4
        height = np.clip(0.48 * n_macro + 0.24 * n_meso + 0.20 * n_micro + 0.14 * cinders - 0.22 * hairline, 0.0, 1.0)
        bc = _mix_rgb((40, 36, 33), (82, 78, 68), n_macro)
        ash_drift = np.clip((n_macro * 0.6 + n_meso * 0.4 - 0.52) * 2.4, 0.0, 1.0)
        bc = bc * (1.0 - ash_drift[..., None] * 0.50) + np.array([126, 120, 110], dtype=np.float32) * (ash_drift[..., None] * 0.50)
        bc = bc * (1.0 - hairline[..., None] * 0.45) + np.array([22, 19, 18], dtype=np.float32) * (hairline[..., None] * 0.45)
        fleck = np.clip((n_micro - 0.82) * 5.0, 0.0, 1.0) * (1.0 - ash_drift)
        bc = bc * (1.0 - fleck[..., None] * 0.35) + np.array([112, 42, 32], dtype=np.float32) * (fleck[..., None] * 0.35)
        rough = np.clip(0.84 + 0.10 * (1.0 - n_micro) - 0.06 * cinders, 0.70, 0.96)
        metal = np.full_like(rough, 0.02)
        strength = 5.5

    elif spec_id == "RuttedMudTrench":
        # Deep sculpted wheel/boot mud ruts with crisp ridge/trough normal relief + glossy standing puddles
        y = np.linspace(0, 2.0 * math.pi, size, endpoint=False, dtype=np.float32)[:, None]
        x = np.linspace(0, 2.0 * math.pi, size, endpoint=False, dtype=np.float32)[None, :]
        warp = (n_macro - 0.5) * 1.15 + (n_meso - 0.5) * 0.45
        rut_main = np.abs(np.sin(2.0 * y + 0.35 * np.sin(x) + warp * 1.8)) ** 0.65
        rut_sec = 0.5 + 0.5 * np.cos(6.0 * y - 0.4 * np.cos(2.0 * x) + warp * 2.6)
        clods = np.clip((n_micro - 0.45) * 2.0, 0.0, 1.0)
        height = np.clip(0.46 * rut_main + 0.24 * rut_sec + 0.16 * n_meso + 0.14 * clods, 0.0, 1.0)
        puddle = np.clip((0.30 - height) / 0.10, 0.0, 1.0)
        height = height * (1.0 - puddle * 0.65) + 0.18 * (puddle * 0.65)
        bc = _mix_rgb((44, 35, 29), (80, 68, 55), np.clip(height * 1.15, 0.0, 1.0))
        bc = bc * (1.0 - puddle[..., None] * 0.48) + np.array([26, 23, 22], dtype=np.float32) * (puddle[..., None] * 0.48)
        rough = np.clip(0.76 - 0.60 * puddle + 0.10 * n_micro, 0.14, 0.90)
        metal = np.clip(0.02 + 0.05 * puddle, 0.0, 0.10)
        strength = 7.8

    elif spec_id == "CathedralFlagstone":
        # Staggered ashlar rectangular cathedral flagstones with clean mortar joints (no Voronoi lines cutting bricks!)
        u = np.linspace(0, 1.0, size, endpoint=False, dtype=np.float32)[None, :]
        v = np.linspace(0, 1.0, size, endpoint=False, dtype=np.float32)[:, None]
        rows = 6
        cols = 4
        row_idx = np.floor(v * rows).astype(np.int32)
        u_shift = (u * cols + 0.5 * (row_idx % 2)) % cols
        v_cell = (v * rows) % 1.0
        u_cell = u_shift % 1.0
        # Slight chiseled stone-edge irregularity
        wob = (n_meso - 0.5) * 0.022
        du = np.minimum(u_cell, 1.0 - u_cell) + wob
        dv = np.minimum(v_cell, 1.0 - v_cell) + wob
        edge_d = np.minimum(du * 1.15, dv)
        mortar = np.clip((edge_d - 0.022) / 0.048, 0.0, 1.0)
        bevel = np.clip((edge_d - 0.022) / 0.11, 0.0, 1.0) ** 0.55
        # Deterministic per-flagstone tint/height variation
        slab_id = (row_idx * 17 + np.floor(u_shift).astype(np.int32) * 31) % 23
        slab_var = (slab_id.astype(np.float32) / 22.0)
        # Fine surface stone pockmarks confined inside slabs (never cutting cleanly across bricks)
        pitting = np.clip((n_micro - 0.22) / 0.78, 0.0, 1.0)
        height = mortar * (0.48 + 0.24 * bevel + 0.12 * slab_var + 0.10 * n_meso + 0.06 * pitting)
        height = np.clip(height, 0.0, 1.0)
        bc = _mix_rgb((64, 61, 58), (104, 100, 92), np.clip(0.42 * slab_var + 0.34 * n_macro + 0.24 * n_micro, 0.0, 1.0))
        mortar_col = _mix_rgb((26, 24, 24), (54, 50, 45), n_micro)
        bc = mortar_col * (1.0 - mortar[..., None]) + bc * mortar[..., None]
        rough = np.clip(0.56 + 0.28 * (1.0 - mortar) + 0.12 * n_micro, 0.44, 0.94)
        metal = np.clip(0.05 * mortar, 0.0, 0.08)
        strength = 6.2

    elif spec_id == "BloodTarSeep":
        # Viscous dark blood-tar seep with smooth periodic oily flow ripples and crimson veins
        ripples = 0.5 + 0.5 * np.sin((n_macro * 10.0 + n_meso * 3.5) * math.pi)
        vein_ridge = 1.0 - np.abs(n_meso * 2.0 - 1.0)
        vein = np.clip((vein_ridge - 0.82) / 0.18, 0.0, 1.0) * np.clip((n_macro - 0.32) * 2.2, 0.0, 1.0)
        height = np.clip(0.45 * n_macro + 0.28 * ripples + 0.18 * n_meso + 0.09 * n_micro - 0.16 * vein, 0.0, 1.0)
        bc = _mix_rgb((18, 17, 22), (40, 36, 44), n_macro * 0.7 + ripples * 0.3)
        bc = bc * (1.0 - vein[..., None] * 0.78) + np.array([124, 22, 28], dtype=np.float32) * (vein[..., None] * 0.78)
        rough = np.clip(0.14 + 0.16 * (1.0 - ripples) + 0.08 * n_micro, 0.10, 0.38)
        metal = np.clip(0.06 + 0.08 * vein + 0.05 * ripples, 0.03, 0.20)
        strength = 4.6

    elif spec_id == "CharredCampCobble":
        f1, v_edge, cid = periodic_voronoi(size, 18, 0.38, s + 40)
        cobble = np.clip((v_edge - 0.04) / 0.11, 0.0, 1.0)
        dome = np.clip(1.0 - f1 * 0.85, 0.0, 1.0) ** 0.7
        height = np.clip(cobble * (0.45 + 0.35 * dome + 0.12 * n_meso + 0.08 * n_micro), 0.0, 1.0)
        soot = np.clip((n_macro - 0.48) * 2.2, 0.0, 1.0)
        stone_bc = _mix_rgb((58, 53, 48), (96, 89, 78), cid * 0.6 + n_micro * 0.4)
        stone_bc = stone_bc * (1.0 - soot[..., None] * 0.55) + np.array([28, 25, 24], dtype=np.float32) * (soot[..., None] * 0.55)
        grout_bc = _mix_rgb((26, 23, 21), (50, 44, 38), n_micro)
        bc = grout_bc * (1.0 - cobble[..., None]) + stone_bc * cobble[..., None]
        rough = np.clip(0.64 + 0.24 * (1.0 - cobble) + 0.10 * soot, 0.52, 0.95)
        metal = np.full_like(rough, 0.03)
        strength = 5.8

    elif spec_id == "LabyrinthObsidian":
        # Cracked volcanic obsidian slabs with conchoidal glassy facets & glowing ember-ash seams (toroidal seamless).
        # Shift periodic Voronoi half a cell so slab interiors (not bright fracture seams) cross the x=0/y=0 wrap edge.
        f1, v_edge, cid = periodic_voronoi(size, 10, 0.42, s + 51)
        shift1 = size // 20
        f1 = np.roll(f1, (shift1, shift1), axis=(0, 1))
        v_edge = np.roll(v_edge, (shift1, shift1), axis=(0, 1))
        cid = np.roll(cid, (shift1, shift1), axis=(0, 1))
        _, v_sub, _ = periodic_voronoi(size, 22, 0.40, s + 52)
        shift2 = size // 44
        v_sub = np.roll(v_sub, (shift2, shift2), axis=(0, 1))
        # Main tectonic fissures + fine secondary obsidian fracture hairlines
        crack_main = np.clip((v_edge - 0.022) / 0.075, 0.0, 1.0)
        crack_fine = np.clip((v_sub - 0.014) / 0.042, 0.0, 1.0)
        slab_mask = crack_main * (0.72 + 0.28 * crack_fine)
        # Conchoidal glassy ripples across obsidian faces
        conch = 0.5 + 0.5 * np.sin((n_macro * 7.5 + f1 * 3.8 + n_meso * 2.2) * math.pi)
        bevel = np.clip((v_edge - 0.022) / 0.14, 0.0, 1.0) ** 0.55
        height = np.clip(
            slab_mask * (0.44 + 0.24 * bevel + 0.14 * cid + 0.10 * conch + 0.08 * n_micro)
            + (1.0 - crack_main) * (0.10 + 0.06 * n_micro),
            0.0,
            1.0,
        )
        # Deep purple-charcoal volcanic obsidian plates with subtle violet-slate mineral sheen
        obs_col = _mix_rgb((18, 16, 26), (48, 43, 58), np.clip(0.45 * cid + 0.35 * conch + 0.20 * n_micro, 0.0, 1.0))
        # Subtle chipped obsidian bevel highlight along slab edges
        edge_glint = np.clip((bevel * (1.0 - bevel)) * 4.0, 0.0, 1.0) * crack_main
        obs_col = obs_col + np.array([26, 22, 34], dtype=np.float32) * (edge_glint[..., None] * 0.45)
        # Glowing ash & molten ember seams deep inside the main cracks
        seam_mask = 1.0 - crack_main
        ash_bed = _mix_rgb((42, 36, 36), (92, 82, 74), n_micro)
        hot_vein = np.clip((0.042 - v_edge) / 0.042, 0.0, 1.0) * np.clip((n_macro * 0.7 + n_meso * 0.3 - 0.28) * 2.1, 0.0, 1.0)
        seam_col = ash_bed * (1.0 - hot_vein[..., None] * 0.88) + np.array([232, 92, 26], dtype=np.float32) * (hot_vein[..., None] * 0.88)
        bc = obs_col * (1.0 - seam_mask[..., None]) + seam_col * seam_mask[..., None]
        # Low-roughness glassy obsidian faces (0.20..0.38) vs matte dusty ash seams (0.82..0.95)
        rough = np.clip(0.22 + 0.14 * (1.0 - conch) + 0.62 * seam_mask + 0.08 * n_micro, 0.18, 0.95)
        metal = np.clip(0.10 * crack_main * (0.6 + 0.4 * conch) + 0.02 * seam_mask, 0.02, 0.16)
        strength = 6.6

    elif spec_id == "HangingWoodMoss":
        # Toroidal-FFT seamless Hanging Wood ground: damp mossy roots, dark hemlock needles & moonlit wet slate stones.
        y = np.linspace(0.0, 2.0 * math.pi, size, endpoint=False, dtype=np.float32)[:, None]
        x = np.linspace(0.0, 2.0 * math.pi, size, endpoint=False, dtype=np.float32)[None, :]
        # Gnarled periodic root ridges warped by toroidal fBM
        warp_a = (n_macro - 0.5) * 2.4 + (n_meso - 0.5) * 0.85
        warp_b = (n_meso - 0.5) * 2.0 + (n_macro - 0.5) * 1.15
        root_r1 = 1.0 - np.abs(np.sin(2.0 * x + y + warp_a))
        root_r2 = 1.0 - np.abs(np.cos(x - 2.0 * y + warp_b))
        roots = np.clip((np.maximum(root_r1, root_r2 * 0.92) - 0.72) / 0.28, 0.0, 1.0) ** 1.35
        # Shifted toroidal Voronoi moss-ringed moonlit slate flagstone patches
        f1, v_edge, cid = periodic_voronoi(size, 9, 0.42, s + 71)
        sh = size // 18
        f1 = np.roll(f1, (sh, sh), axis=(0, 1))
        v_edge = np.roll(v_edge, (sh, sh), axis=(0, 1))
        cid = np.roll(cid, (sh, sh), axis=(0, 1))
        stone_island = np.clip((v_edge - 0.05) / 0.14, 0.0, 1.0) * np.clip((cid - 0.58) / 0.18, 0.0, 1.0) * (1.0 - roots * 0.85)
        # Cushion hemlock moss tufts + fine conifer needle litter
        moss = np.clip((n_macro * 0.62 + n_meso * 0.38 - 0.34) * 2.2, 0.0, 1.0) * (1.0 - stone_island * 0.75)
        needles = np.clip((n_micro - 0.42) * 1.9, 0.0, 1.0) * (1.0 - stone_island * 0.8)
        height = np.clip(
            0.26 * n_macro + 0.16 * n_meso + 0.12 * n_micro
            + 0.38 * roots + 0.22 * stone_island + 0.10 * moss - 0.08 * (1.0 - n_macro),
            0.0, 1.0,
        )
        # Damp dark forest peat + hemlock needle floor
        peat_col = _mix_rgb((28, 25, 22), (56, 46, 35), needles * 0.65 + n_meso * 0.35)
        # Rich deep damp woodland moss (cold silver-teal moonlit moss tones)
        moss_col = _mix_rgb((30, 54, 38), (68, 96, 66), n_meso * 0.6 + n_micro * 0.4)
        bc = peat_col * (1.0 - moss[..., None] * 0.82) + moss_col * (moss[..., None] * 0.82)
        # Gnarled weathered hemlock roots (bark ridges + damp silver-brown crest highlights)
        root_col = _mix_rgb((46, 36, 28), (94, 82, 68), np.clip(roots * 0.7 + n_micro * 0.3, 0.0, 1.0))
        bc = bc * (1.0 - roots[..., None] * 0.88) + root_col * (roots[..., None] * 0.88)
        # Wet moonlit slate stones peeking through moss
        stone_col = _mix_rgb((56, 66, 74), (108, 122, 134), np.clip(0.5 * cid + 0.3 * n_micro + 0.2 * (1.0 - f1), 0.0, 1.0))
        bc = bc * (1.0 - stone_island[..., None] * 0.90) + stone_col * (stone_island[..., None] * 0.90)
        # Subtle pale forest fungus / moonlit lichen flecks
        lichen = np.clip((n_micro - 0.86) * 7.0, 0.0, 1.0) * moss
        bc = bc * (1.0 - lichen[..., None] * 0.45) + np.array([154, 166, 152], dtype=np.float32) * (lichen[..., None] * 0.45)
        # Wet slate slicks have lower roughness (0.34..0.52); moss/needles/roots stay rich damp organic (0.72..0.94)
        rough = np.clip(0.84 - 0.42 * stone_island - 0.08 * roots + 0.08 * n_micro, 0.34, 0.95)
        metal = np.clip(0.02 + 0.05 * stone_island, 0.02, 0.09)
        strength = 6.4
    else:
        raise ValueError(f"Unknown terrain PBR spec: {spec_id}")

    normal_u8, ao = frequency_split_normal_and_ao(height, strength=strength)
    bc_u8 = np.clip(bc + 0.5, 0, 255).astype(np.uint8)
    orm_u8 = np.stack(
        [
            np.clip(ao * 255.0 + 0.5, 0, 255),
            np.clip(rough * 255.0 + 0.5, 0, 255),
            np.clip(metal * 255.0 + 0.5, 0, 255),
        ],
        axis=-1,
    ).astype(np.uint8)
    h_u8 = np.clip(height * 255.0 + 0.5, 0, 255).astype(np.uint8)
    return bc_u8, normal_u8, orm_u8, h_u8


def generate_terrain_pbr(size: int = 2048, only_ids: set[str] | None = None,
                         existing: dict[str, Any] | None = None) -> dict[str, Any]:
    TERRAIN_PBR_DIR.mkdir(parents=True, exist_ok=True)
    meta: dict[str, Any] = {
        "size": size,
        "surfaces": dict((existing or {}).get("surfaces") or {}) if only_ids else {},
    }
    for spec in TERRAIN_SPECS:
        sid = spec["id"]
        if only_ids and sid not in only_ids:
            continue
        print(f"[tex_pbr_gen] Synthesizing {size}x{size} seamless PBR terrain: {sid}...")
        bc_u8, n_u8, orm_u8, h_u8 = synthesize_terrain_surface(sid, size)
        prefix = f"T_AF_TerrainPBR_{sid}"
        paths_out = {
            "bc": TERRAIN_PBR_DIR / f"{prefix}_BC.png",
            "n": TERRAIN_PBR_DIR / f"{prefix}_N.png",
            "orm": TERRAIN_PBR_DIR / f"{prefix}_ORM.png",
            "h": TERRAIN_PBR_DIR / f"{prefix}_H.png",
        }
        Image.fromarray(bc_u8, mode="RGB").save(paths_out["bc"], optimize=True)
        lut_grade_bc_with_magick(paths_out["bc"], saturation=92, contrast="3x48%")
        Image.fromarray(n_u8, mode="RGB").save(paths_out["n"], optimize=True)
        Image.fromarray(orm_u8, mode="RGB").save(paths_out["orm"], optimize=True)
        Image.fromarray(h_u8, mode="L").save(paths_out["h"], optimize=True)

        # Verify seamlessness on height & normal edges
        edge_diff = float(np.mean(np.abs(n_u8[0].astype(np.float32) - n_u8[-1].astype(np.float32))))
        meta["surfaces"][sid] = {
            "tileIndex": spec["tileIndex"],
            "surface": spec["surface"],
            "description": spec["desc"],
            "size": size,
            "seamEdgeDelta": round(edge_diff, 3),
            "bc": {"name": f"{prefix}_BC", "file": f"Textures/TerrainPBR/{prefix}_BC.png", "srgb": True},
            "n": {"name": f"{prefix}_N", "file": f"Textures/TerrainPBR/{prefix}_N.png", "srgb": False},
            "orm": {"name": f"{prefix}_ORM", "file": f"Textures/TerrainPBR/{prefix}_ORM.png", "srgb": False},
            "h": {"name": f"{prefix}_H", "file": f"Textures/TerrainPBR/{prefix}_H.png", "srgb": False},
        }
    return meta


# ---------------------------------------------------------------------------------------------------------------------
# 2. Painterly Dark-Fantasy Portraits (512x512) & 3A Combat HUD / Awakening / Reaction Icons (256x256)
# ---------------------------------------------------------------------------------------------------------------------
def _draw_ornate_frame(img: Image.Image, accent: tuple[int, int, int], border: int = 12) -> Image.Image:
    w, h = img.size
    draw = ImageDraw.Draw(img, "RGBA")
    # Dark obsidian outer bevel
    draw.rectangle([0, 0, w - 1, h - 1], outline=(18, 14, 24, 255), width=max(3, border // 3))
    # Tarnished dark-gold inner trim
    gold = COLOR_BIBLE["gold_tarnished"]
    draw.rectangle([border // 2, border // 2, w - 1 - border // 2, h - 1 - border // 2], outline=(*gold, 235), width=3)
    draw.rectangle([border, border, w - 1 - border, h - 1 - border], outline=(*accent, 190), width=2)
    # Corner rivets / gothic filigree diamonds
    c = border + 4
    for cx, cy in ((c, c), (w - 1 - c, c), (c, h - 1 - c), (w - 1 - c, h - 1 - c)):
        pts = [(cx, cy - 7), (cx + 7, cy), (cx, cy + 7), (cx - 7, cy)]
        draw.polygon(pts, fill=(*COLOR_BIBLE["gold_bright"], 240), outline=(20, 16, 26, 255))
    return img


def _painterly_backdrop(size: int, bg_top: tuple[int, int, int], bg_bot: tuple[int, int, int], glow: tuple[int, int, int], seed: int) -> Image.Image:
    ys, xs = np.mgrid[0:size, 0:size].astype(np.float32) / float(size)
    cx, cy = 0.5, 0.45
    rad = np.sqrt((xs - cx) ** 2 + (ys - cy) ** 2)
    grad = np.clip(ys, 0.0, 1.0)[..., None]
    base = np.array(bg_top, dtype=np.float32) * (1.0 - grad) + np.array(bg_bot, dtype=np.float32) * grad
    # Painterly oil cloud texture
    tex = periodic_fbm(size, [(4, 0.5), (8, 0.3), (16, 0.2)], seed)
    base *= (0.78 + 0.42 * tex)[..., None]
    # Radial aura behind subject
    aura = np.exp(-((rad / 0.38) ** 2))[..., None]
    base += np.array(glow, dtype=np.float32) * (aura * 0.65)
    # Vignette
    vig = np.clip(1.0 - (rad * 1.15) ** 2.2, 0.18, 1.0)[..., None]
    base *= vig
    return Image.fromarray(np.clip(base, 0, 255).astype(np.uint8), mode="RGB").convert("RGBA")


def _generate_awakened_portrait(
    base_portrait: Path | None,
    out_path: Path,
    aura_rgb: tuple[int, int, int],
    rim_rgb: tuple[int, int, int],
    seed: int,
) -> None:
    size = 512
    canvas = _painterly_backdrop(size, (22, 16, 28), (12, 10, 16), aura_rgb, seed)
    if base_portrait and base_portrait.is_file():
        src = Image.open(base_portrait).convert("RGBA").resize((size, size), Image.LANCZOS)
        # Create glowing rim silhouette behind character
        alpha = src.split()[3]
        glow_mask = alpha.filter(ImageFilter.GaussianBlur(radius=14))
        glow_layer = Image.new("RGBA", (size, size), (*aura_rgb, 0))
        glow_layer.putalpha(glow_mask)
        canvas = Image.alpha_composite(canvas, glow_layer)
        # Dramatic rim tint on upper silhouette edge
        rim_layer = Image.new("RGBA", (size, size), (*rim_rgb, 0))
        rim_alpha = np.asarray(alpha, dtype=np.float32) / 255.0
        eroded = np.asarray(alpha.filter(ImageFilter.MinFilter(9)), dtype=np.float32) / 255.0
        edge = np.clip((rim_alpha - eroded) * 1.8, 0.0, 1.0)
        rim_layer.putalpha(Image.fromarray((edge * 220).astype(np.uint8)))
        canvas = Image.alpha_composite(canvas, src)
        canvas = Image.alpha_composite(canvas, rim_layer)
    # Rising ember/arcane motes
    rng = np.random.default_rng(seed + 77)
    draw = ImageDraw.Draw(canvas, "RGBA")
    for _ in range(38):
        px = int(rng.uniform(28, size - 28))
        py = int(rng.uniform(28, size - 28))
        r = int(rng.uniform(2, 6))
        a = int(rng.uniform(110, 235))
        draw.ellipse([px - r, py - r, px + r, py + r], fill=(*rim_rgb, a))
    canvas = _draw_ornate_frame(canvas, aura_rgb, border=14)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    canvas.save(out_path, optimize=True)
    if MAGICK_BIN.exists():
        # Subtle oil-paint brush cohesion + Abyssfire dark-fantasy LUT contrast
        run_magick([
            str(out_path),
            "-paint", "1",
            "-sigmoidal-contrast", "3x50%",
            "-modulate", "102,108,100",
            str(out_path),
        ])


def _draw_combat_icon(name: str, out_path: Path) -> None:
    """Renders a 256x256 dark-fantasy painterly 3A combat HUD / Awakening / Reaction icon."""
    size = 256
    s = seed_int("icon3a", name)
    palettes = {
        "T_UI_Icon_Parry": ((32, 26, 40), (14, 12, 20), (255, 206, 112), (255, 240, 188)),
        "T_UI_Icon_Riposte": ((44, 18, 22), (16, 10, 14), (232, 76, 56), (255, 212, 132)),
        "T_UI_Icon_HeavyCharge": ((46, 24, 16), (16, 11, 12), (255, 138, 42), (255, 220, 138)),
        "T_UI_Icon_Execution": ((54, 12, 18), (16, 8, 12), (210, 34, 42), (255, 186, 122)),
        "T_UI_Icon_WeaponSwap": ((28, 30, 42), (14, 14, 22), (186, 162, 108), (226, 214, 178)),
        "T_UI_Icon_PoiseBreak": ((48, 34, 14), (18, 13, 10), (242, 186, 62), (255, 236, 164)),
        "T_UI_Icon_Awaken_Warrior": ((62, 22, 14), (20, 10, 12), (255, 118, 32), (255, 224, 136)),
        "T_UI_Icon_Awaken_Mage": ((24, 20, 56), (12, 10, 26), (138, 114, 245), (206, 224, 255)),
        "T_UI_Icon_Awaken_Rogue": ((34, 14, 46), (14, 8, 20), (176, 68, 212), (238, 168, 255)),
        "T_UI_Icon_Reaction_Shatter": ((16, 36, 54), (10, 16, 26), (112, 206, 248), (226, 248, 255)),
        "T_UI_Icon_Reaction_Detonate": ((62, 20, 14), (20, 10, 10), (255, 96, 34), (255, 222, 118)),
        "T_UI_Icon_Reaction_Overload": ((34, 22, 58), (12, 10, 24), (172, 134, 255), (242, 248, 255)),
    }
    bg_t, bg_b, glow, hi = palettes[name]
    img = _painterly_backdrop(size, bg_t, bg_b, glow, s)
    draw = ImageDraw.Draw(img, "RGBA")
    steel = (178, 188, 206, 255)
    steel_dark = (68, 74, 92, 255)
    ink = (18, 12, 24, 255)
    gold = (*COLOR_BIBLE["gold_bright"], 255)
    accent = (*glow, 245)
    hot = (*hi, 255)

    cx, cy = size // 2, size // 2
    if name == "T_UI_Icon_Parry":
        # Crossed steel blade deflecting a golden shockwave ring
        draw.ellipse([cx - 76, cy - 76, cx + 76, cy + 76], outline=(*hi, 200), width=6)
        draw.polygon([(58, 196), (76, 210), (198, 72), (186, 54)], fill=steel, outline=ink)
        draw.polygon([(62, 72), (78, 56), (196, 184), (180, 200)], fill=steel_dark, outline=ink)
        # Starburst spark at clash point
        for ang in range(0, 360, 45):
            r1 = 54 if ang % 90 == 0 else 32
            x2 = cx + int(math.cos(math.radians(ang)) * r1)
            y2 = cy + int(math.sin(math.radians(ang)) * r1)
            draw.line([cx, cy, x2, y2], fill=hot, width=6 if ang % 90 == 0 else 3)
        draw.ellipse([cx - 16, cy - 16, cx + 16, cy + 16], fill=hot, outline=accent, width=3)

    elif name == "T_UI_Icon_Riposte":
        # Piercing crimson-gold thrusting sword with speed lines
        for dy in (-32, -14, 14, 32):
            draw.line([36, cy + dy + 28, 118, cy + dy - 22], fill=(*glow, 180), width=4)
        draw.polygon([(46, 204), (94, 156), (108, 170), (60, 218)], fill=gold, outline=ink)
        draw.polygon([(88, 142), (118, 172), (214, 48)], fill=steel, outline=ink)
        draw.line([104, 154, 208, 54], fill=hot, width=5)

    elif name == "T_UI_Icon_HeavyCharge":
        # Massive downward cleaving greatsword with ember arc
        draw.arc([34, 34, 222, 222], start=210, end=30, fill=accent, width=14)
        draw.arc([46, 46, 210, 210], start=220, end=20, fill=hot, width=5)
        draw.polygon([(112, 42), (144, 42), (138, 178), (118, 178)], fill=steel, outline=ink)
        draw.rectangle([82, 166, 174, 184], fill=gold, outline=ink, width=3)
        draw.rectangle([120, 184, 136, 216], fill=steel_dark, outline=ink, width=2)

    elif name == "T_UI_Icon_Execution":
        # Crimson skull cracked by a vertical golden-red execution blade
        draw.ellipse([76, 56, 180, 162], fill=(214, 204, 192, 255), outline=ink, width=5)
        draw.rectangle([98, 144, 158, 188], fill=(196, 186, 174, 255), outline=ink, width=4)
        draw.ellipse([92, 98, 118, 124], fill=ink)
        draw.ellipse([138, 98, 164, 124], fill=ink)
        draw.ellipse([100, 106, 112, 118], fill=accent)
        draw.ellipse([144, 106, 156, 118], fill=accent)
        draw.polygon([(122, 28), (134, 28), (140, 228), (116, 228)], fill=accent, outline=ink)
        draw.line([128, 36, 128, 222], fill=hot, width=4)

    elif name == "T_UI_Icon_WeaponSwap":
        # Circular dual arrows around crossed sword & dagger/staff
        draw.arc([44, 44, 212, 212], start=20, end=160, fill=gold, width=9)
        draw.arc([44, 44, 212, 212], start=200, end=340, fill=steel, width=9)
        draw.polygon([(204, 116), (222, 136), (192, 138)], fill=gold)
        draw.polygon([(52, 140), (34, 120), (64, 118)], fill=steel)
        draw.polygon([(82, 174), (174, 82), (184, 92), (92, 184)], fill=steel, outline=ink)
        draw.polygon([(82, 92), (92, 82), (184, 174), (174, 184)], fill=gold, outline=ink)

    elif name == "T_UI_Icon_PoiseBreak":
        # Shattering golden heater shield
        draw.polygon([(66, 54), (122, 46), (114, 198), (74, 156)], fill=gold, outline=ink)
        draw.polygon([(136, 48), (192, 58), (182, 158), (140, 202)], fill=gold, outline=ink)
        draw.line([126, 40, 116, 114, 140, 132, 124, 212], fill=hot, width=7)

    elif name == "T_UI_Icon_Awaken_Warrior":
        # Avatar of Ember: flaming great-helm silhouette & burning crown
        draw.polygon([(128, 34), (168, 92), (198, 66), (184, 156), (128, 218), (72, 156), (58, 66), (88, 92)], fill=accent, outline=ink)
        draw.polygon([(86, 86), (170, 86), (162, 186), (128, 206), (94, 186)], fill=steel_dark, outline=ink)
        draw.rectangle([98, 120, 158, 136], fill=hot)
        draw.rectangle([120, 128, 136, 178], fill=hot)

    elif name == "T_UI_Icon_Awaken_Mage":
        # Astral Archon: glowing multi-ringed arcane star & crowned eye
        draw.ellipse([54, 54, 202, 202], outline=accent, width=7)
        draw.ellipse([76, 76, 180, 180], outline=hot, width=4)
        for ang in range(0, 360, 45):
            r = 88 if ang % 90 == 0 else 58
            x2 = cx + int(math.cos(math.radians(ang)) * r)
            y2 = cy + int(math.sin(math.radians(ang)) * r)
            draw.line([cx, cy, x2, y2], fill=hot, width=7 if ang % 90 == 0 else 4)
        draw.ellipse([cx - 28, cy - 28, cx + 28, cy + 28], fill=hot, outline=accent, width=4)

    elif name == "T_UI_Icon_Awaken_Rogue":
        # Phantom Reaper: twin crescent shadow blades & glowing spectral eyes
        draw.arc([38, 42, 168, 214], start=110, end=270, fill=accent, width=18)
        draw.arc([88, 42, 218, 214], start=270, end=70, fill=accent, width=18)
        draw.polygon([(94, 108), (120, 122), (96, 128)], fill=hot)
        draw.polygon([(162, 108), (136, 122), (160, 128)], fill=hot)

    elif name == "T_UI_Icon_Reaction_Shatter":
        # Fractured crystalline frost diamond exploding outward
        shards = [
            [(128, 34), (154, 96), (124, 114), (102, 88)],
            [(168, 92), (218, 126), (164, 162), (144, 126)],
            [(88, 94), (112, 128), (90, 166), (38, 128)],
            [(128, 140), (156, 168), (128, 222), (100, 168)],
        ]
        for sh in shards:
            draw.polygon(sh, fill=accent, outline=hot)
        draw.ellipse([cx - 14, cy - 14, cx + 14, cy + 14], fill=hot)

    elif name == "T_UI_Icon_Reaction_Detonate":
        # Thermobaric crimson-ember blast wave
        draw.ellipse([42, 42, 214, 214], fill=(*glow, 90), outline=accent, width=8)
        pts = []
        for i in range(16):
            ang = math.radians(i * 22.5)
            r = 86 if i % 2 == 0 else 44
            pts.append((cx + int(math.cos(ang) * r), cy + int(math.sin(ang) * r)))
        draw.polygon(pts, fill=accent, outline=ink)
        pts_in = []
        for i in range(16):
            ang = math.radians(i * 22.5 + 11.25)
            r = 48 if i % 2 == 0 else 22
            pts_in.append((cx + int(math.cos(ang) * r), cy + int(math.sin(ang) * r)))
        draw.polygon(pts_in, fill=hot)

    elif name == "T_UI_Icon_Reaction_Overload":
        # Branching violet-white lightning bolt inside shock ring
        draw.ellipse([48, 48, 208, 208], outline=(*glow, 180), width=6)
        bolt = [(148, 34), (90, 126), (132, 126), (104, 222), (176, 112), (134, 112)]
        draw.polygon(bolt, fill=hot, outline=accent)

    img = _draw_ornate_frame(img, glow, border=10)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    img.save(out_path, optimize=True)
    if MAGICK_BIN.exists():
        run_magick([str(out_path), "-sigmoidal-contrast", "3x50%", "-modulate", "102,106,100", str(out_path)])


def generate_portraits_and_icons() -> dict[str, Any]:
    PORTRAITS_DIR.mkdir(parents=True, exist_ok=True)
    ICONS_DIR.mkdir(parents=True, exist_ok=True)
    ui_entries: dict[str, Any] = {}

    portrait_specs = [
        ("T_UI_Portrait_Hero_Warrior_Awakened", PORTRAITS_DIR / "T_UI_Portrait_Hero_Warrior.png", (255, 118, 32), (255, 220, 124)),
        ("T_UI_Portrait_Hero_Mage_Awakened", PORTRAITS_DIR / "T_UI_Portrait_Hero_Mage.png", (134, 108, 245), (206, 228, 255)),
        ("T_UI_Portrait_Hero_Rogue_Awakened", PORTRAITS_DIR / "T_UI_Portrait_Hero_Rogue.png", (168, 62, 214), (236, 172, 255)),
        ("T_UI_Portrait_Valdras_Awakened", PORTRAITS_DIR / "T_UI_Portrait_Valdras.png", (196, 36, 42), (255, 164, 96)),
    ]
    for pname, src, aura, rim in portrait_specs:
        out = PORTRAITS_DIR / f"{pname}.png"
        print(f"[tex_pbr_gen] Generating 512x512 painterly portrait: {pname}")
        _generate_awakened_portrait(src, out, aura, rim, seed_int("portrait3a", pname))
        ui_entries[pname] = {
            "alpha": "straight",
            "artId": pname.lower(),
            "file": f"Portraits/{pname}.png",
            "import": {"compression": "UserInterface2D", "group": "UI", "mipGen": "SimpleAverage", "mips": True},
            "kind": "portrait",
            "px": 512,
            "srgb": True,
        }

    icon_names = [
        "T_UI_Icon_Parry",
        "T_UI_Icon_Riposte",
        "T_UI_Icon_HeavyCharge",
        "T_UI_Icon_Execution",
        "T_UI_Icon_WeaponSwap",
        "T_UI_Icon_PoiseBreak",
        "T_UI_Icon_Awaken_Warrior",
        "T_UI_Icon_Awaken_Mage",
        "T_UI_Icon_Awaken_Rogue",
        "T_UI_Icon_Reaction_Shatter",
        "T_UI_Icon_Reaction_Detonate",
        "T_UI_Icon_Reaction_Overload",
    ]
    for iname in icon_names:
        out = ICONS_DIR / f"{iname}.png"
        print(f"[tex_pbr_gen] Generating 256x256 3A combat icon: {iname}")
        _draw_combat_icon(iname, out)
        ui_entries[iname] = {
            "alpha": "straight",
            "artId": iname.lower(),
            "file": f"Icons/Skills/{iname}.png",
            "import": {"compression": "UserInterface2D", "group": "UI", "mipGen": "SimpleAverage", "mips": True},
            "kind": "skill",
            "px": 256,
            "srgb": True,
        }
    return ui_entries


# ---------------------------------------------------------------------------------------------------------------------
# 2B. Wave 2 — 21 Painterly 256x256 Dark-Fantasy Boon (15) & Boss Unique (6) Icons (`Art/Export/UI/Icons/`)
# ---------------------------------------------------------------------------------------------------------------------
W2_BOON_ICONS: tuple[tuple[str, str], ...] = (
    ("icon_boon_ember_parry_nova", "ember"),
    ("icon_boon_ember_heavy_quake", "ember"),
    ("icon_boon_ember_exec_frenzy", "ember"),
    ("icon_boon_ember_awaken_surge", "ember"),
    ("icon_boon_ember_tar_alchemist", "ember"),
    ("icon_boon_frost_dodge_shatter", "frost"),
    ("icon_boon_frost_combo_chill", "frost"),
    ("icon_boon_frost_parry_lance", "frost"),
    ("icon_boon_frost_shatter_echo", "frost"),
    ("icon_boon_frost_ranged_barrage", "frost"),
    ("icon_boon_breach_swap_strike", "breach"),
    ("icon_boon_breach_poison_roll", "breach"),
    ("icon_boon_breach_wallslam_reaper", "breach"),
    ("icon_boon_breach_chain_lightning", "breach"),
    ("icon_boon_breach_cursed_greed", "breach"),
)

W2_UNIQUE_ICONS: tuple[str, ...] = (
    "icon_unique_valdras_emberbrand",
    "icon_unique_valdras_oathshield",
    "icon_unique_corpseherd_bell",
    "icon_unique_pitwarden_spade",
    "icon_unique_warden_abyssbow",
    "icon_unique_warden_ashring",
)


def _draw_starburst(draw: ImageDraw.ImageDraw, cx: int, cy: int, n_pts: int, r_out: int, r_in: int,
                    fill: tuple[int, int, int, int], outline: tuple[int, int, int, int] | None = None,
                    phase_deg: float = 0.0) -> None:
    pts = []
    for i in range(n_pts * 2):
        ang = math.radians(phase_deg + i * (180.0 / n_pts))
        r = r_out if i % 2 == 0 else r_in
        pts.append((cx + int(math.cos(ang) * r), cy + int(math.sin(ang) * r)))
    draw.polygon(pts, fill=fill, outline=outline)


def _draw_w2_icon(name: str, patron: str, out_path: Path) -> None:
    """Renders a 256x256 dark-fantasy painterly Wave 2 Boon or Bespoke Boss Unique icon."""
    size = 256
    s = seed_int("w2_icon", name)
    patron_palettes = {
        "ember": ((58, 20, 14), (18, 9, 10), (255, 114, 34), (255, 224, 134)),
        "frost": ((14, 34, 56), (9, 14, 26), (98, 204, 248), (228, 248, 255)),
        "breach": ((40, 14, 58), (13, 8, 22), (174, 72, 248), (240, 194, 255)),
        "unique_fire": ((54, 18, 16), (16, 10, 12), (242, 136, 44), (255, 232, 152)),
        "unique_violet": ((36, 16, 52), (12, 9, 20), (168, 82, 244), (236, 202, 255)),
        "unique_gold": ((48, 32, 14), (16, 12, 10), (236, 178, 62), (255, 240, 178)),
    }
    if name in ("icon_unique_valdras_emberbrand", "icon_unique_valdras_oathshield", "icon_unique_pitwarden_spade"):
        p_key = "unique_fire"
    elif name in ("icon_unique_corpseherd_bell", "icon_unique_warden_abyssbow"):
        p_key = "unique_violet"
    elif name == "icon_unique_warden_ashring":
        p_key = "unique_gold"
    else:
        p_key = patron

    bg_t, bg_b, glow, hi = patron_palettes[p_key]
    img = _painterly_backdrop(size, bg_t, bg_b, glow, s)
    draw = ImageDraw.Draw(img, "RGBA")
    cx, cy = size // 2, size // 2
    ink = (18, 12, 24, 255)
    steel = (176, 188, 208, 255)
    steel_dark = (64, 70, 88, 255)
    gold = (*COLOR_BIBLE["gold_bright"], 255)
    gold_dark = (*COLOR_BIBLE["gold_tarnished"], 255)
    accent = (*glow, 248)
    hot = (*hi, 255)

    # Subtle rising atmospheric motes
    rng = np.random.default_rng(s + 91)
    for _ in range(18):
        px = int(rng.uniform(26, size - 26))
        py = int(rng.uniform(26, size - 26))
        r = int(rng.uniform(2, 5))
        draw.ellipse([px - r, py - r, px + r, py + r], fill=(*hi, int(rng.uniform(80, 190))))

    # --- 5 EMBER PATRON BOONS ---
    if name == "icon_boon_ember_parry_nova":
        _draw_starburst(draw, cx, cy, 12, 92, 50, (*glow, 175), ink)
        draw.ellipse([cx - 64, cy - 64, cx + 64, cy + 64], outline=hot, width=6)
        draw.polygon([(62, 194), (78, 208), (194, 68), (180, 52)], fill=steel, outline=ink)
        draw.polygon([(98, 148), (158, 148), (148, 166), (108, 166)], fill=gold, outline=ink)
        _draw_starburst(draw, cx, cy, 8, 36, 14, hot, accent)

    elif name == "icon_boon_ember_heavy_quake":
        # Massive downward blade splitting obsidian earth with glowing lava cracks
        draw.polygon([(26, 186), (98, 166), (128, 208), (160, 164), (230, 186), (222, 224), (34, 224)], fill=(44, 38, 42, 255), outline=ink)
        draw.line([128, 172, 68, 218], fill=accent, width=7)
        draw.line([128, 172, 188, 218], fill=accent, width=7)
        draw.line([128, 166, 128, 224], fill=hot, width=5)
        draw.polygon([(108, 34), (148, 34), (138, 164), (128, 182), (118, 164)], fill=steel, outline=ink)
        draw.rectangle([88, 72, 168, 90], fill=gold, outline=ink, width=3)
        draw.arc([42, 42, 214, 198], start=200, end=340, fill=accent, width=8)

    elif name == "icon_boon_ember_exec_frenzy":
        # Twin crimson-ember crescent slashes through a flaming fury sigil
        draw.arc([34, 34, 222, 222], start=195, end=355, fill=accent, width=18)
        draw.arc([46, 52, 210, 208], start=15, end=175, fill=(214, 38, 44, 245), width=16)
        draw.polygon([(52, 188), (128, 96), (206, 62), (142, 148)], fill=hot, outline=ink)
        draw.polygon([(66, 70), (140, 118), (198, 192), (112, 154)], fill=steel, outline=ink)
        draw.ellipse([cx - 20, cy - 20, cx + 20, cy + 20], fill=hot, outline=accent, width=4)

    elif name == "icon_boon_ember_awaken_surge":
        # Rising golden-ember pillar behind a crowned flaming helm
        draw.rectangle([94, 24, 162, 232], fill=(*glow, 95))
        draw.rectangle([110, 24, 146, 232], fill=(*hi, 125))
        draw.polygon([(74, 108), (102, 52), (128, 86), (154, 52), (182, 108), (170, 186), (128, 216), (86, 186)], fill=gold, outline=ink)
        draw.polygon([(92, 114), (164, 114), (156, 178), (128, 198), (100, 178)], fill=steel_dark, outline=ink)
        draw.rectangle([104, 134, 152, 148], fill=hot)
        draw.rectangle([122, 142, 134, 180], fill=hot)

    elif name == "icon_boon_ember_tar_alchemist":
        # Black-tar alchemical flask brimming with volatile molten embers
        draw.polygon([(108, 42), (148, 42), (142, 86), (114, 86)], fill=gold, outline=ink)
        draw.ellipse([66, 86, 190, 212], fill=(28, 22, 32, 255), outline=gold, width=5)
        draw.pieslice([74, 96, 182, 204], start=10, end=170, fill=accent)
        draw.ellipse([90, 136, 166, 192], fill=hot)
        for bx, by, br in ((114, 62, 10), (142, 54, 8), (168, 76, 11), (86, 78, 9)):
            draw.ellipse([bx - br, by - br, bx + br, by + br], fill=accent, outline=hot, width=2)

    # --- 5 FROST PATRON BOONS ---
    elif name == "icon_boon_frost_dodge_shatter":
        # Spectral velocity streaks shattering a glacial crystal prism
        for dy in (-44, -18, 12, 38):
            draw.line([34, cy + dy + 22, 118, cy + dy - 10], fill=(*hi, 205), width=6)
        draw.polygon([(148, 36), (192, 102), (160, 154), (114, 96)], fill=accent, outline=hot)
        draw.polygon([(186, 116), (222, 154), (176, 212), (146, 164)], fill=hot, outline=ink)
        draw.polygon([(106, 144), (146, 168), (118, 218), (82, 182)], fill=accent, outline=hot)

    elif name == "icon_boon_frost_combo_chill":
        # Triple cascading frost slash arcs converging into a 6-point snowflake star
        for off, w in ((38, 12), (56, 10), (74, 8)):
            draw.arc([off, off, size - off, size - off], start=210, end=35, fill=accent if w > 8 else hot, width=w)
        for ang in range(0, 360, 60):
            x2 = cx + int(math.cos(math.radians(ang)) * 58)
            y2 = cy + int(math.sin(math.radians(ang)) * 58)
            draw.line([cx, cy, x2, y2], fill=hot, width=6)
        draw.ellipse([cx - 18, cy - 18, cx + 18, cy + 18], fill=hot, outline=accent, width=4)

    elif name == "icon_boon_frost_parry_lance":
        # Deflecting frost buckler launching a gleaming ice spear diagonally
        draw.arc([44, 72, 154, 214], start=95, end=275, fill=steel, width=14)
        draw.arc([54, 82, 144, 204], start=105, end=265, fill=accent, width=6)
        draw.polygon([(64, 192), (154, 90), (218, 42), (170, 112), (82, 206)], fill=accent, outline=ink)
        draw.line([76, 192, 212, 48], fill=hot, width=6)

    elif name == "icon_boon_frost_shatter_echo":
        # Twin concentric glacial shockwave rings radiating crystal shards
        draw.ellipse([36, 36, 220, 220], outline=(*glow, 175), width=7)
        draw.ellipse([66, 66, 190, 190], outline=hot, width=6)
        for ang in range(0, 360, 45):
            a = math.radians(ang)
            p1 = (cx + int(math.cos(a) * 44), cy + int(math.sin(a) * 44))
            p2 = (cx + int(math.cos(a + 0.14) * 86), cy + int(math.sin(a + 0.14) * 86))
            p3 = (cx + int(math.cos(a - 0.14) * 86), cy + int(math.sin(a - 0.14) * 86))
            draw.polygon([p1, p2, p3], fill=accent if ang % 90 else hot, outline=ink)
        draw.ellipse([cx - 22, cy - 22, cx + 22, cy + 22], fill=hot, outline=accent, width=4)

    elif name == "icon_boon_frost_ranged_barrage":
        # Fan of 3 frost-tipped arrows streaking diagonally with icy wakes
        for ox, oy in ((-34, -22), (0, 0), (34, 22)):
            x0, y0 = 56 + ox, 192 + oy
            x1, y1 = 186 + ox, 62 + oy
            draw.line([x0, y0, x1, y1], fill=steel, width=6)
            draw.line([x0 + 8, y0 - 8, x1 - 6, y1 + 6], fill=hot, width=3)
            draw.polygon([(x1 + 14, y1 - 14), (x1 - 16, y1 - 4), (x1 + 4, y1 + 16)], fill=accent, outline=hot)

    # --- 5 BREACH PATRON BOONS ---
    elif name == "icon_boon_breach_swap_strike":
        # Twin crossed rift blades slicing open a circular violet portal
        draw.ellipse([48, 48, 208, 208], fill=(48, 16, 78, 160), outline=accent, width=9)
        draw.arc([62, 62, 194, 194], start=20, end=160, fill=hot, width=5)
        draw.arc([62, 62, 194, 194], start=200, end=340, fill=hot, width=5)
        draw.polygon([(52, 190), (192, 52), (206, 66), (66, 204)], fill=steel, outline=ink)
        draw.polygon([(66, 52), (206, 190), (192, 204), (52, 66)], fill=gold, outline=ink)

    elif name == "icon_boon_breach_poison_roll":
        # Cloaked shadow roll arc trailing toxic emerald-violet miasma clouds
        toxic = (78, 232, 128, 235)
        draw.arc([44, 48, 204, 208], start=130, end=350, fill=accent, width=16)
        draw.polygon([(196, 124), (222, 152), (176, 156)], fill=hot, outline=ink)
        for bx, by, br in ((82, 174, 26), (118, 186, 30), (154, 172, 24), (96, 148, 18)):
            draw.ellipse([bx - br, by - br, bx + br, by + br], fill=toxic, outline=(28, 92, 56, 255), width=3)
        draw.ellipse([106, 174, 130, 196], fill=(198, 255, 206, 220))

    elif name == "icon_boon_breach_wallslam_reaper":
        # Shattered obsidian monolith wall struck by a violet reaper crescent
        draw.polygon([(156, 34), (218, 44), (212, 218), (152, 212)], fill=(38, 32, 48, 255), outline=ink)
        draw.line([156, 124, 212, 74], fill=accent, width=6)
        draw.line([156, 124, 214, 152], fill=hot, width=5)
        draw.line([156, 124, 196, 206], fill=accent, width=5)
        draw.arc([28, 44, 176, 204], start=280, end=85, fill=hot, width=16)
        draw.polygon([(44, 124), (152, 108), (152, 142)], fill=accent, outline=ink)

    elif name == "icon_boon_breach_chain_lightning":
        # 3 glowing runic nodes bridged by forked violet-white chain lightning
        nodes = [(62, 72), (192, 92), (114, 194)]
        draw.line([62, 72, 126, 62, 140, 104, 192, 92], fill=accent, width=11)
        draw.line([62, 72, 126, 62, 140, 104, 192, 92], fill=hot, width=4)
        draw.line([192, 92, 152, 144, 168, 158, 114, 194], fill=accent, width=11)
        draw.line([192, 92, 152, 144, 168, 158, 114, 194], fill=hot, width=4)
        draw.line([62, 72, 88, 134, 74, 148, 114, 194], fill=(*glow, 200), width=6)
        for nx, ny in nodes:
            draw.ellipse([nx - 20, ny - 20, nx + 20, ny + 20], fill=hot, outline=accent, width=5)

    elif name == "icon_boon_breach_cursed_greed":
        # Cursed dark-gold skull chalice overflowing with crimson-violet abyssal coins
        draw.polygon([(74, 88), (182, 88), (160, 158), (96, 158)], fill=gold, outline=ink)
        draw.rectangle([114, 158, 142, 198], fill=gold_dark, outline=ink, width=3)
        draw.polygon([(82, 198), (174, 198), (186, 218), (70, 218)], fill=gold, outline=ink)
        # Overflowing cursed violet-gold coins
        for cx0, cy0 in ((96, 74), (128, 62), (158, 76), (112, 84), (144, 84)):
            draw.ellipse([cx0 - 17, cy0 - 17, cx0 + 17, cy0 + 17], fill=gold, outline=accent, width=4)
        # Cursed eye sigil on chalice bowl
        draw.ellipse([104, 106, 152, 142], fill=ink)
        draw.ellipse([118, 114, 138, 134], fill=accent)
        draw.ellipse([124, 120, 132, 128], fill=hot)

    # --- 6 BESPOKE BOSS UNIQUE ICONS ---
    elif name == "icon_unique_valdras_emberbrand":
        # Relic greatsword blazing diagonally with molten fuller core
        _draw_starburst(draw, cx, cy, 10, 96, 58, (*glow, 95))
        draw.polygon([(52, 204), (82, 174), (96, 188), (66, 218)], fill=gold, outline=ink)
        draw.polygon([(66, 144), (118, 196), (132, 182), (80, 130)], fill=gold, outline=ink)
        draw.polygon([(94, 134), (128, 168), (218, 42)], fill=steel, outline=ink)
        draw.line([108, 148, 206, 54], fill=accent, width=10)
        draw.line([112, 144, 202, 58], fill=hot, width=4)

    elif name == "icon_unique_valdras_oathshield":
        # Valdras gothic crimson-and-gold kite shield wreathed in fire-ring ward
        draw.ellipse([34, 34, 222, 222], outline=accent, width=8)
        draw.polygon([(66, 52), (128, 38), (190, 52), (180, 156), (128, 216), (76, 156)], fill=(124, 22, 30, 255), outline=gold)
        draw.rectangle([118, 56, 138, 198], fill=gold, outline=ink, width=2)
        draw.rectangle([82, 96, 174, 116], fill=gold, outline=ink, width=2)
        draw.ellipse([110, 88, 146, 124], fill=hot, outline=ink, width=3)

    elif name == "icon_unique_corpseherd_bell":
        # Iron shepherd crook & funerary bell radiating breach-violet harmonic rings
        draw.ellipse([40, 40, 216, 216], outline=(*glow, 150), width=5)
        draw.ellipse([60, 60, 196, 196], outline=(*hi, 180), width=4)
        draw.line([86, 218, 86, 84], fill=steel_dark, width=10)
        draw.arc([82, 36, 176, 128], start=180, end=20, fill=steel, width=11)
        draw.polygon([(104, 164), (178, 164), (160, 96), (122, 96)], fill=steel_dark, outline=gold)
        draw.rectangle([104, 154, 178, 166], fill=gold, outline=ink)
        draw.line([114, 128, 168, 128], fill=accent, width=7)
        draw.ellipse([128, 160, 154, 186], fill=hot, outline=accent, width=3)

    elif name == "icon_unique_pitwarden_spade":
        # Massive notched iron trench-spade battleaxe head with glowing ember channel
        draw.line([128, 140, 128, 224], fill=(82, 54, 38, 255), width=14)
        draw.polygon([(128, 34), (186, 76), (172, 96), (188, 114), (176, 154), (128, 138), (80, 154), (68, 114), (84, 96), (70, 76)], fill=steel, outline=ink)
        draw.rectangle([118, 66, 138, 138], fill=steel_dark, outline=ink, width=2)
        draw.rectangle([123, 74, 133, 128], fill=hot)
        draw.rectangle([108, 136, 148, 156], fill=gold, outline=ink, width=3)

    elif name == "icon_unique_warden_abyssbow":
        # Obsidian recurve Abyssbow nocked with a blazing breach-violet rift arrow
        draw.arc([44, 36, 188, 220], start=255, end=105, fill=steel_dark, width=16)
        draw.arc([50, 42, 182, 214], start=260, end=100, fill=gold, width=5)
        draw.line([112, 42, 64, 128, 112, 214], fill=(*hi, 210), width=4)
        draw.line([64, 128, 214, 128], fill=accent, width=9)
        draw.line([70, 128, 206, 128], fill=hot, width=4)
        draw.polygon([(224, 128), (190, 108), (198, 128), (190, 148)], fill=hot, outline=accent)

    elif name == "icon_unique_warden_ashring":
        # Ornate charred dark-gold Ashring crowned by a blazing golden phoenix stone
        _draw_starburst(draw, cx, 78, 8, 56, 24, (*glow, 190))
        draw.ellipse([54, 72, 202, 218], outline=ink, width=26)
        draw.ellipse([58, 76, 198, 214], outline=gold, width=18)
        draw.ellipse([64, 82, 192, 208], outline=gold_dark, width=6)
        # Crown phoenix gem setting
        draw.polygon([(128, 42), (160, 76), (128, 112), (96, 76)], fill=accent, outline=gold)
        draw.polygon([(128, 54), (146, 76), (128, 98), (110, 76)], fill=hot)

    border = 12 if name.startswith("icon_unique_") else 10
    img = _draw_ornate_frame(img, glow, border=border)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    img.save(out_path, optimize=True)
    if MAGICK_BIN.exists():
        run_magick([str(out_path), "-sigmoidal-contrast", "3x50%", "-modulate", "102,108,100", f"PNG32:{out_path}"])


def generate_w2_icons() -> dict[str, Any]:
    """Generates all 21 painterly 256x256 Wave 2 Boon & Boss Unique icons under Art/Export/UI/Icons/."""
    W2_UI_ICONS_DIR.mkdir(parents=True, exist_ok=True)
    ui_entries: dict[str, Any] = {}
    for iname, patron in W2_BOON_ICONS:
        out = W2_UI_ICONS_DIR / f"{iname}.png"
        print(f"[tex_pbr_gen] Generating 256x256 Wave 2 Boon icon ({patron}): {iname}")
        _draw_w2_icon(iname, patron, out)
        ui_entries[iname] = {
            "alpha": "straight",
            "artId": iname,
            "file": f"UI/Icons/{iname}.png",
            "import": {"compression": "UserInterface2D", "group": "UI", "mipGen": "SimpleAverage", "mips": True},
            "kind": "boon",
            "patron": patron,
            "px": 256,
            "srgb": True,
        }
    for iname in W2_UNIQUE_ICONS:
        out = W2_UI_ICONS_DIR / f"{iname}.png"
        print(f"[tex_pbr_gen] Generating 256x256 Wave 2 Boss Unique icon: {iname}")
        _draw_w2_icon(iname, "unique", out)
        ui_entries[iname] = {
            "alpha": "straight",
            "artId": iname,
            "file": f"UI/Icons/{iname}.png",
            "import": {"compression": "UserInterface2D", "group": "UI", "mipGen": "SimpleAverage", "mips": True},
            "kind": "unique",
            "px": 256,
            "srgb": True,
        }
    return ui_entries


# ---------------------------------------------------------------------------------------------------------------------
# 2C. Wave 3 — 8 Painterly 256x256 Dark-Fantasy Armor Tier (6) & Breach Fissure/Shard (2) Icons
# ---------------------------------------------------------------------------------------------------------------------
W3_ICONS: tuple[tuple[str, str, str], ...] = (
    ("icon_armor_warrior_t2", "armor", "warrior_t2"),
    ("icon_armor_warrior_t3", "armor", "warrior_t3"),
    ("icon_armor_mage_t2", "armor", "mage_t2"),
    ("icon_armor_mage_t3", "armor", "mage_t3"),
    ("icon_armor_rogue_t2", "armor", "rogue_t2"),
    ("icon_armor_rogue_t3", "armor", "rogue_t3"),
    ("icon_breach_fissure", "breach", "breach_fissure"),
    ("icon_breach_shard", "breach", "breach_shard"),
)


def _draw_w3_icon(name: str, theme: str, out_path: Path) -> None:
    """Renders a 256x256 painterly dark-fantasy Wave 3 Hero Armor Tier or Breach icon."""
    size = 256
    s = seed_int("w3_icon", name)
    palettes = {
        "warrior_t2": ((56, 22, 18), (18, 10, 12), (224, 98, 42), (255, 212, 134)),
        "warrior_t3": ((66, 22, 14), (16, 8, 10), (255, 132, 34), (255, 238, 164)),
        "mage_t2": ((18, 28, 62), (9, 12, 26), (112, 174, 255), (222, 242, 255)),
        "mage_t3": ((30, 22, 68), (10, 10, 24), (154, 198, 255), (255, 244, 196)),
        "rogue_t2": ((26, 28, 38), (10, 11, 16), (146, 162, 196), (220, 232, 248)),
        "rogue_t3": ((42, 14, 62), (12, 8, 20), (184, 72, 255), (242, 196, 255)),
        "breach_fissure": ((56, 14, 46), (14, 6, 18), (220, 44, 124), (255, 176, 244)),
        "breach_shard": ((44, 14, 62), (12, 8, 22), (188, 64, 244), (255, 206, 255)),
    }
    bg_t, bg_b, glow, hi = palettes[theme]
    img = _painterly_backdrop(size, bg_t, bg_b, glow, s)
    draw = ImageDraw.Draw(img, "RGBA")
    cx, cy = size // 2, size // 2
    ink = (16, 11, 22, 255)
    steel = (176, 188, 208, 255)
    steel_mid = (112, 122, 142, 255)
    steel_dark = (52, 58, 74, 255)
    obsidian = (34, 30, 44, 255)
    gold = (*COLOR_BIBLE["gold_bright"], 255)
    gold_dark = (*COLOR_BIBLE["gold_tarnished"], 255)
    crimson = (168, 28, 36, 255)
    accent = (*glow, 248)
    hot = (*hi, 255)

    # Atmospheric sparks / starlight motes
    rng = np.random.default_rng(s + 137)
    for _ in range(20):
        px = int(rng.uniform(24, size - 24))
        py = int(rng.uniform(24, size - 24))
        r = int(rng.uniform(2, 5))
        draw.ellipse([px - r, py - r, px + r, py + r], fill=(*hi, int(rng.uniform(75, 195))))

    if name == "icon_armor_warrior_t2":
        # Forged Emberplate: heavy flanged pauldrons, gorget, riveted steel cuirass & scarlet tabard
        # Broad flanged pauldrons
        draw.polygon([(28, 92), (76, 60), (96, 86), (82, 134), (36, 128)], fill=steel, outline=ink)
        draw.polygon([(228, 92), (180, 60), (160, 86), (174, 134), (220, 128)], fill=steel, outline=ink)
        draw.line([36, 100, 88, 76], fill=gold, width=5)
        draw.line([220, 100, 168, 76], fill=gold, width=5)
        # Riveted cuirass & high gorget
        draw.polygon([(76, 78), (180, 78), (168, 178), (128, 204), (88, 178)], fill=steel_mid, outline=ink)
        draw.polygon([(90, 52), (166, 52), (174, 84), (82, 84)], fill=steel, outline=ink)
        draw.rectangle([94, 58, 162, 68], fill=gold, outline=ink, width=2)
        # Scarlet tabard center strip + ember chevron
        draw.polygon([(110, 92), (146, 92), (142, 212), (128, 224), (114, 212)], fill=crimson, outline=gold)
        draw.polygon([(128, 108), (142, 136), (128, 164), (114, 136)], fill=accent, outline=hot)
        # Rivets
        for rx, ry in ((88, 98), (168, 98), (94, 134), (162, 134), (100, 166), (156, 166)):
            draw.ellipse([rx - 5, ry - 5, rx + 5, ry + 5], fill=gold, outline=ink, width=2)

    elif name == "icon_armor_warrior_t3":
        # Abyssal Lord-Marshal Plate: horned gilded war-helm crown, winged pauldrons, molten ember filigree
        _draw_starburst(draw, cx, cy, 12, 104, 62, (*glow, 110))
        # Layered winged dark-iron pauldrons
        draw.polygon([(22, 112), (68, 72), (96, 108), (74, 158), (28, 150)], fill=obsidian, outline=gold)
        draw.polygon([(234, 112), (188, 72), (160, 108), (182, 158), (228, 150)], fill=obsidian, outline=gold)
        draw.line([30, 118, 86, 86], fill=accent, width=6)
        draw.line([226, 118, 170, 86], fill=accent, width=6)
        # Horned war-helm crown
        draw.polygon([(52, 44), (82, 84), (96, 76), (72, 42)], fill=gold, outline=ink)
        draw.polygon([(204, 44), (174, 84), (160, 76), (184, 42)], fill=gold, outline=ink)
        draw.polygon([(82, 68), (128, 46), (174, 68), (168, 162), (128, 198), (88, 162)], fill=obsidian, outline=gold)
        # Gilded crown crest & glowing molten visor + filigree
        draw.polygon([(128, 34), (144, 72), (128, 92), (112, 72)], fill=gold, outline=ink)
        draw.polygon([(96, 110), (160, 110), (154, 124), (102, 124)], fill=hot, outline=accent)
        draw.rectangle([122, 116, 134, 174], fill=accent)
        draw.line([96, 146, 124, 164], fill=gold, width=4)
        draw.line([160, 146, 132, 164], fill=gold, width=4)
        # Glowing chest mantle trim
        draw.polygon([(78, 182), (128, 220), (178, 182), (162, 170), (128, 196), (94, 170)], fill=crimson, outline=gold)

    elif name == "icon_armor_mage_t2":
        # Astral Arcanist Vestments: ornate shoulder mantle, deep indigo surcoat, silver-runed trim
        indigo = (38, 46, 108, 255)
        indigo_dark = (22, 26, 66, 255)
        silver = (206, 218, 236, 255)
        # Ornate flared shoulder mantle
        draw.polygon([(34, 96), (92, 66), (164, 66), (222, 96), (194, 136), (62, 136)], fill=indigo, outline=silver)
        # High arcane collar
        draw.polygon([(84, 72), (96, 36), (128, 56), (160, 36), (172, 72)], fill=indigo_dark, outline=silver)
        # Layered surcoat & cuffs
        draw.polygon([(72, 124), (184, 124), (196, 218), (60, 218)], fill=indigo_dark, outline=silver)
        draw.polygon([(108, 96), (148, 96), (144, 218), (112, 218)], fill=indigo, outline=accent)
        # Glowing silver-astral rune diamond & sigils
        draw.polygon([(128, 106), (146, 138), (128, 170), (110, 138)], fill=accent, outline=hot)
        draw.ellipse([118, 128, 138, 148], fill=hot)
        for ry in (180, 198):
            draw.line([116, ry, 140, ry], fill=hot, width=4)

    elif name == "icon_armor_mage_t3":
        # Sovereign Archon Regalia: floating astral halo-collar, horned arcane diadem, starlight stole
        # Floating starlight halo-collar
        draw.ellipse([34, 28, 222, 206], outline=gold, width=9)
        draw.ellipse([44, 38, 212, 196], outline=hot, width=4)
        for ang in range(-60, 241, 30):
            a = math.radians(ang)
            x1 = cx + int(math.cos(a) * 84)
            y1 = 116 + int(math.sin(a) * 78)
            x2 = cx + int(math.cos(a) * 106)
            y2 = 116 + int(math.sin(a) * 98)
            draw.line([x1, y1, x2, y2], fill=gold, width=5)
        # Horned arcane diadem crest
        draw.polygon([(74, 104), (94, 48), (114, 92), (128, 42), (142, 92), (162, 48), (182, 104), (162, 122), (94, 122)], fill=gold, outline=ink)
        # Sovereign mantle & starlight emissive stole
        draw.polygon([(58, 128), (198, 128), (212, 222), (44, 222)], fill=(30, 24, 72, 255), outline=gold)
        draw.polygon([(104, 122), (152, 122), (146, 224), (110, 224)], fill=accent, outline=hot)
        _draw_starburst(draw, cx, 168, 8, 32, 12, hot, gold)

    elif name == "icon_armor_rogue_t2":
        # Nightstalker Brigandine: studded leather cuirass, asymmetric shoulder guard, hooded scarf
        leather = (54, 46, 52, 255)
        leather_hi = (84, 72, 78, 255)
        # Hooded shadowy scarf
        draw.polygon([(82, 92), (104, 38), (152, 38), (174, 92), (158, 106), (98, 106)], fill=obsidian, outline=steel_mid)
        draw.ellipse([104, 58, 152, 96], fill=(14, 10, 20, 255))
        draw.ellipse([114, 72, 124, 80], fill=hot)
        draw.ellipse([132, 72, 142, 80], fill=hot)
        # Asymmetric left steel pauldron
        draw.polygon([(36, 98), (88, 76), (102, 118), (46, 134)], fill=steel_mid, outline=ink)
        draw.line([42, 110, 94, 92], fill=steel, width=5)
        # Studded brigandine cuirass & cross-belt
        draw.polygon([(76, 102), (180, 102), (168, 208), (128, 222), (88, 208)], fill=leather, outline=ink)
        draw.line([84, 110, 166, 198], fill=leather_hi, width=14)
        draw.line([172, 110, 90, 198], fill=gold_dark, width=7)
        for sx in (98, 118, 138, 158):
            for sy in (122, 152, 182):
                draw.ellipse([sx - 4, sy - 4, sx + 4, sy + 4], fill=steel, outline=ink, width=1)

    elif name == "icon_armor_rogue_t3":
        # Phantom Reaper Shroud: horned shadow-cowl, bladed dual spaulders, breach-violet emissive trim
        # Bladed dual spaulders
        draw.polygon([(18, 114), (72, 74), (96, 112), (54, 146)], fill=steel_dark, outline=accent)
        draw.polygon([(238, 114), (184, 74), (160, 112), (202, 146)], fill=steel_dark, outline=accent)
        draw.polygon([(26, 96), (62, 62), (76, 86)], fill=steel, outline=ink)
        draw.polygon([(230, 96), (194, 62), (180, 86)], fill=steel, outline=ink)
        # Horned shadow-cowl
        draw.polygon([(64, 42), (96, 72), (88, 86), (62, 62)], fill=accent, outline=ink)
        draw.polygon([(192, 42), (160, 72), (168, 86), (194, 62)], fill=accent, outline=ink)
        draw.polygon([(74, 112), (98, 46), (128, 34), (158, 46), (182, 112), (162, 132), (94, 132)], fill=obsidian, outline=accent)
        draw.polygon([(94, 70), (162, 70), (150, 118), (106, 118)], fill=(12, 6, 20, 255))
        # Blazing violet phantom eyes
        draw.polygon([(104, 88), (122, 94), (108, 100)], fill=hot)
        draw.polygon([(152, 88), (134, 94), (148, 100)], fill=hot)
        # Shroud torso with breach-violet emissive trim
        draw.polygon([(76, 128), (180, 128), (194, 220), (128, 202), (62, 220)], fill=obsidian, outline=accent)
        draw.line([88, 136, 128, 198, 168, 136], fill=hot, width=6)

    elif name == "icon_breach_fissure":
        # Fractured obsidian monolith torn open by a swirling crimson-violet dimensional tear
        draw.ellipse([30, 30, 226, 226], outline=(*glow, 165), width=8)
        draw.arc([46, 46, 210, 210], start=20, end=195, fill=hot, width=5)
        draw.arc([46, 46, 210, 210], start=210, end=350, fill=accent, width=6)
        # Left & right floating fractured obsidian obelisk halves
        draw.polygon([(52, 206), (72, 62), (106, 36), (102, 112), (88, 146), (100, 208)], fill=obsidian, outline=ink)
        draw.polygon([(204, 206), (184, 62), (150, 36), (154, 112), (168, 146), (156, 208)], fill=obsidian, outline=ink)
        draw.line([72, 66, 98, 108], fill=accent, width=4)
        draw.line([184, 66, 158, 108], fill=accent, width=4)
        # Jagged vertical dimensional rift tear core
        draw.polygon([(128, 26), (146, 78), (138, 128), (150, 174), (128, 228), (108, 172), (118, 128), (110, 78)], fill=accent, outline=hot)
        draw.polygon([(128, 46), (136, 96), (132, 128), (138, 166), (128, 208), (118, 164), (124, 128), (120, 96)], fill=hot)

    elif name == "icon_breach_shard":
        # Faceted obsidian-violet Breach Shard crystal pulsing with crimson-violet core light
        _draw_starburst(draw, cx, cy, 8, 100, 48, (*glow, 130), phase_deg=22.5)
        # Outer obsidian-violet crystal silhouette
        outer = [(128, 24), (182, 86), (168, 186), (128, 230), (88, 186), (74, 86)]
        draw.polygon(outer, fill=(58, 22, 88, 255), outline=ink)
        # Lit & shaded facets
        draw.polygon([(128, 24), (182, 86), (128, 126)], fill=(184, 68, 244, 255), outline=ink)
        draw.polygon([(128, 24), (74, 86), (128, 126)], fill=(116, 36, 166, 255), outline=ink)
        draw.polygon([(128, 126), (182, 86), (168, 186)], fill=(138, 34, 124, 255), outline=ink)
        draw.polygon([(128, 126), (74, 86), (88, 186)], fill=(74, 22, 112, 255), outline=ink)
        draw.polygon([(128, 126), (168, 186), (128, 230)], fill=(214, 48, 132, 255), outline=ink)
        draw.polygon([(128, 126), (88, 186), (128, 230)], fill=(96, 26, 134, 255), outline=ink)
        # Inner radiant core diamond + specular bevel
        draw.polygon([(128, 66), (150, 122), (128, 178), (106, 122)], fill=hot, outline=accent)
        draw.line([128, 32, 128, 222], fill=(*hi, 180), width=3)

    border = 12 if (name.endswith("_t3") or name == "icon_breach_fissure") else 10
    img = _draw_ornate_frame(img, glow, border=border)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    img.save(out_path, optimize=True)
    if MAGICK_BIN.exists():
        run_magick([str(out_path), "-sigmoidal-contrast", "3x50%", "-modulate", "102,108,100", f"PNG32:{out_path}"])


def generate_w3_icons() -> dict[str, Any]:
    """Generates all 8 painterly 256x256 Wave 3 Armor Tier & Breach icons under Art/Export/UI/Icons/."""
    W2_UI_ICONS_DIR.mkdir(parents=True, exist_ok=True)
    ui_entries: dict[str, Any] = {}
    for iname, kind, theme in W3_ICONS:
        out = W2_UI_ICONS_DIR / f"{iname}.png"
        print(f"[tex_pbr_gen] Generating 256x256 Wave 3 icon ({kind}/{theme}): {iname}")
        _draw_w3_icon(iname, theme, out)
        ui_entries[iname] = {
            "alpha": "straight",
            "artId": iname,
            "file": f"UI/Icons/{iname}.png",
            "import": {"compression": "UserInterface2D", "group": "UI", "mipGen": "SimpleAverage", "mips": True},
            "kind": kind,
            "px": 256,
            "srgb": True,
        }
    return ui_entries


# ---------------------------------------------------------------------------------------------------------------------
# 2D. Wave 4 — Chapter 2 Boss Unique Icons (256x256) & Volgan Eclipse Wolf Boss Portrait (512x512)
# ---------------------------------------------------------------------------------------------------------------------
W4_UNIQUE_ICONS: tuple[tuple[str, str], ...] = (
    ("icon_unique_volgan_moonfang", "volgan_moonfang"),
    ("icon_unique_cantor_lantern", "cantor_lantern"),
)


def _draw_w4_unique_icon(name: str, theme: str, out_path: Path) -> None:
    """Renders a 256x256 painterly dark-fantasy Wave 4 Chapter 2 Boss Unique icon."""
    size = 256
    s = seed_int("w4_icon", name)
    palettes = {
        "volgan_moonfang": ((30, 18, 52), (10, 8, 20), (156, 84, 255), (226, 236, 255)),
        "cantor_lantern": ((24, 34, 48), (10, 10, 20), (178, 128, 255), (242, 238, 255)),
    }
    bg_t, bg_b, glow, hi = palettes[theme]
    img = _painterly_backdrop(size, bg_t, bg_b, glow, s)
    draw = ImageDraw.Draw(img, "RGBA")
    ink = (16, 11, 24, 255)
    silver = (204, 218, 238, 255)
    silver_dark = (88, 98, 118, 255)
    iron = (56, 62, 78, 255)
    brass = (208, 162, 72, 255)
    brass_dark = (128, 92, 36, 255)
    hemp = (164, 132, 82, 255)
    accent = (*glow, 248)
    hot = (*hi, 255)

    rng = np.random.default_rng(s + 173)
    for _ in range(22):
        px = int(rng.uniform(24, size - 24))
        py = int(rng.uniform(24, size - 24))
        r = int(rng.uniform(2, 5))
        draw.ellipse([px - r, py - r, px + r, py + r], fill=(*hi, int(rng.uniform(80, 205))))

    if name == "icon_unique_volgan_moonfang":
        # Total Eclipse ring backdrop
        draw.ellipse([36, 36, 220, 220], outline=(*glow, 175), width=8)
        draw.ellipse([48, 48, 208, 208], fill=(14, 10, 26, 170), outline=(*hi, 210), width=4)
        # Broken iron chain links arcing from bottom-left grip
        for lx, ly, lw, lh in ((46, 186, 28, 18), (68, 168, 26, 18), (176, 186, 28, 18)):
            draw.ellipse([lx, ly, lx + lw, ly + lh], outline=iron, width=6)
            draw.ellipse([lx + 2, ly + 2, lx + lw - 2, ly + lh - 2], outline=silver_dark, width=2)
        # Curved jagged lunar-silver Moonfang greatsword/fang blade slicing diagonally
        fang_outer = [(54, 202), (96, 164), (112, 178), (70, 216)]
        draw.polygon(fang_outer, fill=iron, outline=ink)
        # Crossguard forged like wolf jaws
        draw.polygon([(70, 136), (126, 192), (140, 178), (84, 122)], fill=silver_dark, outline=ink)
        draw.polygon([(94, 124), (110, 106), (118, 134)], fill=silver, outline=ink)
        draw.polygon([(130, 162), (150, 148), (124, 142)], fill=silver, outline=ink)
        # Curved crescent Moonfang blade
        blade = [(98, 132), (144, 72), (218, 36), (186, 110), (132, 164)]
        draw.polygon(blade, fill=silver, outline=ink)
        # Glowing eclipse-violet fuller vein & lunar rune etchings
        draw.line([112, 144, 204, 48], fill=accent, width=10)
        draw.line([116, 140, 200, 52], fill=hot, width=4)
        _draw_starburst(draw, 162, 92, 6, 28, 10, hot, accent)

    elif name == "icon_unique_cantor_lantern":
        # Luminous moonlight-violet choir halo rings
        draw.ellipse([30, 30, 226, 226], outline=(*glow, 140), width=6)
        draw.ellipse([50, 50, 206, 206], outline=(*hi, 170), width=4)
        # Coiled hangman's hemp rope suspension at top
        draw.line([128, 22, 128, 74], fill=hemp, width=10)
        for ry in (36, 48, 60):
            draw.line([118, ry, 138, ry + 5], fill=(92, 68, 36, 255), width=3)
        draw.ellipse([114, 62, 142, 86], outline=brass, width=6)
        # Pierced gothic brass censer-lantern roof & finial
        draw.polygon([(128, 68), (180, 104), (76, 104)], fill=brass, outline=ink)
        draw.rectangle([74, 100, 182, 114], fill=brass_dark, outline=ink, width=2)
        # Luminous moonlight-violet choir flame core inside lantern cage
        draw.polygon([(86, 114), (170, 114), (160, 186), (96, 186)], fill=(66, 36, 118, 240), outline=brass)
        draw.ellipse([96, 120, 160, 182], fill=accent)
        draw.ellipse([108, 130, 148, 174], fill=hot)
        # Vertical brass lantern ribs
        for rx in (86, 108, 128, 148, 170):
            draw.line([rx, 112, rx + (128 - rx) // 10, 188], fill=brass, width=6)
        # Lantern base & dangling finial spike
        draw.rectangle([82, 184, 174, 196], fill=brass, outline=ink, width=2)
        draw.polygon([(92, 196), (164, 196), (128, 232)], fill=brass_dark, outline=ink)

    img = _draw_ornate_frame(img, glow, border=12)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    img.save(out_path, optimize=True)
    if MAGICK_BIN.exists():
        run_magick([str(out_path), "-sigmoidal-contrast", "3x50%", "-modulate", "102,108,100", f"PNG32:{out_path}"])


def _draw_portrait_volgan(out_path: Path) -> None:
    """Renders a dramatic 512x512 dark-fantasy painterly boss portrait of Volgan, the Eclipse Dire-Wolf."""
    size = 512
    s = seed_int("w4_portrait", "portrait_volgan")
    img = _painterly_backdrop(size, (22, 16, 40), (8, 8, 16), (138, 72, 236), s)
    draw = ImageDraw.Draw(img, "RGBA")
    cx, cy = 256, 214

    ink = (14, 10, 22, 255)
    fur_dark = (34, 36, 48, 255)
    fur_mid = (64, 68, 86, 255)
    fur_silver = (144, 156, 182, 255)
    iron = (62, 68, 84, 255)
    iron_hi = (128, 138, 162, 255)
    ivory = (224, 216, 196, 255)
    violet = (176, 74, 255, 255)
    violet_hot = (234, 196, 255, 255)
    moon_silver = (212, 228, 252, 255)

    # 1. Blazing Total Lunar Eclipse Corona behind Volgan's silhouette
    for rad, col in ((198, (124, 54, 218, 48)), (178, (168, 92, 255, 88)), (160, (216, 228, 255, 190))):
        draw.ellipse([cx - rad, cy - rad, cx + rad, cy + rad], fill=col)
    draw.ellipse([cx - 146, cy - 146, cx + 146, cy + 146], fill=(12, 9, 24, 255), outline=moon_silver, width=4)

    # 2. Massive Jagged Dire-Wolf Shoulder Ruff & Mane Spikes
    mane_poly = [
        (36, 496), (52, 344), (24, 286), (76, 260), (48, 196), (112, 186),
        (96, 114), (156, 146), (184, 72), (222, 128), (256, 78), (290, 128),
        (328, 72), (356, 146), (416, 114), (400, 186), (464, 196), (436, 260),
        (488, 286), (460, 344), (476, 496),
    ]
    draw.polygon(mane_poly, fill=fur_dark, outline=ink)
    for pts in (
        [(76, 260), (112, 186), (146, 226)],
        [(436, 260), (400, 186), (366, 226)],
        [(156, 146), (184, 72), (206, 148)],
        [(356, 146), (328, 72), (306, 148)],
        [(92, 336), (154, 294), (132, 396)],
        [(420, 336), (358, 294), (380, 396)],
    ):
        draw.polygon(pts, fill=fur_mid, outline=ink)
    for x0, y0, x1, y1 in ((60, 296, 134, 246), (452, 296, 378, 246), (176, 98, 204, 152), (336, 98, 308, 152)):
        draw.line([x0, y0, x1, y1], fill=fur_silver, width=4)

    # 3. Broken Iron Collar & Hanging Chain Links across Chest
    draw.arc([88, 338, 424, 492], start=12, end=168, fill=iron, width=28)
    draw.arc([94, 344, 418, 486], start=16, end=164, fill=iron_hi, width=6)
    for sx, sy in ((138, 434), (196, 456), (256, 464), (316, 456), (374, 434)):
        draw.polygon([(sx - 10, sy - 6), (sx + 10, sy - 6), (sx, sy + 24)], fill=iron_hi, outline=ink)
    for lx, ly in ((108, 422), (84, 452), (404, 422), (428, 452)):
        draw.ellipse([lx - 18, ly - 12, lx + 18, ly + 12], outline=iron_hi, width=7)

    # 4. Dire-Wolf Head, Pointed Scarred Ears & Snarling Muzzle
    draw.polygon([(126, 206), (104, 72), (196, 156)], fill=fur_dark, outline=ink)
    draw.polygon([(136, 184), (124, 102), (178, 156)], fill=(58, 44, 72, 255))
    draw.polygon([(386, 206), (408, 72), (316, 156)], fill=fur_dark, outline=ink)
    draw.polygon([(376, 184), (388, 102), (334, 156)], fill=(58, 44, 72, 255))

    head_poly = [(146, 168), (256, 134), (366, 168), (392, 266), (344, 340), (256, 396), (168, 340), (120, 266)]
    draw.polygon(head_poly, fill=fur_mid, outline=ink)
    draw.polygon([(174, 188), (256, 158), (338, 188), (304, 242), (256, 232), (208, 242)], fill=fur_dark, outline=ink)
    draw.polygon([(224, 224), (288, 224), (304, 316), (256, 336), (208, 316)], fill=fur_silver, outline=ink)

    # Glowing Eclipse-Violet forehead crescent sigil
    draw.arc([226, 162, 286, 214], start=20, end=200, fill=violet, width=8)
    draw.arc([230, 166, 282, 210], start=28, end=192, fill=violet_hot, width=3)

    # Blazing fierce Eclipse-Violet eyes
    for pts_outer, pts_core in (
        ([(168, 238), (222, 252), (198, 270), (162, 256)], [(182, 246), (212, 254), (196, 264)]),
        ([(344, 238), (290, 252), (314, 270), (350, 256)], [(330, 246), (300, 254), (316, 264)]),
    ):
        draw.polygon(pts_outer, fill=violet, outline=ink)
        draw.polygon(pts_core, fill=violet_hot)

    # Snarling glowing Eclipse-Violet maw & wicked curved ivory fangs
    draw.polygon([(188, 326), (256, 310), (324, 326), (308, 392), (256, 412), (204, 392)], fill=(28, 12, 44, 255), outline=ink)
    draw.ellipse([212, 334, 300, 394], fill=(138, 42, 228, 195))
    draw.ellipse([232, 348, 280, 382], fill=violet_hot)
    for fx, fy, tip_y in ((204, 326, 372), (224, 322, 354), (288, 322, 354), (308, 326, 372)):
        draw.polygon([(fx - 9, fy), (fx + 9, fy), (fx, tip_y)], fill=ivory, outline=ink)
    for fx, fy, tip_y in ((216, 392, 356), (296, 392, 356)):
        draw.polygon([(fx - 8, fy), (fx + 8, fy), (fx, tip_y)], fill=ivory, outline=ink)
    draw.polygon([(232, 302), (280, 302), (268, 324), (244, 324)], fill=ink)

    rng = np.random.default_rng(s + 99)
    for _ in range(44):
        px = int(rng.uniform(28, size - 28))
        py = int(rng.uniform(28, size - 28))
        r = int(rng.uniform(2, 6))
        col = violet_hot if rng.random() > 0.45 else moon_silver
        draw.ellipse([px - r, py - r, px + r, py + r], fill=(*col[:3], int(rng.uniform(100, 235))))

    img = _draw_ornate_frame(img, (156, 84, 255), border=14)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    img.save(out_path, optimize=True)
    if MAGICK_BIN.exists():
        run_magick([
            str(out_path),
            "-paint", "1",
            "-sigmoidal-contrast", "3x50%",
            "-modulate", "102,108,100",
            f"PNG32:{out_path}",
        ])


def generate_w4_ui() -> dict[str, Any]:
    """Generates Wave 4's 2 Boss Unique 256x256 icons and 512x512 Volgan boss portrait."""
    W2_UI_ICONS_DIR.mkdir(parents=True, exist_ok=True)
    W4_UI_PORTRAITS_DIR.mkdir(parents=True, exist_ok=True)
    ui_entries: dict[str, Any] = {}
    for iname, theme in W4_UNIQUE_ICONS:
        out = W2_UI_ICONS_DIR / f"{iname}.png"
        print(f"[tex_pbr_gen] Generating 256x256 Wave 4 Boss Unique icon: {iname}")
        _draw_w4_unique_icon(iname, theme, out)
        ui_entries[iname] = {
            "alpha": "straight",
            "artId": iname,
            "file": f"UI/Icons/{iname}.png",
            "import": {"compression": "UserInterface2D", "group": "UI", "mipGen": "SimpleAverage", "mips": True},
            "kind": "unique",
            "px": 256,
            "srgb": True,
        }
    p_name = "portrait_volgan"
    p_out = W4_UI_PORTRAITS_DIR / f"{p_name}.png"
    print(f"[tex_pbr_gen] Generating 512x512 Wave 4 Boss Portrait: {p_name}")
    _draw_portrait_volgan(p_out)
    ui_entries[p_name] = {
        "alpha": "straight",
        "artId": p_name,
        "file": f"UI/Portraits/{p_name}.png",
        "import": {"compression": "UserInterface2D", "group": "UI", "mipGen": "SimpleAverage", "mips": True},
        "kind": "portrait",
        "px": 512,
        "srgb": True,
    }
    return ui_entries


# ---------------------------------------------------------------------------------------------------------------------
# 3. 8x8 GPU VFX Flipbooks (Pyro / Ice / Lightning) & Seamless Curl-Noise Field
# ---------------------------------------------------------------------------------------------------------------------
def generate_vfx_flipbooks() -> dict[str, Any]:
    VFX_DIR.mkdir(parents=True, exist_ok=True)
    results: dict[str, Any] = {}
    cell = 128
    grid = 8
    atlas_sz = cell * grid  # 1024x1024

    yy, xx = np.mgrid[0:cell, 0:cell].astype(np.float32) / float(cell)
    dx = xx - 0.5
    dy = yy - 0.5
    rad = np.sqrt(dx * dx + dy * dy) * 2.0
    ang = np.arctan2(dy, dx)

    # Precompute periodic base turbulence at cell resolution
    turb_a = periodic_fbm(cell, [(4, 0.5), (8, 0.3), (16, 0.2)], seed_int("vfx", "turb_a"))
    turb_b = periodic_fbm(cell, [(6, 0.5), (12, 0.3), (24, 0.2)], seed_int("vfx", "turb_b"))

    def render_flipbook(kind: str, out_name: str) -> None:
        atlas = np.zeros((atlas_sz, atlas_sz, 4), dtype=np.uint8)
        for frame in range(grid * grid):
            t = frame / float(grid * grid - 1)  # 0..1 lifecycle
            row, col = divmod(frame, grid)
            shift_y = int(t * cell * 0.65)
            shift_x = int(t * cell * 0.25)
            t1 = np.roll(turb_a, (-shift_y, shift_x), axis=(0, 1))
            t2 = np.roll(turb_b, (-shift_y * 2, -shift_x), axis=(0, 1))
            noise = 0.6 * t1 + 0.4 * t2

            if kind == "pyro":
                radius = 0.22 + 0.68 * (t ** 0.55)
                fade = math.sin(min(t * 1.15, 1.0) * math.pi) ** 0.75
                d = rad / max(radius, 0.05) + (noise - 0.5) * 0.55
                alpha = np.clip((1.0 - d) * 2.1, 0.0, 1.0) * fade
                heat = np.clip((1.0 - d * 1.15) * (1.25 - 0.85 * t) + 0.25 * noise, 0.0, 1.0)
                r = np.clip(heat * 2.2, 0.0, 1.0) * 255
                g = np.clip((heat - 0.22) * 1.9, 0.0, 1.0) * 235
                b = np.clip((heat - 0.58) * 2.5, 0.0, 1.0) * 175
                # Smoke cools to charcoal at late frames
                smoke = np.clip((t - 0.45) / 0.55, 0.0, 1.0) * (1.0 - heat)
                r = r * (1.0 - smoke * 0.7) + 46 * (smoke * 0.7)
                g = g * (1.0 - smoke * 0.7) + 42 * (smoke * 0.7)
                b = b * (1.0 - smoke * 0.7) + 44 * (smoke * 0.7)
                rgba = np.stack([r, g, b, alpha * 255.0], axis=-1)

            elif kind == "ice":
                radius = 0.25 + 0.72 * (t ** 0.6)
                fade = (1.0 - t ** 1.6) * min(1.0, t * 8.0 + 0.25)
                spikes = 0.5 + 0.5 * np.cos(ang * 7.0 + t * 2.4 + noise * 3.0)
                d = rad / max(radius, 0.05) - spikes * 0.28 + (noise - 0.5) * 0.35
                alpha = np.clip((1.0 - d) * 2.6, 0.0, 1.0) * fade
                core = np.clip(1.0 - d * 1.25, 0.0, 1.0)
                r = (95 + 155 * core)
                g = (188 + 67 * core)
                b = np.full_like(core, 255.0)
                rgba = np.stack([r, g, b, alpha * 255.0], axis=-1)

            else:  # lightning
                fade = math.sin(min(t * 1.05, 1.0) * math.pi) ** 0.6
                phase = frame * 1.37
                # Branching radial & horizontal arc filaments
                arc_y = 0.5 + 0.22 * np.sin(xx * 14.0 + phase) * (noise - 0.5) * 2.4
                bolt1 = np.exp(-((np.abs(yy - arc_y) * 28.0) ** 1.4))
                arc_y2 = 0.5 + 0.30 * np.cos(xx * 22.0 - phase * 1.7) * (t2 - 0.5) * 2.2
                bolt2 = np.exp(-((np.abs(yy - arc_y2) * 34.0) ** 1.5)) * 0.75
                env = np.clip(1.0 - rad * 0.92, 0.0, 1.0)
                val = np.clip((bolt1 + bolt2) * env * fade * 1.4, 0.0, 1.0)
                r = np.clip(val * 0.85 + (val ** 2) * 0.35, 0.0, 1.0) * 255
                g = np.clip(val * 0.72 + (val ** 2) * 0.45, 0.0, 1.0) * 255
                b = np.clip(val * 1.15, 0.0, 1.0) * 255
                rgba = np.stack([r, g, b, val * 255.0], axis=-1)

            y0, x0 = row * cell, col * cell
            atlas[y0 : y0 + cell, x0 : x0 + cell] = np.clip(rgba, 0, 255).astype(np.uint8)

        out_path = VFX_DIR / f"{out_name}.png"
        Image.fromarray(atlas, mode="RGBA").save(out_path, optimize=True)
        results[out_name] = {"file": f"VFX/{out_name}.png", "grid": [grid, grid], "px": atlas_sz, "srgb": False}
        print(f"[tex_pbr_gen] Generated 8x8 flipbook: {out_path.name}")

    render_flipbook("pyro", "T_FX_Flipbook_Pyro_8x8")
    render_flipbook("ice", "T_FX_Flipbook_Ice_8x8")
    render_flipbook("lightning", "T_FX_Flipbook_Lightning_8x8")

    # 512x512 seamless 2D curl-noise field: curl(psi) = (dpsi/dy, -dpsi/dx)
    cn_sz = 512
    psi = periodic_fbm(cn_sz, [(4, 0.5), (8, 0.3), (16, 0.15), (32, 0.05)], seed_int("vfx", "curl_psi"))
    psi = ndimage.gaussian_filter(psi, sigma=2.0, mode="wrap")
    dpsi_dy = ndimage.sobel(psi, axis=0, mode="wrap")
    dpsi_dx = ndimage.sobel(psi, axis=1, mode="wrap")
    vx = dpsi_dy
    vy = -dpsi_dx
    scale = max(float(np.percentile(np.abs(vx), 99.5)), float(np.percentile(np.abs(vy), 99.5)), 1e-6)
    vx_n = np.clip(vx / scale * 0.5 + 0.5, 0.0, 1.0)
    vy_n = np.clip(vy / scale * 0.5 + 0.5, 0.0, 1.0)
    vz_n = np.clip(psi, 0.0, 1.0)
    curl_u8 = (np.stack([vx_n, vy_n, vz_n], axis=-1) * 255.0).astype(np.uint8)
    curl_path = VFX_DIR / "T_FX_CurlNoise_512.png"
    Image.fromarray(curl_u8, mode="RGB").save(curl_path, optimize=True)
    results["T_FX_CurlNoise_512"] = {"file": "VFX/T_FX_CurlNoise_512.png", "px": cn_sz, "srgb": False}
    print(f"[tex_pbr_gen] Generated curl noise: {curl_path.name}")
    return results


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--size", type=int, default=2048, help="Terrain PBR map resolution (default 2048)")
    ap.add_argument("--only", choices=("all", "terrain", "ui", "vfx", "w2", "w3", "w4"), default="all")
    ap.add_argument("--no-manifest", action="store_true")
    args = ap.parse_args(argv)

    manifest = load_manifest()
    if args.only == "w2":
        manifest["terrainPBR"] = generate_terrain_pbr(
            args.size, only_ids={"LabyrinthObsidian"}, existing=manifest.get("terrainPBR"),
        )
        manifest.setdefault("ui", {}).update(generate_w2_icons())
    elif args.only == "w3":
        manifest.setdefault("ui", {}).update(generate_w3_icons())
    elif args.only == "w4":
        manifest["terrainPBR"] = generate_terrain_pbr(
            args.size, only_ids={"HangingWoodMoss"}, existing=manifest.get("terrainPBR"),
        )
        manifest.setdefault("ui", {}).update(generate_w4_ui())
    else:
        if args.only in ("all", "terrain"):
            manifest["terrainPBR"] = generate_terrain_pbr(args.size)
        if args.only in ("all", "ui"):
            ui_new = generate_portraits_and_icons()
            ui_new.update(generate_w2_icons())
            ui_new.update(generate_w3_icons())
            ui_new.update(generate_w4_ui())
            manifest.setdefault("ui", {}).update(ui_new)
        if args.only in ("all", "vfx"):
            manifest["vfxFlipbooks"] = generate_vfx_flipbooks()

    if not args.no_manifest:
        save_manifest(manifest)
        print("[tex_pbr_gen] Updated manifest.json")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
