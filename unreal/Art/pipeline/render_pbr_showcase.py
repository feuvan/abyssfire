#!/usr/bin/env python3
"""Renders a 1920x1080 Cycles PBR Showcase Lineup Sheet of Abyssfire's upgraded 2K Stylized PBR heroes,
flagship forged weapons/props, boss Valdras, and monsters standing on 2K PBR Cathedral Flagstone terrain.

Run under headless Blender 5.x:
    /Applications/Blender.app/Contents/MacOS/Blender --background --python unreal/Art/pipeline/render_pbr_showcase.py -- \
        --out /path/to/pbr_showcase.png [--samples 32]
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


def _load_image(path: Path, colorspace: str) -> bpy.types.Image:
    img = bpy.data.images.load(str(path), check_existing=True)
    img.colorspace_settings.name = colorspace
    return img


def build_palette_pbr_mat(family: str) -> bpy.types.Material:
    """Principled BSDF wired with our shipped 2K T_AF_Palette_<Family>_{BC,N,ORM,P}.png maps."""
    name = f"PBR_Showcase_{family}"
    if name in bpy.data.materials:
        return bpy.data.materials[name]
    mat = bpy.data.materials.new(name=name)
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()

    out = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])

    bc_path = TEX_DIR / f"T_AF_Palette_{family}_BC.png"
    p_path = TEX_DIR / f"T_AF_Palette_{family}_P.png"
    n_path = TEX_DIR / f"T_AF_Palette_{family}_N.png"
    orm_path = TEX_DIR / f"T_AF_Palette_{family}_ORM.png"

    tex_bc = nt.nodes.new("ShaderNodeTexImage")
    tex_bc.image = _load_image(bc_path, "sRGB")
    tex_bc.interpolation = "Closest"

    if orm_path.is_file():
        tex_orm = nt.nodes.new("ShaderNodeTexImage")
        tex_orm.image = _load_image(orm_path, "Non-Color")
        tex_orm.interpolation = "Closest"
        sep = nt.nodes.new("ShaderNodeSeparateColor")
        nt.links.new(tex_orm.outputs["Color"], sep.inputs["Color"])
        nt.links.new(tex_bc.outputs["Color"], bsdf.inputs["Base Color"])
        nt.links.new(sep.outputs["Green"], bsdf.inputs["Roughness"])
        nt.links.new(sep.outputs["Blue"], bsdf.inputs["Metallic"])
    else:
        nt.links.new(tex_bc.outputs["Color"], bsdf.inputs["Base Color"])

    if p_path.is_file():
        tex_p = nt.nodes.new("ShaderNodeTexImage")
        tex_p.image = _load_image(p_path, "Non-Color")
        tex_p.interpolation = "Closest"
        sep_p = nt.nodes.new("ShaderNodeSeparateColor")
        nt.links.new(tex_p.outputs["Color"], sep_p.inputs["Color"])
        em_mul = nt.nodes.new("ShaderNodeMath")
        em_mul.operation = "MULTIPLY"
        em_mul.inputs[1].default_value = 3.2
        nt.links.new(sep_p.outputs["Blue"], em_mul.inputs[0])
        nt.links.new(tex_bc.outputs["Color"], bsdf.inputs["Emission Color"])
        nt.links.new(em_mul.outputs["Value"], bsdf.inputs["Emission Strength"])

    return mat


def build_flagship_pbr_mat(asset_id: str) -> bpy.types.Material:
    """Principled BSDF wired with our Cycles-baked 2K T_AF_PBR_<Asset>_{BC,N,ORM,E}.png maps."""
    mat = bpy.data.materials.new(name=f"PBR_Flagship_{asset_id}")
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()

    out = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])

    prefix = f"T_AF_PBR_{asset_id}"
    tex_bc = nt.nodes.new("ShaderNodeTexImage")
    tex_bc.image = _load_image(TEX_DIR / f"{prefix}_BC.png", "sRGB")

    tex_orm = nt.nodes.new("ShaderNodeTexImage")
    tex_orm.image = _load_image(TEX_DIR / f"{prefix}_ORM.png", "Non-Color")
    sep = nt.nodes.new("ShaderNodeSeparateColor")
    nt.links.new(tex_orm.outputs["Color"], sep.inputs["Color"])

    mix_ao = nt.nodes.new("ShaderNodeMix")
    mix_ao.data_type = "RGBA"
    mix_ao.blend_type = "MULTIPLY"
    mix_ao.inputs[0].default_value = 0.65
    nt.links.new(tex_bc.outputs["Color"], mix_ao.inputs[6])
    nt.links.new(sep.outputs["Red"], mix_ao.inputs[7])
    nt.links.new(mix_ao.outputs[2], bsdf.inputs["Base Color"])
    nt.links.new(sep.outputs["Green"], bsdf.inputs["Roughness"])
    nt.links.new(sep.outputs["Blue"], bsdf.inputs["Metallic"])

    tex_n = nt.nodes.new("ShaderNodeTexImage")
    tex_n.image = _load_image(TEX_DIR / f"{prefix}_N.png", "Non-Color")
    # DirectX Y-down -> OpenGL Y-up invert green for Cycles preview
    sep_n = nt.nodes.new("ShaderNodeSeparateColor")
    inv_g = nt.nodes.new("ShaderNodeMath")
    inv_g.operation = "SUBTRACT"
    inv_g.inputs[0].default_value = 1.0
    comb_n = nt.nodes.new("ShaderNodeCombineColor")
    nt.links.new(tex_n.outputs["Color"], sep_n.inputs["Color"])
    nt.links.new(sep_n.outputs["Red"], comb_n.inputs["Red"])
    nt.links.new(sep_n.outputs["Green"], inv_g.inputs[1])
    nt.links.new(inv_g.outputs["Value"], comb_n.inputs["Green"])
    nt.links.new(sep_n.outputs["Blue"], comb_n.inputs["Blue"])
    nmap = nt.nodes.new("ShaderNodeNormalMap")
    nmap.inputs["Strength"].default_value = 1.0
    nt.links.new(comb_n.outputs["Color"], nmap.inputs["Color"])
    nt.links.new(nmap.outputs["Normal"], bsdf.inputs["Normal"])

    tex_e = nt.nodes.new("ShaderNodeTexImage")
    tex_e.image = _load_image(TEX_DIR / f"{prefix}_E.png", "sRGB")
    nt.links.new(tex_e.outputs["Color"], bsdf.inputs["Emission Color"])
    bsdf.inputs["Emission Strength"].default_value = 2.2
    return mat


def build_ink_outline_mat() -> bpy.types.Material:
    """Inverted-hull ink outline for Cycles: draws dark ink ONLY on camera rays hitting the far side (Backfacing==0);
    completely transparent to shadow, diffuse, and glossy rays so 3D PBR lighting and reflections hit the body cleanly."""
    name = "PBR_Showcase_Ink"
    if name in bpy.data.materials:
        return bpy.data.materials[name]
    mat = bpy.data.materials.new(name=name)
    mat.use_nodes = True
    mat.use_backface_culling = True
    nt = mat.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    geom = nt.nodes.new("ShaderNodeNewGeometry")
    lp = nt.nodes.new("ShaderNodeLightPath")
    trans = nt.nodes.new("ShaderNodeBsdfTransparent")
    em = nt.nodes.new("ShaderNodeEmission")
    em.inputs["Color"].default_value = (0.014, 0.010, 0.020, 1.0)
    em.inputs["Strength"].default_value = 1.0

    # Far side of inverted hull = (1 - Backfacing), and ONLY for camera rays (never cast shadow or block reflections!)
    inv_bf = nt.nodes.new("ShaderNodeMath")
    inv_bf.operation = "SUBTRACT"
    inv_bf.inputs[0].default_value = 1.0
    nt.links.new(geom.outputs["Backfacing"], inv_bf.inputs[1])

    ink_mask = nt.nodes.new("ShaderNodeMath")
    ink_mask.operation = "MULTIPLY"
    nt.links.new(inv_bf.outputs["Value"], ink_mask.inputs[0])
    nt.links.new(lp.outputs["Is Camera Ray"], ink_mask.inputs[1])

    mix = nt.nodes.new("ShaderNodeMixShader")
    nt.links.new(ink_mask.outputs["Value"], mix.inputs["Fac"])
    nt.links.new(trans.outputs["BSDF"], mix.inputs[1])
    nt.links.new(em.outputs["Emission"], mix.inputs[2])
    nt.links.new(mix.outputs["Shader"], out.inputs["Surface"])
    return mat


def build_flagstone_floor() -> None:
    bpy.ops.mesh.primitive_plane_add(size=24.0, location=(0.0, 0.0, 0.0))
    floor = bpy.context.active_object
    floor.name = "ShowcaseFloor"
    mat = bpy.data.materials.new("PBR_CathedralFlagstone")
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])

    tc = nt.nodes.new("ShaderNodeTexCoord")
    mp = nt.nodes.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (6.0, 6.0, 1.0)
    nt.links.new(tc.outputs["UV"], mp.inputs["Vector"])

    prefix = TERRAIN_DIR / "T_AF_TerrainPBR_CathedralFlagstone"
    bc = nt.nodes.new("ShaderNodeTexImage")
    bc.image = _load_image(Path(f"{prefix}_BC.png"), "sRGB")
    nt.links.new(mp.outputs["Vector"], bc.inputs["Vector"])

    orm = nt.nodes.new("ShaderNodeTexImage")
    orm.image = _load_image(Path(f"{prefix}_ORM.png"), "Non-Color")
    nt.links.new(mp.outputs["Vector"], orm.inputs["Vector"])
    sep = nt.nodes.new("ShaderNodeSeparateColor")
    nt.links.new(orm.outputs["Color"], sep.inputs["Color"])

    mix_ao = nt.nodes.new("ShaderNodeMix")
    mix_ao.data_type = "RGBA"
    mix_ao.blend_type = "MULTIPLY"
    mix_ao.inputs[0].default_value = 0.85
    nt.links.new(bc.outputs["Color"], mix_ao.inputs[6])
    nt.links.new(sep.outputs["Red"], mix_ao.inputs[7])
    nt.links.new(mix_ao.outputs[2], bsdf.inputs["Base Color"])
    nt.links.new(sep.outputs["Green"], bsdf.inputs["Roughness"])
    nt.links.new(sep.outputs["Blue"], bsdf.inputs["Metallic"])

    nm_tex = nt.nodes.new("ShaderNodeTexImage")
    nm_tex.image = _load_image(Path(f"{prefix}_N.png"), "Non-Color")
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
    nmap.inputs["Strength"].default_value = 1.4
    nt.links.new(comb_fn.outputs["Color"], nmap.inputs["Color"])
    nt.links.new(nmap.outputs["Normal"], bsdf.inputs["Normal"])

    floor.data.materials.append(mat)


def import_and_place(
    fbx_rel: str,
    loc: tuple[float, float, float],
    rot_deg: tuple[float, float, float],
    scale: float,
    mat: bpy.types.Material,
    strip_outline: bool = False,
) -> list[bpy.types.Object]:
    path = EXPORT_DIR / fbx_rel
    before = set(bpy.context.scene.objects)
    bpy.ops.import_scene.fbx(filepath=str(path), use_anim=False)
    added = [o for o in bpy.context.scene.objects if o not in before]
    roots = [o for o in added if o.parent is None]
    ink_mat = build_ink_outline_mat()
    for r in roots:
        r.location = loc
        # Preserve FBX axis correction if root already had one, or apply requested rotation cleanly
        r.rotation_euler = Euler(tuple(math.radians(a) for a in rot_deg), "XYZ")
        r.scale = (scale, scale, scale)
    for o in added:
        if o.type == "MESH":
            for idx in range(len(o.data.materials)):
                mname = o.data.materials[idx].name if o.data.materials[idx] else ""
                if idx == 1 or "Outline" in mname:
                    o.data.materials[idx] = ink_mat
                else:
                    o.data.materials[idx] = mat
            if not o.data.materials:
                o.data.materials.append(mat)
    return added


def import_glb_and_place(
    glb_rel: str,
    loc: tuple[float, float, float],
    rot_deg: tuple[float, float, float],
    scale: float,
    mat: bpy.types.Material,
) -> list[bpy.types.Object]:
    """Imports a flagship forged FBX upright (preserving FBX axis-conversion rotation) with its 2K PBR material."""
    path = EXPORT_DIR / glb_rel
    before = set(bpy.context.scene.objects)
    bpy.ops.import_scene.fbx(filepath=str(path), use_anim=False)
    added = [o for o in bpy.context.scene.objects if o not in before]
    roots = [o for o in added if o.parent is None]
    # Parent under a clean placement empty so FBX's native Y-up->Z-up matrix is never clobbered
    anchor = bpy.data.objects.new(f"Anchor_{Path(glb_rel).stem}", None)
    bpy.context.scene.collection.objects.link(anchor)
    anchor.location = loc
    anchor.rotation_euler = Euler(tuple(math.radians(a) for a in rot_deg), "XYZ")
    anchor.scale = (scale, scale, scale)
    for r in roots:
        r.parent = anchor
    ink_mat = build_ink_outline_mat()
    for o in added:
        if o.type == "MESH":
            for idx in range(len(o.data.materials)):
                mname = o.data.materials[idx].name if o.data.materials[idx] else ""
                if idx == 1 or "Outline" in mname:
                    o.data.materials[idx] = ink_mat
                else:
                    o.data.materials[idx] = mat
            if not o.data.materials:
                o.data.materials.append(mat)
            for p in o.data.polygons:
                p.use_smooth = True
    return added


def setup_lighting_and_camera() -> None:
    sc = bpy.context.scene
    # Dark cathedral atmospheric world with studio reflection environment for Metallic=0.85+ steel & gold glints
    world = bpy.data.worlds.new("AbyssShowcaseWorld")
    sc.world = world
    world.use_nodes = True
    nt = world.node_tree
    nt.nodes.clear()
    w_out = nt.nodes.new("ShaderNodeOutputWorld")
    lp = nt.nodes.new("ShaderNodeLightPath")
    bg_cam = nt.nodes.new("ShaderNodeBackground")
    bg_cam.inputs["Color"].default_value = (0.024, 0.022, 0.042, 1.0)
    bg_cam.inputs["Strength"].default_value = 0.85
    # Brighter warm-gold/cool-slate studio reflection dome for glossy/metallic rays only!
    tc = nt.nodes.new("ShaderNodeTexCoord")
    sep = nt.nodes.new("ShaderNodeSeparateXYZ")
    nt.links.new(tc.outputs["Generated"], sep.inputs["Vector"])
    ramp = nt.nodes.new("ShaderNodeValToRGB")
    ramp.color_ramp.elements[0].position = 0.25
    ramp.color_ramp.elements[0].color = (0.14, 0.11, 0.10, 1.0)
    ramp.color_ramp.elements[1].position = 0.78
    ramp.color_ramp.elements[1].color = (0.58, 0.54, 0.62, 1.0)
    nt.links.new(sep.outputs["Z"], ramp.inputs["Fac"])
    bg_env = nt.nodes.new("ShaderNodeBackground")
    nt.links.new(ramp.outputs["Color"], bg_env.inputs["Color"])
    bg_env.inputs["Strength"].default_value = 1.8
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
        return obj

    # Warm golden-amber directional key light (upper-left, catching armor specular glints)
    add_light("KeySun", "SUN", (-4.0, -5.0, 6.0), (50.0, 14.0, -34.0), 5.0, (1.0, 0.89, 0.76))
    # Cool steel-blue rim light from behind-right carving 3D silhouettes
    add_light("RimArea", "AREA", (5.2, 4.5, 3.8), (64.0, 0.0, 140.0), 950.0, (0.56, 0.74, 1.0), size=4.0)
    # Warm front-left studio fill so metallic armor plates & cloth textures read clearly
    add_light("FillArea", "AREA", (-5.2, -5.0, 2.6), (72.0, 0.0, -38.0), 420.0, (0.98, 0.88, 0.78), size=3.8)
    # Soft front-right bounce fill for Valdras and shieldbearer armor
    add_light("FillRight", "AREA", (4.8, -5.2, 2.2), (76.0, 0.0, 36.0), 280.0, (0.80, 0.86, 1.0), size=3.2)
    # Real fiery ember point light inside the Abyssal Brazier at (-0.15, -0.35, 1.38)
    add_light("BrazierFire", "POINT", (-0.15, -0.35, 1.42), (0, 0, 0), 340.0, (1.0, 0.48, 0.14), size=0.25)

    # Full-window 1920x1080 hero-lineup camera framing all 3 heroes, 3 flagship relics, Valdras, and monsters
    cam_data = bpy.data.cameras.new("ShowcaseCam")
    cam_data.lens = 36.0
    cam = bpy.data.objects.new("ShowcaseCam", cam_data)
    cam.location = (0.0, -8.8, 2.15)
    target = Vector((0.0, 0.0, 1.02))
    direction = target - cam.location
    cam.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()
    sc.collection.objects.link(cam)
    sc.camera = cam


def render_showcase(out_path: Path, samples: int = 32) -> None:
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
    sc.render.resolution_y = 1080
    sc.render.resolution_percentage = 100
    sc.render.image_settings.file_format = "PNG"
    sc.view_settings.view_transform = "AgX"
    try:
        sc.view_settings.look = "AgX - Medium High Contrast"
    except Exception:
        pass

    build_flagstone_floor()
    setup_lighting_and_camera()

    mat_heroes = build_palette_pbr_mat("Heroes")
    mat_mon_march = build_palette_pbr_mat("Monsters_March")
    mat_mon_plains = build_palette_pbr_mat("Monsters_Plains")

    # Left-to-right 3A dark-fantasy lineup:
    # Heroes (left) -> Flagship 2K PBR forged relics & Brazier (center) -> Valdras Boss & Monsters (right)
    import_and_place("Characters/SK_Hero_Rogue.fbx", (-3.55, -0.25, 0.0), (0, 0, 18), 1.0, mat_heroes)
    import_and_place("Characters/SK_Hero_Warrior.fbx", (-2.25, -0.55, 0.0), (0, 0, 12), 1.0, mat_heroes)
    import_and_place("Weapons/SM_Hero_Warrior_Sword.fbx", (-1.62, -0.82, 0.96), (0, 15, -75), 1.0, mat_heroes)
    import_and_place("Characters/SK_Hero_Mage.fbx", (-1.10, 0.25, 0.0), (0, 0, 8), 1.0, mat_heroes)

    # Centerpiece: 3 Flagship 2K PBR forged assets (Abyssal Brazier, Emberbrand Greatsword, Valdras Relic Shield)
    import_glb_and_place("Props/SM_Prop_AbyssalBrazier.fbx", (-0.15, -0.35, 0.0), (-90, 0, 18), 0.92,
                         build_flagship_pbr_mat("SM_Prop_AbyssalBrazier"))
    import_glb_and_place("Weapons/SM_Weapon_EmberbrandGreatsword.fbx", (0.58, -0.88, 0.24), (0, 0, -24), 1.15,
                         build_flagship_pbr_mat("SM_Weapon_EmberbrandGreatsword"))
    import_glb_and_place("Weapons/SM_Boss_ValdrasRelicShield.fbx", (1.20, -0.70, 0.54), (-90, 0, 168), 1.18,
                         build_flagship_pbr_mat("SM_Boss_ValdrasRelicShield"))

    # Right: Towering Commander Valdras + Armored March Risen Shieldbearer + Goblin Chief
    import_and_place("Monsters/SK_Mon_Valdras.fbx", (2.25, 0.20, 0.0), (0, 0, -14), 1.0, mat_mon_march)
    import_and_place("Monsters/SK_Mon_RisenShieldbearer.fbx", (3.55, -0.25, 0.0), (0, 0, -22), 1.0, mat_mon_march)
    import_and_place("Monsters/SK_Mon_GoblinChief.fbx", (1.42, 0.95, 0.0), (0, 0, -10), 1.0, mat_mon_plains)

    out_path.parent.mkdir(parents=True, exist_ok=True)
    sc.render.filepath = str(out_path)
    bpy.ops.render.render(write_still=True)
    print(f"[render_pbr_showcase] Rendered 1920x1080 Cycles PBR lineup -> {out_path}", flush=True)


def main() -> int:
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--out", required=True)
    ap.add_argument("--samples", type=int, default=32)
    args = ap.parse_args(argv)
    render_showcase(Path(args.out), samples=args.samples)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
