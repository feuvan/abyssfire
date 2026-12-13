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
import os
import shutil
import subprocess
import sys
import tempfile
import time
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
                strict=strict,
                deny_warnings=deny_warnings,
            )
    return results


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

    if args.demo:
        summary = run_demo(args.out_dir)
        print(json.dumps(summary, indent=2))
        return 0

    parser.print_help()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
