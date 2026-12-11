#!/usr/bin/env python3
"""Phase B2 Chapter 3 Anvil Mountains Bespoke 3D Asset Forge (`unreal/Art/pipeline/forge_b2_mountain.py`).

Local offline headless Blender Cycles sculpt, skinning, 2K PBR baking, LOD1, M_AF_Outline inverted hull,
studio preview render, and manifest registration for 7 flagship Chapter 3 Anvil Mountains assets:
  - SM_Foliage_Mountain_SnowPine       (积雪冷杉松树: layered snow-laden alpine conifer)
  - SM_Rock_Mountain_SlateOutcrop      (覆雪板岩墙/巨石: angular alpine slate crags with snow ledges & iron veins)
  - SM_Prop_Mountain_DwarfForge        (矮人锻炉营地棚: rune-carved stone forge shelter, blazing hearth & chained anvil)
  - SM_Prop_Mountain_DwarfStatue       (矮人王布鲁恩石像: 3.8m armored dwarven war-king holding runic warhammer)
  - SM_Prop_Mountain_CollapsedPillar   (坍塌矮人桥墩: carved dwarven relief pillar with iron chains & snow drift)
  - SK_Mon_Gargoyle                    (石像鬼: winged horned dark-granite gargoyle on SK_Mon_RisenFootman SKEL_Human)
  - SK_Mon_StoneGolem                  (石魔像/山岭巨魔/铁甲守卫: chained granite & molten-core colossus on SK_Mon_Valdras SKEL_Human)

Run under headless Blender:
    blender --background --python unreal/Art/pipeline/forge_b2_mountain.py -- --size 2048 --samples 8 --render-previews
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
ROCKS_DIR = EXPORT_DIR / "Rocks"
MANIFEST_PATH = EXPORT_DIR / "manifest.json"
BLENDER_KIT = ART_DIR / "blender"
for p in (str(BLENDER_KIT), str(HERE)):
    if p not in sys.path:
        sys.path.insert(0, p)

import forge_w4_chapter2 as w4  # noqa: E402
import forge_b1_hangwood as b1  # noqa: E402

B2_PRESETS: dict[str, tuple[tuple[float, float, float], float, float, tuple[float, float, float], float]] = {
    "pine_bark":       ((0.088, 0.062, 0.045), 0.03, 0.88, (0.0, 0.0, 0.0), 0.0),
    "pine_needle_dk":  ((0.032, 0.082, 0.058), 0.02, 0.84, (0.0, 0.0, 0.0), 0.0),
    "pine_needle_mid": ((0.052, 0.125, 0.088), 0.02, 0.80, (0.0, 0.0, 0.0), 0.0),
    "alpine_snow":     ((0.680, 0.745, 0.820), 0.02, 0.64, (0.0, 0.0, 0.0), 0.0),
    "slate_dark":      ((0.095, 0.112, 0.138), 0.06, 0.74, (0.0, 0.0, 0.0), 0.0),
    "slate_mid":       ((0.175, 0.198, 0.232), 0.06, 0.68, (0.0, 0.0, 0.0), 0.0),
    "slate_light":     ((0.295, 0.322, 0.365), 0.08, 0.62, (0.0, 0.0, 0.0), 0.0),
    "dwarf_bronze":    ((0.520, 0.360, 0.140), 0.90, 0.28, (0.0, 0.0, 0.0), 0.0),
    "dwarf_steel":     ((0.360, 0.400, 0.460), 0.92, 0.26, (0.0, 0.0, 0.0), 0.0),
    "forge_ember":     ((1.000, 0.420, 0.080), 0.00, 0.16, (1.000, 0.380, 0.060), 3.0),
    "frost_eye_glow":  ((0.520, 0.880, 1.000), 0.00, 0.16, (0.480, 0.860, 1.000), 2.8),
    "gargoyle_stone":  ((0.125, 0.138, 0.165), 0.10, 0.68, (0.0, 0.0, 0.0), 0.0),
}
w4.MAT_PRESETS.update(B2_PRESETS)

B2_ASSETS: tuple[str, ...] = (
    "SM_Foliage_Mountain_SnowPine",
    "SM_Rock_Mountain_SlateOutcrop",
    "SM_Prop_Mountain_DwarfForge",
    "SM_Prop_Mountain_DwarfStatue",
    "SM_Prop_Mountain_CollapsedPillar",
    "SK_Mon_Gargoyle",
    "SK_Mon_StoneGolem",
)


# 1. SM_Foliage_Mountain_SnowPine
def _sculpt_snow_pine(b: w4.SculptBuilder) -> None:
    b.add_cone("Pine_Trunk", Vector((0.0, 0.0, 2.35)), 0.32, 0.08, 4.70, (0, 0, 0), "pine_bark", segs=8, bevel=0.01)
    for i in range(4):
        ang = i * (math.pi * 0.5) + 0.3
        b.add_tube(f"Pine_Root_{i}", [Vector((0, 0, 0.45)), Vector((math.cos(ang) * 0.68, math.sin(ang) * 0.68, 0.02))], [0.14, 0.05], "pine_bark", segs=6)
    tiers = [
        (1.65, 1.85, 0.32, 1.45, "pine_needle_dk"),
        (2.55, 1.55, 0.28, 1.35, "pine_needle_mid"),
        (3.40, 1.24, 0.22, 1.22, "pine_needle_dk"),
        (4.18, 0.92, 0.14, 1.08, "pine_needle_mid"),
        (4.92, 0.58, 0.04, 0.96, "pine_needle_dk"),
    ]
    for idx, (z, r1, r2, h, preset) in enumerate(tiers):
        b.add_cone(f"Pine_Tier_{idx}", Vector((0.0, 0.0, z)), r1, r2, h, (0, 0, idx * 24), preset, segs=9, bevel=0.02)
        # Crisp snow cap resting on each pine tier shoulder
        b.add_cone(f"Pine_Snow_{idx}", Vector((0.0, 0.0, z + h * 0.24)), r1 * 0.84, r2 * 0.92, h * 0.52, (0, 0, idx * 24 + 12), "alpine_snow", segs=9, bevel=0.02)


# 2. SM_Rock_Mountain_SlateOutcrop
def _sculpt_slate_outcrop(b: w4.SculptBuilder) -> None:
    slabs = [
        ("Slate_Main",  Vector((0.0, 0.0, 1.05)),   (1.45, 1.22, 2.10), (8, -6, 15),  "slate_dark"),
        ("Slate_Left",  Vector((-0.78, 0.22, 0.72)), (1.05, 0.96, 1.44), (-10, 14, -22), "slate_mid"),
        ("Slate_Right", Vector((0.76, -0.18, 0.80)), (0.98, 1.04, 1.60), (6, 12, 34),  "slate_dark"),
        ("Slate_Front", Vector((0.12, -0.68, 0.44)), (1.12, 0.74, 0.88), (18, -5, -8), "slate_light"),
        ("Slate_Spire", Vector((-0.18, 0.34, 1.68)), (0.72, 0.64, 1.35), (-6, -12, 42), "slate_mid"),
    ]
    for name, pos, sz, rot, preset in slabs:
        b.add_box(name, pos, sz, rot, preset, bevel=0.06)
    # Snowdrifts settled on upper rock ledges
    for idx, (pos, sc) in enumerate((
        (Vector((0.0, 0.02, 2.08)), (0.72, 0.58, 0.16)),
        (Vector((-0.76, 0.22, 1.42)), (0.52, 0.44, 0.14)),
        (Vector((0.74, -0.16, 1.58)), (0.48, 0.46, 0.14)),
    )):
        b.add_sphere(f"Slate_Snow_{idx}", pos, sc, (0, 0, idx * 28), "alpine_snow", subdiv=2)


# 3. SM_Prop_Mountain_DwarfForge (矮人锻炉营地棚 + 锁链铁砧)
def _sculpt_dwarf_forge(b: w4.SculptBuilder) -> None:
    # Stepped dwarven stone dais & rear hearth wall
    b.add_box("Forge_Plinth", Vector((0.0, 0.0, 0.20)), (4.00, 3.20, 0.40), (0, 0, 0), "slate_dark", bevel=0.04)
    b.add_box("Forge_BackWall", Vector((0.0, 1.15, 1.65)), (3.60, 0.62, 2.50), (0, 0, 0), "slate_mid", bevel=0.04)
    # Heavy stone-and-bronze corner pillars supporting sloped iron roof
    for sx in (-1.68, 1.68):
        for sy in (-1.22, 1.15):
            b.add_box(f"Forge_Col_{sx:.1f}_{sy:.1f}", Vector((sx, sy, 1.60)), (0.36, 0.36, 2.60), (0, 0, 0), "slate_dark", bevel=0.03)
            b.add_box(f"Forge_Band_{sx:.1f}_{sy:.1f}", Vector((sx, sy, 2.62)), (0.44, 0.44, 0.18), (0, 0, 0), "dwarf_bronze", bevel=0.015)
    # Heavy angular dwarven iron-plated roof + snow drift
    b.add_box("Forge_Roof", Vector((0.0, 0.0, 3.04)), (4.30, 3.45, 0.26), (10, 0, 0), "iron_dark", bevel=0.03)
    b.add_box("Forge_RoofTrim", Vector((0.0, -1.68, 2.74)), (4.34, 0.16, 0.24), (0, 0, 0), "dwarf_bronze", bevel=0.015)
    b.add_sphere("Forge_RoofSnow", Vector((-0.65, 0.45, 3.22)), (1.35, 0.92, 0.18), (10, 0, 8), "alpine_snow", subdiv=2)
    # Blazing stone hearth & chimney at rear center
    b.add_box("Forge_Hearth", Vector((0.0, 0.68, 0.92)), (1.48, 0.96, 1.05), (0, 0, 0), "slate_light", bevel=0.03)
    b.add_box("Forge_EmberBed", Vector((0.0, 0.56, 1.48)), (1.06, 0.66, 0.20), (0, 0, 0), "forge_ember", bevel=0.02)
    b.add_box("Forge_Chimney", Vector((0.0, 1.08, 3.65)), (1.12, 0.94, 2.10), (0, 0, 0), "slate_dark", bevel=0.04)
    # Iconic Chained Anvil centerpiece on front plinth
    b.add_box("Forge_AnvilBase", Vector((0.0, -0.58, 0.62)), (0.72, 0.52, 0.44), (0, 0, 0), "iron_dark", bevel=0.02)
    b.add_box("Forge_AnvilTop", Vector((0.0, -0.58, 0.98)), (1.10, 0.48, 0.28), (0, 0, 0), "dwarf_steel", bevel=0.02)
    b.add_cone("Forge_AnvilHorn", Vector((0.72, -0.58, 0.98)), 0.18, 0.04, 0.46, (0, 90, 0), "dwarf_steel", segs=8, bevel=0.01)
    # Heavy chains tethering the anvil to front pillars ("锁砧山"!)
    for sx in (-1.0, 1.0):
        b.add_chain(f"Forge_Chain_{int(sx)}", [Vector((sx * 1.56, -1.16, 2.25)), Vector((sx * 0.95, -0.88, 1.42)), Vector((sx * 0.42, -0.58, 0.96))], 0.042, 0.014, "iron_chain")


# 4. SM_Prop_Mountain_DwarfStatue (矮人王布鲁恩石像)
def _sculpt_dwarf_statue(b: w4.SculptBuilder) -> None:
    b.add_box("Stat_Base", Vector((0.0, 0.0, 0.36)), (1.76, 1.52, 0.72), (0, 0, 0), "slate_dark", bevel=0.04)
    b.add_box("Stat_Plaque", Vector((0.0, -0.78, 0.38)), (0.96, 0.08, 0.40), (0, 0, 0), "dwarf_bronze", bevel=0.01)
    # Armored stout legs & cloak
    for sx in (-0.30, 0.30):
        b.add_box(f"Stat_Leg_{sx:.1f}", Vector((sx, 0.0, 1.24)), (0.44, 0.48, 1.06), (0, 0, 0), "slate_mid", bevel=0.04)
    b.add_box("Stat_Torso", Vector((0.0, 0.02, 2.22)), (1.24, 0.76, 1.12), (0, 0, 0), "slate_light", bevel=0.05)
    for sx in (-0.72, 0.72):
        b.add_sphere(f"Stat_Pauldron_{sx:.1f}", Vector((sx, 0.0, 2.66)), (0.38, 0.40, 0.32), (0, 0, 0), "slate_mid", subdiv=2)
        b.add_box(f"Stat_Arm_{sx:.1f}", Vector((sx * 0.85, -0.22, 2.08)), (0.34, 0.36, 0.84), (18, sx * 10, 0), "slate_mid", bevel=0.03)
    # Crowned helmet & carved stone beard
    b.add_sphere("Stat_Head", Vector((0.0, -0.04, 3.06)), (0.38, 0.40, 0.44), (0, 0, 0), "slate_light", subdiv=2)
    b.add_cone("Stat_Crown", Vector((0.0, -0.04, 3.44)), 0.38, 0.44, 0.24, (0, 0, 22.5), "dwarf_bronze", segs=8, bevel=0.015)
    b.add_cone("Stat_Beard", Vector((0.0, -0.34, 2.52)), 0.36, 0.14, 0.78, (180, 0, 0), "slate_mid", segs=6, bevel=0.02)
    # Giant vertical dwarven warhammer held before the king
    b.add_cone("Stat_Haft", Vector((0.0, -0.58, 1.72)), 0.06, 0.06, 2.00, (0, 0, 0), "iron_dark", segs=8, bevel=0.005)
    b.add_box("Stat_HammerHead", Vector((0.0, -0.58, 1.18)), (0.86, 0.46, 0.50), (0, 0, 0), "dwarf_steel", bevel=0.03)
    b.add_sphere("Stat_SnowCap", Vector((0.0, 0.08, 3.56)), (0.44, 0.36, 0.10), (0, 0, 0), "alpine_snow", subdiv=2)


# 5. SM_Prop_Mountain_CollapsedPillar (坍塌矮人桥墩)
def _sculpt_collapsed_pillar(b: w4.SculptBuilder) -> None:
    b.add_box("Bridge_PierBase", Vector((0.0, 0.0, 0.36)), (1.90, 1.70, 0.72), (0, 0, 0), "slate_dark", bevel=0.05)
    b.add_box("Bridge_PierShaft", Vector((0.0, 0.0, 1.56)), (1.36, 1.24, 1.84), (0, 0, 0), "slate_mid", bevel=0.04)
    b.add_box("Bridge_BronzeBand", Vector((0.0, 0.0, 1.62)), (1.44, 1.32, 0.22), (0, 0, 0), "dwarf_bronze", bevel=0.015)
    # Broken jagged top deck slab tilted into the snow
    b.add_box("Bridge_BrokenDeck", Vector((0.42, -0.18, 2.58)), (2.10, 1.44, 0.36), (-8, 18, 6), "slate_light", bevel=0.04)
    b.add_box("Bridge_FallenBlock", Vector((-1.25, -0.68, 0.34)), (0.98, 0.84, 0.68), (12, -16, 28), "slate_mid", bevel=0.04)
    b.add_chain("Bridge_Chain", [Vector((1.24, -0.22, 2.24)), Vector((1.48, -0.35, 1.48)), Vector((1.38, -0.45, 0.68))], 0.042, 0.014, "iron_chain")
    b.add_sphere("Bridge_Snow", Vector((0.18, -0.10, 2.80)), (0.86, 0.62, 0.14), (0, 16, 0), "alpine_snow", subdiv=2)


# 6. SK_Mon_Gargoyle (石像鬼: winged horned dark-granite gargoyle on SKEL_Human)
def _regrade_gargoyle_base(body: bpy.types.Object) -> None:
    w4._strip_outline_slot(body)
    w4._fill_mesh_preset(body.data, "gargoyle_stone")


def _sculpt_gargoyle(b: w4.SculptBuilder) -> None:
    chest = b.bone_pos("spine_02", 0.5)
    head = b.bone_pos("head", 0.5)
    hand_l = b.bone_pos("hand_l", 0.5)
    hand_r = b.bone_pos("hand_r", 0.5)

    # Swept sculpted stone bat-wings mounted to spine_02 with tapered webbed ribs
    for side in (-1.0, 1.0):
        w_root = chest + Vector((side * 0.14, 0.14, 0.14))
        w_top = chest + Vector((side * 0.72, 0.36, 0.68))
        w_tip = chest + Vector((side * 1.15, 0.48, 0.24))
        w_mid = chest + Vector((side * 0.78, 0.34, -0.18))
        w_in = chest + Vector((side * 0.38, 0.24, -0.24))
        b.add_tube(f"Garg_WingArm_{int(side)}", [w_root, w_top, w_tip], [0.068, 0.052, 0.022], "slate_dark", weights={"spine_02": 1.0}, segs=7)
        b.add_tube(f"Garg_WingRib1_{int(side)}", [w_top, w_mid], [0.044, 0.016], "slate_dark", weights={"spine_02": 1.0}, segs=6)
        b.add_tube(f"Garg_WingRib2_{int(side)}", [w_top, w_in], [0.038, 0.014], "slate_dark", weights={"spine_02": 1.0}, segs=6)
        # Sleek tapered stone wing membranes tucked flush along the ribs
        b.add_cone(f"Garg_WingMemA_{int(side)}", w_root.lerp(w_top, 0.58) + Vector((0, 0.02, -0.22)), 0.38, 0.08, 0.62, (168, side * 26, side * -18), "gargoyle_stone", weights={"spine_02": 1.0}, segs=4, bevel=0.01)
        b.add_cone(f"Garg_WingMemB_{int(side)}", w_top.lerp(w_tip, 0.45) + Vector((0, 0.02, -0.22)), 0.34, 0.06, 0.64, (166, side * -28, side * -22), "slate_mid", weights={"spine_02": 1.0}, segs=4, bevel=0.01)
        # Swept demonic stone horns & recessed glowing frost eyes under stone brow
        b.add_tube(f"Garg_Horn_{int(side)}", [head + Vector((side * 0.09, -0.02, 0.10)), head + Vector((side * 0.20, 0.14, 0.28)), head + Vector((side * 0.26, 0.28, 0.42))], [0.046, 0.030, 0.010], "slate_dark", weights={"head": 1.0}, segs=6)
        b.add_sphere(f"Garg_Eye_{int(side)}", head + Vector((side * 0.052, -0.105, 0.035)), (0.022, 0.016, 0.014), (0, 0, 0), "frost_eye_glow", weights={"head": 1.0}, subdiv=2)
        # Jagged granite shoulder plates
        b.add_box(f"Garg_Shoulder_{int(side)}", chest + Vector((side * 0.28, 0.0, 0.18)), (0.24, 0.24, 0.18), (0, side * 18, 0), "slate_light", weights={"spine_02": 1.0}, bevel=0.02)
    b.add_box("Garg_Brow", head + Vector((0.0, -0.10, 0.075)), (0.19, 0.07, 0.045), (0, 0, 0), "slate_dark", weights={"head": 1.0}, bevel=0.008)

    # Clawed granite talons on both hands
    for tag, hp, bone in (("L", hand_l, "hand_l"), ("R", hand_r, "hand_r")):
        for ci in (-1, 0, 1):
            b.add_cone(f"Garg_Claw_{tag}_{ci}", hp + Vector((ci * 0.04, -0.08, -0.12)), 0.022, 0.005, 0.18, (165, 0, 0), "slate_dark", weights={bone: 1.0}, segs=5, bevel=0.002)


# 7. SK_Mon_StoneGolem (石魔像 / 山岭巨魔 / 铁甲守卫: chained alpine-granite colossus w/ molten forge core)
def _regrade_golem_base(body: bpy.types.Object) -> None:
    w4._strip_outline_slot(body)
    w4._fill_mesh_preset(body.data, "slate_dark")


def _sculpt_stone_golem(b: w4.SculptBuilder) -> None:
    chest = b.bone_pos("spine_02", 0.5)
    head = b.bone_pos("head", 0.5)
    hand_l = b.bone_pos("hand_l", 0.5)
    hand_r = b.bone_pos("hand_r", 0.5)

    # Massive fractured granite torso carapace & blazing molten-forge chest core
    b.add_box("Gol_ChestArmor", chest + Vector((0.0, -0.04, 0.06)), (0.86, 0.64, 0.72), (0, 0, 0), "slate_mid", weights={"spine_02": 1.0}, bevel=0.05)
    b.add_sphere("Gol_ForgeCore", chest + Vector((0.0, -0.34, 0.06)), (0.20, 0.10, 0.22), (0, 0, 0), "forge_ember", weights={"spine_02": 1.0}, subdiv=2)
    b.add_torus("Gol_CoreRing", chest + Vector((0.0, -0.35, 0.06)), 0.22, 0.036, (90, 0, 0), "dwarf_bronze", weights={"spine_02": 1.0}, major_seg=14, minor_seg=6)

    # Colossal craggy granite shoulder boulders with snow caps & bronze rune bands
    for side in (-1.0, 1.0):
        sp = chest + Vector((side * 0.54, 0.02, 0.32))
        b.add_box(f"Gol_Boulder_{int(side)}", sp, (0.48, 0.48, 0.44), (10, side * -14, side * 18), "slate_light", weights={"spine_02": 1.0}, bevel=0.05)
        b.add_sphere(f"Gol_Snow_{int(side)}", sp + Vector((0, 0, 0.24)), (0.24, 0.22, 0.08), (0, 0, 0), "alpine_snow", weights={"spine_02": 1.0}, subdiv=2)

    # Monolithic runic helm head with glowing furnace visor slit
    b.add_box("Gol_HeadBlock", head + Vector((0.0, 0.0, 0.06)), (0.42, 0.42, 0.44), (0, 0, 0), "slate_mid", weights={"head": 1.0}, bevel=0.04)
    b.add_box("Gol_Visor", head + Vector((0.0, -0.22, 0.08)), (0.26, 0.05, 0.07), (0, 0, 0), "forge_ember", weights={"head": 1.0}, bevel=0.005)
    b.add_box("Gol_CrownBar", head + Vector((0.0, -0.10, 0.30)), (0.46, 0.18, 0.10), (0, 0, 0), "dwarf_bronze", weights={"head": 1.0}, bevel=0.015)

    # Massive stone-hammer fists
    for tag, hp, bone in (("L", hand_l, "hand_l"), ("R", hand_r, "hand_r")):
        b.add_box(f"Gol_Fist_{tag}", hp + Vector((0.0, -0.02, -0.06)), (0.34, 0.36, 0.38), (0, 0, 0), "slate_light", weights={bone: 1.0}, bevel=0.04)
        b.add_torus(f"Gol_Wrist_{tag}", hp + Vector((0.0, 0.0, 0.14)), 0.18, 0.032, (0, 0, 0), "dwarf_bronze", weights={bone: 1.0}, major_seg=12, minor_seg=6)


def parse_args() -> argparse.Namespace:
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--asset", action="append", default=[])
    ap.add_argument("--size", type=int, default=2048)
    ap.add_argument("--samples", type=int, default=8)
    ap.add_argument("--device", choices=("auto", "metal", "cpu"), default="auto")
    ap.add_argument("--render-previews", action="store_true")
    ap.add_argument("--preview-samples", type=int, default=14)
    ap.add_argument("--no-manifest", action="store_true")
    return ap.parse_args(argv)


def main() -> int:
    args = parse_args()
    targets = args.asset or list(B2_ASSETS)
    with open(MANIFEST_PATH, encoding="utf-8") as f:
        manifest = json.load(f)

    static_specs: dict[str, dict[str, Any]] = {
        "SM_Foliage_Mountain_SnowPine": dict(
            category="Foliage", out_dir=FOLIAGE_DIR, palette="Foliage_Plains", outline_cls="decor",
            game_ids=["pine"], sockets=[], sculpt_fn=_sculpt_snow_pine,
            notes="Phase B2 Ch3 Anvil Mountains snow-laden alpine pine conifer.", max_tris=4600, bump_scale=28.0,
        ),
        "SM_Rock_Mountain_SlateOutcrop": dict(
            category="Rocks", out_dir=ROCKS_DIR, palette="Props_March", outline_cls="decor",
            game_ids=["outcrop_mountain", "boulder_snow", "rock_slate"], sockets=[], sculpt_fn=_sculpt_slate_outcrop,
            notes="Phase B2 Ch3 Anvil Mountains angular snow-dusted alpine slate outcrop & boulder.", max_tris=4200, bump_scale=24.0,
        ),
        "SM_Prop_Mountain_DwarfForge": dict(
            category="Props", out_dir=PROPS_DIR, palette="Props_March", outline_cls="decor",
            game_ids=["setpiece_dwarf_forge"], sockets=[{"name": "fx_hearth", "locCm": [0.0, 56.0, 165.0], "rotDeg": [0, 0, 0]}],
            sculpt_fn=_sculpt_dwarf_forge,
            notes="Phase B2 Ch3 Anvil Mountains dwarven chained-anvil forge hub & abandoned forge landmark.", max_tris=5600, bump_scale=24.0,
        ),
        "SM_Prop_Mountain_DwarfStatue": dict(
            category="Props", out_dir=PROPS_DIR, palette="Props_March", outline_cls="interactive",
            game_ids=["ancient_statue"], sockets=[], sculpt_fn=_sculpt_dwarf_statue,
            notes="Phase B2 Ch3 Dwarven War-King Brun monument statue holding runic warhammer.", max_tris=4800, bump_scale=28.0,
        ),
        "SM_Prop_Mountain_CollapsedPillar": dict(
            category="Props", out_dir=PROPS_DIR, palette="Props_March", outline_cls="decor",
            game_ids=["collapsed_pillar"], sockets=[], sculpt_fn=_sculpt_collapsed_pillar,
            notes="Phase B2 Ch3 collapsed dwarven canyon bridge abutment pillar with chains & snow drift.", max_tris=4400, bump_scale=28.0,
        ),
    }

    shipped: dict[str, Any] = {}
    for aid in targets:
        if aid in static_specs:
            entry = b1.forge_static_b1_asset(asset_id=aid, size=args.size, samples=args.samples, device=args.device, **static_specs[aid])
        elif aid == "SK_Mon_Gargoyle":
            entry = w4.forge_skeletal_monster(
                asset_id="SK_Mon_Gargoyle", base_asset="SK_Mon_RisenFootman", skeleton_name="SKEL_Human",
                clip_library="SK_Mon_RisenFootman", outline_cls="monster",
                regrade_fn=_regrade_gargoyle_base, sculpt_fn=_sculpt_gargoyle,
                notes="Phase B2 Ch3 Winged Alpine Stone Gargoyle on SKEL_Human rig.",
                base_manifest_entry=manifest["assets"]["SK_Mon_RisenFootman"],
                size=args.size, samples=args.samples, device=args.device,
            )
            entry["gameIds"] = ["monster_gargoyle", "gargoyle"]
        elif aid == "SK_Mon_StoneGolem":
            entry = w4.forge_skeletal_monster(
                asset_id="SK_Mon_StoneGolem", base_asset="SK_Mon_Valdras", skeleton_name="SKEL_Human",
                clip_library="SK_Mon_Valdras", outline_cls="boss",
                regrade_fn=_regrade_golem_base, sculpt_fn=_sculpt_stone_golem,
                notes="Phase B2 Ch3 Chained Alpine Granite & Molten-Forge Stone Golem Colossus on SKEL_Human boss rig.",
                base_manifest_entry=manifest["assets"]["SK_Mon_Valdras"],
                size=args.size, samples=args.samples, device=args.device,
            )
            entry["gameIds"] = [
                "monster_stone_golem", "stone_golem",
                "monster_mountain_troll", "mountain_troll",
                "monster_iron_guardian", "monster_sub_mine_guardian",
            ]
        else:
            raise SystemExit(f"Unknown Phase B2 asset: {aid}")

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
        print(f"[forge_b2_mountain] Updated manifest.json with {len(shipped)} Phase B2 2K PBR assets", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
