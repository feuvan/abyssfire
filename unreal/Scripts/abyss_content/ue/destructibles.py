"""UE 5.8 GeometryScripting Voronoi destructible debris chunk builder (`unreal/Scripts/abyss_content/ue/destructibles.py`).

Generates fractured debris static meshes under `/Game/Abyssfire/Meshes/Destructibles/` (`SM_Frac_<Prop>_0..3`)
for Chapter 1 destructible props (barrels, explosive tar casks, wooden crates, ash urns, bone cairns, barricades).

UV & Material Contract:
- Every destructible chunk binds `MI_AF_Toon_Props_March`, whose 256x256 palette atlas (`T_AF_Palette_Props_March_BC`)
  uses 16x16 nearest-filtered swatches with unused cells filled magenta (`#FF00FF`).
- All exterior faces collapse their UVs onto the exact swatch center of the prop's primary surface material (e.g.
  `camp.wood`, `camp.crate`, `camp.stone`), and interior fracture faces collapse onto the matching interior splinter/
  ash/pitch swatch — guaranteeing zero palette bleeding and zero magenta patches.

GeometryScripting Plane-Cut Orientation:
- `ApplyMeshPlaneCut` slices along the XY plane of `CutFrame` whose normal is **local +Z** (not +X). `_rotator_from_z`
  aligns local +Z of `cut_xf` exactly with each Voronoi bisector normal.
"""
from __future__ import annotations

import hashlib
import math
from dataclasses import dataclass
from typing import Any

import unreal

from .. import paths
from ..report import BuildReport
from .core import Editor

TAG_DESTRUCTIBLE = "AbyssDestructibleFingerprint"
DESTRUCTIBLE_VERSION = "voronoi-v3"
PALETTE_GRID = 16
BOX_UV_TILE_CM = 100.0


@dataclass(frozen=True)
class DestructibleSpec:
    prop_id: str
    asset_prefix: str
    shape: str                  # "cylinder" | "box" | "urn" | "cairn" | "barricade"
    radius_cm: float
    height_cm: float
    chunks: int
    material_instance: str      # MI_AF_Toon_Props_March etc.
    interior_roughness: float
    exterior_swatch: int        # Swatch index in Props_March.json (16x16 atlas)
    interior_swatch: int        # Interior fracture face swatch index in Props_March.json


# Exact verified swatch indices from unreal/Art/blender/palettes/Props_March.json:
# 0=camp.charred(#3A302A), 2=camp.timber(#5A4A3C), 3=camp.timber_end(#7A6A56), 11=camp.iron_dark(#26272B),
# 19=camp.crate(#4E4032), 21=camp.stone(#5E5C58), 24=camp.ash(#4A4542), 26=camp.water/pitch(#0E1012),
# 33=banner.bell/bone(#B8B0A0), 50=camp.wood(#5A4836), 65=ritual.ash(#8A847C)
DESTRUCTIBLE_SPECS: tuple[DestructibleSpec, ...] = (
    DestructibleSpec("barrel", "SM_Frac_Barrel", "cylinder", 36.0, 88.0, 4, "MI_AF_Toon_Props_March", 0.78, 50, 3),
    DestructibleSpec("tar_cask", "SM_Frac_TarCask", "cylinder", 38.0, 92.0, 4, "MI_AF_Toon_Props_March", 0.22, 11, 26),
    DestructibleSpec("crate", "SM_Frac_Crate", "box", 42.0, 82.0, 4, "MI_AF_Toon_Props_March", 0.80, 19, 3),
    DestructibleSpec("ash_urn", "SM_Frac_AshUrn", "urn", 28.0, 74.0, 4, "MI_AF_Toon_Props_March", 0.72, 21, 24),
    DestructibleSpec("bone_cairn", "SM_Frac_BoneCairn", "cairn", 40.0, 70.0, 4, "MI_AF_Toon_Props_March", 0.65, 33, 65),
    DestructibleSpec("barricade", "SM_Frac_Barricade", "barricade", 72.0, 96.0, 4, "MI_AF_Toon_Props_March", 0.76, 2, 0),
)


def swatch_uv(index: int, grid: int = PALETTE_GRID) -> tuple[float, float]:
    """DirectX/UE UV center (v=0 at top) for swatch `index` in a 16x16 palette atlas."""
    col = index % grid
    row = index // grid
    return (col + 0.5) / float(grid), (row + 0.5) / float(grid)


def box_project_uv(x: float, y: float, z: float, nx: float, ny: float, nz: float,
                   tile_cm: float = BOX_UV_TILE_CM) -> tuple[float, float]:
    """Consistent world-scaled triplanar box UV projection (100 cm = 1.0 UV) based on dominant face normal axis."""
    inv = 1.0 / max(tile_cm, 1e-4)
    ax, ay, az = abs(nx), abs(ny), abs(nz)
    if az >= ax and az >= ay:
        return x * inv, y * inv
    if ax >= ay:
        return y * inv, z * inv
    return x * inv, z * inv


def is_interior_cut_face(
    face_normal: tuple[float, float, float],
    cut_planes: list[tuple[tuple[float, float, float], tuple[float, float, float]]],
    cos_threshold: float = 0.985,
) -> bool:
    """True when `face_normal` aligns with any Voronoi plane-cut bisector normal (interior fracture cap)."""
    fx, fy, fz = face_normal
    fmag = math.sqrt(fx * fx + fy * fy + fz * fz)
    if fmag < 1e-8:
        return False
    fx, fy, fz = fx / fmag, fy / fmag, fz / fmag
    for _origin, (nx, ny, nz) in cut_planes:
        nmag = math.sqrt(nx * nx + ny * ny + nz * nz)
        if nmag < 1e-8:
            continue
        dot_abs = abs(fx * (nx / nmag) + fy * (ny / nmag) + fz * (nz / nmag))
        if dot_abs >= cos_threshold:
            return True
    return False


def rotator_from_z(nx: float, ny: float, nz: float) -> tuple[float, float, float]:
    """Returns UE `(roll, pitch, yaw)` in degrees whose rotated local +Z axis equals unit `(nx, ny, nz)`.

    In UE FRotationMatrix (roll=0): local +Z = (-sin(pitch)*cos(yaw), -sin(pitch)*sin(yaw), cos(pitch)).
    Setting pitch = -acos(nz), yaw = atan2(ny, nx) aligns local +Z exactly with (nx, ny, nz).
    """
    mag = math.sqrt(nx * nx + ny * ny + nz * nz)
    if mag < 1e-8:
        return (0.0, 0.0, 0.0)
    x, y, z = nx / mag, ny / mag, max(-1.0, min(1.0, nz / mag))
    theta = math.acos(z)
    pitch = -math.degrees(theta)
    yaw = math.degrees(math.atan2(y, x)) if (x * x + y * y) > 1e-12 else 0.0
    return (0.0, pitch, yaw)


def _fingerprint(spec: DestructibleSpec, chunk_idx: int) -> str:
    raw = (f"{DESTRUCTIBLE_VERSION}:{spec.prop_id}:{spec.asset_prefix}:{spec.shape}:"
           f"{spec.radius_cm:.2f}:{spec.height_cm:.2f}:{spec.chunks}:{chunk_idx}:{spec.material_instance}:"
           f"{spec.exterior_swatch}:{spec.interior_swatch}")
    return hashlib.sha256(raw.encode("utf-8")).hexdigest()


def _voronoi_plane_cuts(spec: DestructibleSpec, chunk_idx: int) -> list[tuple[tuple[float, float, float], tuple[float, float, float]]]:
    """Deterministic Voronoi cell half-space cut planes (origin_cm, normal) isolating shard `chunk_idx`."""
    angle_step = (2.0 * math.pi) / max(spec.chunks, 2)
    a0 = chunk_idx * angle_step + 0.17
    a1 = a0 + angle_step
    mid_z = spec.height_cm * (0.35 + 0.30 * ((chunk_idx % 2) * 0.7))
    planes = [
        ((0.0, 0.0, mid_z), (math.sin(a0), -math.cos(a0), 0.15)),
        ((0.0, 0.0, mid_z), (-math.sin(a1), math.cos(a1), -0.10)),
        ((0.0, 0.0, spec.height_cm * (0.52 if chunk_idx % 2 == 0 else 0.48)),
         (0.12 * math.cos(a0), 0.12 * math.sin(a0), 1.0 if chunk_idx % 2 == 0 else -1.0)),
    ]
    return planes


def _try_geometry_script_chunk(mesh: Any, spec: DestructibleSpec, chunk_idx: int) -> bool:
    """Attempts UE 5.8 GeometryScripting Voronoi plane-cut fracture into `mesh`; returns False if plugin unavailable."""
    prim_lib = getattr(unreal, "GeometryScriptLibrary_MeshPrimitiveFunctions", None)
    bool_lib = getattr(unreal, "GeometryScriptLibrary_MeshBooleanFunctions", None)
    sm_lib = getattr(unreal, "GeometryScriptLibrary_StaticMeshFunctions", None)
    uv_lib = getattr(unreal, "GeometryScriptLibrary_MeshUVFunctions", None)
    sel_lib = getattr(unreal, "GeometryScriptLibrary_MeshSelectionFunctions", None)
    dyn_cls = getattr(unreal, "DynamicMesh", None)
    if not (prim_lib and bool_lib and sm_lib and dyn_cls):
        return False
    try:
        dyn = dyn_cls()
        prim_opts = unreal.GeometryScriptPrimitiveOptions()
        xf = unreal.Transform()
        if spec.shape in ("cylinder", "urn"):
            prim_lib.append_cylinder(dyn, prim_opts, xf, spec.radius_cm, spec.height_cm, 12, 1, True)
        else:
            w = spec.radius_cm * (2.2 if spec.shape == "barricade" else 1.6)
            d = spec.radius_cm * (0.6 if spec.shape == "barricade" else 1.6)
            prim_lib.append_box(dyn, prim_opts, xf, w, d, spec.height_cm, 1, 1, 1)

        # Collapse exterior primitive UV0 onto the exact exterior swatch center before slicing
        u_ext, v_ext = swatch_uv(spec.exterior_swatch)
        u_int, v_int = swatch_uv(spec.interior_swatch)
        if uv_lib is not None and hasattr(uv_lib, "scale_mesh_uvs") and hasattr(uv_lib, "translate_mesh_uvs"):
            uv_lib.scale_mesh_uvs(dyn, 0, unreal.Vector2D(0.0, 0.0), unreal.Vector2D(0.0, 0.0))
            uv_lib.translate_mesh_uvs(dyn, 0, unreal.Vector2D(u_ext, v_ext))

        cut_opts = unreal.GeometryScriptMeshPlaneCutOptions()
        if hasattr(cut_opts, "fill_holes"):
            cut_opts.fill_holes = True
        math_lib = getattr(unreal, "MathLibrary", None)
        cuts = _voronoi_plane_cuts(spec, chunk_idx)
        for origin, normal in cuts:
            # ApplyMeshPlaneCut slices along CutFrame's local XY plane (normal = local +Z)
            if math_lib is not None and hasattr(math_lib, "make_rot_from_z"):
                rot = math_lib.make_rot_from_z(unreal.Vector(*normal))
            else:
                roll, pitch, yaw = rotator_from_z(*normal)
                rot = unreal.Rotator(roll, pitch, yaw)
            cut_xf = unreal.Transform(
                location=unreal.Vector(*origin),
                rotation=rot,
                scale=unreal.Vector(1.0, 1.0, 1.0),
            )
            bool_lib.apply_mesh_plane_cut(dyn, cut_xf, cut_opts)

        # Keep UV0 strictly swatch-collapsed (zero magenta bleed) while assigning interior fracture planes to
        # `interior_swatch` when UE 5.8 MeshSelectionFunctions + selection-aware UV transforms are present.
        if uv_lib is not None and hasattr(uv_lib, "scale_mesh_uvs") and hasattr(uv_lib, "translate_mesh_uvs"):
            uv_lib.scale_mesh_uvs(dyn, 0, unreal.Vector2D(0.0, 0.0), unreal.Vector2D(0.0, 0.0))
            uv_lib.translate_mesh_uvs(dyn, 0, unreal.Vector2D(u_ext, v_ext))
            if (sel_lib is not None and hasattr(sel_lib, "select_mesh_elements_by_normal_angle")
                    and hasattr(uv_lib, "translate_mesh_selection_uvs")):
                sel_type = getattr(unreal, "GeometryScriptMeshSelectionType", None)
                tri_type = getattr(sel_type, "TRIANGLES", None) if sel_type is not None else None
                du = u_int - u_ext
                dv = v_int - v_ext
                for _origin, normal in cuts:
                    for sign in (-1.0, 1.0):
                        try:
                            nvec = unreal.Vector(normal[0] * sign, normal[1] * sign, normal[2] * sign)
                            sel = sel_lib.select_mesh_elements_by_normal_angle(dyn, nvec, 4.0, tri_type)
                            uv_lib.translate_mesh_selection_uvs(dyn, 0, sel, unreal.Vector2D(du, dv))
                        except Exception:  # noqa: BLE001 - optional selection API per UE minor build
                            pass

            # Populate UV channel 1 with consistent world-scaled box projection (100 cm = 1.0 UV)
            if hasattr(uv_lib, "set_num_uv_sets") and hasattr(uv_lib, "set_mesh_uvs_from_box_projection"):
                try:
                    uv_lib.set_num_uv_sets(dyn, 2)
                    box_xf = unreal.Transform(
                        location=unreal.Vector(0.0, 0.0, 0.0),
                        rotation=unreal.Rotator(0.0, 0.0, 0.0),
                        scale=unreal.Vector(BOX_UV_TILE_CM, BOX_UV_TILE_CM, BOX_UV_TILE_CM),
                    )
                    box_opts = unreal.GeometryScriptRecomputeUVsOptions() if hasattr(
                        unreal, "GeometryScriptRecomputeUVsOptions") else None
                    if box_opts is not None:
                        uv_lib.set_mesh_uvs_from_box_projection(dyn, 1, box_xf, box_opts, 2)
                    else:
                        uv_lib.set_mesh_uvs_from_box_projection(dyn, 1, box_xf)
                except Exception:  # noqa: BLE001 - UV1 box projection is additive; keep UV0 intact
                    pass

        copy_opts = unreal.GeometryScriptCopyMeshToAssetOptions()
        target_lod = unreal.GeometryScriptMeshWriteLOD()
        sm_lib.copy_mesh_to_static_mesh(dyn, mesh, copy_opts, target_lod)
        return True
    except Exception:  # noqa: BLE001 - fall back to StaticMeshDescription shard builder
        return False


def _build_fallback_shard(mesh: Any, spec: DestructibleSpec, chunk_idx: int) -> None:
    """Builds a deterministic angular Voronoi debris shard via StaticMeshDescription with swatch-collapsed UV0
    (exterior vs interior fracture swatches) and uniform 100cm world-scaled box projection on UV1."""
    desc = unreal.StaticMesh.create_static_mesh_description(mesh)
    group = desc.create_polygon_group()
    desc.set_polygon_group_material_slot_name(group, spec.material_instance)

    ang = (2.0 * math.pi * chunk_idx) / max(spec.chunks, 1)
    r = spec.radius_cm * 0.52
    h = spec.height_cm * 0.44
    cx = r * 0.45 * math.cos(ang)
    cy = r * 0.45 * math.sin(ang)
    cz = h * (0.5 if chunk_idx % 2 == 0 else 1.25)

    # Irregular Voronoi wedge (6 vertices, 8 triangular faces: outer shell vs interior fracture planes)
    pts = [
        (cx - r * 0.65, cy - r * 0.45, cz - h * 0.55),
        (cx + r * 0.72, cy - r * 0.35, cz - h * 0.48),
        (cx + r * 0.15, cy + r * 0.78, cz - h * 0.52),
        (cx - r * 0.52, cy - r * 0.32, cz + h * 0.58),
        (cx + r * 0.60, cy - r * 0.25, cz + h * 0.46),
        (cx + r * 0.10, cy + r * 0.62, cz + h * 0.54),
    ]
    vids = []
    for px, py, pz in pts:
        v = desc.create_vertex()
        desc.set_vertex_position(v, unreal.Vector(px, py, pz))
        vids.append(v)

    u_ext, v_ext = swatch_uv(spec.exterior_swatch)
    u_int, v_int = swatch_uv(spec.interior_swatch)

    # First 4 tris = exterior prop faces; last 4 tris = interior Voronoi fracture planes
    tris = [
        ((0, 2, 1), (u_ext, v_ext)),
        ((3, 4, 5), (u_ext, v_ext)),
        ((0, 1, 4), (u_ext, v_ext)),
        ((0, 4, 3), (u_ext, v_ext)),
        ((1, 2, 5), (u_int, v_int)),
        ((1, 5, 4), (u_int, v_int)),
        ((2, 0, 3), (u_int, v_int)),
        ((2, 3, 5), (u_int, v_int)),
    ]
    for (a, b, c), (su, sv) in tris:
        tri_insts = []
        for idx in (a, b, c):
            vi = desc.create_vertex_instance(vids[idx])
            desc.set_vertex_instance_uv(vi, unreal.Vector2D(su, sv), 0)
            tri_insts.append(vi)
        desc.create_triangle(group, tri_insts)

    mesh.build_from_static_mesh_descriptions([desc], False, False)


ENGINE_BASE_MESH = "/Engine/BasicShapes/Plane"


def ensure_chunk(ed: Editor, spec: DestructibleSpec, chunk_idx: int, report: BuildReport, force: bool) -> Any:
    name = f"{spec.asset_prefix}_{chunk_idx}"
    pkg_path = f"{paths.DESTRUCTIBLES_DIR}/{name}"
    fp = _fingerprint(spec, chunk_idx)
    mesh = ed.load(pkg_path)
    created = mesh is None
    if not created and not force and ed.get_tag(mesh, TAG_DESTRUCTIBLE) == fp:
        report.asset(pkg_path, "StaticMesh", "unchanged", prop=spec.prop_id, chunk=chunk_idx)
        return mesh
    if mesh is not None and not created:
        # UE 5.8 BuildFromStaticMeshDescriptions asserts on an already-loaded runtime-built UStaticMesh when
        # -AllowCommandletRendering has initialized its FRenderResource; recreate from the template mesh cleanly.
        mesh = None
        ed.assets.delete_asset(pkg_path)
    if mesh is None:
        mesh = ed.assets.duplicate_asset(ENGINE_BASE_MESH, pkg_path)
        if mesh is None:
            report.error(f"destructibles: could not duplicate {ENGINE_BASE_MESH} to {pkg_path}")
            return None

    used_gs = _try_geometry_script_chunk(mesh, spec, chunk_idx)
    if not used_gs:
        _build_fallback_shard(mesh, spec, chunk_idx)

    # Populate UV channel 1 with consistent world-scaled 100cm = 1.0 box projection via StaticMeshEditorSubsystem
    # (keeps UV channel 0 strictly swatch-collapsed on Props_March exterior/interior swatches).
    if ed.smes is not None:
        try:
            num_uvs = int(ed.smes.get_num_uv_channels(mesh, 0))
            if num_uvs < 2:
                ed.smes.add_uv_channel(mesh, 0)
            ed.smes.generate_box_uv_channel(
                mesh, 0, 1,
                unreal.Vector(0.0, 0.0, 0.0),
                unreal.Rotator(0.0, 0.0, 0.0),
                unreal.Vector(BOX_UV_TILE_CM, BOX_UV_TILE_CM, BOX_UV_TILE_CM),
            )
        except Exception:  # noqa: BLE001 - optional UV1 helper in stripped/mock editors
            pass

    # Bind the prop's Stylized PBR material instance when already built
    mat = ed.load(f"{paths.INSTANCES_DIR}/{spec.material_instance}")
    if mat is not None:
        mesh.set_material(0, mat)

    ed.set_tag(mesh, TAG_DESTRUCTIBLE, fp)
    ed.save(mesh, force=True)
    report.asset(pkg_path, "StaticMesh", "created" if created else "rebuilt",
                 prop=spec.prop_id, chunk=chunk_idx, geometry_script=used_gs,
                 swatch_ext=spec.exterior_swatch, swatch_int=spec.interior_swatch)
    return mesh


def build_all(ed: Editor, report: BuildReport, force: bool = False) -> list[Any]:
    """Builds all Voronoi-fractured debris chunk meshes under /Game/Abyssfire/Meshes/Destructibles/."""
    ed.ensure_dir(paths.DESTRUCTIBLES_DIR)
    built: list[Any] = []
    for spec in DESTRUCTIBLE_SPECS:
        for i in range(spec.chunks):
            built.append(ensure_chunk(ed, spec, i, report, force))
    return built
