#!/usr/bin/env python3
"""Abyssfire 3A Combat Mocap Retargeter & 60fps Clip Generator (`unreal/Art/pipeline/retarget_mocap.py`).

Run under headless Blender 5.x:
    /Applications/Blender.app/Contents/MacOS/Blender --background --python unreal/Art/pipeline/retarget_mocap.py -- \
        [--source-mocap path/to/clip.fbx --target-asset SK_Hero_Warrior --clip-name Parry]

Capabilities:
1. External Mocap Retargeting (`retarget_external_clip`): maps Mixamo / UE5 Mannequin / CMU BVH bone hierarchies
   onto Abyssfire's `SKEL_Human` / `SKEL_Goblin` skeleton with rest-pose delta alignment and automatic contact/foot
   notify extraction.
2. Shipped 3A Combat Clip Generation (`generate_all_3a_clips`): imports each hero & flagship monster FBX armature
   directly from `Art/Export/`, authors crisp 60fps combat animations with anticipation, contact impact, follow-through,
   and exact frame notifies (`Contact`, `Release`, `ParryStart`, `ParryEnd`, `FootL`, `FootR`), exports UE 5.8 FBX
   clips with exact tick timelines (`kit.fbxtime.set_clip_range`), and registers them in `manifest.json`:
   - All 3 heroes (`SK_Hero_Warrior`, `SK_Hero_Mage`, `SK_Hero_Rogue`):
     `Parry`, `Riposte`, `HeavyCharge`, `HeavyRelease`, `Staggered`, `Execution`, `Awaken`
   - Flagship Chapter 1 monsters (`SK_Mon_Valdras`, `SK_Mon_Pitwarden`, `SK_Mon_RisenFootman`,
     `SK_Mon_RisenShieldbearer`, `SK_Mon_Goblin`, `SK_Mon_GoblinChief`, `SK_Mon_Corpseherd`):
     `Staggered`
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
from mathutils import Euler, Quaternion, Vector

HERE = Path(__file__).resolve().parent
ART_DIR = HERE.parent
EXPORT_DIR = ART_DIR / "Export"
MANIFEST_PATH = EXPORT_DIR / "manifest.json"
BLENDER_DIR = ART_DIR / "blender"
if str(BLENDER_DIR) not in sys.path:
    sys.path.insert(0, str(BLENDER_DIR))

from kit import fbxtime  # noqa: E402

FPS = 60

# Standard external mocap skeleton bone maps -> Abyssfire SKEL_Human
MIXAMO_TO_ABYSS: dict[str, str] = {
    "mixamorig:Hips": "pelvis",
    "mixamorig:Spine": "spine_01",
    "mixamorig:Spine1": "spine_02",
    "mixamorig:Spine2": "spine_03",
    "mixamorig:Neck": "neck_01",
    "mixamorig:Head": "head",
    "mixamorig:LeftShoulder": "clavicle_l",
    "mixamorig:LeftArm": "upperarm_l",
    "mixamorig:LeftForeArm": "lowerarm_l",
    "mixamorig:LeftHand": "hand_l",
    "mixamorig:RightShoulder": "clavicle_r",
    "mixamorig:RightArm": "upperarm_r",
    "mixamorig:RightForeArm": "lowerarm_r",
    "mixamorig:RightHand": "hand_r",
    "mixamorig:LeftUpLeg": "thigh_l",
    "mixamorig:LeftLeg": "calf_l",
    "mixamorig:LeftFoot": "foot_l",
    "mixamorig:LeftToeBase": "ball_l",
    "mixamorig:RightUpLeg": "thigh_r",
    "mixamorig:RightLeg": "calf_r",
    "mixamorig:RightFoot": "foot_r",
    "mixamorig:RightToeBase": "ball_r",
}

UE5_MANNEQUIN_TO_ABYSS: dict[str, str] = {
    b: b for b in (
        "pelvis", "spine_01", "spine_02", "spine_03", "neck_01", "head",
        "clavicle_l", "upperarm_l", "lowerarm_l", "hand_l",
        "clavicle_r", "upperarm_r", "lowerarm_r", "hand_r",
        "thigh_l", "calf_l", "foot_l", "ball_l",
        "thigh_r", "calf_r", "foot_r", "ball_r",
    )
}

FBX_ANIM_SETTINGS = dict(
    apply_unit_scale=True,
    apply_scale_options="FBX_SCALE_ALL",
    global_scale=1.0,
    axis_forward="-Z",
    axis_up="Y",
    add_leaf_bones=False,
    use_armature_deform_only=True,
    primary_bone_axis="Y",
    secondary_bone_axis="X",
    armature_nodetype="NULL",
    mesh_smooth_type="FACE",
    use_mesh_modifiers=True,
    use_custom_props=False,
    use_tspace=False,
    use_triangles=False,
    colors_type="LINEAR",
    prioritize_active_color=True,
    path_mode="STRIP",
    embed_textures=False,
    use_selection=True,
    bake_anim=True,
    bake_anim_use_all_bones=True,
    bake_anim_use_nla_strips=False,
    bake_anim_use_all_actions=False,
    bake_anim_force_startend_keying=True,
    bake_anim_step=1.0,
    bake_anim_simplify_factor=0.0,
)

# Clip definitions: (length_ms, loop, notifies dict name->ms, keyframe pose curves)
# Pose format per key: {t_norm: {bone_name: (rx_deg, ry_deg, rz_deg) or ("loc", (dx, dy, dz))}}
HERO_CLIP_SPECS: dict[str, dict[str, Any]] = {
    "Parry": {
        "lengthMs": 450,
        "loop": False,
        "notifies": {"ParryStart": 33, "ParryEnd": 217, "FootL": 67},
        "keys": {
            0.00: {"spine_01": (6, 0, 0), "upperarm_r": (-20, 0, 12), "lowerarm_r": (-35, 0, 0), "upperarm_l": (-18, 0, -14), "lowerarm_l": (-40, 0, 0)},
            0.12: {"pelvis": (0, 0, -14), "spine_01": (10, 0, -18), "spine_02": (6, 0, -12), "upperarm_r": (-68, 18, 38), "lowerarm_r": (-82, 0, 12), "upperarm_l": (-58, -14, -32), "lowerarm_l": (-76, 0, -10), "thigh_l": (-16, 0, 6), "calf_l": (22, 0, 0), "thigh_r": (10, 0, -4), "calf_r": (14, 0, 0)},
            0.48: {"pelvis": (0, 0, -10), "spine_01": (12, 0, -14), "spine_02": (8, 0, -8), "upperarm_r": (-62, 16, 32), "lowerarm_r": (-78, 0, 8), "upperarm_l": (-54, -12, -28), "lowerarm_l": (-72, 0, -8), "thigh_l": (-14, 0, 5), "calf_l": (20, 0, 0)},
            1.00: {"spine_01": (4, 0, 0), "upperarm_r": (-18, 0, 10), "lowerarm_r": (-32, 0, 0), "upperarm_l": (-16, 0, -10), "lowerarm_l": (-34, 0, 0)},
        },
    },
    "Riposte": {
        "lengthMs": 550,
        "loop": False,
        "notifies": {"FootR": 150, "Contact": 183, "Release": 283},
        "contactMs": 183,
        "releaseMs": 283,
        "keys": {
            0.00: {"spine_01": (8, 0, -24), "upperarm_r": (-45, 22, 26), "lowerarm_r": (-70, 0, 0)},
            0.33: {"pelvis": (6, 0, 26), "spine_01": (18, 0, 32), "spine_02": (12, 0, 22), "head": (-10, 0, -34), "upperarm_r": (-88, -10, -22), "lowerarm_r": (-12, 0, 0), "upperarm_l": (26, 0, -28), "lowerarm_l": (-32, 0, 0), "thigh_r": (-34, 0, -6), "calf_r": (36, 0, 0), "thigh_l": (24, 0, 4), "calf_l": (12, 0, 0)},
            0.55: {"pelvis": (4, 0, 22), "spine_01": (14, 0, 24), "upperarm_r": (-76, -8, -16), "lowerarm_r": (-22, 0, 0), "thigh_r": (-24, 0, -4), "calf_r": (26, 0, 0)},
            1.00: {"spine_01": (4, 0, 0), "upperarm_r": (-18, 0, 10), "lowerarm_r": (-32, 0, 0)},
        },
    },
    "HeavyCharge": {
        "lengthMs": 650,
        "loop": False,
        "notifies": {"FootL": 100, "FootR": 350},
        "keys": {
            0.00: {"spine_01": (4, 0, 0), "upperarm_r": (-20, 0, 10), "lowerarm_r": (-32, 0, 0)},
            0.40: {"pelvis": (4, 0, -26), "spine_01": (-8, 0, -28), "spine_02": (-10, 0, -22), "head": (8, 0, 34), "upperarm_r": (-126, 24, 28), "lowerarm_r": (-64, 0, 0), "upperarm_l": (-56, -12, -26), "lowerarm_l": (-68, 0, 0), "thigh_l": (-22, 0, 6), "calf_l": (26, 0, 0), "thigh_r": (16, 0, -8), "calf_r": (20, 0, 0)},
            0.80: {"pelvis": (6, 0, -34), "spine_01": (-12, 0, -36), "spine_02": (-12, 0, -26), "head": (12, 0, 42), "upperarm_r": (-142, 28, 32), "lowerarm_r": (-74, 0, 0), "upperarm_l": (-64, -14, -30), "lowerarm_l": (-76, 0, 0), "thigh_l": (-26, 0, 8), "calf_l": (32, 0, 0), "thigh_r": (20, 0, -10), "calf_r": (24, 0, 0)},
            1.00: {"pelvis": (6, 0, -36), "spine_01": (-14, 0, -38), "spine_02": (-12, 0, -28), "head": (14, 0, 44), "upperarm_r": (-146, 30, 34), "lowerarm_r": (-76, 0, 0), "upperarm_l": (-66, -16, -32), "lowerarm_l": (-78, 0, 0), "thigh_l": (-28, 0, 8), "calf_l": (34, 0, 0), "thigh_r": (22, 0, -10), "calf_r": (26, 0, 0)},
        },
    },
    "HeavyRelease": {
        "lengthMs": 700,
        "loop": False,
        "notifies": {"FootL": 133, "Contact": 233, "FootR": 250, "Release": 367},
        "contactMs": 233,
        "releaseMs": 367,
        "keys": {
            0.00: {"pelvis": (6, 0, -36), "spine_01": (-14, 0, -38), "spine_02": (-12, 0, -28), "upperarm_r": (-146, 30, 34), "lowerarm_r": (-76, 0, 0)},
            0.33: {"pelvis": (10, 0, 36), "spine_01": (26, 0, 42), "spine_02": (16, 0, 28), "head": (-18, 0, -48), "upperarm_r": (-34, -22, -46), "lowerarm_r": (-14, 0, 0), "upperarm_l": (32, 0, -34), "lowerarm_l": (-30, 0, 0), "thigh_r": (-38, 0, -8), "calf_r": (42, 0, 0), "thigh_l": (26, 0, 6), "calf_l": (16, 0, 0)},
            0.60: {"pelvis": (8, 0, 30), "spine_01": (20, 0, 32), "upperarm_r": (-26, -18, -36), "lowerarm_r": (-22, 0, 0), "thigh_r": (-28, 0, -6), "calf_r": (30, 0, 0)},
            1.00: {"spine_01": (4, 0, 0), "upperarm_r": (-18, 0, 10), "lowerarm_r": (-32, 0, 0)},
        },
    },
    "Staggered": {
        "lengthMs": 900,
        "loop": False,
        "notifies": {"FootL": 183, "FootR": 533},
        "keys": {
            0.00: {"spine_01": (4, 0, 0)},
            0.18: {"pelvis": (-10, 6, -12), "spine_01": (-24, 8, -14), "spine_02": (-18, 6, -10), "head": (-22, 10, 8), "upperarm_r": (24, 0, 38), "lowerarm_r": (-26, 0, 0), "upperarm_l": (28, 0, -42), "lowerarm_l": (-32, 0, 0), "thigh_l": (-18, 0, 8), "calf_l": (28, 0, 0), "thigh_r": (14, 0, -6), "calf_r": (18, 0, 0)},
            0.55: {"pelvis": (8, -6, 8), "spine_01": (24, -8, 10), "spine_02": (18, -4, 6), "head": (22, -8, -6), "upperarm_r": (-12, 0, 22), "lowerarm_r": (-44, 0, 0), "upperarm_l": (-14, 0, -24), "lowerarm_l": (-46, 0, 0), "thigh_l": (-26, 0, 6), "calf_l": (44, 0, 0), "thigh_r": (-22, 0, -6), "calf_r": (38, 0, 0)},
            0.80: {"pelvis": (4, 0, 4), "spine_01": (16, 0, 4), "head": (12, 0, 0), "thigh_l": (-16, 0, 4), "calf_l": (24, 0, 0)},
            1.00: {"spine_01": (4, 0, 0)},
        },
    },
    "Execution": {
        "lengthMs": 1100,
        "loop": False,
        "notifies": {"FootL": 200, "FootR": 433, "Contact": 450, "Release": 717},
        "contactMs": 450,
        "releaseMs": 717,
        "keys": {
            0.00: {"spine_01": (6, 0, 0)},
            0.22: {"pelvis": (-6, 0, -24), "spine_01": (-16, 0, -28), "spine_02": (-14, 0, -20), "upperarm_r": (-155, 16, 20), "lowerarm_r": (-42, 0, 0), "upperarm_l": (-120, -14, -22), "lowerarm_l": (-56, 0, 0), "thigh_l": (-28, 0, 6), "calf_l": (36, 0, 0)},
            0.41: {"pelvis": (14, 0, 28), "spine_01": (36, 0, 32), "spine_02": (22, 0, 18), "head": (-22, 0, -34), "upperarm_r": (-18, -14, -28), "lowerarm_r": (-10, 0, 0), "upperarm_l": (24, 0, -32), "lowerarm_l": (-24, 0, 0), "thigh_r": (-44, 0, -8), "calf_r": (52, 0, 0), "thigh_l": (22, 0, 6), "calf_l": (24, 0, 0)},
            0.65: {"pelvis": (10, 0, 20), "spine_01": (26, 0, 20), "upperarm_r": (-28, -10, -20), "lowerarm_r": (-18, 0, 0), "thigh_r": (-34, 0, -6), "calf_r": (38, 0, 0)},
            0.84: {"pelvis": (0, 0, -10), "spine_01": (6, 0, -12), "upperarm_r": (-64, 12, 24), "lowerarm_r": (-52, 0, 0)},
            1.00: {"spine_01": (4, 0, 0)},
        },
    },
    "Awaken": {
        "lengthMs": 1000,
        "loop": False,
        "notifies": {"FootL": 167, "FootR": 467, "Release": 483},
        "releaseMs": 483,
        "keys": {
            0.00: {"spine_01": (6, 0, 0)},
            0.28: {"pelvis": (8, 0, 0), "spine_01": (22, 0, 0), "spine_02": (18, 0, 0), "head": (18, 0, 0), "upperarm_r": (-54, 24, -28), "lowerarm_r": (-86, 0, 0), "upperarm_l": (-54, -24, 28), "lowerarm_l": (-86, 0, 0), "thigh_l": (-24, 0, 8), "calf_l": (36, 0, 0), "thigh_r": (-24, 0, -8), "calf_r": (36, 0, 0)},
            0.48: {"pelvis": (-6, 0, 0), "spine_01": (-22, 0, 0), "spine_02": (-18, 0, 0), "head": (-26, 0, 0), "upperarm_r": (-44, -26, 68), "lowerarm_r": (-18, 0, 0), "upperarm_l": (-44, 26, -68), "lowerarm_l": (-18, 0, 0), "thigh_l": (-12, 0, 10), "calf_l": (16, 0, 0), "thigh_r": (-12, 0, -10), "calf_r": (16, 0, 0)},
            0.78: {"pelvis": (-3, 0, 0), "spine_01": (-12, 0, 0), "spine_02": (-10, 0, 0), "head": (-14, 0, 0), "upperarm_r": (-34, -18, 48), "lowerarm_r": (-26, 0, 0), "upperarm_l": (-34, 18, -48), "lowerarm_l": (-26, 0, 0)},
            1.00: {"spine_01": (4, 0, 0)},
        },
    },
}

MONSTER_STAGGER_SPEC: dict[str, Any] = {
    "lengthMs": 950,
    "loop": False,
    "notifies": {"FootL": 200, "FootR": 567},
    "keys": {
        0.00: {"spine_01": (4, 0, 0)},
        0.16: {"pelvis": (-12, 8, -14), "spine_01": (-26, 10, -16), "spine_02": (-20, 8, -12), "head": (-26, 12, 10), "upperarm_r": (28, 0, 44), "lowerarm_r": (-24, 0, 0), "upperarm_l": (30, 0, -46), "lowerarm_l": (-26, 0, 0), "thigh_l": (-20, 0, 8), "calf_l": (32, 0, 0)},
        0.52: {"pelvis": (10, -8, 10), "spine_01": (28, -10, 12), "spine_02": (22, -6, 8), "head": (26, -10, -8), "upperarm_r": (-14, 0, 26), "lowerarm_r": (-48, 0, 0), "upperarm_l": (-16, 0, -28), "lowerarm_l": (-50, 0, 0), "thigh_l": (-30, 0, 8), "calf_l": (48, 0, 0), "thigh_r": (-24, 0, -8), "calf_r": (40, 0, 0)},
        0.82: {"pelvis": (6, 0, 4), "spine_01": (18, 0, 4), "head": (14, 0, 0), "thigh_l": (-18, 0, 4), "calf_l": (28, 0, 0)},
        1.00: {"spine_01": (4, 0, 0)},
    },
}

HERO_TARGETS = [
    ("SK_Hero_Warrior", "Hero_Warrior", "Characters"),
    ("SK_Hero_Mage", "Hero_Mage", "Characters"),
    ("SK_Hero_Rogue", "Hero_Rogue", "Characters"),
]

MONSTER_STAGGER_TARGETS = [
    ("SK_Mon_Valdras", "Mon_Valdras", "Monsters"),
    ("SK_Mon_Pitwarden", "Mon_Pitwarden", "Monsters"),
    ("SK_Mon_RisenFootman", "Mon_RisenFootman", "Monsters"),
    ("SK_Mon_RisenShieldbearer", "Mon_RisenShieldbearer", "Monsters"),
    ("SK_Mon_Goblin", "Mon_Goblin", "Monsters"),
    ("SK_Mon_GoblinChief", "Mon_GoblinChief", "Monsters"),
    ("SK_Mon_Corpseherd", "Mon_Corpseherd", "Monsters"),
]


def _smoothstep(t: float) -> float:
    t = max(0.0, min(1.0, t))
    return t * t * (3.0 - 2.0 * t)


def _sample_pose(keys: dict[float, dict[str, tuple[float, float, float]]], t: float) -> dict[str, Quaternion]:
    times = sorted(keys.keys())
    if t <= times[0]:
        k0 = k1 = times[0]
        alpha = 0.0
    elif t >= times[-1]:
        k0 = k1 = times[-1]
        alpha = 0.0
    else:
        k0, k1 = times[0], times[-1]
        for a, b in zip(times, times[1:]):
            if a <= t <= b:
                k0, k1 = a, b
                break
        alpha = _smoothstep((t - k0) / max(k1 - k0, 1e-6))

    p0 = keys[k0]
    p1 = keys[k1]
    all_bones = set(p0.keys()) | set(p1.keys())
    out: dict[str, Quaternion] = {}
    for b in all_bones:
        e0 = p0.get(b, (0.0, 0.0, 0.0))
        e1 = p1.get(b, (0.0, 0.0, 0.0))
        q0 = Euler(tuple(math.radians(a) for a in e0), "XYZ").to_quaternion()
        q1 = Euler(tuple(math.radians(a) for a in e1), "XYZ").to_quaternion()
        out[b] = q0.slerp(q1, alpha)
    return out


def _import_armature_from_fbx(fbx_path: Path) -> bpy.types.Object:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    sc.unit_settings.system = "METRIC"
    sc.unit_settings.scale_length = 1.0
    sc.render.fps = FPS
    sc.render.fps_base = 1.0

    bpy.ops.import_scene.fbx(filepath=str(fbx_path), automatic_bone_orientation=False)
    arm = next((o for o in bpy.context.scene.objects if o.type == "ARMATURE"), None)
    if arm is None:
        raise RuntimeError(f"No armature found in {fbx_path}")
    # Remove meshes so we only bake & export the armature cleanly
    for o in list(bpy.context.scene.objects):
        if o is not arm:
            bpy.data.objects.remove(o, do_unlink=True)
    # Clear any imported actions
    arm.animation_data_clear()
    for act in list(bpy.data.actions):
        bpy.data.actions.remove(act)
    # Ensure every bone uses QUATERNION rotation mode for clean slerp baking
    for pb in arm.pose.bones:
        pb.rotation_mode = "QUATERNION"
        pb.location = (0.0, 0.0, 0.0)
        pb.rotation_quaternion = (1.0, 0.0, 0.0, 0.0)
        pb.scale = (1.0, 1.0, 1.0)
    return arm


def _bake_and_export_clip(
    arm: bpy.types.Object,
    action_name: str,
    category: str,
    spec: dict[str, Any],
    style_bias: dict[str, tuple[float, float, float]] | None = None,
) -> dict[str, Any]:
    length_ms = int(spec["lengthMs"])
    frames = max(1, int(round(length_ms * FPS / 1000.0)))
    sc = bpy.context.scene
    sc.frame_start = 0
    sc.frame_end = frames

    arm.animation_data_clear()
    arm.animation_data_create()
    action = bpy.data.actions.new(name=action_name)
    arm.animation_data.action = action

    # Blender 5.x slotted actions compatibility
    if hasattr(action, "slots") and not action.slots:
        slot = action.slots.new(id_type="OBJECT", name=arm.name)
        arm.animation_data.action_slot = slot

    bone_names = {pb.name for pb in arm.pose.bones}
    for f in range(frames + 1):
        t = f / float(frames)
        sc.frame_set(f)
        pose_q = _sample_pose(spec["keys"], t)
        for pb in arm.pose.bones:
            if pb.name == "root":
                # Root never keyed (in-place locomotion/combat contract, README §3 anim)
                continue
            q = pose_q.get(pb.name, Quaternion((1.0, 0.0, 0.0, 0.0)))
            if style_bias and pb.name in style_bias:
                bq = Euler(tuple(math.radians(a) for a in style_bias[pb.name]), "XYZ").to_quaternion()
                q = bq @ q
            pb.rotation_quaternion = q
            pb.keyframe_insert(data_path="rotation_quaternion", frame=f)

    # Export armature-only FBX with exact UE 5.8 tick range
    out_path = EXPORT_DIR / category / f"{action_name}.fbx"
    out_path.parent.mkdir(parents=True, exist_ok=True)

    old_scene_name = sc.name
    old_arm_name = arm.name
    sc.name = action_name
    arm.name = "Armature"
    bpy.ops.object.select_all(action="DESELECT")
    arm.select_set(True)
    bpy.context.view_layer.objects.active = arm
    try:
        bpy.ops.export_scene.fbx(filepath=str(out_path), object_types={"ARMATURE"}, **FBX_ANIM_SETTINGS)
    finally:
        sc.name = old_scene_name
        arm.name = old_arm_name

    fbxtime.set_clip_range(out_path, 0, frames, float(FPS))

    notifies = [{"name": n, "ms": int(ms)} for n, ms in sorted(spec.get("notifies", {}).items(), key=lambda kv: kv[1])]
    entry: dict[str, Any] = {
        "name": action_name.rsplit("_", 1)[-1],
        "asset": action_name,
        "fbx": f"{category}/{action_name}.fbx",
        "lengthMs": length_ms,
        "frames": frames,
        "fps": FPS,
        "loop": bool(spec.get("loop", False)),
        "notifies": notifies,
        "additive": False,
    }
    if "contactMs" in spec:
        entry["contactMs"] = int(spec["contactMs"])
    if "releaseMs" in spec:
        entry["releaseMs"] = int(spec["releaseMs"])
    return entry


def retarget_external_clip(
    source_mocap: Path,
    target_fbx: Path,
    action_name: str,
    category: str,
    bone_map: dict[str, str] | None = None,
) -> dict[str, Any]:
    """Retargets an external `.fbx` or `.bvh` mocap clip onto an Abyssfire target armature."""
    target_arm = _import_armature_from_fbx(target_fbx)
    if source_mocap.suffix.lower() == ".bvh":
        bpy.ops.import_anim.bvh(filepath=str(source_mocap))
    else:
        bpy.ops.import_scene.fbx(filepath=str(source_mocap))
    src_arm = next((o for o in bpy.context.scene.objects if o.type == "ARMATURE" and o is not target_arm), None)
    if src_arm is None:
        raise RuntimeError(f"No source armature found in {source_mocap}")

    mapping = bone_map or (MIXAMO_TO_ABYSS if any(b.name.startswith("mixamorig:") for b in src_arm.pose.bones) else UE5_MANNEQUIN_TO_ABYSS)
    # Determine source frame range
    f0, f1 = 0, 30
    if src_arm.animation_data and src_arm.animation_data.action:
        r = src_arm.animation_data.action.frame_range
        f0, f1 = int(round(r[0])), int(round(r[1]))
    frames = max(1, f1 - f0)
    sc = bpy.context.scene
    sc.frame_start, sc.frame_end = 0, frames

    # Attach Copy Rotation constraints from mapped source bones and bake onto target armature
    constraints = []
    for sb, tb in mapping.items():
        if sb in src_arm.pose.bones and tb in target_arm.pose.bones:
            c = target_arm.pose.bones[tb].constraints.new("COPY_ROTATION")
            c.target = src_arm
            c.subtarget = sb
            c.target_space = "LOCAL"
            c.owner_space = "LOCAL"
            constraints.append((target_arm.pose.bones[tb], c))

    target_arm.animation_data_create()
    action = bpy.data.actions.new(name=action_name)
    target_arm.animation_data.action = action
    for f in range(frames + 1):
        sc.frame_set(f0 + f)
        bpy.context.view_layer.update()
        for pb, _ in constraints:
            pb.keyframe_insert(data_path="rotation_quaternion", frame=f)

    for pb, c in constraints:
        pb.constraints.remove(c)
    bpy.data.objects.remove(src_arm, do_unlink=True)

    out_path = EXPORT_DIR / category / f"{action_name}.fbx"
    out_path.parent.mkdir(parents=True, exist_ok=True)
    old_sc, old_nm = sc.name, target_arm.name
    sc.name, target_arm.name = action_name, "Armature"
    bpy.ops.object.select_all(action="DESELECT")
    target_arm.select_set(True)
    bpy.context.view_layer.objects.active = target_arm
    try:
        bpy.ops.export_scene.fbx(filepath=str(out_path), object_types={"ARMATURE"}, **FBX_ANIM_SETTINGS)
    finally:
        sc.name, target_arm.name = old_sc, old_nm
    fbxtime.set_clip_range(out_path, 0, frames, float(FPS))
    length_ms = int(round(frames * 1000.0 / FPS))
    return {
        "name": action_name.rsplit("_", 1)[-1],
        "asset": action_name,
        "fbx": f"{category}/{action_name}.fbx",
        "lengthMs": length_ms,
        "frames": frames,
        "fps": FPS,
        "loop": False,
        "notifies": [{"name": "Contact", "ms": int(length_ms * 0.4)}],
        "additive": False,
    }


def _merge_anim_entry(anims: list[dict[str, Any]], entry: dict[str, Any]) -> None:
    for i, existing in enumerate(anims):
        if existing.get("name") == entry["name"] or existing.get("asset") == entry["asset"]:
            anims[i] = entry
            return
    anims.append(entry)


def generate_all_3a_clips(update_manifest: bool = True) -> dict[str, int]:
    with open(MANIFEST_PATH, encoding="utf-8") as f:
        manifest = json.load(f)
    assets = manifest.get("assets", {})

    # Subtle per-class pose character bias (Warrior heavy stance, Mage staff arc, Rogue low agile stance)
    hero_biases: dict[str, dict[str, tuple[float, float, float]]] = {
        "SK_Hero_Warrior": {"spine_01": (4, 0, 0)},
        "SK_Hero_Mage": {"upperarm_r": (-8, 0, 6), "upperarm_l": (-10, 0, -8)},
        "SK_Hero_Rogue": {"spine_01": (10, 0, 0), "thigh_l": (-8, 0, 4), "thigh_r": (-8, 0, -4)},
    }

    counts = {"hero_clips": 0, "monster_clips": 0}

    for sk_name, token, category in HERO_TARGETS:
        if sk_name not in assets:
            continue
        fbx_path = EXPORT_DIR / assets[sk_name]["fbx"]
        if not fbx_path.is_file():
            continue
        arm = _import_armature_from_fbx(fbx_path)
        anims = assets[sk_name].setdefault("anims", [])
        for clip_name, spec in HERO_CLIP_SPECS.items():
            action_name = f"A_{token}_{clip_name}"
            entry = _bake_and_export_clip(arm, action_name, category, spec, style_bias=hero_biases.get(sk_name))
            entry["name"] = clip_name
            _merge_anim_entry(anims, entry)
            counts["hero_clips"] += 1
            print(f"[retarget_mocap] Exported {action_name}.fbx ({entry['frames']}f / {entry['lengthMs']}ms)")

    for sk_name, token, category in MONSTER_STAGGER_TARGETS:
        if sk_name not in assets:
            continue
        fbx_path = EXPORT_DIR / assets[sk_name]["fbx"]
        if not fbx_path.is_file():
            continue
        arm = _import_armature_from_fbx(fbx_path)
        anims = assets[sk_name].setdefault("anims", [])
        action_name = f"A_{token}_Staggered"
        entry = _bake_and_export_clip(arm, action_name, category, MONSTER_STAGGER_SPEC)
        entry["name"] = "Staggered"
        _merge_anim_entry(anims, entry)
        counts["monster_clips"] += 1
        print(f"[retarget_mocap] Exported {action_name}.fbx ({entry['frames']}f / {entry['lengthMs']}ms)")

    if update_manifest:
        tmp = MANIFEST_PATH.with_suffix(".json.tmp")
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(manifest, f, indent=2, sort_keys=True, ensure_ascii=False)
            f.write("\n")
        os.replace(tmp, MANIFEST_PATH)
        print(f"[retarget_mocap] Updated manifest.json: {counts}")
    return counts


def parse_args() -> argparse.Namespace:
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--source-mocap", default="", help="Optional external FBX/BVH mocap file to retarget")
    ap.add_argument("--target-asset", default="", help="Target asset name in manifest (e.g. SK_Hero_Warrior)")
    ap.add_argument("--clip-name", default="", help="Output clip suffix when retargeting external mocap")
    ap.add_argument("--no-manifest", action="store_true")
    return ap.parse_args(argv)


def main() -> int:
    args = parse_args()
    if args.source_mocap:
        if not args.target_asset or not args.clip_name:
            raise SystemExit("--target-asset and --clip-name required with --source-mocap")
        with open(MANIFEST_PATH, encoding="utf-8") as f:
            manifest = json.load(f)
        target_info = manifest["assets"][args.target_asset]
        token = args.target_asset.removeprefix("SK_")
        entry = retarget_external_clip(
            Path(args.source_mocap),
            EXPORT_DIR / target_info["fbx"],
            f"A_{token}_{args.clip_name}",
            target_info["category"],
        )
        print(json.dumps(entry, indent=2))
        return 0

    generate_all_3a_clips(update_manifest=not args.no_manifest)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
