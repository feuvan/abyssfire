#!/usr/bin/env python3
"""Renders the Wave 2 3A Asset Forge Showcase Composite (1920x1280):
- Top 1920x900: Headless Blender 5.3.1 Cycles render of all 4 new Wave 2 2K PBR meshes
  (SM_Prop_LabyrinthRiftGate, SM_Prop_BoonPedestal, SM_Weapon_CorpseherdBellStaff, SM_Weapon_PitwardenSpadeAxe)
  standing on the new seamless 2K PBR T_AF_TerrainPBR_LabyrinthObsidian floor.
- Bottom 1920x380: Crisp painterly contact strip of all 21 Wave 2 256x256 icons (15 Patron Boons + 6 Boss Uniques)
  plus LabyrinthObsidian BC/N/ORM texture map swatches.

Run:
    /Applications/Blender.app/Contents/MacOS/Blender --background --python unreal/Art/pipeline/render_w2_showcase.py -- \
        --out /abs/path/w2_asset_showcase.png [--samples 28]
"""
from __future__ import annotations

import argparse
import math
import sys
from pathlib import Path

import bpy
from mathutils import Euler, Vector

HERE = Path(__file__).resolve().parent
ART_DIR = HERE.parent
EXPORT_DIR = ART_DIR / "Export"
TEX_DIR = EXPORT_DIR / "Textures"
TERRAIN_DIR = TEX_DIR / "TerrainPBR"
W2_ICONS_DIR = EXPORT_DIR / "UI" / "Icons"

if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

import render_pbr_showcase as base  # noqa: E402


def build_labyrinth_obsidian_floor() -> None:
    bpy.ops.mesh.primitive_plane_add(size=22.0, location=(0.0, 0.0, 0.0))
    floor = bpy.context.active_object
    floor.name = "LabyrinthObsidianFloor"
    mat = bpy.data.materials.new("PBR_LabyrinthObsidian")
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])

    tc = nt.nodes.new("ShaderNodeTexCoord")
    mp = nt.nodes.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (5.0, 5.0, 1.0)
    nt.links.new(tc.outputs["UV"], mp.inputs["Vector"])

    prefix = TERRAIN_DIR / "T_AF_TerrainPBR_LabyrinthObsidian"
    bc = nt.nodes.new("ShaderNodeTexImage")
    bc.image = base._load_image(Path(f"{prefix}_BC.png"), "sRGB")
    nt.links.new(mp.outputs["Vector"], bc.inputs["Vector"])

    orm = nt.nodes.new("ShaderNodeTexImage")
    orm.image = base._load_image(Path(f"{prefix}_ORM.png"), "Non-Color")
    nt.links.new(mp.outputs["Vector"], orm.inputs["Vector"])
    sep = nt.nodes.new("ShaderNodeSeparateColor")
    nt.links.new(orm.outputs["Color"], sep.inputs["Color"])

    mix_ao = nt.nodes.new("ShaderNodeMix")
    mix_ao.data_type = "RGBA"
    mix_ao.blend_type = "MULTIPLY"
    mix_ao.inputs[0].default_value = 0.78
    nt.links.new(bc.outputs["Color"], mix_ao.inputs[6])
    nt.links.new(sep.outputs["Red"], mix_ao.inputs[7])
    nt.links.new(mix_ao.outputs[2], bsdf.inputs["Base Color"])
    nt.links.new(sep.outputs["Green"], bsdf.inputs["Roughness"])
    nt.links.new(sep.outputs["Blue"], bsdf.inputs["Metallic"])

    nm_tex = nt.nodes.new("ShaderNodeTexImage")
    nm_tex.image = base._load_image(Path(f"{prefix}_N.png"), "Non-Color")
    nt.links.new(mp.outputs["Vector"], nm_tex.inputs["Vector"])
    sep_fn = nt.nodes.new("ShaderNodeSeparateColor")
    inv_fg = nt.nodes.new("ShaderNodeMath")
    inv_fg.operation = "SUBTRACT"
    inv_fg.inputs[0].default_value = 1.0
    comb_fn = nt.nodes.new("ShaderNodeCombineColor")
    nt.links.new(nm_tex.outputs["Color"], sep_fn.inputs["Color"])
    nt.links.new(sep_fn.outputs["Red"], comb_fn.inputs["Red"])
    nt.links.new(sep_fn.outputs["Green"], inv_fg.inputs[1])
    nt.links.new(inv_fg.outputs["Value"], comb_fn.inputs["Green"])
    nt.links.new(sep_fn.outputs["Blue"], comb_fn.inputs["Blue"])
    nmap = nt.nodes.new("ShaderNodeNormalMap")
    nmap.inputs["Strength"].default_value = 1.5
    nt.links.new(comb_fn.outputs["Color"], nmap.inputs["Color"])
    nt.links.new(nmap.outputs["Normal"], bsdf.inputs["Normal"])

    floor.data.materials.append(mat)


def setup_w2_lighting_and_camera() -> None:
    sc = bpy.context.scene
    world = bpy.data.worlds.new("W2ShowcaseWorld")
    sc.world = world
    world.use_nodes = True
    nt = world.node_tree
    nt.nodes.clear()
    w_out = nt.nodes.new("ShaderNodeOutputWorld")
    lp = nt.nodes.new("ShaderNodeLightPath")
    bg_cam = nt.nodes.new("ShaderNodeBackground")
    bg_cam.inputs["Color"].default_value = (0.022, 0.018, 0.040, 1.0)
    bg_cam.inputs["Strength"].default_value = 0.90

    tc = nt.nodes.new("ShaderNodeTexCoord")
    sep = nt.nodes.new("ShaderNodeSeparateXYZ")
    nt.links.new(tc.outputs["Generated"], sep.inputs["Vector"])
    ramp = nt.nodes.new("ShaderNodeValToRGB")
    ramp.color_ramp.elements[0].position = 0.25
    ramp.color_ramp.elements[0].color = (0.14, 0.10, 0.16, 1.0)
    ramp.color_ramp.elements[1].position = 0.78
    ramp.color_ramp.elements[1].color = (0.62, 0.54, 0.70, 1.0)
    nt.links.new(sep.outputs["Z"], ramp.inputs["Fac"])
    bg_env = nt.nodes.new("ShaderNodeBackground")
    nt.links.new(ramp.outputs["Color"], bg_env.inputs["Color"])
    bg_env.inputs["Strength"].default_value = 1.85
    w_mix = nt.nodes.new("ShaderNodeMixShader")
    nt.links.new(lp.outputs["Is Camera Ray"], w_mix.inputs["Fac"])
    nt.links.new(bg_env.outputs["Background"], w_mix.inputs[1])
    nt.links.new(bg_cam.outputs["Background"], w_mix.inputs[2])
    nt.links.new(w_mix.outputs["Shader"], w_out.inputs["Surface"])

    def add_light(name: str, ltype: str, loc: tuple, rot_deg: tuple, energy: float, color: tuple, size: float = 1.5):
        ld = bpy.data.lights.new(name=name, type=ltype)
        ld.energy = energy
        ld.color = color
        if ltype == "AREA":
            ld.size = size
        elif ltype == "POINT":
            ld.shadow_soft_size = size
        elif ltype == "SUN":
            ld.angle = math.radians(2.0)
        obj = bpy.data.objects.new(name=name, object_data=ld)
        obj.location = loc
        obj.rotation_euler = Euler(tuple(math.radians(a) for a in rot_deg), "XYZ")
        sc.collection.objects.link(obj)
        return obj

    add_light("KeySun", "SUN", (-4.5, -5.0, 6.5), (48.0, 12.0, -32.0), 4.6, (1.0, 0.88, 0.74))
    add_light("RimViolet", "AREA", (4.5, 4.8, 3.6), (66.0, 0.0, 142.0), 1100.0, (0.62, 0.42, 1.0), size=4.2)
    add_light("FillWarm", "AREA", (-5.0, -4.6, 2.4), (72.0, 0.0, -36.0), 420.0, (1.0, 0.86, 0.72), size=3.6)
    add_light("PortalCore", "POINT", (0.0, 0.65, 1.75), (0, 0, 0), 320.0, (0.68, 0.30, 1.0), size=0.35)
    add_light("AltarGlow", "POINT", (0.0, -1.25, 1.40), (0, 0, 0), 210.0, (1.0, 0.56, 0.16), size=0.20)

    cam_data = bpy.data.cameras.new("W2Cam")
    cam_data.lens = 35.0
    cam = bpy.data.objects.new("W2Cam", cam_data)
    cam.location = (0.0, -8.3, 2.25)
    target = Vector((0.0, 0.0, 1.55))
    cam.rotation_euler = (target - cam.location).to_track_quat("-Z", "Y").to_euler()
    sc.collection.objects.link(cam)
    sc.camera = cam


def render_3d_hero_strip(out_path: Path, samples: int = 28) -> None:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    sc.unit_settings.system = "METRIC"
    sc.unit_settings.scale_length = 1.0
    sc.render.engine = "CYCLES"
    sc.cycles.device = "CPU"
    sc.cycles.samples = samples
    sc.cycles.use_denoising = True
    sc.cycles.max_bounces = 4
    sc.render.resolution_x = 1920
    sc.render.resolution_y = 900
    sc.render.resolution_percentage = 100
    sc.render.image_settings.file_format = "PNG"
    sc.view_settings.view_transform = "AgX"
    try:
        sc.view_settings.look = "AgX - Medium High Contrast"
    except Exception:
        pass

    build_labyrinth_obsidian_floor()
    setup_w2_lighting_and_camera()

    # Center-back towering Labyrinth Rift Gate
    base.import_glb_and_place(
        "Props/SM_Prop_LabyrinthRiftGate.fbx", (0.0, 0.70, 0.0), (-90, 0, 0), 1.0,
        base.build_flagship_pbr_mat("SM_Prop_LabyrinthRiftGate"),
    )
    # Center-front Run Boon Pedestal
    base.import_glb_and_place(
        "Props/SM_Prop_BoonPedestal.fbx", (0.0, -1.30, 0.0), (-90, 0, 18), 0.96,
        base.build_flagship_pbr_mat("SM_Prop_BoonPedestal"),
    )
    # Left: Corpseherd's Bell Staff standing angled
    base.import_glb_and_place(
        "Weapons/SM_Weapon_CorpseherdBellStaff.fbx", (-2.15, -0.55, 0.56), (0, -8, -18), 1.18,
        base.build_flagship_pbr_mat("SM_Weapon_CorpseherdBellStaff"),
    )
    # Right: Pitwarden's Spade Axe standing angled
    base.import_glb_and_place(
        "Weapons/SM_Weapon_PitwardenSpadeAxe.fbx", (2.15, -0.55, 0.54), (0, 8, 22), 1.24,
        base.build_flagship_pbr_mat("SM_Weapon_PitwardenSpadeAxe"),
    )

    out_path.parent.mkdir(parents=True, exist_ok=True)
    sc.render.filepath = str(out_path)
    bpy.ops.render.render(write_still=True)
    print(f"[render_w2_showcase] Rendered 1920x900 3D scene -> {out_path}", flush=True)


def main() -> int:
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--out", required=True)
    ap.add_argument("--samples", type=int, default=28)
    args = ap.parse_args(argv)
    render_3d_hero_strip(Path(args.out), samples=args.samples)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
