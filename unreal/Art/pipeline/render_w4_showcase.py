#!/usr/bin/env python3
"""Renders the Wave 4 3A Asset Forge Showcase Composite (1920x1280):
- Top 1920x920: Headless Blender 5.3.1 Cycles render of all 4 Wave 4 Chapter 2 2K PBR flagship assets
  (SK_Mon_Volgan, SK_Mon_Cantor, SK_Mon_HangedOne, and upright +Z SM_Prop_RootBarrowGate) staged on the
  seamless 2K PBR T_AF_TerrainPBR_HangingWoodMoss ground under cold Hanging Wood moonlight & eclipse-violet rim.
- Bottom 1920x360: Dark-fantasy contact strip showing portrait_volgan (512x512), both Chapter 2 Boss Unique
  icons (icon_unique_volgan_moonfang, icon_unique_cantor_lantern), and HangingWoodMoss BC + Normal swatches.

Run:
    /Applications/Blender.app/Contents/MacOS/Blender --background --python unreal/Art/pipeline/render_w4_showcase.py -- \
        --out /abs/path/w4_chapter2_showcase.png [--samples 24]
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
UI_ICONS_DIR = EXPORT_DIR / "UI" / "Icons"
UI_PORTRAITS_DIR = EXPORT_DIR / "UI" / "Portraits"
TERRAIN_PBR_DIR = EXPORT_DIR / "Textures" / "TerrainPBR"

if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

import render_pbr_showcase as base  # noqa: E402


def build_hanging_wood_moss_floor() -> None:
    """Creates a subdivided studio ground plane shaded with the seamless 2K PBR HangingWoodMoss splat maps."""
    bpy.ops.mesh.primitive_plane_add(size=24.0, location=(0.0, 0.0, 0.0))
    plane = bpy.context.active_object
    plane.name = "HangingWoodMossFloor"

    mat = bpy.data.materials.new("Mat_HangingWoodMossFloor")
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])

    tc = nt.nodes.new("ShaderNodeTexCoord")
    mp = nt.nodes.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (7.0, 7.0, 1.0)
    nt.links.new(tc.outputs["UV"], mp.inputs["Vector"])

    def load_tex(suffix: str, non_color: bool):
        n = nt.nodes.new("ShaderNodeTexImage")
        img = bpy.data.images.load(str(TERRAIN_PBR_DIR / f"T_AF_TerrainPBR_HangingWoodMoss_{suffix}.png"))
        img.colorspace_settings.name = "Non-Color" if non_color else "sRGB"
        n.image = img
        nt.links.new(mp.outputs["Vector"], n.inputs["Vector"])
        return n

    bc_n = load_tex("BC", False)
    n_n = load_tex("N", True)
    orm_n = load_tex("ORM", True)

    sep = nt.nodes.new("ShaderNodeSeparateColor")
    nt.links.new(orm_n.outputs["Color"], sep.inputs["Color"])

    # AO-modulated BaseColor
    mix_ao = nt.nodes.new("ShaderNodeMix")
    mix_ao.data_type = "RGBA"
    mix_ao.blend_type = "MULTIPLY"
    mix_ao.inputs[0].default_value = 0.55
    nt.links.new(bc_n.outputs["Color"], mix_ao.inputs[6])
    nt.links.new(sep.outputs["Red"], mix_ao.inputs[7])
    nt.links.new(mix_ao.outputs[2], bsdf.inputs["Base Color"])
    nt.links.new(sep.outputs["Green"], bsdf.inputs["Roughness"])
    nt.links.new(sep.outputs["Blue"], bsdf.inputs["Metallic"])

    # Flip DirectX Y-down green channel for Cycles OpenGL tangent normal
    sep_n = nt.nodes.new("ShaderNodeSeparateColor")
    nt.links.new(n_n.outputs["Color"], sep_n.inputs["Color"])
    inv_g = nt.nodes.new("ShaderNodeMath")
    inv_g.operation = "SUBTRACT"
    inv_g.inputs[0].default_value = 1.0
    nt.links.new(sep_n.outputs["Green"], inv_g.inputs[1])
    comb_n = nt.nodes.new("ShaderNodeCombineColor")
    nt.links.new(sep_n.outputs["Red"], comb_n.inputs["Red"])
    nt.links.new(inv_g.outputs["Value"], comb_n.inputs["Green"])
    nt.links.new(sep_n.outputs["Blue"], comb_n.inputs["Blue"])

    nmap = nt.nodes.new("ShaderNodeNormalMap")
    nmap.inputs["Strength"].default_value = 1.25
    nt.links.new(comb_n.outputs["Color"], nmap.inputs["Color"])
    nt.links.new(nmap.outputs["Normal"], bsdf.inputs["Normal"])

    plane.data.materials.append(mat)


def place_w4_asset(
    rel_fbx: str,
    asset_id: str,
    loc: tuple[float, float, float],
    yaw_deg: float,
    scale: float = 1.0,
) -> None:
    fbx_path = EXPORT_DIR / rel_fbx
    before = set(bpy.context.scene.objects)
    bpy.ops.import_scene.fbx(filepath=str(fbx_path), use_anim=False, automatic_bone_orientation=False)
    added = [o for o in bpy.context.scene.objects if o not in before]
    roots = [o for o in added if o.parent is None]
    meshes = [o for o in added if o.type == "MESH"]
    pbr_mat = base.build_flagship_pbr_mat(asset_id)
    ink_mat = base.build_ink_outline_mat()

    anchor = bpy.data.objects.new(f"Anchor_{asset_id}", None)
    bpy.context.scene.collection.objects.link(anchor)
    for r in roots:
        r.parent = anchor
    anchor.rotation_euler = Euler((0.0, 0.0, math.radians(yaw_deg)), "XYZ")
    anchor.scale = (scale, scale, scale)
    anchor.location = Vector(loc)
    for m in meshes:
        for idx in range(len(m.data.materials)):
            mname = m.data.materials[idx].name if m.data.materials[idx] else ""
            if idx == 1 or "Outline" in mname:
                m.data.materials[idx] = ink_mat
            else:
                m.data.materials[idx] = pbr_mat


def setup_w4_lighting_and_camera() -> None:
    sc = bpy.context.scene
    world = bpy.data.worlds.new("W4ShowcaseWorld")
    sc.world = world
    world.use_nodes = True
    nt = world.node_tree
    nt.nodes.clear()
    w_out = nt.nodes.new("ShaderNodeOutputWorld")
    lp = nt.nodes.new("ShaderNodeLightPath")
    bg_cam = nt.nodes.new("ShaderNodeBackground")
    bg_cam.inputs["Color"].default_value = (0.015, 0.022, 0.036, 1.0)
    bg_cam.inputs["Strength"].default_value = 0.90

    tc = nt.nodes.new("ShaderNodeTexCoord")
    sep = nt.nodes.new("ShaderNodeSeparateXYZ")
    nt.links.new(tc.outputs["Generated"], sep.inputs["Vector"])
    ramp = nt.nodes.new("ShaderNodeValToRGB")
    ramp.color_ramp.elements[0].position = 0.25
    ramp.color_ramp.elements[0].color = (0.08, 0.12, 0.16, 1.0)
    ramp.color_ramp.elements[1].position = 0.78
    ramp.color_ramp.elements[1].color = (0.50, 0.56, 0.74, 1.0)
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
            ld.angle = math.radians(2.5)
        obj = bpy.data.objects.new(name=name, object_data=ld)
        obj.location = loc
        obj.rotation_euler = Euler(tuple(math.radians(a) for a in rot_deg), "XYZ")
        sc.collection.objects.link(obj)

    # Cold silver-teal Hanging Wood moonlight key + eclipse-violet back rim + Moon-Seal keystone point glow
    add_light("MoonKey", "SUN", (-4.8, -5.2, 7.2), (44.0, 14.0, -28.0), 4.2, (0.78, 0.88, 1.0))
    add_light("EclipseRim", "AREA", (0.0, 5.4, 4.0), (112.0, 0.0, 180.0), 1450.0, (0.64, 0.30, 1.0), size=6.2)
    add_light("FillLeft", "AREA", (-5.2, -4.8, 2.4), (72.0, 0.0, -34.0), 460.0, (0.72, 0.90, 0.96), size=4.0)
    add_light("FillRight", "AREA", (5.2, -4.6, 2.4), (72.0, 0.0, 34.0), 440.0, (0.94, 0.84, 0.72), size=4.0)
    add_light("SealGlow", "POINT", (0.0, 0.85, 2.75), (0, 0, 0), 320.0, (0.76, 0.84, 1.0), size=0.35)
    add_light("LanternGlow", "POINT", (2.15, -1.05, 0.85), (0, 0, 0), 140.0, (0.72, 0.44, 1.0), size=0.22)

    cam_data = bpy.data.cameras.new("W4Cam")
    cam_data.lens = 36.0
    cam = bpy.data.objects.new("W4Cam", cam_data)
    cam.location = (0.0, -8.4, 2.15)
    target = Vector((0.0, 0.15, 1.32))
    cam.rotation_euler = (target - cam.location).to_track_quat("-Z", "Y").to_euler()
    sc.collection.objects.link(cam)
    sc.camera = cam


def render_3d_scene(out_path: Path, samples: int = 24) -> None:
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
    sc.render.resolution_y = 920
    sc.render.resolution_percentage = 100
    sc.render.image_settings.file_format = "PNG"
    sc.view_settings.view_transform = "AgX"
    try:
        sc.view_settings.look = "AgX - Medium High Contrast"
    except Exception:
        pass

    build_hanging_wood_moss_floor()
    setup_w4_lighting_and_camera()

    # Center-back: Strictly upright +Z SM_Prop_RootBarrowGate
    place_w4_asset("Props/SM_Prop_RootBarrowGate.fbx", "SM_Prop_RootBarrowGate", (0.0, 1.25, 0.0), 4.0, 1.00)
    # Front-center: Volgan Eclipse Dire-Wolf Boss (scaled 1.55x boss presence, 3/4 stalking angle)
    place_w4_asset("Monsters/SK_Mon_Volgan.fbx", "SK_Mon_Volgan", (-0.15, -1.25, 0.0), 34.0, 1.55)
    # Left foreground: The Hanged ambush monster
    place_w4_asset("Monsters/SK_Mon_HangedOne.fbx", "SK_Mon_HangedOne", (-2.45, -0.75, 0.0), 22.0, 1.05)
    # Right foreground: The Cantor of the Hanged mini-boss
    place_w4_asset("Monsters/SK_Mon_Cantor.fbx", "SK_Mon_Cantor", (2.35, -0.75, 0.0), -20.0, 1.08)

    out_path.parent.mkdir(parents=True, exist_ok=True)
    sc.render.filepath = str(out_path)
    bpy.ops.render.render(write_still=True)
    print(f"[render_w4_showcase] Rendered 1920x920 3D scene -> {out_path}", flush=True)


def compose_final_sheet(scene_png: Path, final_out: Path) -> None:
    """Composites 1920x920 3D Cycles scene above the 1920x360 Wave 4 Portrait, Icons & Terrain swatch strip."""
    from PIL import Image, ImageDraw

    top = Image.open(scene_png).convert("RGB")
    w, h_top = top.size
    h_bot = 360
    canvas = Image.new("RGB", (w, h_top + h_bot), (12, 13, 22))
    canvas.paste(top, (0, 0))
    draw = ImageDraw.Draw(canvas)
    draw.rectangle([0, h_top, w, h_top + 4], fill=(156, 118, 228))

    cards = [
        (UI_PORTRAITS_DIR / "portrait_volgan.png", "PORTRAIT: VOLGAN (512px)"),
        (UI_ICONS_DIR / "icon_unique_volgan_moonfang.png", "UNIQUE: VOLGAN MOONFANG"),
        (UI_ICONS_DIR / "icon_unique_cantor_lantern.png", "UNIQUE: CANTOR LANTERN"),
        (TERRAIN_PBR_DIR / "T_AF_TerrainPBR_HangingWoodMoss_BC.png", "TERRAIN 2K: HANGINGWOOD MOSS BC"),
        (TERRAIN_PBR_DIR / "T_AF_TerrainPBR_HangingWoodMoss_N.png", "TERRAIN 2K: DIRECTX Y-DOWN NORMAL"),
        (TERRAIN_PBR_DIR / "T_AF_TerrainPBR_HangingWoodMoss_ORM.png", "TERRAIN 2K: LINEAR ORM"),
    ]
    sz = 232
    gap = 42
    total_w = len(cards) * sz + (len(cards) - 1) * gap
    x0 = (w - total_w) // 2
    y0 = h_top + 56
    for idx, (path, label) in enumerate(cards):
        if path.is_file():
            im = Image.open(path).convert("RGB").resize((sz, sz), Image.Resampling.LANCZOS)
            ix = x0 + idx * (sz + gap)
            canvas.paste(im, (ix, y0))
            draw.rectangle([ix - 2, y0 - 2, ix + sz + 1, y0 + sz + 1], outline=(168, 134, 232), width=2)
            draw.text((ix + 4, y0 + sz + 14), label, fill=(228, 224, 240))

    draw.text(
        (28, h_top + 18),
        "ABYSSFIRE WAVE 4 - CHAPTER 2 HANGING WOOD: VOLGAN (SKEL_QUADRUPED), CANTOR & HANGED (SKEL_HUMAN), ROOT BARROW GATE (+Z UP) & 2K MOSS TERRAIN",
        fill=(216, 204, 255),
    )
    final_out.parent.mkdir(parents=True, exist_ok=True)
    canvas.save(final_out, optimize=True)
    print(f"[render_w4_showcase] Saved 1920x1280 composite -> {final_out}", flush=True)


def main() -> int:
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--out", required=True)
    ap.add_argument("--samples", type=int, default=24)
    ap.add_argument("--scene-only", action="store_true")
    ap.add_argument("--compose-only", default="")
    args = ap.parse_args(argv)
    out = Path(args.out)
    if args.compose_only:
        compose_final_sheet(Path(args.compose_only), out)
        return 0
    scene_tmp = out.with_name(f"{out.stem}_3d.png")
    render_3d_scene(scene_tmp, samples=args.samples)
    if args.scene_only:
        scene_tmp.replace(out)
        return 0
    try:
        compose_final_sheet(scene_tmp, out)
        scene_tmp.unlink(missing_ok=True)
    except ImportError:
        print(f"[render_w4_showcase] PIL not in Blender Python; 3D render saved at {scene_tmp}", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
