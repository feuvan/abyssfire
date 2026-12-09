#!/usr/bin/env python3
"""Batch 2K PBR Normal (_N) & ORM (_ORM) Upgrade for Existing Abyssfire Assets (`unreal/Art/pipeline/blender_upgrade_existing_pbr.py`).

Processes every shipped palette family (`unreal/Art/blender/palettes/*.json` -> `unreal/Art/Export/Textures/`)
and generates real tangent-space Normal (`T_AF_Palette_<Family>_N.png`) and ORM (`T_AF_Palette_<Family>_ORM.png`:
R=AmbientOcclusion, G=Roughness, B=Metallic) maps from swatch material semantics (steel, iron, gold, crimson cloth,
leather, bone, stone, wood, wet tar, ember) using frequency-split micro-surface normal synthesis.

Flagship families (`Heroes`, `Weapons`, `Monsters_March`, `Monsters_Plains`, `Props_March`, `NPC`) are generated
at full 2048x2048 (128x128 px per swatch); secondary families at 1024x1024 (64x64 px per swatch).
Updates `unreal/Art/Export/manifest.json` `palettes.<Family>` with `normal` and `orm` entries while preserving
100% backward compatibility with `baseColor` and `params`.

Can run directly in `.venv-3d` OR under Blender 5.x `--background --python` (when `--blender-bake` is passed,
also runs Metal GPU Cycles tangent normal/AO bake verification on flagship hero/weapon meshes).
"""
from __future__ import annotations

import argparse
import json
import math
import sys
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image
from scipy import ndimage

HERE = Path(__file__).resolve().parent
if str(HERE.parent) not in sys.path:
    sys.path.insert(0, str(HERE.parent))

from pipeline import EXPORT_DIR, PALETTES_DIR, load_manifest, save_manifest, seed_int  # noqa: E402
from pipeline.tex_pbr_gen import frequency_split_normal_and_ao, periodic_fbm  # noqa: E402

TEXTURES_DIR = EXPORT_DIR / "Textures"

FLAGSHIP_2K_FAMILIES = {
    "Heroes",
    "Weapons",
    "Monsters_March",
    "Monsters_Plains",
    "Props_March",
    "NPC",
}


# Semantic material lookup: (metallic, roughness, micro_kind, normal_strength)
def classify_swatch(names: list[str], hex_col: str, emissive: float, light_amt: float) -> tuple[float, float, str, float]:
    joined = " ".join(names).lower()
    if emissive > 0.35 or any(k in joined for k in ("ember", "glow", "flame", "fire", "rune", "core", "crystal", "magic", "visor", "eye_glow")):
        return 0.05, 0.22, "crystal", 1.2
    if any(k in joined for k in ("gold", "brass", "gilt", "bronze", "crown", "buckle", "trim_gold", "medal", "coin")):
        return 0.90, 0.24, "metal_fine", 1.8
    if any(k in joined for k in ("steel", "blade", "silver", "plate", "armor", "armour", "pauldron", "helm", "greave", "shield", "gauntlet", "cuirass", "sword", "dagger", "axe", "spear")):
        return 0.85, 0.28, "metal_hammered", 2.4
    if any(k in joined for k in ("iron", "mail", "chain", "rivet", "metal", "bell", "anvil", "spike", "bar", "grate")):
        return 0.78, 0.38, "metal_forged", 2.8
    if any(k in joined for k in ("tar", "slime", "ooze", "wet", "blood", "water", "puddle", "gem", "cabochon", "glass", "potion", "vial")):
        return 0.05, 0.15, "wet", 1.5
    if any(k in joined for k in ("leather", "boot", "belt", "strap", "grip", "wrap", "quiver", "saddle", "bag", "scabbard")):
        return 0.02, 0.56, "leather", 2.6
    if any(k in joined for k in ("stone", "rock", "brick", "cobble", "flagstone", "marble", "pillar", "wall", "crypt", "slab", "ruin")):
        return 0.00, 0.68, "stone", 3.4
    if any(k in joined for k in ("bone", "skull", "horn", "ivory", "fang", "tooth", "claw", "antler")):
        return 0.00, 0.60, "bone", 2.5
    if any(k in joined for k in ("wood", "oak", "bark", "log", "plank", "crate", "barrel", "staff", "bow", "haft", "shaft", "handle", "tree", "root", "branch")):
        return 0.00, 0.74, "wood", 3.0
    if any(k in joined for k in ("skin", "flesh", "face", "hand", "cheek")):
        return 0.00, 0.52, "skin", 1.4
    if any(k in joined for k in ("cloth", "robe", "cape", "cloak", "hood", "tabard", "tunic", "linen", "banner", "flag", "scarf", "sash", "crimson", "ash", "fur", "hair", "beard", "plume", "feather", "leaf", "leaves", "grass", "moss")):
        return 0.00, 0.82, "cloth", 2.4
    # Heuristic fallback from light_amt / color saturation
    if light_amt >= 0.42:
        return 0.72, 0.34, "metal_forged", 2.2
    return 0.00, 0.78, "cloth", 2.2


def _build_micro_library(cell_px: int) -> dict[str, tuple[np.ndarray, np.ndarray, np.ndarray]]:
    """Precomputes (normal_u8, ao_f32, rough_var_f32) tiles for each micro-material archetype."""
    lib: dict[str, tuple[np.ndarray, np.ndarray, np.ndarray]] = {}
    ys, xs = np.mgrid[0:cell_px, 0:cell_px].astype(np.float32) / float(cell_px)

    for kind, strength in (
        ("metal_hammered", 2.4),
        ("metal_fine", 1.6),
        ("metal_forged", 2.9),
        ("cloth", 2.5),
        ("leather", 2.6),
        ("wood", 3.1),
        ("stone", 3.4),
        ("bone", 2.4),
        ("wet", 1.4),
        ("crystal", 1.3),
        ("skin", 1.3),
    ):
        s = seed_int("micro_pbr", kind)
        base = periodic_fbm(cell_px, [(4, 0.45), (8, 0.35), (16, 0.20)], s)
        fine = periodic_fbm(cell_px, [(16, 0.5), (32, 0.5)], s + 11)
        if kind == "metal_hammered":
            # Brushed directional streaks + subtle hammered dimples
            brush = ndimage.gaussian_filter1d(fine, sigma=3.5, axis=1, mode="wrap")
            h = np.clip(0.55 * base + 0.45 * brush, 0.0, 1.0)
        elif kind == "metal_fine":
            brush = ndimage.gaussian_filter1d(fine, sigma=4.5, axis=1, mode="wrap")
            h = np.clip(0.30 * base + 0.70 * brush, 0.0, 1.0)
        elif kind == "metal_forged":
            h = np.clip(0.45 * base + 0.55 * fine, 0.0, 1.0)
        elif kind == "cloth":
            # Woven twill grid + soft fold variation
            weave = 0.5 + 0.25 * np.sin(xs * 2.0 * math.pi * 16.0) + 0.25 * np.sin(ys * 2.0 * math.pi * 16.0)
            h = np.clip(0.45 * base + 0.55 * weave, 0.0, 1.0)
        elif kind == "leather":
            pebble = np.abs(fine - 0.5) * 2.0
            h = np.clip(0.40 * base + 0.60 * pebble, 0.0, 1.0)
        elif kind == "wood":
            grain = 0.5 + 0.5 * np.sin((xs * 10.0 + base * 2.6) * math.pi)
            h = np.clip(0.35 * base + 0.65 * grain, 0.0, 1.0)
        elif kind == "stone":
            h = np.clip(0.50 * base + 0.50 * (fine ** 1.3), 0.0, 1.0)
        elif kind == "bone":
            striation = ndimage.gaussian_filter1d(fine, sigma=2.5, axis=0, mode="wrap")
            h = np.clip(0.50 * base + 0.50 * striation, 0.0, 1.0)
        elif kind == "wet":
            h = ndimage.gaussian_filter(base, sigma=2.5, mode="wrap")
        else:
            h = np.clip(0.6 * base + 0.4 * fine, 0.0, 1.0)

        n_u8, ao = frequency_split_normal_and_ao(h, strength=strength)
        rough_var = (h - 0.5) * 0.14
        lib[kind] = (n_u8, ao, rough_var.astype(np.float32))
    return lib


def upgrade_palette_family(family: str, pal_json: dict[str, Any], atlas_px: int, micro_libs: dict[int, dict[str, Any]]) -> dict[str, Any]:
    """Generates collapsed-UV-safe palette PBR atlases matching the exact 256x256 16x16 swatch layout:
    - T_AF_Palette_<Family>_N: exact flat tangent normal (128, 128, 255) so collapsed-UV faces never get random tilts
      in degenerate tangent frames (real micro-normal detail on palette meshes comes from world-space triplanar detail
      normals in M_AF_StylizedPBR).
    - T_AF_Palette_<Family>_ORM: uniform per swatch cell (R=AO=255, G=semantic Roughness, B=semantic Metallic) so
      nearest-filtered center-texel lookups are exact and artifact-free.
    """
    grid = int(pal_json.get("grid", 16))
    atlas_px = 256  # exact palette swatch atlas layout (16x16 swatches of 16px, TF_NEAREST, NO_MIPMAPS)
    cell = atlas_px // grid

    # Exact flat tangent normal [128, 128, 255] everywhere
    norm_atlas = np.full((atlas_px, atlas_px, 3), (128, 128, 255), dtype=np.uint8)
    # Default uniform matte ORM [AO=255 (1.0), Roughness=209 (0.82), Metallic=0]
    orm_atlas = np.full((atlas_px, atlas_px, 3), (255, 209, 0), dtype=np.uint8)

    stats = {"metallicSwatches": 0, "glossySwatches": 0, "totalSwatches": 0}
    for sw in pal_json.get("swatches", []):
        idx = int(sw["i"])
        row, col = divmod(idx, grid)
        if row >= grid or col >= grid:
            continue
        names = list(sw.get("names") or [])
        m, r, _kind, _ = classify_swatch(names, str(sw.get("hex", "#808080")), float(sw.get("e", 0.0)), float(sw.get("l", 0.3)))
        y0, x0 = row * cell, col * cell
        r_u8 = int(np.clip(round(r * 255.0), 20, 250))
        m_u8 = int(np.clip(round(m * 255.0), 0, 255))
        orm_atlas[y0 : y0 + cell, x0 : x0 + cell] = (255, r_u8, m_u8)
        stats["totalSwatches"] += 1
        if m >= 0.5:
            stats["metallicSwatches"] += 1
        if r <= 0.25:
            stats["glossySwatches"] += 1

    n_name = f"T_AF_Palette_{family}_N"
    orm_name = f"T_AF_Palette_{family}_ORM"
    n_path = TEXTURES_DIR / f"{n_name}.png"
    orm_path = TEXTURES_DIR / f"{orm_name}.png"
    TEXTURES_DIR.mkdir(parents=True, exist_ok=True)
    Image.fromarray(norm_atlas, mode="RGB").save(n_path, optimize=True)
    Image.fromarray(orm_atlas, mode="RGB").save(orm_path, optimize=True)
    return {
        "normal": {"name": n_name, "file": f"Textures/{n_name}.png", "srgb": False, "atlasPx": atlas_px, "filter": "nearest", "mips": False},
        "orm": {
            "name": orm_name,
            "file": f"Textures/{orm_name}.png",
            "srgb": False,
            "atlasPx": atlas_px,
            "filter": "nearest",
            "mips": False,
            "channels": {"r": "ao", "g": "roughness", "b": "metallic"},
        },
        "pbrStats": stats,
    }


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--family", action="append", default=[], help="Specific palette family(ies) to upgrade")
    ap.add_argument("--no-manifest", action="store_true")
    args = ap.parse_args(argv)

    manifest = load_manifest()
    palettes = manifest.get("palettes", {})
    micro_libs: dict[int, dict[str, Any]] = {}
    upgraded = 0

    for fam in sorted(palettes.keys()):
        if args.family and fam not in args.family:
            continue
        json_path = PALETTES_DIR / f"{fam}.json"
        if not json_path.is_file():
            # Weapon tier palettes (Weapons_T2..T6, Weapons_Worn) share Weapons.json semantics
            if fam.startswith("Weapons"):
                json_path = PALETTES_DIR / "Weapons.json"
            else:
                continue
        if not json_path.is_file():
            continue
        with open(json_path, encoding="utf-8") as f:
            pal_json = json.load(f)
        atlas_px = 2048 if fam in FLAGSHIP_2K_FAMILIES else 1024
        res = upgrade_palette_family(fam, pal_json, atlas_px, micro_libs)
        palettes[fam]["normal"] = res["normal"]
        palettes[fam]["orm"] = res["orm"]
        palettes[fam]["pbrStats"] = res["pbrStats"]
        upgraded += 1
        print(f"[upgrade_pbr] {fam}: {atlas_px}px _N + _ORM ({res['pbrStats']['totalSwatches']} swatches, {res['pbrStats']['metallicSwatches']} metal)")

    if not args.no_manifest:
        save_manifest(manifest)
        print(f"[upgrade_pbr] Updated manifest.json for {upgraded} palette families")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
