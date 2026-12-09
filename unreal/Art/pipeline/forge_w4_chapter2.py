#!/usr/bin/env python3
"""Wave 4 Chapter 2 Hanging Wood, Volgan Eclipse Wolf Boss & Root Barrow 3A Forge (`unreal/Art/pipeline/forge_w4_chapter2.py`).

Local offline headless Blender 5.3.1 Cycles sculpt, skinning, 2K PBR baking, LOD1, outline hull, and studio preview forge
for the 4 Wave 4 Chapter 2 flagship assets:
  - SK_Mon_Volgan           (Massive Eclipse Dire-Wolf Boss, exact SKEL_Quadruped from SK_Mon_MoonHound.fbx)
  - SK_Mon_Cantor           (Cantor of the Hanged mini-boss, exact SKEL_Human from SK_Mon_RisenFootman.fbx)
  - SK_Mon_HangedOne        (The Hanged ambush monster, exact SKEL_Human from SK_Mon_RisenFootman.fbx)
  - SM_Prop_RootBarrowGate  (Gnarled root-and-monolith barrow archway w/ glowing silver Moon-Seal keystone, STRICTLY +Z UP)

Run under headless Blender 5.3.1:
    /Applications/Blender.app/Contents/MacOS/Blender --background --python unreal/Art/pipeline/forge_w4_chapter2.py -- \
        [--asset SK_Mon_Volgan] [--size 2048] [--samples 8] [--render-previews]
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
MONSTERS_DIR = EXPORT_DIR / "Monsters"
PROPS_DIR = EXPORT_DIR / "Props"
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

# Semantic PBR presets: (BaseColor linear RGB, Metallic, Roughness, Emissive linear RGB, EmitStrength)
MAT_PRESETS: dict[str, tuple[tuple[float, float, float], float, float, tuple[float, float, float], float]] = {
    # Volgan dire-wolf materials
    "wolf_fur_dark":    ((0.045, 0.048, 0.064), 0.04, 0.82, (0.0, 0.0, 0.0), 0.0),
    "wolf_fur_mid":     ((0.105, 0.112, 0.140), 0.05, 0.78, (0.0, 0.0, 0.0), 0.0),
    "wolf_fur_silver":  ((0.360, 0.390, 0.460), 0.06, 0.72, (0.0, 0.0, 0.0), 0.0),
    "iron_chain":       ((0.110, 0.120, 0.155), 0.90, 0.34, (0.0, 0.0, 0.0), 0.0),
    "iron_dark":        ((0.065, 0.072, 0.098), 0.88, 0.38, (0.0, 0.0, 0.0), 0.0),
    "bronze_tarnished": ((0.440, 0.310, 0.120), 0.88, 0.32, (0.0, 0.0, 0.0), 0.0),
    "brass_ornate":     ((0.680, 0.480, 0.160), 0.92, 0.24, (0.0, 0.0, 0.0), 0.0),
    "bone_ivory":       ((0.640, 0.590, 0.490), 0.04, 0.52, (0.0, 0.0, 0.0), 0.0),
    "banner_crimson":   ((0.240, 0.025, 0.042), 0.04, 0.78, (0.0, 0.0, 0.0), 0.0),
    "banner_indigo":    ((0.050, 0.045, 0.140), 0.05, 0.76, (0.0, 0.0, 0.0), 0.0),
    # Cantor & Hanged materials
    "robe_hemlock":     ((0.042, 0.056, 0.058), 0.04, 0.82, (0.0, 0.0, 0.0), 0.0),
    "robe_indigo":      ((0.048, 0.044, 0.095), 0.05, 0.76, (0.0, 0.0, 0.0), 0.0),
    "hemp_rope":        ((0.280, 0.215, 0.125), 0.02, 0.88, (0.0, 0.0, 0.0), 0.0),
    "hemp_frayed":      ((0.360, 0.285, 0.175), 0.02, 0.92, (0.0, 0.0, 0.0), 0.0),
    "pale_visage":      ((0.460, 0.490, 0.520), 0.03, 0.64, (0.0, 0.0, 0.0), 0.0),
    "rag_dark":         ((0.068, 0.070, 0.064), 0.03, 0.86, (0.0, 0.0, 0.0), 0.0),
    "claw_bone":        ((0.240, 0.230, 0.250), 0.22, 0.46, (0.0, 0.0, 0.0), 0.0),
    # Root Barrow Gate materials
    "barrow_stone":     ((0.120, 0.132, 0.145), 0.05, 0.74, (0.0, 0.0, 0.0), 0.0),
    "barrow_stone_hi":  ((0.210, 0.230, 0.255), 0.06, 0.66, (0.0, 0.0, 0.0), 0.0),
    "barrow_root":      ((0.085, 0.068, 0.052), 0.03, 0.84, (0.0, 0.0, 0.0), 0.0),
    "barrow_root_hi":   ((0.145, 0.118, 0.088), 0.03, 0.78, (0.0, 0.0, 0.0), 0.0),
    "barrow_moss":      ((0.065, 0.130, 0.068), 0.02, 0.88, (0.0, 0.0, 0.0), 0.0),
    "silver_metal":     ((0.620, 0.690, 0.780), 0.92, 0.22, (0.0, 0.0, 0.0), 0.0),
    # Emissive accents
    "eclipse_violet":   ((0.640, 0.240, 1.000), 0.00, 0.18, (0.620, 0.200, 1.000), 3.0),
    "moon_silver_glow": ((0.760, 0.880, 1.000), 0.00, 0.16, (0.740, 0.860, 1.000), 3.0),
    "cantor_glow":      ((0.720, 0.520, 1.000), 0.00, 0.18, (0.700, 0.480, 1.000), 2.9),
    "hanged_eye_glow":  ((0.480, 0.860, 0.960), 0.00, 0.18, (0.450, 0.840, 0.960), 2.6),
}

W4_ASSETS: tuple[str, ...] = (
    "SK_Mon_Volgan",
    "SK_Mon_Cantor",
    "SK_Mon_HangedOne",
    "SM_Prop_RootBarrowGate",
)


def _srgb_to_lin(c: float) -> float:
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


def _ensure_vcol_attrs(me: bpy.types.Mesh) -> None:
    for cname in ("W4Color", "W4Mat", "W4Emit"):
        if cname in me.color_attributes:
            me.color_attributes.remove(me.color_attributes[cname])
        me.color_attributes.new(name=cname, type="FLOAT_COLOR", domain="CORNER")


def _strip_outline_slot(mesh_obj: bpy.types.Object) -> None:
    """Removes M_AF_Outline hull polygons while keeping all body/cloth material slots."""
    me = mesh_obj.data
    outline_indices = {
        idx for idx, m in enumerate(me.materials)
        if m is not None and ("Outline" in m.name or "outline" in m.name)
    }
    if not outline_indices and len(me.materials) > 1:
        outline_indices = {1}
    bm = bmesh.new()
    bm.from_mesh(me)
    hull_faces = [f for f in bm.faces if f.material_index in outline_indices]
    if hull_faces:
        bmesh.ops.delete(bm, geom=hull_faces, context="FACES")
        loose = [v for v in bm.verts if not v.link_faces]
        if loose:
            bmesh.ops.delete(bm, geom=loose, context="VERTS")
    bm.to_mesh(me)
    bm.free()
    me.update()


def _fill_mesh_preset(me: bpy.types.Mesh, preset: str) -> None:
    _ensure_vcol_attrs(me)
    bc, metal, rough, em_rgb, em_str = MAT_PRESETS[preset]
    col_a = me.color_attributes["W4Color"].data
    mat_a = me.color_attributes["W4Mat"].data
    em_a = me.color_attributes["W4Emit"].data
    for li in range(len(me.loops)):
        col_a[li].color = (bc[0], bc[1], bc[2], 1.0)
        mat_a[li].color = (metal, rough, min(1.0, em_str / 3.0), 1.0)
        em_a[li].color = (em_rgb[0], em_rgb[1], em_rgb[2], 1.0)


def build_w4_pbr_source_material(name: str, bump_scale: float = 42.0, bump_strength: float = 0.24) -> bpy.types.Material:
    """Cycles procedural PBR source shader driven by W4Color / W4Mat / W4Emit corner attributes + 3D micro-relief."""
    mat = bpy.data.materials.new(name=name)
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()

    out = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])

    attr_col = nt.nodes.new("ShaderNodeAttribute")
    attr_col.attribute_name = "W4Color"
    attr_mat = nt.nodes.new("ShaderNodeAttribute")
    attr_mat.attribute_name = "W4Mat"
    attr_em = nt.nodes.new("ShaderNodeAttribute")
    attr_em.attribute_name = "W4Emit"

    sep_mat = nt.nodes.new("ShaderNodeSeparateColor")
    nt.links.new(attr_mat.outputs["Color"], sep_mat.inputs["Color"])

    # Multi-scale 3D noise + Voronoi cellular micro-relief for rich normal, roughness & albedo variation
    tc = nt.nodes.new("ShaderNodeTexCoord")
    noise_hi = nt.nodes.new("ShaderNodeTexNoise")
    noise_hi.inputs["Scale"].default_value = bump_scale
    noise_hi.inputs["Detail"].default_value = 9.0
    noise_hi.inputs["Roughness"].default_value = 0.65
    nt.links.new(tc.outputs["Object"], noise_hi.inputs["Vector"])

    noise_lo = nt.nodes.new("ShaderNodeTexNoise")
    noise_lo.inputs["Scale"].default_value = bump_scale * 0.28
    noise_lo.inputs["Detail"].default_value = 5.0
    noise_lo.inputs["Roughness"].default_value = 0.55
    nt.links.new(tc.outputs["Object"], noise_lo.inputs["Vector"])

    vor = nt.nodes.new("ShaderNodeTexVoronoi")
    vor.inputs["Scale"].default_value = bump_scale * 0.60
    nt.links.new(tc.outputs["Object"], vor.inputs["Vector"])

    # Combine micro-relief heights
    mix_h1 = nt.nodes.new("ShaderNodeMath")
    mix_h1.operation = "MULTIPLY_ADD"
    mix_h1.inputs[1].default_value = 0.65
    nt.links.new(noise_hi.outputs["Fac"], mix_h1.inputs[0])
    nt.links.new(noise_lo.outputs["Fac"], mix_h1.inputs[2])

    mix_h2 = nt.nodes.new("ShaderNodeMath")
    mix_h2.operation = "MULTIPLY_ADD"
    mix_h2.inputs[1].default_value = 0.35
    nt.links.new(vor.outputs["Distance"], mix_h2.inputs[0])
    nt.links.new(mix_h1.outputs["Value"], mix_h2.inputs[2])

    # Subtle weathering variation in Base Color
    mix_bc = nt.nodes.new("ShaderNodeMix")
    mix_bc.data_type = "RGBA"
    mix_bc.blend_type = "MULTIPLY"
    mix_bc.inputs[0].default_value = 0.24
    nt.links.new(attr_col.outputs["Color"], mix_bc.inputs[6])
    nt.links.new(noise_lo.outputs["Fac"], mix_bc.inputs[7])
    nt.links.new(mix_bc.outputs[2], bsdf.inputs["Base Color"])

    # Metallic from W4Mat.R
    nt.links.new(sep_mat.outputs["Red"], bsdf.inputs["Metallic"])

    # Roughness from W4Mat.G modulated by micro-noise
    r_sub = nt.nodes.new("ShaderNodeMath")
    r_sub.operation = "SUBTRACT"
    r_sub.inputs[1].default_value = 0.5
    nt.links.new(noise_hi.outputs["Fac"], r_sub.inputs[0])

    r_mod = nt.nodes.new("ShaderNodeMath")
    r_mod.operation = "MULTIPLY_ADD"
    r_mod.inputs[1].default_value = 0.16
    nt.links.new(r_sub.outputs["Value"], r_mod.inputs[0])
    nt.links.new(sep_mat.outputs["Green"], r_mod.inputs[2])

    r_clamp = nt.nodes.new("ShaderNodeClamp")
    r_clamp.inputs["Min"].default_value = 0.12
    r_clamp.inputs["Max"].default_value = 0.96
    nt.links.new(r_mod.outputs["Value"], r_clamp.inputs["Value"])
    nt.links.new(r_clamp.outputs["Result"], bsdf.inputs["Roughness"])

    # Emissive Color + Strength
    nt.links.new(attr_em.outputs["Color"], bsdf.inputs["Emission Color"])
    em_mul = nt.nodes.new("ShaderNodeMath")
    em_mul.operation = "MULTIPLY"
    em_mul.inputs[1].default_value = 3.0
    nt.links.new(sep_mat.outputs["Blue"], em_mul.inputs[0])
    nt.links.new(em_mul.outputs["Value"], bsdf.inputs["Emission Strength"])

    # Tangent-space Bump -> Normal
    bump = nt.nodes.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = bump_strength
    bump.inputs["Distance"].default_value = 0.014
    nt.links.new(mix_h2.outputs["Value"], bump.inputs["Height"])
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


class SculptBuilder:
    """Builds beveled, richly detailed 3D geometry in Blender Z-up meters (optionally weighted to an Armature)."""

    def __init__(self, arm_obj: bpy.types.Object | None, target_mesh: bpy.types.Object | None) -> None:
        self.arm = arm_obj
        self.target = target_mesh
        self.parts: list[bpy.types.Object] = []

    def bone_pos(self, bone_name: str, frac: float = 0.0) -> Vector:
        assert self.arm is not None
        b = self.arm.data.bones[bone_name]
        h = self.arm.matrix_world @ b.head_local
        t = self.arm.matrix_world @ b.tail_local
        return h.lerp(t, frac)

    def _finalize(
        self,
        bm: bmesh.types.BMesh,
        name: str,
        preset: str,
        weights: dict[str, float] | None = None,
        bevel_width: float = 0.004,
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
        me = bpy.data.meshes.new(name)
        bm.to_mesh(me)
        bm.free()
        for poly in me.polygons:
            poly.use_smooth = True
        _fill_mesh_preset(me, preset)

        obj = bpy.data.objects.new(name, me)
        bpy.context.scene.collection.objects.link(obj)
        if weights:
            v_indices = list(range(len(me.vertices)))
            for bname, w in weights.items():
                vg = obj.vertex_groups.get(bname) or obj.vertex_groups.new(name=bname)
                vg.add(v_indices, float(w), "REPLACE")
        self.parts.append(obj)
        return obj

    def add_box(
        self,
        name: str,
        center: Vector,
        size: tuple[float, float, float],
        rot_deg: tuple[float, float, float],
        preset: str,
        weights: dict[str, float] | None = None,
        bevel: float = 0.004,
    ) -> bpy.types.Object:
        bm = bmesh.new()
        mat = (
            Matrix.Translation(center)
            @ Euler(tuple(math.radians(a) for a in rot_deg), "XYZ").to_matrix().to_4x4()
            @ Matrix.Diagonal((size[0], size[1], size[2], 1.0))
        )
        bmesh.ops.create_cube(bm, size=1.0, matrix=mat)
        return self._finalize(bm, name, preset, weights, bevel_width=bevel)

    def add_cone(
        self,
        name: str,
        center: Vector,
        r1: float,
        r2: float,
        depth: float,
        rot_deg: tuple[float, float, float],
        preset: str,
        weights: dict[str, float] | None = None,
        segs: int = 8,
        bevel: float = 0.002,
    ) -> bpy.types.Object:
        bm = bmesh.new()
        mat = Matrix.Translation(center) @ Euler(tuple(math.radians(a) for a in rot_deg), "XYZ").to_matrix().to_4x4()
        bmesh.ops.create_cone(bm, cap_ends=True, cap_tris=False, segments=segs, radius1=r1, radius2=r2, depth=depth, matrix=mat)
        return self._finalize(bm, name, preset, weights, bevel_width=bevel)

    def add_sphere(
        self,
        name: str,
        center: Vector,
        scale: tuple[float, float, float],
        rot_deg: tuple[float, float, float],
        preset: str,
        weights: dict[str, float] | None = None,
        subdiv: int = 2,
    ) -> bpy.types.Object:
        bm = bmesh.new()
        mat = (
            Matrix.Translation(center)
            @ Euler(tuple(math.radians(a) for a in rot_deg), "XYZ").to_matrix().to_4x4()
            @ Matrix.Diagonal((scale[0], scale[1], scale[2], 1.0))
        )
        bmesh.ops.create_icosphere(bm, subdivisions=subdiv, radius=1.0, matrix=mat)
        return self._finalize(bm, name, preset, weights, bevel_width=0.0)

    def add_torus(
        self,
        name: str,
        center: Vector,
        major_r: float,
        minor_r: float,
        rot_deg: tuple[float, float, float],
        preset: str,
        weights: dict[str, float] | None = None,
        major_seg: int = 16,
        minor_seg: int = 8,
        scale: tuple[float, float, float] = (1.0, 1.0, 1.0),
    ) -> bpy.types.Object:
        bm = bmesh.new()
        rot_m = Euler(tuple(math.radians(a) for a in rot_deg), "XYZ").to_matrix().to_4x4()
        sc_m = Matrix.Diagonal((scale[0], scale[1], scale[2], 1.0))
        xform = Matrix.Translation(center) @ rot_m @ sc_m
        rings: list[list[bmesh.types.BMVert]] = []
        for i in range(major_seg):
            a = 2.0 * math.pi * i / major_seg
            ca, sa = math.cos(a), math.sin(a)
            ring = []
            for j in range(minor_seg):
                b = 2.0 * math.pi * j / minor_seg
                r = major_r + minor_r * math.cos(b)
                p = Vector((r * ca, r * sa, minor_r * math.sin(b)))
                ring.append(bm.verts.new(xform @ p))
            rings.append(ring)
        for i in range(major_seg):
            r0 = rings[i]
            r1 = rings[(i + 1) % major_seg]
            for j in range(minor_seg):
                jn = (j + 1) % minor_seg
                bm.faces.new((r0[j], r1[j], r1[jn], r0[jn]))
        return self._finalize(bm, name, preset, weights, bevel_width=0.0)

    def add_tube(
        self,
        name: str,
        points: list[Vector],
        radii: list[float],
        preset: str,
        weights: dict[str, float] | None = None,
        segs: int = 8,
        cap_ends: bool = True,
        oval_ratio: float = 1.0,
    ) -> bpy.types.Object:
        """Sweeps a smooth organic/rope/root/horn tube along a 3D polyline."""
        bm = bmesh.new()
        rings: list[list[bmesh.types.BMVert]] = []
        prev_n = Vector((1.0, 0.0, 0.0))
        for idx, p in enumerate(points):
            if idx == 0:
                tang = (points[1] - points[0]).normalized()
            elif idx == len(points) - 1:
                tang = (points[-1] - points[-2]).normalized()
            else:
                tang = (points[idx + 1] - points[idx - 1]).normalized()
            if tang.length < 1e-6:
                tang = Vector((0.0, 0.0, 1.0))
            n = prev_n - tang * prev_n.dot(tang)
            if n.length < 1e-4:
                ref = Vector((0.0, 1.0, 0.0)) if abs(tang.x) > 0.8 else Vector((1.0, 0.0, 0.0))
                n = tang.cross(ref)
            n.normalize()
            b = tang.cross(n).normalized()
            prev_n = n
            rad = radii[idx]
            ring = []
            for k in range(segs):
                ang = 2.0 * math.pi * k / segs
                offset = n * (math.cos(ang) * rad) + b * (math.sin(ang) * rad * oval_ratio)
                ring.append(bm.verts.new(p + offset))
            rings.append(ring)
        for i in range(len(rings) - 1):
            r0, r1 = rings[i], rings[i + 1]
            for k in range(segs):
                kn = (k + 1) % segs
                bm.faces.new((r0[k], r1[k], r1[kn], r0[kn]))
        if cap_ends and len(rings) >= 2:
            bm.faces.new(list(reversed(rings[0])))
            bm.faces.new(rings[-1])
        return self._finalize(bm, name, preset, weights, bevel_width=0.0)

    def add_chain(
        self,
        name: str,
        points: list[Vector],
        link_r: float,
        wire_r: float,
        preset: str,
        weights: dict[str, float] | None = None,
    ) -> None:
        """Places tightly interlocked 3D iron chain links along a polyline."""
        # Resample polyline into uniform tightly interlocking link intervals
        step = max(link_r * 1.42, 0.012)
        sampled: list[tuple[Vector, Vector]] = []
        for idx in range(len(points) - 1):
            p0, p1 = points[idx], points[idx + 1]
            seg = p1 - p0
            seg_len = seg.length
            if seg_len < 1e-5:
                continue
            d = seg / seg_len
            n_links = max(1, int(round(seg_len / step)))
            for k in range(n_links):
                t = (k + 0.5) / float(n_links)
                sampled.append((p0.lerp(p1, t), d))
        for li, (mid, d) in enumerate(sampled):
            quat = d.to_track_quat("Z", "Y")
            eul = quat.to_euler("XYZ")
            spin = 90.0 if li % 2 == 1 else 0.0
            rot_deg = (math.degrees(eul.x), math.degrees(eul.y), math.degrees(eul.z) + spin)
            self.add_torus(
                f"{name}_L{li}",
                mid,
                major_r=link_r,
                minor_r=wire_r,
                rot_deg=rot_deg,
                preset=preset,
                weights=weights,
                major_seg=12,
                minor_seg=6,
                scale=(0.68, 0.68, 1.32),
            )

    def join_all(self, name: str | None = None) -> bpy.types.Object:
        bpy.ops.object.select_all(action="DESELECT")
        if self.target is not None:
            for p in self.parts:
                p.select_set(True)
            self.target.select_set(True)
            bpy.context.view_layer.objects.active = self.target
            if self.parts:
                bpy.ops.object.join()
            self.parts.clear()
            return self.target
        assert self.parts
        for p in self.parts:
            p.select_set(True)
        bpy.context.view_layer.objects.active = self.parts[0]
        if len(self.parts) > 1:
            bpy.ops.object.join()
        obj = bpy.context.view_layer.objects.active
        if name:
            obj.name = name
        self.parts.clear()
        return obj


# =====================================================================================================================
# 1. SK_Mon_Volgan — Massive Eclipse Dire-Wolf Boss (exact SKEL_Quadruped from SK_Mon_MoonHound.fbx)
# =====================================================================================================================
def _regrade_volgan_base(body: bpy.types.Object) -> None:
    """Regrades MoonHound base skin to dark obsidian-silver dire-wolf hide & bulks up boss silhouette."""
    me = body.data
    _strip_outline_slot(body)
    # Bulk up dire-wolf body slightly along vertex normals (preserving paws on ground Z>=0)
    bm = bmesh.new()
    bm.from_mesh(me)
    bm.verts.ensure_lookup_table()
    bm.normal_update()
    for v in bm.verts:
        z = v.co.z
        if z > 0.16:
            # Stronger boss bulk across chest, shoulders & haunches
            bulk = 0.022 + 0.020 * max(0.0, min(1.0, (z - 0.30) / 0.45))
            if v.co.y < -0.15 and v.co.y > -0.52 and z > 0.38:
                bulk += 0.018  # massive ribcage & shoulder chest
            v.co += v.normal * bulk
    bm.to_mesh(me)
    bm.free()
    me.update()

    _ensure_vcol_attrs(me)
    col_a = me.color_attributes["W4Color"].data
    mat_a = me.color_attributes["W4Mat"].data
    em_a = me.color_attributes["W4Emit"].data

    for poly in me.polygons:
        poly.use_smooth = True
        for li in poly.loop_indices:
            v = me.vertices[me.loops[li].vertex_index].co
            # Underbelly & lower legs slightly silver-ash; dorsal hide deep obsidian wolf-fur; eyes/maw eclipse-violet
            if v.y < -0.60 and v.z > 0.63 and abs(v.x) > 0.025 and abs(v.x) < 0.085:
                bc, m, r, em, es = MAT_PRESETS["eclipse_violet"]
            elif v.z < 0.44 and abs(v.x) < 0.13 and -0.45 < v.y < 0.42:
                bc, m, r, em, es = MAT_PRESETS["wolf_fur_mid"]
            elif v.z > 0.68:
                bc, m, r, em, es = MAT_PRESETS["wolf_fur_dark"]
            else:
                bc, m, r, em, es = MAT_PRESETS["wolf_fur_dark"]
            col_a[li].color = (bc[0], bc[1], bc[2], 1.0)
            mat_a[li].color = (m, r, min(1.0, es / 3.0), 1.0)
            em_a[li].color = (em[0], em[1], em[2], 1.0)


def _sculpt_volgan(b: SculptBuilder) -> None:
    spine4 = b.bone_pos("spine_04", 0.45)
    spine3 = b.bone_pos("spine_03", 0.5)
    spine2 = b.bone_pos("spine_02", 0.5)
    spine1 = b.bone_pos("spine_01", 0.5)
    pelvis = b.bone_pos("pelvis", 0.5)
    neck1 = b.bone_pos("neck_01", 0.45)
    neck2 = b.bone_pos("neck_02", 0.5)
    head = b.bone_pos("head", 0.4)
    jaw = b.bone_pos("jaw", 0.45)

    # 1. Massive Jagged Shoulder Ruff & Sweeping Dorsal Dire-Mane
    ruff_specs = [
        # (anchor_bone, offset, r_base, length, rot_deg, preset)
        ("spine_04", Vector((0.0, -0.02, 0.16)), 0.095, 0.34, (-52, 0, 0), "wolf_fur_dark"),
        ("spine_04", Vector((0.0, 0.04, 0.15)), 0.082, 0.30, (-62, 0, 0), "wolf_fur_silver"),
        ("neck_01",  Vector((0.0, -0.02, 0.13)), 0.085, 0.28, (-45, 0, 0), "wolf_fur_dark"),
        ("neck_02",  Vector((0.0, 0.00, 0.11)), 0.070, 0.24, (-40, 0, 0), "wolf_fur_mid"),
        ("spine_03", Vector((0.0, 0.02, 0.13)), 0.078, 0.28, (-68, 0, 0), "wolf_fur_dark"),
        ("spine_02", Vector((0.0, 0.02, 0.11)), 0.064, 0.24, (-72, 0, 0), "wolf_fur_silver"),
        ("spine_01", Vector((0.0, 0.02, 0.09)), 0.055, 0.20, (-74, 0, 0), "wolf_fur_dark"),
    ]
    for i, (bn, off, rad, ln, rot, pre) in enumerate(ruff_specs):
        p = b.bone_pos(bn, 0.45) + off
        b.add_cone(f"Volgan_DorsalMane_{i}", p, rad, 0.008, ln, rot, pre, {bn: 1.0}, segs=7, bevel=0.002)

    # Flanking jagged shoulder ruff spikes (broadens silhouette dramatically)
    for side in (-1.0, 1.0):
        for i, (bn, dx, dy, dz, rad, ln, tilt_y, tilt_x, pre) in enumerate((
            ("spine_04", 0.145, -0.04, 0.06, 0.072, 0.28, 38.0, -48.0, "wolf_fur_dark"),
            ("spine_04", 0.175,  0.03, 0.00, 0.064, 0.26, 54.0, -56.0, "wolf_fur_silver"),
            ("spine_04", 0.140, -0.10, -0.04, 0.058, 0.22, 46.0, -34.0, "wolf_fur_mid"),
            ("neck_01",  0.125, -0.01, 0.04, 0.060, 0.22, 42.0, -40.0, "wolf_fur_dark"),
            ("spine_03", 0.155,  0.02, 0.02, 0.062, 0.24, 52.0, -64.0, "wolf_fur_dark"),
            ("pelvis",   0.135,  0.00, 0.02, 0.056, 0.20, 48.0, -68.0, "wolf_fur_mid"),
        )):
            p = b.bone_pos(bn, 0.45) + Vector((side * dx, dy, dz))
            b.add_cone(
                f"Volgan_SideRuff_{int(side)}_{i}",
                p, rad, 0.007, ln, (tilt_x, side * tilt_y, 0.0), pre, {bn: 1.0}, segs=7, bevel=0.002,
            )

    # 2. Heavy Broken Iron Collar & Trailing Snapped Tether Chains (Act 1 -> Act 2 visual storytelling!)
    collar_c = neck1 + Vector((0.0, -0.02, -0.02))
    b.add_torus(
        "Volgan_IronCollar_Main", collar_c, major_r=0.145, minor_r=0.032,
        rot_deg=(78.0, 0.0, 0.0), preset="iron_dark", weights={"neck_01": 0.75, "spine_04": 0.25},
        major_seg=18, minor_seg=8, scale=(1.04, 1.0, 1.15),
    )
    b.add_torus(
        "Volgan_IronCollar_Trim", collar_c + Vector((0.0, -0.022, 0.0)), major_r=0.154, minor_r=0.013,
        rot_deg=(78.0, 0.0, 0.0), preset="bronze_tarnished", weights={"neck_01": 0.75, "spine_04": 0.25},
        major_seg=18, minor_seg=6, scale=(1.04, 1.0, 1.15),
    )
    # Iron collar spikes & shackle lock plate
    for k in range(8):
        ang = 2.0 * math.pi * k / 8.0 + 0.35
        sx = math.cos(ang) * 0.168
        sz = math.sin(ang) * 0.168
        sp_pos = collar_c + Vector((sx, -0.015, sz))
        b.add_cone(
            f"Volgan_CollarSpike_{k}", sp_pos, 0.018, 0.003, 0.068,
            (0.0, math.degrees(math.atan2(sx, sz)), 0.0), "iron_chain", {"neck_01": 1.0}, segs=6, bevel=0.001,
        )
    # Heavy ventral iron shackle ring + 3 broken iron chain tails dragging off the collar
    shackle_c = collar_c + Vector((0.0, -0.05, -0.175))
    b.add_torus(
        "Volgan_ShackleRing", shackle_c, major_r=0.052, minor_r=0.015,
        rot_deg=(0.0, 90.0, 0.0), preset="iron_chain", weights={"neck_01": 0.8, "spine_04": 0.2},
    )
    chain_left = [
        collar_c + Vector((0.145, -0.01, -0.07)),
        collar_c + Vector((0.200,  0.06, -0.15)),
        collar_c + Vector((0.225,  0.16, -0.24)),
        collar_c + Vector((0.210,  0.27, -0.34)),
        collar_c + Vector((0.235,  0.37, -0.42)),
    ]
    chain_right = [
        collar_c + Vector((-0.145, -0.01, -0.07)),
        collar_c + Vector((-0.195,  0.07, -0.16)),
        collar_c + Vector((-0.215,  0.18, -0.26)),
        collar_c + Vector((-0.190,  0.29, -0.35)),
    ]
    chain_front = [
        shackle_c + Vector((0.0, -0.01, -0.03)),
        shackle_c + Vector((0.02, -0.04, -0.12)),
        shackle_c + Vector((-0.02, -0.02, -0.21)),
        shackle_c + Vector((0.01,  0.03, -0.29)),
    ]
    b.add_chain("Volgan_ChainL", chain_left, 0.030, 0.009, "iron_chain", {"spine_04": 0.65, "neck_01": 0.35})
    b.add_chain("Volgan_ChainR", chain_right, 0.030, 0.009, "iron_chain", {"spine_04": 0.65, "neck_01": 0.35})
    b.add_chain("Volgan_ChainFront", chain_front, 0.026, 0.008, "iron_chain", {"neck_01": 0.8, "spine_04": 0.2})

    # 3. Dire-Wolf Skull Crest, Curved Ivory Fangs, Glowing Eclipse-Violet Maw & Eyes
    b.add_sphere("Volgan_BrowCrest", head + Vector((0.0, -0.04, 0.055)), (0.095, 0.115, 0.058), (-10, 0, 0), "wolf_fur_dark", {"head": 1.0})
    # Glowing Eclipse-Violet forehead lunar crescent rune
    b.add_torus("Volgan_ForeheadRune", head + Vector((0.0, -0.085, 0.092)), 0.034, 0.009, (68, 0, 0), "eclipse_violet", {"head": 1.0})
    # Blazing Eclipse-Violet eyes & inner maw glow
    for side in (-1.0, 1.0):
        b.add_sphere(
            f"Volgan_Eye_{int(side)}", head + Vector((side * 0.052, -0.095, 0.042)),
            (0.022, 0.026, 0.016), (0, side * 18, 0), "eclipse_violet", {"head": 1.0}, subdiv=1,
        )
        # Elongated curved upper & lower dire fangs
        b.add_cone(
            f"Volgan_UpperFang_{int(side)}", head + Vector((side * 0.042, -0.165, -0.030)),
            0.014, 0.002, 0.072, (168, side * -8, 0), "bone_ivory", {"head": 1.0}, segs=6, bevel=0.001,
        )
        b.add_cone(
            f"Volgan_LowerFang_{int(side)}", jaw + Vector((side * 0.036, -0.105, 0.010)),
            0.012, 0.002, 0.054, (14, side * 8, 0), "bone_ivory", {"jaw": 1.0}, segs=6, bevel=0.001,
        )
        # Scarred jagged dire-wolf ears
        ear_p = b.bone_pos("ear_l" if side > 0 else "ear_r", 0.5)
        b.add_cone(
            f"Volgan_DireEar_{int(side)}", ear_p + Vector((side * 0.015, 0.01, 0.048)),
            0.038, 0.005, 0.135, (-18, side * 22, 0), "wolf_fur_dark",
            {"ear_l" if side > 0 else "ear_r": 1.0}, segs=6, bevel=0.001,
        )
    # Glowing Eclipse-Violet maw core between upper palate and jaw
    b.add_sphere("Volgan_EclipseMaw", jaw + Vector((0.0, -0.075, 0.022)), (0.046, 0.078, 0.032), (0, 0, 0), "eclipse_violet", {"jaw": 0.65, "head": 0.35}, subdiv=1)

    # 4. Glowing Eclipse-Violet Arcane Runes along Shoulders & Flanks
    for side in (-1.0, 1.0):
        # Shoulder eclipse arc + flank rune scars
        b.add_torus(
            f"Volgan_ShoulderRune_{int(side)}", spine4 + Vector((side * 0.148, -0.02, -0.04)),
            0.062, 0.010, (0, 90, 0), "eclipse_violet", {"spine_04": 1.0}, scale=(1.0, 1.25, 0.65),
        )
        for ri, (bn, dy, dz, ln) in enumerate((
            ("spine_03", 0.0,  0.01, 0.13),
            ("spine_02", 0.02, 0.02, 0.11),
            ("pelvis",  -0.02, 0.01, 0.12),
        )):
            rp = b.bone_pos(bn, 0.5) + Vector((side * 0.142, dy, dz))
            b.add_box(f"Volgan_FlankRune_{int(side)}_{ri}", rp, (0.018, ln, 0.022), (0, 0, side * 12), "eclipse_violet", {bn: 1.0}, bevel=0.002)

    # 5. Tattered Battle-Banner Shreds Draped Across Shoulders & Flanks (tapered torn pennants)
    for side in (-1.0, 1.0):
        for bi, (bn, dy, dz, ln, pre) in enumerate((
            ("spine_03", -0.02, -0.04, 0.30, "banner_crimson"),
            ("spine_02",  0.07, -0.05, 0.27, "banner_indigo"),
            ("pelvis",   -0.03, -0.04, 0.24, "banner_crimson"),
        )):
            anchor = b.bone_pos(bn, 0.5) + Vector((side * 0.145, dy, dz))
            pts = [
                anchor + Vector((0.0, 0.0, 0.06)),
                anchor + Vector((side * 0.025, 0.04, -ln * 0.35)),
                anchor + Vector((side * 0.040, 0.09, -ln * 0.80)),
                anchor + Vector((side * 0.045, 0.13, -ln * 1.05)),
            ]
            b.add_tube(f"Volgan_Banner_{int(side)}_{bi}", pts, [0.042, 0.036, 0.024, 0.005], pre, {bn: 1.0}, segs=4, oval_ratio=0.35)

    # 6. Heavy Dire Paw Claws & Spiked Tail Mane
    for toe_bn in ("foretoe_l", "foretoe_r", "hindtoe_l", "hindtoe_r"):
        tp = b.bone_pos(toe_bn, 0.72)
        for ci, ox in enumerate((-0.026, 0.0, 0.026)):
            b.add_cone(
                f"Volgan_Claw_{toe_bn}_{ci}", tp + Vector((ox, -0.045, 0.008)),
                0.011, 0.002, 0.062, (108, 0, 0), "bone_ivory", {toe_bn: 1.0}, segs=5, bevel=0.001,
            )
    for ti, tbn in enumerate(("tail_01", "tail_02", "tail_03")):
        tp = b.bone_pos(tbn, 0.5)
        rad = 0.082 - 0.014 * ti
        b.add_cone(f"Volgan_TailTuft_{ti}", tp + Vector((0.0, 0.03, 0.01)), rad, rad * 0.45, 0.20, (-104, 0, 0),
                   "wolf_fur_silver" if ti == 1 else "wolf_fur_dark", {tbn: 1.0}, segs=7, bevel=0.002)


# =====================================================================================================================
# 2. SK_Mon_Cantor — The Cantor of the Hanged Mini-Boss (exact SKEL_Human from SK_Mon_RisenFootman.fbx)
# =====================================================================================================================
def _regrade_cantor_base(body: bpy.types.Object) -> None:
    me = body.data
    _strip_outline_slot(body)
    _ensure_vcol_attrs(me)
    col_a = me.color_attributes["W4Color"].data
    mat_a = me.color_attributes["W4Mat"].data
    em_a = me.color_attributes["W4Emit"].data
    for poly in me.polygons:
        poly.use_smooth = True
        for li in poly.loop_indices:
            v = me.vertices[me.loops[li].vertex_index].co
            if v.z > 1.56 and v.y < -0.04:
                bc, m, r, em, es = MAT_PRESETS["pale_visage"]
            elif v.z > 1.05:
                bc, m, r, em, es = MAT_PRESETS["robe_indigo"]
            else:
                bc, m, r, em, es = MAT_PRESETS["robe_hemlock"]
            col_a[li].color = (bc[0], bc[1], bc[2], 1.0)
            mat_a[li].color = (m, r, min(1.0, es / 3.0), 1.0)
            em_a[li].color = (em[0], em[1], em[2], 1.0)


def _sculpt_cantor(b: SculptBuilder) -> None:
    head = b.bone_pos("head", 0.55)
    neck = b.bone_pos("neck_01", 0.5)
    sp3 = b.bone_pos("spine_03", 0.55)
    sp2 = b.bone_pos("spine_02", 0.5)
    pelvis = b.bone_pos("pelvis", 0.4)
    hand_r = b.bone_pos("hand_r", 0.65)
    hand_l = b.bone_pos("hand_l", 0.65)

    # 1. Tall Peaked Choir-Warden Hood & Cowl with Brass Trim + Glowing Moonlight-Violet Eyes
    b.add_cone("Cantor_HoodCrown", head + Vector((0.0, 0.035, 0.145)), 0.168, 0.028, 0.34, (14, 0, 0), "robe_indigo", {"head": 0.9, "neck_01": 0.1}, segs=10)
    b.add_torus("Cantor_HoodBrim", head + Vector((0.0, -0.075, 0.015)), 0.135, 0.026, (78, 0, 0), "robe_hemlock", {"head": 1.0}, scale=(1.0, 1.18, 0.9))
    b.add_torus("Cantor_HoodTrim", head + Vector((0.0, -0.095, 0.015)), 0.138, 0.009, (78, 0, 0), "brass_ornate", {"head": 1.0}, scale=(1.0, 1.18, 0.9))
    # Shadowed hollow mask & blazing silver-violet choir eyes
    b.add_sphere("Cantor_FaceMask", head + Vector((0.0, -0.068, 0.0)), (0.088, 0.065, 0.105), (0, 0, 0), "iron_dark", {"head": 1.0}, subdiv=2)
    for side in (-1.0, 1.0):
        b.add_sphere(f"Cantor_Eye_{int(side)}", head + Vector((side * 0.034, -0.125, 0.018)), (0.017, 0.014, 0.011), (0, 0, 0), "cantor_glow", {"head": 1.0}, subdiv=1)

    # 2. Broad Layered Choir-Warden Mantle, Shoulder Capelet & Brass Clasps
    b.add_cone("Cantor_MantleUpper", sp3 + Vector((0.0, 0.01, -0.03)), 0.36, 0.19, 0.28, (0, 0, 0), "robe_indigo", {"spine_03": 0.85, "spine_02": 0.15}, segs=12)
    b.add_torus("Cantor_MantleHemTrim", sp3 + Vector((0.0, 0.01, -0.155)), 0.34, 0.014, (0, 0, 0), "brass_ornate", {"spine_03": 0.7, "spine_02": 0.3}, scale=(1.02, 0.76, 1.0))
    for side in (-1.0, 1.0):
        cb = "clavicle_l" if side > 0 else "clavicle_r"
        ua = "upperarm_l" if side > 0 else "upperarm_r"
        la = "lowerarm_l" if side > 0 else "lowerarm_r"
        cp = b.bone_pos(cb, 0.85)
        b.add_sphere(f"Cantor_Spaulder_{int(side)}", cp + Vector((side * 0.055, 0.0, 0.025)), (0.125, 0.140, 0.095), (0, side * -18, 0), "robe_hemlock", {cb: 0.7, ua: 0.3})
        b.add_torus(f"Cantor_SpaulderBrass_{int(side)}", cp + Vector((side * 0.065, 0.0, -0.015)), 0.115, 0.011, (0, side * -18, 0), "brass_ornate", {cb: 0.7, ua: 0.3})
        # Wide ceremonial bell sleeves
        lp = b.bone_pos(la, 0.55)
        b.add_cone(f"Cantor_Sleeve_{int(side)}", lp + Vector((0, 0, -0.02)), 0.105, 0.068, 0.26, (0, side * 26, 0), "robe_indigo", {la: 1.0}, segs=10)

    # 3. Coiled Hemp Rope Stole Draped Over Shoulders & Belt Choir-Bells
    for side in (-1.0, 1.0):
        stole_pts = [
            neck + Vector((side * 0.10, 0.08, 0.02)),
            sp3 + Vector((side * 0.15, -0.02, 0.05)),
            sp3 + Vector((side * 0.12, -0.145, -0.08)),
            sp2 + Vector((side * 0.11, -0.155, -0.10)),
            pelvis + Vector((side * 0.10, -0.150, -0.18)),
            pelvis + Vector((side * 0.09, -0.140, -0.44)),
        ]
        b.add_tube(f"Cantor_RopeStole_{int(side)}", stole_pts, [0.026, 0.030, 0.028, 0.028, 0.026, 0.022],
                   "hemp_rope", {"spine_03": 0.45, "spine_02": 0.35, "pelvis": 0.20}, segs=8)
        # Hangman's knot tassels at bottom of stole
        b.add_cone(f"Cantor_StoleTassel_{int(side)}", stole_pts[-1] + Vector((0, 0, -0.05)), 0.034, 0.016, 0.09, (0, 0, 0), "hemp_frayed", {"pelvis": 1.0}, segs=8)
    # Waist rope cincture + 3 brass choir bells
    b.add_torus("Cantor_WaistRope", pelvis + Vector((0.0, 0.0, 0.04)), 0.185, 0.024, (0, 0, 0), "hemp_rope", {"pelvis": 1.0}, scale=(1.10, 0.85, 1.0))
    for bi, ang_d in enumerate((-55.0, 0.0, 55.0)):
        ang = math.radians(ang_d)
        bp = pelvis + Vector((math.sin(ang) * 0.21, -math.cos(ang) * 0.17, -0.06))
        b.add_cone(f"Cantor_BeltBell_{bi}", bp, 0.042, 0.020, 0.075, (0, 0, 0), "brass_ornate", {"pelvis": 1.0}, segs=10)

    # Pleated choir-warden lower robe panels (front/back/sides)
    b.add_box("Cantor_RobeFront", b.bone_pos("tabard_f_01", 0.5) + Vector((0, -0.02, -0.12)), (0.28, 0.045, 0.56), (4, 0, 0), "robe_hemlock", {"tabard_f_01": 0.5, "tabard_f_02": 0.5})
    b.add_box("Cantor_RobeBack",  b.bone_pos("tabard_b_01", 0.5) + Vector((0,  0.03, -0.14)), (0.34, 0.045, 0.62), (-5, 0, 0), "robe_indigo",  {"tabard_b_01": 0.5, "tabard_b_02": 0.5})
    for side in (-1.0, 1.0):
        th = "thigh_l" if side > 0 else "thigh_r"
        tp = b.bone_pos(th, 0.45)
        b.add_cone(f"Cantor_RobeSkirt_{int(side)}", tp + Vector((side * 0.045, 0.0, -0.08)), 0.155, 0.105, 0.54, (0, side * -6, 0), "robe_hemlock", {th: 1.0}, segs=9)

    # 4. Ornate Hanging Brass Censer-Lamp in Right Hand (hand_r / weapon_r)
    chain_pts = [
        hand_r + Vector((0.0, -0.04, -0.02)),
        hand_r + Vector((0.0, -0.06, -0.11)),
        hand_r + Vector((0.0, -0.07, -0.20)),
        hand_r + Vector((0.0, -0.07, -0.29)),
    ]
    b.add_chain("Cantor_CenserChain", chain_pts, 0.018, 0.005, "iron_chain", {"hand_r": 0.7, "weapon_r": 0.3})
    lamp_c = hand_r + Vector((0.0, -0.07, -0.43))
    b.add_cone("Cantor_LampRoof", lamp_c + Vector((0, 0, 0.11)), 0.115, 0.018, 0.13, (0, 0, 0), "brass_ornate", {"hand_r": 0.7, "weapon_r": 0.3}, segs=6)
    b.add_cone("Cantor_LampBase", lamp_c + Vector((0, 0, -0.12)), 0.022, 0.105, 0.11, (0, 0, 0), "brass_ornate", {"hand_r": 0.7, "weapon_r": 0.3}, segs=6)
    b.add_sphere("Cantor_LampCore", lamp_c, (0.068, 0.068, 0.095), (0, 0, 0), "cantor_glow", {"hand_r": 0.7, "weapon_r": 0.3}, subdiv=2)
    for k in range(6):
        a = 2.0 * math.pi * k / 6.0
        rib_p = lamp_c + Vector((math.cos(a) * 0.088, math.sin(a) * 0.088, 0.0))
        b.add_box(f"Cantor_LampRib_{k}", rib_p, (0.014, 0.014, 0.17), (0, 0, math.degrees(a)), "brass_ornate", {"hand_r": 0.7, "weapon_r": 0.3}, bevel=0.001)

    # 5. Choir Crozier Staff in Left Hand (hand_l / weapon_l)
    staff_pts = [
        hand_l + Vector((0.03, -0.04, -0.74)),
        hand_l + Vector((0.02, -0.05,  0.00)),
        hand_l + Vector((0.01, -0.06,  0.64)),
        hand_l + Vector((0.04, -0.11,  0.80)),
        hand_l + Vector((0.08, -0.16,  0.84)),
        hand_l + Vector((0.10, -0.18,  0.74)),
    ]
    b.add_tube("Cantor_Crozier", staff_pts, [0.018, 0.022, 0.022, 0.020, 0.018, 0.012], "iron_dark", {"hand_l": 0.7, "weapon_l": 0.3}, segs=8)
    b.add_torus("Cantor_CrozierHalo", hand_l + Vector((0.04, -0.11, 0.74)), 0.095, 0.014, (0, 90, 0), "brass_ornate", {"hand_l": 0.7, "weapon_l": 0.3})
    b.add_sphere("Cantor_CrozierOrb", hand_l + Vector((0.04, -0.11, 0.74)), (0.036, 0.036, 0.042), (0, 0, 0), "cantor_glow", {"hand_l": 0.7, "weapon_l": 0.3}, subdiv=1)


# =====================================================================================================================
# 3. SK_Mon_HangedOne — The Hanged Ambush Monster (exact SKEL_Human from SK_Mon_RisenFootman.fbx)
# =====================================================================================================================
def _regrade_hanged_base(body: bpy.types.Object) -> None:
    me = body.data
    _strip_outline_slot(body)
    # Slightly gaunt/emaciated torso taper for eerie hanging corpse silhouette
    bm = bmesh.new()
    bm.from_mesh(me)
    for v in bm.verts:
        if 0.85 < v.co.z < 1.38 and abs(v.co.x) < 0.22:
            v.co.x *= 0.90
            v.co.y *= 0.92
    bm.to_mesh(me)
    bm.free()
    me.update()

    _ensure_vcol_attrs(me)
    col_a = me.color_attributes["W4Color"].data
    mat_a = me.color_attributes["W4Mat"].data
    em_a = me.color_attributes["W4Emit"].data
    for poly in me.polygons:
        poly.use_smooth = True
        for li in poly.loop_indices:
            v = me.vertices[me.loops[li].vertex_index].co
            if v.z > 1.48 or (v.z < 1.00 and abs(v.x) > 0.38):
                bc, m, r, em, es = MAT_PRESETS["pale_visage"]
            else:
                bc, m, r, em, es = MAT_PRESETS["rag_dark"]
            col_a[li].color = (bc[0], bc[1], bc[2], 1.0)
            mat_a[li].color = (m, r, min(1.0, es / 3.0), 1.0)
            em_a[li].color = (em[0], em[1], em[2], 1.0)


def _sculpt_hanged_one(b: SculptBuilder) -> None:
    head = b.bone_pos("head", 0.52)
    neck = b.bone_pos("neck_01", 0.45)
    sp3 = b.bone_pos("spine_03", 0.5)
    sp2 = b.bone_pos("spine_02", 0.5)
    pelvis = b.bone_pos("pelvis", 0.4)

    # 1. Pale Moonlit Visage (gaunt sculpted hollow-cheeked face + glowing cold moonlight eyes)
    b.add_sphere("Hanged_MoonVisage", head + Vector((0.0, -0.025, 0.015)), (0.096, 0.110, 0.125), (6, 0, 0), "pale_visage", {"head": 1.0}, subdiv=2)
    b.add_box("Hanged_GauntJaw", b.bone_pos("jaw", 0.5) + Vector((0.0, -0.025, -0.01)), (0.072, 0.078, 0.068), (12, 0, 0), "pale_visage", {"jaw": 1.0}, bevel=0.010)
    # Recessed dark eye hollows + cold moonlit pinprick eyes
    for side in (-1.0, 1.0):
        b.add_sphere(f"Hanged_Socket_{int(side)}", head + Vector((side * 0.038, -0.105, 0.024)), (0.026, 0.018, 0.022), (0, 0, 0), "iron_dark", {"head": 1.0}, subdiv=1)
        b.add_sphere(f"Hanged_EyeGlow_{int(side)}", head + Vector((side * 0.038, -0.118, 0.024)), (0.013, 0.010, 0.010), (0, 0, 0), "hanged_eye_glow", {"head": 1.0}, subdiv=1)
    # Thin stringy damp hair strands draping over skull
    for hi, (dx, dy, dz) in enumerate(((-0.08, 0.02, 0.04), (0.08, 0.02, 0.04), (-0.05, 0.08, 0.02), (0.05, 0.08, 0.02), (0.0, 0.09, 0.04))):
        p0 = head + Vector((dx, dy, dz + 0.06))
        p1 = head + Vector((dx * 1.3, dy + 0.02, dz - 0.10))
        p2 = head + Vector((dx * 1.4, dy + 0.03, dz - 0.24))
        b.add_tube(f"Hanged_Hair_{hi}", [p0, p1, p2], [0.020, 0.015, 0.006], "rag_dark", {"head": 0.75, "neck_01": 0.25}, segs=6)

    # 2. Frayed Hemp Noose-Scarf (tight multi-coil hangman's collar + barrel knot + frayed cut rope tail)
    for ci, dz in enumerate((-0.025, 0.0, 0.025, 0.050)):
        b.add_torus(
            f"Hanged_NooseCoil_{ci}", neck + Vector((0.0, -0.005, dz)),
            major_r=0.092 + 0.005 * (ci % 2), minor_r=0.022,
            rot_deg=(4.0 * (ci - 1), 3.0 * (ci % 2), 0.0),
            preset="hemp_rope" if ci % 2 == 0 else "hemp_frayed",
            weights={"neck_01": 0.85, "spine_03": 0.15},
            major_seg=18, minor_seg=8,
        )
    # Iconic stacked hangman's barrel-knot at left neck
    for ki in range(5):
        b.add_torus(
            f"Hanged_BarrelKnot_{ki}", neck + Vector((0.118, -0.032, 0.020 + 0.026 * ki)),
            major_r=0.030, minor_r=0.016, rot_deg=(0, 18, 0),
            preset="hemp_rope", weights={"neck_01": 0.9, "head": 0.1}, major_seg=12, minor_seg=6,
        )
    # Cut frayed rope scarf tail draping over left shoulder & down chest
    tail_pts = [
        neck + Vector((0.118, -0.032, 0.145)),
        neck + Vector((0.155, -0.055, 0.100)),
        sp3  + Vector((0.170, -0.115, 0.020)),
        sp2  + Vector((0.145, -0.145, -0.060)),
        pelvis + Vector((0.110, -0.155, -0.040)),
        pelvis + Vector((0.130, -0.150, -0.220)),
    ]
    b.add_tube("Hanged_NooseTail", tail_pts, [0.024, 0.024, 0.023, 0.022, 0.020, 0.016],
               "hemp_rope", {"spine_03": 0.5, "spine_02": 0.3, "pelvis": 0.2}, segs=8)
    # Frayed splayed hemp fibers at cut end
    end_p = tail_pts[-1]
    for fi, (fx, fy, fz) in enumerate(((-0.028, -0.01, -0.11), (0.0, -0.02, -0.13), (0.032, 0.01, -0.10), (0.015, 0.02, -0.09))):
        b.add_tube(f"Hanged_FrayStrand_{fi}", [end_p, end_p + Vector((fx * 0.5, fy * 0.5, fz * 0.5)), end_p + Vector((fx, fy, fz))],
                   [0.010, 0.007, 0.003], "hemp_frayed", {"pelvis": 1.0}, segs=5)

    # 3. Elongated Clawed Arms & Wicked Curved Bone-Iron Talons (unmistakable ambush silhouette!)
    for side in (-1.0, 1.0):
        ua = "upperarm_l" if side > 0 else "upperarm_r"
        la = "lowerarm_l" if side > 0 else "lowerarm_r"
        ha = "hand_l" if side > 0 else "hand_r"
        fa = "fingers_01_l" if side > 0 else "fingers_01_r"
        # Rope-bound gaunt forearms
        p_elbow = b.bone_pos(la, 0.15)
        p_wrist = b.bone_pos(la, 0.92)
        b.add_tube(f"Hanged_GauntForearm_{int(side)}", [p_elbow, p_elbow.lerp(p_wrist, 0.5), p_wrist],
                   [0.052, 0.044, 0.040], "pale_visage", {la: 1.0}, segs=8)
        for ri in (0.35, 0.60, 0.82):
            rp = b.bone_pos(la, ri)
            b.add_torus(f"Hanged_WristBind_{int(side)}_{int(ri*10)}", rp, 0.046, 0.010, (0, side * 32, 0), "hemp_rope", {la: 1.0}, major_seg=12, minor_seg=6)
        # Elongated pale palm & 4 wicked long curved talon claws
        hp = b.bone_pos(ha, 0.5)
        fp = b.bone_pos(fa, 0.6)
        dir_arm = (fp - hp).normalized()
        b.add_sphere(f"Hanged_Palm_{int(side)}", hp + dir_arm * 0.04, (0.048, 0.036, 0.072), (0, side * 26, 0), "pale_visage", {ha: 1.0}, subdiv=1)
        for ci, off_y in enumerate((-0.036, -0.012, 0.012, 0.036)):
            splay = (ci - 1.5) * 0.024
            c0 = fp + Vector((side * 0.012, off_y * 0.85, 0.0))
            c1 = c0 + dir_arm * 0.095 + Vector((side * (0.022 + abs(splay) * 0.4), off_y + splay, -0.045))
            c2 = c1 + dir_arm * 0.110 + Vector((side * -0.028, off_y * 0.6 + splay * 1.3, -0.075))
            b.add_tube(f"Hanged_Talon_{int(side)}_{ci}", [c0, c1, c2], [0.012, 0.008, 0.002], "claw_bone", {fa: 0.75, ha: 0.25}, segs=6)
        # Bony hunched shoulder-blade hump
        up = b.bone_pos(ua, 0.1)
        b.add_sphere(f"Hanged_ShoulderHump_{int(side)}", up + Vector((side * -0.02, 0.05, 0.05)), (0.085, 0.080, 0.070), (0, 0, 0), "rag_dark", {"spine_03": 0.7, ua: 0.3}, subdiv=1)

    # 4. Tattered Gallows Coat-Shreds Draping Downward from Waist & Rope-Bound Ankles
    b.add_torus("Hanged_WaistCord", pelvis + Vector((0.0, 0.0, 0.01)), 0.155, 0.016, (0, 0, 0), "hemp_rope", {"pelvis": 1.0}, scale=(1.08, 0.86, 1.0))
    for si, (ox, oy, ln, bn, pre) in enumerate((
        (-0.10, -0.115, 0.44, "tabard_f_01", "rag_dark"),
        ( 0.00, -0.125, 0.52, "tabard_f_02", "robe_hemlock"),
        ( 0.10, -0.115, 0.40, "tabard_f_01", "rag_dark"),
        (-0.11,  0.115, 0.50, "tabard_b_01", "robe_hemlock"),
        ( 0.00,  0.125, 0.58, "tabard_b_02", "rag_dark"),
        ( 0.11,  0.115, 0.46, "tabard_b_01", "robe_hemlock"),
    )):
        dir_y = -1.0 if oy < 0 else 1.0
        pts = [
            pelvis + Vector((ox, oy, 0.00)),
            pelvis + Vector((ox * 1.08, oy + dir_y * 0.025, -ln * 0.45)),
            pelvis + Vector((ox * 1.15, oy + dir_y * 0.040, -ln)),
        ]
        b.add_tube(f"Hanged_Shred_{si}", pts, [0.044, 0.036, 0.008], pre, {bn: 0.65, "pelvis": 0.35}, segs=4, oval_ratio=0.32)
    for side in (-1.0, 1.0):
        cf = "calf_l" if side > 0 else "calf_r"
        ap = b.bone_pos(cf, 0.82)
        b.add_torus(f"Hanged_AnkleRope_{int(side)}", ap, 0.062, 0.014, (0, 0, 0), "hemp_rope", {cf: 1.0}, major_seg=12, minor_seg=6)


# =====================================================================================================================
# 4. SM_Prop_RootBarrowGate — STRICTLY UPRIGHT +Z UP (Z in [~0, +3.40m])
# =====================================================================================================================
def _sculpt_root_barrow_gate(b: SculptBuilder) -> None:
    """Native Blender Z-up gnarled root-and-monolith barrow archway with glowing silver Moon-Seal keystone."""
    # 1. Stepped Moss-Crusted Barrow Plinths & Threshold Slab (Z = 0.0 .. 0.24 m)
    b.add_box("Barrow_ThresholdSlab", Vector((0.0, 0.0, 0.055)), (2.80, 1.12, 0.11), (0, 0, 0), "barrow_stone", bevel=0.018)
    for side in (-1.0, 1.0):
        b.add_box(f"Barrow_PlinthBase_{int(side)}", Vector((side * 1.18, 0.0, 0.14)), (0.82, 0.94, 0.28), (0, 0, side * 4.0), "barrow_stone", bevel=0.022)
        b.add_box(f"Barrow_PlinthStep_{int(side)}", Vector((side * 1.14, 0.0, 0.32)), (0.68, 0.78, 0.16), (0, 0, side * -3.0), "barrow_stone_hi", bevel=0.018)
        # Cushion moss pillows tucked along plinth edges
        b.add_sphere(f"Barrow_PlinthMossA_{int(side)}", Vector((side * 1.48, -0.34, 0.16)), (0.28, 0.24, 0.14), (0, 0, 12), "barrow_moss", subdiv=2)
        b.add_sphere(f"Barrow_PlinthMossB_{int(side)}", Vector((side * 0.88,  0.32, 0.14)), (0.24, 0.22, 0.11), (0, 0, -18), "barrow_moss", subdiv=2)

    # 2. Twin Weathered Megalithic Arch Pillars (Z = 0.34 .. 2.66 m, clear walk-through archway width ~1.72 m)
    for side in (-1.0, 1.0):
        pillar_blocks = [
            (0.66, 0.56, 0.62, 0.58, 1.12,  2.5, "barrow_stone"),
            (1.24, 0.52, 0.58, 0.58, 1.08, -2.0, "barrow_stone_hi"),
            (1.82, 0.48, 0.54, 0.58, 1.04,  3.0, "barrow_stone"),
            (2.38, 0.46, 0.52, 0.54, 0.98, -4.0, "barrow_stone_hi"),
        ]
        for pi, (zc, wx, wy, hz, xoff, tilt_y, pre) in enumerate(pillar_blocks):
            b.add_box(
                f"Barrow_Pillar_{int(side)}_{pi}",
                Vector((side * xoff, 0.0, zc)), (wx, wy, hz), (0, side * tilt_y, side * (pi % 2) * 3.0),
                pre, bevel=0.024,
            )
            # Vertical glowing silver moon-rune slit carved into inner/front monolith face
            if pi in (1, 2):
                b.add_box(
                    f"Barrow_PillarRune_{int(side)}_{pi}",
                    Vector((side * (xoff - wx * 0.36), -wy * 0.48, zc)), (0.042, 0.045, hz * 0.56),
                    (0, side * tilt_y, 0), "moon_silver_glow", bevel=0.004,
                )
        # Flanking gnarled standing ward-stones outside main pillars
        b.add_cone(
            f"Barrow_FlankStone_{int(side)}", Vector((side * 1.62, 0.10, 0.92)),
            0.26, 0.11, 1.84, (4, side * -12, side * 14), "barrow_stone", segs=6, bevel=0.015,
        )

    # 3. Arched Megalithic Barrow Lintel & Crown Monoliths (Z = 2.48 .. 3.40 m)
    arch_stones = [
        (-0.82, 2.74, 0.52, 0.58, 0.44,  28.0, "barrow_stone"),
        (-0.44, 2.94, 0.50, 0.56, 0.42,  14.0, "barrow_stone_hi"),
        ( 0.44, 2.94, 0.50, 0.56, 0.42, -14.0, "barrow_stone_hi"),
        ( 0.82, 2.74, 0.52, 0.58, 0.44, -28.0, "barrow_stone"),
    ]
    for ai, (ax, az, wx, wy, hz, ry, pre) in enumerate(arch_stones):
        b.add_box(f"Barrow_Voussoir_{ai}", Vector((ax, 0.0, az)), (wx, wy, hz), (0, ry, 0), pre, bevel=0.022)

    # Crown capstones rising cleanly to +3.38 m
    b.add_box("Barrow_CrownCapL", Vector((-0.52, 0.04, 3.22)), (0.64, 0.48, 0.32), (0,  11.0, 0), "barrow_stone", bevel=0.020)
    b.add_box("Barrow_CrownCapR", Vector(( 0.52, 0.04, 3.22)), (0.64, 0.48, 0.32), (0, -11.0, 0), "barrow_stone", bevel=0.020)
    b.add_cone("Barrow_CrownSpire", Vector((0.0, 0.02, 3.26)), 0.30, 0.08, 0.28, (0, 0, 0), "barrow_stone_hi", segs=6, bevel=0.012)

    # 4. Glowing Silver Moon-Seal Keystone (centered at Z = 2.72 m -> SOCKET_fx_seal!)
    ks_c = Vector((0.0, 0.0, 2.72))
    b.add_box("Barrow_KeystoneBody", ks_c + Vector((0.0, 0.0, 0.14)), (0.48, 0.64, 0.56), (0, 0, 0), "barrow_stone_hi", bevel=0.022)
    # Silver gothic seal frame & luminous crescent + eclipse core on both front (-Y) and back (+Y)
    for face_y in (-0.33, 0.33):
        b.add_torus(
            f"Barrow_SealSilverRing_{int(face_y*10)}", ks_c + Vector((0.0, face_y, 0.08)),
            0.22, 0.028, (90, 0, 0), "silver_metal", major_seg=18, minor_seg=8,
        )
        b.add_torus(
            f"Barrow_SealGlowRing_{int(face_y*10)}", ks_c + Vector((0.0, face_y + (0.012 if face_y > 0 else -0.012), 0.08)),
            0.165, 0.024, (90, 0, 0), "moon_silver_glow", major_seg=18, minor_seg=8,
        )
        b.add_sphere(
            f"Barrow_SealCore_{int(face_y*10)}", ks_c + Vector((0.0, face_y + (0.018 if face_y > 0 else -0.018), 0.08)),
            (0.085, 0.032, 0.125), (0, 0, 0), "moon_silver_glow", subdiv=2,
        )
        # Crescent eclipse shadow disk offset slightly for unmistakable crescent-moon sigil
        b.add_sphere(
            f"Barrow_SealEclipse_{int(face_y*10)}", ks_c + Vector((0.038, face_y + (0.030 if face_y > 0 else -0.030), 0.095)),
            (0.068, 0.022, 0.092), (0, 0, 0), "eclipse_violet", subdiv=2,
        )

    # 5. Gnarled Ancient Hemlock Roots Coiling Around Both Pillars & Arching Overhead (Z = 0.0 .. 3.38 m)
    for side in (-1.0, 1.0):
        # Main heavy coiling trunk-root gripping the monolith from ground to arch crown
        main_root = [
            Vector((side * 1.72, -0.46, 0.02)),
            Vector((side * 1.48, -0.36, 0.34)),
            Vector((side * 1.38,  0.18, 0.88)),
            Vector((side * 0.92,  0.34, 1.42)),
            Vector((side * 0.84, -0.30, 1.98)),
            Vector((side * 1.24, -0.26, 2.52)),
            Vector((side * 0.82,  0.16, 2.98)),
            Vector((side * 0.24,  0.22, 3.24)),
            Vector((side * -0.18, 0.10, 3.30)),
        ]
        b.add_tube(
            f"Barrow_MainRoot_{int(side)}", main_root,
            [0.145, 0.130, 0.115, 0.102, 0.094, 0.086, 0.076, 0.060, 0.034],
            "barrow_root", segs=8, oval_ratio=0.82,
        )
        # Secondary counter-twisting root anchoring rear stone into mossy ground
        sec_root = [
            Vector((side * 1.65,  0.52, 0.02)),
            Vector((side * 1.34,  0.42, 0.42)),
            Vector((side * 0.88, -0.26, 1.02)),
            Vector((side * 1.30, -0.28, 1.66)),
            Vector((side * 1.22,  0.26, 2.24)),
            Vector((side * 0.72, -0.26, 2.78)),
            Vector((side * 0.28, -0.24, 3.02)),
        ]
        b.add_tube(
            f"Barrow_SecRoot_{int(side)}", sec_root,
            [0.115, 0.100, 0.088, 0.078, 0.070, 0.056, 0.032],
            "barrow_root_hi", segs=7, oval_ratio=0.85,
        )
        # Hanging root tendril draping down into upper archway corners
        tendril = [
            Vector((side * 0.74, -0.18, 2.86)),
            Vector((side * 0.66, -0.22, 2.48)),
            Vector((side * 0.72, -0.16, 2.12)),
            Vector((side * 0.68, -0.20, 1.82)),
        ]
        b.add_tube(f"Barrow_Tendril_{int(side)}", tendril, [0.044, 0.032, 0.020, 0.008], "barrow_root", segs=6)
        # Moss clusters nested on arch shoulder & root crooks
        b.add_sphere(f"Barrow_ArchMoss_{int(side)}", Vector((side * 0.96, -0.20, 2.94)), (0.24, 0.18, 0.12), (0, side * 18, 0), "barrow_moss", subdiv=2)

    # Hanging iron ward-chains flanking the Moon-Seal keystone
    for side in (-1.0, 1.0):
        cpts = [
            Vector((side * 0.34, -0.24, 2.66)),
            Vector((side * 0.36, -0.26, 2.46)),
            Vector((side * 0.35, -0.25, 2.26)),
            Vector((side * 0.37, -0.24, 2.08)),
        ]
        b.add_chain(f"Barrow_SealChain_{int(side)}", cpts, 0.026, 0.008, "iron_chain")


# =====================================================================================================================
# Pipeline Runners (Skeletal + Static) & Strict Re-Import Verification
# =====================================================================================================================
def _make_outline_mat() -> bpy.types.Material:
    outline_mat = bpy.data.materials.get("M_AF_Outline") or bpy.data.materials.new("M_AF_Outline")
    outline_mat.use_nodes = True
    bsdf_out = outline_mat.node_tree.nodes.get("Principled BSDF")
    if bsdf_out:
        bsdf_out.inputs["Base Color"].default_value = (0.006, 0.003, 0.009, 1.0)
        bsdf_out.inputs["Roughness"].default_value = 1.0
    return outline_mat


def forge_skeletal_monster(
    asset_id: str,
    base_asset: str,
    skeleton_name: str,
    clip_library: str,
    outline_cls: str,
    regrade_fn,
    sculpt_fn,
    notes: str,
    base_manifest_entry: dict[str, Any],
    size: int,
    samples: int,
    device: str = "auto",
) -> dict[str, Any]:
    base_fbx = MONSTERS_DIR / f"{base_asset}.fbx"
    if not base_fbx.is_file():
        raise FileNotFoundError(f"Base monster FBX missing: {base_fbx}")

    pbr_ship.reset_scene()
    pbr_ship.configure_cycles_metal(samples=samples, device_pref=device)

    bpy.ops.import_scene.fbx(filepath=str(base_fbx), use_anim=False, automatic_bone_orientation=False)
    arm = next(o for o in bpy.context.scene.objects if o.type == "ARMATURE")
    body = next(o for o in bpy.context.scene.objects if o.type == "MESH")
    arm.name = "Armature"
    body.name = asset_id

    for bone in arm.data.bones:
        bone.use_deform = True

    regrade_fn(body)
    builder = SculptBuilder(arm, body)
    sculpt_fn(builder)
    builder.join_all()

    body.parent = arm
    has_arm_mod = any(m.type == "ARMATURE" for m in body.modifiers)
    if not has_arm_mod:
        amod = body.modifiers.new("Armature", "ARMATURE")
        amod.object = arm
    else:
        for m in body.modifiers:
            if m.type == "ARMATURE":
                m.object = arm

    _smart_uv_unwrap(body)

    mat_name = f"MI_AF_PBR_{asset_id}"
    src_mat = build_w4_pbr_source_material(mat_name, bump_scale=46.0, bump_strength=0.25)
    body.data.materials.clear()
    body.data.materials.append(src_mat)

    pbr_ship.bake_pbr_maps(body, asset_id, size=size)
    lod0_body_tris = pbr_ship._tri_count(body)

    lod1_obj = body.copy()
    lod1_obj.data = body.data.copy()
    lod1_obj.name = f"{asset_id}_LOD1"
    bpy.context.scene.collection.objects.link(lod1_obj)
    lod1_obj.parent = arm

    width_cm = float(kit_outline.WIDTH_CM[outline_cls])
    outline_px = float(kit_outline.SCREEN_PX_1080[outline_cls])
    outline_mat = _make_outline_mat()
    kit_outline.bake_hull(body, width_cm / 100.0, toon_material=src_mat, outline_material=outline_mat)
    lod0_total_tris = pbr_ship._tri_count(body)
    lod0_outline_tris = max(0, lod0_total_tris - lod0_body_tris)
    bounds_cm = pbr_ship._world_bounds_ue_cm(body)

    fbx_lod0 = MONSTERS_DIR / f"{asset_id}.fbx"
    bpy.ops.object.select_all(action="DESELECT")
    arm.select_set(True)
    body.select_set(True)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.export_scene.fbx(filepath=str(fbx_lod0), object_types={"ARMATURE", "MESH"}, bake_anim=False, **pbr_ship.FBX_SETTINGS)

    # LOD1 (~45% body decimation preserving vertex groups + outline hull)
    bpy.ops.object.select_all(action="DESELECT")
    lod1_obj.select_set(True)
    bpy.context.view_layer.objects.active = lod1_obj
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

    fbx_lod1 = MONSTERS_DIR / f"{asset_id}_LOD1.fbx"
    bpy.ops.object.select_all(action="DESELECT")
    arm.select_set(True)
    lod1_obj.select_set(True)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.export_scene.fbx(filepath=str(fbx_lod1), object_types={"ARMATURE", "MESH"}, bake_anim=False, **pbr_ship.FBX_SETTINGS)

    height_cm = round(max(10.0, bounds_cm["max"][2] - min(0.0, bounds_cm["min"][2])), 1)
    print(
        f"[forge_w4_chapter2] Shipped {asset_id}: LOD0={lod0_body_tris}+{lod0_outline_tris}h, "
        f"LOD1={lod1_body_tris}+{lod1_outline_tris}h, bones={len(arm.data.bones)}, heightCm={height_cm}",
        flush=True,
    )

    prefix = f"T_AF_PBR_{asset_id}"
    return {
        "anims": [],
        "baseRig": base_asset,
        "bones": len(arm.data.bones),
        "boundsCm": bounds_cm,
        "category": "Monsters",
        "clipLibrary": clip_library,
        "fbx": f"Monsters/{asset_id}.fbx",
        "gameIds": [],
        "heightCm": height_cm,
        "kind": "SkeletalMesh",
        "lods": [
            {
                "asset": f"{asset_id}_LOD1",
                "fbx": f"Monsters/{asset_id}_LOD1.fbx",
                "index": 1,
                "screenSize": 0.25,
                "triangles": {"outline": lod1_outline_tris, "toon": lod1_body_tris},
            }
        ],
        "materialSlots": [
            {"index": 0, "name": mat_name, "palette": "Monsters_Hangwood", "parent": "M_AF_StylizedPBR"},
            {
                "class": outline_cls,
                "index": 1,
                "name": "M_AF_Outline",
                "outlineMix": 0.4,
                "outlinePx1080": outline_px,
                "palette": "Monsters_Hangwood",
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
        "skeleton": skeleton_name,
        "sockets": base_manifest_entry.get("sockets", []),
        "triangles": {"outline": lod0_outline_tris, "toon": lod0_body_tris},
    }


def forge_root_barrow_gate(size: int, samples: int, device: str = "auto") -> dict[str, Any]:
    asset_id = "SM_Prop_RootBarrowGate"
    pbr_ship.reset_scene()
    pbr_ship.configure_cycles_metal(samples=samples, device_pref=device)

    builder = SculptBuilder(None, None)
    _sculpt_root_barrow_gate(builder)
    obj = builder.join_all(name=asset_id)

    # Strictly apply transforms & plant base cleanly at Z = 0.0m upright (+Z up!)
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    min_z = min((obj.matrix_world @ Vector(c)).z for c in obj.bound_box)
    if abs(min_z) > 1e-4:
        obj.location.z -= min_z
        bpy.ops.object.transform_apply(location=True, rotation=False, scale=False)

    # Decimate lightly if needed to stay in crisp 3A prop budget (~3600-5200 tris)
    cur_tris = pbr_ship._tri_count(obj)
    if cur_tris > 5200:
        mod = obj.modifiers.new("DecimateLOD0", "DECIMATE")
        mod.ratio = max(0.35, min(1.0, 4600.0 / float(cur_tris)))
        bpy.ops.object.modifier_apply(modifier=mod.name)

    _smart_uv_unwrap(obj)

    mat_name = f"MI_AF_PBR_{asset_id}"
    src_mat = build_w4_pbr_source_material(mat_name, bump_scale=28.0, bump_strength=0.30)
    obj.data.materials.clear()
    obj.data.materials.append(src_mat)

    pbr_ship.bake_pbr_maps(obj, asset_id, size=size)
    lod0_body_tris = pbr_ship._tri_count(obj)

    lod1_obj = obj.copy()
    lod1_obj.data = obj.data.copy()
    lod1_obj.name = f"{asset_id}_LOD1"
    bpy.context.scene.collection.objects.link(lod1_obj)

    outline_cls = "interactive"
    width_cm = float(kit_outline.WIDTH_CM[outline_cls])
    outline_px = float(kit_outline.SCREEN_PX_1080[outline_cls])
    outline_mat = _make_outline_mat()
    kit_outline.bake_hull(obj, width_cm / 100.0, toon_material=src_mat, outline_material=outline_mat)
    lod0_total_tris = pbr_ship._tri_count(obj)
    lod0_outline_tris = max(0, lod0_total_tris - lod0_body_tris)
    bounds_cm = pbr_ship._world_bounds_ue_cm(obj)

    sockets = [
        {"name": "fx_seal", "locCm": [0.0, 0.0, 272.0], "rotDeg": [0, 0, 0]},
        {"name": "fx_threshold", "locCm": [0.0, 0.0, 145.0], "rotDeg": [0, 0, 0]},
    ]
    export_objs = [obj]
    for sock in sockets:
        emp = bpy.data.objects.new(f"SOCKET_{sock['name']}", None)
        lx, ly, lz = sock["locCm"]
        emp.location = (lx / 100.0, -ly / 100.0, lz / 100.0)
        bpy.context.scene.collection.objects.link(emp)
        emp.parent = obj
        export_objs.append(emp)

    PROPS_DIR.mkdir(parents=True, exist_ok=True)
    fbx_lod0 = PROPS_DIR / f"{asset_id}.fbx"
    bpy.ops.object.select_all(action="DESELECT")
    for o in export_objs:
        o.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.export_scene.fbx(filepath=str(fbx_lod0), object_types={"MESH", "EMPTY"}, bake_anim=False, **pbr_ship.FBX_SETTINGS)

    # LOD1 (42% reduction + outline hull)
    bpy.ops.object.select_all(action="DESELECT")
    lod1_obj.select_set(True)
    bpy.context.view_layer.objects.active = lod1_obj
    dec1 = lod1_obj.modifiers.new("DecimateLOD1", "DECIMATE")
    dec1.ratio = 0.42
    bpy.ops.object.modifier_apply(modifier=dec1.name)
    lod1_body_tris = pbr_ship._tri_count(lod1_obj)
    kit_outline.bake_hull(lod1_obj, width_cm / 100.0, toon_material=src_mat, outline_material=outline_mat)
    lod1_outline_tris = max(0, pbr_ship._tri_count(lod1_obj) - lod1_body_tris)

    fbx_lod1 = PROPS_DIR / f"{asset_id}_LOD1.fbx"
    bpy.ops.object.select_all(action="DESELECT")
    lod1_obj.select_set(True)
    bpy.context.view_layer.objects.active = lod1_obj
    bpy.ops.export_scene.fbx(filepath=str(fbx_lod1), object_types={"MESH"}, bake_anim=False, **pbr_ship.FBX_SETTINGS)

    # Strict immediate re-import upright +Z check (Wave 3 #81 regression guard!)
    for label, fpath in (("LOD0", fbx_lod0), ("LOD1", fbx_lod1)):
        pbr_ship.reset_scene()
        bpy.ops.import_scene.fbx(filepath=str(fpath), use_anim=False)
        meshes = [o for o in bpy.context.scene.objects if o.type == "MESH"]
        assert meshes, f"{asset_id} {label} re-import has no mesh"
        pts = [m.matrix_world @ Vector(c) for m in meshes for c in m.bound_box]
        zs = [p.z for p in pts]
        ys = [p.y for p in pts]
        assert -0.12 <= min(zs) <= 0.12, f"{asset_id} {label} base Z not near 0: {min(zs):.3f}"
        assert 3.15 <= max(zs) <= 3.65, f"{asset_id} {label} height Z not ~3.4m: {max(zs):.3f}"
        assert (max(zs) - min(zs)) > (max(ys) - min(ys)) * 2.0, f"{asset_id} {label} not upright +Z!"
        if label == "LOD0":
            socks = {o.name: o.matrix_world.translation for o in bpy.context.scene.objects if o.type == "EMPTY"}
            assert "SOCKET_fx_seal" in socks, f"Missing SOCKET_fx_seal on {asset_id}"
            assert 2.50 <= socks["SOCKET_fx_seal"].z <= 2.95, f"SOCKET_fx_seal bad Z: {socks['SOCKET_fx_seal']}"

    print(
        f"[forge_w4_chapter2] Shipped {asset_id} (VERIFIED UPRIGHT +Z): LOD0={lod0_body_tris}+{lod0_outline_tris}h, "
        f"LOD1={lod1_body_tris}+{lod1_outline_tris}h, boundsCm Z=[{bounds_cm['min'][2]}, {bounds_cm['max'][2]}]",
        flush=True,
    )

    prefix = f"T_AF_PBR_{asset_id}"
    return {
        "boundsCm": bounds_cm,
        "category": "Props",
        "fbx": f"Props/{asset_id}.fbx",
        "gameIds": [],
        "kind": "StaticMesh",
        "lods": [
            {
                "fbx": f"Props/{asset_id}_LOD1.fbx",
                "index": 1,
                "screenSize": 0.15,
                "triangles": {"outline": lod1_outline_tris, "toon": lod1_body_tris},
            }
        ],
        "materialSlots": [
            {"index": 0, "name": mat_name, "palette": "Props_Hangwood", "parent": "M_AF_StylizedPBR"},
            {
                "class": outline_cls,
                "index": 1,
                "name": "M_AF_Outline",
                "outlinePx1080": outline_px,
                "palette": "Props_Hangwood",
                "parent": "M_AF_Outline",
                "widthCm": width_cm,
            },
        ],
        "notes": (
            "Wave 4 Root Barrow Gate, local offline Blender 5.3.1 Cycles native +Z-up sculpt & 2K PBR bake "
            "(gnarled ancient hemlock roots, megalithic archway, glowing silver Moon-Seal keystone, verified upright +Z)."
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
        "sockets": sockets,
        "triangles": {"outline": lod0_outline_tris, "toon": lod0_body_tris},
    }


def render_w4_preview(asset_id: str, entry: dict[str, Any], samples: int = 20) -> Path:
    """Renders 3-view studio turnaround preview (960x480) of a Wave 4 2K PBR asset."""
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

    is_quad = (entry.get("skeleton") == "SKEL_Quadruped")
    yaws = (-48.0, 28.0, 142.0) if is_quad else (-18.0, 36.0, 152.0)
    x_offs = (-1.12, 0.0, 1.12) if not is_quad else (-1.10, 0.0, 1.10)
    for x_off, yaw in zip(x_offs, yaws):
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
        span = max(hi.x - lo.x, hi.y - lo.y, hi.z - lo.z, 0.1)
        sc_fac = (1.02 if is_quad else 1.18) / span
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

    prev_mod._setup_camera((0.0, -4.15 if is_quad else -3.75, 0.88), (0.0, 0.0, 0.52), lens=46.0)
    out_path = PREVIEWS_DIR / asset_id / "preview.png"
    out_path.parent.mkdir(parents=True, exist_ok=True)
    bpy.context.scene.render.filepath = str(out_path)
    bpy.ops.render.render(write_still=True)
    print(f"[forge_w4_chapter2] Rendered {out_path.relative_to(ART_DIR)} ({out_path.stat().st_size // 1024} KB)", flush=True)
    return out_path


def parse_args() -> argparse.Namespace:
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--asset", action="append", default=[])
    ap.add_argument("--size", type=int, default=2048)
    ap.add_argument("--samples", type=int, default=8)
    ap.add_argument("--device", choices=("auto", "metal", "cpu"), default="auto")
    ap.add_argument("--render-previews", action="store_true")
    ap.add_argument("--preview-samples", type=int, default=18)
    ap.add_argument("--no-manifest", action="store_true")
    return ap.parse_args(argv)


def main() -> int:
    args = parse_args()
    targets = args.asset or list(W4_ASSETS)
    with open(MANIFEST_PATH, encoding="utf-8") as f:
        manifest = json.load(f)

    shipped: dict[str, Any] = {}
    for aid in targets:
        if aid == "SK_Mon_Volgan":
            entry = forge_skeletal_monster(
                asset_id="SK_Mon_Volgan",
                base_asset="SK_Mon_MoonHound",
                skeleton_name="SKEL_Quadruped",
                clip_library="SK_Mon_MoonHound",
                outline_cls="boss",
                regrade_fn=_regrade_volgan_base,
                sculpt_fn=_sculpt_volgan,
                notes=(
                    "Wave 4 Volgan Eclipse Dire-Wolf Boss, local offline Blender 5.3.1 Cycles sculpt & 2K PBR bake "
                    "skinned onto exact SK_Mon_MoonHound SKEL_Quadruped armature (36 bones) sharing SK_Mon_MoonHound clip library."
                ),
                base_manifest_entry=manifest["assets"]["SK_Mon_MoonHound"],
                size=args.size,
                samples=args.samples,
                device=args.device,
            )
        elif aid == "SK_Mon_Cantor":
            entry = forge_skeletal_monster(
                asset_id="SK_Mon_Cantor",
                base_asset="SK_Mon_RisenFootman",
                skeleton_name="SKEL_Human",
                clip_library="SK_Mon_Corpseherd",
                outline_cls="boss",
                regrade_fn=_regrade_cantor_base,
                sculpt_fn=_sculpt_cantor,
                notes=(
                    "Wave 4 Cantor of the Hanged mini-boss, local offline Blender 5.3.1 Cycles sculpt & 2K PBR bake "
                    "skinned onto exact SKEL_Human armature (43 bones), hooded choir-warden with brass censer-lamp & rope stole."
                ),
                base_manifest_entry=manifest["assets"]["SK_Mon_RisenFootman"],
                size=args.size,
                samples=args.samples,
                device=args.device,
            )
        elif aid == "SK_Mon_HangedOne":
            entry = forge_skeletal_monster(
                asset_id="SK_Mon_HangedOne",
                base_asset="SK_Mon_RisenFootman",
                skeleton_name="SKEL_Human",
                clip_library="SK_Mon_RisenFootman",
                outline_cls="monster",
                regrade_fn=_regrade_hanged_base,
                sculpt_fn=_sculpt_hanged_one,
                notes=(
                    "Wave 4 The Hanged ambush monster, local offline Blender 5.3.1 Cycles sculpt & 2K PBR bake "
                    "skinned onto exact SKEL_Human armature (43 bones), frayed hemp noose-scarf, elongated claws & pale moonlit visage."
                ),
                base_manifest_entry=manifest["assets"]["SK_Mon_RisenFootman"],
                size=args.size,
                samples=args.samples,
                device=args.device,
            )
        elif aid == "SM_Prop_RootBarrowGate":
            entry = forge_root_barrow_gate(size=args.size, samples=args.samples, device=args.device)
        else:
            raise SystemExit(f"Unknown Wave 4 asset: {aid}")

        shipped[aid] = entry
        if args.render_previews:
            render_w4_preview(aid, entry, samples=args.preview_samples)

    if not args.no_manifest:
        with open(MANIFEST_PATH, encoding="utf-8") as f:
            latest = json.load(f)
        latest.setdefault("assets", {}).update(shipped)
        tmp = MANIFEST_PATH.with_suffix(".json.tmp")
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(latest, f, indent=1, sort_keys=True, ensure_ascii=True)
            f.write("\n")
        os.replace(tmp, MANIFEST_PATH)
        print(f"[forge_w4_chapter2] Updated manifest.json with {len(shipped)} Wave 4 2K PBR assets", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
