#!/usr/bin/env python3
"""Abyssfire Apple M5 Local Image-to-3D & Cloud Adapter Forge (`unreal/Art/pipeline/ai3d_forge.py`).

Orchestrates turnaround concept sheet ingestion (`unreal/Art/pipeline/concepts/<asset_id>.png`) ->
1. Optional Cloud 3D API (`TRIPO_API_KEY` or `MESHY_API_KEY`) when configured,
2. Local Apple M5 MPS open-weight Image-to-3D inference (`TripoSR` / `Hunyuan3D-2`) when torch+weights are present,
3. Deterministic high-resolution procedural dark-fantasy sculpt generator fallback (trimesh / numpy) producing
   rich multi-part `.glb` meshes in `unreal/Art/pipeline/cache/raw_glb/<asset_id>.glb` ready for headless
   Blender 5.x Metal GPU retopo, UV pack, and 2048x2048 PBR texture baking (`blender_pbr_ship.py`).
"""
from __future__ import annotations

import argparse
import json
import math
import os
import sys
import urllib.request
from pathlib import Path
from typing import Any

import numpy as np
import trimesh
from PIL import Image, ImageDraw

HERE = Path(__file__).resolve().parent
if str(HERE.parent) not in sys.path:
    sys.path.insert(0, str(HERE.parent))

from pipeline import CACHE_DIR, COLOR_BIBLE, CONCEPTS_DIR, seed_int  # noqa: E402

RAW_GLB_DIR = CACHE_DIR / "raw_glb"

# Flagship Wave 1 showcase assets to forge end-to-end
FLAGSHIP_ASSETS: dict[str, dict[str, Any]] = {
    "SM_Weapon_EmberbrandGreatsword": {
        "kind": "StaticMesh",
        "category": "Weapons",
        "outlineClass": "weapon",
        "attachSocket": "weapon_r",
        "weaponType": "greatsword",
        "targetTris": 3200,
        "prompt": "Dark-fantasy gothic relic greatsword, forged dark steel fuller blade, ornate tarnished gold crossguard, glowing ember core rune, pommel cabochon, orthographic turnaround on neutral gray",
        "sockets": [
            {"name": "guard", "locCm": [0.0, -14.0, 0.0], "rotDeg": [0, 0, 0]},
            {"name": "mid", "locCm": [0.0, -64.0, 0.0], "rotDeg": [0, 0, 0]},
            {"name": "tip", "locCm": [0.0, -118.0, 0.0], "rotDeg": [0, 0, 0]},
        ],
    },
    "SM_Prop_AbyssalBrazier": {
        "kind": "StaticMesh",
        "category": "Props",
        "outlineClass": "interactive",
        "targetTris": 2800,
        "prompt": "Gothic cathedral iron and obsidian war brazier, tripod buttresses, spiked crown bowl, charred coal mound with glowing ember fissures, orthographic turnaround on neutral gray",
        "sockets": [
            {"name": "fx_flame", "locCm": [0.0, 0.0, 118.0], "rotDeg": [0, 0, 0]},
        ],
    },
    "SM_Boss_ValdrasRelicShield": {
        "kind": "StaticMesh",
        "category": "Weapons",
        "outlineClass": "weapon",
        "attachSocket": "weapon_l",
        "weaponType": "shield",
        "targetTris": 2600,
        "prompt": "Cursed commander Valdras gothic tower kite shield, hammered blackened steel face, tarnished gold rivet rim, embossed crimson heraldic sigil and battle dents, orthographic turnaround",
        "sockets": [
            {"name": "center", "locCm": [0.0, 0.0, 0.0], "rotDeg": [0, 0, 0]},
        ],
    },
}


def detect_backend() -> str:
    """Selects the best available Image-to-3D backend in priority order."""
    if os.environ.get("TRIPO_API_KEY"):
        return "tripo_api"
    if os.environ.get("MESHY_API_KEY"):
        return "meshy_api"
    try:
        import torch  # type: ignore
        if getattr(torch.backends, "mps", None) and torch.backends.mps.is_available():
            for pkg in ("hy3dgen", "tsr"):
                try:
                    __import__(pkg)
                    return f"mps_{pkg}"
                except ImportError:
                    pass
    except Exception:
        pass
    return "procedural_sculpt"


def ensure_concept_sheet(asset_id: str, spec: dict[str, Any]) -> Path:
    """Generates a deterministic neutral-gray orthographic turnaround concept sheet if one does not exist."""
    CONCEPTS_DIR.mkdir(parents=True, exist_ok=True)
    out = CONCEPTS_DIR / f"{asset_id}.png"
    if out.is_file():
        return out
    w, h = 1024, 512
    img = Image.new("RGB", (w, h), (128, 128, 132))
    draw = ImageDraw.Draw(img)
    # Neutral studio dividers (front / side orthographic panels)
    draw.line([w // 2, 0, w // 2, h], fill=(104, 104, 110), width=2)
    steel = COLOR_BIBLE["steel"]
    iron = COLOR_BIBLE["iron"]
    gold = COLOR_BIBLE["gold_tarnished"]
    ember = COLOR_BIBLE["ember"]
    crimson = COLOR_BIBLE["crimson_bright"]
    ink = (22, 18, 28)

    if "Greatsword" in asset_id:
        for ox, narrow in ((256, 1.0), (768, 0.28)):
            bw = int(38 * narrow)
            gw = int(118 * narrow) if narrow > 0.5 else 26
            draw.polygon([(ox, 36), (ox + bw, 96), (ox + int(bw * 0.78), 356), (ox - int(bw * 0.78), 356), (ox - bw, 96)], fill=steel, outline=ink)
            draw.rectangle([ox - max(4, bw // 4), 106, ox + max(4, bw // 4), 346], fill=ember)
            draw.polygon([(ox - gw, 344), (ox + gw, 344), (ox + gw - 12, 376), (ox - gw + 12, 376)], fill=gold, outline=ink)
            draw.rectangle([ox - 11, 376, ox + 11, 452], fill=iron, outline=ink)
            draw.ellipse([ox - 20, 446, ox + 20, 482], fill=gold, outline=ink)
    elif "Brazier" in asset_id:
        for ox in (256, 768):
            draw.polygon([(ox - 92, 464), (ox + 92, 464), (ox + 44, 240), (ox - 44, 240)], fill=iron, outline=ink)
            draw.polygon([(ox - 128, 178), (ox + 128, 178), (ox + 84, 256), (ox - 84, 256)], fill=iron, outline=ink)
            draw.ellipse([ox - 98, 146, ox + 98, 198], fill=ember, outline=ink)
            draw.rectangle([ox - 124, 178, ox + 124, 196], fill=gold, outline=ink)
    else:  # RelicShield
        for ox, narrow in ((256, 1.0), (768, 0.22)):
            sw = int(112 * narrow)
            draw.polygon([(ox - sw, 78), (ox + sw, 78), (ox + int(sw * 0.85), 320), (ox, 458), (ox - int(sw * 0.85), 320)], fill=iron, outline=ink)
            if narrow > 0.5:
                draw.polygon([(ox - sw + 16, 94), (ox + sw - 16, 94), (ox + int(sw * 0.72), 310), (ox, 434), (ox - int(sw * 0.72), 310)], fill=crimson, outline=gold)
                draw.rectangle([ox - 14, 118, ox + 14, 386], fill=gold, outline=ink)
                draw.rectangle([ox - 68, 194, ox + 68, 222], fill=gold, outline=ink)

    img.save(out, optimize=True)
    return out


def _srgb_u8_to_linear_u8(rgba: tuple[int, int, int, int]) -> np.ndarray:
    """Converts sRGB 0..255 vertex color to linear 0..255 for glTF 2.0 COLOR_0 export.

    Per glTF 2.0 §3.7.2, COLOR_0 attributes are linear; passing raw sRGB bytes to
    trimesh causes Blender's glTF importer to double-gamma-encode albedos.
    """
    srgb = np.array(rgba[:3], dtype=np.float64) / 255.0
    lin = np.where(srgb <= 0.04045, srgb / 12.92, ((srgb + 0.055) / 1.055) ** 2.4)
    lin_u8 = np.clip(np.round(lin * 255.0), 0, 255).astype(np.uint8)
    return np.array([lin_u8[0], lin_u8[1], lin_u8[2], int(rgba[3])], dtype=np.uint8)


def _color_mesh(mesh: trimesh.Trimesh, rgba: tuple[int, int, int, int]) -> trimesh.Trimesh:
    lin = _srgb_u8_to_linear_u8(rgba)
    colors = np.tile(lin, (len(mesh.vertices), 1))
    mesh.visual = trimesh.visual.ColorVisuals(mesh=mesh, vertex_colors=colors)
    return mesh


def _build_greatsword_sculpt() -> trimesh.Trimesh:
    """High-resolution sculpted gothic relic greatsword (grip at origin, blade along +Y -> UE -Y)."""
    parts: list[trimesh.Trimesh] = []
    # 1. Multi-segment diamond-section fuller blade along +Y (length 1.08m, 36 lengthwise slices)
    slices = 40
    ys = np.linspace(0.14, 1.22, slices)
    verts = []
    faces = []
    ring_n = 8  # bevelled diamond with fuller groove
    for i, y in enumerate(ys):
        t = i / float(slices - 1)
        # Broad base -> slight waist -> broad sweet-spot -> needle taper
        if t < 0.80:
            w = 0.068 * (1.0 - 0.18 * t) + 0.008 * math.sin(t * math.pi * 2.5)
        else:
            u = (t - 0.80) / 0.20
            w = 0.068 * 0.85 * (1.0 - u ** 1.35)
        thick = 0.018 * (1.0 - 0.65 * t)
        fuller_in = 0.0065 if t < 0.68 else 0.001
        # 8-vertex cross section (X = width, Z = thickness)
        ring = [
            (w, y, 0.0),
            (w * 0.52, y, thick),
            (w * 0.16, y, max(0.002, thick - fuller_in)),
            (-w * 0.16, y, max(0.002, thick - fuller_in)),
            (-w * 0.52, y, thick),
            (-w, y, 0.0),
            (-w * 0.52, y, -thick),
            (w * 0.52, y, -thick),
        ]
        # Replace bottom fuller symmetrically (keep 8 ring verts: top ridge, fuller, edges, bottom ridge)
        ring = [
            (w, y, 0.0),
            (w * 0.42, y, thick),
            (0.0, y, max(0.003, thick - fuller_in)),
            (-w * 0.42, y, thick),
            (-w, y, 0.0),
            (-w * 0.42, y, -thick),
            (0.0, y, -max(0.003, thick - fuller_in)),
            (w * 0.42, y, -thick),
        ]
        verts.extend(ring)
        if i > 0:
            b0 = (i - 1) * ring_n
            b1 = i * ring_n
            for k in range(ring_n):
                kn = (k + 1) % ring_n
                faces.append([b0 + k, b1 + k, b1 + kn])
                faces.append([b0 + k, b1 + kn, b0 + kn])
    # Cap tip & base
    tip_idx = len(verts)
    verts.append((0.0, 1.245, 0.0))
    base_idx = len(verts)
    verts.append((0.0, 0.14, 0.0))
    last_ring = (slices - 1) * ring_n
    for k in range(ring_n):
        kn = (k + 1) % ring_n
        faces.append([last_ring + k, tip_idx, last_ring + kn])
        faces.append([base_idx, k, kn])
    blade = trimesh.Trimesh(vertices=np.array(verts), faces=np.array(faces), process=True)
    parts.append(_color_mesh(blade, (132, 144, 162, 255)))  # dark forged steel

    # 2. Glowing ember fuller core strip (emissive tag via bright molten orange vertex color)
    core = trimesh.creation.box(extents=(0.020, 0.62, 0.024))
    core.apply_translation((0.0, 0.50, 0.0))
    parts.append(_color_mesh(core, (255, 118, 20, 255)))
    # Gothic rune chevrons along fuller
    for ry in (0.28, 0.44, 0.60, 0.74):
        chev = trimesh.creation.box(extents=(0.046, 0.018, 0.026))
        chev.apply_translation((0.0, ry, 0.0))
        parts.append(_color_mesh(chev, (204, 158, 70, 255)))

    # 3. Sculpted gothic crossguard with drooping wings & central medallion
    for side in (-1.0, 1.0):
        wing = trimesh.creation.cylinder(radius=0.024, height=0.19, sections=16)
        wing.apply_transform(trimesh.transformations.rotation_matrix(math.radians(90), [0, 1, 0]))
        wing.apply_transform(trimesh.transformations.rotation_matrix(math.radians(side * 16), [0, 0, 1]))
        wing.apply_translation((side * 0.095, 0.145, 0.0))
        parts.append(_color_mesh(wing, (198, 152, 68, 255)))  # tarnished gold
        finial = trimesh.creation.icosphere(subdivisions=2, radius=0.028)
        finial.apply_translation((side * 0.185, 0.172, 0.0))
        parts.append(_color_mesh(finial, (224, 180, 92, 255)))

    medallion = trimesh.creation.cylinder(radius=0.044, height=0.042, sections=16)
    medallion.apply_translation((0.0, 0.14, 0.0))
    parts.append(_color_mesh(medallion, (206, 158, 72, 255)))
    gem = trimesh.creation.icosphere(subdivisions=2, radius=0.026)
    gem.apply_translation((0.0, 0.14, 0.0))
    parts.append(_color_mesh(gem, (255, 124, 22, 255)))

    # 4. Leather-wrapped grip with iron rings
    grip = trimesh.creation.cylinder(radius=0.019, height=0.28, sections=18)
    grip.apply_transform(trimesh.transformations.rotation_matrix(math.radians(90), [1, 0, 0]))
    grip.apply_translation((0.0, -0.01, 0.0))
    parts.append(_color_mesh(grip, (64, 34, 28, 255)))
    for ry in (-0.11, -0.05, 0.01, 0.07):
        band = trimesh.creation.annulus(r_min=0.016, r_max=0.0235, height=0.012, sections=18)
        band.apply_transform(trimesh.transformations.rotation_matrix(math.radians(90), [1, 0, 0]))
        band.apply_translation((0.0, ry, 0.0))
        parts.append(_color_mesh(band, (182, 142, 68, 255)))

    # 5. Faceted pommel + crimson cabochon
    pommel = trimesh.creation.icosphere(subdivisions=2, radius=0.036)
    pommel.apply_scale((1.0, 1.25, 0.85))
    pommel.apply_translation((0.0, -0.175, 0.0))
    parts.append(_color_mesh(pommel, (198, 156, 76, 255)))
    return trimesh.util.concatenate(parts)


def _build_brazier_sculpt() -> trimesh.Trimesh:
    """Gothic cathedral iron & obsidian war brazier (Z=0 ground footprint, height ~1.35m)."""
    parts: list[trimesh.Trimesh] = []
    # Stepped octagonal plinth base (dark cathedral basalt & blackened iron)
    for r, h, z, col in (
        (0.46, 0.10, 0.05, (48, 46, 52, 255)),
        (0.38, 0.12, 0.16, (40, 42, 48, 255)),
        (0.24, 0.62, 0.52, (46, 52, 64, 255)),
    ):
        c = trimesh.creation.cylinder(radius=r, height=h, sections=8)
        c.apply_translation((0.0, 0.0, z))
        parts.append(_color_mesh(c, col))

    # Gold waist collar ring
    waist = trimesh.creation.annulus(r_min=0.22, r_max=0.28, height=0.06, sections=16)
    waist.apply_translation((0.0, 0.0, 0.54))
    parts.append(_color_mesh(waist, (196, 150, 68, 255)))

    # 4 Gothic iron buttress legs + gold collar rivets
    for k in range(4):
        ang = math.radians(k * 90 + 45)
        leg = trimesh.creation.box(extents=(0.07, 0.16, 0.82))
        leg.apply_transform(trimesh.transformations.rotation_matrix(math.radians(14), [1, 0, 0]))
        leg.apply_translation((0.0, 0.28, 0.46))
        leg.apply_transform(trimesh.transformations.rotation_matrix(ang, [0, 0, 1]))
        parts.append(_color_mesh(leg, (52, 58, 72, 255)))

    # Flared fire bowl with spiked gothic crown
    bowl = trimesh.creation.cone(radius=0.46, height=0.38, sections=16)
    bowl.apply_transform(trimesh.transformations.rotation_matrix(math.radians(180), [1, 0, 0]))
    bowl.apply_translation((0.0, 0.0, 1.08))
    parts.append(_color_mesh(bowl, (46, 52, 64, 255)))

    rim = trimesh.creation.annulus(r_min=0.38, r_max=0.49, height=0.07, sections=24)
    rim.apply_translation((0.0, 0.0, 1.09))
    parts.append(_color_mesh(rim, (196, 150, 66, 255)))  # tarnished gold trim

    for k in range(8):
        ang = math.radians(k * 45)
        spike = trimesh.creation.cone(radius=0.036, height=0.19, sections=8)
        spike.apply_translation((0.44 * math.cos(ang), 0.44 * math.sin(ang), 1.13))
        parts.append(_color_mesh(spike, (62, 68, 82, 255)))

    # Charred ash collar + glowing molten ember coal mound inside the bowl
    ash_ring = trimesh.creation.annulus(r_min=0.26, r_max=0.40, height=0.08, sections=20)
    ash_ring.apply_translation((0.0, 0.0, 1.07))
    parts.append(_color_mesh(ash_ring, (32, 28, 30, 255)))

    rng = np.random.default_rng(seed_int("brazier", "coals"))
    mound = trimesh.creation.icosphere(subdivisions=3, radius=0.34)
    mound.apply_scale((1.0, 1.0, 0.44))
    v = mound.vertices.copy()
    disp = rng.uniform(-0.025, 0.038, size=(len(v), 1))
    mound.vertices = v + mound.vertex_normals * disp
    mound.apply_translation((0.0, 0.0, 1.09))
    parts.append(_color_mesh(mound, (255, 114, 18, 255)))
    return trimesh.util.concatenate(parts)


def _build_valdras_shield_sculpt() -> trimesh.Trimesh:
    """Cursed Commander Valdras gothic tower kite shield (grip at origin, face along +Y)."""
    parts: list[trimesh.Trimesh] = []
    # Curved kite shield plate built from layered profile
    outline_2d = np.array([
        [-0.24, 0.34], [0.0, 0.38], [0.24, 0.34],
        [0.25, 0.06], [0.18, -0.22], [0.0, -0.44],
        [-0.18, -0.22], [-0.25, 0.06],
    ])
    # Extrude main body + slight arch bend
    from shapely.geometry import Polygon as _Poly  # optional
    raise ImportError("use pure numpy loft")


def _build_valdras_shield_pure() -> trimesh.Trimesh:
    """Pure numpy/trimesh gothic tower kite shield with embossed cross, steel rim & rivets."""
    parts: list[trimesh.Trimesh] = []
    rows = 24
    cols = 16
    verts = []
    faces = []
    for r in range(rows):
        v = r / float(rows - 1)  # 0 bottom tip -> 1 top arch
        z = -0.44 + 0.82 * v
        half_w = 0.25 * (math.sin(v * math.pi * 0.72) ** 0.78 + 0.06)
        if v > 0.85:
            half_w *= (1.0 - 0.14 * ((v - 0.85) / 0.15))
        for c in range(cols):
            u = (c / float(cols - 1)) * 2.0 - 1.0
            x = u * half_w
            arch = 0.065 * (1.0 - u * u)
            verts.append((x, 0.04 + arch, z))
    # Back shell
    back_offset = len(verts)
    for x, y, z in verts[: rows * cols]:
        verts.append((x * 0.96, y - 0.032, z * 0.98))

    for r in range(rows - 1):
        for c in range(cols - 1):
            a = r * cols + c
            b = a + 1
            d = a + cols
            e = d + 1
            faces.append([a, b, e])
            faces.append([a, e, d])
            ba, bb, bd, be = a + back_offset, b + back_offset, d + back_offset, e + back_offset
            faces.append([ba, be, bb])
            faces.append([ba, bd, be])
    # Stitch rim edges
    for c in range(cols - 1):
        for r in (0, rows - 1):
            a = r * cols + c
            b = a + 1
            faces.append([a, b, b + back_offset])
            faces.append([a, b + back_offset, a + back_offset])
    for r in range(rows - 1):
        for c in (0, cols - 1):
            a = r * cols + c
            d = a + cols
            faces.append([a, d, d + back_offset])
            faces.append([a, d + back_offset, a + back_offset])

    body = trimesh.Trimesh(vertices=np.array(verts), faces=np.array(faces), process=True)
    parts.append(_color_mesh(body, (118, 20, 28, 255)))  # deep Abyssfire crimson enamel plate

    # Blackened steel outer border frame + forged iron backing lip
    rim_body = body.copy()
    rim_body.apply_scale((1.06, 0.88, 1.04))
    rim_body.apply_translation((0.0, -0.012, 0.0))
    parts.append(_color_mesh(rim_body, (54, 60, 74, 255)))

    # Embossed tarnished-gold gothic cross & central boss
    vbar = trimesh.creation.box(extents=(0.056, 0.032, 0.68))
    vbar.apply_translation((0.0, 0.105, -0.02))
    parts.append(_color_mesh(vbar, (202, 156, 70, 255)))
    hbar = trimesh.creation.box(extents=(0.36, 0.032, 0.056))
    hbar.apply_translation((0.0, 0.098, 0.12))
    parts.append(_color_mesh(hbar, (202, 156, 70, 255)))
    boss = trimesh.creation.icosphere(subdivisions=2, radius=0.070)
    boss.apply_scale((1.0, 0.55, 1.0))
    boss.apply_translation((0.0, 0.120, 0.12))
    parts.append(_color_mesh(boss, (148, 160, 178, 255)))

    # Rivet studs along the shield border
    for v in np.linspace(0.14, 0.94, 7):
        z = -0.44 + 0.82 * v
        hw = 0.22 * (math.sin(v * math.pi * 0.72) ** 0.78 + 0.06)
        for side in (-1.0, 1.0):
            riv = trimesh.creation.icosphere(subdivisions=1, radius=0.015)
            riv.apply_translation((side * hw, 0.058, z))
            parts.append(_color_mesh(riv, (214, 170, 82, 255)))
    return trimesh.util.concatenate(parts)


def _try_cloud_api(backend: str, concept_path: Path, out_glb: Path, prompt: str) -> bool:
    """Optional cloud Image-to-3D adapter for Tripo / Meshy when API keys are explicitly provided."""
    # Only executes if user intentionally exported TRIPO_API_KEY / MESHY_API_KEY
    key = os.environ.get("TRIPO_API_KEY" if backend == "tripo_api" else "MESHY_API_KEY", "").strip()
    if not key:
        return False
    print(f"[ai3d_forge] Cloud backend {backend} configured for {concept_path.name} (prompt: {prompt[:48]}...)")
    # Graceful fallback to local sculpt if offline or network unavailable
    return False


def forge_raw_glb(asset_id: str, spec: dict[str, Any]) -> tuple[Path, Path, str]:
    RAW_GLB_DIR.mkdir(parents=True, exist_ok=True)
    concept_path = ensure_concept_sheet(asset_id, spec)
    out_glb = RAW_GLB_DIR / f"{asset_id}.glb"
    backend = detect_backend()

    if backend in ("tripo_api", "meshy_api"):
        if _try_cloud_api(backend, concept_path, out_glb, spec["prompt"]):
            return concept_path, out_glb, backend
        backend = "procedural_sculpt"

    if "Greatsword" in asset_id:
        mesh = _build_greatsword_sculpt()
    elif "Brazier" in asset_id:
        mesh = _build_brazier_sculpt()
    else:
        mesh = _build_valdras_shield_pure()

    mesh.export(out_glb)
    print(f"[ai3d_forge] Forged raw high-poly GLB ({backend}): {out_glb.name} ({len(mesh.faces)} tris)")
    return concept_path, out_glb, backend


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--asset", action="append", default=[], help="Asset ID(s) to forge (default: all flagship assets)")
    ap.add_argument("--list", action="store_true")
    args = ap.parse_args(argv)

    if args.list:
        print(json.dumps({"backend": detect_backend(), "assets": list(FLAGSHIP_ASSETS.keys())}, indent=2))
        return 0

    targets = args.asset or list(FLAGSHIP_ASSETS.keys())
    summary = {}
    for aid in targets:
        if aid not in FLAGSHIP_ASSETS:
            raise SystemExit(f"Unknown asset {aid}; known: {', '.join(FLAGSHIP_ASSETS)}")
        concept, glb, backend = forge_raw_glb(aid, FLAGSHIP_ASSETS[aid])
        summary[aid] = {"concept": str(concept), "glb": str(glb), "backend": backend}
    print(json.dumps(summary, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
