"""Abyssfire 3A Asset Forge pipeline package (`unreal/Art/pipeline/`).

Shared paths, deterministic seeding, Abyssfire dark-fantasy color bible LUT constants,
ImageMagick helper, and safe `manifest.json` merge utilities.
"""
from __future__ import annotations

import hashlib
import json
import os
import shutil
import subprocess
from pathlib import Path
from typing import Any

PIPELINE_DIR = Path(__file__).resolve().parent
ART_DIR = PIPELINE_DIR.parent
UNREAL_DIR = ART_DIR.parent
REPO_DIR = UNREAL_DIR.parent
EXPORT_DIR = ART_DIR / "Export"
PALETTES_DIR = ART_DIR / "blender" / "palettes"
CACHE_DIR = PIPELINE_DIR / "cache"
CONCEPTS_DIR = PIPELINE_DIR / "concepts"
MANIFEST_PATH = EXPORT_DIR / "manifest.json"

BLENDER_BIN = Path(os.environ.get("AF_BLENDER_BIN", "/Applications/Blender.app/Contents/MacOS/Blender"))
MAGICK_BIN = Path(shutil.which("magick") or "/opt/homebrew/bin/magick")

# Abyssfire dark-fantasy color bible anchors (dark-gold / crimson / ash / obsidian / ember)
COLOR_BIBLE = {
    "obsidian": (20, 18, 25),
    "ash_dark": (46, 43, 40),
    "ash_mid": (76, 73, 64),
    "ash_light": (138, 132, 120),
    "crimson_deep": (98, 19, 29),
    "crimson_bright": (184, 42, 46),
    "gold_tarnished": (166, 126, 62),
    "gold_bright": (224, 184, 102),
    "ember": (255, 138, 42),
    "ember_hot": (255, 208, 138),
    "frost": (118, 196, 232),
    "arcane": (138, 114, 238),
    "shadow": (92, 44, 132),
    "steel": (154, 166, 186),
    "iron": (75, 83, 102),
}


def seed_int(*parts: str) -> int:
    h = hashlib.sha256("::".join(parts).encode("utf-8")).digest()
    return int.from_bytes(h[:4], "big")


def run_magick(args: list[str], check: bool = True) -> subprocess.CompletedProcess[str]:
    if not MAGICK_BIN.exists():
        raise FileNotFoundError(f"ImageMagick not found at {MAGICK_BIN}")
    return subprocess.run([str(MAGICK_BIN), *args], capture_output=True, text=True, check=check)


def load_manifest(path: Path = MANIFEST_PATH) -> dict[str, Any]:
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def save_manifest(data: dict[str, Any], path: Path = MANIFEST_PATH) -> None:
    """Writes manifest.json matching kit/export.py:231 (indent=1, sort_keys=True, ensure_ascii=True)."""
    tmp = path.with_suffix(".json.tmp")
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump(data, f, indent=1, sort_keys=True, ensure_ascii=True)
        f.write("\n")
    os.replace(tmp, path)
