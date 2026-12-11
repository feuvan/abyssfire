#!/usr/bin/env python3
"""Phase B2/B3/B4 Seamless 2K PBR Terrain Surface Generator (`unreal/Art/pipeline/forge_b234_terrains.py`).

Generates strictly seamless toroidal 2048x2048 PBR terrain splat sets (BC sRGB, DirectX Y-down N, Linear ORM, H)
in `unreal/Art/Export/Textures/TerrainPBR/` for Chapters 3, 4, and 5 using `tex_pbr_gen`'s FFT fBM & Voronoi math:
  - Phase B2 (Ch3 Anvil Mountains): MountainSlate, MountainSnow
  - Phase B3 (Ch4 Scorching Desert): DesertDune, DesertCracked
  - Phase B4 (Ch5 Abyss Rift): AbyssBasalt, AbyssAsh

Run with the repo's 3D venv:
    unreal/Art/.venv-3d/bin/python unreal/Art/pipeline/forge_b234_terrains.py --biome mountain
"""
from __future__ import annotations

import argparse
import math
import sys
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent
if str(HERE.parent) not in sys.path:
    sys.path.insert(0, str(HERE.parent))

from pipeline import load_manifest, save_manifest, seed_int  # noqa: E402
from pipeline import tex_pbr_gen as tpg  # noqa: E402

BIOME_SURFACES: dict[str, list[tuple[str, int, str]]] = {
    "mountain": [
        ("MountainSlate", 10, "Cold fractured alpine slate slabs with frost seams and iron-ore flecks"),
        ("MountainSnow",  11, "Wind-packed alpine snowdrifts over frozen slate gravel"),
    ],
    "desert": [
        ("DesertDune",    12, "Sun-baked golden ochre wind-rippled desert sand dunes"),
        ("DesertCracked", 13, "Parched terracotta cracked sandstone hardpan with drifted sand seams"),
    ],
    "abyss": [
        ("AbyssBasalt",   14, "Charred volcanic basalt slabs split by glowing ember-magma fissures"),
        ("AbyssAsh",      15, "Obsidian cinder crust dusted with dark brimstone ash and scorched cracks"),
    ],
}


def synthesize_biome_surface(spec_id: str, size: int) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    s = seed_int("terrain_pbr_b234", spec_id)
    n_macro = tpg.periodic_fbm(size, [(4, 0.55), (8, 0.30), (16, 0.15)], s + 1)
    n_meso = tpg.periodic_fbm(size, [(16, 0.45), (32, 0.35), (64, 0.20)], s + 2)
    n_micro = tpg.periodic_fbm(size, [(64, 0.50), (128, 0.32), (256, 0.18)], s + 3)

    if spec_id == "MountainSlate":
        f1, v_edge, cid = tpg.periodic_voronoi(size, 10, 0.42, s + 11)
        sh = size // 20
        f1, v_edge, cid = np.roll(f1, (sh, sh), (0, 1)), np.roll(v_edge, (sh, sh), (0, 1)), np.roll(cid, (sh, sh), (0, 1))
        slab = np.clip((v_edge - 0.025) / 0.085, 0.0, 1.0)
        strata = 0.5 + 0.5 * np.sin((n_macro * 8.0 + n_meso * 3.0) * math.pi)
        frost = np.clip((1.0 - slab) * 0.85 + np.clip((n_macro - 0.66) * 2.8, 0.0, 1.0) * 0.55, 0.0, 1.0)
        height = np.clip(slab * (0.48 + 0.26 * cid + 0.14 * strata + 0.12 * n_micro) + 0.12 * (1.0 - slab), 0.0, 1.0)
        bc = tpg._mix_rgb((56, 66, 78), (96, 110, 126), np.clip(0.45 * cid + 0.35 * strata + 0.20 * n_micro, 0.0, 1.0))
        bc = bc * (1.0 - frost[..., None] * 0.58) + np.array([178, 194, 212], dtype=np.float32) * (frost[..., None] * 0.58)
        rough = np.clip(0.68 - 0.16 * frost + 0.16 * n_micro, 0.42, 0.92)
        metal = np.clip(0.06 * slab + 0.02, 0.02, 0.12)
        strength = 6.4

    elif spec_id == "MountainSnow":
        y = np.linspace(0.0, 2.0 * math.pi, size, endpoint=False, dtype=np.float32)[:, None]
        x = np.linspace(0.0, 2.0 * math.pi, size, endpoint=False, dtype=np.float32)[None, :]
        drift = 0.5 + 0.5 * np.sin(3.0 * y + 0.6 * np.sin(x) + (n_macro - 0.5) * 3.2)
        gravel = np.clip((0.36 - n_macro) * 3.0, 0.0, 1.0)
        height = np.clip(0.50 * drift + 0.28 * n_macro + 0.14 * n_meso + 0.08 * n_micro - 0.22 * gravel, 0.0, 1.0)
        snow_bc = tpg._mix_rgb((152, 168, 188), (206, 218, 232), np.clip(0.55 * drift + 0.30 * n_macro + 0.15 * n_micro, 0.0, 1.0))
        rock_bc = tpg._mix_rgb((66, 72, 82), (96, 104, 116), n_micro)
        bc = snow_bc * (1.0 - gravel[..., None] * 0.78) + rock_bc * (gravel[..., None] * 0.78)
        rough = np.clip(0.62 + 0.22 * gravel + 0.10 * n_micro, 0.48, 0.94)
        metal = np.full_like(rough, 0.02)
        strength = 4.2

    elif spec_id == "DesertDune":
        y = np.linspace(0.0, 2.0 * math.pi, size, endpoint=False, dtype=np.float32)[:, None]
        x = np.linspace(0.0, 2.0 * math.pi, size, endpoint=False, dtype=np.float32)[None, :]
        warp = (n_macro - 0.5) * 2.2 + (n_meso - 0.5) * 0.65
        ripples = 0.5 + 0.5 * np.sin(10.0 * y + 2.0 * x + warp * 2.6)
        dune = 0.5 + 0.5 * np.sin(2.0 * y + np.sin(x) * 0.5 + (n_macro - 0.5) * 1.8)
        height = np.clip(0.46 * dune + 0.32 * ripples + 0.14 * n_meso + 0.08 * n_micro, 0.0, 1.0)
        bc = tpg._mix_rgb((148, 108, 62), (206, 162, 102), np.clip(0.50 * dune + 0.32 * ripples + 0.18 * n_micro, 0.0, 1.0))
        rough = np.clip(0.76 + 0.14 * n_micro - 0.08 * ripples, 0.62, 0.94)
        metal = np.full_like(rough, 0.01)
        strength = 4.8

    elif spec_id == "DesertCracked":
        f1, v_edge, cid = tpg.periodic_voronoi(size, 14, 0.44, s + 21)
        sh = size // 28
        f1, v_edge, cid = np.roll(f1, (sh, sh), (0, 1)), np.roll(v_edge, (sh, sh), (0, 1)), np.roll(cid, (sh, sh), (0, 1))
        plate = np.clip((v_edge - 0.030) / 0.085, 0.0, 1.0)
        height = np.clip(plate * (0.55 + 0.22 * cid + 0.13 * n_meso + 0.10 * n_micro) + 0.12 * (1.0 - plate), 0.0, 1.0)
        clay = tpg._mix_rgb((128, 82, 52), (176, 122, 78), np.clip(0.50 * cid + 0.30 * n_macro + 0.20 * n_micro, 0.0, 1.0))
        sand = tpg._mix_rgb((176, 138, 88), (202, 164, 108), n_micro)
        bc = sand * (1.0 - plate[..., None]) + clay * plate[..., None]
        rough = np.clip(0.78 + 0.12 * n_micro, 0.65, 0.95)
        metal = np.full_like(rough, 0.02)
        strength = 6.2

    elif spec_id == "AbyssBasalt":
        f1, v_edge, cid = tpg.periodic_voronoi(size, 9, 0.40, s + 31)
        sh = size // 18
        f1, v_edge, cid = np.roll(f1, (sh, sh), (0, 1)), np.roll(v_edge, (sh, sh), (0, 1)), np.roll(cid, (sh, sh), (0, 1))
        slab = np.clip((v_edge - 0.024) / 0.080, 0.0, 1.0)
        lava = (1.0 - slab) * np.clip((n_macro - 0.32) * 2.4, 0.0, 1.0)
        height = np.clip(slab * (0.48 + 0.26 * cid + 0.16 * n_meso + 0.10 * n_micro) + 0.08 * (1.0 - slab), 0.0, 1.0)
        rock = tpg._mix_rgb((24, 20, 28), (52, 42, 56), np.clip(0.45 * cid + 0.35 * n_macro + 0.20 * n_micro, 0.0, 1.0))
        ember = tpg._mix_rgb((196, 46, 20), (252, 146, 44), np.clip(n_meso * 1.2, 0.0, 1.0))
        bc = rock * (1.0 - lava[..., None] * 0.92) + ember * (lava[..., None] * 0.92)
        rough = np.clip(0.58 + 0.22 * n_micro - 0.32 * lava, 0.20, 0.92)
        metal = np.clip(0.10 * slab, 0.02, 0.14)
        strength = 7.0

    else:  # AbyssAsh
        ridge = 1.0 - np.abs(n_meso * 2.0 - 1.0)
        crack = np.clip((ridge - 0.85) / 0.15, 0.0, 1.0)
        height = np.clip(0.50 * n_macro + 0.26 * n_meso + 0.24 * n_micro - 0.24 * crack, 0.0, 1.0)
        bc = tpg._mix_rgb((30, 24, 34), (66, 54, 72), np.clip(0.60 * n_macro + 0.40 * n_micro, 0.0, 1.0))
        bc = bc * (1.0 - crack[..., None] * 0.65) + np.array([156, 38, 28], dtype=np.float32) * (crack[..., None] * 0.65)
        rough = np.clip(0.80 + 0.14 * n_micro - 0.18 * crack, 0.50, 0.96)
        metal = np.full_like(rough, 0.04)
        strength = 5.4

    n_u8, ao = tpg.frequency_split_normal_and_ao(height, strength=strength)
    orm_u8 = np.stack([
        np.clip(ao * 255.0, 0, 255).astype(np.uint8),
        np.clip(rough * 255.0, 0, 255).astype(np.uint8),
        np.clip(metal * 255.0, 0, 255).astype(np.uint8),
    ], axis=-1)
    bc_u8 = np.clip(bc, 0, 255).astype(np.uint8)
    h_u8 = np.clip(height * 255.0, 0, 255).astype(np.uint8)
    return bc_u8, n_u8, orm_u8, h_u8


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--biome", choices=("mountain", "desert", "abyss", "all"), required=True)
    ap.add_argument("--size", type=int, default=2048)
    args = ap.parse_args()

    biomes = ("mountain", "desert", "abyss") if args.biome == "all" else (args.biome,)
    tpg.TERRAIN_PBR_DIR.mkdir(parents=True, exist_ok=True)
    manifest = load_manifest()
    tpbr = manifest.setdefault("terrainPBR", {"size": args.size, "surfaces": {}})
    surfaces = tpbr.setdefault("surfaces", {})

    for b in biomes:
        for spec_id, tile_idx, note in BIOME_SURFACES[b]:
            bc, n, orm, h = synthesize_biome_surface(spec_id, args.size)
            prefix = f"T_AF_TerrainPBR_{spec_id}"
            for suffix, arr, mode in (("BC", bc, "RGB"), ("N", n, "RGB"), ("ORM", orm, "RGB"), ("H", h, "L")):
                out_p = tpg.TERRAIN_PBR_DIR / f"{prefix}_{suffix}.png"
                Image.fromarray(arr, mode=mode).save(out_p, optimize=True)
            surfaces[spec_id] = {
                "tileIndex": tile_idx,
                "note": note,
                "size": args.size,
                "bc":  {"file": f"Textures/TerrainPBR/{prefix}_BC.png",  "name": f"{prefix}_BC",  "srgb": True},
                "n":   {"file": f"Textures/TerrainPBR/{prefix}_N.png",   "name": f"{prefix}_N",   "srgb": False},
                "orm": {"file": f"Textures/TerrainPBR/{prefix}_ORM.png", "name": f"{prefix}_ORM", "srgb": False},
                "h":   {"file": f"Textures/TerrainPBR/{prefix}_H.png",   "name": f"{prefix}_H",   "srgb": False},
            }
            print(f"[forge_b234_terrains] Shipped 2K seamless PBR surface: {spec_id}", flush=True)

    save_manifest(manifest)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
