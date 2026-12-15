"""Abyssfire Pure-Rust 3D Asset Forge (`sculta` + `hullyeah` + `bonedry`).

Zero-Blender, zero-GPU headless asset authoring pipeline for Unreal Engine 5.8:
  * Static assets:   `.sculta` -> `sculta` (B-rep/polyhedral .glb) -> `hullyeah` (weld, UV pack, SDF-AO/ORM, UCX hulls)
  * Skeletal assets: `.bd` (+ optional Sculta `.glb` weapon/armor parts) -> `bonedry` (`.ue.glb` with cm scale,
                     `SOCKET_*` sockets, swing-twist baking, and embedded `UAnimSequence` clips)

Usage:
  python3 unreal/Art/pipeline/rust_forge.py --check
  python3 unreal/Art/pipeline/rust_forge.py --demo
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import time
from collections import defaultdict
from dataclasses import dataclass
from pathlib import Path
from typing import Any

PIPELINE_DIR = Path(__file__).resolve().parent
ART_DIR = PIPELINE_DIR.parent
SCULTA_DIR = ART_DIR / "sculta"
EXPORT_DIR = ART_DIR / "Export"
PREVIEW_DIR = ART_DIR / "Previews" / "RustForge"

DEFAULT_BIN_DIRS = (
    Path.home() / ".local" / "bin",
    Path.home() / ".cargo" / "bin",
    Path("/opt/homebrew/bin"),
    Path("/usr/local/bin"),
)


class ForgeError(RuntimeError):
    """Raised when sculta, hullyeah, or bonedry fails evaluation or strict linting."""


def find_tool(name: str) -> Path | None:
    """Locate a Rust 3D Forge binary in env override, PATH, or standard user bin dirs."""
    env_key = f"AF_{name.upper()}_BIN"
    if env_val := os.environ.get(env_key):
        p = Path(env_val).expanduser()
        if p.is_file() and os.access(p, os.X_OK):
            return p
    if found := shutil.which(name):
        return Path(found)
    for d in DEFAULT_BIN_DIRS:
        cand = d / name
        if cand.is_file() and os.access(cand, os.X_OK):
            return cand
    return None


def require_tool(name: str) -> Path:
    p = find_tool(name)
    if p is None:
        raise ForgeError(
            f"Required Rust 3D Forge tool `{name}` not found. "
            f"Run `unreal/Scripts/setup_3a_forge.sh --with-rust-forge` to install it."
        )
    return p


def _run(cmd: list[str], *, cwd: Path | None = None) -> tuple[subprocess.CompletedProcess[str], float]:
    t0 = time.perf_counter()
    proc = subprocess.run(cmd, cwd=str(cwd) if cwd else None, capture_output=True, text=True)
    elapsed_ms = (time.perf_counter() - t0) * 1000.0
    if proc.returncode != 0:
        detail = (proc.stderr or proc.stdout or "").strip()
        raise ForgeError(f"Command failed (exit {proc.returncode}): {' '.join(cmd)}\n{detail}")
    return proc, elapsed_ms


def check_toolchain() -> dict[str, Any]:
    """Verify sculta, hullyeah, and bonedry (including bonedry-ue addon) availability."""
    info: dict[str, Any] = {}
    for tool in ("sculta", "hullyeah", "bonedry"):
        path = find_tool(tool)
        if path is None:
            info[tool] = {"available": False, "path": None, "version": None}
            continue
        proc = subprocess.run([str(path), "--version"], capture_output=True, text=True)
        ver = (proc.stdout or proc.stderr).strip().splitlines()[0] if (proc.stdout or proc.stderr) else ""
        entry: dict[str, Any] = {"available": proc.returncode == 0, "path": str(path), "version": ver}
        if tool == "bonedry" and proc.returncode == 0:
            ap = subprocess.run([str(path), "addons"], capture_output=True, text=True)
            if ap.returncode == 0:
                try:
                    addons = json.loads(ap.stdout)
                    entry["ue_addon"] = any(a.get("id") == "bonedry-ue" for a in addons)
                except json.JSONDecodeError:
                    entry["ue_addon"] = False
        info[tool] = entry
    return info


@dataclass
class StaticForgeResult:
    out_glb: Path
    preview_png: Path | None
    hullyeah_preview_png: Path | None
    orm_png: Path | None
    sculta_ms: float
    hullyeah_ms: float
    bytes_size: int
    sha256: str
    inspect: dict[str, Any]


def forge_static(
    script: Path,
    out_glb: Path,
    *,
    preview_png: Path | None = None,
    hullyeah_preview_png: Path | None = None,
    orm_png: Path | None = None,
    target_tris: int | None = None,
    max_hulls: int = 6,
    bake_res: int = 512,
    strict: bool = True,
    condition: bool = True,
) -> StaticForgeResult:
    """Author a watertight static `.glb` via `sculta` and optionally condition it via `hullyeah`."""
    sculta = require_tool("sculta")
    hullyeah = require_tool("hullyeah") if condition else None
    out_glb.parent.mkdir(parents=True, exist_ok=True)
    if preview_png:
        preview_png.parent.mkdir(parents=True, exist_ok=True)
    if hullyeah_preview_png:
        hullyeah_preview_png.parent.mkdir(parents=True, exist_ok=True)
    if orm_png:
        orm_png.parent.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(prefix="abyss_sculta_") as tmp:
        raw_glb = Path(tmp) / "raw.glb" if condition else out_glb
        cmd = [str(sculta), "eval", "--scene", "--out", str(raw_glb), str(script)]
        if strict:
            cmd.insert(2, "--strict")
        _, sculta_ms = _run(cmd, cwd=script.parent)

        if preview_png:
            _run([str(sculta), "render", "--scene", "--out", str(preview_png), str(script)], cwd=script.parent)

        hullyeah_ms = 0.0
        if condition and hullyeah is not None:
            ops = [
                "weld(eps=1e-4)",
                "fix_normals()",
            ]
            if target_tris and target_tris > 0:
                ops.append(f"decimate(tris={int(target_tris)})")
            ops.append("uv_pack(angle=45, margin=0.01)")
            if orm_png:
                ops.append(f'bake_maps(res={int(bake_res)}, samples=16, ao="sdf")')
            if max_hulls > 0:
                ops.append(f"decompose(max_hulls={int(max_hulls)}, concavity=0.08, max_verts=32)")
            pipe_expr = "| " + " | ".join(ops)

            hcmd = [
                str(hullyeah),
                "eval",
                "--in", str(raw_glb),
                "--glb", str(out_glb),
                "-e", pipe_expr,
            ]
            if strict:
                hcmd.append("--strict")
            if orm_png:
                hcmd.extend(["--orm-map", str(orm_png)])
            if hullyeah_preview_png:
                hcmd.extend(["--render", str(hullyeah_preview_png)])
            _, hullyeah_ms = _run(hcmd, cwd=script.parent)

    inspect_data: dict[str, Any] = {}
    if hullyeah is not None:
        iproc = subprocess.run([str(hullyeah), "inspect", "--json", str(out_glb)], capture_output=True, text=True)
        if iproc.returncode == 0:
            try:
                inspect_data = json.loads(iproc.stdout)
            except json.JSONDecodeError:
                pass

    raw_bytes = out_glb.read_bytes()
    return StaticForgeResult(
        out_glb=out_glb,
        preview_png=preview_png if (preview_png and preview_png.is_file()) else None,
        hullyeah_preview_png=hullyeah_preview_png if (hullyeah_preview_png and hullyeah_preview_png.is_file()) else None,
        orm_png=orm_png if (orm_png and orm_png.is_file()) else None,
        sculta_ms=sculta_ms,
        hullyeah_ms=hullyeah_ms,
        bytes_size=len(raw_bytes),
        sha256=hashlib.sha256(raw_bytes).hexdigest(),
        inspect=inspect_data,
    )


@dataclass
class SkeletalForgeResult:
    out_glb: Path
    preview_png: Path | None
    bonedry_ms: float
    bytes_size: int
    sha256: str


def forge_skeletal(
    script: Path,
    out_ue_glb: Path,
    *,
    in_glb: Path | None = None,
    preview_png: Path | None = None,
    strict: bool = True,
    deny_warnings: bool = True,
) -> SkeletalForgeResult:
    """Author a UE 5-ready `.ue.glb` (skeleton, skinning, `SOCKET_*`, animations) via `bonedry`."""
    bonedry = require_tool("bonedry")
    out_ue_glb.parent.mkdir(parents=True, exist_ok=True)
    if preview_png:
        preview_png.parent.mkdir(parents=True, exist_ok=True)

    cmd = [str(bonedry), "eval"]
    if strict:
        cmd.append("--strict")
    if deny_warnings:
        cmd.append("--deny-warnings")
    if in_glb is not None:
        cmd.extend(["--in", str(in_glb)])
    cmd.extend(["--out", str(out_ue_glb)])
    if preview_png is not None:
        cmd.extend(["--out", str(preview_png)])
    cmd.append(str(script))

    _, bonedry_ms = _run(cmd, cwd=script.parent)
    raw_bytes = out_ue_glb.read_bytes()
    return SkeletalForgeResult(
        out_glb=out_ue_glb,
        preview_png=preview_png if (preview_png and preview_png.is_file()) else None,
        bonedry_ms=bonedry_ms,
        bytes_size=len(raw_bytes),
        sha256=hashlib.sha256(raw_bytes).hexdigest(),
    )


def forge_skeletal_clips(
    base_script: Path,
    clip_vars: dict[str, str],
    out_dir: Path,
    *,
    in_glb: Path | None = None,
    strict: bool = True,
    deny_warnings: bool = True,
) -> dict[str, SkeletalForgeResult]:
    """Export one `.ue.glb` per named clip variable in a BoneDry script so UE 5.8 Interchange binds each clip
    to its own `UAnimSequence` asset on the shared `USkeleton` (matching Abyssfire's `A_<Family>_<Clip>` contract)."""
    src = base_script.read_text(encoding="utf-8")
    # Strip trailing `pack = pack_clips(...)` if present so each clip exports standalone.
    lines = src.splitlines()
    trimmed: list[str] = []
    for line in lines:
        if line.strip().startswith("pack = pack_clips("):
            break
        trimmed.append(line)
    base_body = "\n".join(trimmed).rstrip() + "\n"

    results: dict[str, SkeletalForgeResult] = {}
    with tempfile.TemporaryDirectory(prefix="abyss_bd_clips_") as tmp:
        tmp_dir = Path(tmp)
        for asset_name, var_name in clip_vars.items():
            clip_bd = tmp_dir / f"{asset_name}.bd"
            clip_bd.write_text(
                base_body + f"\n_out = {var_name} | lint(swept_collision=false)\n",
                encoding="utf-8",
            )
            results[asset_name] = forge_skeletal(
                clip_bd,
                out_dir / f"{asset_name}.ue.glb",
                in_glb=in_glb,
                strict=strict,
                deny_warnings=deny_warnings,
            )
    return results


# ---------------------------------------------------------------------------------------------------------------------
# Zero-dependency Pure-Python GLB Inverted-Hull Outline Post-Processor (replaces legacy Blender `kit/outline.py`)
# ---------------------------------------------------------------------------------------------------------------------
_GLTF_COMP_FMT = {
    5120: ("b", 1),  # BYTE
    5121: ("B", 1),  # UNSIGNED_BYTE
    5122: ("h", 2),  # SHORT
    5123: ("H", 2),  # UNSIGNED_SHORT
    5125: ("I", 4),  # UNSIGNED_INT
    5126: ("f", 4),  # FLOAT
}
_GLTF_TYPE_COUNT = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}


def _read_accessor(gltf: dict[str, Any], bin_data: bytes, acc_idx: int) -> list[tuple[float, ...]]:
    acc = gltf["accessors"][acc_idx]
    bv = gltf["bufferViews"][acc["bufferView"]]
    fmt_char, comp_sz = _GLTF_COMP_FMT[acc["componentType"]]
    ncomp = _GLTF_TYPE_COUNT[acc["type"]]
    count = int(acc["count"])
    stride = int(bv.get("byteStride") or (comp_sz * ncomp))
    base = int(bv.get("byteOffset", 0)) + int(acc.get("byteOffset", 0))
    st = struct.Struct("<" + fmt_char * ncomp)
    out: list[tuple[float, ...]] = []
    for i in range(count):
        out.append(st.unpack_from(bin_data, base + i * stride))
    return out


def _mat4_mul(a: list[float], b: list[float]) -> list[float]:
    # Column-major 4x4 (glTF convention)
    out = [0.0] * 16
    for c in range(4):
        for r in range(4):
            out[c * 4 + r] = sum(a[k * 4 + r] * b[c * 4 + k] for k in range(4))
    return out


def _node_local_mat4(node: dict[str, Any]) -> list[float]:
    if "matrix" in node:
        return [float(x) for x in node["matrix"]]
    tx, ty, tz = [float(x) for x in node.get("translation", (0.0, 0.0, 0.0))]
    qx, qy, qz, qw = [float(x) for x in node.get("rotation", (0.0, 0.0, 0.0, 1.0))]
    sx, sy, sz = [float(x) for x in node.get("scale", (1.0, 1.0, 1.0))]
    xx, yy, zz = qx * qx, qy * qy, qz * qz
    xy, xz, yz = qx * qy, qx * qz, qy * qz
    wx, wy, wz = qw * qx, qw * qy, qw * qz
    return [
        (1.0 - 2.0 * (yy + zz)) * sx, (2.0 * (xy + wz)) * sx, (2.0 * (xz - wy)) * sx, 0.0,
        (2.0 * (xy - wz)) * sy, (1.0 - 2.0 * (xx + zz)) * sy, (2.0 * (yz + wx)) * sy, 0.0,
        (2.0 * (xz + wy)) * sz, (2.0 * (yz - wx)) * sz, (1.0 - 2.0 * (xx + yy)) * sz, 0.0,
        tx, ty, tz, 1.0,
    ]


def _xform_pt(m: list[float], p: tuple[float, float, float]) -> tuple[float, float, float]:
    x, y, z = p
    return (
        m[0] * x + m[4] * y + m[8] * z + m[12],
        m[1] * x + m[5] * y + m[9] * z + m[13],
        m[2] * x + m[6] * y + m[10] * z + m[14],
    )


def _xform_dir(m: list[float], n: tuple[float, float, float]) -> tuple[float, float, float]:
    x, y, z = n
    rx = m[0] * x + m[4] * y + m[8] * z
    ry = m[1] * x + m[5] * y + m[9] * z
    rz = m[2] * x + m[6] * y + m[10] * z
    ln = math.sqrt(rx * rx + ry * ry + rz * rz)
    return (rx / ln, ry / ln, rz / ln) if ln > 1e-12 else (0.0, 1.0, 0.0)


def add_outline_hull_to_glb(
    glb_path: Path,
    *,
    width_cm: float = 1.3,
    base_mat_name: str = "MI_AF_StylizedPBR",
    outline_mat_name: str = "M_AF_Outline",
    mesh_name: str | None = None,
) -> dict[str, Any]:
    """Post-process a static `.glb` in pure Python to match Abyssfire's 2-slot outline contract:
      * Slot 0 (`base_mat_name`): flattened visual mesh (skipping `UCX_*` collision nodes), original UVs & normals.
      * Slot 1 (`outline_mat_name`): inverted-winding hull pushed outward by `width_cm` along welded
        angle-weighted smooth outward normals (exact match to legacy `kit/outline.py` & UE `M_AF_Outline` WPO).
    Returns telemetry dict `{toon_tris, outline_tris, bounds_cm}` (UE Z-up cm).
    """
    raw = glb_path.read_bytes()
    if len(raw) < 20 or raw[:4] != b"glTF":
        raise ForgeError(f"{glb_path} is not a valid binary glTF 2.0 (.glb)")
    jlen, jtype = struct.unpack_from("<II", raw, 12)
    if jtype != 0x4E4F534A:
        raise ForgeError(f"{glb_path}: missing JSON chunk")
    gltf = json.loads(raw[20:20 + jlen].decode("utf-8"))
    bin_off = 20 + jlen
    blen, btype = struct.unpack_from("<II", raw, bin_off)
    if btype != 0x004E4942:
        raise ForgeError(f"{glb_path}: missing BIN chunk")
    bin_data = raw[bin_off + 8:bin_off + 8 + blen]

    nodes = gltf.get("nodes") or []
    meshes = gltf.get("meshes") or []
    ident = [1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0]

    # Collect world transforms for all scene nodes
    child_set: set[int] = set()
    for nd in nodes:
        for ch in nd.get("children") or []:
            child_set.add(int(ch))
    roots = [i for i in range(len(nodes)) if i not in child_set]

    visual_instances: list[tuple[int, list[float]]] = []

    def walk(idx: int, parent_m: list[float]) -> None:
        nd = nodes[idx]
        nm = str(nd.get("name") or "")
        if nm.startswith("UCX_") or "_LOD" in nm:
            return
        wm = _mat4_mul(parent_m, _node_local_mat4(nd))
        if "mesh" in nd:
            visual_instances.append((int(nd["mesh"]), wm))
        for ch in nd.get("children") or []:
            walk(int(ch), wm)

    for r in roots:
        walk(r, ident)
    if not visual_instances:
        for mi in range(len(meshes)):
            visual_instances.append((mi, ident))

    # Flatten all visual geometry into Slot 0 buffers
    pos0: list[tuple[float, float, float]] = []
    nrm0: list[tuple[float, float, float]] = []
    uv0: list[tuple[float, float]] = []
    idx0: list[int] = []

    for mesh_idx, wm in visual_instances:
        for prim in meshes[mesh_idx].get("primitives") or []:
            attrs = prim.get("attributes") or {}
            if "POSITION" not in attrs:
                continue
            p_raw = _read_accessor(gltf, bin_data, int(attrs["POSITION"]))
            n_raw = _read_accessor(gltf, bin_data, int(attrs["NORMAL"])) if "NORMAL" in attrs else None
            u_raw = _read_accessor(gltf, bin_data, int(attrs["TEXCOORD_0"])) if "TEXCOORD_0" in attrs else None
            base_v = len(pos0)
            for i, p in enumerate(p_raw):
                pos0.append(_xform_pt(wm, (float(p[0]), float(p[1]), float(p[2]))))
                if n_raw is not None:
                    n = n_raw[i]
                    nrm0.append(_xform_dir(wm, (float(n[0]), float(n[1]), float(n[2]))))
                else:
                    nrm0.append((0.0, 1.0, 0.0))
                if u_raw is not None:
                    u = u_raw[i]
                    uv0.append((float(u[0]), float(u[1])))
                else:
                    uv0.append((0.0, 0.0))
            if "indices" in prim:
                raw_i = _read_accessor(gltf, bin_data, int(prim["indices"]))
                for t in raw_i:
                    idx0.append(base_v + int(t[0]))
            else:
                for i in range(len(p_raw)):
                    idx0.append(base_v + i)

    if len(idx0) < 3:
        raise ForgeError(f"{glb_path}: no visual triangles found for outline hull")

    # Compute angle-weighted welded smooth outward normals per unique 3D vertex coordinate
    acc_n: dict[tuple[int, int, int], list[float]] = defaultdict(lambda: [0.0, 0.0, 0.0])

    def _vkey(p: tuple[float, float, float]) -> tuple[int, int, int]:
        return (round(p[0] * 10000.0), round(p[1] * 10000.0), round(p[2] * 10000.0))

    for t in range(0, len(idx0) - 2, 3):
        i0, i1, i2 = idx0[t], idx0[t + 1], idx0[t + 2]
        p0, p1, p2 = pos0[i0], pos0[i1], pos0[i2]
        e01 = (p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2])
        e02 = (p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2])
        cx = e01[1] * e02[2] - e01[2] * e02[1]
        cy = e01[2] * e02[0] - e01[0] * e02[2]
        cz = e01[0] * e02[1] - e01[1] * e02[0]
        fn_len = math.sqrt(cx * cx + cy * cy + cz * cz)
        if fn_len <= 1e-12:
            continue
        fn = (cx / fn_len, cy / fn_len, cz / fn_len)
        tri_pts = (p0, p1, p2)
        for c_idx in range(3):
            pa = tri_pts[c_idx]
            pb = tri_pts[(c_idx + 1) % 3]
            pc = tri_pts[(c_idx + 2) % 3]
            va = (pb[0] - pa[0], pb[1] - pa[1], pb[2] - pa[2])
            vb = (pc[0] - pa[0], pc[1] - pa[1], pc[2] - pa[2])
            la = math.sqrt(va[0] * va[0] + va[1] * va[1] + va[2] * va[2])
            lb = math.sqrt(vb[0] * vb[0] + vb[1] * vb[1] + vb[2] * vb[2])
            if la <= 1e-12 or lb <= 1e-12:
                continue
            cos_a = max(-1.0, min(1.0, (va[0] * vb[0] + va[1] * vb[1] + va[2] * vb[2]) / (la * lb)))
            ang = math.acos(cos_a)
            k = _vkey(pa)
            acc = acc_n[k]
            acc[0] += fn[0] * ang
            acc[1] += fn[1] * ang
            acc[2] += fn[2] * ang

    smooth_n: dict[tuple[int, int, int], tuple[float, float, float]] = {}
    for k, v in acc_n.items():
        ln = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
        smooth_n[k] = (v[0] / ln, v[1] / ln, v[2] / ln) if ln > 1e-12 else (0.0, 1.0, 0.0)

    # Build Slot 1 (inverted hull): push outward by width_m along smooth outward normal, flip winding
    width_m = max(0.0, float(width_cm)) * 0.01
    pos1: list[tuple[float, float, float]] = []
    nrm1: list[tuple[float, float, float]] = []
    uv1: list[tuple[float, float]] = []
    for i, p in enumerate(pos0):
        sn = smooth_n.get(_vkey(p), nrm0[i])
        pos1.append((p[0] + sn[0] * width_m, p[1] + sn[1] * width_m, p[2] + sn[2] * width_m))
        nrm1.append(sn)  # custom outward smooth normal for UE M_AF_Outline WPO
        uv1.append(uv0[i])
    idx1: list[int] = []
    for t in range(0, len(idx0) - 2, 3):
        idx1.extend((idx0[t], idx0[t + 2], idx0[t + 1]))  # inverted winding

    # Pack binary buffer (4-byte aligned chunks)
    buf = bytearray()
    bvs: list[dict[str, Any]] = []
    accs: list[dict[str, Any]] = []

    def _add_vec3(data: list[tuple[float, float, float]], with_minmax: bool = False) -> int:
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
        a: dict[str, Any] = {"bufferView": bv_i, "componentType": 5126, "count": len(data), "type": "VEC3"}
        if with_minmax:
            a["min"] = mn
            a["max"] = mx
        accs.append(a)
        return len(accs) - 1

    def _add_vec2(data: list[tuple[float, float]]) -> int:
        while len(buf) % 4:
            buf.append(0)
        off = len(buf)
        for u, v in data:
            buf.extend(struct.pack("<ff", u, v))
        bv_i = len(bvs)
        bvs.append({"buffer": 0, "byteOffset": off, "byteLength": len(buf) - off, "target": 34962})
        accs.append({"bufferView": bv_i, "componentType": 5126, "count": len(data), "type": "VEC2"})
        return len(accs) - 1

    def _add_idx(data: list[int]) -> int:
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

    p0_acc = _add_vec3(pos0, with_minmax=True)
    n0_acc = _add_vec3(nrm0)
    u0_acc = _add_vec2(uv0)
    i0_acc = _add_idx(idx0)

    p1_acc = _add_vec3(pos1, with_minmax=True)
    n1_acc = _add_vec3(nrm1)
    u1_acc = _add_vec2(uv1)
    i1_acc = _add_idx(idx1)

    while len(buf) % 4:
        buf.append(0)

    mname = mesh_name or glb_path.stem
    out_gltf = {
        "asset": {"version": "2.0", "generator": "Abyssfire RustForge (sculta+hullyeah+outline)"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"name": mname, "mesh": 0}],
        "materials": [
            {"name": base_mat_name, "pbrMetallicRoughness": {"metallicFactor": 0.2, "roughnessFactor": 0.7}},
            {"name": outline_mat_name, "pbrMetallicRoughness": {"baseColorFactor": [0.06, 0.05, 0.08, 1.0],
                                                                 "metallicFactor": 0.0, "roughnessFactor": 1.0}},
        ],
        "meshes": [
            {
                "name": mname,
                "primitives": [
                    {"attributes": {"POSITION": p0_acc, "NORMAL": n0_acc, "TEXCOORD_0": u0_acc},
                     "indices": i0_acc, "material": 0},
                    {"attributes": {"POSITION": p1_acc, "NORMAL": n1_acc, "TEXCOORD_0": u1_acc},
                     "indices": i1_acc, "material": 1},
                ],
            }
        ],
        "accessors": accs,
        "bufferViews": bvs,
        "buffers": [{"byteLength": len(buf)}],
    }

    jbytes = json.dumps(out_gltf, separators=(",", ":")).encode("utf-8")
    while len(jbytes) % 4:
        jbytes += b" "
    total_len = 12 + 8 + len(jbytes) + 8 + len(buf)
    header = struct.pack("<III", 0x46546C67, 2, total_len)
    jchunk = struct.pack("<II", len(jbytes), 0x4E4F534A) + jbytes
    bchunk = struct.pack("<II", len(buf), 0x004E4942) + bytes(buf)
    glb_path.write_bytes(header + jchunk + bchunk)

    # Convert glTF Y-up meters -> UE Z-up centimeters for manifest boundsCm: (x, -z, y) * 100
    all_pts = pos0 + pos1
    xs = [p[0] * 100.0 for p in all_pts]
    ys = [-p[2] * 100.0 for p in all_pts]
    zs = [p[1] * 100.0 for p in all_pts]
    toon_tris = len(idx0) // 3
    return {
        "toon_tris": toon_tris,
        "outline_tris": toon_tris,
        "bounds_cm": {
            "min": [round(min(xs), 3), round(min(ys), 3), round(min(zs), 3)],
            "max": [round(max(xs), 3), round(max(ys), 3), round(max(zs), 3)],
        },
        "height_cm": round(max(zs) - min(zs), 1),
    }


def ship_static_asset(
    asset_name: str,
    script: Path,
    category: str = "Props",
    *,
    width_cm: float = 1.3,
    target_tris: int | None = None,
    manifest_path: Path | None = None,
    export_dir: Path | None = None,
) -> dict[str, Any]:
    """Forge a production static asset via Sculta -> Hullyeah -> Pure-Python Outline Hull and register `.glb` in manifest.json."""
    export_dir = export_dir or EXPORT_DIR
    manifest_path = manifest_path or (export_dir / "manifest.json")
    rel_glb = f"{category}/{asset_name}.glb"
    out_glb = export_dir / rel_glb
    preview_png = ART_DIR / "Previews" / asset_name / "preview.png"

    res = forge_static(
        script,
        out_glb,
        preview_png=preview_png,
        target_tris=target_tris,
        max_hulls=0,  # static props in Abyssfire have no physics hulls (meshes.py removes collisions)
        condition=True,
    )
    outline_info = add_outline_hull_to_glb(
        out_glb,
        width_cm=width_cm,
        base_mat_name=f"MI_AF_PBR_{asset_name}",
        outline_mat_name="M_AF_Outline",
        mesh_name=asset_name,
    )

    if manifest_path.is_file():
        data = json.loads(manifest_path.read_text(encoding="utf-8"))
        entry = data.get("assets", {}).get(asset_name)
        if isinstance(entry, dict):
            old_fbx = entry.pop("fbx", None)
            entry["glb"] = rel_glb
            entry["boundsCm"] = outline_info["bounds_cm"]
            entry["heightCm"] = outline_info["height_cm"]
            entry["triangles"] = {"toon": outline_info["toon_tris"], "outline": outline_info["outline_tris"]}
            entry["lods"] = []  # UE Interchange / engine reduction handles static LODs cleanly
            entry["forge"] = "rust:sculta+hullyeah"
            manifest_path.write_text(json.dumps(data, indent=1, sort_keys=True, ensure_ascii=True) + "\n", encoding="utf-8")
            # Remove superseded legacy Blender FBX files for this asset
            if old_fbx:
                old_path = export_dir / old_fbx
                if old_path.is_file():
                    old_path.unlink()
                old_lod1 = export_dir / old_fbx.replace(".fbx", "_LOD1.fbx")
                if old_lod1.is_file():
                    old_lod1.unlink()

    return {
        "asset": asset_name,
        "glb": rel_glb,
        "bytes": out_glb.stat().st_size,
        "sculta_ms": round(res.sculta_ms, 1),
        "hullyeah_ms": round(res.hullyeah_ms, 1),
        **outline_info,
    }


def run_demo(out_root: Path) -> dict[str, Any]:
    """Run the dual E2E static + skeletal Rust Forge demonstration."""
    out_root.mkdir(parents=True, exist_ok=True)
    PREVIEW_DIR.mkdir(parents=True, exist_ok=True)

    # 1. Static prop: Abyssal Seal Altar (sculta -> hullyeah)
    altar_script = SCULTA_DIR / "props" / "abyssal_seal_altar.sculta"
    altar_res = forge_static(
        altar_script,
        out_root / "SM_Prop_ScultaSealAltar.glb",
        preview_png=PREVIEW_DIR / "SM_Prop_ScultaSealAltar_sculta.png",
        hullyeah_preview_png=PREVIEW_DIR / "SM_Prop_ScultaSealAltar_hullyeah.png",
        orm_png=out_root / "T_Prop_ScultaSealAltar_ORM.png",
        max_hulls=6,
        bake_res=512,
    )

    # 2. Static weapon forged in Sculta -> equipped inside BoneDry
    sword_script = SCULTA_DIR / "weapons" / "ember_greatsword.sculta"
    sword_res = forge_static(
        sword_script,
        out_root / "SM_Weapon_ScultaEmberGreatsword.glb",
        preview_png=PREVIEW_DIR / "SM_Weapon_ScultaEmberGreatsword_sculta.png",
        max_hulls=2,
        condition=True,
    )

    # 3. Skeletal + Animation: Abyss Warden rigged & animated in BoneDry -> .ue.glb (mesh + 3 per-clip anims)
    warden_script = SCULTA_DIR / "characters" / "abyss_warden_rig.bd"
    warden_res = forge_skeletal(
        warden_script,
        out_root / "SK_Mon_ScultaWarden.ue.glb",
        preview_png=PREVIEW_DIR / "SK_Mon_ScultaWarden_8f.png",
    )
    clip_results = forge_skeletal_clips(
        warden_script,
        {
            "A_Mon_ScultaWarden_Idle": "idle",
            "A_Mon_ScultaWarden_Run": "run",
            "A_Mon_ScultaWarden_Attack01": "slash",
        },
        out_root,
    )

    return {
        "static_altar": {
            "path": str(altar_res.out_glb),
            "bytes": altar_res.bytes_size,
            "sculta_ms": round(altar_res.sculta_ms, 1),
            "hullyeah_ms": round(altar_res.hullyeah_ms, 1),
            "preview": str(altar_res.preview_png),
            "orm": str(altar_res.orm_png),
        },
        "static_sword": {
            "path": str(sword_res.out_glb),
            "bytes": sword_res.bytes_size,
            "sculta_ms": round(sword_res.sculta_ms, 1),
            "hullyeah_ms": round(sword_res.hullyeah_ms, 1),
            "preview": str(sword_res.preview_png),
        },
        "skeletal_warden": {
            "path": str(warden_res.out_glb),
            "bytes": warden_res.bytes_size,
            "bonedry_ms": round(warden_res.bonedry_ms, 1),
            "preview": str(warden_res.preview_png),
            "clips": {k: {"path": str(v.out_glb), "bytes": v.bytes_size, "bonedry_ms": round(v.bonedry_ms, 1)}
                      for k, v in clip_results.items()},
        },
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Abyssfire Pure-Rust 3D Asset Forge (sculta + hullyeah + bonedry)")
    parser.add_argument("--check", action="store_true", help="Verify toolchain installation and print JSON status")
    parser.add_argument("--demo", action="store_true", help="Build E2E static + skeletal demo assets")
    parser.add_argument("--ship-ch5-props", action="store_true", help="Forge and register Ch5 Abyss props (.glb) into manifest.json")
    parser.add_argument("--build-immersion-pack", action="store_true", help="Forge all 7 missing pets + 7 Ch3-5 bosses/mobs + 2 boss weapons (.ue.glb/.glb) and register in manifest.json")
    parser.add_argument(
        "--out-dir",
        type=Path,
        default=ART_DIR / "pipeline" / "cache" / "rust_forge_demo",
        help="Output directory for --demo artifacts",
    )
    args = parser.parse_args(argv)

    if args.check:
        status = check_toolchain()
        print(json.dumps(status, indent=2))
        return 0 if all(v.get("available") for v in status.values()) else 1

    if args.ship_ch5_props:
        shipped = [
            ship_static_asset(
                "SM_Prop_Abyss_CorruptedSeal",
                SCULTA_DIR / "props" / "abyssal_seal_altar.sculta",
                category="Props",
                width_cm=1.3,
            ),
            ship_static_asset(
                "SM_Prop_Abyss_VoidCrystal",
                SCULTA_DIR / "props" / "abyss_void_crystal.sculta",
                category="Props",
                width_cm=1.3,
            ),
        ]
        print(json.dumps(shipped, indent=2))
        return 0

    if args.build_immersion_pack:
        import immersion_pack
        summary = immersion_pack.build_immersion_pack()
        print(json.dumps(summary, indent=2))
        return 0

    if args.demo:
        summary = run_demo(args.out_dir)
        print(json.dumps(summary, indent=2))
        return 0

    parser.print_help()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
