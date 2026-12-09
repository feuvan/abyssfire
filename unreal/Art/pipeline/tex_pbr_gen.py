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


def generate_terrain_pbr(size: int = 2048) -> dict[str, Any]:
    TERRAIN_PBR_DIR.mkdir(parents=True, exist_ok=True)
    meta: dict[str, Any] = {"size": size, "surfaces": {}}
    for spec in TERRAIN_SPECS:
        sid = spec["id"]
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
    ap.add_argument("--only", choices=("all", "terrain", "ui", "vfx"), default="all")
    ap.add_argument("--no-manifest", action="store_true")
    args = ap.parse_args(argv)

    manifest = load_manifest()
    if args.only in ("all", "terrain"):
        manifest["terrainPBR"] = generate_terrain_pbr(args.size)
    if args.only in ("all", "ui"):
        ui_new = generate_portraits_and_icons()
        manifest.setdefault("ui", {}).update(ui_new)
    if args.only in ("all", "vfx"):
        manifest["vfxFlipbooks"] = generate_vfx_flipbooks()

    if not args.no_manifest:
        save_manifest(manifest)
        print("[tex_pbr_gen] Updated manifest.json")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
