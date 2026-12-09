#!/usr/bin/env python3
"""Headless Blender 5.x Preview Renderer for Wave 1 3A Assets (`unreal/Art/pipeline/render_previews.py`).

Generates compact (<=200 KB) art-review previews under `unreal/Art/Previews/` (ARCHITECTURE §5):
1. Flagship 2K PBR meshes (3-angle Cycles studio sheet with baked 2K BC/N/ORM/E + ink outline):
   - `Art/Previews/SM_Weapon_EmberbrandGreatsword/preview.png`
   - `Art/Previews/SM_Prop_AbyssalBrazier/preview.png`
   - `Art/Previews/SM_Boss_ValdrasRelicShield/preview.png`
2. 28 3A Combat Animation Clips contact sheets at key notify frames (`ParryStart` / `Contact` / `Release` / peak Stagger):
   - `Art/Previews/Combat3A/anims_warrior_3a.png`
   - `Art/Previews/Combat3A/anims_mage_3a.png`
   - `Art/Previews/Combat3A/anims_rogue_3a.png`
   - `Art/Previews/Combat3A/anims_monsters_staggered.png`
3. Destructible Voronoi debris chunk lineup (`Props_March.json` exact exterior/interior swatch colors):
   - `Art/Previews/Destructibles/voronoi_chunks.png`
"""
from __future__ import annotations

import json
import math
import sys
from pathlib import Path
from typing import Any

import bpy
import numpy as np
from mathutils import Euler, Vector

HERE = Path(__file__).resolve().parent
ART_DIR = HERE.parent
EXPORT_DIR = ART_DIR / "Export"
TEX_DIR = EXPORT_DIR / "Textures"
PREVIEWS_DIR = ART_DIR / "Previews"
MANIFEST_PATH = EXPORT_DIR / "manifest.json"
PROPS_MARCH_PAL = ART_DIR / "blender" / "palettes" / "Props_March.json"


def _hex_to_lin(hx: str) -> tuple[float, float, float, float]:
    h = hx.lstrip("#")
    vals = [int(h[i : i + 2], 16) / 255.0 for i in (0, 2, 4)]
    lin = [c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4 for c in vals]
    return (lin[0], lin[1], lin[2], 1.0)


def _reset_cycles(width: int, height: int, samples: int = 24) -> None:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"
    sc.cycles.device = "CPU"
    sc.cycles.samples = samples
    sc.cycles.use_denoising = True
    sc.cycles.max_bounces = 4
    sc.render.resolution_x = width
    sc.render.resolution_y = height
    sc.render.resolution_percentage = 100
    sc.render.image_settings.file_format = "PNG"
    sc.render.image_settings.color_mode = "RGB"
    sc.render.image_settings.compression = 95
    sc.view_settings.view_transform = "AgX"
    sc.view_settings.look = "AgX - Punchy"
    sc.view_settings.exposure = 0.2

    world = bpy.data.worlds.new("StudioWorld")
    sc.world = world
    world.use_nodes = True
    nt = world.node_tree
    nt.nodes.clear()
    w_out = nt.nodes.new("ShaderNodeOutputWorld")
    lp = nt.nodes.new("ShaderNodeLightPath")
    bg_cam = nt.nodes.new("ShaderNodeBackground")
    bg_cam.inputs["Color"].default_value = (0.045, 0.042, 0.058, 1.0)
    bg_cam.inputs["Strength"].default_value = 0.85
    # Studio metallic reflection dome for glossy/diffuse rays so steel/iron/gold gleams crisply
    tc = nt.nodes.new("ShaderNodeTexCoord")
    sep = nt.nodes.new("ShaderNodeSeparateXYZ")
    nt.links.new(tc.outputs["Generated"], sep.inputs["Vector"])
    ramp = nt.nodes.new("ShaderNodeValToRGB")
    ramp.color_ramp.elements[0].position = 0.25
    ramp.color_ramp.elements[0].color = (0.16, 0.13, 0.12, 1.0)
    ramp.color_ramp.elements[1].position = 0.78
    ramp.color_ramp.elements[1].color = (0.64, 0.60, 0.68, 1.0)
    nt.links.new(sep.outputs["Z"], ramp.inputs["Fac"])
    bg_env = nt.nodes.new("ShaderNodeBackground")
    nt.links.new(ramp.outputs["Color"], bg_env.inputs["Color"])
    bg_env.inputs["Strength"].default_value = 1.9
    w_mix = nt.nodes.new("ShaderNodeMixShader")
    nt.links.new(lp.outputs["Is Camera Ray"], w_mix.inputs["Fac"])
    nt.links.new(bg_env.outputs["Background"], w_mix.inputs[1])
    nt.links.new(bg_cam.outputs["Background"], w_mix.inputs[2])
    nt.links.new(w_mix.outputs["Shader"], w_out.inputs["Surface"])

    # 3-point warm-key / cool-fill / gold-rim dark-fantasy studio rig
    def _add_light(name: str, ltype: str, loc: tuple[float, float, float], rot: tuple[float, float, float],
                   energy: float, color: tuple[float, float, float], size: float = 2.0) -> None:
        ld = bpy.data.lights.new(name, type=ltype)
        ld.energy = energy
        ld.color = color
        if ltype == "AREA":
            ld.size = size
        obj = bpy.data.objects.new(name, ld)
        obj.location = loc
        obj.rotation_euler = Euler(tuple(math.radians(a) for a in rot), "XYZ")
        sc.collection.objects.link(obj)

    _add_light("KeyLight", "AREA", (3.2, -3.4, 3.8), (52, 0, 42), 520.0, (1.0, 0.90, 0.76), 2.2)
    _add_light("FillLight", "AREA", (-3.5, -2.2, 2.0), (68, 0, -56), 190.0, (0.58, 0.70, 1.0), 3.0)
    _add_light("RimLight", "AREA", (0.2, 3.8, 3.2), (118, 0, 180), 420.0, (1.0, 0.78, 0.48), 1.8)


def _add_studio_floor(z: float = 0.0) -> None:
    bpy.ops.mesh.primitive_plane_add(size=18.0, location=(0.0, 0.0, z))
    fl = bpy.context.active_object
    m = bpy.data.materials.new("StudioFloor")
    m.use_nodes = True
    bsdf = m.node_tree.nodes.get("Principled BSDF")
    if bsdf:
        bsdf.inputs["Base Color"].default_value = (0.055, 0.050, 0.062, 1.0)
        bsdf.inputs["Roughness"].default_value = 0.72
    fl.data.materials.append(m)


def _setup_camera(loc: tuple[float, float, float], target: tuple[float, float, float], lens: float = 48.0) -> bpy.types.Object:
    cam_data = bpy.data.cameras.new("PreviewCam")
    cam_data.lens = lens
    cam = bpy.data.objects.new("PreviewCam", cam_data)
    cam.location = Vector(loc)
    direction = Vector(target) - cam.location
    cam.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()
    bpy.context.scene.collection.objects.link(cam)
    bpy.context.scene.camera = cam
    return cam


def _make_outline_cycles_mat(name: str = "M_AF_Outline_Preview") -> bpy.types.Material:
    """Cycles inverted-hull ink material transparent to shadow/diffuse/glossy rays (camera backfaces only)."""
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    mix = nt.nodes.new("ShaderNodeMixShader")
    trans = nt.nodes.new("ShaderNodeBsdfTransparent")
    emit = nt.nodes.new("ShaderNodeEmission")
    emit.inputs["Color"].default_value = (0.008, 0.005, 0.012, 1.0)
    emit.inputs["Strength"].default_value = 1.0
    geom = nt.nodes.new("ShaderNodeNewGeometry")
    lp = nt.nodes.new("ShaderNodeLightPath")
    inv_bf = nt.nodes.new("ShaderNodeMath")
    inv_bf.operation = "SUBTRACT"
    inv_bf.inputs[0].default_value = 1.0
    nt.links.new(geom.outputs["Backfacing"], inv_bf.inputs[1])
    cam_only = nt.nodes.new("ShaderNodeMath")
    cam_only.operation = "MULTIPLY"
    nt.links.new(inv_bf.outputs["Value"], cam_only.inputs[0])
    nt.links.new(lp.outputs["Is Camera Ray"], cam_only.inputs[1])
    nt.links.new(cam_only.outputs["Value"], mix.inputs["Fac"])
    nt.links.new(trans.outputs["BSDF"], mix.inputs[1])
    nt.links.new(emit.outputs["Emission"], mix.inputs[2])
    nt.links.new(mix.outputs["Shader"], out.inputs["Surface"])
    return mat


def _make_pbr_mat_from_maps(name: str, bc_path: Path, n_path: Path | None, orm_path: Path | None,
                            e_path: Path | None = None, is_palette: bool = False) -> bpy.types.Material:
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])

    def _tex(path: Path, colorspace: str) -> bpy.types.Node:
        n = nt.nodes.new("ShaderNodeTexImage")
        img = bpy.data.images.load(str(path), check_existing=True)
        img.colorspace_settings.name = colorspace
        n.image = img
        if is_palette:
            n.interpolation = "Closest"
        return n

    if bc_path and bc_path.is_file():
        t_bc = _tex(bc_path, "sRGB")
        nt.links.new(t_bc.outputs["Color"], bsdf.inputs["Base Color"])
    if orm_path and orm_path.is_file():
        t_orm = _tex(orm_path, "Non-Color")
        sep = nt.nodes.new("ShaderNodeSeparateColor")
        nt.links.new(t_orm.outputs["Color"], sep.inputs["Color"])
        nt.links.new(sep.outputs["Green"], bsdf.inputs["Roughness"])
        nt.links.new(sep.outputs["Blue"], bsdf.inputs["Metallic"])
    if n_path and n_path.is_file() and not is_palette:
        t_n = _tex(n_path, "Non-Color")
        # DirectX Y-down -> OpenGL Y-up invert green for Cycles preview
        sep_n = nt.nodes.new("ShaderNodeSeparateColor")
        inv_g = nt.nodes.new("ShaderNodeMath")
        inv_g.operation = "SUBTRACT"
        inv_g.inputs[0].default_value = 1.0
        comb_n = nt.nodes.new("ShaderNodeCombineColor")
        nt.links.new(t_n.outputs["Color"], sep_n.inputs["Color"])
        nt.links.new(sep_n.outputs["Red"], comb_n.inputs["Red"])
        nt.links.new(sep_n.outputs["Green"], inv_g.inputs[1])
        nt.links.new(inv_g.outputs["Value"], comb_n.inputs["Green"])
        nt.links.new(sep_n.outputs["Blue"], comb_n.inputs["Blue"])
        nmap = nt.nodes.new("ShaderNodeNormalMap")
        nmap.inputs["Strength"].default_value = 0.85
        nt.links.new(comb_n.outputs["Color"], nmap.inputs["Color"])
        nt.links.new(nmap.outputs["Normal"], bsdf.inputs["Normal"])
    if e_path and e_path.is_file():
        t_e = _tex(e_path, "sRGB")
        nt.links.new(t_e.outputs["Color"], bsdf.inputs["Emission Color"])
        bsdf.inputs["Emission Strength"].default_value = 1.65
    return mat


def _world_bbox(objs: list[bpy.types.Object]) -> tuple[Vector, Vector]:
    pts = []
    for o in objs:
        if o.type != "MESH":
            continue
        for c in o.bound_box:
            pts.append(o.matrix_world @ Vector(c))
    if not pts:
        return Vector((0, 0, 0)), Vector((1, 1, 1))
    lo = Vector((min(p.x for p in pts), min(p.y for p in pts), min(p.z for p in pts)))
    hi = Vector((max(p.x for p in pts), max(p.y for p in pts), max(p.z for p in pts)))
    return lo, hi


def render_flagship_previews(manifest: dict[str, Any], only_assets: set[str] | None = None) -> None:
    """Renders 3-view turnaround studio previews (960x480) for the flagship 2K PBR meshes."""
    # (asset_id, base_rot_euler_deg) matching FBX Y-up -> Z-up orientation
    flagships = [
        ("SM_Weapon_EmberbrandGreatsword", (0.0, 0.0, 0.0)),
        ("SM_Prop_AbyssalBrazier", (-90.0, 0.0, 0.0)),
        ("SM_Boss_ValdrasRelicShield", (-90.0, 0.0, 180.0)),
        ("SM_Prop_LabyrinthRiftGate", (-90.0, 0.0, 0.0)),
        ("SM_Prop_BoonPedestal", (-90.0, 0.0, 0.0)),
        ("SM_Weapon_CorpseherdBellStaff", (0.0, 0.0, 0.0)),
        ("SM_Weapon_PitwardenSpadeAxe", (0.0, 0.0, 0.0)),
        ("SM_Prop_BreachFissureRift", (-90.0, 0.0, 0.0)),
    ]
    for asset_id, base_rot in flagships:
        if only_assets and asset_id not in only_assets:
            continue
        entry = manifest["assets"].get(asset_id)
        if not entry:
            continue
        fbx = EXPORT_DIR / entry["fbx"]
        pbr = entry.get("pbrTextures", {})
        bc = EXPORT_DIR / pbr["baseColor"]["file"]
        n = EXPORT_DIR / pbr["normal"]["file"]
        orm = EXPORT_DIR / pbr["orm"]["file"]
        em = EXPORT_DIR / pbr["emissive"]["file"]

        _reset_cycles(960, 480, samples=24)
        _add_studio_floor(z=0.0)
        pbr_mat = _make_pbr_mat_from_maps(f"Mat_{asset_id}", bc, n, orm, em, is_palette=False)
        out_mat = _make_outline_cycles_mat()

        # Place 3 instances side-by-side: Front (-18°), 3/4 (+38°), Back (+152°)
        angles = (-18.0, 38.0, 152.0)
        xs = (-1.15, 0.0, 1.15)
        for x_off, yaw in zip(xs, angles):
            before = set(bpy.context.scene.objects)
            bpy.ops.import_scene.fbx(filepath=str(fbx), use_anim=False)
            added = [o for o in bpy.context.scene.objects if o not in before]
            roots = [o for o in added if o.parent is None]
            meshes = [o for o in added if o.type == "MESH"]
            # Parent under a clean anchor empty so FBX's native axis matrix is preserved
            anchor = bpy.data.objects.new(f"Anchor_{asset_id}_{yaw}", None)
            bpy.context.scene.collection.objects.link(anchor)
            for r in roots:
                r.parent = anchor
            # Apply base upright rotation first, then studio turntable yaw around world Z
            rx, ry, rz = base_rot
            anchor.rotation_euler = Euler((math.radians(rx), math.radians(ry), math.radians(rz + yaw)), "XYZ")
            bpy.context.view_layer.update()
            lo, hi = _world_bbox(meshes)
            span = max(hi.x - lo.x, hi.y - lo.y, hi.z - lo.z, 0.1)
            sc_fac = 1.15 / span
            anchor.scale = (sc_fac, sc_fac, sc_fac)
            bpy.context.view_layer.update()
            lo, hi = _world_bbox(meshes)
            cx = 0.5 * (lo.x + hi.x)
            cy = 0.5 * (lo.y + hi.y)
            anchor.location = Vector((x_off - cx, -cy, -lo.z + 0.02))
            for o in meshes:
                for idx in range(len(o.data.materials)):
                    mname = o.data.materials[idx].name if o.data.materials[idx] else ""
                    if idx == 1 or "Outline" in mname:
                        o.data.materials[idx] = out_mat
                    else:
                        o.data.materials[idx] = pbr_mat
                if not o.data.materials:
                    o.data.materials.append(pbr_mat)

        _setup_camera((0.0, -3.75, 0.92), (0.0, 0.0, 0.56), lens=48.0)
        out_path = PREVIEWS_DIR / asset_id / "preview.png"
        out_path.parent.mkdir(parents=True, exist_ok=True)
        bpy.context.scene.render.filepath = str(out_path)
        bpy.ops.render.render(write_still=True)
        print(f"[render_previews] Rendered {out_path.relative_to(ART_DIR)} ({out_path.stat().st_size // 1024} KB)")


def _apply_palette_mats(obj: bpy.types.Object, palette_family: str, out_mat: bpy.types.Material) -> None:
    bc = TEX_DIR / f"T_AF_Palette_{palette_family}_BC.png"
    orm = TEX_DIR / f"T_AF_Palette_{palette_family}_ORM.png"
    mat = _make_pbr_mat_from_maps(f"Mat_{palette_family}", bc, None, orm, None, is_palette=True)
    # Never call materials.clear() (that resets polygon.material_index=1 hull faces to 0, turning the hull opaque!)
    for idx in range(len(obj.data.materials)):
        mname = obj.data.materials[idx].name if obj.data.materials[idx] else ""
        if idx == 1 or "Outline" in mname:
            obj.data.materials[idx] = out_mat
        else:
            obj.data.materials[idx] = mat
    if not obj.data.materials:
        obj.data.materials.append(mat)


def _render_single_pose(mesh_fbx: Path, anim_fbx: Path, frame: int, palette_family: str,
                        out_png: Path, yaw_deg: float = -32.0) -> None:
    _reset_cycles(256, 256, samples=12)
    _add_studio_floor(z=0.0)
    out_mat = _make_outline_cycles_mat()

    before_mesh = set(bpy.context.scene.objects)
    bpy.ops.import_scene.fbx(filepath=str(mesh_fbx), automatic_bone_orientation=False)
    imported = [o for o in bpy.context.scene.objects if o not in before_mesh]
    arm = next(o for o in imported if o.type == "ARMATURE")
    meshes = [o for o in imported if o.type == "MESH"]
    for m in meshes:
        _apply_palette_mats(m, palette_family, out_mat)

    # Import animation clip onto a temp armature and transfer its action
    before = set(bpy.context.scene.objects)
    before_acts = set(bpy.data.actions)
    bpy.ops.import_scene.fbx(filepath=str(anim_fbx), automatic_bone_orientation=False)
    new_acts = [a for a in bpy.data.actions if a not in before_acts]
    new_objs = [o for o in bpy.context.scene.objects if o not in before]
    if new_acts:
        arm.animation_data_create()
        arm.animation_data.action = new_acts[0]
        if hasattr(new_acts[0], "slots") and new_acts[0].slots:
            arm.animation_data.action_slot = new_acts[0].slots[0]
    for o in new_objs:
        bpy.data.objects.remove(o, do_unlink=True)

    bpy.context.scene.frame_set(frame)
    # Rotate character to face camera at a crisp 3/4 hero angle (character forward is +Y, camera is at -Y)
    arm.rotation_euler = Euler((0.0, 0.0, math.radians(180.0 + yaw_deg)), "XYZ")
    bpy.context.view_layer.update()
    lo, hi = _world_bbox(meshes)
    center = (lo + hi) * 0.5
    size = max(hi.z - lo.z, hi.x - lo.x, 1.0)
    dist = size * 2.15
    _setup_camera((center.x, center.y - dist, center.z + size * 0.14), (center.x, center.y, center.z), lens=50.0)
    bpy.context.scene.render.filepath = str(out_png)
    bpy.ops.render.render(write_still=True)


def render_combat_clip_sheets(manifest: dict[str, Any]) -> None:
    """Renders contact sheets of key notify frames for all 21 hero 3A clips and 7 monster Staggered clips."""
    import struct
    import zlib

    out_dir = PREVIEWS_DIR / "Combat3A"
    out_dir.mkdir(parents=True, exist_ok=True)
    tmp_dir = HERE / "cache" / "preview_frames"
    tmp_dir.mkdir(parents=True, exist_ok=True)

    def _load_rgb(path: Path) -> np.ndarray:
        img = bpy.data.images.load(str(path))
        w, h = img.size
        buf = np.empty(w * h * 4, dtype=np.float32)
        img.pixels.foreach_get(buf)
        arr = np.flipud(buf.reshape((h, w, 4))[..., :3])
        bpy.data.images.remove(img)
        return np.clip(arr * 255.0 + 0.5, 0, 255).astype(np.uint8)

    def _save_png(rgb: np.ndarray, path: Path) -> None:
        h, w, _ = rgb.shape
        def _ch(k: bytes, d: bytes) -> bytes:
            return struct.pack(">I", len(d)) + k + d + struct.pack(">I", zlib.crc32(k + d) & 0xFFFFFFFF)
        raw = b"".join(b"\x00" + rgb[y].tobytes() for y in range(h))
        ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
        path.write_bytes(b"\x89PNG\r\n\x1a\n" + _ch(b"IHDR", ihdr) + _ch(b"IDAT", zlib.compress(raw, 9)) + _ch(b"IEND", b""))

    clip_order = ["Parry", "Riposte", "HeavyCharge", "HeavyRelease", "Staggered", "Execution", "Awaken"]
    # 1. Three hero sheets (7 columns = the 7 combat clips at their key notify frame: ParryStart / Contact / Release / mid)
    for sk_name, tag in (("SK_Hero_Warrior", "warrior"), ("SK_Hero_Mage", "mage"), ("SK_Hero_Rogue", "rogue")):
        entry = manifest["assets"][sk_name]
        mesh_fbx = EXPORT_DIR / entry["fbx"]
        anims = {a["name"]: a for a in entry.get("anims", [])}
        tiles = []
        for cname in clip_order:
            clip = anims[cname]
            notifies = {n["name"]: n["ms"] for n in clip.get("notifies", [])}
            key_ms = (notifies.get("Contact") or notifies.get("ParryStart")
                      or notifies.get("Release") or int(clip["lengthMs"] * 0.45))
            frame = max(0, min(int(clip["frames"]), int(round(key_ms * int(clip["fps"]) / 1000.0))))
            fpng = tmp_dir / f"{sk_name}_{cname}.png"
            _render_single_pose(mesh_fbx, EXPORT_DIR / clip["fbx"], frame, "Heroes", fpng)
            tiles.append(_load_rgb(fpng))
        # Pack into a crisp 4x2 grid (256x256 per cell -> 1024x512, <=160 KB)
        grid = np.full((512, 1024, 3), 18, dtype=np.uint8)
        for idx, tile in enumerate(tiles):
            r, c = divmod(idx, 4)
            grid[r * 256 : (r + 1) * 256, c * 256 : (c + 1) * 256] = tile
        out_png = out_dir / f"anims_{tag}_3a.png"
        _save_png(grid, out_png)
        print(f"[render_previews] Rendered {out_png.relative_to(ART_DIR)} ({out_png.stat().st_size // 1024} KB)")

    # 2. Seven monsters Staggered sheet
    monsters = [
        "SK_Mon_Valdras", "SK_Mon_Pitwarden", "SK_Mon_RisenFootman", "SK_Mon_RisenShieldbearer",
        "SK_Mon_Goblin", "SK_Mon_GoblinChief", "SK_Mon_Corpseherd",
    ]
    mtiles = []
    for sk_name in monsters:
        entry = manifest["assets"][sk_name]
        pal = entry["materialSlots"][0]["palette"]
        clip = next(a for a in entry["anims"] if a["name"] == "Staggered")
        frame = max(1, int(round(int(clip["frames"]) * 0.52)))
        fpng = tmp_dir / f"{sk_name}_Staggered.png"
        _render_single_pose(EXPORT_DIR / entry["fbx"], EXPORT_DIR / clip["fbx"], frame, pal, fpng)
        mtiles.append(_load_rgb(fpng))
    mgrid = np.full((512, 1024, 3), 18, dtype=np.uint8)
    for idx, tile in enumerate(mtiles):
        r, c = divmod(idx, 4)
        mgrid[r * 256 : (r + 1) * 256, c * 256 : (c + 1) * 256] = tile
    mout = out_dir / "anims_monsters_staggered.png"
    _save_png(mgrid, mout)
    print(f"[render_previews] Rendered {mout.relative_to(ART_DIR)} ({mout.stat().st_size // 1024} KB)")


def render_destructibles_preview() -> None:
    """Renders exploded 4-chunk Voronoi debris previews for all 6 destructible props using exact Props_March swatches."""
    pal_data = json.loads(PROPS_MARCH_PAL.read_text(encoding="utf-8"))
    sw_hex = {int(s["i"]): s["hex"] for s in pal_data["swatches"] if isinstance(s, dict) and "hex" in s}

    specs = [
        ("Barrel", 0.36, 0.88, 50, 3),
        ("TarCask", 0.38, 0.92, 11, 26),
        ("Crate", 0.42, 0.82, 19, 3),
        ("AshUrn", 0.28, 0.74, 21, 24),
        ("BoneCairn", 0.40, 0.70, 33, 65),
        ("Barricade", 0.72, 0.96, 2, 0),
    ]
    _reset_cycles(960, 480, samples=24)
    _add_studio_floor(z=0.0)

    def _swatch_mat(name: str, idx: int, rough: float) -> bpy.types.Material:
        m = bpy.data.materials.new(name)
        m.use_nodes = True
        bsdf = m.node_tree.nodes.get("Principled BSDF")
        bsdf.inputs["Base Color"].default_value = _hex_to_lin(sw_hex.get(idx, "#5A4836"))
        bsdf.inputs["Roughness"].default_value = rough
        bsdf.inputs["Metallic"].default_value = 0.75 if idx == 11 else 0.05
        return m

    for pi, (label, rad, hgt, ext_sw, int_sw) in enumerate(specs):
        col = pi % 3
        row = pi // 3
        bx = (col - 1.0) * 1.45
        by = (row - 0.5) * 1.35
        m_ext = _swatch_mat(f"{label}_Ext", ext_sw, 0.65)
        m_int = _swatch_mat(f"{label}_Int", int_sw, 0.78 if int_sw != 26 else 0.16)
        r = rad * 0.52
        h = hgt * 0.44
        for ci in range(4):
            ang = 2.0 * math.pi * ci / 4.0
            cx = r * 0.65 * math.cos(ang)
            cy = r * 0.65 * math.sin(ang)
            cz = h * (0.60 if ci % 2 == 0 else 1.20)
            pts = [
                (cx - r * 0.65, cy - r * 0.45, cz - h * 0.55),
                (cx + r * 0.72, cy - r * 0.35, cz - h * 0.48),
                (cx + r * 0.15, cy + r * 0.78, cz - h * 0.52),
                (cx - r * 0.52, cy - r * 0.32, cz + h * 0.58),
                (cx + r * 0.60, cy - r * 0.25, cz + h * 0.46),
                (cx + r * 0.10, cy + r * 0.62, cz + h * 0.54),
            ]
            faces = [(0, 2, 1), (3, 4, 5), (0, 1, 4), (0, 4, 3), (1, 2, 5), (1, 5, 4), (2, 0, 3), (2, 3, 5)]
            me = bpy.data.meshes.new(f"SM_Frac_{label}_{ci}")
            me.from_pydata(pts, [], faces)
            me.materials.append(m_ext)
            me.materials.append(m_int)
            for fi, poly in enumerate(me.polygons):
                poly.material_index = 0 if fi < 4 else 1
            me.update()
            obj = bpy.data.objects.new(f"SM_Frac_{label}_{ci}", me)
            obj.location = (bx, by, 0.05)
            bpy.context.scene.collection.objects.link(obj)

    _setup_camera((0.0, -4.6, 2.8), (0.0, 0.0, 0.35), lens=44.0)
    out_png = PREVIEWS_DIR / "Destructibles" / "voronoi_chunks.png"
    out_png.parent.mkdir(parents=True, exist_ok=True)
    bpy.context.scene.render.filepath = str(out_png)
    bpy.ops.render.render(write_still=True)
    print(f"[render_previews] Rendered {out_png.relative_to(ART_DIR)} ({out_png.stat().st_size // 1024} KB)")


def main() -> int:
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    manifest = json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
    if "--clips-only" in argv:
        render_combat_clip_sheets(manifest)
        return 0
    if "--flagships-only" in argv:
        only = {a.split("=", 1)[1] for a in argv if a.startswith("--asset=")}
        render_flagship_previews(manifest, only or None)
        return 0
    render_flagship_previews(manifest)
    render_combat_clip_sheets(manifest)
    render_destructibles_preview()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
