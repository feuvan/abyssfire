"""Immersive v0.40 Pure-Rust 3D Asset Forge Pack (7 Ley-Beast Pets + 7 Ch3-5 Bosses/Monsters + 2 Boss Weapons).

Zero-Blender, zero-external-dependency pipeline:
  `.sculta` -> `sculta` -> `hullyeah` (weld, fix_normals) -> `bonedry` (skeleton, skin, clips `.ue.glb`)
  -> pure-Python skinned GLB UV + inverted-hull `M_AF_Outline` post-processor
  -> pure-Python procedural dark-fantasy 256x256 PBR texture set (`BC`, `N`, `ORM`, `E`)
  -> deterministic registration into `unreal/Art/Export/manifest.json`.
"""
from __future__ import annotations

import json
import math
import struct
import tempfile
import zlib
from collections import defaultdict
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import rust_forge

ART_DIR = rust_forge.ART_DIR
SCULTA_DIR = rust_forge.SCULTA_DIR
EXPORT_DIR = rust_forge.EXPORT_DIR


# ---------------------------------------------------------------------------------------------------------------------
# Pure-Python Minimal PNG Writer (zero PIL/numpy dependency)
# ---------------------------------------------------------------------------------------------------------------------

def _png_chunk(tag: bytes, payload: bytes) -> bytes:
    crc = zlib.crc32(tag + payload) & 0xFFFFFFFF
    return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", crc)


def _write_rgb_png(path: Path, width: int, height: int, rows: list[bytes]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    raw = bytearray()
    for row in rows:
        raw.append(0)  # filter type 0 (None)
        raw.extend(row)
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)  # 8-bit RGB
    idat = zlib.compress(bytes(raw), level=6)
    png = b"\x89PNG\r\n\x1a\n" + _png_chunk(b"IHDR", ihdr) + _png_chunk(b"IDAT", idat) + _png_chunk(b"IEND", b"")
    path.write_bytes(png)


def _clamp8(v: float) -> int:
    return max(0, min(255, int(round(v * 255.0))))


def _hash2(x: int, y: int, seed: int) -> float:
    n = (x * 374761393 + y * 668265263 + seed * 1442695041) & 0xFFFFFFFF
    n = ((n ^ (n >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((n ^ (n >> 16)) & 0xFFFF) / 65535.0


def _lerp3(a: tuple[float, float, float], b: tuple[float, float, float], t: float) -> tuple[float, float, float]:
    u = max(0.0, min(1.0, t))
    return (a[0] + (b[0] - a[0]) * u, a[1] + (b[1] - a[1]) * u, a[2] + (b[2] - a[2]) * u)


@dataclass(frozen=True)
class PbrTheme:
    low_rgb: tuple[float, float, float]
    mid_rgb: tuple[float, float, float]
    high_rgb: tuple[float, float, float]
    accent_rgb: tuple[float, float, float]
    emissive_rgb: tuple[float, float, float]
    metallic: float
    roughness: float
    pattern: str  # "fur", "feathers", "scales", "iron", "chitin", "shroud"
    emissive_band: tuple[float, float] = (0.14, 0.30)  # V range (0=top, 1=bottom)


def write_pbr_texture_set(asset_name: str, tex_dir: Path, theme: PbrTheme, size: int = 256) -> dict[str, Any]:
    """Generate a cohesive dark-fantasy 256x256 PBR texture set (BC, N, ORM, E) in pure Python."""
    bc_name = f"T_AF_PBR_{asset_name}_BC"
    n_name = f"T_AF_PBR_{asset_name}_N"
    orm_name = f"T_AF_PBR_{asset_name}_ORM"
    e_name = f"T_AF_PBR_{asset_name}_E"

    seed = zlib.crc32(asset_name.encode("utf-8")) & 0xFFFF
    bc_rows: list[bytes] = []
    n_rows: list[bytes] = []
    orm_rows: list[bytes] = []
    e_rows: list[bytes] = []

    h_grid: list[list[float]] = [[0.0] * size for _ in range(size)]
    for y in range(size):
        v = y / max(1, size - 1)  # 0 = top/head, 1 = bottom/feet
        for x in range(size):
            u = x / max(1, size - 1)
            coarse = _hash2(x // 8, y // 8, seed)
            fine = _hash2(x // 2, y // 2, seed + 17)
            if theme.pattern == "fur":
                p = 0.5 + 0.35 * math.sin(u * 48.0 * math.pi + coarse * 3.0) * math.sin(v * 18.0 * math.pi)
            elif theme.pattern == "feathers":
                p = 0.5 + 0.4 * math.sin((u * 20.0 + (y // 16) * 0.5) * math.pi) * math.cos(v * 24.0 * math.pi)
            elif theme.pattern == "scales":
                p = 0.5 + 0.42 * math.cos(u * 26.0 * math.pi) * math.cos((v * 26.0 + (x // 10) * 0.5) * math.pi)
            elif theme.pattern == "iron":
                p = 0.45 + 0.35 * coarse + 0.20 * math.sin(v * 14.0 * math.pi)
            elif theme.pattern == "chitin":
                p = 0.5 + 0.45 * math.sin(v * 22.0 * math.pi) + 0.12 * (fine - 0.5)
            else:  # shroud
                p = 0.5 + 0.38 * math.sin(u * 18.0 * math.pi + v * 5.0) + 0.15 * (coarse - 0.5)
            h_grid[y][x] = max(0.0, min(1.0, p * 0.72 + fine * 0.28))

    eb_lo, eb_hi = theme.emissive_band
    for y in range(size):
        v = y / max(1, size - 1)
        bc_row = bytearray(size * 3)
        n_row = bytearray(size * 3)
        orm_row = bytearray(size * 3)
        e_row = bytearray(size * 3)
        ym = max(0, y - 1)
        yp = min(size - 1, y + 1)
        # Base vertical gradient: crown (v=0) -> mid (v=0.5) -> soiled lower (v=1.0)
        if v < 0.5:
            grad = _lerp3(theme.high_rgb, theme.mid_rgb, v * 2.0)
        else:
            grad = _lerp3(theme.mid_rgb, theme.low_rgb, (v - 0.5) * 2.0)
        # Subtle dark ground-contact AO near feet
        foot_ao = 0.68 + 0.32 * (1.0 - max(0.0, (v - 0.72) / 0.28))
        in_e_band = (eb_lo <= v <= eb_hi)

        for x in range(size):
            u = x / max(1, size - 1)
            h = h_grid[y][x]
            xm = (x - 1) % size
            xp = (x + 1) % size
            dx = (h_grid[y][xp] - h_grid[y][xm]) * 1.4
            dy = (h_grid[yp][x] - h_grid[ym][x]) * 1.4
            nz = 1.0
            nlen = math.sqrt(dx * dx + dy * dy + nz * nz)
            nx, ny, nz = (-dx / nlen) * 0.5 + 0.5, (-dy / nlen) * 0.5 + 0.5, (nz / nlen) * 0.5 + 0.5

            # Mix accent highlight along ridges
            ridge = max(0.0, (h - 0.58) * 1.6)
            col = _lerp3(grad, theme.accent_rgb, min(0.55, ridge))
            shade = (0.82 + 0.34 * h) * foot_ao

            # Emissive glow veins / eyes / cores
            em_mask = 0.0
            if in_e_band:
                band_center = 0.5 * (eb_lo + eb_hi)
                band_half = max(0.01, 0.5 * (eb_hi - eb_lo))
                bv = max(0.0, 1.0 - abs(v - band_center) / band_half)
                vein = 0.5 + 0.5 * math.sin(u * 12.0 * math.pi)
                em_mask = (bv ** 1.6) * (0.35 + 0.65 * (vein ** 2.0)) * (0.65 + 0.35 * h)
                col = _lerp3(col, theme.emissive_rgb, min(0.85, em_mask * 0.8))

            o = x * 3
            bc_row[o] = _clamp8(col[0] * shade)
            bc_row[o + 1] = _clamp8(col[1] * shade)
            bc_row[o + 2] = _clamp8(col[2] * shade)

            n_row[o] = _clamp8(nx)
            n_row[o + 1] = _clamp8(ny)
            n_row[o + 2] = _clamp8(nz)

            ao_val = max(0.25, min(1.0, (0.76 + 0.24 * h) * foot_ao))
            rough_val = max(0.18, min(0.95, theme.roughness + (0.5 - h) * 0.16))
            metal_val = max(0.0, min(1.0, theme.metallic + (h - 0.5) * 0.14))
            orm_row[o] = _clamp8(ao_val)
            orm_row[o + 1] = _clamp8(rough_val)
            orm_row[o + 2] = _clamp8(metal_val)

            e_row[o] = _clamp8(theme.emissive_rgb[0] * em_mask)
            e_row[o + 1] = _clamp8(theme.emissive_rgb[1] * em_mask)
            e_row[o + 2] = _clamp8(theme.emissive_rgb[2] * em_mask)

        bc_rows.append(bytes(bc_row))
        n_rows.append(bytes(n_row))
        orm_rows.append(bytes(orm_row))
        e_rows.append(bytes(e_row))

    _write_rgb_png(tex_dir / f"{bc_name}.png", size, size, bc_rows)
    _write_rgb_png(tex_dir / f"{n_name}.png", size, size, n_rows)
    _write_rgb_png(tex_dir / f"{orm_name}.png", size, size, orm_rows)
    _write_rgb_png(tex_dir / f"{e_name}.png", size, size, e_rows)

    return {
        "baseColor": {"file": f"Textures/{bc_name}.png", "name": bc_name, "srgb": True},
        "normal": {"file": f"Textures/{n_name}.png", "name": n_name, "srgb": False},
        "orm": {"file": f"Textures/{orm_name}.png", "name": orm_name, "srgb": False},
        "emissive": {"file": f"Textures/{e_name}.png", "name": e_name, "srgb": True},
        "size": size,
    }


# ---------------------------------------------------------------------------------------------------------------------
# Pure-Python Skinned `.ue.glb` UV + Inverted-Hull `M_AF_Outline` Post-Processor
# ---------------------------------------------------------------------------------------------------------------------

def enrich_skinned_glb(
    glb_path: Path,
    *,
    base_mat_name: str,
    width_cm: float = 1.4,
    outline_mat_name: str = "M_AF_Outline",
) -> dict[str, Any]:
    """Inject height-mapped `TEXCOORD_0` and a skinned Slot 1 (`M_AF_Outline`) inverted hull into a BoneDry `.ue.glb`,
    preserving 100% of skeletons, skins (`JOINTS_0`/`WEIGHTS_0`), inverseBindMatrices, nodes, and animations."""
    raw = glb_path.read_bytes()
    if len(raw) < 20 or raw[:4] != b"glTF":
        raise rust_forge.ForgeError(f"{glb_path}: not a valid binary glTF 2.0 file")
    jlen, jtype = struct.unpack_from("<II", raw, 12)
    if jtype != 0x4E4F534A:
        raise rust_forge.ForgeError(f"{glb_path}: missing JSON chunk")
    gltf = json.loads(raw[20:20 + jlen].decode("utf-8"))
    bin_off = 20 + jlen
    blen, btype = struct.unpack_from("<II", raw, bin_off)
    if btype != 0x004E4942:
        raise rust_forge.ForgeError(f"{glb_path}: missing BIN chunk")
    buf = bytearray(raw[bin_off + 8:bin_off + 8 + blen])
    while len(buf) % 4:
        buf.append(0)

    bvs: list[dict[str, Any]] = gltf.setdefault("bufferViews", [])
    accs: list[dict[str, Any]] = gltf.setdefault("accessors", [])

    def _append_vec3(data: list[tuple[float, float, float]], with_minmax: bool = False) -> int:
        while len(buf) % 4:
            buf.append(0)
        off = len(buf)
        mn = [float("inf")] * 3
        mx = [float("-inf")] * 3
        for x, y, z in data:
            buf.extend(struct.pack("<fff", x, y, z))
            if with_minmax:
                if x < mn[0]: mn[0] = x
                if y < mn[1]: mn[1] = y
                if z < mn[2]: mn[2] = z
                if x > mx[0]: mx[0] = x
                if y > mx[1]: mx[1] = y
                if z > mx[2]: mx[2] = z
        bv_i = len(bvs)
        bvs.append({"buffer": 0, "byteOffset": off, "byteLength": len(buf) - off, "target": 34962})
        acc: dict[str, Any] = {"bufferView": bv_i, "componentType": 5126, "count": len(data), "type": "VEC3"}
        if with_minmax:
            acc["min"] = mn
            acc["max"] = mx
        accs.append(acc)
        return len(accs) - 1

    def _append_vec2(data: list[tuple[float, float]]) -> int:
        while len(buf) % 4:
            buf.append(0)
        off = len(buf)
        for u, v in data:
            buf.extend(struct.pack("<ff", u, v))
        bv_i = len(bvs)
        bvs.append({"buffer": 0, "byteOffset": off, "byteLength": len(buf) - off, "target": 34962})
        accs.append({"bufferView": bv_i, "componentType": 5126, "count": len(data), "type": "VEC2"})
        return len(accs) - 1

    def _append_u32_idx(data: list[int]) -> int:
        while len(buf) % 4:
            buf.append(0)
        off = len(buf)
        for v in data:
            buf.extend(struct.pack("<I", v))
        bv_i = len(bvs)
        bvs.append({"buffer": 0, "byteOffset": off, "byteLength": len(buf) - off, "target": 34963})
        accs.append({"bufferView": bv_i, "componentType": 5125, "count": len(data), "type": "SCALAR",
                     "min": [0], "max": [max(data)]})
        return len(accs) - 1

    # Normalize materials to exactly 2 slots: [base_mat_name, outline_mat_name]
    gltf["materials"] = [
        {"name": base_mat_name, "pbrMetallicRoughness": {"metallicFactor": 0.25, "roughnessFactor": 0.65}},
        {"name": outline_mat_name, "pbrMetallicRoughness": {
            "baseColorFactor": [0.06, 0.05, 0.08, 1.0], "metallicFactor": 0.0, "roughnessFactor": 1.0,
        }},
    ]

    orig_bin = bytes(buf)
    total_toon_tris = 0
    all_pts: list[tuple[float, float, float]] = []
    width_m = max(0.0, float(width_cm)) * 0.01

    for mesh in gltf.get("meshes") or []:
        new_prims: list[dict[str, Any]] = []
        for prim in mesh.get("primitives") or []:
            attrs = dict(prim.get("attributes") or {})
            if "POSITION" not in attrs:
                new_prims.append(prim)
                continue
            pos0 = [(float(p[0]), float(p[1]), float(p[2])) for p in rust_forge._read_accessor(gltf, orig_bin, int(attrs["POSITION"]))]
            nrm0 = (
                [(float(n[0]), float(n[1]), float(n[2])) for n in rust_forge._read_accessor(gltf, orig_bin, int(attrs["NORMAL"]))]
                if "NORMAL" in attrs else [(0.0, 1.0, 0.0)] * len(pos0)
            )
            if "indices" in prim:
                idx0 = [int(t[0]) for t in rust_forge._read_accessor(gltf, orig_bin, int(prim["indices"]))]
            else:
                idx0 = list(range(len(pos0)))

            all_pts.extend(pos0)
            total_toon_tris += len(idx0) // 3

            # Compute cylindrical + height UVs in glTF Y-up meters (V=0 at top/head, V=1 at bottom/feet)
            ys = [p[1] for p in pos0]
            y_min, y_max = min(ys), max(ys)
            y_span = max(1e-4, y_max - y_min)
            cx = sum(p[0] for p in pos0) / max(1, len(pos0))
            cz = sum(p[2] for p in pos0) / max(1, len(pos0))
            uv0: list[tuple[float, float]] = []
            for p in pos0:
                ang = math.atan2(p[2] - cz, p[0] - cx)
                u = (ang / (2.0 * math.pi)) + 0.5
                v = 1.0 - ((p[1] - y_min) / y_span)
                uv0.append((max(0.0, min(1.0, u)), max(0.0, min(1.0, v))))
            uv_acc = _append_vec2(uv0)
            attrs["TEXCOORD_0"] = uv_acc
            prim["attributes"] = attrs
            prim["material"] = 0
            new_prims.append(prim)

            # Build skinned Slot 1 inverted hull sharing JOINTS_0 & WEIGHTS_0
            def _vkey(p: tuple[float, float, float]) -> tuple[int, int, int]:
                return (round(p[0] * 10000.0), round(p[1] * 10000.0), round(p[2] * 10000.0))

            acc_n: dict[tuple[int, int, int], list[float]] = defaultdict(lambda: [0.0, 0.0, 0.0])
            for t in range(0, len(idx0) - 2, 3):
                i0, i1, i2 = idx0[t], idx0[t + 1], idx0[t + 2]
                p0, p1, p2 = pos0[i0], pos0[i1], pos0[i2]
                e01 = (p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2])
                e02 = (p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2])
                cxn = e01[1] * e02[2] - e01[2] * e02[1]
                cyn = e01[2] * e02[0] - e01[0] * e02[2]
                czn = e01[0] * e02[1] - e01[1] * e02[0]
                flen = math.sqrt(cxn * cxn + cyn * cyn + czn * czn)
                if flen <= 1e-12:
                    continue
                fn = (cxn / flen, cyn / flen, czn / flen)
                for pt in (p0, p1, p2):
                    acc = acc_n[_vkey(pt)]
                    acc[0] += fn[0]
                    acc[1] += fn[1]
                    acc[2] += fn[2]

            smooth_n: dict[tuple[int, int, int], tuple[float, float, float]] = {}
            for k, v in acc_n.items():
                ln = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
                smooth_n[k] = (v[0] / ln, v[1] / ln, v[2] / ln) if ln > 1e-12 else (0.0, 1.0, 0.0)

            pos1: list[tuple[float, float, float]] = []
            nrm1: list[tuple[float, float, float]] = []
            for i, p in enumerate(pos0):
                sn = smooth_n.get(_vkey(p), nrm0[i])
                pos1.append((p[0] + sn[0] * width_m, p[1] + sn[1] * width_m, p[2] + sn[2] * width_m))
                nrm1.append(sn)
            idx1: list[int] = []
            for t in range(0, len(idx0) - 2, 3):
                idx1.extend((idx0[t], idx0[t + 2], idx0[t + 1]))

            outline_attrs = dict(attrs)
            outline_attrs["POSITION"] = _append_vec3(pos1, with_minmax=True)
            outline_attrs["NORMAL"] = _append_vec3(nrm1)
            outline_attrs["TEXCOORD_0"] = uv_acc
            new_prims.append({
                "attributes": outline_attrs,
                "indices": _append_u32_idx(idx1),
                "material": 1,
            })
        mesh["primitives"] = new_prims

    while len(buf) % 4:
        buf.append(0)
    gltf["buffers"][0]["byteLength"] = len(buf)

    jbytes = json.dumps(gltf, separators=(",", ":")).encode("utf-8")
    while len(jbytes) % 4:
        jbytes += b" "
    total_len = 12 + 8 + len(jbytes) + 8 + len(buf)
    header = struct.pack("<III", 0x46546C67, 2, total_len)
    jchunk = struct.pack("<II", len(jbytes), 0x4E4F534A) + jbytes
    bchunk = struct.pack("<II", len(buf), 0x004E4942) + bytes(buf)
    glb_path.write_bytes(header + jchunk + bchunk)

    # Convert glTF Y-up meters -> UE Z-up centimeters: (x, -z, y) * 100
    xs = [p[0] * 100.0 for p in all_pts] or [0.0]
    ys = [-p[2] * 100.0 for p in all_pts] or [0.0]
    zs = [p[1] * 100.0 for p in all_pts] or [0.0]
    height_cm = round(max(zs) - min(zs), 1)
    radius_cm = round(max(18.0, 0.45 * max(max(xs) - min(xs), max(ys) - min(ys))), 1)
    joints = len(gltf["skins"][0]["joints"]) if gltf.get("skins") else 4
    return {
        "toon_tris": total_toon_tris,
        "outline_tris": total_toon_tris,
        "bones": joints,
        "bounds_cm": {
            "min": [round(min(xs), 3), round(min(ys), 3), round(min(zs), 3)],
            "max": [round(max(xs), 3), round(max(ys), 3), round(max(zs), 3)],
        },
        "height_cm": height_cm,
        "blob_shadow_cm": radius_cm,
    }


# ---------------------------------------------------------------------------------------------------------------------
# Immersion Pack Asset Roster (7 Ley-Beast Pets + 7 Ch3-5 Bosses/Monsters + 2 Boss Weapons)
# ---------------------------------------------------------------------------------------------------------------------

@dataclass(frozen=True)
class CreatureSpec:
    asset_name: str
    short_name: str
    skeleton: str
    sculta_rel: str
    bd_rel: str
    game_ids: tuple[str, ...]
    display_en: str
    display_zh: str
    palette: str
    outline_class: str
    outline_px1080: float
    outline_width_cm: float
    flyer: bool
    hover_cm: float
    is_monster: bool
    theme: PbrTheme
    clips: tuple[tuple[str, str, float, bool], ...]  # (clip_name, bd_var, length_ms, loop)


PET_CLIPS = (
    ("Idle", "idle", 1000.0, True),
    ("Walk", "walk", 600.0, True),
    ("Attack01", "attack", 420.0, False),
    ("Cast01", "cast", 480.0, False),
    ("Hurt", "hurt", 300.0, False),
)

MONSTER_CLIPS = (
    ("Idle", "idle", 1300.0, True),
    ("Walk", "walk", 900.0, True),
    ("Attack01", "attack", 750.0, False),
    ("Cast01", "cast", 850.0, False),
    ("Hurt", "hurt", 350.0, False),
    ("Death", "death", 900.0, False),
)

CREATURES: tuple[CreatureSpec, ...] = (
    # ---- 7 Missing Ley-Beast Pets ----
    CreatureSpec(
        asset_name="SK_Pet_StormWolf", short_name="Pet_StormWolf", skeleton="SKEL_Pet_StormWolf",
        sculta_rel="pets/pet_storm_wolf.sculta", bd_rel="pets/pet_storm_wolf.bd",
        game_ids=("pet_storm_wolf", "beast_pet_storm_wolf"),
        display_en="Storm Wolf", display_zh="\u96f7\u72fc",
        palette="Pets", outline_class="small_monster", outline_px1080=2.5, outline_width_cm=1.1,
        flyer=False, hover_cm=0.0, is_monster=False, clips=PET_CLIPS,
        theme=PbrTheme(
            low_rgb=(0.14, 0.17, 0.24), mid_rgb=(0.30, 0.40, 0.56), high_rgb=(0.58, 0.72, 0.88),
            accent_rgb=(0.82, 0.92, 1.0), emissive_rgb=(0.45, 0.82, 1.0),
            metallic=0.16, roughness=0.64, pattern="fur", emissive_band=(0.12, 0.28),
        ),
    ),
    CreatureSpec(
        asset_name="SK_Pet_Owl", short_name="Pet_Owl", skeleton="SKEL_Pet_Owl",
        sculta_rel="pets/pet_owl.sculta", bd_rel="pets/pet_owl.bd",
        game_ids=("pet_owl", "beast_pet_owl"),
        display_en="Ash-Feather Owl", display_zh="\u7070\u7fbd\u732b\u5934\u9e70",
        palette="Pets", outline_class="small_monster", outline_px1080=2.5, outline_width_cm=1.0,
        flyer=True, hover_cm=46.0, is_monster=False, clips=PET_CLIPS,
        theme=PbrTheme(
            low_rgb=(0.18, 0.16, 0.18), mid_rgb=(0.42, 0.36, 0.33), high_rgb=(0.66, 0.58, 0.52),
            accent_rgb=(0.86, 0.78, 0.66), emissive_rgb=(1.0, 0.72, 0.22),
            metallic=0.06, roughness=0.74, pattern="feathers", emissive_band=(0.14, 0.26),
        ),
    ),
    CreatureSpec(
        asset_name="SK_Pet_Cat", short_name="Pet_Cat", skeleton="SKEL_Pet_Cat",
        sculta_rel="pets/pet_cat.sculta", bd_rel="pets/pet_cat.bd",
        game_ids=("pet_cat", "beast_pet_cat"),
        display_en="Shadow Cat", display_zh="\u6697\u5f71\u732b",
        palette="Pets", outline_class="small_monster", outline_px1080=2.4, outline_width_cm=0.9,
        flyer=False, hover_cm=0.0, is_monster=False, clips=PET_CLIPS,
        theme=PbrTheme(
            low_rgb=(0.07, 0.06, 0.10), mid_rgb=(0.15, 0.13, 0.21), high_rgb=(0.28, 0.24, 0.36),
            accent_rgb=(0.48, 0.42, 0.58), emissive_rgb=(1.0, 0.78, 0.24),
            metallic=0.14, roughness=0.56, pattern="fur", emissive_band=(0.16, 0.28),
        ),
    ),
    CreatureSpec(
        asset_name="SK_Pet_JadeTortoise", short_name="Pet_JadeTortoise", skeleton="SKEL_Pet_JadeTortoise",
        sculta_rel="pets/pet_jade_tortoise.sculta", bd_rel="pets/pet_jade_tortoise.bd",
        game_ids=("pet_jade_tortoise", "beast_pet_jade_tortoise"),
        display_en="Jade Tortoise", display_zh="\u7fe1\u7fe0\u7075\u9f9f",
        palette="Pets", outline_class="small_monster", outline_px1080=2.5, outline_width_cm=1.1,
        flyer=False, hover_cm=0.0, is_monster=False, clips=PET_CLIPS,
        theme=PbrTheme(
            low_rgb=(0.16, 0.20, 0.16), mid_rgb=(0.18, 0.50, 0.38), high_rgb=(0.34, 0.74, 0.56),
            accent_rgb=(0.68, 0.94, 0.78), emissive_rgb=(0.30, 0.96, 0.68),
            metallic=0.30, roughness=0.40, pattern="scales", emissive_band=(0.18, 0.44),
        ),
    ),
    CreatureSpec(
        asset_name="SK_Pet_Dragon", short_name="Pet_Dragon", skeleton="SKEL_Pet_Dragon",
        sculta_rel="pets/pet_dragon.sculta", bd_rel="pets/pet_dragon.bd",
        game_ids=("pet_dragon", "beast_pet_dragon"),
        display_en="Ember Drake", display_zh="\u70ec\u706b\u5e7c\u9f99",
        palette="Pets", outline_class="small_monster", outline_px1080=2.6, outline_width_cm=1.1,
        flyer=True, hover_cm=48.0, is_monster=False, clips=PET_CLIPS,
        theme=PbrTheme(
            low_rgb=(0.24, 0.08, 0.08), mid_rgb=(0.58, 0.16, 0.12), high_rgb=(0.82, 0.34, 0.16),
            accent_rgb=(0.98, 0.68, 0.30), emissive_rgb=(1.0, 0.44, 0.10),
            metallic=0.36, roughness=0.42, pattern="scales", emissive_band=(0.16, 0.34),
        ),
    ),
    CreatureSpec(
        asset_name="SK_Pet_Phoenix", short_name="Pet_Phoenix", skeleton="SKEL_Pet_Phoenix",
        sculta_rel="pets/pet_phoenix.sculta", bd_rel="pets/pet_phoenix.bd",
        game_ids=("pet_phoenix", "beast_pet_phoenix"),
        display_en="Ash Phoenix", display_zh="\u7070\u71ec\u51e4\u51f0",
        palette="Pets", outline_class="small_monster", outline_px1080=2.6, outline_width_cm=1.1,
        flyer=True, hover_cm=50.0, is_monster=False, clips=PET_CLIPS,
        theme=PbrTheme(
            low_rgb=(0.48, 0.14, 0.06), mid_rgb=(0.92, 0.38, 0.10), high_rgb=(1.0, 0.74, 0.24),
            accent_rgb=(1.0, 0.92, 0.54), emissive_rgb=(1.0, 0.56, 0.14),
            metallic=0.22, roughness=0.36, pattern="feathers", emissive_band=(0.10, 0.42),
        ),
    ),
    CreatureSpec(
        asset_name="SK_Pet_VoidButterfly", short_name="Pet_VoidButterfly", skeleton="SKEL_Pet_VoidButterfly",
        sculta_rel="pets/pet_void_butterfly.sculta", bd_rel="pets/pet_void_butterfly.bd",
        game_ids=("pet_void_butterfly", "beast_pet_void_butterfly"),
        display_en="Void Butterfly", display_zh="\u865a\u7a7a\u5e7d\u8776",
        palette="Pets", outline_class="small_monster", outline_px1080=2.4, outline_width_cm=0.9,
        flyer=True, hover_cm=52.0, is_monster=False, clips=PET_CLIPS,
        theme=PbrTheme(
            low_rgb=(0.16, 0.08, 0.26), mid_rgb=(0.48, 0.18, 0.76), high_rgb=(0.76, 0.44, 0.98),
            accent_rgb=(0.94, 0.76, 1.0), emissive_rgb=(0.78, 0.36, 1.0),
            metallic=0.28, roughness=0.34, pattern="feathers", emissive_band=(0.18, 0.52),
        ),
    ),
    # ---- 7 Bespoke Ch3-5 Bosses, Mini-Bosses & Enemies ----
    CreatureSpec(
        asset_name="SK_Mon_Gorm", short_name="Mon_Gorm", skeleton="SKEL_Mon_Gorm",
        sculta_rel="monsters/mon_gorm.sculta", bd_rel="monsters/mon_gorm.bd",
        game_ids=("mountain_troll", "mon_mountain_troll", "miniboss_iron_guardian", "sub_mine_guardian"),
        display_en="Gorm, the Unforged", display_zh="\u672a\u953b\u8005\u6208\u59c6",
        palette="Monsters_March", outline_class="monster", outline_px1080=3.0, outline_width_cm=1.8,
        flyer=False, hover_cm=0.0, is_monster=True, clips=MONSTER_CLIPS,
        theme=PbrTheme(
            low_rgb=(0.14, 0.12, 0.12), mid_rgb=(0.30, 0.25, 0.23), high_rgb=(0.48, 0.40, 0.36),
            accent_rgb=(0.76, 0.56, 0.38), emissive_rgb=(1.0, 0.38, 0.08),
            metallic=0.72, roughness=0.44, pattern="iron", emissive_band=(0.24, 0.44),
        ),
    ),
    CreatureSpec(
        asset_name="SK_Mon_Helia", short_name="Mon_Helia", skeleton="SKEL_Mon_Helia",
        sculta_rel="monsters/mon_helia.sculta", bd_rel="monsters/mon_helia.bd",
        game_ids=("phoenix", "mon_phoenix"),
        display_en="Helia, the Unquenched Pyre", display_zh="\u4e0d\u7184\u706b\u68fa\u8d6b\u4e3d\u4e9a",
        palette="Monsters_March", outline_class="monster", outline_px1080=3.0, outline_width_cm=1.7,
        flyer=True, hover_cm=42.0, is_monster=True, clips=MONSTER_CLIPS,
        theme=PbrTheme(
            low_rgb=(0.42, 0.14, 0.08), mid_rgb=(0.88, 0.36, 0.12), high_rgb=(1.0, 0.78, 0.34),
            accent_rgb=(1.0, 0.94, 0.68), emissive_rgb=(1.0, 0.52, 0.12),
            metallic=0.32, roughness=0.32, pattern="feathers", emissive_band=(0.08, 0.46),
        ),
    ),
    CreatureSpec(
        asset_name="SK_Mon_Sandworm", short_name="Mon_Sandworm", skeleton="SKEL_Mon_Sandworm",
        sculta_rel="monsters/mon_sandworm.sculta", bd_rel="monsters/mon_sandworm.bd",
        game_ids=("sandworm", "mon_sandworm"),
        display_en="Salt-Dune Sandworm", display_zh="\u76d0\u4e18\u6c99\u866b",
        palette="Monsters_March", outline_class="monster", outline_px1080=3.0, outline_width_cm=1.6,
        flyer=False, hover_cm=0.0, is_monster=True, clips=MONSTER_CLIPS,
        theme=PbrTheme(
            low_rgb=(0.36, 0.28, 0.20), mid_rgb=(0.64, 0.52, 0.38), high_rgb=(0.84, 0.74, 0.58),
            accent_rgb=(0.94, 0.88, 0.76), emissive_rgb=(0.95, 0.42, 0.16),
            metallic=0.14, roughness=0.72, pattern="chitin", emissive_band=(0.06, 0.20),
        ),
    ),
    CreatureSpec(
        asset_name="SK_Mon_RiftGrub", short_name="Mon_RiftGrub", skeleton="SKEL_Mon_RiftGrub",
        sculta_rel="monsters/mon_rift_grub.sculta", bd_rel="monsters/mon_rift_grub.bd",
        game_ids=("imp", "mon_imp", "dungeon_shade"),
        display_en="Rift-Grub", display_zh="\u88c2\u9699\u5c0f\u9b3c",
        palette="Monsters_March", outline_class="monster", outline_px1080=2.8, outline_width_cm=1.3,
        flyer=True, hover_cm=36.0, is_monster=True, clips=MONSTER_CLIPS,
        theme=PbrTheme(
            low_rgb=(0.14, 0.07, 0.20), mid_rgb=(0.34, 0.14, 0.46), high_rgb=(0.56, 0.26, 0.68),
            accent_rgb=(0.82, 0.50, 0.94), emissive_rgb=(0.88, 0.26, 0.98),
            metallic=0.22, roughness=0.52, pattern="chitin", emissive_band=(0.14, 0.32),
        ),
    ),
    CreatureSpec(
        asset_name="SK_Mon_Keening", short_name="Mon_Keening", skeleton="SKEL_Mon_Keening",
        sculta_rel="monsters/mon_keening.sculta", bd_rel="monsters/mon_keening.bd",
        game_ids=("succubus", "mon_succubus", "miniboss_sand_wraith", "sub_altar_keeper"),
        display_en="The Keening", display_zh="\u54ed\u4e27\u8005",
        palette="Monsters_March", outline_class="monster", outline_px1080=3.0, outline_width_cm=1.5,
        flyer=True, hover_cm=22.0, is_monster=True, clips=MONSTER_CLIPS,
        theme=PbrTheme(
            low_rgb=(0.18, 0.10, 0.20), mid_rgb=(0.52, 0.22, 0.42), high_rgb=(0.80, 0.56, 0.68),
            accent_rgb=(0.94, 0.78, 0.86), emissive_rgb=(0.98, 0.32, 0.66),
            metallic=0.18, roughness=0.46, pattern="shroud", emissive_band=(0.12, 0.28),
        ),
    ),
    CreatureSpec(
        asset_name="SK_Mon_Hierarch", short_name="Mon_Hierarch", skeleton="SKEL_Mon_Hierarch",
        sculta_rel="monsters/mon_hierarch.sculta", bd_rel="monsters/mon_hierarch.bd",
        game_ids=("miniboss_void_herald", "mon_void_herald", "dungeon_mid_boss"),
        display_en="The Hierarch", display_zh="\u865a\u7a7a\u4f7f\u5f92",
        palette="Monsters_March", outline_class="monster", outline_px1080=3.0, outline_width_cm=1.7,
        flyer=False, hover_cm=0.0, is_monster=True, clips=MONSTER_CLIPS,
        theme=PbrTheme(
            low_rgb=(0.12, 0.06, 0.18), mid_rgb=(0.28, 0.12, 0.38), high_rgb=(0.56, 0.28, 0.66),
            accent_rgb=(0.88, 0.72, 0.42), emissive_rgb=(0.82, 0.34, 1.0),
            metallic=0.44, roughness=0.42, pattern="shroud", emissive_band=(0.12, 0.34),
        ),
    ),
    CreatureSpec(
        asset_name="SK_Mon_Kassanor", short_name="Mon_Kassanor", skeleton="SKEL_Mon_Kassanor",
        sculta_rel="monsters/mon_kassanor.sculta", bd_rel="monsters/mon_kassanor.bd",
        game_ids=("dungeon_abyss_lord", "mon_dungeon_abyss_lord"),
        display_en="Kassanor, Abyssal Sovereign", display_zh="\u6df1\u6e0a\u541b\u738b\u00b7\u5361\u8428\u8bfa",
        palette="Monsters_March", outline_class="monster", outline_px1080=3.0, outline_width_cm=1.8,
        flyer=False, hover_cm=0.0, is_monster=True, clips=MONSTER_CLIPS,
        theme=PbrTheme(
            low_rgb=(0.08, 0.06, 0.14), mid_rgb=(0.20, 0.12, 0.30), high_rgb=(0.44, 0.28, 0.62),
            accent_rgb=(0.86, 0.70, 0.36), emissive_rgb=(0.76, 0.28, 1.0),
            metallic=0.80, roughness=0.32, pattern="iron", emissive_band=(0.06, 0.26),
        ),
    ),
)

STATIC_WEAPONS: tuple[tuple[str, str, tuple[str, ...], PbrTheme], ...] = (
    (
        "SM_MonWeapon_AnvilMaul",
        "weapons/anvil_maul.sculta",
        ("mon_weapon_anvil_maul",),
        PbrTheme(
            low_rgb=(0.14, 0.12, 0.12), mid_rgb=(0.28, 0.24, 0.22), high_rgb=(0.46, 0.38, 0.32),
            accent_rgb=(0.82, 0.56, 0.32), emissive_rgb=(1.0, 0.36, 0.08),
            metallic=0.88, roughness=0.38, pattern="iron", emissive_band=(0.14, 0.32),
        ),
    ),
    (
        "SM_MonWeapon_KassanorBlade",
        "weapons/kassanor_blade.sculta",
        ("mon_weapon_kassanor_blade",),
        PbrTheme(
            low_rgb=(0.12, 0.08, 0.20), mid_rgb=(0.26, 0.16, 0.40), high_rgb=(0.56, 0.34, 0.78),
            accent_rgb=(0.88, 0.72, 0.42), emissive_rgb=(0.78, 0.32, 1.0),
            metallic=0.90, roughness=0.28, pattern="iron", emissive_band=(0.10, 0.45),
        ),
    ),
)


def _standard_sockets(height_cm: float, is_monster: bool) -> list[dict[str, Any]]:
    sockets = [
        {"bone": "root", "name": "fx_feet", "relLocCm": [0.0, 0.0, 0.0], "relRotDeg": [0, 0, 0],
         "restLocCm": [0.0, 0.0, 0.0]},
        {"bone": "root", "name": "fx_chest", "relLocCm": [0.0, 0.0, round(height_cm * 0.50, 1)], "relRotDeg": [0, 0, 0],
         "restLocCm": [0.0, 0.0, round(height_cm * 0.50, 1)]},
        {"bone": "root", "name": "fx_head", "relLocCm": [0.0, 0.0, round(height_cm * 0.88, 1)], "relRotDeg": [0, 0, 0],
         "restLocCm": [0.0, 0.0, round(height_cm * 0.88, 1)]},
        {"bone": "root", "name": "fx_overhead", "relLocCm": [0.0, 0.0, round(height_cm + 34.0, 1)], "relRotDeg": [0, 0, 0],
         "restLocCm": [0.0, 0.0, round(height_cm + 34.0, 1)]},
    ]
    if is_monster:
        sockets.append({
            "bone": "root", "name": "fx_elite", "relLocCm": [0.0, 0.0, round(height_cm + 52.0, 1)], "relRotDeg": [0, 0, 0],
            "restLocCm": [0.0, 0.0, round(height_cm + 52.0, 1)],
        })
    return sockets


def build_immersion_pack(export_dir: Path | None = None) -> dict[str, Any]:
    """Forge all 7 missing ley-beast pets, 7 Ch3-5 bosses/enemies, and 2 boss weapons via Pure-Rust 3D Forge."""
    export_dir = export_dir or EXPORT_DIR
    manifest_path = export_dir / "manifest.json"
    char_dir = export_dir / "Characters"
    weap_dir = export_dir / "Weapons"
    tex_dir = export_dir / "Textures"
    char_dir.mkdir(parents=True, exist_ok=True)
    weap_dir.mkdir(parents=True, exist_ok=True)
    tex_dir.mkdir(parents=True, exist_ok=True)

    manifest_data = json.loads(manifest_path.read_text(encoding="utf-8"))
    assets_map: dict[str, Any] = manifest_data.setdefault("assets", {})

    # Claim all new gameIds cleanly so superseded placeholders no longer hold duplicate gameIds.
    claimed_gids: set[str] = set()
    for spec in CREATURES:
        claimed_gids.update(spec.game_ids)
    for _, _, gids, _ in STATIC_WEAPONS:
        claimed_gids.update(gids)

    new_names = {s.asset_name for s in CREATURES} | {w[0] for w in STATIC_WEAPONS}
    for existing_name, entry in assets_map.items():
        if existing_name in new_names or not isinstance(entry, dict):
            continue
        old_gids = entry.get("gameIds")
        if isinstance(old_gids, list):
            filtered = [g for g in old_gids if g not in claimed_gids]
            if len(filtered) != len(old_gids):
                entry["gameIds"] = filtered

    summary: dict[str, Any] = {"creatures": [], "weapons": []}

    for spec in CREATURES:
        sculta_path = SCULTA_DIR / spec.sculta_rel
        bd_path = SCULTA_DIR / spec.bd_rel
        out_ue_glb = char_dir / f"{spec.asset_name}.ue.glb"
        base_mat = f"MI_AF_PBR_{spec.asset_name}"

        with tempfile.TemporaryDirectory(prefix=f"abyss_pack_{spec.short_name}_") as tmp:
            tdir = Path(tmp)
            raw_mesh = tdir / "raw.glb"
            cond_mesh = tdir / "cond.glb"
            rust_forge.forge_static(sculta_path, raw_mesh, max_hulls=0, strict=True, condition=False)
            # Weld & clean normals via hullyeah without changing scale or splitting single part
            hullyeah = rust_forge.require_tool("hullyeah")
            rust_forge._run(
                [str(hullyeah), "eval", "--in", str(raw_mesh), "--glb", str(cond_mesh), "-e", "| weld(eps=1e-4) | fix_normals()"],
                cwd=sculta_path.parent,
            )

            # 1. Base skeletal mesh `.ue.glb`
            sk_res = rust_forge.forge_skeletal(
                bd_path, out_ue_glb, in_glb=cond_mesh, strict=False, deny_warnings=False,
            )
            # Clean bonedry retarget sidecar out of Export/Characters/
            retarget_sidecar = char_dir / f"{spec.asset_name}.ue_retarget_map.json"
            if retarget_sidecar.is_file():
                retarget_sidecar.unlink()

            # 2. Standalone per-clip `.ue.glb` animations
            clip_vars = {f"A_{spec.short_name}_{cname}": bd_var for cname, bd_var, _, _ in spec.clips}
            rust_forge.forge_skeletal_clips(
                bd_path, clip_vars, char_dir, in_glb=cond_mesh, strict=False, deny_warnings=False,
            )
            for clip_asset in clip_vars:
                sc = char_dir / f"{clip_asset}.ue_retarget_map.json"
                if sc.is_file():
                    sc.unlink()

        # 3. Enrich base `.ue.glb` with UVs + skinned Slot 1 `M_AF_Outline`
        mesh_info = enrich_skinned_glb(
            out_ue_glb, base_mat_name=base_mat, width_cm=spec.outline_width_cm,
        )
        # 4. Generate bespoke 256x256 dark-fantasy PBR textures
        pbr_textures = write_pbr_texture_set(spec.asset_name, tex_dir, spec.theme, size=256)

        anims_list: list[dict[str, Any]] = []
        for cname, _, fallback_length_ms, is_loop in spec.clips:
            clip_asset = f"A_{spec.short_name}_{cname}"
            clip_path = char_dir / f"{clip_asset}.ue.glb"
            length_ms = fallback_length_ms
            if clip_path.is_file():
                craw = clip_path.read_bytes()
                if craw.startswith(b"glTF") and len(craw) >= 20:
                    cjlen = struct.unpack_from("<I", craw, 12)[0]
                    cgltf = json.loads(craw[20:20 + cjlen].decode("utf-8"))
                    caccs = cgltf.get("accessors") or []
                    t_lo, t_hi = None, None
                    for anim in cgltf.get("animations") or []:
                        for smp in anim.get("samplers") or []:
                            inp = smp.get("input")
                            if isinstance(inp, int) and 0 <= inp < len(caccs):
                                mn = caccs[inp].get("min")
                                mx = caccs[inp].get("max")
                                if mn and mx:
                                    t_lo = float(mn[0]) if t_lo is None else min(t_lo, float(mn[0]))
                                    t_hi = float(mx[0]) if t_hi is None else max(t_hi, float(mx[0]))
                    if t_lo is not None and t_hi is not None and t_hi > t_lo:
                        length_ms = round((t_hi - t_lo) * 1000.0, 2)
            frames = max(6, int(round(length_ms / 1000.0 * 30.0)))
            clip_entry: dict[str, Any] = {
                "asset": clip_asset,
                "glb": f"Characters/{clip_asset}.ue.glb",
                "fps": 30,
                "frames": frames,
                "lengthMs": length_ms,
                "loop": is_loop,
                "name": cname,
                "notifies": [],
            }
            if cname == "Walk":
                clip_entry["refSpeedCmS"] = 360.0
            elif cname == "Attack01":
                contact = round(length_ms * 0.55, 1)
                clip_entry["contactMs"] = contact
                clip_entry["notifies"] = [{"ms": contact, "name": "Contact"}]
            elif cname == "Cast01":
                release = round(length_ms * 0.50, 1)
                clip_entry["releaseMs"] = release
                clip_entry["notifies"] = [{"ms": release, "name": "Release"}]
            anims_list.append(clip_entry)

        entry_dict: dict[str, Any] = {
            "anims": anims_list,
            "attachments": [],
            "blobShadowRadiusCm": mesh_info["blob_shadow_cm"],
            "bones": mesh_info["bones"],
            "boundsCm": mesh_info["bounds_cm"],
            "category": "Characters",
            "displayName": {"en": spec.display_en, "zh-CN": spec.display_zh},
            "family": f"immersion.{spec.short_name.lower()}",
            "flyer": spec.flyer,
            "forge": "rust:sculta+hullyeah+bonedry",
            "gameIds": list(spec.game_ids),
            "glb": f"Characters/{spec.asset_name}.ue.glb",
            "heightCm": mesh_info["height_cm"],
            "hoverCm": spec.hover_cm,
            "kind": "SkeletalMesh",
            "lods": [],
            "materialSlots": [
                {"index": 0, "name": base_mat, "palette": spec.palette, "parent": "M_AF_StylizedPBR"},
                {
                    "class": spec.outline_class, "index": 1, "name": "M_AF_Outline",
                    "outlineMix": 0.4, "outlinePx1080": spec.outline_px1080,
                    "palette": spec.palette, "parent": "M_AF_Outline", "widthCm": spec.outline_width_cm,
                },
            ],
            "outline": {
                "class": spec.outline_class, "outlinePx1080": spec.outline_px1080, "widthCm": spec.outline_width_cm,
            },
            "pbrTextures": pbr_textures,
            "scale": 1.0,
            "skeleton": spec.skeleton,
            "sockets": _standard_sockets(mesh_info["height_cm"], spec.is_monster),
            "triangles": {"toon": mesh_info["toon_tris"], "outline": mesh_info["outline_tris"]},
        }
        assets_map[spec.asset_name] = entry_dict
        summary["creatures"].append({
            "asset": spec.asset_name,
            "gameIds": list(spec.game_ids),
            "tris": mesh_info["toon_tris"],
            "bones": mesh_info["bones"],
            "heightCm": mesh_info["height_cm"],
            "clips": len(anims_list),
            "bonedry_ms": round(sk_res.bonedry_ms, 1),
        })

    # Forge static boss weapons
    for asset_name, sculta_rel, gids, theme in STATIC_WEAPONS:
        sculta_path = SCULTA_DIR / sculta_rel
        rel_glb = f"Weapons/{asset_name}.glb"
        out_glb = export_dir / rel_glb
        base_mat = f"MI_AF_PBR_{asset_name}"
        res = rust_forge.forge_static(sculta_path, out_glb, max_hulls=0, strict=True, condition=True)
        outline_info = rust_forge.add_outline_hull_to_glb(
            out_glb, width_cm=1.3, base_mat_name=base_mat, outline_mat_name="M_AF_Outline", mesh_name=asset_name,
        )
        pbr_textures = write_pbr_texture_set(asset_name, tex_dir, theme, size=256)
        assets_map[asset_name] = {
            "boundsCm": outline_info["bounds_cm"],
            "category": "Weapons",
            "forge": "rust:sculta+hullyeah",
            "gameIds": list(gids),
            "glb": rel_glb,
            "heightCm": outline_info["height_cm"],
            "kind": "StaticMesh",
            "lods": [],
            "materialSlots": [
                {"index": 0, "name": base_mat, "palette": "Weapons", "parent": "M_AF_StylizedPBR"},
                {
                    "class": "weapon", "index": 1, "name": "M_AF_Outline",
                    "outlineMix": 0.4, "outlinePx1080": 2.4,
                    "palette": "Weapons", "parent": "M_AF_Outline", "widthCm": 1.3,
                },
            ],
            "outline": {"class": "weapon", "outlinePx1080": 2.4, "widthCm": 1.3},
            "pbrTextures": pbr_textures,
            "scale": 1.0,
            "sockets": [],
            "triangles": {"toon": outline_info["toon_tris"], "outline": outline_info["outline_tris"]},
        }
        summary["weapons"].append({
            "asset": asset_name,
            "tris": outline_info["toon_tris"],
            "heightCm": outline_info["height_cm"],
            "sculta_ms": round(res.sculta_ms, 1),
        })

    manifest_path.write_text(json.dumps(manifest_data, indent=1, sort_keys=True, ensure_ascii=True) + "\n", encoding="utf-8")
    return summary
