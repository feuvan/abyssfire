#!/usr/bin/env python3
"""Renders the Wave 3 3A Asset Forge Showcase Composite (1920x1280):
- Top 1920x920: Headless Blender 5.3.1 Cycles render of all 6 Wave 3 Hero Armor Tier 2-3 2K PBR
  SkeletalMeshes (Warrior T2/T3, Mage T2/T3, Rogue T2/T3) flanking the flagship SM_Prop_BreachFissureRift
  obsidian rift obelisk on the seamless 2K PBR LabyrinthObsidian floor.
- Bottom 1920x360: Painterly contact strip of all 8 Wave 3 256x256 dark-fantasy icons
  (6 Hero Armor Tier icons + Breach Fissure + Breach Shard).

Run:
    /Applications/Blender.app/Contents/MacOS/Blender --background --python unreal/Art/pipeline/render_w3_showcase.py -- \
        --out /abs/path/w3_armor_breach_showcase.png [--samples 28]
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

if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

import render_pbr_showcase as base  # noqa: E402
import render_w2_showcase as w2  # noqa: E402


def place_skeletal_hero(
    asset_id: str,
    loc: tuple[float, float, float],
    yaw_deg: float,
    scale: float = 1.0,
) -> None:
    fbx_path = EXPORT_DIR / "Characters" / f"{asset_id}.fbx"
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


def setup_w3_lighting_and_camera() -> None:
    sc = bpy.context.scene
    world = bpy.data.worlds.new("W3ShowcaseWorld")
    sc.world = world
    world.use_nodes = True
    nt = world.node_tree
    nt.nodes.clear()
    w_out = nt.nodes.new("ShaderNodeOutputWorld")
    lp = nt.nodes.new("ShaderNodeLightPath")
    bg_cam = nt.nodes.new("ShaderNodeBackground")
    bg_cam.inputs["Color"].default_value = (0.024, 0.015, 0.038, 1.0)
    bg_cam.inputs["Strength"].default_value = 0.90

    tc = nt.nodes.new("ShaderNodeTexCoord")
    sep = nt.nodes.new("ShaderNodeSeparateXYZ")
    nt.links.new(tc.outputs["Generated"], sep.inputs["Vector"])
    ramp = nt.nodes.new("ShaderNodeValToRGB")
    ramp.color_ramp.elements[0].position = 0.25
    ramp.color_ramp.elements[0].color = (0.14, 0.10, 0.18, 1.0)
    ramp.color_ramp.elements[1].position = 0.78
    ramp.color_ramp.elements[1].color = (0.64, 0.56, 0.72, 1.0)
    nt.links.new(sep.outputs["Z"], ramp.inputs["Fac"])
    bg_env = nt.nodes.new("ShaderNodeBackground")
    nt.links.new(ramp.outputs["Color"], bg_env.inputs["Color"])
    bg_env.inputs["Strength"].default_value = 1.95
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
            ld.angle = math.radians(2.2)
        obj = bpy.data.objects.new(name=name, object_data=ld)
        obj.location = loc
        obj.rotation_euler = Euler(tuple(math.radians(a) for a in rot_deg), "XYZ")
        sc.collection.objects.link(obj)

    # Warm forge key light + crimson-violet breach back-rim + cool hero fill + rift core glow
    add_light("KeySun", "SUN", (-4.5, -5.5, 6.8), (46.0, 12.0, -30.0), 4.8, (1.0, 0.90, 0.78))
    add_light("RimBreach", "AREA", (0.0, 5.2, 3.8), (112.0, 0.0, 180.0), 1400.0, (0.86, 0.30, 0.96), size=6.0)
    add_light("FillFront", "AREA", (-5.5, -5.2, 2.5), (72.0, 0.0, -34.0), 520.0, (0.82, 0.88, 1.0), size=4.2)
    add_light("FillRight", "AREA", (5.5, -4.8, 2.4), (72.0, 0.0, 34.0), 460.0, (1.0, 0.84, 0.68), size=4.0)
    add_light("RiftCoreGlow", "POINT", (0.0, 0.75, 1.55), (0, 0, 0), 380.0, (0.94, 0.24, 0.72), size=0.32)

    cam_data = bpy.data.cameras.new("W3Cam")
    cam_data.lens = 36.0
    cam = bpy.data.objects.new("W3Cam", cam_data)
    cam.location = (0.0, -9.2, 2.10)
    target = Vector((0.0, 0.0, 1.25))
    cam.rotation_euler = (target - cam.location).to_track_quat("-Z", "Y").to_euler()
    sc.collection.objects.link(cam)
    sc.camera = cam


def render_3d_scene(out_path: Path, samples: int = 26) -> None:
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

    w2.build_labyrinth_obsidian_floor()
    setup_w3_lighting_and_camera()

    # Center-back towering Breach Fissure Rift Obelisk (native +Z upright)
    base.import_glb_and_place(
        "Props/SM_Prop_BreachFissureRift.fbx", (0.0, 0.90, 0.0), (0, 0, 8), 1.02,
        base.build_flagship_pbr_mat("SM_Prop_BreachFissureRift"),
    )

    # 6 Hero Armor Tier 2-3 SkeletalMeshes arrayed cleanly in front (left->right: Warrior T2/T3, Mage T2/T3, Rogue T2/T3)
    lineup = [
        ("SK_Hero_Warrior_T2", (-3.55, -0.40, 0.0), 20.0, 1.00),
        ("SK_Hero_Warrior_T3", (-2.25, -0.95, 0.0), 14.0, 1.02),
        ("SK_Hero_Mage_T2",    (-1.00, -1.25, 0.0),  8.0, 1.04),
        ("SK_Hero_Mage_T3",    ( 1.00, -1.25, 0.0), -8.0, 1.06),
        ("SK_Hero_Rogue_T2",   ( 2.25, -0.95, 0.0), -14.0, 1.06),
        ("SK_Hero_Rogue_T3",   ( 3.55, -0.40, 0.0), -20.0, 1.08),
    ]
    for aid, loc, yaw, sc_f in lineup:
        place_skeletal_hero(aid, loc, yaw, sc_f)

    out_path.parent.mkdir(parents=True, exist_ok=True)
    sc.render.filepath = str(out_path)
    bpy.ops.render.render(write_still=True)
    print(f"[render_w3_showcase] Rendered 1920x920 3D scene -> {out_path}", flush=True)


def compose_final_sheet(scene_png: Path, final_out: Path) -> None:
    """Composites the 1920x920 3D Cycles render above the 1920x360 8-icon dark-fantasy contact strip."""
    from PIL import Image, ImageDraw

    top = Image.open(scene_png).convert("RGB")
    w, h_top = top.size
    h_bot = 360
    canvas = Image.new("RGB", (w, h_top + h_bot), (14, 10, 22))
    canvas.paste(top, (0, 0))
    draw = ImageDraw.Draw(canvas)

    # Gold divider rule
    draw.rectangle([0, h_top, w, h_top + 4], fill=(198, 152, 68))

    w3_icons = [
        ("icon_armor_warrior_t2", "WARRIOR T2"),
        ("icon_armor_warrior_t3", "WARRIOR T3"),
        ("icon_armor_mage_t2",    "MAGE T2"),
        ("icon_armor_mage_t3",    "MAGE T3"),
        ("icon_armor_rogue_t2",   "ROGUE T2"),
        ("icon_armor_rogue_t3",   "ROGUE T3"),
        ("icon_breach_fissure",   "BREACH FISSURE"),
        ("icon_breach_shard",     "BREACH SHARD"),
    ]
    icon_sz = 200
    gap = 28
    total_w = len(w3_icons) * icon_sz + (len(w3_icons) - 1) * gap
    x0 = (w - total_w) // 2
    y0 = h_top + 54
    for idx, (iname, label) in enumerate(w3_icons):
        ip = UI_ICONS_DIR / f"{iname}.png"
        if ip.is_file():
            im = Image.open(ip).convert("RGBA").resize((icon_sz, icon_sz), Image.Resampling.LANCZOS)
            ix = x0 + idx * (icon_sz + gap)
            canvas.paste(im.convert("RGB"), (ix, y0))
            draw.rectangle([ix - 2, y0 - 2, ix + icon_sz + 1, y0 + icon_sz + 1], outline=(198, 152, 68), width=2)
            draw.text((ix + 12, y0 + icon_sz + 14), label, fill=(235, 222, 198))

    draw.text(
        (28, h_top + 18),
        "ABYSSFIRE WAVE 3 - 6 SKINNED 2K PBR HERO ARMOR TIERS (SKEL_HUMAN) + BREACH FISSURE RIFT OBELISK + 8 DARK-FANTASY ICONS",
        fill=(242, 206, 128),
    )
    final_out.parent.mkdir(parents=True, exist_ok=True)
    canvas.save(final_out, optimize=True)
    print(f"[render_w3_showcase] Saved 1920x1280 composite -> {final_out}", flush=True)


def main() -> int:
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--out", required=True)
    ap.add_argument("--samples", type=int, default=26)
    ap.add_argument("--scene-only", action="store_true")
    args = ap.parse_args(argv)
    out = Path(args.out)
    scene_tmp = out.with_name(f"{out.stem}_3d.png")
    render_3d_scene(scene_tmp, samples=args.samples)
    if args.scene_only:
        scene_tmp.replace(out)
        return 0
    try:
        compose_final_sheet(scene_tmp, out)
        scene_tmp.unlink(missing_ok=True)
    except ImportError:
        # Blender's bundled Python may not have Pillow; caller composes with .venv-3d
        print(f"[render_w3_showcase] PIL not in Blender Python; 3D render saved at {scene_tmp}", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
