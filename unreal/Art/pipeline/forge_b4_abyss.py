#!/usr/bin/env python3
"""Phase B4 Chapter 5 Abyss Rift & Endgame Bespoke 3D Asset Forge (`unreal/Art/pipeline/forge_b4_abyss.py`).

Local offline headless Blender Cycles sculpt, skinning, 2K PBR baking, LOD1, M_AF_Outline inverted hull,
studio preview render, and manifest registration for 7 flagship Chapter 5 Abyss Rift & Labyrinth assets:
  - SM_Foliage_Abyss_CharredTree   (焦黑深渊枯树: twisted charred volcanic trunk w/ glowing crimson ember fissures)
  - SM_Rock_Abyss_BasaltSpire      (黑曜玄武岩柱: hexagonal volcanic basalt columns split by molten magma veins)
  - SM_Prop_Abyss_VoidCrystal      (虚空紫晶簇: levitating jagged void-amethyst crystal cluster on scorched plinth)
  - SM_Prop_Abyss_OutpostFort      (深渊前哨石堡: iron-spiked obsidian palisade bastion w/ crimson ward brazier)
  - SM_Prop_Abyss_CorruptedSeal    (腐化深渊封印阵: fractured runic obsidian seal ring w/ floating corrupted obelisk shards)
  - SK_Mon_LesserDemon             (下级恶魔/小恶魔/魅魔/深渊恶鬼: horned brimstone fiend w/ jagged wings & hellblade on SKEL_Human)
  - SK_Mon_DemonLord               (深渊魔王/卡萨诺尔: towering crowned obsidian-magma Overlord w/ great wings on SKEL_Human boss rig)

Run under headless Blender:
    blender --background --python unreal/Art/pipeline/forge_b4_abyss.py -- --size 2048 --samples 8 --render-previews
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

B4_PRESETS: dict[str, tuple[tuple[float, float, float], float, float, tuple[float, float, float], float]] = {
    "charred_bark":    ((0.052, 0.044, 0.048), 0.06, 0.88, (0.0, 0.0, 0.0), 0.0),
    "basalt_black":    ((0.062, 0.056, 0.072), 0.16, 0.54, (0.0, 0.0, 0.0), 0.0),
    "basalt_slate":    ((0.125, 0.108, 0.145), 0.14, 0.62, (0.0, 0.0, 0.0), 0.0),
    "abyss_iron":      ((0.200, 0.185, 0.220), 0.88, 0.34, (0.0, 0.0, 0.0), 0.0),
    "abyss_gold":      ((0.580, 0.380, 0.120), 0.90, 0.28, (0.0, 0.0, 0.0), 0.0),
    "magma_glow":      ((1.000, 0.240, 0.050), 0.00, 0.14, (1.000, 0.220, 0.040), 3.4),
    "void_crystal":    ((0.440, 0.120, 0.780), 0.18, 0.18, (0.480, 0.140, 0.880), 2.4),
    "void_bright":     ((0.760, 0.320, 1.000), 0.05, 0.12, (0.760, 0.300, 1.000), 3.4),
    "demon_hide":      ((0.285, 0.055, 0.055), 0.08, 0.62, (0.0, 0.0, 0.0), 0.0),
    "demon_dark":      ((0.115, 0.032, 0.045), 0.18, 0.52, (0.0, 0.0, 0.0), 0.0),
    "demon_horn":      ((0.165, 0.135, 0.120), 0.12, 0.56, (0.0, 0.0, 0.0), 0.0),
    "hell_eye":        ((1.000, 0.680, 0.120), 0.00, 0.12, (1.000, 0.650, 0.100), 3.6),
}
w4.MAT_PRESETS.update(B4_PRESETS)

B4_ASSETS: tuple[str, ...] = (
    "SM_Foliage_Abyss_CharredTree",
    "SM_Rock_Abyss_BasaltSpire",
    "SM_Prop_Abyss_VoidCrystal",
    "SM_Prop_Abyss_OutpostFort",
    "SM_Prop_Abyss_CorruptedSeal",
    "SK_Mon_LesserDemon",
    "SK_Mon_DemonLord",
)


# 1. SM_Foliage_Abyss_CharredTree (焦黑深渊枯树)
def _sculpt_charred_tree(b: w4.SculptBuilder) -> None:
    # Gnarled twisted charred trunk with glowing internal magma fissure
    trunk_pts = [
        Vector((0.0, 0.0, 0.0)),
        Vector((0.10, -0.06, 1.25)),
        Vector((-0.08, 0.10, 2.55)),
        Vector((0.06, 0.04, 3.85)),
    ]
    b.add_tube("Char_Trunk", trunk_pts, [0.44, 0.34, 0.24, 0.12], "charred_bark", segs=8)
    b.add_box("Char_EmberCrack", Vector((0.05, -0.26, 1.35)), (0.14, 0.14, 1.45), (0, 8, 12), "magma_glow", bevel=0.02)
    # Clawed blackened roots gripping volcanic soil
    for i in range(5):
        ang = i * (2.0 * math.pi / 5.0) + 0.2
        b.add_tube(
            f"Char_Root_{i}",
            [Vector((0, 0, 0.48)), Vector((math.cos(ang) * 0.62, math.sin(ang) * 0.62, 0.18)), Vector((math.cos(ang) * 1.10, math.sin(ang) * 1.10, 0.02))],
            [0.18, 0.11, 0.04], "charred_bark", segs=6,
        )
    # Jagged skeletal dead branches clawing skyward with ember tips
    branches = [
        ([Vector((0.0, 0.0, 2.35)), Vector((0.88, 0.38, 3.15)), Vector((1.55, 0.58, 3.95))], [0.16, 0.10, 0.03]),
        ([Vector((-0.06, 0.08, 2.60)), Vector((-0.92, -0.34, 3.45)), Vector((-1.48, -0.62, 4.30))], [0.15, 0.09, 0.03]),
        ([Vector((0.02, 0.06, 3.10)), Vector((0.36, -0.82, 3.92)), Vector((0.55, -1.32, 4.62))], [0.13, 0.08, 0.025]),
        ([Vector((0.04, 0.04, 3.45)), Vector((-0.32, 0.88, 4.25)), Vector((-0.52, 1.24, 4.88))], [0.11, 0.07, 0.022]),
    ]
    for idx, (pts, rads) in enumerate(branches):
        b.add_tube(f"Char_Branch_{idx}", pts, rads, "charred_bark", segs=6)
        b.add_sphere(f"Char_EmberTip_{idx}", pts[-1], (0.06, 0.06, 0.06), (0, 0, 0), "magma_glow", subdiv=1)


# 2. SM_Rock_Abyss_BasaltSpire (黑曜玄武岩柱)
def _sculpt_basalt_spire(b: w4.SculptBuilder) -> None:
    # Clustered hexagonal volcanic basalt columns rising around glowing magma core
    cols = [
        ("Bas_Center", Vector((0.0, 0.0, 1.45)),    0.58, 2.90, (4, -6, 15),   "basalt_black"),
        ("Bas_N",      Vector((0.12, 0.72, 1.05)),  0.46, 2.10, (-8, 5, 42),   "basalt_slate"),
        ("Bas_SE",     Vector((0.68, -0.46, 0.92)), 0.44, 1.84, (10, 12, -25), "basalt_black"),
        ("Bas_SW",     Vector((-0.72, -0.34, 0.78)), 0.48, 1.56, (-6, -14, 10), "basalt_slate"),
        ("Bas_Spire",  Vector((-0.24, 0.32, 1.72)), 0.34, 2.40, (6, -12, 30),  "basalt_black"),
    ]
    for name, pos, rad, h, rot, preset in cols:
        b.add_cone(name, pos, rad, rad * 0.92, h, rot, preset, segs=6, bevel=0.03)
    # Glowing molten magma seam bursting between the central basalt pillars
    b.add_box("Bas_MagmaCore", Vector((0.06, -0.10, 0.65)), (0.54, 0.54, 1.15), (0, 0, 22), "magma_glow", bevel=0.04)


# 3. SM_Prop_Abyss_VoidCrystal (虚空紫晶簇)
def _sculpt_void_crystal(b: w4.SculptBuilder) -> None:
    # Scorched obsidian plinth base
    b.add_cone("Void_Base", Vector((0.0, 0.0, 0.20)), 0.88, 0.82, 0.40, (0, 0, 0), "basalt_black", segs=6, bevel=0.03)
    # Central colossal faceted void-amethyst spire + flanking angled shards
    shards = [
        ("Void_Main",  Vector((0.0, 0.0, 1.38)),    0.34, 0.04, 2.38, (4, -4, 15),   "void_crystal"),
        ("Void_Left",  Vector((-0.44, 0.12, 0.92)), 0.24, 0.03, 1.52, (12, -26, -18), "void_bright"),
        ("Void_Right", Vector((0.46, -0.14, 0.86)), 0.22, 0.03, 1.42, (-14, 24, 28),  "void_crystal"),
        ("Void_Front", Vector((0.06, -0.44, 0.64)), 0.20, 0.02, 1.04, (28, 6, 8),     "void_bright"),
        ("Void_Back",  Vector((-0.14, 0.42, 0.78)), 0.21, 0.02, 1.24, (-22, -10, 44), "void_crystal"),
    ]
    for name, pos, r1, r2, h, rot, preset in shards:
        b.add_cone(name, pos, r1, r2, h, rot, preset, segs=6, bevel=0.015)
    # Orbiting iron ward ring framing the crystal heart
    b.add_torus("Void_Ring", Vector((0.0, 0.0, 1.42)), 0.68, 0.045, (18, 22, 0), "abyss_iron", major_seg=16, minor_seg=6)


# 4. SM_Prop_Abyss_OutpostFort (深渊前哨石堡)
def _sculpt_outpost_fort(b: w4.SculptBuilder) -> None:
    # Heavy armored obsidian bastion foundation & crenellated parapet wall
    b.add_box("Fort_Base", Vector((0.0, 0.0, 0.26)), (4.20, 2.80, 0.52), (0, 0, 0), "basalt_black", bevel=0.04)
    b.add_box("Fort_BackWall", Vector((0.0, 0.92, 1.72)), (3.85, 0.68, 2.65), (0, 0, 0), "basalt_slate", bevel=0.04)
    # Twin flank watch-buttresses capped with iron spikes & ward braziers
    for sx in (-1.78, 1.78):
        b.add_box(f"Fort_Tower_{sx:.1f}", Vector((sx, 0.62, 2.10)), (0.86, 0.92, 3.65), (0, 0, 0), "basalt_black", bevel=0.04)
        b.add_box(f"Fort_Trim_{sx:.1f}", Vector((sx, 0.62, 3.62)), (0.98, 1.04, 0.22), (0, 0, 0), "abyss_iron", bevel=0.02)
        b.add_cone(f"Fort_Spike_{sx:.1f}", Vector((sx, 0.62, 4.35)), 0.14, 0.02, 0.92, (0, 0, 0), "abyss_iron", segs=6)
        b.add_sphere(f"Fort_Fire_{sx:.1f}", Vector((sx, -0.05, 2.92)), (0.24, 0.24, 0.28), (0, 0, 0), "magma_glow", subdiv=2)
    # Central iron-bound archway & ward banner emblem
    b.add_box("Fort_Lintel", Vector((0.0, 0.88, 3.12)), (2.80, 0.84, 0.42), (0, 0, 0), "abyss_iron", bevel=0.03)
    b.add_torus("Fort_WardSeal", Vector((0.0, 0.52, 2.15)), 0.52, 0.06, (90, 0, 0), "abyss_gold", major_seg=16, minor_seg=6)
    b.add_sphere("Fort_WardCore", Vector((0.0, 0.52, 2.15)), (0.22, 0.10, 0.22), (0, 0, 0), "void_bright", subdiv=2)


# 5. SM_Prop_Abyss_CorruptedSeal (腐化深渊封印阵)
def _sculpt_corrupted_seal(b: w4.SculptBuilder) -> None:
    # Sunken circular obsidian seal ring inlaid with glowing void-crimson channels
    b.add_cone("Seal_Disc", Vector((0.0, 0.0, 0.12)), 2.25, 2.20, 0.24, (0, 0, 0), "basalt_black", segs=16, bevel=0.03)
    b.add_torus("Seal_OuterRing", Vector((0.0, 0.0, 0.25)), 1.98, 0.08, (0, 0, 0), "void_bright", major_seg=24, minor_seg=6)
    b.add_torus("Seal_InnerRing", Vector((0.0, 0.0, 0.26)), 1.12, 0.065, (0, 0, 0), "magma_glow", major_seg=20, minor_seg=6)
    # 4 shattered angled runic seal obelisks around the perimeter leaning inward
    for i in range(4):
        ang = i * (math.pi * 0.5) + math.pi * 0.25
        px, py = math.cos(ang) * 1.72, math.sin(ang) * 1.72
        deg = math.degrees(ang)
        b.add_box(f"Seal_Pillar_{i}", Vector((px, py, 1.15)), (0.42, 0.42, 2.15), (0, 0, deg), "basalt_slate", bevel=0.03)
        b.add_cone(f"Seal_Shard_{i}", Vector((px * 0.92, py * 0.92, 2.52)), 0.22, 0.03, 0.72, (0, 0, deg), "void_crystal", segs=6, bevel=0.01)
    # Central levitating corrupted seal focus crystal
    b.add_cone("Seal_CenterUp", Vector((0.0, 0.0, 1.95)), 0.34, 0.02, 1.10, (0, 0, 0), "void_bright", segs=6, bevel=0.015)
    b.add_cone("Seal_CenterDn", Vector((0.0, 0.0, 0.95)), 0.34, 0.02, 0.90, (180, 0, 0), "void_crystal", segs=6, bevel=0.015)


# 6. SK_Mon_LesserDemon (下级恶魔/小恶魔/魅魔/深渊恶鬼: horned crimson fiend on SK_Mon_RisenFootman SKEL_Human)
def _regrade_lesser_demon_base(body: bpy.types.Object) -> None:
    w4._strip_outline_slot(body)
    w4._fill_mesh_preset(body.data, "demon_hide")


def _sculpt_lesser_demon(b: w4.SculptBuilder) -> None:
    chest = b.bone_pos("spine_02", 0.5)
    head = b.bone_pos("head", 0.5)
    pelv = b.bone_pos("pelvis", 0.5)
    hand_r = b.bone_pos("hand_r", 0.5)

    # Spiked obsidian chest harness & glowing brimstone sternum rune
    b.add_box("Dem_ChestPlate", chest + Vector((0, -0.04, 0.04)), (0.44, 0.30, 0.38), (0, 0, 0), "demon_dark", weights={"spine_02": 1.0}, bevel=0.03)
    b.add_sphere("Dem_Core", chest + Vector((0, -0.19, 0.04)), (0.09, 0.05, 0.11), (0, 0, 0), "magma_glow", weights={"spine_02": 1.0}, subdiv=2)
    # Swept curved ram-demon horns, fiery eyes & jagged fiend wings
    for side in (-1.0, 1.0):
        b.add_tube(
            f"Dem_Horn_{int(side)}",
            [head + Vector((side * 0.09, -0.02, 0.12)), head + Vector((side * 0.24, 0.12, 0.30)), head + Vector((side * 0.18, 0.06, 0.48))],
            [0.048, 0.032, 0.012], "demon_horn", weights={"head": 1.0}, segs=6,
        )
        b.add_sphere(f"Dem_Eye_{int(side)}", head + Vector((side * 0.050, -0.105, 0.035)), (0.020, 0.016, 0.014), (0, 0, 0), "hell_eye", weights={"head": 1.0}, subdiv=2)
        # Tapered bat-fiend wings
        wr = chest + Vector((side * 0.14, 0.14, 0.14))
        wt = chest + Vector((side * 0.72, 0.36, 0.64))
        we = chest + Vector((side * 1.04, 0.48, 0.16))
        b.add_tube(f"Dem_WingBone_{int(side)}", [wr, wt, we], [0.056, 0.040, 0.018], "demon_dark", weights={"spine_02": 1.0}, segs=6)
        b.add_cone(f"Dem_WingMemA_{int(side)}", wr.lerp(wt, 0.56) + Vector((0, 0.02, -0.20)), 0.34, 0.06, 0.58, (168, side * 24, side * -18), "demon_hide", weights={"spine_02": 1.0}, segs=4, bevel=0.01)
        b.add_cone(f"Dem_WingMemB_{int(side)}", wt.lerp(we, 0.46) + Vector((0, 0.02, -0.20)), 0.30, 0.05, 0.56, (166, side * -26, side * -22), "demon_dark", weights={"spine_02": 1.0}, segs=4, bevel=0.01)
    # Barbed demon tail
    b.add_tube(
        "Dem_Tail",
        [pelv + Vector((0, 0.14, 0.0)), pelv + Vector((0, 0.44, -0.14)), pelv + Vector((0.08, 0.68, 0.14))],
        [0.055, 0.038, 0.016], "demon_hide", weights={"pelvis": 1.0}, segs=6,
    )
    # Glowing serrated hellblade in right hand
    b.add_box("Dem_Blade", hand_r + Vector((0.0, -0.36, -0.06)), (0.06, 0.78, 0.12), (0, 0, 0), "magma_glow", weights={"hand_r": 1.0}, bevel=0.012)
    b.add_box("Dem_Guard", hand_r + Vector((0.0, -0.04, -0.06)), (0.24, 0.06, 0.06), (0, 0, 0), "abyss_iron", weights={"hand_r": 1.0}, bevel=0.008)


# 7. SK_Mon_DemonLord (深渊魔王 / 卡萨诺尔: towering obsidian-magma Overlord on SK_Mon_Valdras SKEL_Human boss rig)
def _regrade_demon_lord_base(body: bpy.types.Object) -> None:
    w4._strip_outline_slot(body)
    w4._fill_mesh_preset(body.data, "demon_dark")


def _sculpt_demon_lord(b: w4.SculptBuilder) -> None:
    chest = b.bone_pos("spine_02", 0.5)
    head = b.bone_pos("head", 0.5)
    hand_r = b.bone_pos("hand_r", 0.5)
    hand_l = b.bone_pos("hand_l", 0.5)

    # Colossal obsidian plate cuirass with glowing Abyssfire magma furnace core
    b.add_box("DL_Cuirass", chest + Vector((0, -0.04, 0.06)), (0.78, 0.56, 0.68), (0, 0, 0), "basalt_black", weights={"spine_02": 1.0}, bevel=0.04)
    b.add_sphere("DL_AbyssHeart", chest + Vector((0, -0.30, 0.08)), (0.18, 0.10, 0.22), (0, 0, 0), "magma_glow", weights={"spine_02": 1.0}, subdiv=2)
    b.add_torus("DL_HeartCrown", chest + Vector((0, -0.31, 0.08)), 0.21, 0.032, (90, 0, 0), "abyss_gold", weights={"spine_02": 1.0}, major_seg=14, minor_seg=6)

    # Massive horned pauldron spikes + great sweeping demon-lord wings
    for side in (-1.0, 1.0):
        sp = chest + Vector((side * 0.52, 0.0, 0.28))
        b.add_box(f"DL_Pauldron_{int(side)}", sp, (0.44, 0.44, 0.34), (0, side * -18, 0), "basalt_black", weights={"spine_02": 1.0}, bevel=0.04)
        b.add_cone(f"DL_PauldronSpike_{int(side)}", sp + Vector((side * 0.14, 0.0, 0.34)), 0.10, 0.018, 0.46, (0, side * 22, 0), "abyss_gold", weights={"spine_02": 1.0}, segs=6)
        # Great tapered overlord wings
        wr = chest + Vector((side * 0.22, 0.18, 0.18))
        wt = chest + Vector((side * 1.05, 0.48, 1.02))
        we = chest + Vector((side * 1.52, 0.62, 0.22))
        b.add_tube(f"DL_WingArm_{int(side)}", [wr, wt, we], [0.095, 0.072, 0.026], "basalt_black", weights={"spine_02": 1.0}, segs=7)
        b.add_cone(f"DL_WingMemA_{int(side)}", wr.lerp(wt, 0.56) + Vector((0, 0.03, -0.32)), 0.48, 0.09, 0.92, (168, side * 26, side * -18), "demon_hide", weights={"spine_02": 1.0}, segs=4, bevel=0.012)
        b.add_cone(f"DL_WingMemB_{int(side)}", wt.lerp(we, 0.46) + Vector((0, 0.03, -0.30)), 0.44, 0.08, 0.88, (166, side * -26, side * -22), "void_crystal", weights={"spine_02": 1.0}, segs=4, bevel=0.012)
        # Colossal crowned overlord horns
        b.add_tube(
            f"DL_Horn_{int(side)}",
            [head + Vector((side * 0.12, -0.02, 0.14)), head + Vector((side * 0.36, 0.14, 0.42)), head + Vector((side * 0.28, 0.02, 0.74))],
            [0.072, 0.048, 0.016], "demon_horn", weights={"head": 1.0}, segs=7,
        )
        b.add_sphere(f"DL_Eye_{int(side)}", head + Vector((side * 0.062, -0.145, 0.045)), (0.028, 0.022, 0.020), (0, 0, 0), "hell_eye", weights={"head": 1.0}, subdiv=2)

    # Floating obsidian-gold Iron Crown of the Abyss above head
    b.add_torus("DL_Crown", head + Vector((0, 0, 0.30)), 0.24, 0.036, (0, 0, 0), "abyss_gold", weights={"head": 1.0}, major_seg=14, minor_seg=6)
    b.add_cone("DL_CrownJewel", head + Vector((0, -0.22, 0.42)), 0.06, 0.01, 0.24, (0, 0, 0), "void_bright", weights={"head": 1.0}, segs=6)

    # Colossal blazing Abyssfire Greatsword in right hand + void-orb gauntlet in left
    b.add_box("DL_Greatsword", hand_r + Vector((0.0, -0.78, -0.06)), (0.10, 1.56, 0.22), (0, 0, 0), "magma_glow", weights={"hand_r": 1.0}, bevel=0.02)
    b.add_box("DL_SwordHilt", hand_r + Vector((0.0, -0.04, -0.06)), (0.44, 0.10, 0.10), (0, 0, 0), "abyss_gold", weights={"hand_r": 1.0}, bevel=0.015)
    b.add_sphere("DL_VoidGauntlet", hand_l + Vector((0, -0.06, -0.04)), (0.20, 0.20, 0.22), (0, 0, 0), "void_bright", weights={"hand_l": 1.0}, subdiv=2)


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
    targets = args.asset or list(B4_ASSETS)
    with open(MANIFEST_PATH, encoding="utf-8") as f:
        manifest = json.load(f)

    static_specs: dict[str, dict[str, Any]] = {
        "SM_Foliage_Abyss_CharredTree": dict(
            category="Foliage", out_dir=FOLIAGE_DIR, palette="Foliage_Plains", outline_cls="decor",
            game_ids=["charred_tree", "dead_tree"], sockets=[], sculpt_fn=_sculpt_charred_tree,
            notes="Phase B4 Ch5 Abyss Rift gnarled charred volcanic tree with glowing magma fissures.", max_tris=4600, bump_scale=28.0,
        ),
        "SM_Rock_Abyss_BasaltSpire": dict(
            category="Rocks", out_dir=ROCKS_DIR, palette="Props_March", outline_cls="decor",
            game_ids=["outcrop_abyss", "boulder_basalt", "rock_basalt"], sockets=[], sculpt_fn=_sculpt_basalt_spire,
            notes="Phase B4 Ch5 clustered hexagonal volcanic basalt spire outcrop with magma core.", max_tris=4200, bump_scale=24.0,
        ),
        "SM_Prop_Abyss_VoidCrystal": dict(
            category="Props", out_dir=PROPS_DIR, palette="Props_March", outline_cls="interactive",
            game_ids=["crystal", "crystal_blue"], sockets=[], sculpt_fn=_sculpt_void_crystal,
            notes="Phase B4 Ch5 Abyss Rift levitating void-amethyst crystal cluster with iron ward ring.", max_tris=4400, bump_scale=22.0,
        ),
        "SM_Prop_Abyss_OutpostFort": dict(
            category="Props", out_dir=PROPS_DIR, palette="Props_March", outline_cls="decor",
            game_ids=["setpiece_abyss_outpost"], sockets=[], sculpt_fn=_sculpt_outpost_fort,
            notes="Phase B4 Ch5 Abyss Rift iron-spiked obsidian bastion outpost camp architecture.", max_tris=5200, bump_scale=24.0,
        ),
        "SM_Prop_Abyss_CorruptedSeal": dict(
            category="Props", out_dir=PROPS_DIR, palette="Props_March", outline_cls="interactive",
            game_ids=["ritual_circle", "story_ar_corrupted_seal"], sockets=[], sculpt_fn=_sculpt_corrupted_seal,
            notes="Phase B4 Ch5 corrupted obsidian ritual seal ring with shattered void obelisks.", max_tris=5000, bump_scale=26.0,
        ),
    }

    shipped: dict[str, Any] = {}
    for aid in targets:
        if aid in static_specs:
            entry = b1.forge_static_b1_asset(asset_id=aid, size=args.size, samples=args.samples, device=args.device, **static_specs[aid])
        elif aid == "SK_Mon_LesserDemon":
            entry = w4.forge_skeletal_monster(
                asset_id="SK_Mon_LesserDemon", base_asset="SK_Mon_RisenFootman", skeleton_name="SKEL_Human",
                clip_library="SK_Mon_RisenFootman", outline_cls="monster",
                regrade_fn=_regrade_lesser_demon_base, sculpt_fn=_sculpt_lesser_demon,
                notes="Phase B4 Ch5 & Labyrinth Horned Brimstone Lesser Demon, Imp, Succubus & Fiend on SKEL_Human rig.",
                base_manifest_entry=manifest["assets"]["SK_Mon_RisenFootman"],
                size=args.size, samples=args.samples, device=args.device,
            )
            entry["gameIds"] = [
                "monster_lesser_demon", "lesser_demon",
                "monster_imp", "imp",
                "monster_succubus", "succubus",
                "monster_dungeon_fiend", "monster_dungeon_shade",
                "monster_dungeon_mid_boss", "monster_void_herald",
            ]
        elif aid == "SK_Mon_DemonLord":
            entry = w4.forge_skeletal_monster(
                asset_id="SK_Mon_DemonLord", base_asset="SK_Mon_Valdras", skeleton_name="SKEL_Human",
                clip_library="SK_Mon_Valdras", outline_cls="boss",
                regrade_fn=_regrade_demon_lord_base, sculpt_fn=_sculpt_demon_lord,
                notes="Phase B4 Ch5 & Labyrinth Crowned Obsidian-Magma Demon Lord & Abyss Lord Boss on SKEL_Human boss rig.",
                base_manifest_entry=manifest["assets"]["SK_Mon_Valdras"],
                size=args.size, samples=args.samples, device=args.device,
            )
            entry["gameIds"] = [
                "monster_demon_lord", "demon_lord",
                "monster_dungeon_boss", "dungeon_abyss_lord",
            ]
        else:
            raise SystemExit(f"Unknown Phase B4 asset: {aid}")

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
        print(f"[forge_b4_abyss] Updated manifest.json with {len(shipped)} Phase B4 2K PBR assets", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
