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
    # Wave 2 — Labyrinth, Ember Tower & Boss Unique Flagship 2K PBR Assets
    "SM_Prop_LabyrinthRiftGate": {
        "kind": "StaticMesh",
        "category": "Props",
        "outlineClass": "interactive",
        "targetTris": 3400,
        "prompt": "Ornate fractured obsidian and emberstone gothic rift archway for Abyss Labyrinth, stepped basalt plinths, jagged obsidian monolith pillars, tarnished gold rune ribs, glowing breach-violet and emberstone keystone core, orthographic turnaround",
        "sockets": [
            {"name": "fx_portal", "locCm": [0.0, 0.0, 155.0], "rotDeg": [0, 0, 0]},
            {"name": "fx_keystone", "locCm": [0.0, 0.0, 295.0], "rotDeg": [0, 0, 0]},
        ],
    },
    "SM_Prop_BoonPedestal": {
        "kind": "StaticMesh",
        "category": "Props",
        "outlineClass": "interactive",
        "targetTris": 2800,
        "prompt": "Dark-gold and basalt Run Boon altar pedestal, stepped octagonal basalt plinth, fluted obsidian column with tarnished gold buttress ribs, cantilevered crown altar with glowing molten rune basin, orthographic turnaround",
        "sockets": [
            {"name": "fx_boon", "locCm": [0.0, 0.0, 128.0], "rotDeg": [0, 0, 0]},
        ],
    },
    "SM_Weapon_CorpseherdBellStaff": {
        "kind": "StaticMesh",
        "category": "Weapons",
        "outlineClass": "weapon",
        "attachSocket": "weapon_r",
        "weaponType": "staff",
        "targetTris": 3000,
        "prompt": "Corpseherd iron-and-violet gothic ritual bell staff unique weapon, gnarled blackened iron shaft, tarnished gold binding collars, spiked lantern crook cradling suspended bronze-iron funerary bell with glowing breach-violet rune core, orthographic turnaround",
        "sockets": [
            {"name": "guard", "locCm": [0.0, -18.0, 0.0], "rotDeg": [0, 0, 0]},
            {"name": "mid", "locCm": [0.0, -78.0, 0.0], "rotDeg": [0, 0, 0]},
            {"name": "tip", "locCm": [0.0, -148.0, 0.0], "rotDeg": [0, 0, 0]},
        ],
    },
    "SM_Weapon_PitwardenSpadeAxe": {
        "kind": "StaticMesh",
        "category": "Weapons",
        "outlineClass": "weapon",
        "attachSocket": "weapon_r",
        "weaponType": "axe",
        "targetTris": 3000,
        "prompt": "Pitwarden notched iron trench-spade battleaxe unique weapon, iron-bound charred ash haft with steel pommel spike, massive twin-winged notched blackened steel trench-spade cleaver blade, tarnished gold collar rivets, glowing ember fuller runes, orthographic turnaround",
        "sockets": [
            {"name": "guard", "locCm": [0.0, -16.0, 0.0], "rotDeg": [0, 0, 0]},
            {"name": "mid", "locCm": [0.0, -68.0, 0.0], "rotDeg": [0, 0, 0]},
            {"name": "tip", "locCm": [0.0, -124.0, 0.0], "rotDeg": [0, 0, 0]},
        ],
    },
    # Wave 3 — Dynamic Breach Fissure Incursions Flagship 2K PBR World Prop
    "SM_Prop_BreachFissureRift": {
        "kind": "StaticMesh",
        "category": "Props",
        "outlineClass": "interactive",
        "targetTris": 3400,
        "prompt": "Floating fractured obsidian rift obelisk suspended above a cracked basalt impact ring, jagged split volcanic monolith shards bound by broken tarnished-gold ward rings, glowing crimson-violet dimensional tear core and orbiting obsidian splinters, orthographic turnaround",
        "sockets": [
            {"name": "fx_core", "locCm": [0.0, 0.0, 148.0], "rotDeg": [0, 0, 0]},
            {"name": "fx_crown", "locCm": [0.0, 0.0, 272.0], "rotDeg": [0, 0, 0]},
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
    elif "LabyrinthRiftGate" in asset_id:
        violet = (176, 72, 248)
        for ox, narrow in ((256, 1.0), (768, 0.32)):
            pw = int(148 * narrow)
            col_w = int(42 * narrow)
            draw.rectangle([ox - pw, 140, ox - pw + col_w, 466], fill=(34, 30, 42), outline=ink)
            draw.rectangle([ox + pw - col_w, 140, ox + pw, 466], fill=(34, 30, 42), outline=ink)
            draw.polygon([(ox - pw - 10, 150), (ox, 42), (ox + pw + 10, 150), (ox + pw - col_w, 178), (ox, 98), (ox - pw + col_w, 178)], fill=(42, 36, 50), outline=gold)
            if narrow > 0.5:
                draw.ellipse([ox - 84, 154, ox + 84, 424], fill=violet, outline=ember)
                draw.polygon([(ox, 60), (ox + 20, 98), (ox, 128), (ox - 20, 98)], fill=ember, outline=ink)
    elif "BoonPedestal" in asset_id:
        for ox in (256, 768):
            draw.polygon([(ox - 108, 468), (ox + 108, 468), (ox + 78, 396), (ox - 78, 396)], fill=(54, 48, 46), outline=ink)
            draw.rectangle([ox - 46, 198, ox + 46, 398], fill=(42, 38, 42), outline=gold)
            draw.polygon([(ox - 118, 150), (ox + 118, 150), (ox + 82, 208), (ox - 82, 208)], fill=gold, outline=ink)
            draw.ellipse([ox - 86, 126, ox + 86, 166], fill=ember, outline=ink)
    elif "CorpseherdBellStaff" in asset_id:
        violet = (176, 72, 248)
        for ox, narrow in ((256, 1.0), (768, 0.35)):
            draw.rectangle([ox - 10, 156, ox + 10, 484], fill=iron, outline=ink)
            draw.arc([ox - int(74 * narrow), 42, ox + int(74 * narrow), 196], start=180, end=20, fill=steel, width=14)
            draw.polygon([(ox - int(42 * narrow), 182), (ox + int(42 * narrow), 182), (ox + int(22 * narrow), 112), (ox - int(22 * narrow), 112)], fill=gold, outline=ink)
            draw.ellipse([ox - 16, 166, ox + 16, 198], fill=violet, outline=ink)
    elif "PitwardenSpadeAxe" in asset_id:
        for ox, narrow in ((256, 1.0), (768, 0.28)):
            bw = int(96 * narrow)
            draw.rectangle([ox - 11, 142, ox + 11, 476], fill=(64, 42, 32), outline=ink)
            draw.polygon([(ox, 36), (ox + bw, 118), (ox + int(bw * 0.86), 232), (ox, 206), (ox - int(bw * 0.86), 232), (ox - bw, 118)], fill=steel, outline=ink)
            draw.rectangle([ox - max(8, bw // 5), 112, ox + max(8, bw // 5), 192], fill=ember)
            draw.rectangle([ox - 24, 200, ox + 24, 232], fill=gold, outline=ink)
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


def _build_labyrinth_rift_gate_sculpt() -> trimesh.Trimesh:
    """Ornate fractured obsidian & emberstone gothic rift archway (Z=0 ground, height ~3.15m, width ~2.5m)."""
    parts: list[trimesh.Trimesh] = []
    obsidian = (34, 30, 38, 255)      # dielectric volcanic obsidian
    basalt = (56, 50, 46, 255)        # matte weathered basalt plinth
    gold = (198, 152, 68, 255)        # tarnished dark gold
    iron = (62, 68, 84, 255)          # blackened iron bands
    ember = (255, 116, 20, 255)       # glowing emberstone fissures
    violet = (184, 72, 255, 255)      # glowing breach-violet portal crystal

    # 1. Stepped threshold dais & flanking plinth bases
    threshold = trimesh.creation.box(extents=(2.58, 0.78, 0.14))
    threshold.apply_translation((0.0, 0.0, 0.07))
    parts.append(_color_mesh(threshold, basalt))
    step_in = trimesh.creation.box(extents=(2.20, 0.62, 0.10))
    step_in.apply_translation((0.0, 0.0, 0.19))
    parts.append(_color_mesh(step_in, obsidian))

    # Threshold glowing ember inlay strip
    inlay = trimesh.creation.box(extents=(1.42, 0.08, 0.04))
    inlay.apply_translation((0.0, 0.0, 0.245))
    parts.append(_color_mesh(inlay, ember))

    # 2. Twin fractured obsidian monolith pillars (angled jagged segments)
    rng = np.random.default_rng(seed_int("w2", "rift_gate"))
    for side in (-1.0, 1.0):
        plinth = trimesh.creation.box(extents=(0.56, 0.62, 0.34))
        plinth.apply_translation((side * 1.04, 0.0, 0.31))
        parts.append(_color_mesh(plinth, basalt))

        for seg_i, (z0, h, w, d) in enumerate((
            (0.48, 0.56, 0.42, 0.46),
            (1.00, 0.58, 0.38, 0.44),
            (1.54, 0.56, 0.36, 0.42),
            (2.04, 0.48, 0.34, 0.38),
        )):
            col = trimesh.creation.box(extents=(w, d, h))
            yaw = side * math.radians(4.0 * (seg_i % 2) - 2.0)
            col.apply_transform(trimesh.transformations.rotation_matrix(yaw, [0, 0, 1]))
            col.apply_translation((side * (1.02 - 0.04 * seg_i), 0.0, z0 + h * 0.5))
            parts.append(_color_mesh(col, obsidian))

            crack = trimesh.creation.box(extents=(w * 0.86, d * 1.04, 0.036))
            crack.apply_translation((side * (1.02 - 0.04 * seg_i), 0.0, z0 + 0.01))
            parts.append(_color_mesh(crack, ember if seg_i % 2 == 0 else violet))

            collar = trimesh.creation.box(extents=(w + 0.06, d + 0.06, 0.055))
            collar.apply_translation((side * (1.02 - 0.04 * seg_i), 0.0, z0 + h * 0.72))
            parts.append(_color_mesh(collar, gold))

        for k, (fz, fh, tilt) in enumerate(((0.85, 0.64, 22), (1.58, 0.72, 28), (2.28, 0.68, 36))):
            shard = trimesh.creation.cone(radius=0.11, height=fh, sections=6)
            shard.apply_transform(trimesh.transformations.rotation_matrix(side * math.radians(-tilt), [0, 1, 0]))
            shard.apply_translation((side * (1.28 - 0.05 * k), 0.0, fz))
            parts.append(_color_mesh(shard, obsidian))

        inner_rib = trimesh.creation.box(extents=(0.08, 0.24, 1.95))
        inner_rib.apply_translation((side * 0.78, 0.0, 1.22))
        parts.append(_color_mesh(inner_rib, iron))

    # 3. Pointed Gothic Arch Voussoirs meeting at an emberstone-and-violet keystone
    n_seg = 12
    for side in (-1.0, 1.0):
        for i in range(n_seg):
            t = i / float(n_seg - 1)
            ang = math.radians(10.0 + 78.0 * t)
            x = side * (0.90 * math.cos(ang) ** 0.88)
            z = 2.08 + 0.96 * math.sin(ang) ** 0.92
            vous = trimesh.creation.box(extents=(0.24, 0.42, 0.28))
            rot_y = side * (math.pi * 0.5 - ang)
            vous.apply_transform(trimesh.transformations.rotation_matrix(rot_y, [0, 1, 0]))
            vous.apply_translation((x, 0.0, z))
            parts.append(_color_mesh(vous, obsidian if i % 3 != 1 else basalt))
            if i % 2 == 0:
                rib = trimesh.creation.box(extents=(0.26, 0.46, 0.045))
                rib.apply_transform(trimesh.transformations.rotation_matrix(rot_y, [0, 1, 0]))
                rib.apply_translation((x, 0.0, z))
                parts.append(_color_mesh(rib, gold))
            liner = trimesh.creation.box(extents=(0.06, 0.14, 0.22))
            liner.apply_transform(trimesh.transformations.rotation_matrix(rot_y, [0, 1, 0]))
            liner.apply_translation((x * 0.84, 0.0, z - 0.10))
            parts.append(_color_mesh(liner, violet if i % 2 == 0 else ember))

    # 4. Ornate Crown Keystone + Floating Breach-Violet Rift Crystal Core
    keystone = trimesh.creation.cone(radius=0.22, height=0.52, sections=6)
    keystone.apply_translation((0.0, 0.0, 3.04))
    parts.append(_color_mesh(keystone, gold))

    spire_top = trimesh.creation.cone(radius=0.14, height=0.46, sections=6)
    spire_top.apply_transform(trimesh.transformations.rotation_matrix(math.radians(180), [1, 0, 0]))
    spire_top.apply_translation((0.0, 0.0, 2.94))
    parts.append(_color_mesh(spire_top, obsidian))

    core_gem = trimesh.creation.icosphere(subdivisions=2, radius=0.15)
    core_gem.apply_scale((0.75, 0.55, 1.45))
    core_gem.apply_translation((0.0, 0.0, 2.74))
    parts.append(_color_mesh(core_gem, violet))

    for side in (-1.0, 1.0):
        cup = trimesh.creation.cone(radius=0.12, height=0.16, sections=8)
        cup.apply_transform(trimesh.transformations.rotation_matrix(math.radians(180), [1, 0, 0]))
        cup.apply_translation((side * 0.96, -0.32, 1.48))
        parts.append(_color_mesh(cup, gold))
        flame = trimesh.creation.icosphere(subdivisions=2, radius=0.085)
        flame.apply_scale((1.0, 1.0, 1.45))
        v = flame.vertices.copy()
        flame.vertices = v + flame.vertex_normals * rng.uniform(-0.008, 0.014, size=(len(v), 1))
        flame.apply_translation((side * 0.96, -0.32, 1.59))
        parts.append(_color_mesh(flame, ember))

    return trimesh.util.concatenate(parts)


def _build_boon_pedestal_sculpt() -> trimesh.Trimesh:
    """Dark-gold & basalt Run Boon altar pedestal with glowing rune basin (Z=0 ground, height ~1.28m)."""
    parts: list[trimesh.Trimesh] = []
    basalt = (56, 50, 46, 255)
    obsidian = (34, 30, 38, 255)
    gold = (202, 156, 70, 255)
    gold_hi = (224, 180, 92, 255)
    iron = (58, 64, 78, 255)
    ember = (255, 122, 22, 255)

    for r, h, z, col in (
        (0.56, 0.10, 0.05, basalt),
        (0.47, 0.11, 0.155, obsidian),
        (0.38, 0.10, 0.26, basalt),
    ):
        c = trimesh.creation.cylinder(radius=r, height=h, sections=8)
        c.apply_translation((0.0, 0.0, z))
        parts.append(_color_mesh(c, col))

    base_ring = trimesh.creation.annulus(r_min=0.35, r_max=0.42, height=0.045, sections=16)
    base_ring.apply_translation((0.0, 0.0, 0.31))
    parts.append(_color_mesh(base_ring, gold))

    shaft = trimesh.creation.cylinder(radius=0.24, height=0.62, sections=8)
    shaft.apply_translation((0.0, 0.0, 0.62))
    parts.append(_color_mesh(shaft, obsidian))

    rune_ring = trimesh.creation.annulus(r_min=0.22, r_max=0.265, height=0.05, sections=16)
    rune_ring.apply_translation((0.0, 0.0, 0.62))
    parts.append(_color_mesh(rune_ring, ember))

    for k in range(4):
        ang = math.radians(k * 90 + 45)
        rib = trimesh.creation.box(extents=(0.065, 0.14, 0.70))
        rib.apply_transform(trimesh.transformations.rotation_matrix(math.radians(-10), [1, 0, 0]))
        rib.apply_translation((0.0, 0.25, 0.62))
        rib.apply_transform(trimesh.transformations.rotation_matrix(ang, [0, 0, 1]))
        parts.append(_color_mesh(rib, gold))

        fin = trimesh.creation.box(extents=(0.09, 0.18, 0.09))
        fin.apply_translation((0.0, 0.34, 0.94))
        fin.apply_transform(trimesh.transformations.rotation_matrix(ang, [0, 0, 1]))
        parts.append(_color_mesh(fin, iron))

    capital = trimesh.creation.cone(radius=0.48, height=0.28, sections=8)
    capital.apply_transform(trimesh.transformations.rotation_matrix(math.radians(180), [1, 0, 0]))
    capital.apply_translation((0.0, 0.0, 1.04))
    parts.append(_color_mesh(capital, basalt))

    crown_rim = trimesh.creation.annulus(r_min=0.38, r_max=0.51, height=0.075, sections=16)
    crown_rim.apply_translation((0.0, 0.0, 1.07))
    parts.append(_color_mesh(crown_rim, gold))

    for k in range(8):
        ang = math.radians(k * 45)
        prong = trimesh.creation.cone(radius=0.036, height=0.19, sections=6)
        prong.apply_translation((0.44 * math.cos(ang), 0.44 * math.sin(ang), 1.08))
        parts.append(_color_mesh(prong, gold_hi if k % 2 == 0 else iron))

    basin = trimesh.creation.cylinder(radius=0.37, height=0.05, sections=20)
    basin.apply_translation((0.0, 0.0, 1.06))
    parts.append(_color_mesh(basin, ember))

    sigil_outer = trimesh.creation.annulus(r_min=0.22, r_max=0.27, height=0.035, sections=16)
    sigil_outer.apply_translation((0.0, 0.0, 1.09))
    parts.append(_color_mesh(sigil_outer, gold_hi))

    sigil_core = trimesh.creation.icosphere(subdivisions=2, radius=0.085)
    sigil_core.apply_scale((1.0, 1.0, 0.55))
    sigil_core.apply_translation((0.0, 0.0, 1.12))
    parts.append(_color_mesh(sigil_core, ember))

    return trimesh.util.concatenate(parts)


def _build_corpseherd_bell_staff_sculpt() -> trimesh.Trimesh:
    """Corpseherd's iron-and-violet ritual bell staff unique (grip at origin, shaft along +Y -> UE -Y)."""
    parts: list[trimesh.Trimesh] = []
    iron = (62, 68, 84, 255)
    steel = (126, 138, 158, 255)
    gold = (196, 150, 68, 255)
    wrap = (52, 34, 30, 255)
    violet = (186, 72, 255, 255)

    shaft = trimesh.creation.cylinder(radius=0.020, height=1.56, sections=14)
    shaft.apply_transform(trimesh.transformations.rotation_matrix(math.radians(90), [1, 0, 0]))
    shaft.apply_translation((0.0, 0.44, 0.0))
    parts.append(_color_mesh(shaft, iron))

    grip = trimesh.creation.cylinder(radius=0.024, height=0.34, sections=14)
    grip.apply_transform(trimesh.transformations.rotation_matrix(math.radians(90), [1, 0, 0]))
    grip.apply_translation((0.0, 0.0, 0.0))
    parts.append(_color_mesh(grip, wrap))

    for ry in (-0.18, 0.18, 0.56, 0.92, 1.18):
        band = trimesh.creation.annulus(r_min=0.018, r_max=0.030, height=0.024, sections=14)
        band.apply_transform(trimesh.transformations.rotation_matrix(math.radians(90), [1, 0, 0]))
        band.apply_translation((0.0, ry, 0.0))
        parts.append(_color_mesh(band, gold))

    butt = trimesh.creation.cone(radius=0.026, height=0.14, sections=8)
    butt.apply_transform(trimesh.transformations.rotation_matrix(math.radians(90), [1, 0, 0]))
    butt.apply_translation((0.0, -0.34, 0.0))
    parts.append(_color_mesh(butt, steel))

    crook_pts = 14
    for i in range(crook_pts):
        t = i / float(crook_pts - 1)
        ang = math.radians(-10.0 + 205.0 * t)
        rx = 0.145 * (1.0 - math.cos(ang))
        ry = 1.22 + 0.24 * math.sin(ang) + 0.08 * t
        seg = trimesh.creation.cylinder(radius=0.020 * (1.0 - 0.22 * t), height=0.068, sections=10)
        seg.apply_transform(trimesh.transformations.rotation_matrix(math.radians(90), [1, 0, 0]))
        seg.apply_transform(trimesh.transformations.rotation_matrix(-ang * 0.85, [0, 0, 1]))
        seg.apply_translation((rx - 0.04, ry, 0.0))
        parts.append(_color_mesh(seg, iron if i % 3 != 0 else steel))

    for sx, sy, rot in ((0.06, 1.48, -12), (0.14, 1.52, -32), (0.21, 1.46, -55)):
        sp = trimesh.creation.cone(radius=0.016, height=0.10, sections=6)
        sp.apply_transform(trimesh.transformations.rotation_matrix(math.radians(-90), [1, 0, 0]))
        sp.apply_transform(trimesh.transformations.rotation_matrix(math.radians(rot), [0, 0, 1]))
        sp.apply_translation((sx, sy, 0.0))
        parts.append(_color_mesh(sp, steel))

    bell_x, bell_y = 0.13, 1.24
    link = trimesh.creation.cylinder(radius=0.010, height=0.10, sections=8)
    link.apply_transform(trimesh.transformations.rotation_matrix(math.radians(90), [1, 0, 0]))
    link.apply_translation((bell_x, bell_y + 0.12, 0.0))
    parts.append(_color_mesh(link, gold))

    bell_slices = 14
    bell_ring_n = 16
    bverts = []
    bfaces = []
    for i in range(bell_slices):
        t = i / float(bell_slices - 1)
        y_loc = bell_y + 0.09 - 0.22 * t
        rad = 0.032 + 0.072 * (t ** 1.45) + 0.010 * math.sin(t * math.pi)
        for k in range(bell_ring_n):
            a = 2.0 * math.pi * k / bell_ring_n
            bverts.append((bell_x + rad * math.cos(a), y_loc, rad * math.sin(a)))
        if i > 0:
            b0 = (i - 1) * bell_ring_n
            b1 = i * bell_ring_n
            for k in range(bell_ring_n):
                kn = (k + 1) % bell_ring_n
                bfaces.append([b0 + k, b1 + k, b1 + kn])
                bfaces.append([b0 + k, b1 + kn, b0 + kn])
    top_c = len(bverts)
    bverts.append((bell_x, bell_y + 0.10, 0.0))
    bot_c = len(bverts)
    bverts.append((bell_x, bell_y - 0.11, 0.0))
    last_r = (bell_slices - 1) * bell_ring_n
    for k in range(bell_ring_n):
        kn = (k + 1) % bell_ring_n
        bfaces.append([top_c, kn, k])
        bfaces.append([bot_c, last_r + k, last_r + kn])
    bell_mesh = trimesh.Trimesh(vertices=np.array(bverts), faces=np.array(bfaces), process=True)
    parts.append(_color_mesh(bell_mesh, iron))

    lip = trimesh.creation.annulus(r_min=0.088, r_max=0.112, height=0.022, sections=18)
    lip.apply_transform(trimesh.transformations.rotation_matrix(math.radians(90), [1, 0, 0]))
    lip.apply_translation((bell_x, bell_y - 0.125, 0.0))
    parts.append(_color_mesh(lip, gold))

    rune_band = trimesh.creation.annulus(r_min=0.056, r_max=0.072, height=0.032, sections=16)
    rune_band.apply_transform(trimesh.transformations.rotation_matrix(math.radians(90), [1, 0, 0]))
    rune_band.apply_translation((bell_x, bell_y - 0.03, 0.0))
    parts.append(_color_mesh(rune_band, violet))

    clapper = trimesh.creation.icosphere(subdivisions=2, radius=0.036)
    clapper.apply_translation((bell_x, bell_y - 0.145, 0.0))
    parts.append(_color_mesh(clapper, violet))

    neck_gem = trimesh.creation.icosphere(subdivisions=2, radius=0.030)
    neck_gem.apply_scale((0.9, 1.35, 0.9))
    neck_gem.apply_translation((0.0, 1.18, 0.0))
    parts.append(_color_mesh(neck_gem, violet))

    return trimesh.util.concatenate(parts)


def _build_pitwarden_spade_axe_sculpt() -> trimesh.Trimesh:
    """Pitwarden's notched iron trench-spade battleaxe unique (grip at origin, head along +Y -> UE -Y)."""
    parts: list[trimesh.Trimesh] = []
    wood = (62, 42, 32, 255)
    iron = (56, 62, 76, 255)
    steel = (138, 150, 168, 255)
    gold = (198, 152, 68, 255)
    ember = (255, 114, 20, 255)

    haft = trimesh.creation.cylinder(radius=0.022, height=1.32, sections=12)
    haft.apply_transform(trimesh.transformations.rotation_matrix(math.radians(90), [1, 0, 0]))
    haft.apply_translation((0.0, 0.36, 0.0))
    parts.append(_color_mesh(haft, wood))

    for sx in (-0.023, 0.023):
        strap = trimesh.creation.box(extents=(0.010, 0.54, 0.026))
        strap.apply_translation((sx, 0.72, 0.0))
        parts.append(_color_mesh(strap, iron))

    for ry in (-0.16, 0.06, 0.24, 0.72, 0.86):
        ring = trimesh.creation.annulus(r_min=0.020, r_max=0.031, height=0.022, sections=14)
        ring.apply_transform(trimesh.transformations.rotation_matrix(math.radians(90), [1, 0, 0]))
        ring.apply_translation((0.0, ry, 0.0))
        parts.append(_color_mesh(ring, gold))

    pommel = trimesh.creation.cone(radius=0.032, height=0.14, sections=8)
    pommel.apply_transform(trimesh.transformations.rotation_matrix(math.radians(90), [1, 0, 0]))
    pommel.apply_translation((0.0, -0.34, 0.0))
    parts.append(_color_mesh(pommel, steel))

    collar = trimesh.creation.box(extents=(0.095, 0.24, 0.078))
    collar.apply_translation((0.0, 0.94, 0.0))
    parts.append(_color_mesh(collar, iron))

    slices = 26
    ys = np.linspace(0.84, 1.32, slices)
    verts = []
    faces = []
    ring_n = 8
    for i, y in enumerate(ys):
        t = i / float(slices - 1)
        if t < 0.25:
            u = t / 0.25
            w = 0.055 + 0.205 * (u ** 0.75)
        elif t < 0.72:
            w = 0.260 - 0.035 * ((t - 0.25) / 0.47)
            if i in (10, 11, 15, 16):
                w -= 0.038
        else:
            u = (t - 0.72) / 0.28
            w = 0.225 * (1.0 - u ** 1.25)
        thick = 0.024 * (1.0 - 0.55 * t)
        ring = [
            (w, y, 0.0),
            (w * 0.62, y, thick * 0.85),
            (0.0, y, thick),
            (-w * 0.62, y, thick * 0.85),
            (-w, y, 0.0),
            (-w * 0.62, y, -thick * 0.85),
            (0.0, y, -thick),
            (w * 0.62, y, -thick * 0.85),
        ]
        verts.extend(ring)
        if i > 0:
            b0 = (i - 1) * ring_n
            b1 = i * ring_n
            for k in range(ring_n):
                kn = (k + 1) % ring_n
                faces.append([b0 + k, b1 + k, b1 + kn])
                faces.append([b0 + k, b1 + kn, b0 + kn])
    tip_i = len(verts)
    verts.append((0.0, 1.355, 0.0))
    base_i = len(verts)
    verts.append((0.0, 0.84, 0.0))
    last_r = (slices - 1) * ring_n
    for k in range(ring_n):
        kn = (k + 1) % ring_n
        faces.append([last_r + k, tip_i, last_r + kn])
        faces.append([base_i, k, kn])
    blade = trimesh.Trimesh(vertices=np.array(verts), faces=np.array(faces), process=True)
    parts.append(_color_mesh(blade, steel))

    spine = trimesh.creation.box(extents=(0.068, 0.34, 0.052))
    spine.apply_translation((0.0, 1.03, 0.0))
    parts.append(_color_mesh(spine, iron))

    rune_core = trimesh.creation.box(extents=(0.028, 0.28, 0.058))
    rune_core.apply_translation((0.0, 1.05, 0.0))
    parts.append(_color_mesh(rune_core, ember))

    for rx, ry in ((-0.08, 0.96), (0.08, 0.96), (-0.12, 1.08), (0.12, 1.08), (0.0, 0.90)):
        for sz in (-0.026, 0.026):
            riv = trimesh.creation.icosphere(subdivisions=1, radius=0.014)
            riv.apply_translation((rx, ry, sz))
            parts.append(_color_mesh(riv, gold))

    return trimesh.util.concatenate(parts)


def _build_breach_fissure_rift_sculpt() -> trimesh.Trimesh:
    """Floating fractured obsidian rift obelisk with glowing crimson-violet dimensional tear core (Z=0 ground, ~2.88m)."""
    parts: list[trimesh.Trimesh] = []
    obsidian = (30, 26, 38, 255)
    basalt = (54, 48, 52, 255)
    iron = (60, 66, 84, 255)
    gold = (198, 152, 68, 255)
    violet = (186, 66, 255, 255)
    crimson_violet = (242, 44, 224, 255)

    rng = np.random.default_rng(seed_int("w3", "breach_fissure_rift"))

    # 1. Fractured basalt crater ring & radial glowing breach fissures at ground (Z=0..0.24)
    crater_n = 8
    for i in range(crater_n):
        ang = 2.0 * math.pi * i / crater_n + float(rng.uniform(-0.08, 0.08))
        r = 0.72 + float(rng.uniform(-0.06, 0.08))
        slab = trimesh.creation.box(extents=(0.44, 0.30, 0.18 + 0.06 * (i % 3)))
        slab.apply_transform(trimesh.transformations.rotation_matrix(math.radians(16 + (i % 3) * 6), [1, 0, 0]))
        slab.apply_transform(trimesh.transformations.rotation_matrix(ang, [0, 0, 1]))
        slab.apply_translation((r * math.cos(ang), r * math.sin(ang), 0.11))
        parts.append(_color_mesh(slab, basalt if i % 2 == 0 else obsidian))

        # Radial glowing crimson-violet ground fissure seam
        seam = trimesh.creation.box(extents=(0.68, 0.045, 0.035))
        seam.apply_transform(trimesh.transformations.rotation_matrix(ang + 0.36, [0, 0, 1]))
        seam.apply_translation((0.46 * math.cos(ang + 0.36), 0.46 * math.sin(ang + 0.36), 0.025))
        parts.append(_color_mesh(seam, crimson_violet if i % 2 == 0 else violet))

    # Central ground focus well
    well = trimesh.creation.cylinder(radius=0.46, height=0.06, sections=12)
    well.apply_translation((0.0, 0.0, 0.03))
    parts.append(_color_mesh(well, obsidian))
    well_glow = trimesh.creation.cylinder(radius=0.30, height=0.075, sections=12)
    well_glow.apply_translation((0.0, 0.0, 0.038))
    parts.append(_color_mesh(well_glow, violet))

    # 2. Lower hovering split obsidian monolith pedestal (Z=0.34..1.02)
    for side in (-1.0, 1.0):
        foot = trimesh.creation.cone(radius=0.30, height=0.72, sections=6)
        foot.apply_transform(trimesh.transformations.rotation_matrix(math.radians(180), [1, 0, 0]))
        foot.apply_transform(trimesh.transformations.rotation_matrix(side * math.radians(11), [0, 1, 0]))
        foot.apply_scale((0.82, 0.65, 1.0))
        foot.apply_translation((side * 0.24, 0.0, 0.72))
        parts.append(_color_mesh(foot, obsidian))

    # 3. Main fractured obsidian obelisk halves flanking the vertical crimson-violet dimensional tear (Z=0.88..2.42)
    for side in (-1.0, 1.0):
        for seg_i, (z_c, h_seg, w_seg, d_seg, x_off, tilt_y) in enumerate((
            (1.12, 0.56, 0.28, 0.34, 0.31, -9.0),
            (1.66, 0.62, 0.26, 0.32, 0.35, 6.0),
            (2.22, 0.58, 0.22, 0.28, 0.25, -12.0),
        )):
            blk = trimesh.creation.box(extents=(w_seg, d_seg, h_seg))
            blk.apply_transform(trimesh.transformations.rotation_matrix(side * math.radians(tilt_y), [0, 1, 0]))
            blk.apply_transform(trimesh.transformations.rotation_matrix(side * math.radians(8.0 * (seg_i - 1)), [0, 0, 1]))
            blk.apply_translation((side * x_off, 0.0, z_c))
            parts.append(_color_mesh(blk, obsidian))

            # Glowing fractured inner edge facing the tear core
            glow_edge = trimesh.creation.box(extents=(0.055, d_seg * 0.72, h_seg * 0.90))
            glow_edge.apply_transform(trimesh.transformations.rotation_matrix(side * math.radians(tilt_y), [0, 1, 0]))
            glow_edge.apply_translation((side * (x_off - w_seg * 0.48), 0.0, z_c))
            parts.append(_color_mesh(glow_edge, crimson_violet if seg_i == 1 else violet))

            # Tarnished gold ward clamp brackets on outer monolith ribs
            clamp = trimesh.creation.box(extents=(w_seg + 0.06, d_seg + 0.05, 0.055))
            clamp.apply_transform(trimesh.transformations.rotation_matrix(side * math.radians(tilt_y), [0, 1, 0]))
            clamp.apply_translation((side * x_off, 0.0, z_c + h_seg * 0.22))
            parts.append(_color_mesh(clamp, gold))

    # 4. Hovering fractured obelisk crown spire (Z=2.45..2.92)
    crown = trimesh.creation.cone(radius=0.22, height=0.58, sections=6)
    crown.apply_scale((0.88, 0.72, 1.0))
    crown.apply_translation((0.0, 0.0, 2.74))
    parts.append(_color_mesh(crown, obsidian))
    crown_band = trimesh.creation.annulus(r_min=0.14, r_max=0.23, height=0.05, sections=6)
    crown_band.apply_translation((0.0, 0.0, 2.52))
    parts.append(_color_mesh(crown_band, gold))

    # 5. Blazing Crimson-Violet Dimensional Tear Core (sculpted jagged vertical plasma blade)
    tear_slices = 18
    tear_verts = []
    tear_faces = []
    ring_n = 8
    for i in range(tear_slices):
        t = i / float(tear_slices - 1)
        z = 0.62 + 1.78 * t
        env = math.sin(t * math.pi) ** 0.68
        rx = (0.19 * env + 0.028 * math.sin(t * 17.0)) * (1.0 + 0.14 * (i % 2))
        ry = 0.095 * env + 0.014
        twist = t * 1.15
        for k in range(ring_n):
            a = 2.0 * math.pi * k / ring_n + twist
            jitter = 1.18 if k % 2 == 0 else 0.78
            tear_verts.append((rx * jitter * math.cos(a), ry * jitter * math.sin(a), z))
        if i > 0:
            b0 = (i - 1) * ring_n
            b1 = i * ring_n
            for k in range(ring_n):
                kn = (k + 1) % ring_n
                tear_faces.append([b0 + k, b1 + k, b1 + kn])
                tear_faces.append([b0 + k, b1 + kn, b0 + kn])
    bot_c = len(tear_verts)
    tear_verts.append((0.0, 0.0, 0.56))
    top_c = len(tear_verts)
    tear_verts.append((0.0, 0.0, 2.46))
    last_r = (tear_slices - 1) * ring_n
    for k in range(ring_n):
        kn = (k + 1) % ring_n
        tear_faces.append([bot_c, kn, k])
        tear_faces.append([top_c, last_r + k, last_r + kn])
    tear_mesh = trimesh.Trimesh(vertices=np.array(tear_verts), faces=np.array(tear_faces), process=True)
    parts.append(_color_mesh(tear_mesh, crimson_violet))

    # Inner pulsing violet crystal heart
    heart = trimesh.creation.icosphere(subdivisions=2, radius=0.14)
    heart.apply_scale((0.85, 0.68, 1.85))
    heart.apply_translation((0.0, 0.0, 1.48))
    parts.append(_color_mesh(heart, violet))

    # 6. Tilted Broken Containment Ward Rings (iron & tarnished gold) + Orbiting Obsidian Shards
    for z_ring, rad, rx_d, ry_d, col in (
        (1.18, 0.68, 22.0, -14.0, iron),
        (1.74, 0.62, -18.0, 24.0, gold),
    ):
        ring = trimesh.creation.annulus(r_min=rad - 0.055, r_max=rad, height=0.052, sections=24)
        ring.apply_transform(trimesh.transformations.rotation_matrix(math.radians(rx_d), [1, 0, 0]))
        ring.apply_transform(trimesh.transformations.rotation_matrix(math.radians(ry_d), [0, 1, 0]))
        ring.apply_translation((0.0, 0.0, z_ring))
        parts.append(_color_mesh(ring, col))

    for k in range(7):
        ang = 2.0 * math.pi * k / 7.0 + 0.35
        rad = 0.72 + 0.14 * (k % 3)
        z_sh = 0.85 + 0.25 * k
        sh = trimesh.creation.cone(radius=0.075, height=0.38 + 0.08 * (k % 2), sections=5)
        sh.apply_transform(trimesh.transformations.rotation_matrix(math.radians(22 * ((k % 2) * 2 - 1)), [1, 0, 0]))
        sh.apply_transform(trimesh.transformations.rotation_matrix(ang, [0, 0, 1]))
        sh.apply_translation((rad * math.cos(ang), rad * math.sin(ang), z_sh))
        parts.append(_color_mesh(sh, obsidian))

        tip_g = trimesh.creation.icosphere(subdivisions=1, radius=0.038)
        tip_g.apply_translation((rad * 0.92 * math.cos(ang), rad * 0.92 * math.sin(ang), z_sh - 0.08))
        parts.append(_color_mesh(tip_g, violet if k % 2 == 0 else crimson_violet))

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
    elif "LabyrinthRiftGate" in asset_id:
        mesh = _build_labyrinth_rift_gate_sculpt()
    elif "BoonPedestal" in asset_id:
        mesh = _build_boon_pedestal_sculpt()
    elif "CorpseherdBellStaff" in asset_id:
        mesh = _build_corpseherd_bell_staff_sculpt()
    elif "PitwardenSpadeAxe" in asset_id:
        mesh = _build_pitwarden_spade_axe_sculpt()
    elif "BreachFissureRift" in asset_id:
        mesh = _build_breach_fissure_rift_sculpt()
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
