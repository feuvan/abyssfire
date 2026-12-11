#!/usr/bin/env python3
"""Phase B3 Chapter 4 Scorching Desert Bespoke 3D Asset Forge (`unreal/Art/pipeline/forge_b3_desert.py`).

Local offline headless Blender Cycles sculpt, skinning, 2K PBR baking, LOD1, M_AF_Outline inverted hull,
studio preview render, and manifest registration for 7 flagship Chapter 4 Scorching Desert assets:
  - SM_Foliage_Desert_Cactus       (荒漠巨柱仙人掌: fluted desert saguaro + barrel cluster in baked ochre sand)
  - SM_Rock_Desert_Sandstone       (风蚀红砂岩崖/巨石: wind-carved stratified mesa rock formations)
  - SM_Prop_Desert_NomadTent       (游牧者遮阳大帐: arched desert canvas awning, lashed cedar poles, rugs & water amphorae)
  - SM_Prop_Desert_BuriedPalace    (半埋古城神殿遗址: sun-bleached sandstone columns, cracked lintel & bronze sun-disc)
  - SM_Prop_Desert_RibBones        (巨兽沙骸肋骨: sun-bleached colossal desert beast ribcage & skull half-buried in sand)
  - SK_Mon_DesertScorpion          (沙漠巨蝎/沙虫: armored obsidian-amber arachnid with segmented venom stinger on SKEL_Quadruped)
  - SK_Mon_FireElemental           (烈焰元素/凤凰/沙灵: molten obsidian armor core wreathed in blazing solar crown on SKEL_Human)

Run under headless Blender:
    blender --background --python unreal/Art/pipeline/forge_b3_desert.py -- --size 2048 --samples 8 --render-previews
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

B3_PRESETS: dict[str, tuple[tuple[float, float, float], float, float, tuple[float, float, float], float]] = {
    "cactus_green":    ((0.110, 0.255, 0.115), 0.02, 0.72, (0.0, 0.0, 0.0), 0.0),
    "cactus_ridge":    ((0.165, 0.335, 0.145), 0.02, 0.66, (0.0, 0.0, 0.0), 0.0),
    "cactus_bloom":    ((0.860, 0.380, 0.120), 0.02, 0.55, (0.0, 0.0, 0.0), 0.0),
    "sandstone_dark":  ((0.320, 0.185, 0.105), 0.04, 0.84, (0.0, 0.0, 0.0), 0.0),
    "sandstone_mid":   ((0.495, 0.310, 0.175), 0.04, 0.80, (0.0, 0.0, 0.0), 0.0),
    "sandstone_light": ((0.660, 0.485, 0.295), 0.03, 0.76, (0.0, 0.0, 0.0), 0.0),
    "nomad_canvas":    ((0.585, 0.445, 0.290), 0.02, 0.88, (0.0, 0.0, 0.0), 0.0),
    "nomad_crimson":   ((0.460, 0.110, 0.075), 0.02, 0.84, (0.0, 0.0, 0.0), 0.0),
    "nomad_wood":      ((0.215, 0.135, 0.075), 0.03, 0.82, (0.0, 0.0, 0.0), 0.0),
    "sun_bronze":      ((0.640, 0.455, 0.160), 0.88, 0.28, (0.0, 0.0, 0.0), 0.0),
    "bleached_bone":   ((0.680, 0.610, 0.485), 0.02, 0.74, (0.0, 0.0, 0.0), 0.0),
    "scorp_chitin":    ((0.150, 0.085, 0.048), 0.22, 0.36, (0.0, 0.0, 0.0), 0.0),
    "scorp_plate":     ((0.365, 0.205, 0.075), 0.28, 0.32, (0.0, 0.0, 0.0), 0.0),
    "venom_glow":      ((0.420, 0.920, 0.180), 0.00, 0.18, (0.380, 0.900, 0.150), 2.8),
    "solar_obsidian":  ((0.085, 0.055, 0.055), 0.35, 0.38, (0.0, 0.0, 0.0), 0.0),
    "solar_flame":     ((1.000, 0.460, 0.060), 0.00, 0.14, (1.000, 0.420, 0.050), 3.4),
    "solar_core":      ((1.000, 0.780, 0.220), 0.00, 0.12, (1.000, 0.740, 0.180), 3.8),
}
w4.MAT_PRESETS.update(B3_PRESETS)

B3_ASSETS: tuple[str, ...] = (
    "SM_Foliage_Desert_Cactus",
    "SM_Rock_Desert_Sandstone",
    "SM_Prop_Desert_NomadTent",
    "SM_Prop_Desert_BuriedPalace",
    "SM_Prop_Desert_RibBones",
    "SK_Mon_DesertScorpion",
    "SK_Mon_FireElemental",
)


# 1. SM_Foliage_Desert_Cactus (荒漠巨柱仙人掌 + 桶状仙人掌簇)
def _sculpt_desert_cactus(b: w4.SculptBuilder) -> None:
    # Sand mound base
    b.add_sphere("Cactus_Mound", Vector((0.0, 0.0, 0.08)), (0.72, 0.68, 0.18), (0, 0, 0), "sandstone_light", subdiv=2)
    # Tall fluted saguaro main column
    b.add_cone("Cactus_Main", Vector((0.0, 0.0, 1.42)), 0.24, 0.24, 2.75, (0, 0, 0), "cactus_green", segs=10, bevel=0.02)
    b.add_sphere("Cactus_Cap", Vector((0.0, 0.0, 2.80)), (0.23, 0.23, 0.22), (0, 0, 0), "cactus_ridge", subdiv=2)
    b.add_sphere("Cactus_Flower", Vector((0.0, 0.0, 3.00)), (0.09, 0.09, 0.07), (0, 0, 0), "cactus_bloom", subdiv=2)
    # Left & right curved saguaro arms
    b.add_tube(
        "Cactus_ArmL",
        [Vector((-0.18, 0.0, 1.15)), Vector((-0.66, 0.05, 1.24)), Vector((-0.72, 0.06, 2.15))],
        [0.16, 0.17, 0.14], "cactus_ridge", segs=8,
    )
    b.add_sphere("Cactus_ArmLCap", Vector((-0.72, 0.06, 2.22)), (0.14, 0.14, 0.14), (0, 0, 0), "cactus_green", subdiv=2)
    b.add_tube(
        "Cactus_ArmR",
        [Vector((0.18, -0.02, 1.52)), Vector((0.62, -0.08, 1.62)), Vector((0.68, -0.10, 2.38))],
        [0.15, 0.16, 0.13], "cactus_ridge", segs=8,
    )
    b.add_sphere("Cactus_ArmRCap", Vector((0.68, -0.10, 2.44)), (0.13, 0.13, 0.13), (0, 0, 0), "cactus_green", subdiv=2)
    # Companion barrel cacti clustered at base
    b.add_sphere("Cactus_BarrelA", Vector((0.46, 0.34, 0.32)), (0.28, 0.26, 0.34), (8, -6, 20), "cactus_green", subdiv=2)
    b.add_sphere("Cactus_BarrelB", Vector((-0.44, -0.28, 0.24)), (0.22, 0.22, 0.26), (-6, 8, -15), "cactus_ridge", subdiv=2)


# 2. SM_Rock_Desert_Sandstone (风蚀红砂岩崖/巨石)
def _sculpt_sandstone_outcrop(b: w4.SculptBuilder) -> None:
    # Wind-eroded stepped red-ochre sandstone strata (classic desert mesa silhouette)
    layers = [
        ("Mesa_Base",   Vector((0.0, 0.0, 0.42)),    (2.15, 1.85, 0.84), (3, -2, 12),   "sandstone_dark"),
        ("Mesa_Mid",    Vector((-0.08, 0.05, 1.12)), (1.72, 1.48, 0.68), (-4, 5, 22),   "sandstone_mid"),
        ("Mesa_Cap",    Vector((0.04, -0.04, 1.72)), (1.92, 1.55, 0.56), (5, -4, -10),  "sandstone_light"),
        ("Mesa_FlankL", Vector((-1.05, -0.35, 0.52)), (0.95, 0.88, 1.04), (10, 12, -26), "sandstone_mid"),
        ("Mesa_FlankR", Vector((0.98, 0.32, 0.68)),  (0.86, 0.92, 1.36), (-8, -10, 34), "sandstone_dark"),
        ("Mesa_Crown",  Vector((-0.14, 0.12, 2.24)), (1.02, 0.84, 0.54), (-6, 6, 18),   "sandstone_mid"),
    ]
    for name, pos, sz, rot, preset in layers:
        b.add_box(name, pos, sz, rot, preset, bevel=0.08)


# 3. SM_Prop_Desert_NomadTent (游牧者遮阳大帐)
def _sculpt_nomad_tent(b: w4.SculptBuilder) -> None:
    # Woven carpet & low sandbank groundsheet
    b.add_box("Tent_Carpet", Vector((0.0, 0.0, 0.05)), (3.80, 3.10, 0.10), (0, 0, 0), "nomad_crimson", bevel=0.02)
    b.add_box("Tent_Trim", Vector((0.0, 0.0, 0.06)), (3.40, 2.70, 0.10), (0, 0, 0), "nomad_canvas", bevel=0.015)
    # 4 corner cedar poles + tall central ridge pole
    for sx in (-1.65, 1.65):
        for sy in (-1.25, 1.25):
            b.add_cone(f"Tent_Pole_{sx:.1f}_{sy:.1f}", Vector((sx, sy, 1.18)), 0.06, 0.06, 2.36, (0, 0, 0), "nomad_wood", segs=8)
            b.add_sphere(f"Tent_Finial_{sx:.1f}_{sy:.1f}", Vector((sx, sy, 2.38)), (0.09, 0.09, 0.10), (0, 0, 0), "sun_bronze", subdiv=1)
    b.add_cone("Tent_CenterPole", Vector((0.0, 0.10, 1.72)), 0.08, 0.08, 3.44, (0, 0, 0), "nomad_wood", segs=8)
    b.add_cone("Tent_Spire", Vector((0.0, 0.10, 3.60)), 0.12, 0.02, 0.34, (0, 0, 0), "sun_bronze", segs=8)
    # Sloped draped desert sun-canopy panels (high center peak draping downward toward corners)
    b.add_box("Tent_RoofL", Vector((-0.92, 0.0, 2.86)), (2.05, 2.85, 0.10), (0, -24, 0), "nomad_canvas", bevel=0.03)
    b.add_box("Tent_RoofR", Vector((0.92, 0.0, 2.86)), (2.05, 2.85, 0.10), (0, 24, 0), "nomad_canvas", bevel=0.03)
    b.add_box("Tent_StripeL", Vector((-0.92, 0.0, 2.91)), (1.92, 0.72, 0.06), (0, -24, 0), "nomad_crimson", bevel=0.015)
    b.add_box("Tent_StripeR", Vector((0.92, 0.0, 2.91)), (1.92, 0.72, 0.06), (0, 24, 0), "nomad_crimson", bevel=0.015)
    # Rear sun-screen tapestry wall
    b.add_box("Tent_BackCurtain", Vector((0.0, 1.24, 1.24)), (3.30, 0.08, 2.25), (0, 0, 0), "nomad_crimson", bevel=0.02)
    # Water amphorae & supply chests under the awning
    for idx, (px, py, sc) in enumerate(((-1.12, 0.68, 1.0), (-0.74, 0.78, 0.82), (1.10, 0.72, 0.92))):
        b.add_sphere(f"Tent_Amphora_{idx}", Vector((px, py, 0.34 * sc)), (0.24 * sc, 0.24 * sc, 0.34 * sc), (0, 0, 0), "sandstone_mid", subdiv=2)
        b.add_cone(f"Tent_Neck_{idx}", Vector((px, py, 0.68 * sc)), 0.09 * sc, 0.09 * sc, 0.18 * sc, (0, 0, 0), "sun_bronze", segs=8)
    b.add_box("Tent_Crate", Vector((0.88, -0.45, 0.34)), (0.76, 0.56, 0.56), (0, 0, 14), "nomad_wood", bevel=0.02)


# 4. SM_Prop_Desert_BuriedPalace (半埋古城神殿遗址)
def _sculpt_buried_palace(b: w4.SculptBuilder) -> None:
    # Tilted sandbank swallowing half of an ancient sun-temple colonnade
    b.add_box("Pal_SandDrift", Vector((0.0, 0.15, 0.35)), (4.40, 3.20, 0.72), (6, -5, 4), "sandstone_light", bevel=0.14)
    # Tilted sunken temple floor slab
    b.add_box("Pal_Floor", Vector((0.0, 0.0, 0.42)), (3.60, 2.60, 0.40), (8, -10, 0), "sandstone_dark", bevel=0.04)
    # 3 fluted sandstone columns (two standing under cracked lintel, one snapped mid-shaft)
    b.add_cone("Pal_ColL", Vector((-1.25, 0.35, 1.85)), 0.30, 0.28, 2.95, (4, -8, 0), "sandstone_mid", segs=10, bevel=0.02)
    b.add_cone("Pal_ColR", Vector((1.25, 0.35, 1.98)), 0.30, 0.28, 3.15, (4, -8, 0), "sandstone_mid", segs=10, bevel=0.02)
    b.add_cone("Pal_ColBroken", Vector((0.05, -0.65, 0.92)), 0.28, 0.26, 1.25, (14, 18, 0), "sandstone_dark", segs=10, bevel=0.02)
    # Cracked monumental stone lintel & ancient bronze sun-disc emblem
    b.add_box("Pal_Lintel", Vector((0.0, 0.38, 3.28)), (3.35, 0.76, 0.54), (4, -9, 0), "sandstone_light", bevel=0.04)
    b.add_torus("Pal_SunRing", Vector((0.0, -0.02, 3.30)), 0.44, 0.08, (90, 0, 0), "sun_bronze", major_seg=16, minor_seg=6)
    b.add_sphere("Pal_SunCore", Vector((0.0, -0.02, 3.30)), (0.20, 0.10, 0.20), (0, 0, 0), "solar_flame", subdiv=2)
    # Fallen broken column drum in foreground sand
    b.add_cone("Pal_DrumFallen", Vector((-0.65, -0.82, 0.42)), 0.28, 0.28, 1.08, (86, 12, 32), "sandstone_mid", segs=10, bevel=0.02)


# 5. SM_Prop_Desert_RibBones (巨兽沙骸肋骨)
def _sculpt_rib_bones(b: w4.SculptBuilder) -> None:
    # Low drifted sand ridge
    b.add_sphere("Bone_Sand", Vector((0.0, 0.0, 0.14)), (1.65, 1.05, 0.28), (0, 0, 0), "sandstone_light", subdiv=2)
    # Curved spine vertebrae half-submerged
    for i in range(6):
        x = -1.15 + i * 0.46
        b.add_box(f"Bone_Vert_{i}", Vector((x, 0.0, 0.26 + math.sin(i * 0.5) * 0.06)), (0.30, 0.34, 0.26), (0, i * 4 - 10, 0), "bleached_bone", bevel=0.04)
    # Sweeping curved colossal ribs arching out of the desert sand
    for i in range(5):
        x = -0.92 + i * 0.46
        h = 1.48 - abs(i - 2) * 0.22
        for side in (-1.0, 1.0):
            pts = [
                Vector((x, side * 0.14, 0.24)),
                Vector((x + 0.06, side * 0.88, h * 0.62)),
                Vector((x + 0.12, side * 0.62, h)),
            ]
            b.add_tube(f"Bone_Rib_{i}_{int(side)}", pts, [0.10, 0.085, 0.045], "bleached_bone", segs=7)
    # Horned desert leviathan skull resting at front end
    b.add_box("Bone_Skull", Vector((1.42, 0.0, 0.46)), (0.78, 0.64, 0.52), (0, 16, 0), "bleached_bone", bevel=0.08)
    for side in (-1.0, 1.0):
        b.add_tube(
            f"Bone_Horn_{int(side)}",
            [Vector((1.28, side * 0.28, 0.64)), Vector((0.96, side * 0.58, 0.96)), Vector((0.72, side * 0.66, 1.24))],
            [0.09, 0.06, 0.02], "bleached_bone", segs=6,
        )


# 6. SK_Mon_DesertScorpion (沙漠巨蝎/沙虫: obsidian-amber armored scorpion on SK_Mon_MoonHound SKEL_Quadruped)
def _regrade_scorpion_base(body: bpy.types.Object) -> None:
    w4._strip_outline_slot(body)
    w4._fill_mesh_preset(body.data, "scorp_chitin")


def _sculpt_desert_scorpion(b: w4.SculptBuilder) -> None:
    sp2 = b.bone_pos("spine_02", 0.5)
    sp4 = b.bone_pos("spine_04", 0.5)
    head = b.bone_pos("head", 0.5)
    t1 = b.bone_pos("tail_01", 0.5)
    t2 = b.bone_pos("tail_02", 0.5)
    t3 = b.bone_pos("tail_03", 0.8)

    # Heavy segmented desert-amber chitin dorsal carapace plates
    for idx, (bone, dz, sx, sy) in enumerate((
        ("pelvis", 0.14, 0.42, 0.28),
        ("spine_01", 0.17, 0.48, 0.28),
        ("spine_02", 0.19, 0.52, 0.30),
        ("spine_03", 0.18, 0.50, 0.30),
        ("spine_04", 0.16, 0.46, 0.32),
    )):
        p = b.bone_pos(bone, 0.5)
        b.add_box(f"Scorp_Carapace_{idx}", p + Vector((0, 0, dz)), (sx, sy, 0.18), (0, 0, 0), "scorp_plate", weights={bone: 1.0}, bevel=0.04)

    # Wicked forward scorpion pincer claws extending from chest/head
    for side in (-1.0, 1.0):
        arm_root = sp4 + Vector((side * 0.22, -0.14, -0.02))
        arm_elbow = sp4 + Vector((side * 0.52, -0.44, 0.06))
        claw_base = sp4 + Vector((side * 0.36, -0.82, 0.10))
        b.add_tube(f"Scorp_PincerArm_{int(side)}", [arm_root, arm_elbow, claw_base], [0.085, 0.075, 0.095], "scorp_chitin", weights={"spine_04": 1.0}, segs=7)
        # Dual curved pincer jaws
        b.add_cone(f"Scorp_JawOut_{int(side)}", claw_base + Vector((side * 0.09, -0.22, 0.02)), 0.08, 0.015, 0.40, (90, 0, side * -18), "scorp_plate", weights={"spine_04": 1.0}, segs=6, bevel=0.01)
        b.add_cone(f"Scorp_JawIn_{int(side)}", claw_base + Vector((side * -0.06, -0.20, 0.02)), 0.065, 0.012, 0.34, (90, 0, side * 18), "scorp_chitin", weights={"spine_04": 1.0}, segs=6, bevel=0.01)
        # Glowing emerald-venom eyes on head
        b.add_sphere(f"Scorp_Eye_{int(side)}", head + Vector((side * 0.08, -0.16, 0.06)), (0.036, 0.032, 0.030), (0, 0, 0), "venom_glow", weights={"head": 1.0}, subdiv=2)

    # Iconic arched segmented venom tail rising high over the back + glowing stinger barb!
    arch_pts = [
        t1 + Vector((0, 0.02, 0.10)),
        t2 + Vector((0, 0.14, 0.44)),
        t3 + Vector((0, -0.08, 0.86)),
        sp2 + Vector((0, -0.02, 0.94)),
    ]
    b.add_tube("Scorp_TailArch", arch_pts, [0.13, 0.11, 0.09, 0.06], "scorp_plate", weights={"tail_02": 0.6, "tail_03": 0.4}, segs=8)
    b.add_sphere("Scorp_VenomSac", arch_pts[-1] + Vector((0, -0.06, 0.02)), (0.11, 0.15, 0.11), (0, 0, 0), "venom_glow", weights={"tail_03": 1.0}, subdiv=2)
    b.add_cone("Scorp_Stinger", arch_pts[-1] + Vector((0, -0.24, -0.08)), 0.048, 0.008, 0.28, (125, 0, 0), "scorp_chitin", weights={"tail_03": 1.0}, segs=6, bevel=0.004)


# 7. SK_Mon_FireElemental (烈焰元素/凤凰/沙漠亡灵/祭坛守卫: molten obsidian body + blazing solar flame crown & wings)
def _regrade_fire_elem_base(body: bpy.types.Object) -> None:
    w4._strip_outline_slot(body)
    w4._fill_mesh_preset(body.data, "solar_obsidian")


def _sculpt_fire_elemental(b: w4.SculptBuilder) -> None:
    chest = b.bone_pos("spine_02", 0.5)
    head = b.bone_pos("head", 0.5)
    hand_l = b.bone_pos("hand_l", 0.5)
    hand_r = b.bone_pos("hand_r", 0.5)

    # Floating fractured obsidian chest plates orbiting a blazing solar heart
    b.add_sphere("Fire_SolarHeart", chest + Vector((0, -0.08, 0.06)), (0.28, 0.24, 0.34), (0, 0, 0), "solar_core", weights={"spine_02": 1.0}, subdiv=2)
    b.add_torus("Fire_BronzeRing", chest + Vector((0, 0.0, 0.06)), 0.38, 0.042, (25, 18, 0), "sun_bronze", weights={"spine_02": 1.0}, major_seg=14, minor_seg=6)

    # Swept solar flame plumes / phoenix wing-crests rising from shoulders
    for side in (-1.0, 1.0):
        b.add_box(f"Fire_Pauldron_{int(side)}", chest + Vector((side * 0.34, 0.02, 0.22)), (0.28, 0.26, 0.22), (0, side * -22, 0), "solar_obsidian", weights={"spine_02": 1.0}, bevel=0.03)
        for fi in range(3):
            base = chest + Vector((side * (0.26 + fi * 0.16), 0.16, 0.28 + fi * 0.12))
            tip = base + Vector((side * (0.34 + fi * 0.12), 0.18, 0.48 - fi * 0.06))
            b.add_tube(f"Fire_Plume_{int(side)}_{fi}", [base, base.lerp(tip, 0.5) + Vector((0, 0.06, 0.10)), tip], [0.09, 0.065, 0.015], "solar_flame", weights={"spine_02": 1.0}, segs=6)

    # Blazing sun-crown flame spikes around obsidian helm
    b.add_sphere("Fire_HeadCore", head + Vector((0, 0, 0.06)), (0.18, 0.18, 0.22), (0, 0, 0), "solar_core", weights={"head": 1.0}, subdiv=2)
    for ci in range(5):
        ang = -0.9 + ci * 0.45
        p0 = head + Vector((math.sin(ang) * 0.14, -0.02, 0.20))
        p1 = head + Vector((math.sin(ang) * 0.28, 0.06, 0.54 - abs(ci - 2) * 0.06))
        b.add_tube(f"Fire_Crown_{ci}", [p0, p1], [0.055, 0.012], "solar_flame", weights={"head": 1.0}, segs=5)

    # Molten flame-gauntlet orbs on both hands
    for tag, hp, bone in (("L", hand_l, "hand_l"), ("R", hand_r, "hand_r")):
        b.add_sphere(f"Fire_HandOrb_{tag}", hp + Vector((0, -0.04, -0.04)), (0.16, 0.16, 0.20), (0, 0, 0), "solar_flame", weights={bone: 1.0}, subdiv=2)
        b.add_torus(f"Fire_Bracer_{tag}", hp + Vector((0, 0, 0.10)), 0.12, 0.026, (0, 0, 0), "sun_bronze", weights={bone: 1.0}, major_seg=10, minor_seg=5)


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
    targets = args.asset or list(B3_ASSETS)
    with open(MANIFEST_PATH, encoding="utf-8") as f:
        manifest = json.load(f)

    static_specs: dict[str, dict[str, Any]] = {
        "SM_Foliage_Desert_Cactus": dict(
            category="Foliage", out_dir=FOLIAGE_DIR, palette="Foliage_Plains", outline_cls="decor",
            game_ids=["cactus", "cactus_barrel"], sockets=[], sculpt_fn=_sculpt_desert_cactus,
            notes="Phase B3 Ch4 Scorching Desert fluted saguaro & barrel cactus cluster.", max_tris=4200, bump_scale=26.0,
        ),
        "SM_Rock_Desert_Sandstone": dict(
            category="Rocks", out_dir=ROCKS_DIR, palette="Props_March", outline_cls="decor",
            game_ids=["outcrop_desert", "boulder_sand", "rock_sand"], sockets=[], sculpt_fn=_sculpt_sandstone_outcrop,
            notes="Phase B3 Ch4 wind-eroded stratified red-ochre sandstone mesa outcrop & boulder.", max_tris=4200, bump_scale=24.0,
        ),
        "SM_Prop_Desert_NomadTent": dict(
            category="Props", out_dir=PROPS_DIR, palette="Props_March", outline_cls="decor",
            game_ids=["setpiece_nomad_tent"], sockets=[], sculpt_fn=_sculpt_nomad_tent,
            notes="Phase B3 Ch4 Scorching Desert oasis nomad tent with crimson tapestry & amphorae.", max_tris=5200, bump_scale=24.0,
        ),
        "SM_Prop_Desert_BuriedPalace": dict(
            category="Props", out_dir=PROPS_DIR, palette="Props_March", outline_cls="interactive",
            game_ids=["sand_buried_structure"], sockets=[], sculpt_fn=_sculpt_buried_palace,
            notes="Phase B3 Ch4 half-buried sun-temple palace colonnade with glowing bronze sun-disc.", max_tris=5000, bump_scale=26.0,
        ),
        "SM_Prop_Desert_RibBones": dict(
            category="Props", out_dir=PROPS_DIR, palette="Props_March", outline_cls="decor",
            game_ids=["bones"], sockets=[], sculpt_fn=_sculpt_rib_bones,
            notes="Phase B3 Ch4 sun-bleached colossal desert leviathan ribcage & horned skull.", max_tris=4400, bump_scale=26.0,
        ),
    }

    shipped: dict[str, Any] = {}
    for aid in targets:
        if aid in static_specs:
            entry = b1.forge_static_b1_asset(asset_id=aid, size=args.size, samples=args.samples, device=args.device, **static_specs[aid])
        elif aid == "SK_Mon_DesertScorpion":
            entry = w4.forge_skeletal_monster(
                asset_id="SK_Mon_DesertScorpion", base_asset="SK_Mon_MoonHound", skeleton_name="SKEL_Quadruped",
                clip_library="SK_Mon_MoonHound", outline_cls="monster",
                regrade_fn=_regrade_scorpion_base, sculpt_fn=_sculpt_desert_scorpion,
                notes="Phase B3 Ch4 Armored Desert Scorpion & Sandworm on SKEL_Quadruped rig.",
                base_manifest_entry=manifest["assets"]["SK_Mon_MoonHound"],
                size=args.size, samples=args.samples, device=args.device,
            )
            entry["gameIds"] = ["monster_desert_scorpion", "desert_scorpion", "monster_sandworm", "sandworm"]
        elif aid == "SK_Mon_FireElemental":
            entry = w4.forge_skeletal_monster(
                asset_id="SK_Mon_FireElemental", base_asset="SK_Mon_RisenFootman", skeleton_name="SKEL_Human",
                clip_library="SK_Mon_RisenFootman", outline_cls="monster",
                regrade_fn=_regrade_fire_elem_base, sculpt_fn=_sculpt_fire_elemental,
                notes="Phase B3 Ch4 Blazing Solar Fire Elemental, Phoenix & Sand Wraith on SKEL_Human rig.",
                base_manifest_entry=manifest["assets"]["SK_Mon_RisenFootman"],
                size=args.size, samples=args.samples, device=args.device,
            )
            entry["gameIds"] = [
                "monster_fire_elemental", "fire_elemental",
                "monster_phoenix", "phoenix",
                "monster_sand_wraith", "monster_sub_altar_keeper",
            ]
        else:
            raise SystemExit(f"Unknown Phase B3 asset: {aid}")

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
        print(f"[forge_b3_desert] Updated manifest.json with {len(shipped)} Phase B3 2K PBR assets", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
