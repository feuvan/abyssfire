#!/usr/bin/env python3
"""Phase B1 Chapter 2 Hanging Wood & Root Barrow Bespoke 3D Asset Forge (`unreal/Art/pipeline/forge_b1_hangwood.py`).

Local offline headless Blender Cycles sculpt, 2K PBR baking (BC / DirectX Y-down N / ORM / Emissive), LOD1,
M_AF_Outline inverted hull, studio preview render, and manifest registration for 6 flagship Chapter 2 assets
faithful to `unreal/Docs/dark-remake/chapter2.md`:
  - SM_Prop_Hangwood_HollowMill   (空磨坊: timber & stone watermill with stopped waterwheel, chimney, millstone & flour sacks)
  - SM_Foliage_Hangwood_Oak_A     (垂绳古橡 A: gnarled ancient moon-oak with draped hemp ropes & shroud-wrapped cloth bundles)
  - SM_Foliage_Hangwood_Oak_B     (巨型垂绳古橡 / 绞架母橡 B: towering buttress-rooted ancient oak with double draped boughs)
  - SM_Prop_Hangwood_LanternPost  (执灯人铁灯杆: forged-iron jib pole with warm amber caged lantern + socket fx_lantern)
  - SM_Prop_Hangwood_HookRack     (葛蕾割绳钩壁架: timber rack with iron cutting-hook poles, ladder, cut rope coils & tally post)
  - SM_Prop_Barrow_RootPillar     (根冢垂根石柱: damp subterranean crypt stone pillar strangled by gnarled oak roots & Well-Ring)

Strictly respects chapter2.md §1 tone rules:
  - Bundles, not bodies: wrapped linen/hemp cloth cylinders bound round with rope; NO empty nooses, NO faces/limbs.
  - Well-Ring (井环) silver ring relief on Barrow stone; NO crescents or real-world religious emblems.

Run under headless Blender:
    blender --background --python unreal/Art/pipeline/forge_b1_hangwood.py -- [--asset ...] [--size 2048] [--samples 8] [--render-previews]
"""
from __future__ import annotations

import argparse
import json
import math
import os
import sys
from pathlib import Path
from typing import Any

import bpy
from mathutils import Vector

HERE = Path(__file__).resolve().parent
ART_DIR = HERE.parent
EXPORT_DIR = ART_DIR / "Export"
PROPS_DIR = EXPORT_DIR / "Props"
FOLIAGE_DIR = EXPORT_DIR / "Foliage"
MANIFEST_PATH = EXPORT_DIR / "manifest.json"
BLENDER_KIT = ART_DIR / "blender"
for p in (str(BLENDER_KIT), str(HERE)):
    if p not in sys.path:
        sys.path.insert(0, p)

from kit import outline as kit_outline  # noqa: E402
import blender_pbr_ship as pbr_ship  # noqa: E402
import forge_w4_chapter2 as w4  # noqa: E402

# Extend Wave 4 material presets with Phase B1 timber, shingle, burlap, oak bark, canopy & amber lantern presets.
B1_PRESETS: dict[str, tuple[tuple[float, float, float], float, float, tuple[float, float, float], float]] = {
    "mill_timber_dark": ((0.092, 0.068, 0.048), 0.03, 0.84, (0.0, 0.0, 0.0), 0.0),
    "mill_timber_mid":  ((0.155, 0.114, 0.078), 0.03, 0.80, (0.0, 0.0, 0.0), 0.0),
    "mill_plaster":     ((0.285, 0.268, 0.232), 0.02, 0.86, (0.0, 0.0, 0.0), 0.0),
    "mill_shingle":     ((0.068, 0.074, 0.082), 0.04, 0.82, (0.0, 0.0, 0.0), 0.0),
    "mill_stone":       ((0.165, 0.172, 0.178), 0.05, 0.76, (0.0, 0.0, 0.0), 0.0),
    "mill_stone_hi":    ((0.260, 0.268, 0.275), 0.06, 0.70, (0.0, 0.0, 0.0), 0.0),
    "burlap_sack":      ((0.320, 0.265, 0.185), 0.02, 0.90, (0.0, 0.0, 0.0), 0.0),
    "oak_bark_dark":    ((0.064, 0.054, 0.046), 0.03, 0.88, (0.0, 0.0, 0.0), 0.0),
    "oak_bark_mid":     ((0.105, 0.090, 0.076), 0.03, 0.84, (0.0, 0.0, 0.0), 0.0),
    "oak_canopy_dark":  ((0.038, 0.076, 0.064), 0.02, 0.86, (0.0, 0.0, 0.0), 0.0),
    "oak_canopy_mid":   ((0.062, 0.118, 0.096), 0.02, 0.82, (0.0, 0.0, 0.0), 0.0),
    "oak_canopy_moon":  ((0.105, 0.168, 0.152), 0.03, 0.78, (0.0, 0.0, 0.0), 0.0),
    "shroud_linen":     ((0.245, 0.250, 0.232), 0.02, 0.90, (0.0, 0.0, 0.0), 0.0),
    "shroud_linen_dk":  ((0.155, 0.162, 0.150), 0.02, 0.92, (0.0, 0.0, 0.0), 0.0),
    "lantern_amber":    ((1.000, 0.720, 0.300), 0.00, 0.15, (1.000, 0.660, 0.220), 3.0),
    "window_warm":      ((0.880, 0.560, 0.220), 0.00, 0.22, (0.850, 0.520, 0.180), 2.1),
    "barrow_vein_glow": ((0.520, 0.820, 0.880), 0.00, 0.18, (0.480, 0.780, 0.860), 2.4),
}
w4.MAT_PRESETS.update(B1_PRESETS)

B1_ASSETS: tuple[str, ...] = (
    "SM_Prop_Hangwood_HollowMill",
    "SM_Foliage_Hangwood_Oak_A",
    "SM_Foliage_Hangwood_Oak_B",
    "SM_Prop_Hangwood_LanternPost",
    "SM_Prop_Hangwood_HookRack",
    "SM_Prop_Barrow_RootPillar",
)


# =====================================================================================================================
# 1. SM_Prop_Hangwood_HollowMill (空磨坊: watermill with stopped wheel, propped millstone & flour sacks)
# =====================================================================================================================
def _sculpt_hollow_mill(b: w4.SculptBuilder) -> None:
    # Stone plinth foundation (approx 3.8m wide x 3.0m deep x 0.65m high)
    b.add_box("Mill_Plinth", Vector((0.0, 0.0, 0.32)), (3.85, 3.05, 0.64), (0, 0, 0), "mill_stone", bevel=0.04)
    for sx in (-1.75, 1.75):
        for sy in (-1.35, 1.35):
            b.add_box(f"Mill_CornerStone_{sx:.1f}_{sy:.1f}", Vector((sx, sy, 0.34)), (0.42, 0.42, 0.68), (0, 0, 0), "mill_stone_hi", bevel=0.03)

    # Lower timber-and-plaster mill walls
    b.add_box("Mill_WallBody", Vector((0.0, 0.0, 1.62)), (3.50, 2.75, 2.00), (0, 0, 0), "mill_plaster", bevel=0.02)

    # Heavy vertical timber corner & bay posts + horizontal beams
    for px in (-1.76, -0.60, 0.60, 1.76):
        for py in (-1.38, 1.38):
            b.add_box(f"Mill_Post_{px:.1f}_{py:.1f}", Vector((px, py, 1.62)), (0.18, 0.18, 2.04), (0, 0, 0), "mill_timber_dark", bevel=0.015)
    for pz in (0.68, 1.66, 2.56):
        b.add_box(f"Mill_BeamF_{pz:.1f}", Vector((0.0, -1.39, pz)), (3.66, 0.16, 0.16), (0, 0, 0), "mill_timber_dark", bevel=0.015)
        b.add_box(f"Mill_BeamB_{pz:.1f}", Vector((0.0, 1.39, pz)), (3.66, 0.16, 0.16), (0, 0, 0), "mill_timber_dark", bevel=0.015)
    for sx in (-1.76, 1.76):
        for pz in (0.68, 2.56):
            b.add_box(f"Mill_BeamS_{sx:.1f}_{pz:.1f}", Vector((sx, 0.0, pz)), (0.16, 2.90, 0.16), (0, 0, 0), "mill_timber_dark", bevel=0.015)

    # Steep gabled shingled roof (2 pitched roof slabs + heavy ridge beam + eaves)
    b.add_box("Mill_RoofF", Vector((0.0, -0.96, 3.32)), (4.20, 2.38, 0.18), (36, 0, 0), "mill_shingle", bevel=0.02)
    b.add_box("Mill_RoofB", Vector((0.0, 0.96, 3.32)), (4.20, 2.38, 0.18), (-36, 0, 0), "mill_shingle", bevel=0.02)
    b.add_box("Mill_Ridge", Vector((0.0, 0.0, 4.02)), (4.26, 0.24, 0.24), (0, 0, 0), "mill_timber_dark", bevel=0.02)
    # Gable triangular fill walls (layered stepped boxes tucked under roof)
    for idx, (z, w) in enumerate(((2.80, 2.50), (3.18, 1.75), (3.54, 1.00), (3.82, 0.42))):
        b.add_box(f"Mill_Gable_{idx}", Vector((0.0, 0.0, z)), (3.46, w, 0.38), (0, 0, 0), "mill_timber_mid", bevel=0.01)

    # Moss cushions along damp roof eaves
    for mx, my, mz in ((-1.4, -1.65, 2.75), (0.8, -1.68, 2.72), (-0.5, 1.62, 2.76), (1.3, 0.1, 4.10)):
        b.add_sphere(f"Mill_RoofMoss_{mx:.1f}_{my:.1f}", Vector((mx, my, mz)), (0.36, 0.24, 0.12), (0, 0, 18), "barrow_moss", subdiv=2)

    # Stone hearth chimney on rear-left corner
    b.add_box("Mill_ChimneyBase", Vector((-1.25, 1.10, 2.40)), (0.72, 0.68, 3.60), (0, 0, 0), "mill_stone", bevel=0.03)
    b.add_box("Mill_ChimneyTop", Vector((-1.25, 1.10, 4.35)), (0.84, 0.80, 0.30), (0, 0, 0), "mill_stone_hi", bevel=0.02)

    # Barred heavy wooden front door (-Y face) with iron cross-bar & warm shuttered slit window
    b.add_box("Mill_DoorFrame", Vector((0.0, -1.42, 1.38)), (1.12, 0.16, 1.56), (0, 0, 0), "mill_timber_dark", bevel=0.015)
    b.add_box("Mill_DoorPlank", Vector((0.0, -1.45, 1.36)), (0.90, 0.10, 1.44), (0, 0, 0), "mill_timber_mid", bevel=0.01)
    b.add_box("Mill_DoorBar", Vector((0.0, -1.52, 1.42)), (0.96, 0.08, 0.12), (0, 0, 0), "iron_dark", bevel=0.01)
    b.add_box("Mill_Step", Vector((0.0, -1.68, 0.16)), (1.28, 0.50, 0.32), (0, 0, 0), "mill_stone_hi", bevel=0.02)
    # Warm refugee-fire slit windows flanking the door
    for wx in (-1.16, 1.16):
        b.add_box(f"Mill_WinFrame_{wx:.1f}", Vector((wx, -1.42, 1.72)), (0.58, 0.14, 0.56), (0, 0, 0), "mill_timber_dark", bevel=0.01)
        b.add_box(f"Mill_WinGlow_{wx:.1f}", Vector((wx, -1.44, 1.72)), (0.42, 0.08, 0.40), (0, 0, 0), "window_warm", bevel=0.005)
        b.add_box(f"Mill_WinMullion_{wx:.1f}", Vector((wx, -1.47, 1.72)), (0.06, 0.06, 0.44), (0, 0, 0), "mill_timber_dark", bevel=0.005)

    # HERO FEATURE: Stopped wooden waterwheel mounted on the +X wall (diameter ~2.35m, moss on lower paddles)
    wheel_center = Vector((2.16, 0.0, 1.36))
    b.add_cone("Mill_WheelAxle", Vector((1.95, 0.0, 1.36)), 0.16, 0.16, 0.72, (0, 90, 0), "iron_dark", segs=10, bevel=0.01)
    # Two outer timber wheel rims (torus in YZ plane -> rotate Y 90 deg)
    for dx in (-0.18, 0.18):
        b.add_torus(f"Mill_WheelRim_{dx:.2f}", wheel_center + Vector((dx, 0.0, 0.0)), 1.06, 0.075, (0, 90, 0), "mill_timber_dark", major_seg=18, minor_seg=8)
        b.add_torus(f"Mill_WheelInnerRim_{dx:.2f}", wheel_center + Vector((dx, 0.0, 0.0)), 0.76, 0.055, (0, 90, 0), "mill_timber_mid", major_seg=16, minor_seg=6)
    # 8 wooden spokes + 12 paddle buckets (stopped mid-turn, moss on the bottom 4 paddles)
    for i in range(8):
        ang = i * (360.0 / 8.0) + 14.0
        b.add_box(f"Mill_Spoke_{i}", wheel_center, (0.12, 2.06, 0.09), (ang, 0, 0), "mill_timber_mid", bevel=0.01)
    for i in range(12):
        rad = math.radians(i * (360.0 / 12.0) + 7.0)
        py = math.cos(rad) * 0.94
        pz = math.sin(rad) * 0.94
        preset = "barrow_moss" if pz < -0.45 else "mill_timber_dark"
        b.add_box(f"Mill_Paddle_{i}", wheel_center + Vector((0.0, py, pz)), (0.44, 0.28, 0.06), (math.degrees(rad), 0, 0), preset, bevel=0.008)

    # Propped cracked millstone (iron hoop partially stripped — Harl's dialogue!) leaning against front-left corner
    b.add_cone("Mill_ProppedStone", Vector((-1.32, -1.66, 0.56)), 0.48, 0.48, 0.18, (76, 0, -18), "mill_stone_hi", segs=14, bevel=0.02)
    b.add_torus("Mill_StoneHoop", Vector((-1.32, -1.66, 0.56)), 0.49, 0.028, (76, 0, -18), "iron_dark", major_seg=16, minor_seg=6)

    # Stacked burlap flour sacks beside front-right wall (Old Wick's counted sacks!)
    for idx, (sx, sy, sz, rot) in enumerate((
        (1.22, -1.68, 0.26, 12), (1.58, -1.62, 0.24, -24), (1.38, -1.64, 0.58, 35)
    )):
        b.add_sphere(f"Mill_Sack_{idx}", Vector((sx, sy, sz)), (0.24, 0.18, 0.26), (0, 0, rot), "burlap_sack", subdiv=2)


# =====================================================================================================================
# 2 & 3. SM_Foliage_Hangwood_Oak_A & _B (垂绳古橡: gnarled moon-oak with hemp ropes & shroud-wrapped bundles)
# =====================================================================================================================
def _add_shroud_bundle(b: w4.SculptBuilder, tag: str, attach_pt: Vector, rope_len: float, lean: Vector) -> None:
    """Adds a chapter2.md-compliant hemp rope & shroud-wrapped cloth bundle hanging straight down from a bough.
    Strictly NO empty nooses, NO faces, NO limbs — wrapped linen cylinder bound with horizontal hemp cord rings."""
    end_pt = attach_pt + Vector((lean.x, lean.y, -rope_len))
    mid_pt = attach_pt.lerp(end_pt, 0.5) + Vector((lean.x * 0.15, lean.y * 0.15, 0.0))
    # Hemp rope from bough knot to bundle top
    b.add_torus(f"{tag}_Knot", attach_pt, 0.075, 0.028, (0, 90, 0), "hemp_rope", major_seg=10, minor_seg=6)
    b.add_tube(f"{tag}_Rope", [attach_pt, mid_pt, end_pt], [0.026, 0.024, 0.026], "hemp_rope", segs=6)
    # Shroud-wrapped cylindrical bundle (tapered linen parcel ~1.15m tall, bound round with 3 hemp cords)
    bundle_top = end_pt
    bundle_bot = end_pt + Vector((0.0, 0.0, -1.08))
    b.add_tube(
        f"{tag}_Shroud",
        [bundle_top, bundle_top + Vector((0, 0, -0.22)), bundle_top + Vector((0, 0, -0.58)),
         bundle_top + Vector((0, 0, -0.90)), bundle_bot],
        [0.08, 0.19, 0.17, 0.12, 0.05],
        "shroud_linen",
        segs=8,
        oval_ratio=0.82,
    )
    for idx, dz in enumerate((-0.20, -0.50, -0.78)):
        b.add_torus(f"{tag}_Bind_{idx}", bundle_top + Vector((0, 0, dz)), 0.175 - idx * 0.018, 0.022, (0, 0, 0), "hemp_frayed", major_seg=10, minor_seg=6)


def _sculpt_hangwood_oak(b: w4.SculptBuilder, tall_variant: bool) -> None:
    h_mul = 1.26 if tall_variant else 1.0
    r_mul = 1.22 if tall_variant else 1.0

    # Flared gnarled buttress roots gripping the earth
    num_roots = 6 if tall_variant else 5
    for i in range(num_roots):
        ang = (2.0 * math.pi * i / num_roots) + (0.25 if tall_variant else 0.0)
        ca, sa = math.cos(ang), math.sin(ang)
        pts = [
            Vector((ca * 0.18 * r_mul, sa * 0.18 * r_mul, 0.85 * h_mul)),
            Vector((ca * 0.55 * r_mul, sa * 0.55 * r_mul, 0.36 * h_mul)),
            Vector((ca * 1.08 * r_mul, sa * 1.08 * r_mul, 0.10)),
            Vector((ca * 1.48 * r_mul, sa * 1.48 * r_mul, -0.02)),
        ]
        b.add_tube(f"Oak_Root_{i}", pts, [0.22 * r_mul, 0.17 * r_mul, 0.12 * r_mul, 0.05], "oak_bark_dark", segs=7)

    # Main twisted gnarled trunk
    trunk_pts = [
        Vector((0.0, 0.0, 0.0)),
        Vector((0.08, -0.06, 0.95 * h_mul)),
        Vector((-0.06, 0.08, 1.95 * h_mul)),
        Vector((0.05, 0.02, 2.85 * h_mul)),
        Vector((0.0, -0.04, 3.65 * h_mul)),
    ]
    trunk_r = [0.46 * r_mul, 0.38 * r_mul, 0.33 * r_mul, 0.28 * r_mul, 0.20 * r_mul]
    b.add_tube("Oak_Trunk", trunk_pts, trunk_r, "oak_bark_dark", segs=9)
    # Moss patches creeping up the damp trunk
    b.add_sphere("Oak_TrunkMoss1", Vector((0.28 * r_mul, -0.18 * r_mul, 0.85 * h_mul)), (0.22, 0.18, 0.34), (0, 0, 20), "barrow_moss", subdiv=2)
    b.add_sphere("Oak_TrunkMoss2", Vector((-0.24 * r_mul, 0.22 * r_mul, 1.55 * h_mul)), (0.20, 0.16, 0.28), (0, 0, -35), "barrow_moss", subdiv=2)

    # Wide crooked overhanging boughs
    bough_specs = [
        (Vector((0.05, 0.02, 2.75 * h_mul)), Vector((1.55 * r_mul, -0.65 * r_mul, 3.15 * h_mul)), Vector((2.35 * r_mul, -0.95 * r_mul, 2.95 * h_mul)), True),
        (Vector((-0.04, 0.06, 2.90 * h_mul)), Vector((-1.45 * r_mul, -0.55 * r_mul, 3.35 * h_mul)), Vector((-2.25 * r_mul, -0.75 * r_mul, 3.10 * h_mul)), True),
        (Vector((0.02, 0.05, 3.10 * h_mul)), Vector((0.35 * r_mul, 1.48 * r_mul, 3.60 * h_mul)), Vector((0.55 * r_mul, 2.15 * r_mul, 3.40 * h_mul)), tall_variant),
        (Vector((0.00, -0.02, 3.35 * h_mul)), Vector((-0.65 * r_mul, 1.15 * r_mul, 3.95 * h_mul)), Vector((-1.10 * r_mul, 1.70 * r_mul, 3.85 * h_mul)), False),
    ]
    for idx, (p0, p1, p2, has_bundle) in enumerate(bough_specs):
        b.add_tube(f"Oak_Bough_{idx}", [p0, p1, p2], [0.22 * r_mul, 0.14 * r_mul, 0.07 * r_mul], "oak_bark_mid", segs=7)
        if has_bundle:
            attach = p1.lerp(p2, 0.35)
            _add_shroud_bundle(b, f"Oak_Bundle_{idx}", attach, rope_len=0.72 * h_mul, lean=Vector((0.02 * idx, -0.02, 0.0)))

    # Layered overhanging moonlit dark canopy clusters (dense canopy silhouette from isometric camera!)
    canopy_clusters = [
        (Vector((0.0, 0.0, 4.35 * h_mul)), (1.55 * r_mul, 1.45 * r_mul, 0.78 * h_mul), "oak_canopy_dark"),
        (Vector((1.35 * r_mul, -0.55 * r_mul, 3.80 * h_mul)), (1.28 * r_mul, 1.12 * r_mul, 0.68 * h_mul), "oak_canopy_mid"),
        (Vector((-1.32 * r_mul, -0.45 * r_mul, 3.92 * h_mul)), (1.25 * r_mul, 1.10 * r_mul, 0.66 * h_mul), "oak_canopy_mid"),
        (Vector((0.40 * r_mul, 1.25 * r_mul, 4.10 * h_mul)), (1.32 * r_mul, 1.18 * r_mul, 0.70 * h_mul), "oak_canopy_dark"),
        (Vector((-0.75 * r_mul, 1.05 * r_mul, 4.35 * h_mul)), (1.15 * r_mul, 1.05 * r_mul, 0.64 * h_mul), "oak_canopy_moon"),
        (Vector((0.25 * r_mul, -0.20 * r_mul, 4.82 * h_mul)), (1.05 * r_mul, 0.98 * r_mul, 0.56 * h_mul), "oak_canopy_moon"),
    ]
    for idx, (cpos, csc, preset) in enumerate(canopy_clusters):
        b.add_sphere(f"Oak_Canopy_{idx}", cpos, csc, (idx * 7, idx * 11, idx * 29), preset, subdiv=2)


# =====================================================================================================================
# 4. SM_Prop_Hangwood_LanternPost (执灯人铁灯杆: forged-iron pole with amber glowing caged lantern)
# =====================================================================================================================
def _sculpt_lantern_post(b: w4.SculptBuilder) -> None:
    # Root-clasped weathered stone plinth
    b.add_cone("Lantern_BaseStone", Vector((0.0, 0.0, 0.16)), 0.36, 0.28, 0.32, (0, 0, 0), "barrow_stone", segs=8, bevel=0.02)
    b.add_sphere("Lantern_Moss", Vector((-0.20, -0.16, 0.12)), (0.18, 0.15, 0.10), (0, 0, 15), "barrow_moss", subdiv=2)

    # Tall forged-iron pole + hemp cord wrap + weathered wooden sign tablet
    b.add_cone("Lantern_Pole", Vector((0.0, 0.0, 1.62)), 0.068, 0.048, 3.00, (0, 0, 0), "iron_dark", segs=8, bevel=0.005)
    for idx, z in enumerate((0.55, 1.40, 2.35)):
        b.add_torus(f"Lantern_Collar_{idx}", Vector((0.0, 0.0, z)), 0.068, 0.022, (0, 0, 0), "hemp_rope", major_seg=10, minor_seg=6)
    b.add_box("Lantern_Tablet", Vector((0.0, -0.09, 1.38)), (0.34, 0.06, 0.44), (4, 0, 0), "mill_timber_mid", bevel=0.008)

    # Curved wrought-iron jib arm extending forward (-Y)
    jib_pts = [
        Vector((0.0, 0.0, 2.75)),
        Vector((0.0, -0.22, 3.08)),
        Vector((0.0, -0.58, 3.16)),
        Vector((0.0, -0.82, 2.98)),
    ]
    b.add_tube("Lantern_JibArm", jib_pts, [0.042, 0.036, 0.032, 0.024], "iron_dark", segs=6)
    b.add_box("Lantern_Brace", Vector((0.0, -0.26, 2.66)), (0.04, 0.56, 0.04), (-38, 0, 0), "iron_dark", bevel=0.005)

    # Short iron suspension chain & hexagonal wrought-iron caged lantern
    lantern_top = Vector((0.0, -0.82, 2.96))
    b.add_chain("Lantern_Chain", [lantern_top, lantern_top + Vector((0.0, 0.0, -0.28))], 0.022, 0.007, "iron_chain")
    lc = Vector((0.0, -0.82, 2.40))
    # Cap, base, glowing amber glass core, and 4 iron cage ribs
    b.add_cone("Lantern_Cap", lc + Vector((0.0, 0.0, 0.25)), 0.22, 0.05, 0.16, (0, 0, 0), "iron_dark", segs=6, bevel=0.006)
    b.add_cone("Lantern_Foot", lc + Vector((0.0, 0.0, -0.24)), 0.12, 0.20, 0.12, (0, 0, 0), "iron_dark", segs=6, bevel=0.006)
    b.add_cone("Lantern_GlassCore", lc, 0.13, 0.15, 0.36, (0, 0, 0), "lantern_amber", segs=6, bevel=0.005)
    for i in range(4):
        ang = math.radians(i * 90.0 + 45.0)
        b.add_box(f"Lantern_Rib_{i}", lc + Vector((math.cos(ang) * 0.16, math.sin(ang) * 0.16, 0.0)), (0.026, 0.026, 0.42), (0, 0, 0), "bronze_tarnished", bevel=0.003)


# =====================================================================================================================
# 5. SM_Prop_Hangwood_HookRack (葛蕾割绳钩壁架: cutting-hook poles, ladder, frayed cut rope coils & tally post)
# =====================================================================================================================
def _sculpt_hook_rack(b: w4.SculptBuilder) -> None:
    # Timber A-frame / wall rack (2.2m wide x 2.1m tall)
    for sx in (-0.98, 0.98):
        b.add_box(f"Rack_Post_{sx:.2f}", Vector((sx, 0.0, 1.05)), (0.14, 0.14, 2.10), (0, 0, 0), "mill_timber_dark", bevel=0.012)
        b.add_box(f"Rack_Foot_{sx:.2f}", Vector((sx, 0.0, 0.07)), (0.18, 0.68, 0.14), (0, 0, 0), "mill_timber_dark", bevel=0.012)
    b.add_box("Rack_TopRail", Vector((0.0, 0.0, 1.94)), (2.26, 0.16, 0.14), (0, 0, 0), "mill_timber_dark", bevel=0.012)
    b.add_box("Rack_MidRail", Vector((0.0, 0.0, 1.02)), (2.06, 0.12, 0.10), (0, 0, 0), "mill_timber_mid", bevel=0.010)
    b.add_box("Rack_RoofCap", Vector((0.0, -0.04, 2.14)), (2.36, 0.62, 0.10), (16, 0, 0), "mill_shingle", bevel=0.012)

    # 3 long iron-hooked rope-cutting poles resting on the rack (Gret's nightly gear)
    for idx, px in enumerate((-0.62, -0.28, 0.06)):
        b.add_cone(f"Rack_Pole_{idx}", Vector((px, -0.10, 1.18)), 0.026, 0.022, 2.28, (-7, 0, 0), "mill_timber_mid", segs=6, bevel=0.003)
        # Curved iron sickle hook at pole tip
        hpts = [
            Vector((px, -0.24, 2.28)),
            Vector((px + 0.06, -0.26, 2.40)),
            Vector((px + 0.16, -0.26, 2.38)),
            Vector((px + 0.18, -0.25, 2.26)),
        ]
        b.add_tube(f"Rack_Hook_{idx}", hpts, [0.020, 0.018, 0.014, 0.008], "iron_dark", segs=6)

    # Wooden climbing ladder leaning on the right side of the rack
    for lx in (0.44, 0.86):
        b.add_box(f"Rack_LadSide_{lx:.2f}", Vector((lx, -0.28, 1.02)), (0.06, 0.07, 2.18), (-14, 0, 0), "mill_timber_mid", bevel=0.006)
    for r in range(6):
        rz = 0.24 + r * 0.30
        ry = -0.52 + r * 0.075
        b.add_box(f"Rack_LadRung_{r}", Vector((0.65, ry, rz)), (0.44, 0.045, 0.045), (-14, 0, 0), "mill_timber_dark", bevel=0.005)

    # Coils of cut, frayed hemp rope stacked on the ground (chapter2.md: cut rope ends on the ground!)
    for idx, (cx, cy, cz) in enumerate(((-0.56, -0.36, 0.06), (-0.52, -0.34, 0.13), (-0.18, -0.40, 0.05))):
        b.add_torus(f"Rack_RopeCoil_{idx}", Vector((cx, cy, cz)), 0.19 - idx * 0.02, 0.035, (0, 0, idx * 25), "hemp_frayed", major_seg=14, minor_seg=6)

    # Tam's notched tally post beside the left upright
    b.add_box("Rack_TallyPost", Vector((-1.18, -0.12, 0.72)), (0.14, 0.14, 1.44), (0, 0, 8), "mill_timber_mid", bevel=0.010)
    for n in range(7):
        b.add_box(f"Rack_Notch_{n}", Vector((-1.18, -0.20, 0.42 + n * 0.13)), (0.11, 0.02, 0.016), (0, 0, 8), "hemp_frayed", bevel=0.002)


# =====================================================================================================================
# 6. SM_Prop_Barrow_RootPillar (根冢垂根石柱: damp subterranean crypt stone pillar strangled by gnarled roots & Well-Ring)
# =====================================================================================================================
def _sculpt_barrow_root_pillar(b: w4.SculptBuilder) -> None:
    # Stepped octagonal crypt plinth & capital (~3.6m tall)
    b.add_cone("Pillar_Plinth", Vector((0.0, 0.0, 0.24)), 0.74, 0.62, 0.48, (0, 0, 22.5), "barrow_stone", segs=8, bevel=0.025)
    b.add_cone("Pillar_Shaft", Vector((0.0, 0.0, 1.82)), 0.50, 0.46, 2.76, (0, 0, 22.5), "barrow_stone", segs=8, bevel=0.020)
    b.add_cone("Pillar_Capital", Vector((0.0, 0.0, 3.36)), 0.54, 0.76, 0.46, (0, 0, 22.5), "barrow_stone_hi", segs=8, bevel=0.025)

    # Beaten silver Well-Ring (井环) emblem carved & inset on the front (-Y) face — chapter2.md §1 compliant!
    b.add_torus("Pillar_WellRing", Vector((0.0, -0.49, 1.82)), 0.24, 0.035, (90, 0, 0), "silver_metal", major_seg=18, minor_seg=8)
    b.add_torus("Pillar_WellRingGlow", Vector((0.0, -0.47, 1.82)), 0.19, 0.018, (90, 0, 0), "barrow_vein_glow", major_seg=16, minor_seg=6)

    # 4 thick gnarled oak roots spiraling down from the ceiling capital and flaring across the plinth
    for i in range(4):
        base_ang = i * (math.pi * 0.5) + 0.35
        pts = []
        rads = []
        for step in range(8):
            t = step / 7.0
            ang = base_ang + t * 1.45
            z = 3.58 - t * 3.55
            rad_out = (0.56 + 0.22 * math.sin(t * math.pi)) if t < 0.82 else (0.72 + (t - 0.82) * 2.2)
            pts.append(Vector((math.cos(ang) * rad_out, math.sin(ang) * rad_out, max(0.02, z))))
            rads.append(0.14 - 0.04 * abs(t - 0.5))
        b.add_tube(f"Pillar_Root_{i}", pts, rads, "barrow_root" if i % 2 == 0 else "barrow_root_hi", segs=7)

    # Damp bioluminescent moss cushions tucked into root crooks
    for mx, my, mz in ((0.44, -0.30, 0.58), (-0.42, -0.34, 1.24), (0.38, 0.36, 2.65)):
        b.add_sphere(f"Pillar_Moss_{mx:.2f}", Vector((mx, my, mz)), (0.20, 0.16, 0.12), (0, 0, 20), "barrow_moss", subdiv=2)


# =====================================================================================================================
# Generic Static Asset Pipeline Runner (2K Cycles PBR + Outline Hull + LOD1 + Sockets + Preview)
# =====================================================================================================================
def forge_static_b1_asset(
    asset_id: str,
    category: str,
    out_dir: Path,
    palette: str,
    outline_cls: str,
    game_ids: list[str],
    sockets: list[dict[str, Any]],
    sculpt_fn,
    notes: str,
    size: int,
    samples: int,
    device: str = "auto",
    max_tris: int = 5600,
    bump_scale: float = 28.0,
) -> dict[str, Any]:
    pbr_ship.reset_scene()
    pbr_ship.configure_cycles_metal(samples=samples, device_pref=device)

    builder = w4.SculptBuilder(None, None)
    sculpt_fn(builder)
    obj = builder.join_all(name=asset_id)

    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    min_z = min((obj.matrix_world @ Vector(c)).z for c in obj.bound_box)
    if abs(min_z) > 1e-4:
        obj.location.z -= min_z
        bpy.ops.object.transform_apply(location=True, rotation=False, scale=False)

    cur_tris = pbr_ship._tri_count(obj)
    if cur_tris > max_tris:
        mod = obj.modifiers.new("DecimateLOD0", "DECIMATE")
        mod.ratio = max(0.35, min(1.0, float(max_tris - 400) / float(cur_tris)))
        bpy.ops.object.modifier_apply(modifier=mod.name)

    w4._smart_uv_unwrap(obj)

    mat_name = f"MI_AF_PBR_{asset_id}"
    src_mat = w4.build_w4_pbr_source_material(mat_name, bump_scale=bump_scale, bump_strength=0.28)
    obj.data.materials.clear()
    obj.data.materials.append(src_mat)

    pbr_ship.bake_pbr_maps(obj, asset_id, size=size)
    lod0_body_tris = pbr_ship._tri_count(obj)

    lod1_obj = obj.copy()
    lod1_obj.data = obj.data.copy()
    lod1_obj.name = f"{asset_id}_LOD1"
    bpy.context.scene.collection.objects.link(lod1_obj)

    width_cm = float(kit_outline.WIDTH_CM[outline_cls])
    outline_px = float(kit_outline.SCREEN_PX_1080[outline_cls])
    outline_mat = w4._make_outline_mat()
    kit_outline.bake_hull(obj, width_cm / 100.0, toon_material=src_mat, outline_material=outline_mat)
    lod0_total_tris = pbr_ship._tri_count(obj)
    lod0_outline_tris = max(0, lod0_total_tris - lod0_body_tris)
    bounds_cm = pbr_ship._world_bounds_ue_cm(obj)

    export_objs = [obj]
    for sock in sockets:
        emp = bpy.data.objects.new(f"SOCKET_{sock['name']}", None)
        lx, ly, lz = sock["locCm"]
        emp.location = (lx / 100.0, -ly / 100.0, lz / 100.0)
        bpy.context.scene.collection.objects.link(emp)
        emp.parent = obj
        export_objs.append(emp)

    out_dir.mkdir(parents=True, exist_ok=True)
    fbx_lod0 = out_dir / f"{asset_id}.fbx"
    bpy.ops.object.select_all(action="DESELECT")
    for o in export_objs:
        o.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.export_scene.fbx(filepath=str(fbx_lod0), object_types={"MESH", "EMPTY"}, bake_anim=False, **pbr_ship.FBX_SETTINGS)

    bpy.ops.object.select_all(action="DESELECT")
    lod1_obj.select_set(True)
    bpy.context.view_layer.objects.active = lod1_obj
    dec1 = lod1_obj.modifiers.new("DecimateLOD1", "DECIMATE")
    dec1.ratio = 0.44
    bpy.ops.object.modifier_apply(modifier=dec1.name)
    lod1_body_tris = pbr_ship._tri_count(lod1_obj)
    kit_outline.bake_hull(lod1_obj, width_cm / 100.0, toon_material=src_mat, outline_material=outline_mat)
    lod1_outline_tris = max(0, pbr_ship._tri_count(lod1_obj) - lod1_body_tris)

    fbx_lod1 = out_dir / f"{asset_id}_LOD1.fbx"
    bpy.ops.object.select_all(action="DESELECT")
    lod1_obj.select_set(True)
    bpy.context.view_layer.objects.active = lod1_obj
    bpy.ops.export_scene.fbx(filepath=str(fbx_lod1), object_types={"MESH"}, bake_anim=False, **pbr_ship.FBX_SETTINGS)

    height_cm = round(max(10.0, bounds_cm["max"][2] - min(0.0, bounds_cm["min"][2])), 1)
    rel_dir = out_dir.relative_to(EXPORT_DIR).as_posix()
    print(
        f"[forge_b1_hangwood] Shipped {asset_id}: LOD0={lod0_body_tris}+{lod0_outline_tris}h, "
        f"LOD1={lod1_body_tris}+{lod1_outline_tris}h, heightCm={height_cm}",
        flush=True,
    )

    prefix = f"T_AF_PBR_{asset_id}"
    return {
        "boundsCm": bounds_cm,
        "category": category,
        "fbx": f"{rel_dir}/{asset_id}.fbx",
        "gameIds": list(game_ids),
        "heightCm": height_cm,
        "kind": "StaticMesh",
        "lods": [
            {
                "asset": f"{asset_id}_LOD1",
                "fbx": f"{rel_dir}/{asset_id}_LOD1.fbx",
                "index": 1,
                "screenSize": 0.25,
                "triangles": {"outline": lod1_outline_tris, "toon": lod1_body_tris},
            }
        ],
        "materialSlots": [
            {"index": 0, "name": mat_name, "palette": palette, "parent": "M_AF_StylizedPBR"},
            {
                "class": outline_cls,
                "index": 1,
                "name": "M_AF_Outline",
                "outlineMix": 0.4,
                "outlinePx1080": outline_px,
                "palette": palette,
                "parent": "M_AF_Outline",
                "widthCm": width_cm,
            },
        ],
        "notes": notes,
        "outline": {"class": outline_cls, "outlinePx1080": outline_px, "widthCm": width_cm},
        "pbrTextures": {
            "baseColor": {"file": f"Textures/{prefix}_BC.png", "name": f"{prefix}_BC", "srgb": True},
            "emissive": {"file": f"Textures/{prefix}_E.png", "name": f"{prefix}_E", "srgb": True},
            "normal": {"file": f"Textures/{prefix}_N.png", "name": f"{prefix}_N", "srgb": False},
            "orm": {"file": f"Textures/{prefix}_ORM.png", "name": f"{prefix}_ORM", "srgb": False},
            "size": size,
        },
        "previews": [f"../Previews/{asset_id}/preview.png"],
        "scale": 1.0,
        "sockets": sockets,
        "triangles": {"outline": lod0_outline_tris, "toon": lod0_body_tris},
    }


def parse_args() -> argparse.Namespace:
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--asset", action="append", default=[])
    ap.add_argument("--size", type=int, default=2048)
    ap.add_argument("--samples", type=int, default=8)
    ap.add_argument("--device", choices=("auto", "metal", "cpu"), default="auto")
    ap.add_argument("--render-previews", action="store_true")
    ap.add_argument("--preview-samples", type=int, default=16)
    ap.add_argument("--no-manifest", action="store_true")
    return ap.parse_args(argv)


def main() -> int:
    args = parse_args()
    targets = args.asset or list(B1_ASSETS)

    specs: dict[str, dict[str, Any]] = {
        "SM_Prop_Hangwood_HollowMill": dict(
            category="Props", out_dir=PROPS_DIR, palette="Props_Hangwood", outline_cls="decor",
            game_ids=["setpiece_hollow_mill"],
            sockets=[{"name": "fx_chimney", "locCm": [-125.0, 110.0, 445.0], "rotDeg": [0, 0, 0]}],
            sculpt_fn=_sculpt_hollow_mill,
            notes="Phase B1 Hollow Mill watermill hub centerpiece (chapter2.md §3.1): stopped mossy waterwheel, propped millstone & flour sacks.",
            max_tris=5800, bump_scale=24.0,
        ),
        "SM_Foliage_Hangwood_Oak_A": dict(
            category="Foliage", out_dir=FOLIAGE_DIR, palette="Foliage_Hangwood", outline_cls="decor",
            game_ids=["tree_forest"],
            sockets=[],
            sculpt_fn=lambda b: _sculpt_hangwood_oak(b, tall_variant=False),
            notes="Phase B1 Hanging Wood Moon-Oak A (chapter2.md §1): gnarled oak with draped hemp ropes & shroud-wrapped bundles (no empty nooses).",
            max_tris=5200, bump_scale=30.0,
        ),
        "SM_Foliage_Hangwood_Oak_B": dict(
            category="Foliage", out_dir=FOLIAGE_DIR, palette="Foliage_Hangwood", outline_cls="decor",
            game_ids=["tree_forest_tall"],
            sockets=[],
            sculpt_fn=lambda b: _sculpt_hangwood_oak(b, tall_variant=True),
            notes="Phase B1 Hanging Wood Towering Moon-Oak / Mother Gallows-Oak B: massive buttress roots, double boughs & shroud-wrapped bundles.",
            max_tris=5800, bump_scale=28.0,
        ),
        "SM_Prop_Hangwood_LanternPost": dict(
            category="Props", out_dir=PROPS_DIR, palette="Props_Hangwood", outline_cls="interactive",
            game_ids=["hangwood_lantern_post"],
            sockets=[{"name": "fx_lantern", "locCm": [0.0, -82.0, 240.0], "rotDeg": [0, 0, 0]}],
            sculpt_fn=_sculpt_lantern_post,
            notes="Phase B1 Lamp-Bearer forged-iron lantern pole with warm amber caged lantern for Lantern Row, Chantry & Dark Lantern.",
            max_tris=3800, bump_scale=36.0,
        ),
        "SM_Prop_Hangwood_HookRack": dict(
            category="Props", out_dir=PROPS_DIR, palette="Props_Hangwood", outline_cls="decor",
            game_ids=["hangwood_hook_rack"],
            sockets=[],
            sculpt_fn=_sculpt_hook_rack,
            notes="Phase B1 Gret's cutting-hook wall rack (chapter2.md §3.1): iron hook poles, wooden ladder, cut frayed rope coils & 40-notch tally post.",
            max_tris=4200, bump_scale=34.0,
        ),
        "SM_Prop_Barrow_RootPillar": dict(
            category="Props", out_dir=PROPS_DIR, palette="Props_Hangwood", outline_cls="decor",
            game_ids=["barrow_root_pillar"],
            sockets=[],
            sculpt_fn=_sculpt_barrow_root_pillar,
            notes="Phase B1 Root Barrow subterranean pillar: damp crypt stone column strangled by gnarled oak roots with silver Well-Ring relief.",
            max_tris=4600, bump_scale=30.0,
        ),
    }

    shipped: dict[str, Any] = {}
    for aid in targets:
        if aid not in specs:
            raise SystemExit(f"Unknown Phase B1 asset: {aid}")
        sp = specs[aid]
        entry = forge_static_b1_asset(
            asset_id=aid,
            size=args.size,
            samples=args.samples,
            device=args.device,
            **sp,
        )
        shipped[aid] = entry
        if args.render_previews:
            w4.render_w4_preview(aid, entry, samples=args.preview_samples)

    if not args.no_manifest:
        with open(MANIFEST_PATH, encoding="utf-8") as f:
            latest = json.load(f)
        latest.setdefault("assets", {}).update(shipped)
        gids = latest.setdefault("gameIds", {})
        for aid, entry in shipped.items():
            for gid in entry.get("gameIds", []):
                gids[gid] = aid
        tmp = MANIFEST_PATH.with_suffix(".json.tmp")
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(latest, f, indent=1, sort_keys=True, ensure_ascii=True)
            f.write("\n")
        os.replace(tmp, MANIFEST_PATH)
        print(f"[forge_b1_hangwood] Updated manifest.json with {len(shipped)} Phase B1 2K PBR assets", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
