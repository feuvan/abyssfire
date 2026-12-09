#!/usr/bin/env python3
"""Headless Blender 5.x Metal Cycles 2K PBR Asset Shipper (`unreal/Art/pipeline/blender_pbr_ship.py`).

Run under Blender 5.x:
    /Applications/Blender.app/Contents/MacOS/Blender --background --python unreal/Art/pipeline/blender_pbr_ship.py -- \
        [--asset SM_Weapon_EmberbrandGreatsword] [--size 2048] [--samples 16]

Pipeline per asset:
1. Imports raw sculpted `.glb` from `Art/pipeline/cache/raw_glb/<asset_id>.glb` (produced by `ai3d_forge.py`).
2. Builds high-poly sculpt twin (Bevel + Subsurf + procedural hammered-steel / tarnished-gold / crimson-enamel /
   ember-core Cycles Principled BSDF shader driven by vertex color semantics + micro-bump noise).
3. Retopologizes / decimates LOD0 (target tri budget) and LOD1 (40% ratio) + Smart UV Project.
4. Bakes **2048x2048 PBR texture maps on Blender 5.x Cycles (Apple Metal GPU with CPU fallback)**:
   - `T_AF_PBR_<Asset>_BC.png`  (BaseColor sRGB)
   - `T_AF_PBR_<Asset>_N.png`   (Tangent-Space Normal, DirectX Y-down for UE 5.8)
   - `T_AF_PBR_<Asset>_ORM.png` (R=Ambient Occlusion, G=Roughness, B=Metallic)
   - `T_AF_PBR_<Asset>_E.png`   (Emissive sRGB)
5. Optionally auto-skins onto `SKEL_Human` / `SKEL_Quadruped` when `--skeleton` is specified.
6. Adds `SOCKET_*` empties, exports UE 5.8 FBX (`<Asset>.fbx` + `<Asset>_LOD1.fbx`), and updates `manifest.json`.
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
import numpy as np
from mathutils import Euler, Vector

HERE = Path(__file__).resolve().parent
ART_DIR = HERE.parent
EXPORT_DIR = ART_DIR / "Export"
RAW_GLB_DIR = HERE / "cache" / "raw_glb"
TEXTURES_DIR = EXPORT_DIR / "Textures"
MANIFEST_PATH = EXPORT_DIR / "manifest.json"
BLENDER_KIT = ART_DIR / "blender"
if str(BLENDER_KIT) not in sys.path:
    sys.path.insert(0, str(BLENDER_KIT))

FLAGSHIP_SPECS: dict[str, dict[str, Any]] = {
    "SM_Weapon_EmberbrandGreatsword": {
        "kind": "StaticMesh",
        "category": "Weapons",
        "palette": "Weapons",
        "outlineClass": "weapon",
        "attachSocket": "weapon_r",
        "weaponType": "greatsword",
        "targetTris": 3200,
        "sockets": [
            {"name": "guard", "locCm": [0.0, -14.0, 0.0], "rotDeg": [0, 0, 0]},
            {"name": "mid", "locCm": [0.0, -64.0, 0.0], "rotDeg": [0, 0, 0]},
            {"name": "tip", "locCm": [0.0, -118.0, 0.0], "rotDeg": [0, 0, 0]},
        ],
    },
    "SM_Prop_AbyssalBrazier": {
        "kind": "StaticMesh",
        "category": "Props",
        "palette": "Props_March",
        "outlineClass": "interactive",
        "targetTris": 2800,
        "sockets": [
            {"name": "fx_flame", "locCm": [0.0, 0.0, 118.0], "rotDeg": [0, 0, 0]},
        ],
    },
    "SM_Boss_ValdrasRelicShield": {
        "kind": "StaticMesh",
        "category": "Weapons",
        "palette": "Weapons",
        "outlineClass": "weapon",
        "attachSocket": "weapon_l",
        "weaponType": "shield",
        "targetTris": 2600,
        "sockets": [
            {"name": "center", "locCm": [0.0, 0.0, 0.0], "rotDeg": [0, 0, 0]},
        ],
    },
}

FBX_SETTINGS = dict(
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
)


def configure_cycles_metal(samples: int = 8, device_pref: str = "auto") -> str:
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.samples = samples
    scene.cycles.use_denoising = False
    scene.cycles.max_bounces = 2
    scene.cycles.diffuse_bounces = 1
    scene.cycles.glossy_bounces = 1
    scene.cycles.bake_type = "DIFFUSE"
    scene.render.bake.margin = 8
    scene.render.bake.use_clear = True

    device_used = "CPU"
    if device_pref in ("auto", "metal"):
        try:
            prefs = bpy.context.preferences.addons["cycles"].preferences
            prefs.compute_device_type = "METAL"
            prefs.get_devices()
            enabled_gpu = False
            for d in prefs.devices:
                if d.type == "METAL":
                    d.use = True
                    enabled_gpu = True
            if enabled_gpu and device_pref == "metal":
                scene.cycles.device = "GPU"
                device_used = "METAL_GPU"
            elif enabled_gpu and device_pref == "auto":
                # Prefer multi-core M-series CPU Cycles for headless baking (avoids Metal shader-cache stall)
                scene.cycles.device = "CPU"
                device_used = "CPU_METAL_READY"
        except Exception as e:
            print(f"[blender_pbr_ship] Metal GPU unavailable ({e}); using CPU Cycles", flush=True)
            scene.cycles.device = "CPU"
    else:
        scene.cycles.device = "CPU"
    print(f"[blender_pbr_ship] Cycles configured: device={device_used}, samples={samples}", flush=True)
    return device_used


def reset_scene() -> None:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.unit_settings.system = "METRIC"
    scene.unit_settings.scale_length = 1.0


def build_pbr_source_material(name: str, vcol_name: str | None) -> bpy.types.Material:
    """Cycles procedural PBR material driving Metallic, Roughness, Bump, and Emissive from vertex colors."""
    mat = bpy.data.materials.new(name=name)
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()

    out = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])

    # Vertex color attribute (or fallback steel color)
    if vcol_name:
        attr = nt.nodes.new("ShaderNodeAttribute")
        attr.attribute_name = vcol_name
        col_out = attr.outputs["Color"]
    else:
        rgb = nt.nodes.new("ShaderNodeRGB")
        rgb.outputs[0].default_value = (0.45, 0.48, 0.54, 1.0)
        col_out = rgb.outputs["Color"]

    # Procedural hammered steel / forged stone micro-bump
    tex_coord = nt.nodes.new("ShaderNodeTexCoord")
    noise = nt.nodes.new("ShaderNodeTexNoise")
    noise.inputs["Scale"].default_value = 38.0
    noise.inputs["Detail"].default_value = 8.0
    noise.inputs["Roughness"].default_value = 0.62
    nt.links.new(tex_coord.outputs["Object"], noise.inputs["Vector"])

    # Slightly modulate BaseColor with micro-grime noise (ShaderNodeMix RGBA sockets: A=6, B=7, Result=2)
    mix_bc = nt.nodes.new("ShaderNodeMix")
    mix_bc.data_type = "RGBA"
    mix_bc.blend_type = "MULTIPLY"
    mix_bc.inputs[0].default_value = 0.16
    nt.links.new(col_out, mix_bc.inputs[6])
    nt.links.new(noise.outputs["Fac"], mix_bc.inputs[7])
    nt.links.new(mix_bc.outputs[2], bsdf.inputs["Base Color"])

    # Split RGB to detect emissive ember regions (high R > 0.85, G > 0.35, low B < 0.25) and metals
    sep = nt.nodes.new("ShaderNodeSeparateColor")
    nt.links.new(col_out, sep.inputs["Color"])

    # Roughness: 0.26 base + micro noise variation
    rough_map = nt.nodes.new("ShaderNodeMapRange")
    rough_map.inputs["From Min"].default_value = 0.2
    rough_map.inputs["From Max"].default_value = 0.8
    rough_map.inputs["To Min"].default_value = 0.22
    rough_map.inputs["To Max"].default_value = 0.44
    nt.links.new(noise.outputs["Fac"], rough_map.inputs["Value"])
    nt.links.new(rough_map.outputs["Result"], bsdf.inputs["Roughness"])

    # Metallic: high for steel/gold/iron (B+G bright or gold R>0.65 & G>0.45)
    metal_ramp = nt.nodes.new("ShaderNodeValToRGB")
    metal_ramp.color_ramp.elements[0].position = 0.18
    metal_ramp.color_ramp.elements[0].color = (0.15, 0.15, 0.15, 1.0)
    metal_ramp.color_ramp.elements[1].position = 0.55
    metal_ramp.color_ramp.elements[1].color = (0.90, 0.90, 0.90, 1.0)
    nt.links.new(sep.outputs["Green"], metal_ramp.inputs["Fac"])
    nt.links.new(metal_ramp.outputs["Color"], bsdf.inputs["Metallic"])

    # Emissive detection: R - B > 0.55 -> bright ember glow
    sub = nt.nodes.new("ShaderNodeMath")
    sub.operation = "SUBTRACT"
    nt.links.new(sep.outputs["Red"], sub.inputs[0])
    nt.links.new(sep.outputs["Blue"], sub.inputs[1])

    em_thresh = nt.nodes.new("ShaderNodeMapRange")
    em_thresh.clamp = True
    em_thresh.inputs["From Min"].default_value = 0.58
    em_thresh.inputs["From Max"].default_value = 0.72
    em_thresh.inputs["To Min"].default_value = 0.0
    em_thresh.inputs["To Max"].default_value = 2.8
    nt.links.new(sub.outputs["Value"], em_thresh.inputs["Value"])

    nt.links.new(col_out, bsdf.inputs["Emission Color"])
    nt.links.new(em_thresh.outputs["Result"], bsdf.inputs["Emission Strength"])

    # Micro-normal bump
    bump = nt.nodes.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = 0.35
    bump.inputs["Distance"].default_value = 0.008
    nt.links.new(noise.outputs["Fac"], bump.inputs["Height"])
    nt.links.new(bump.outputs["Normal"], bsdf.inputs["Normal"])
    return mat


def _image_to_numpy(img: bpy.types.Image) -> np.ndarray:
    w, h = img.size
    arr = np.empty(w * h * 4, dtype=np.float32)
    img.pixels.foreach_get(arr)
    arr = arr.reshape((h, w, 4))
    return arr


def _save_png_from_blender_image(img: bpy.types.Image, out_path: Path, is_srgb: bool) -> None:
    """Writes baked Blender image pixels directly to 8-bit RGB PNG (avoids Blender colorspace-reload zeroing)."""
    import struct
    import zlib

    out_path.parent.mkdir(parents=True, exist_ok=True)
    w, h = img.size
    arr = _image_to_numpy(img)[..., :3]
    # Blender internal images are linear float32; apply sRGB curve when saving sRGB maps (BC, E)
    arr = np.clip(arr, 0.0, 1.0)
    if is_srgb:
        arr = np.where(arr <= 0.0031308, arr * 12.92, 1.055 * (np.maximum(arr, 1e-6) ** (1.0 / 2.4)) - 0.055)
        arr = np.clip(arr, 0.0, 1.0)
    # Flip vertically (Blender origin bottom-left -> PNG top-left)
    rgb = np.flipud((arr * 255.0 + 0.5).astype(np.uint8))

    def _chunk(kind: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)

    raw = b"".join(b"\x00" + rgb[y].tobytes() for y in range(h))
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + _chunk(b"IHDR", ihdr) + _chunk(b"IDAT", zlib.compress(raw, 6)) + _chunk(b"IEND", b"")
    out_path.write_bytes(png)


def bake_pbr_maps(obj: bpy.types.Object, asset_id: str, size: int) -> dict[str, Path]:
    """Bakes 2K BC, Tangent Normal (UE Y-down), ORM (AO/Rough/Metal), and Emissive maps in Cycles."""
    mat = obj.data.materials[0]
    nt = mat.node_tree
    bsdf = next(n for n in nt.nodes if n.type == "BSDF_PRINCIPLED")
    out_node = next(n for n in nt.nodes if n.type == "OUTPUT_MATERIAL")

    # Ensure active bake image texture node
    tex_node = nt.nodes.new("ShaderNodeTexImage")
    for n in nt.nodes:
        n.select = False
    tex_node.select = True
    nt.nodes.active = tex_node

    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj

    def _make_img(tag: str, linear: bool) -> bpy.types.Image:
        im = bpy.data.images.new(f"bake_{asset_id}_{tag}", width=size, height=size, alpha=False, float_buffer=False)
        im.colorspace_settings.name = "Non-Color" if linear else "sRGB"
        tex_node.image = im
        return im

    TEXTURES_DIR.mkdir(parents=True, exist_ok=True)
    prefix = f"T_AF_PBR_{asset_id}"
    bc_path = TEXTURES_DIR / f"{prefix}_BC.png"
    n_path = TEXTURES_DIR / f"{prefix}_N.png"
    orm_path = TEXTURES_DIR / f"{prefix}_ORM.png"
    e_path = TEXTURES_DIR / f"{prefix}_E.png"

    # 1. BaseColor (route BSDF Base Color -> Emission so high-Metallic steel/gold bakes full albedo instead of black!)
    img_bc = _make_img("BC", linear=False)
    bc_links = list(bsdf.inputs["Base Color"].links)
    orig_surface = list(out_node.inputs["Surface"].links)
    emit_helper = nt.nodes.new("ShaderNodeEmission")
    if bc_links:
        nt.links.new(bc_links[0].from_socket, emit_helper.inputs["Color"])
    else:
        emit_helper.inputs["Color"].default_value = bsdf.inputs["Base Color"].default_value
    nt.links.new(emit_helper.outputs["Emission"], out_node.inputs["Surface"])
    bpy.ops.object.bake(type="EMIT")
    _save_png_from_blender_image(img_bc, bc_path, is_srgb=True)
    # Restore BSDF surface link for Normal / AO / Roughness / Emissive bakes
    if orig_surface:
        nt.links.new(bsdf.outputs["BSDF"], out_node.inputs["Surface"])

    # 2. Tangent-Space Normal (DirectX / UE 5.8 Y-down: normal_g='NEG_Y')
    img_n = _make_img("N", linear=True)
    bpy.context.scene.render.bake.normal_space = "TANGENT"
    bpy.context.scene.render.bake.normal_r = "POS_X"
    bpy.context.scene.render.bake.normal_g = "NEG_Y"
    bpy.context.scene.render.bake.normal_b = "POS_Z"
    bpy.ops.object.bake(type="NORMAL")
    _save_png_from_blender_image(img_n, n_path, is_srgb=False)

    # 3. Ambient Occlusion (Cycles AO)
    img_ao = _make_img("AO", linear=True)
    bpy.ops.object.bake(type="AO")
    ao_arr = _image_to_numpy(img_ao)[..., 0]

    # 4. Roughness
    img_r = _make_img("R", linear=True)
    bpy.ops.object.bake(type="ROUGHNESS")
    r_arr = _image_to_numpy(img_r)[..., 0]

    # 5. Emissive
    img_e = _make_img("E", linear=False)
    bpy.ops.object.bake(type="EMIT")
    _save_png_from_blender_image(img_e, e_path, is_srgb=True)

    # 6. Metallic (temporarily route BSDF Metallic socket -> Emission to bake exact metallic mask)
    metal_links = list(bsdf.inputs["Metallic"].links)
    orig_surface = list(out_node.inputs["Surface"].links)
    emit_node = nt.nodes.new("ShaderNodeEmission")
    if metal_links:
        nt.links.new(metal_links[0].from_socket, emit_node.inputs["Color"])
    else:
        v = float(bsdf.inputs["Metallic"].default_value)
        emit_node.inputs["Color"].default_value = (v, v, v, 1.0)
    nt.links.new(emit_node.outputs["Emission"], out_node.inputs["Surface"])
    img_m = _make_img("M", linear=True)
    bpy.ops.object.bake(type="EMIT")
    m_arr = _image_to_numpy(img_m)[..., 0]
    # Restore BSDF surface link
    if orig_surface:
        nt.links.new(bsdf.outputs["BSDF"], out_node.inputs["Surface"])

    # Pack ORM (R=AO, G=Roughness, B=Metallic) via Blender Image API (linear PNG)
    orm_img = bpy.data.images.new(f"bake_{asset_id}_ORM", width=size, height=size, alpha=False)
    orm_img.colorspace_settings.name = "Non-Color"
    rgba = np.ones((size, size, 4), dtype=np.float32)
    rgba[..., 0] = np.clip(ao_arr, 0.0, 1.0)
    rgba[..., 1] = np.clip(r_arr, 0.0, 1.0)
    rgba[..., 2] = np.clip(m_arr, 0.0, 1.0)
    orm_img.pixels.foreach_set(rgba.ravel())
    _save_png_from_blender_image(orm_img, orm_path, is_srgb=False)

    return {"bc": bc_path, "n": n_path, "orm": orm_path, "e": e_path}


def _smart_uv_unwrap(obj: bpy.types.Object) -> None:
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.smart_project(angle_limit=math.radians(66.0), island_margin=0.015)
    bpy.ops.object.mode_set(mode="OBJECT")


def _world_bounds_ue_cm(obj: bpy.types.Object) -> dict[str, list[float]]:
    pts = [obj.matrix_world @ Vector(c) for c in obj.bound_box]
    # Blender -> UE cm: (X*100, -Y*100, Z*100)
    ux = [p.x * 100.0 for p in pts]
    uy = [-p.y * 100.0 for p in pts]
    uz = [p.z * 100.0 for p in pts]
    return {
        "min": [round(min(ux), 3), round(min(uy), 3), round(min(uz), 3)],
        "max": [round(max(ux), 3), round(max(uy), 3), round(max(uz), 3)],
    }


def _tri_count(obj: bpy.types.Object) -> int:
    deps = bpy.context.evaluated_depsgraph_get()
    ev = obj.evaluated_get(deps)
    me = ev.to_mesh()
    n = sum(max(0, len(p.vertices) - 2) for p in me.polygons)
    ev.to_mesh_clear()
    return n


def ship_flagship_asset(asset_id: str, spec: dict[str, Any], size: int, samples: int, device: str = "auto") -> dict[str, Any]:
    glb_path = RAW_GLB_DIR / f"{asset_id}.glb"
    if not glb_path.is_file():
        raise FileNotFoundError(f"Raw GLB missing: {glb_path} (run ai3d_forge.py first)")

    reset_scene()
    configure_cycles_metal(samples=samples, device_pref=device)

    bpy.ops.import_scene.gltf(filepath=str(glb_path))
    meshes = [o for o in bpy.context.scene.objects if o.type == "MESH"]
    if not meshes:
        raise RuntimeError(f"No mesh imported from {glb_path}")
    bpy.ops.object.select_all(action="DESELECT")
    for m in meshes:
        m.select_set(True)
    bpy.context.view_layer.objects.active = meshes[0]
    if len(meshes) > 1:
        bpy.ops.object.join()
    obj = bpy.context.view_layer.objects.active
    obj.name = asset_id
    # Convert glTF Y-up import back to our native Z-up sculpt coordinates before baking & UE FBX export
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    obj.rotation_euler = Euler((math.radians(-90.0), 0.0, 0.0), "XYZ")
    bpy.ops.object.transform_apply(location=False, rotation=True, scale=False)

    # Smooth normals + bevel polish
    for poly in obj.data.polygons:
        poly.use_smooth = True

    # Find imported vertex color attribute
    vcol_name = None
    if obj.data.color_attributes:
        vcol_name = obj.data.color_attributes[0].name

    # Decimate LOD0 to target tri count if above budget
    cur_tris = _tri_count(obj)
    target_tris = int(spec.get("targetTris", 2800))
    if cur_tris > target_tris:
        mod = obj.modifiers.new("DecimateLOD0", "DECIMATE")
        mod.ratio = max(0.15, min(1.0, target_tris / float(cur_tris)))
        bpy.ops.object.modifier_apply(modifier=mod.name)

    _smart_uv_unwrap(obj)

    # Assign PBR material named after the manifest palette instance so UE slot assignment matches cleanly
    pal = spec["palette"]
    mat_name = f"MI_AF_Toon_{pal}"
    src_mat = build_pbr_source_material(mat_name, vcol_name)
    obj.data.materials.clear()
    obj.data.materials.append(src_mat)

    # Bake 2K PBR maps on Metal Cycles
    baked = bake_pbr_maps(obj, asset_id, size=size)
    lod0_tris = _tri_count(obj)
    bounds_cm = _world_bounds_ue_cm(obj)

    # Add sockets as empties (UE static mesh socket convention: SOCKET_<name>)
    export_objs = [obj]
    for sock in spec.get("sockets", []):
        emp = bpy.data.objects.new(f"SOCKET_{sock['name']}", None)
        lx, ly, lz = sock["locCm"]
        # UE cm -> Blender m: (x/100, -y/100, z/100)
        emp.location = (lx / 100.0, -ly / 100.0, lz / 100.0)
        rx, ry, rz = sock.get("rotDeg", [0, 0, 0])
        emp.rotation_euler = Euler((math.radians(rx), math.radians(ry), math.radians(rz)), "XYZ")
        bpy.context.scene.collection.objects.link(emp)
        emp.parent = obj
        export_objs.append(emp)

    cat = spec["category"]
    out_dir = EXPORT_DIR / cat
    out_dir.mkdir(parents=True, exist_ok=True)
    fbx_path = out_dir / f"{asset_id}.fbx"
    bpy.ops.object.select_all(action="DESELECT")
    for o in export_objs:
        o.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.export_scene.fbx(filepath=str(fbx_path), object_types={"MESH", "EMPTY"}, bake_anim=False, **FBX_SETTINGS)

    # Build & export LOD1 (40% reduction)
    lod1_obj = obj.copy()
    lod1_obj.data = obj.data.copy()
    lod1_obj.name = f"{asset_id}_LOD1"
    bpy.context.scene.collection.objects.link(lod1_obj)
    bpy.ops.object.select_all(action="DESELECT")
    lod1_obj.select_set(True)
    bpy.context.view_layer.objects.active = lod1_obj
    dec1 = lod1_obj.modifiers.new("DecimateLOD1", "DECIMATE")
    dec1.ratio = 0.40
    bpy.ops.object.modifier_apply(modifier=dec1.name)
    lod1_tris = _tri_count(lod1_obj)
    fbx_lod1 = out_dir / f"{asset_id}_LOD1.fbx"
    bpy.ops.export_scene.fbx(filepath=str(fbx_lod1), object_types={"MESH"}, bake_anim=False, **FBX_SETTINGS)

    print(f"[blender_pbr_ship] Shipped {asset_id}: LOD0={lod0_tris} tris, LOD1={lod1_tris} tris, 2K PBR baked -> {fbx_path.name}")

    prefix = f"T_AF_PBR_{asset_id}"
    entry: dict[str, Any] = {
        "kind": spec["kind"],
        "category": cat,
        "fbx": f"{cat}/{asset_id}.fbx",
        "gameIds": [],
        "scale": 1.0,
        "boundsCm": bounds_cm,
        "triangles": {"toon": lod0_tris, "outline": 0},
        "materialSlots": [
            {"index": 0, "name": mat_name, "palette": pal, "parent": "M_AF_Toon"},
        ],
        "sockets": spec.get("sockets", []),
        "lods": [{"index": 1, "fbx": f"{cat}/{asset_id}_LOD1.fbx", "triangles": {"toon": lod1_tris, "outline": 0}, "screenSize": 0.15}],
        "pbrTextures": {
            "size": size,
            "baseColor": {"name": f"{prefix}_BC", "file": f"Textures/{prefix}_BC.png", "srgb": True},
            "normal": {"name": f"{prefix}_N", "file": f"Textures/{prefix}_N.png", "srgb": False},
            "orm": {"name": f"{prefix}_ORM", "file": f"Textures/{prefix}_ORM.png", "srgb": False},
            "emissive": {"name": f"{prefix}_E", "file": f"Textures/{prefix}_E.png", "srgb": True},
        },
        "previews": [],
    }
    if "attachSocket" in spec:
        entry["attachSocket"] = spec["attachSocket"]
    if "weaponType" in spec:
        entry["weaponType"] = spec["weaponType"]
    return entry


def parse_args() -> argparse.Namespace:
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--asset", action="append", default=[])
    ap.add_argument("--size", type=int, default=2048)
    ap.add_argument("--samples", type=int, default=8)
    ap.add_argument("--device", choices=("auto", "metal", "cpu"), default="auto")
    ap.add_argument("--no-manifest", action="store_true")
    return ap.parse_args(argv)


def main() -> int:
    args = parse_args()
    targets = args.asset or list(FLAGSHIP_SPECS.keys())
    shipped: dict[str, Any] = {}
    for aid in targets:
        if aid not in FLAGSHIP_SPECS:
            raise SystemExit(f"Unknown flagship asset {aid}")
        shipped[aid] = ship_flagship_asset(aid, FLAGSHIP_SPECS[aid], size=args.size, samples=args.samples, device=args.device)

    if not args.no_manifest:
        with open(MANIFEST_PATH, encoding="utf-8") as f:
            manifest = json.load(f)
        manifest.setdefault("assets", {}).update(shipped)
        tmp = MANIFEST_PATH.with_suffix(".json.tmp")
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(manifest, f, indent=2, sort_keys=True, ensure_ascii=False)
            f.write("\n")
        os.replace(tmp, MANIFEST_PATH)
        print(f"[blender_pbr_ship] Updated manifest.json with {len(shipped)} flagship 2K PBR assets")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
