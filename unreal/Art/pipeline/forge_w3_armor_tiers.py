#!/usr/bin/env python3
"""Wave 3 Hero Visual Armor Tier Progression (Tier 2 & Tier 3) 3A Forge (`unreal/Art/pipeline/forge_w3_armor_tiers.py`).

Local offline headless Blender 5.3.1 Cycles sculpt, skinning, 2K PBR baking, LOD1, outline hull, and preview forge
for the 6 Wave 3 Hero Armor Tier skeletal meshes:
  - SK_Hero_Warrior_T2 (Forged Emberplate)
  - SK_Hero_Warrior_T3 (Abyssal Lord-Marshal Plate)
  - SK_Hero_Mage_T2    (Astral Arcanist Vestments)
  - SK_Hero_Mage_T3    (Sovereign Archon Regalia)
  - SK_Hero_Rogue_T2   (Nightstalker Brigandine)
  - SK_Hero_Rogue_T3   (Phantom Reaper Shroud)

Every mesh starts from the exact existing `SK_Hero_<Class>.fbx` `SKEL_Human` armature + base skinned body so 100%
of existing `A_Hero_<Class>_*` combat animations play cleanly with ZERO retargeting or bone distortion.

Run under headless Blender 5.3.1:
    /Applications/Blender.app/Contents/MacOS/Blender --background --python unreal/Art/pipeline/forge_w3_armor_tiers.py -- \
        [--asset SK_Hero_Warrior_T2] [--size 2048] [--samples 8] [--render-previews]
"""
from __future__ import annotations

import argparse
import json
import math
import os
import sys
from pathlib import Path
from typing import Any

import bmesh
import bpy
import numpy as np
from mathutils import Euler, Matrix, Vector

HERE = Path(__file__).resolve().parent
ART_DIR = HERE.parent
EXPORT_DIR = ART_DIR / "Export"
CHARS_DIR = EXPORT_DIR / "Characters"
TEX_DIR = EXPORT_DIR / "Textures"
PREVIEWS_DIR = ART_DIR / "Previews"
MANIFEST_PATH = EXPORT_DIR / "manifest.json"
BLENDER_KIT = ART_DIR / "blender"
if str(BLENDER_KIT) not in sys.path:
    sys.path.insert(0, str(BLENDER_KIT))
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

from kit import outline as kit_outline  # noqa: E402
import blender_pbr_ship as pbr_ship  # noqa: E402
import render_previews as prev_mod  # noqa: E402

ARMOR_TIER_SPECS: dict[str, dict[str, Any]] = {
    "SK_Hero_Warrior_T2": {
        "heroClass": "warrior",
        "baseHero": "SK_Hero_Warrior",
        "tier": 2,
        "title": "Forged Emberplate",
        "outlineClass": "hero",
        "palette": "Heroes",
    },
    "SK_Hero_Warrior_T3": {
        "heroClass": "warrior",
        "baseHero": "SK_Hero_Warrior",
        "tier": 3,
        "title": "Abyssal Lord-Marshal Plate",
        "outlineClass": "hero",
        "palette": "Heroes",
    },
    "SK_Hero_Mage_T2": {
        "heroClass": "mage",
        "baseHero": "SK_Hero_Mage",
        "tier": 2,
        "title": "Astral Arcanist Vestments",
        "outlineClass": "hero",
        "palette": "Heroes",
    },
    "SK_Hero_Mage_T3": {
        "heroClass": "mage",
        "baseHero": "SK_Hero_Mage",
        "tier": 3,
        "title": "Sovereign Archon Regalia",
        "outlineClass": "hero",
        "palette": "Heroes",
    },
    "SK_Hero_Rogue_T2": {
        "heroClass": "rogue",
        "baseHero": "SK_Hero_Rogue",
        "tier": 2,
        "title": "Nightstalker Brigandine",
        "outlineClass": "hero",
        "palette": "Heroes",
    },
    "SK_Hero_Rogue_T3": {
        "heroClass": "rogue",
        "baseHero": "SK_Hero_Rogue",
        "tier": 3,
        "title": "Phantom Reaper Shroud",
        "outlineClass": "hero",
        "palette": "Heroes",
    },
}

# Material semantic presets: (BaseColor linear RGB, Metallic, Roughness, Emissive linear RGB, EmitStrength)
MAT_PRESETS: dict[str, tuple[tuple[float, float, float], float, float, tuple[float, float, float], float]] = {
    "steel":          ((0.36, 0.40, 0.48), 0.90, 0.27, (0.0, 0.0, 0.0), 0.0),
    "steel_bright":   ((0.56, 0.62, 0.72), 0.92, 0.21, (0.0, 0.0, 0.0), 0.0),
    "iron_dark":      ((0.08, 0.09, 0.13), 0.88, 0.30, (0.0, 0.0, 0.0), 0.0),
    "obsidian_plate": ((0.04, 0.04, 0.07), 0.84, 0.28, (0.0, 0.0, 0.0), 0.0),
    "gold":           ((0.76, 0.50, 0.14), 0.94, 0.22, (0.0, 0.0, 0.0), 0.0),
    "gold_dark":      ((0.46, 0.30, 0.09), 0.90, 0.28, (0.0, 0.0, 0.0), 0.0),
    "silver":         ((0.68, 0.74, 0.84), 0.93, 0.20, (0.0, 0.0, 0.0), 0.0),
    "scarlet":        ((0.42, 0.03, 0.04), 0.04, 0.76, (0.0, 0.0, 0.0), 0.0),
    "crimson_velvet": ((0.24, 0.02, 0.03), 0.05, 0.72, (0.0, 0.0, 0.0), 0.0),
    "indigo":         ((0.05, 0.08, 0.26), 0.05, 0.72, (0.0, 0.0, 0.0), 0.0),
    "royal_obsidian": ((0.04, 0.03, 0.14), 0.08, 0.64, (0.0, 0.0, 0.0), 0.0),
    "leather_dark":   ((0.09, 0.07, 0.08), 0.08, 0.56, (0.0, 0.0, 0.0), 0.0),
    "leather_strap":  ((0.16, 0.10, 0.07), 0.06, 0.58, (0.0, 0.0, 0.0), 0.0),
    "shadow_cloth":   ((0.03, 0.03, 0.06), 0.06, 0.68, (0.0, 0.0, 0.0), 0.0),
    "ember_glow":     ((1.00, 0.36, 0.04), 0.00, 0.22, (1.00, 0.34, 0.03), 2.8),
    "astral_glow":    ((0.36, 0.72, 1.00), 0.00, 0.18, (0.34, 0.68, 1.00), 2.6),
    "starlight_glow": ((0.76, 0.90, 1.00), 0.00, 0.16, (0.72, 0.88, 1.00), 2.9),
    "violet_glow":    ((0.68, 0.18, 1.00), 0.00, 0.18, (0.64, 0.14, 1.00), 2.9),
}


def _srgb_to_lin(c: float) -> float:
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


def _load_image_np(path: Path) -> np.ndarray:
    img = bpy.data.images.load(str(path), check_existing=True)
    w, h = img.size
    arr = np.empty(w * h * 4, dtype=np.float32)
    img.pixels.foreach_get(arr)
    return arr.reshape((h, w, 4))


def _sample_uv(img_arr: np.ndarray, u: float, v: float) -> np.ndarray:
    h, w, _ = img_arr.shape
    ix = int(min(max(u, 0.0), 0.999999) * w)
    iy = int(min(max(v, 0.0), 0.999999) * h)
    return img_arr[iy, ix]


def _regrade_base_color(
    lin_rgb: tuple[float, float, float],
    m: float,
    r: float,
    emit_s: float,
    hero_class: str,
    tier: int,
    z_m: float,
) -> tuple[tuple[float, float, float], float, float, tuple[float, float, float], float]:
    """Upgrades base hero garment/metal palette colors per armor tier while keeping skin/eyes faithful."""
    cr, cg, cb = lin_rgb
    # Preserve eyes / existing emissives
    if emit_s > 0.25:
        if hero_class == "warrior" and tier == 3:
            return (1.0, 0.42, 0.06), 0.0, 0.2, (1.0, 0.36, 0.04), 2.6
        if hero_class == "mage" and tier == 3:
            return (0.66, 0.86, 1.0), 0.0, 0.18, (0.60, 0.84, 1.0), 2.6
        if hero_class == "rogue" and tier == 3:
            return (0.72, 0.22, 1.0), 0.0, 0.18, (0.68, 0.18, 1.0), 2.8
        return lin_rgb, m, r, lin_rgb, emit_s * 2.2

    # Detect human skin tones (warm peach/tan near head/hands, low metal)
    is_skin = (m < 0.20 and cr > cg * 1.15 and cg > cb * 1.15 and cr > 0.18 and cb > 0.04 and z_m > 0.72)
    if is_skin:
        return lin_rgb, 0.02, 0.62, (0.0, 0.0, 0.0), 0.0

    if hero_class == "warrior":
        if tier == 2:
            # Forged Emberplate: deeper brushed steel & rich scarlet cloth
            if m > 0.45:
                return (cr * 0.84, cg * 0.86, cb * 0.92), max(m, 0.88), min(r, 0.28), (0.0, 0.0, 0.0), 0.0
            if cr > cg * 1.6 and cr > 0.10:
                return (min(0.55, cr * 1.25), cg * 0.75, cb * 0.75), 0.04, 0.74, (0.0, 0.0, 0.0), 0.0
            return (cr * 0.82, cg * 0.80, cb * 0.84), max(m, 0.18), min(0.68, r), (0.0, 0.0, 0.0), 0.0
        else:
            # Tier 3 Abyssal Lord-Marshal Plate: darkened blackened abyssal iron + burnished gold + deep crimson
            if m > 0.45:
                if cr > cb * 1.35:  # gold trim stays rich sovereign gold
                    return (min(0.84, cr * 1.12), min(0.58, cg * 1.04), cb * 0.80), 0.94, 0.21, (0.0, 0.0, 0.0), 0.0
                return (cr * 0.34, cg * 0.36, cb * 0.44), 0.90, 0.27, (0.0, 0.0, 0.0), 0.0
            if cr > cg * 1.5 and cr > 0.08:
                return (min(0.46, cr * 1.05), cg * 0.62, cb * 0.65), 0.06, 0.70, (0.0, 0.0, 0.0), 0.0
            return (cr * 0.48, cg * 0.46, cb * 0.54), max(m, 0.22), 0.54, (0.0, 0.0, 0.0), 0.0

    if hero_class == "mage":
        if tier == 2:
            # Astral Arcanist Vestments: deep midnight indigo + silver trim
            if m > 0.45:
                return (0.64, 0.70, 0.82), 0.92, 0.22, (0.0, 0.0, 0.0), 0.0
            return (cr * 0.52 + 0.02, cg * 0.62 + 0.03, min(0.42, cb * 1.18 + 0.07)), 0.06, 0.68, (0.0, 0.0, 0.0), 0.0
        else:
            # Tier 3 Sovereign Archon Regalia: royal obsidian-violet velvet + sovereign gold trim
            if m > 0.45:
                return (0.78, 0.54, 0.16), 0.94, 0.20, (0.0, 0.0, 0.0), 0.0
            return (cr * 0.42 + 0.025, cg * 0.36 + 0.015, min(0.32, cb * 0.95 + 0.06)), 0.08, 0.62, (0.0, 0.0, 0.0), 0.0

    # Rogue
    if tier == 2:
        # Nightstalker Brigandine: charcoal studded leather + dark gunmetal steel
        if m > 0.45:
            return (cr * 0.68, cg * 0.72, cb * 0.82), 0.88, 0.30, (0.0, 0.0, 0.0), 0.0
        return (cr * 0.56, cg * 0.54, cb * 0.60), 0.10, 0.56, (0.0, 0.0, 0.0), 0.0
    else:
        # Tier 3 Phantom Reaper Shroud: obsidian shadow leather + dark violet undertones
        if m > 0.45:
            return (cr * 0.46, cg * 0.48, cb * 0.62), 0.90, 0.24, (0.0, 0.0, 0.0), 0.0
        return (cr * 0.32 + 0.015, cg * 0.28 + 0.010, cb * 0.46 + 0.030), 0.10, 0.52, (0.0, 0.0, 0.0), 0.0


def _strip_hull_and_bake_base_vcols(mesh_obj: bpy.types.Object, hero_class: str, tier: int) -> None:
    """Removes slot-1 M_AF_Outline polygons and converts palette UVs into per-corner PBR color attributes."""
    me = mesh_obj.data
    bc_arr = _load_image_np(TEX_DIR / "T_AF_Palette_Heroes_BC.png")
    p_arr = _load_image_np(TEX_DIR / "T_AF_Palette_Heroes_P.png")
    orm_arr = _load_image_np(TEX_DIR / "T_AF_Palette_Heroes_ORM.png")

    bm = bmesh.new()
    bm.from_mesh(me)
    hull_faces = [f for f in bm.faces if f.material_index != 0]
    if hull_faces:
        bmesh.ops.delete(bm, geom=hull_faces, context="FACES")
        loose = [v for v in bm.verts if not v.link_faces]
        if loose:
            bmesh.ops.delete(bm, geom=loose, context="VERTS")
    bm.to_mesh(me)
    bm.free()
    me.update()

    # Create corner float color attributes: ArmorColor, ArmorMat (R=Metal, G=Rough, B=EmitScale), ArmorEmit
    for cname in ("ArmorColor", "ArmorMat", "ArmorEmit"):
        if cname in me.color_attributes:
            me.color_attributes.remove(me.color_attributes[cname])
        me.color_attributes.new(name=cname, type="FLOAT_COLOR", domain="CORNER")

    uv_layer = me.uv_layers.active.data if me.uv_layers.active else None
    col_attr = me.color_attributes["ArmorColor"].data
    mat_attr = me.color_attributes["ArmorMat"].data
    em_attr = me.color_attributes["ArmorEmit"].data

    for poly in me.polygons:
        poly.use_smooth = True
        for li in poly.loop_indices:
            vi = me.loops[li].vertex_index
            z_m = me.vertices[vi].co.z
            if uv_layer is not None:
                u, v = uv_layer[li].uv.x, uv_layer[li].uv.y
                bc_px = _sample_uv(bc_arr, u, v)
                p_px = _sample_uv(p_arr, u, v)
                orm_px = _sample_uv(orm_arr, u, v)
                lin_rgb = (_srgb_to_lin(float(bc_px[0])), _srgb_to_lin(float(bc_px[1])), _srgb_to_lin(float(bc_px[2])))
                rough = float(orm_px[1])
                metal = float(orm_px[2])
                emit_s = float(p_px[2])
            else:
                lin_rgb = (0.28, 0.30, 0.36)
                metal, rough, emit_s = 0.5, 0.45, 0.0

            bc_new, m_new, r_new, em_rgb, em_str = _regrade_base_color(
                lin_rgb, metal, rough, emit_s, hero_class, tier, z_m
            )
            col_attr[li].color = (bc_new[0], bc_new[1], bc_new[2], 1.0)
            mat_attr[li].color = (m_new, r_new, min(1.0, em_str / 3.0), 1.0)
            em_attr[li].color = (em_rgb[0], em_rgb[1], em_rgb[2], 1.0)


class ArmorSculptBuilder:
    """Builds beveled, weighted 3D armor geometry directly in the imported hero Armature's coordinate frame."""

    def __init__(self, arm_obj: bpy.types.Object, target_mesh: bpy.types.Object) -> None:
        self.arm = arm_obj
        self.target = target_mesh
        self.parts: list[bpy.types.Object] = []

    def bone_pos(self, bone_name: str, frac: float = 0.0) -> Vector:
        b = self.arm.data.bones[bone_name]
        h = self.arm.matrix_world @ b.head_local
        t = self.arm.matrix_world @ b.tail_local
        return h.lerp(t, frac)

    def _finalize_part(
        self,
        bm: bmesh.types.BMesh,
        name: str,
        preset: str,
        weights: dict[str, float],
        bevel_width: float = 0.005,
        subdiv: int = 0,
    ) -> bpy.types.Object:
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        if bevel_width > 0.0 and len(bm.edges) > 0:
            try:
                bmesh.ops.bevel(
                    bm,
                    geom=list(bm.edges),
                    offset=bevel_width,
                    segments=1,
                    profile=0.5,
                    affect="EDGES",
                    clamp_overlap=True,
                )
            except Exception:
                pass
        if subdiv > 0:
            bmesh.ops.subdivide_edges(bm, edges=list(bm.edges), cuts=subdiv, use_grid_fill=True)

        me = bpy.data.meshes.new(name)
        bm.to_mesh(me)
        bm.free()
        for poly in me.polygons:
            poly.use_smooth = True

        bc, metal, rough, em_rgb, em_str = MAT_PRESETS[preset]
        for cname, rgba in (
            ("ArmorColor", (bc[0], bc[1], bc[2], 1.0)),
            ("ArmorMat", (metal, rough, min(1.0, em_str / 3.0), 1.0)),
            ("ArmorEmit", (em_rgb[0], em_rgb[1], em_rgb[2], 1.0)),
        ):
            attr = me.color_attributes.new(name=cname, type="FLOAT_COLOR", domain="CORNER")
            n_loops = len(me.loops)
            arr = np.tile(np.array(rgba, dtype=np.float32), n_loops)
            attr.data.foreach_set("color", arr)

        obj = bpy.data.objects.new(name, me)
        bpy.context.scene.collection.objects.link(obj)

        # Normalize and assign vertex groups matching target SKEL_Human bone names
        total_w = sum(weights.values()) or 1.0
        v_indices = list(range(len(me.vertices)))
        for bname, w in weights.items():
            if bname in self.arm.data.bones:
                vg = obj.vertex_groups.new(name=bname)
                vg.add(v_indices, w / total_w, "REPLACE")

        self.parts.append(obj)
        return obj

    def add_box(
        self,
        name: str,
        center: Vector | tuple[float, float, float],
        size: tuple[float, float, float],
        rot_deg: tuple[float, float, float],
        preset: str,
        weights: dict[str, float],
        bevel: float = 0.006,
    ) -> None:
        bm = bmesh.new()
        bmesh.ops.create_cube(bm, size=1.0)
        sx, sy, sz = size
        mat = (
            Matrix.Translation(Vector(center))
            @ Euler(tuple(math.radians(a) for a in rot_deg), "XYZ").to_matrix().to_4x4()
            @ Matrix.Diagonal((sx, sy, sz, 1.0))
        )
        bmesh.ops.transform(bm, matrix=mat, verts=bm.verts)
        self._finalize_part(bm, name, preset, weights, bevel_width=bevel)

    def add_cylinder(
        self,
        name: str,
        center: Vector | tuple[float, float, float],
        radius1: float,
        radius2: float,
        depth: float,
        rot_deg: tuple[float, float, float],
        preset: str,
        weights: dict[str, float],
        segs: int = 16,
        scale_xyz: tuple[float, float, float] = (1.0, 1.0, 1.0),
        bevel: float = 0.004,
    ) -> None:
        bm = bmesh.new()
        bmesh.ops.create_cone(
            bm, cap_ends=True, cap_tris=False, segments=segs, radius1=radius1, radius2=radius2, depth=depth
        )
        mat = (
            Matrix.Translation(Vector(center))
            @ Euler(tuple(math.radians(a) for a in rot_deg), "XYZ").to_matrix().to_4x4()
            @ Matrix.Diagonal((scale_xyz[0], scale_xyz[1], scale_xyz[2], 1.0))
        )
        bmesh.ops.transform(bm, matrix=mat, verts=bm.verts)
        self._finalize_part(bm, name, preset, weights, bevel_width=bevel)

    def add_sphere(
        self,
        name: str,
        center: Vector | tuple[float, float, float],
        radius: float,
        scale_xyz: tuple[float, float, float],
        rot_deg: tuple[float, float, float],
        preset: str,
        weights: dict[str, float],
        subdiv: int = 2,
    ) -> None:
        bm = bmesh.new()
        bmesh.ops.create_icosphere(bm, subdivisions=subdiv, radius=radius)
        mat = (
            Matrix.Translation(Vector(center))
            @ Euler(tuple(math.radians(a) for a in rot_deg), "XYZ").to_matrix().to_4x4()
            @ Matrix.Diagonal((scale_xyz[0], scale_xyz[1], scale_xyz[2], 1.0))
        )
        bmesh.ops.transform(bm, matrix=mat, verts=bm.verts)
        self._finalize_part(bm, name, preset, weights, bevel_width=0.0)

    def add_torus(
        self,
        name: str,
        center: Vector | tuple[float, float, float],
        major_r: float,
        minor_r: float,
        rot_deg: tuple[float, float, float],
        preset: str,
        weights: dict[str, float],
        maj_segs: int = 28,
        min_segs: int = 10,
        arc_deg: float = 360.0,
        scale_xyz: tuple[float, float, float] = (1.0, 1.0, 1.0),
    ) -> None:
        bm = bmesh.new()
        closed = arc_deg >= 359.5
        rings = []
        n_steps = maj_segs if closed else maj_segs + 1
        for i in range(n_steps):
            u = i / float(maj_segs)
            theta = math.radians(-arc_deg * 0.5 + arc_deg * u)
            cx, cy = major_r * math.cos(theta), major_r * math.sin(theta)
            radial = Vector((math.cos(theta), math.sin(theta), 0.0))
            up = Vector((0.0, 0.0, 1.0))
            ring = []
            for j in range(min_segs):
                phi = 2.0 * math.pi * j / min_segs
                p = Vector((cx, cy, 0.0)) + radial * (minor_r * math.cos(phi)) + up * (minor_r * math.sin(phi))
                ring.append(bm.verts.new(p))
            rings.append(ring)
        for i in range(len(rings) - (0 if closed else 1)):
            r0 = rings[i]
            r1 = rings[(i + 1) % len(rings)]
            for j in range(min_segs):
                jn = (j + 1) % min_segs
                bm.faces.new((r0[j], r1[j], r1[jn], r0[jn]))
        if not closed:
            bm.faces.new(list(reversed(rings[0])))
            bm.faces.new(rings[-1])
        mat = (
            Matrix.Translation(Vector(center))
            @ Euler(tuple(math.radians(a) for a in rot_deg), "XYZ").to_matrix().to_4x4()
            @ Matrix.Diagonal((scale_xyz[0], scale_xyz[1], scale_xyz[2], 1.0))
        )
        bmesh.ops.transform(bm, matrix=mat, verts=bm.verts)
        self._finalize_part(bm, name, preset, weights, bevel_width=0.0)

    def add_horn(
        self,
        name: str,
        pts: list[tuple[Vector, float]],
        preset: str,
        weights: dict[str, float],
        segs: int = 10,
    ) -> None:
        """Sweeps a tapered curved horn / wing blade along 3D spine points [(pos, radius), ...]."""
        bm = bmesh.new()
        rings = []
        for idx, (pos, rad) in enumerate(pts):
            if idx == 0:
                tang = (pts[1][0] - pos).normalized()
            elif idx == len(pts) - 1:
                tang = (pos - pts[idx - 1][0]).normalized()
            else:
                tang = (pts[idx + 1][0] - pts[idx - 1][0]).normalized()
            ref = Vector((0, 0, 1)) if abs(tang.z) < 0.9 else Vector((1, 0, 0))
            b1 = tang.cross(ref).normalized()
            b2 = tang.cross(b1).normalized()
            ring = []
            for j in range(segs):
                a = 2.0 * math.pi * j / segs
                p = pos + (b1 * math.cos(a) + b2 * math.sin(a)) * max(rad, 0.002)
                ring.append(bm.verts.new(p))
            rings.append(ring)
        for i in range(len(rings) - 1):
            r0, r1 = rings[i], rings[i + 1]
            for j in range(segs):
                jn = (j + 1) % segs
                bm.faces.new((r0[j], r1[j], r1[jn], r0[jn]))
        bm.faces.new(list(reversed(rings[0])))
        bm.faces.new(rings[-1])
        self._finalize_part(bm, name, preset, weights, bevel_width=0.0)

    def join_into_target(self) -> None:
        if not self.parts:
            return
        bpy.ops.object.select_all(action="DESELECT")
        self.target.select_set(True)
        for p in self.parts:
            p.select_set(True)
        bpy.context.view_layer.objects.active = self.target
        bpy.ops.object.join()
        self.parts.clear()


# ---------------------------------------------------------------------------------------------------------------------
# 6 Bespoke Class x Armor Tier 3D Sculpt Builders
# ---------------------------------------------------------------------------------------------------------------------
def _sculpt_warrior_t2(b: ArmorSculptBuilder) -> None:
    """Forged Emberplate: heavy flanged pauldrons, gorget, riveted steel greaves, scarlet tabard."""
    neck = b.bone_pos("neck_01", 0.35)
    sp3 = b.bone_pos("spine_03", 0.55)
    sp2 = b.bone_pos("spine_02", 0.5)
    pelv = b.bone_pos("pelvis", 0.25)

    # High fluted forged steel gorget + golden rim + molten ember chest clasp
    b.add_cylinder("GorgetBase", neck + Vector((0, -0.01, -0.025)), 0.142, 0.124, 0.095, (6, 0, 0),
                   "steel", {"spine_03": 0.85, "neck_01": 0.15}, segs=18, scale_xyz=(1.08, 0.94, 1.0))
    b.add_torus("GorgetGoldRim", neck + Vector((0, -0.01, 0.022)), 0.122, 0.014, (6, 0, 0),
                "gold", {"spine_03": 0.85, "neck_01": 0.15}, scale_xyz=(1.08, 0.94, 1.0))
    b.add_sphere("GorgetEmberGem", neck + Vector((0, -0.132, -0.028)), 0.024, (1.0, 0.55, 1.25), (0, 0, 0),
                 "ember_glow", {"spine_03": 1.0})

    # Reinforced Forged Breastplate Plastron + vertical ridge + gold rivets
    b.add_box("BreastPlastron", sp3 + Vector((0, -0.148, -0.045)), (0.29, 0.075, 0.21), (8, 0, 0),
              "steel", {"spine_03": 0.80, "spine_02": 0.20}, bevel=0.014)
    b.add_box("BreastRidge", sp3 + Vector((0, -0.184, -0.042)), (0.036, 0.032, 0.20), (8, 0, 0),
              "gold", {"spine_03": 0.80, "spine_02": 0.20}, bevel=0.006)
    for sx in (-0.11, -0.06, 0.06, 0.11):
        for dz in (0.02, -0.09):
            b.add_sphere(f"BreastRivet_{sx}_{dz}", sp3 + Vector((sx, -0.186, dz)), 0.011, (1, 0.7, 1), (0, 0, 0),
                         "gold", {"spine_03": 0.8, "spine_02": 0.2}, subdiv=1)

    # Heavy Flanged Pauldrons (3-layer curved forged steel plates + bold gold flange ribs + rivets)
    for side, s_tag in ((1.0, "l"), (-1.0, "r")):
        ua = b.bone_pos(f"upperarm_{s_tag}", 0.18)
        w_sh = {f"upperarm_{s_tag}": 0.72, f"clavicle_{s_tag}": 0.28}
        for tier_i, (dz, dx, sc, mat_k) in enumerate((
            (0.055, 0.052, (1.18, 1.05, 0.72), "steel"),
            (0.010, 0.078, (1.08, 0.96, 0.62), "steel_bright"),
            (-0.045, 0.095, (0.95, 0.88, 0.52), "steel"),
        )):
            pos = ua + Vector((side * dx, 0.0, dz))
            b.add_sphere(f"Pauldron_{s_tag}_{tier_i}", pos, 0.118, sc, (0, side * (-22 - tier_i * 10), 0),
                         mat_k, w_sh, subdiv=2)
        # Raised upper flange crest + gold trim rib + ember seam
        b.add_box(f"PauldronFlange_{s_tag}", ua + Vector((side * 0.050, 0.0, 0.132)), (0.042, 0.205, 0.068),
                  (0, side * -18, 0), "steel_bright", w_sh, bevel=0.008)
        b.add_box(f"PauldronGoldRim_{s_tag}", ua + Vector((side * 0.052, 0.0, 0.168)), (0.026, 0.212, 0.024),
                  (0, side * -18, 0), "gold", w_sh, bevel=0.005)
        b.add_box(f"PauldronEmber_{s_tag}", ua + Vector((side * 0.068, 0.0, 0.115)), (0.022, 0.145, 0.018),
                  (0, side * -18, 0), "ember_glow", w_sh, bevel=0.003)

        # Reinforced armored vambraces on forearms
        la = b.bone_pos(f"lowerarm_{s_tag}", 0.45)
        w_la = {f"lowerarm_{s_tag}": 1.0}
        b.add_cylinder(f"Vambrace_{s_tag}", la, 0.072, 0.056, 0.19, (0, side * -40, 0),
                       "steel", w_la, segs=12)
        b.add_torus(f"VambraceGold_{s_tag}", la + Vector((side * 0.04, -0.01, -0.04)), 0.062, 0.011,
                    (0, side * -40, 0), "gold", w_la)

        # Riveted Steel Greaves & Kneecap Poleyn
        calf = b.bone_pos(f"calf_{s_tag}", 0.42)
        knee = b.bone_pos(f"calf_{s_tag}", 0.04)
        w_calf = {f"calf_{s_tag}": 1.0}
        b.add_cylinder(f"Greave_{s_tag}", calf + Vector((0, -0.015, 0)), 0.078, 0.095, 0.30, (4, 0, 0),
                       "steel", w_calf, segs=14, scale_xyz=(0.95, 1.08, 1.0))
        b.add_box(f"GreaveShinRidge_{s_tag}", calf + Vector((0, -0.098, 0.0)), (0.028, 0.024, 0.27), (4, 0, 0),
                  "gold", w_calf, bevel=0.004)
        b.add_sphere(f"Poleyn_{s_tag}", knee + Vector((0, -0.088, 0.01)), 0.074, (0.95, 0.72, 1.15), (0, 0, 0),
                     "steel_bright", {f"calf_{s_tag}": 0.65, f"thigh_{s_tag}": 0.35}, subdiv=2)
        for rz in (-0.09, 0.0, 0.09):
            b.add_sphere(f"GreaveRivet_{s_tag}_{rz}", calf + Vector((side * 0.062, -0.068, rz)), 0.010,
                         (1, 1, 1), (0, 0, 0), "gold", w_calf, subdiv=1)

    # Scarlet Tabard Front & Back Banner Strips + gold border + belt clasp
    b.add_box("BeltPlate", pelv + Vector((0, -0.155, 0.02)), (0.28, 0.055, 0.075), (0, 0, 0),
              "gold", {"pelvis": 0.7, "spine_01": 0.3}, bevel=0.008)
    b.add_box("TabardFront", pelv + Vector((0, -0.172, -0.24)), (0.175, 0.024, 0.44), (-6, 0, 0),
              "scarlet", {"tabard_f_01": 0.55, "tabard_f_02": 0.25, "pelvis": 0.20}, bevel=0.004)
    b.add_box("TabardFrontTrim", pelv + Vector((0, -0.184, -0.24)), (0.192, 0.016, 0.032), (-6, 0, 0),
              "gold", {"tabard_f_01": 0.6, "pelvis": 0.4}, bevel=0.003)
    b.add_box("TabardEmberSigil", pelv + Vector((0, -0.186, -0.20)), (0.055, 0.018, 0.14), (-6, 45, 0),
              "ember_glow", {"tabard_f_01": 0.7, "pelvis": 0.3}, bevel=0.003)
    b.add_box("TabardBack", pelv + Vector((0, 0.165, -0.24)), (0.19, 0.024, 0.44), (6, 0, 0),
              "scarlet", {"tabard_b_01": 0.55, "tabard_b_02": 0.25, "pelvis": 0.20}, bevel=0.004)


def _sculpt_warrior_t3(b: ArmorSculptBuilder) -> None:
    """Abyssal Lord-Marshal Plate: horned war-helm crown, layered winged pauldrons, gilded dark-iron mantle, molten ember filigree."""
    head = b.bone_pos("head", 0.52)
    neck = b.bone_pos("neck_01", 0.4)
    sp3 = b.bone_pos("spine_03", 0.55)
    pelv = b.bone_pos("pelvis", 0.25)

    # 1. Horned War-Helm Crown (head)
    b.add_torus("HelmCrownBand", head + Vector((0, -0.01, 0.085)), 0.148, 0.022, (6, 0, 0),
                "gold", {"head": 1.0}, scale_xyz=(1.0, 1.12, 1.0))
    # Imperial jagged crown spikes around brow
    for idx, ang_deg in enumerate((-62, -32, 0, 32, 62)):
        a = math.radians(ang_deg)
        h_sp = 0.125 if ang_deg == 0 else (0.092 if abs(ang_deg) == 32 else 0.072)
        px = math.sin(a) * 0.145
        py = -math.cos(a) * 0.155
        b.add_cylinder(f"CrownSpike_{idx}", head + Vector((px, py, 0.105 + h_sp * 0.42)),
                       0.020, 0.004, h_sp, (-10, ang_deg * 0.25, 0), "gold", {"head": 1.0}, segs=6)
    # Glowing molten visor bar & brow gem
    b.add_box("HelmMoltenVisor", head + Vector((0, -0.152, 0.008)), (0.165, 0.026, 0.024), (0, 0, 0),
              "ember_glow", {"head": 1.0}, bevel=0.004)
    b.add_sphere("HelmCrownGem", head + Vector((0, -0.164, 0.105)), 0.022, (0.9, 0.6, 1.35), (0, 0, 0),
                 "ember_glow", {"head": 1.0})
    # Sweeping curved gilded abyssal war horns
    for side, s_tag in ((1.0, "l"), (-1.0, "r")):
        horn_pts = [
            (head + Vector((side * 0.135, -0.02, 0.075)), 0.036),
            (head + Vector((side * 0.225, -0.03, 0.125)), 0.030),
            (head + Vector((side * 0.285, -0.07, 0.220)), 0.022),
            (head + Vector((side * 0.265, -0.13, 0.325)), 0.013),
            (head + Vector((side * 0.220, -0.17, 0.395)), 0.004),
        ]
        b.add_horn(f"WarHorn_{s_tag}", horn_pts, "gold", {"head": 1.0}, segs=10)
        b.add_torus(f"WarHornRing_{s_tag}", head + Vector((side * 0.155, -0.02, 0.085)), 0.042, 0.010,
                    (0, side * 52, 0), "iron_dark", {"head": 1.0})

    # 2. Gilded Dark-Iron Mantle & High Sovereign Collar
    b.add_cylinder("LordCollar", neck + Vector((0, 0.015, -0.01)), 0.165, 0.188, 0.145, (-10, 0, 0),
                   "obsidian_plate", {"spine_03": 0.88, "neck_01": 0.12}, segs=16, scale_xyz=(1.15, 0.92, 1.0))
    b.add_torus("LordCollarGold", neck + Vector((0, 0.018, 0.058)), 0.182, 0.016, (-10, 0, 0),
                "gold", {"spine_03": 0.88, "neck_01": 0.12}, scale_xyz=(1.15, 0.92, 1.0))
    # Heavy sculpted dark-iron mantle frame across back shoulders
    b.add_box("LordMantleBack", sp3 + Vector((0, 0.138, 0.025)), (0.46, 0.085, 0.24), (-14, 0, 0),
              "obsidian_plate", {"spine_03": 0.85, "spine_02": 0.15}, bevel=0.016)
    b.add_box("LordMantleGoldSpine", sp3 + Vector((0, 0.182, 0.025)), (0.055, 0.038, 0.26), (-14, 0, 0),
              "gold", {"spine_03": 0.85, "spine_02": 0.15}, bevel=0.006)
    b.add_box("LordMantleEmberVent", sp3 + Vector((0, 0.188, 0.025)), (0.022, 0.024, 0.20), (-14, 0, 0),
              "ember_glow", {"spine_03": 0.85, "spine_02": 0.15}, bevel=0.003)

    # 3. Layered Winged Pauldrons (massive 4-tier dark-iron & gilded wing fins + molten ember channels!)
    for side, s_tag in ((1.0, "l"), (-1.0, "r")):
        ua = b.bone_pos(f"upperarm_{s_tag}", 0.16)
        w_sh = {f"upperarm_{s_tag}": 0.72, f"clavicle_{s_tag}": 0.28}
        b.add_sphere(f"WingPauldronCore_{s_tag}", ua + Vector((side * 0.065, 0.0, 0.055)), 0.138,
                     (1.22, 1.08, 0.82), (0, side * -24, 0), "obsidian_plate", w_sh, subdiv=2)
        b.add_sphere(f"WingPauldronLower_{s_tag}", ua + Vector((side * 0.105, 0.0, -0.025)), 0.118,
                     (1.12, 0.96, 0.68), (0, side * -38, 0), "iron_dark", w_sh, subdiv=2)
        # 3 sweeping upward wing-blades per shoulder
        for w_i, (dy, dz, length, sweep) in enumerate((
            (-0.045, 0.115, 0.22, 34),
            (0.010, 0.145, 0.27, 24),
            (0.068, 0.118, 0.23, 42),
        )):
            wing_pts = [
                (ua + Vector((side * 0.04, dy, dz)), 0.036),
                (ua + Vector((side * (0.14 + length * 0.35), dy + 0.015, dz + length * 0.42)), 0.030),
                (ua + Vector((side * (0.20 + length * 0.65), dy + 0.035, dz + length * 0.88)), 0.016),
                (ua + Vector((side * (0.24 + length * 0.82), dy + 0.048, dz + length * 1.15)), 0.004),
            ]
            b.add_horn(f"WingBlade_{s_tag}_{w_i}", wing_pts, "obsidian_plate" if w_i != 1 else "gold", w_sh, segs=6)
        # Glowing molten ember filigree core line on pauldron
        b.add_box(f"PauldronEmberCore_{s_tag}", ua + Vector((side * 0.115, -0.065, 0.062)), (0.135, 0.030, 0.032),
                  (0, side * -28, side * 16), "ember_glow", w_sh, bevel=0.004)
        b.add_box(f"PauldronGoldBorder_{s_tag}", ua + Vector((side * 0.125, 0.0, 0.012)), (0.032, 0.235, 0.026),
                  (0, side * -32, 0), "gold", w_sh, bevel=0.004)

        # Lord-Marshal gauntlets & spiked molten greaves
        la = b.bone_pos(f"lowerarm_{s_tag}", 0.45)
        w_la = {f"lowerarm_{s_tag}": 1.0}
        b.add_cylinder(f"LordGauntlet_{s_tag}", la, 0.078, 0.062, 0.21, (0, side * -40, 0),
                       "obsidian_plate", w_la, segs=12)
        b.add_box(f"GauntletEmber_{s_tag}", la + Vector((side * 0.048, -0.048, 0.0)), (0.022, 0.024, 0.16),
                  (0, side * -40, 0), "ember_glow", w_la, bevel=0.003)

        calf = b.bone_pos(f"calf_{s_tag}", 0.42)
        knee = b.bone_pos(f"calf_{s_tag}", 0.04)
        w_calf = {f"calf_{s_tag}": 1.0}
        b.add_cylinder(f"LordGreave_{s_tag}", calf + Vector((0, -0.015, 0)), 0.084, 0.102, 0.32, (4, 0, 0),
                       "obsidian_plate", w_calf, segs=14, scale_xyz=(0.98, 1.12, 1.0))
        b.add_box(f"LordGreaveEmber_{s_tag}", calf + Vector((0, -0.108, 0.0)), (0.024, 0.024, 0.28), (4, 0, 0),
                  "ember_glow", w_calf, bevel=0.003)
        b.add_cylinder(f"LordPoleynSpike_{s_tag}", knee + Vector((0, -0.102, 0.025)), 0.056, 0.008, 0.11,
                       (-55, 0, 0), "gold", {f"calf_{s_tag}": 0.65, f"thigh_{s_tag}": 0.35}, segs=6)

    # 4. Molten Ember Filigree Cuirass + Sovereign Scarlet-Gold Tabard
    b.add_box("LordCuirass", sp3 + Vector((0, -0.155, -0.055)), (0.31, 0.085, 0.24), (8, 0, 0),
              "obsidian_plate", {"spine_03": 0.80, "spine_02": 0.20}, bevel=0.015)
    b.add_box("LordFiligreeCenter", sp3 + Vector((0, -0.196, -0.055)), (0.032, 0.026, 0.22), (8, 0, 0),
              "ember_glow", {"spine_03": 0.80, "spine_02": 0.20}, bevel=0.004)
    for side in (-1.0, 1.0):
        b.add_box(f"LordFiligreeWing_{side}", sp3 + Vector((side * 0.085, -0.190, -0.02)), (0.115, 0.024, 0.026),
                  (8, side * 24, side * -12), "gold", {"spine_03": 0.85, "spine_02": 0.15}, bevel=0.004)
    b.add_box("LordBelt", pelv + Vector((0, -0.162, 0.02)), (0.31, 0.065, 0.082), (0, 0, 0),
              "gold", {"pelvis": 0.75, "spine_01": 0.25}, bevel=0.008)
    b.add_sphere("LordBeltCore", pelv + Vector((0, -0.195, 0.02)), 0.032, (1.1, 0.6, 1.1), (0, 0, 0),
                 "ember_glow", {"pelvis": 0.8, "spine_01": 0.2})
    b.add_box("LordTabard", pelv + Vector((0, -0.178, -0.26)), (0.195, 0.024, 0.48), (-6, 0, 0),
              "crimson_velvet", {"tabard_f_01": 0.55, "tabard_f_02": 0.25, "pelvis": 0.20}, bevel=0.004)
    b.add_box("LordTabardGold", pelv + Vector((0, -0.190, -0.28)), (0.042, 0.018, 0.42), (-6, 0, 0),
              "gold", {"tabard_f_01": 0.55, "tabard_f_02": 0.25, "pelvis": 0.20}, bevel=0.003)


def _sculpt_mage_t2(b: ArmorSculptBuilder) -> None:
    """Astral Arcanist Vestments: ornate shoulder mantle, silver-runed surcoat, layered cuffs."""
    neck = b.bone_pos("neck_01", 0.35)
    sp3 = b.bone_pos("spine_03", 0.50)
    pelv = b.bone_pos("pelvis", 0.30)

    # High curved arcane silver-trimmed collar
    b.add_torus("ArcaneCollar", neck + Vector((0, 0.025, 0.035)), 0.155, 0.024, (-18, 0, 0),
                "indigo", {"spine_03": 0.85, "neck_01": 0.15}, arc_deg=235.0, scale_xyz=(1.12, 1.0, 1.4))
    b.add_torus("ArcaneCollarSilver", neck + Vector((0, 0.028, 0.062)), 0.162, 0.012, (-18, 0, 0),
                "silver", {"spine_03": 0.85, "neck_01": 0.15}, arc_deg=235.0, scale_xyz=(1.12, 1.0, 1.0))

    # Ornate Layered Shoulder Mantle + silver scrollwork + astral gems
    for side, s_tag in ((1.0, "l"), (-1.0, "r")):
        ua = b.bone_pos(f"upperarm_{s_tag}", 0.14)
        w_sh = {f"upperarm_{s_tag}": 0.62, f"clavicle_{s_tag}": 0.38}
        b.add_sphere(f"MantleCap_{s_tag}", ua + Vector((side * 0.045, 0.0, 0.045)), 0.118,
                     (1.30, 1.08, 0.60), (0, side * -16, 0), "indigo", w_sh, subdiv=2)
        b.add_torus(f"MantleSilverTrim_{s_tag}", ua + Vector((side * 0.052, 0.0, 0.015)), 0.118, 0.013,
                    (0, side * -22, 0), "silver", w_sh)
        b.add_sphere(f"MantleAstralGem_{s_tag}", ua + Vector((side * 0.085, -0.078, 0.055)), 0.024,
                     (0.9, 0.6, 1.25), (0, 0, 0), "astral_glow", w_sh)

        # Layered Arcane Flared Cuffs on forearms
        la = b.bone_pos(f"lowerarm_{s_tag}", 0.72)
        w_la = {f"lowerarm_{s_tag}": 0.85, f"hand_{s_tag}": 0.15}
        b.add_cylinder(f"CuffOuter_{s_tag}", la, 0.088, 0.064, 0.135, (0, side * -42, 0),
                       "indigo", w_la, segs=16)
        b.add_torus(f"CuffSilverRim_{s_tag}", la + Vector((side * 0.042, -0.012, -0.045)), 0.086, 0.012,
                    (0, side * -42, 0), "silver", w_la)
        b.add_torus(f"CuffAstralRing_{s_tag}", la + Vector((side * 0.020, -0.006, -0.020)), 0.076, 0.009,
                    (0, side * -42, 0), "astral_glow", w_la)

    # Silver-Runed Surcoat Front & Back Panels + Chest Astral Sigil + Sash Clasp
    b.add_box("SurcoatChest", sp3 + Vector((0, -0.145, -0.04)), (0.22, 0.045, 0.24), (6, 0, 0),
              "indigo", {"spine_03": 0.75, "spine_02": 0.25}, bevel=0.008)
    b.add_box("SurcoatSilverStole", sp3 + Vector((0, -0.168, -0.08)), (0.095, 0.022, 0.34), (4, 0, 0),
              "silver", {"spine_03": 0.65, "spine_02": 0.35}, bevel=0.004)
    b.add_sphere("SurcoatAstralCore", sp3 + Vector((0, -0.180, -0.02)), 0.032, (0.95, 0.55, 1.35), (0, 0, 0),
                 "astral_glow", {"spine_03": 0.8, "spine_02": 0.2})
    # Front & back runed skirt stole drapes
    b.add_box("SurcoatSkirtFront", pelv + Vector((0, -0.162, -0.28)), (0.165, 0.022, 0.52), (-5, 0, 0),
              "indigo", {"skirt_f_01": 0.55, "skirt_f_02": 0.25, "pelvis": 0.20}, bevel=0.004)
    for rz in (-0.12, -0.24, -0.36):
        b.add_box(f"SurcoatRune_{rz}", pelv + Vector((0, -0.176, rz)), (0.072, 0.016, 0.028), (-5, 0, 0),
                  "astral_glow", {"skirt_f_01": 0.65, "pelvis": 0.35}, bevel=0.003)
    b.add_box("ArcaneBeltClasp", pelv + Vector((0, -0.168, 0.02)), (0.24, 0.045, 0.062), (0, 0, 0),
              "silver", {"pelvis": 0.75, "spine_01": 0.25}, bevel=0.006)


def _sculpt_mage_t3(b: ArmorSculptBuilder) -> None:
    """Sovereign Archon Regalia: floating astral halo-collar, horned arcane diadem, starlight emissive stole & runes."""
    head = b.bone_pos("head", 0.52)
    neck = b.bone_pos("neck_01", 0.40)
    sp3 = b.bone_pos("spine_03", 0.55)
    pelv = b.bone_pos("pelvis", 0.30)

    # 1. Floating Astral Halo-Collar behind head/shoulders (sovereign gilded astrolabe ring + 8 starlight spires)
    halo_c = head + Vector((0.0, 0.145, 0.065))
    w_halo = {"spine_03": 0.75, "neck_01": 0.25}
    b.add_torus("ArchonHaloGold", halo_c, 0.33, 0.020, (86, 0, 0), "gold", w_halo, maj_segs=32)
    b.add_torus("ArchonHaloStarlight", halo_c + Vector((0, -0.010, 0)), 0.275, 0.013, (86, 0, 0),
                "starlight_glow", w_halo, maj_segs=32)
    for k in range(8):
        ang = math.radians(k * 45.0)
        rx = math.cos(ang) * 0.375
        rz = math.sin(ang) * 0.375
        p_sp = halo_c + Vector((rx, 0.0, rz))
        b.add_cylinder(f"HaloSpire_{k}", p_sp, 0.018, 0.004, 0.105, (0, -math.degrees(ang) + 90, 0),
                       "gold" if k % 2 == 0 else "starlight_glow", w_halo, segs=6)

    # 2. Horned Arcane Diadem (head)
    b.add_torus("DiademBand", head + Vector((0, -0.01, 0.088)), 0.140, 0.018, (8, 0, 0),
                "gold", {"head": 1.0}, scale_xyz=(1.0, 1.10, 1.0))
    b.add_sphere("DiademStarGem", head + Vector((0, -0.155, 0.115)), 0.028, (0.85, 0.55, 1.45), (0, 0, 0),
                 "starlight_glow", {"head": 1.0})
    for side, s_tag in ((1.0, "l"), (-1.0, "r")):
        d_pts = [
            (head + Vector((side * 0.095, -0.095, 0.092)), 0.022),
            (head + Vector((side * 0.155, -0.075, 0.175)), 0.018),
            (head + Vector((side * 0.185, -0.025, 0.275)), 0.011),
            (head + Vector((side * 0.155, 0.020, 0.345)), 0.004),
        ]
        b.add_horn(f"DiademHorn_{s_tag}", d_pts, "gold", {"head": 1.0}, segs=8)

    # 3. Sovereign Winged Archon Shoulder Mantles & Starlight Floating Wrist Rings
    for side, s_tag in ((1.0, "l"), (-1.0, "r")):
        ua = b.bone_pos(f"upperarm_{s_tag}", 0.14)
        w_sh = {f"upperarm_{s_tag}": 0.62, f"clavicle_{s_tag}": 0.38}
        b.add_sphere(f"ArchonMantle_{s_tag}", ua + Vector((side * 0.055, 0.0, 0.062)), 0.128,
                     (1.32, 1.10, 0.66), (0, side * -20, 0), "royal_obsidian", w_sh, subdiv=2)
        b.add_torus(f"ArchonMantleGold_{s_tag}", ua + Vector((side * 0.062, 0.0, 0.032)), 0.128, 0.016,
                    (0, side * -24, 0), "gold", w_sh)
        # Swept gold shoulder wing-fin
        w_pts = [
            (ua + Vector((side * 0.06, 0.02, 0.09)), 0.026),
            (ua + Vector((side * 0.17, 0.05, 0.18)), 0.020),
            (ua + Vector((side * 0.25, 0.08, 0.28)), 0.006),
        ]
        b.add_horn(f"ArchonShoulderWing_{s_tag}", w_pts, "gold", w_sh, segs=6)
        b.add_sphere(f"ArchonShoulderStar_{s_tag}", ua + Vector((side * 0.095, -0.085, 0.068)), 0.028,
                     (0.9, 0.6, 1.35), (0, 0, 0), "starlight_glow", w_sh)

        # Starlight Sovereign Cuff Rings on forearms
        la = b.bone_pos(f"lowerarm_{s_tag}", 0.70)
        w_la = {f"lowerarm_{s_tag}": 0.85, f"hand_{s_tag}": 0.15}
        b.add_cylinder(f"ArchonCuff_{s_tag}", la, 0.095, 0.066, 0.15, (0, side * -42, 0),
                       "royal_obsidian", w_la, segs=16)
        b.add_torus(f"ArchonCuffGold_{s_tag}", la + Vector((side * 0.044, -0.012, -0.048)), 0.096, 0.014,
                    (0, side * -42, 0), "gold", w_la)
        b.add_torus(f"ArchonCuffStar_{s_tag}", la + Vector((side * 0.018, -0.006, -0.018)), 0.086, 0.011,
                    (0, side * -42, 0), "starlight_glow", w_la)

    # 4. Starlight Emissive Stole & Sovereign Runes
    b.add_box("ArchonChestPlastron", sp3 + Vector((0, -0.148, -0.04)), (0.24, 0.048, 0.24), (6, 0, 0),
              "royal_obsidian", {"spine_03": 0.78, "spine_02": 0.22}, bevel=0.008)
    b.add_box("ArchonStarStoleTop", sp3 + Vector((0, -0.172, -0.06)), (0.092, 0.022, 0.34), (5, 0, 0),
              "starlight_glow", {"spine_03": 0.65, "spine_02": 0.35}, bevel=0.004)
    for side in (-1.0, 1.0):
        b.add_box(f"ArchonStoleGoldEdge_{side}", sp3 + Vector((side * 0.056, -0.170, -0.06)), (0.018, 0.024, 0.35),
                  (5, 0, 0), "gold", {"spine_03": 0.65, "spine_02": 0.35}, bevel=0.003)
    b.add_box("ArchonBeltGold", pelv + Vector((0, -0.168, 0.02)), (0.26, 0.052, 0.068), (0, 0, 0),
              "gold", {"pelvis": 0.75, "spine_01": 0.25}, bevel=0.007)
    b.add_box("ArchonStarStoleLower", pelv + Vector((0, -0.174, -0.30)), (0.125, 0.020, 0.56), (-5, 0, 0),
              "royal_obsidian", {"skirt_f_01": 0.55, "skirt_f_02": 0.25, "pelvis": 0.20}, bevel=0.004)
    b.add_box("ArchonStarStoleBeam", pelv + Vector((0, -0.184, -0.30)), (0.052, 0.018, 0.52), (-5, 0, 0),
              "starlight_glow", {"skirt_f_01": 0.55, "skirt_f_02": 0.25, "pelvis": 0.20}, bevel=0.003)


def _sculpt_rogue_t2(b: ArmorSculptBuilder) -> None:
    """Nightstalker Brigandine: studded leather cuirass, asymmetric shoulder guard, hooded scarf."""
    head = b.bone_pos("head", 0.50)
    neck = b.bone_pos("neck_01", 0.35)
    sp3 = b.bone_pos("spine_03", 0.52)
    pelv = b.bone_pos("pelvis", 0.28)

    # 1. Hooded Shadow Scarf & High Muffler Collar
    b.add_torus("ScarfCollar", neck + Vector((0, 0.0, -0.025)), 0.132, 0.036, (8, 0, 0),
                "shadow_cloth", {"spine_03": 0.80, "neck_01": 0.20}, scale_xyz=(1.08, 1.04, 1.1))
    b.add_box("ScarfDrapeFront", neck + Vector((0.04, -0.145, -0.12)), (0.105, 0.028, 0.24), (8, 0, -14),
              "shadow_cloth", {"spine_03": 0.80, "spine_02": 0.20}, bevel=0.006)
    # Deep peaked hood cowl framing head
    b.add_torus("HoodBrim", head + Vector((0, -0.025, 0.025)), 0.145, 0.030, (82, 0, 0),
                "shadow_cloth", {"head": 1.0}, arc_deg=260.0, scale_xyz=(1.06, 1.15, 1.0))

    # 2. Studded Leather Brigandine Cuirass + Bandolier Strap + Steel Studs
    b.add_box("BrigandineChest", sp3 + Vector((0, -0.132, -0.05)), (0.255, 0.068, 0.24), (6, 0, 0),
              "leather_dark", {"spine_03": 0.72, "spine_02": 0.28}, bevel=0.014)
    b.add_box("BandolierStrap", sp3 + Vector((0.0, -0.165, -0.045)), (0.048, 0.024, 0.34), (6, 38, 0),
              "leather_strap", {"spine_03": 0.72, "spine_02": 0.28}, bevel=0.004)
    b.add_box("BandolierBuckle", sp3 + Vector((0.03, -0.178, -0.02)), (0.056, 0.022, 0.052), (6, 38, 0),
              "steel_bright", {"spine_03": 0.75, "spine_02": 0.25}, bevel=0.004)
    # 4x3 grid of steel brigandine rivets
    for rx in (-0.088, -0.030, 0.030, 0.088):
        for rz in (0.025, -0.045, -0.115):
            b.add_sphere(f"BrigStud_{rx}_{rz}", sp3 + Vector((rx, -0.168, rz)), 0.011, (1, 0.6, 1), (0, 0, 0),
                         "steel_bright", {"spine_03": 0.7, "spine_02": 0.3}, subdiv=1)

    # 3. Asymmetric Layered Gunmetal Shoulder Guard (LEFT shoulder only!) + Right Strap Clasp
    ua_l = b.bone_pos("upperarm_l", 0.16)
    w_sh_l = {"upperarm_l": 0.72, "clavicle_l": 0.28}
    b.add_sphere("AsymPauldronTop", ua_l + Vector((0.048, 0.0, 0.048)), 0.115, (1.20, 1.02, 0.68),
                 (0, -24, 0), "steel", w_sh_l, subdiv=2)
    b.add_sphere("AsymPauldronLow", ua_l + Vector((0.082, 0.0, -0.018)), 0.098, (1.08, 0.92, 0.56),
                 (0, -36, 0), "iron_dark", w_sh_l, subdiv=2)
    b.add_box("AsymPauldronFin", ua_l + Vector((0.048, 0.0, 0.115)), (0.026, 0.165, 0.042),
              (0, -22, 0), "steel_bright", w_sh_l, bevel=0.005)
    # Right shoulder subtle leather strap buckle (asymmetric silhouette!)
    ua_r = b.bone_pos("upperarm_r", 0.12)
    b.add_box("RightShoulderStrap", ua_r + Vector((-0.02, 0.0, 0.042)), (0.075, 0.068, 0.028),
              (0, 18, 0), "leather_strap", {"upperarm_r": 0.6, "clavicle_r": 0.4}, bevel=0.004)

    # 4. Utility Belt + Studded Bracers & Shin Guards
    b.add_box("RogueBelt", pelv + Vector((0, -0.145, 0.02)), (0.26, 0.052, 0.062), (0, 0, 0),
              "leather_strap", {"pelvis": 0.80, "spine_01": 0.20}, bevel=0.006)
    for side, s_tag in ((1.0, "l"), (-1.0, "r")):
        b.add_box(f"BeltPouch_{s_tag}", pelv + Vector((side * 0.135, -0.08, -0.01)), (0.055, 0.072, 0.092),
                  (0, 0, side * 18), "leather_dark", {"pelvis": 1.0}, bevel=0.006)
        la = b.bone_pos(f"lowerarm_{s_tag}", 0.48)
        b.add_cylinder(f"Bracer_{s_tag}", la, 0.062, 0.048, 0.18, (0, side * -40, 0),
                       "leather_dark", {f"lowerarm_{s_tag}": 1.0}, segs=12)
        b.add_box(f"BracerPlate_{s_tag}", la + Vector((side * 0.032, -0.035, 0.0)), (0.024, 0.020, 0.145),
                  (0, side * -40, 0), "steel", {f"lowerarm_{s_tag}": 1.0}, bevel=0.003)
        calf = b.bone_pos(f"calf_{s_tag}", 0.44)
        b.add_cylinder(f"ShinGuard_{s_tag}", calf + Vector((0, -0.012, 0)), 0.066, 0.078, 0.27, (4, 0, 0),
                       "leather_dark", {f"calf_{s_tag}": 1.0}, segs=12)


def _sculpt_rogue_t3(b: ArmorSculptBuilder) -> None:
    """Phantom Reaper Shroud: horned shadow-cowl, bladed dual spaulders, breach-violet emissive cloak trim & vambraces."""
    head = b.bone_pos("head", 0.50)
    neck = b.bone_pos("neck_01", 0.35)
    sp3 = b.bone_pos("spine_03", 0.52)
    pelv = b.bone_pos("pelvis", 0.28)

    # 1. Horned Shadow-Cowl + Blazing Breach-Violet Phantom Eyes
    b.add_torus("ReaperCowlBrim", head + Vector((0, -0.028, 0.025)), 0.152, 0.032, (82, 0, 0),
                "shadow_cloth", {"head": 1.0}, arc_deg=265.0, scale_xyz=(1.08, 1.18, 1.0))
    b.add_torus("ReaperCowlVioletTrim", head + Vector((0, -0.052, 0.025)), 0.148, 0.010, (82, 0, 0),
                "violet_glow", {"head": 1.0}, arc_deg=250.0, scale_xyz=(1.08, 1.18, 1.0))
    # Peaked obsidian hood apex
    b.add_cylinder("ReaperHoodPeak", head + Vector((0, 0.055, 0.175)), 0.088, 0.008, 0.165, (32, 0, 0),
                   "shadow_cloth", {"head": 1.0}, segs=8)
    # Twin curved phantom reaper horns sweeping back & up from cowl temples
    for side, s_tag in ((1.0, "l"), (-1.0, "r")):
        h_pts = [
            (head + Vector((side * 0.115, -0.06, 0.075)), 0.026),
            (head + Vector((side * 0.185, -0.02, 0.145)), 0.020),
            (head + Vector((side * 0.215, 0.06, 0.235)), 0.012),
            (head + Vector((side * 0.185, 0.14, 0.305)), 0.004),
        ]
        b.add_horn(f"ReaperHorn_{s_tag}", h_pts, "obsidian_plate", {"head": 1.0}, segs=8)
        b.add_torus(f"ReaperHornViolet_{s_tag}", head + Vector((side * 0.140, -0.045, 0.100)), 0.028, 0.008,
                    (0, side * 48, 0), "violet_glow", {"head": 1.0})

    # 2. Bladed Dual Spaulders with Breach-Violet Plasma Edge Trim
    for side, s_tag in ((1.0, "l"), (-1.0, "r")):
        ua = b.bone_pos(f"upperarm_{s_tag}", 0.15)
        w_sh = {f"upperarm_{s_tag}": 0.72, f"clavicle_{s_tag}": 0.28}
        b.add_sphere(f"ReaperSpaulder_{s_tag}", ua + Vector((side * 0.055, 0.0, 0.048)), 0.116,
                     (1.24, 1.02, 0.66), (0, side * -26, 0), "obsidian_plate", w_sh, subdiv=2)
        # Dual swept razor shoulder blades
        for bi, (dy, dz, ext) in enumerate(((-0.032, 0.088, 0.24), (0.038, 0.105, 0.28))):
            bl_pts = [
                (ua + Vector((side * 0.045, dy, dz)), 0.028),
                (ua + Vector((side * (0.14 + ext * 0.4), dy + 0.02, dz + ext * 0.32)), 0.020),
                (ua + Vector((side * (0.22 + ext * 0.8), dy + 0.05, dz + ext * 0.65)), 0.004),
            ]
            b.add_horn(f"ReaperBlade_{s_tag}_{bi}", bl_pts, "steel_bright" if bi == 0 else "obsidian_plate", w_sh, segs=5)
        b.add_box(f"SpaulderVioletTrim_{s_tag}", ua + Vector((side * 0.105, -0.045, 0.052)), (0.135, 0.020, 0.022),
                  (0, side * -28, side * 14), "violet_glow", w_sh, bevel=0.003)

        # Bladed Breach-Violet Vambraces & Reaper Greaves
        la = b.bone_pos(f"lowerarm_{s_tag}", 0.48)
        w_la = {f"lowerarm_{s_tag}": 1.0}
        b.add_cylinder(f"ReaperVambrace_{s_tag}", la, 0.068, 0.052, 0.195, (0, side * -40, 0),
                       "obsidian_plate", w_la, segs=12)
        b.add_box(f"VambraceBlade_{s_tag}", la + Vector((side * 0.048, 0.025, 0.01)), (0.016, 0.052, 0.22),
                  (0, side * -40, 0), "steel_bright", w_la, bevel=0.003)
        b.add_box(f"VambraceViolet_{s_tag}", la + Vector((side * 0.052, -0.022, 0.0)), (0.018, 0.018, 0.18),
                  (0, side * -40, 0), "violet_glow", w_la, bevel=0.002)

        calf = b.bone_pos(f"calf_{s_tag}", 0.42)
        b.add_cylinder(f"ReaperGreave_{s_tag}", calf + Vector((0, -0.014, 0)), 0.070, 0.084, 0.29, (4, 0, 0),
                       "obsidian_plate", {f"calf_{s_tag}": 1.0}, segs=12)
        b.add_box(f"ReaperGreaveViolet_{s_tag}", calf + Vector((0, -0.090, 0.0)), (0.018, 0.018, 0.24), (4, 0, 0),
                  "violet_glow", {f"calf_{s_tag}": 1.0}, bevel=0.002)

    # 3. Breach-Violet Emissive Shroud Collar, Cuirass Chevron & Trailing Cloak Trim
    b.add_torus("ReaperCollar", neck + Vector((0, 0.01, -0.02)), 0.145, 0.032, (6, 0, 0),
                "shadow_cloth", {"spine_03": 0.82, "neck_01": 0.18})
    b.add_box("ReaperChest", sp3 + Vector((0, -0.138, -0.05)), (0.26, 0.070, 0.24), (6, 0, 0),
              "obsidian_plate", {"spine_03": 0.75, "spine_02": 0.25}, bevel=0.012)
    for side in (-1.0, 1.0):
        b.add_box(f"ReaperChevron_{side}", sp3 + Vector((side * 0.058, -0.175, -0.045)), (0.11, 0.018, 0.022),
                  (6, side * 32, side * -12), "violet_glow", {"spine_03": 0.75, "spine_02": 0.25}, bevel=0.003)
    # Trailing shroud cloak trim down back (weighted to spine/scarf/pelvis)
    b.add_box("ReaperCloakBack", sp3 + Vector((0, 0.148, -0.22)), (0.34, 0.022, 0.54), (10, 0, 0),
              "shadow_cloth", {"spine_03": 0.45, "spine_02": 0.35, "pelvis": 0.20}, bevel=0.005)
    for side in (-1.0, 1.0):
        b.add_box(f"ReaperCloakTrim_{side}", sp3 + Vector((side * 0.168, 0.155, -0.22)), (0.020, 0.020, 0.54),
                  (10, 0, 0), "violet_glow", {"spine_03": 0.45, "spine_02": 0.35, "pelvis": 0.20}, bevel=0.003)
    b.add_box("ReaperCloakHem", sp3 + Vector((0, 0.198, -0.49)), (0.35, 0.020, 0.022), (10, 0, 0),
              "violet_glow", {"pelvis": 0.75, "spine_02": 0.25}, bevel=0.003)


SCULPT_FN = {
    "SK_Hero_Warrior_T2": _sculpt_warrior_t2,
    "SK_Hero_Warrior_T3": _sculpt_warrior_t3,
    "SK_Hero_Mage_T2": _sculpt_mage_t2,
    "SK_Hero_Mage_T3": _sculpt_mage_t3,
    "SK_Hero_Rogue_T2": _sculpt_rogue_t2,
    "SK_Hero_Rogue_T3": _sculpt_rogue_t3,
}


# ---------------------------------------------------------------------------------------------------------------------
# Cycles Semantic 2K PBR Source Shader & Baking
# ---------------------------------------------------------------------------------------------------------------------
def build_armor_pbr_source_material(name: str) -> bpy.types.Material:
    """Drives Cycles Principled BSDF directly from ArmorColor, ArmorMat(M,R,EmitScale), ArmorEmit + micro-bump."""
    mat = bpy.data.materials.new(name=name)
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()

    out = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])

    a_col = nt.nodes.new("ShaderNodeAttribute")
    a_col.attribute_name = "ArmorColor"
    a_mat = nt.nodes.new("ShaderNodeAttribute")
    a_mat.attribute_name = "ArmorMat"
    a_emit = nt.nodes.new("ShaderNodeAttribute")
    a_emit.attribute_name = "ArmorEmit"

    sep_m = nt.nodes.new("ShaderNodeSeparateColor")
    nt.links.new(a_mat.outputs["Color"], sep_m.inputs["Color"])

    # Multi-frequency forged steel / woven cloth / leather grain micro-detail
    tc = nt.nodes.new("ShaderNodeTexCoord")
    noise_hi = nt.nodes.new("ShaderNodeTexNoise")
    noise_hi.inputs["Scale"].default_value = 46.0
    noise_hi.inputs["Detail"].default_value = 8.0
    noise_hi.inputs["Roughness"].default_value = 0.62
    nt.links.new(tc.outputs["Object"], noise_hi.inputs["Vector"])

    # Subtle grime/wear variation on BaseColor
    mix_bc = nt.nodes.new("ShaderNodeMix")
    mix_bc.data_type = "RGBA"
    mix_bc.blend_type = "MULTIPLY"
    mix_bc.inputs[0].default_value = 0.14
    nt.links.new(a_col.outputs["Color"], mix_bc.inputs[6])
    nt.links.new(noise_hi.outputs["Fac"], mix_bc.inputs[7])
    nt.links.new(mix_bc.outputs[2], bsdf.inputs["Base Color"])

    # Metallic from ArmorMat.R
    nt.links.new(sep_m.outputs["Red"], bsdf.inputs["Metallic"])

    # Roughness from ArmorMat.G +/- subtle micro-noise
    r_var = nt.nodes.new("ShaderNodeMapRange")
    r_var.clamp = True
    r_var.inputs["From Min"].default_value = 0.0
    r_var.inputs["From Max"].default_value = 1.0
    r_var.inputs["To Min"].default_value = -0.05
    r_var.inputs["To Max"].default_value = 0.08
    nt.links.new(noise_hi.outputs["Fac"], r_var.inputs["Value"])

    r_add = nt.nodes.new("ShaderNodeMath")
    r_add.operation = "ADD"
    r_add.use_clamp = True
    nt.links.new(sep_m.outputs["Green"], r_add.inputs[0])
    nt.links.new(r_var.outputs["Result"], r_add.inputs[1])
    nt.links.new(r_add.outputs["Value"], bsdf.inputs["Roughness"])

    # Emissive from ArmorEmit * (ArmorMat.B * 3.0)
    em_mul = nt.nodes.new("ShaderNodeMath")
    em_mul.operation = "MULTIPLY"
    em_mul.inputs[1].default_value = 3.0
    nt.links.new(sep_m.outputs["Blue"], em_mul.inputs[0])
    nt.links.new(a_emit.outputs["Color"], bsdf.inputs["Emission Color"])
    nt.links.new(em_mul.outputs["Value"], bsdf.inputs["Emission Strength"])

    # Tactile forged-surface micro-bump -> baked into DirectX Y-down tangent normal map
    bump = nt.nodes.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = 0.34
    bump.inputs["Distance"].default_value = 0.006
    nt.links.new(noise_hi.outputs["Fac"], bump.inputs["Height"])
    nt.links.new(bump.outputs["Normal"], bsdf.inputs["Normal"])
    return mat


def _smart_uv_unwrap(obj: bpy.types.Object) -> None:
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.smart_project(angle_limit=math.radians(66.0), island_margin=0.010)
    bpy.ops.object.mode_set(mode="OBJECT")


def forge_armor_tier_asset(
    asset_id: str,
    spec: dict[str, Any],
    base_manifest_entry: dict[str, Any],
    size: int,
    samples: int,
    device: str = "auto",
) -> dict[str, Any]:
    base_hero = spec["baseHero"]
    base_fbx = CHARS_DIR / f"{base_hero}.fbx"
    if not base_fbx.is_file():
        raise FileNotFoundError(f"Base hero FBX missing: {base_fbx}")

    pbr_ship.reset_scene()
    pbr_ship.configure_cycles_metal(samples=samples, device_pref=device)

    bpy.ops.import_scene.fbx(filepath=str(base_fbx), use_anim=False, automatic_bone_orientation=False)
    arm = next(o for o in bpy.context.scene.objects if o.type == "ARMATURE")
    body = next(o for o in bpy.context.scene.objects if o.type == "MESH")
    arm.name = "Armature"
    body.name = asset_id

    # Ensure every bone stays deform=True so FBX re-export matches exact SKEL_Human bone hierarchy
    for bone in arm.data.bones:
        bone.use_deform = True

    # Strip old outline hull & convert base hero palette colors into upgraded per-tier PBR vertex attributes
    _strip_hull_and_bake_base_vcols(body, spec["heroClass"], spec["tier"])

    # Sculpt class & tier-specific 3D armor pieces anchored & weighted directly to SKEL_Human bones
    builder = ArmorSculptBuilder(arm, body)
    SCULPT_FN[asset_id](builder)
    builder.join_into_target()

    # Keep exact Armature binding intact after join
    body.parent = arm
    has_arm_mod = any(m.type == "ARMATURE" for m in body.modifiers)
    if not has_arm_mod:
        amod = body.modifiers.new("Armature", "ARMATURE")
        amod.object = arm
    else:
        for m in body.modifiers:
            if m.type == "ARMATURE":
                m.object = arm

    # Fresh clean non-overlapping UV atlas for 2K PBR baking
    _smart_uv_unwrap(body)

    # Assign dedicated MI_AF_PBR_<Asset> shader and bake 2048x2048 BC / N (DirectX Y-down) / ORM / E
    mat_name = f"MI_AF_PBR_{asset_id}"
    src_mat = build_armor_pbr_source_material(mat_name)
    body.data.materials.clear()
    body.data.materials.append(src_mat)

    pbr_ship.bake_pbr_maps(body, asset_id, size=size)
    lod0_body_tris = pbr_ship._tri_count(body)

    # Create LOD1 copy BEFORE adding LOD0 outline hull (preserving Armature parent & vertex groups)
    lod1_obj = body.copy()
    lod1_obj.data = body.data.copy()
    lod1_obj.name = f"{asset_id}_LOD1"
    bpy.context.scene.collection.objects.link(lod1_obj)
    lod1_obj.parent = arm

    # Bake LOD0 inverted-hull ink outline (slot 1 = M_AF_Outline, hero class 1.8 cm / 3.5 px)
    outline_cls = spec["outlineClass"]
    width_cm = float(kit_outline.WIDTH_CM[outline_cls])
    outline_px = float(kit_outline.SCREEN_PX_1080[outline_cls])
    outline_mat = bpy.data.materials.get("M_AF_Outline") or bpy.data.materials.new("M_AF_Outline")
    outline_mat.use_nodes = True
    bsdf_out = outline_mat.node_tree.nodes.get("Principled BSDF")
    if bsdf_out:
        bsdf_out.inputs["Base Color"].default_value = (0.006, 0.003, 0.009, 1.0)
        bsdf_out.inputs["Roughness"].default_value = 1.0
    kit_outline.bake_hull(body, width_cm / 100.0, toon_material=src_mat, outline_material=outline_mat)
    lod0_total_tris = pbr_ship._tri_count(body)
    lod0_outline_tris = max(0, lod0_total_tris - lod0_body_tris)
    bounds_cm = pbr_ship._world_bounds_ue_cm(body)

    # Export LOD0 SkeletalMesh FBX (Armature + skinned mesh, bind pose, no animation)
    fbx_lod0 = CHARS_DIR / f"{asset_id}.fbx"
    bpy.ops.object.select_all(action="DESELECT")
    arm.select_set(True)
    body.select_set(True)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.export_scene.fbx(
        filepath=str(fbx_lod0),
        object_types={"ARMATURE", "MESH"},
        bake_anim=False,
        **pbr_ship.FBX_SETTINGS,
    )

    # Build & export LOD1 (~45% body decimation preserving vertex groups + outline hull)
    bpy.ops.object.select_all(action="DESELECT")
    lod1_obj.select_set(True)
    bpy.context.view_layer.objects.active = lod1_obj
    # Temporarily disable Armature modifier while applying Decimate so bind-pose mesh decimates cleanly
    arm_mods = [m for m in lod1_obj.modifiers if m.type == "ARMATURE"]
    for m in arm_mods:
        m.show_viewport = False
    dec1 = lod1_obj.modifiers.new("DecimateLOD1", "DECIMATE")
    dec1.ratio = 0.45
    bpy.ops.object.modifier_apply(modifier=dec1.name)
    for m in arm_mods:
        m.show_viewport = True
    lod1_body_tris = pbr_ship._tri_count(lod1_obj)
    kit_outline.bake_hull(lod1_obj, width_cm / 100.0, toon_material=src_mat, outline_material=outline_mat)
    lod1_outline_tris = max(0, pbr_ship._tri_count(lod1_obj) - lod1_body_tris)

    fbx_lod1 = CHARS_DIR / f"{asset_id}_LOD1.fbx"
    bpy.ops.object.select_all(action="DESELECT")
    arm.select_set(True)
    lod1_obj.select_set(True)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.export_scene.fbx(
        filepath=str(fbx_lod1),
        object_types={"ARMATURE", "MESH"},
        bake_anim=False,
        **pbr_ship.FBX_SETTINGS,
    )

    print(
        f"[forge_w3_armor_tiers] Shipped {asset_id} ({spec['title']}): "
        f"LOD0={lod0_body_tris}+{lod0_outline_tris}h tris, LOD1={lod1_body_tris}+{lod1_outline_tris}h tris, "
        f"bones={len(arm.data.bones)} -> {fbx_lod0.name}",
        flush=True,
    )

    prefix = f"T_AF_PBR_{asset_id}"
    return {
        "anims": [],
        "armorTier": spec["tier"],
        "baseHero": base_hero,
        "boundsCm": bounds_cm,
        "category": "Characters",
        "clipLibrary": base_hero,
        "fbx": f"Characters/{asset_id}.fbx",
        "gameIds": [],
        "heightCm": base_manifest_entry.get("heightCm", 174.0),
        "kind": "SkeletalMesh",
        "lods": [
            {
                "asset": f"{asset_id}_LOD1",
                "fbx": f"Characters/{asset_id}_LOD1.fbx",
                "index": 1,
                "screenSize": 0.25,
                "triangles": {"outline": lod1_outline_tris, "toon": lod1_body_tris},
            }
        ],
        "materialSlots": [
            {"index": 0, "name": mat_name, "palette": spec["palette"], "parent": "M_AF_StylizedPBR"},
            {
                "class": outline_cls,
                "index": 1,
                "name": "M_AF_Outline",
                "outlineMix": 0.4,
                "outlinePx1080": outline_px,
                "palette": spec["palette"],
                "parent": "M_AF_Outline",
                "widthCm": width_cm,
            },
        ],
        "notes": (
            f"Wave 3 Armor Tier {spec['tier']} ({spec['title']}), local offline Blender 5.3.1 Cycles sculpt & 2K PBR bake "
            f"skinned onto exact {base_hero} SKEL_Human armature ({len(arm.data.bones)} bones) sharing {base_hero} clip library."
        ),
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
        "skeleton": "SKEL_Human",
        "sockets": base_manifest_entry.get("sockets", []),
        "triangles": {"outline": lod0_outline_tris, "toon": lod0_body_tris},
    }


def render_armor_tier_preview(asset_id: str, entry: dict[str, Any], samples: int = 24) -> Path:
    """Renders 3-view studio turnaround preview (960x480) of a skinned 2K PBR Hero Armor Tier mesh."""
    fbx = EXPORT_DIR / entry["fbx"]
    pbr = entry["pbrTextures"]
    bc = EXPORT_DIR / pbr["baseColor"]["file"]
    n = EXPORT_DIR / pbr["normal"]["file"]
    orm = EXPORT_DIR / pbr["orm"]["file"]
    em = EXPORT_DIR / pbr["emissive"]["file"]

    prev_mod._reset_cycles(960, 480, samples=samples)
    prev_mod._add_studio_floor(z=0.0)
    pbr_mat = prev_mod._make_pbr_mat_from_maps(f"Mat_{asset_id}", bc, n, orm, em, is_palette=False)
    out_mat = prev_mod._make_outline_cycles_mat()

    # Front (-16°), 3/4 (+38°), Back (+154°)
    for x_off, yaw in zip((-1.10, 0.0, 1.10), (-16.0, 38.0, 154.0)):
        before = set(bpy.context.scene.objects)
        bpy.ops.import_scene.fbx(filepath=str(fbx), use_anim=False, automatic_bone_orientation=False)
        added = [o for o in bpy.context.scene.objects if o not in before]
        roots = [o for o in added if o.parent is None]
        meshes = [o for o in added if o.type == "MESH"]
        anchor = bpy.data.objects.new(f"Anchor_{asset_id}_{yaw}", None)
        bpy.context.scene.collection.objects.link(anchor)
        for r in roots:
            r.parent = anchor
        anchor.rotation_euler = Euler((0.0, 0.0, math.radians(yaw)), "XYZ")
        bpy.context.view_layer.update()
        lo, hi = prev_mod._world_bbox(meshes)
        span = max(hi.z - lo.z, 0.1)
        sc_fac = 1.28 / span
        anchor.scale = (sc_fac, sc_fac, sc_fac)
        bpy.context.view_layer.update()
        lo, hi = prev_mod._world_bbox(meshes)
        cx = 0.5 * (lo.x + hi.x)
        cy = 0.5 * (lo.y + hi.y)
        anchor.location = Vector((x_off - cx, -cy, -lo.z + 0.005))
        for m in meshes:
            for idx in range(len(m.data.materials)):
                mname = m.data.materials[idx].name if m.data.materials[idx] else ""
                if idx == 1 or "Outline" in mname:
                    m.data.materials[idx] = out_mat
                else:
                    m.data.materials[idx] = pbr_mat

    prev_mod._setup_camera((0.0, -3.55, 0.88), (0.0, 0.0, 0.66), lens=48.0)
    out_path = PREVIEWS_DIR / asset_id / "preview.png"
    out_path.parent.mkdir(parents=True, exist_ok=True)
    bpy.context.scene.render.filepath = str(out_path)
    bpy.ops.render.render(write_still=True)
    print(f"[forge_w3_armor_tiers] Rendered {out_path.relative_to(ART_DIR)} ({out_path.stat().st_size // 1024} KB)", flush=True)
    return out_path


def parse_args() -> argparse.Namespace:
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--asset", action="append", default=[])
    ap.add_argument("--size", type=int, default=2048)
    ap.add_argument("--samples", type=int, default=8)
    ap.add_argument("--device", choices=("auto", "metal", "cpu"), default="auto")
    ap.add_argument("--render-previews", action="store_true")
    ap.add_argument("--preview-samples", type=int, default=20)
    ap.add_argument("--no-manifest", action="store_true")
    return ap.parse_args(argv)


def main() -> int:
    args = parse_args()
    targets = args.asset or list(ARMOR_TIER_SPECS.keys())
    with open(MANIFEST_PATH, encoding="utf-8") as f:
        manifest = json.load(f)

    shipped: dict[str, Any] = {}
    for aid in targets:
        if aid not in ARMOR_TIER_SPECS:
            raise SystemExit(f"Unknown Armor Tier asset: {aid}")
        spec = ARMOR_TIER_SPECS[aid]
        base_entry = manifest["assets"][spec["baseHero"]]
        entry = forge_armor_tier_asset(aid, spec, base_entry, size=args.size, samples=args.samples, device=args.device)
        shipped[aid] = entry
        if args.render_previews:
            render_armor_tier_preview(aid, entry, samples=args.preview_samples)

    if not args.no_manifest:
        with open(MANIFEST_PATH, encoding="utf-8") as f:
            latest = json.load(f)
        latest.setdefault("assets", {}).update(shipped)
        tmp = MANIFEST_PATH.with_suffix(".json.tmp")
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(latest, f, indent=1, sort_keys=True, ensure_ascii=True)
            f.write("\n")
        os.replace(tmp, MANIFEST_PATH)
        print(f"[forge_w3_armor_tiers] Updated manifest.json with {len(shipped)} Armor Tier SkeletalMeshes", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
