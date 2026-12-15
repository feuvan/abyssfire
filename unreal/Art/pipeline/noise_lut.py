"""Deterministic pure-Python generator for the shared 256x256 tileable 4-channel micro-detail noise LUT.

Output: `unreal/Art/Export/Textures/T_AF_DetailNoise.png` (8-bit RGBA, linear, toroidal wrap).
Channels:
  - R: Seamless 3-octave periodic value fBm (medium stone/cloth macro grain, C2 quintic fade)
  - G: Seamless periodic Worley cellular ridge (F2 - F1 cracks / rock facets / hammered metal)
  - B: Seamless high-frequency micro-grain (stone pores / brushed metallic sheen)
  - A: Seamless anisotropic strata streaks (cliff stratification / weathered wood grain)

Zero third-party dependencies (stdlib + `abyss_content.pngio`). Byte-identical across runs.
"""
from __future__ import annotations

import math
import sys
from pathlib import Path

PIPELINE_DIR = Path(__file__).resolve().parent
UNREAL_DIR = PIPELINE_DIR.parent.parent
SCRIPTS_DIR = UNREAL_DIR / "Scripts"
if str(SCRIPTS_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPTS_DIR))

from abyss_content import paths, pngio  # noqa: E402

SIZE = 256
OUTPUT_PATH = paths.EXPORT_DIR / "Textures" / f"{paths.T_DETAIL_NOISE}.png"


def _hash2(ix: int, iy: int, seed: int) -> float:
    """Deterministic 2D integer hash -> [0.0, 1.0)."""
    n = (ix * 374761393 + iy * 668265263 + seed * 1442695041) & 0xFFFFFFFF
    n = ((n ^ (n >> 13)) * 1274126177) & 0xFFFFFFFF
    n = (n ^ (n >> 16)) & 0xFFFFFFFF
    return n / 4294967296.0


def _fade(t: float) -> float:
    return t * t * t * (t * (t * 6.0 - 15.0) + 10.0)


def _value_noise_periodic(u: float, v: float, px: int, py: int, seed: int) -> float:
    """Bilinear C2 periodic value noise over [0, 1)^2 with integer periods (px, py)."""
    fx = (u % 1.0) * px
    fy = (v % 1.0) * py
    x0 = int(math.floor(fx))
    y0 = int(math.floor(fy))
    tx = _fade(fx - x0)
    ty = _fade(fy - y0)
    x0m = x0 % px
    x1m = (x0 + 1) % px
    y0m = y0 % py
    y1m = (y0 + 1) % py
    v00 = _hash2(x0m, y0m, seed)
    v10 = _hash2(x1m, y0m, seed)
    v01 = _hash2(x0m, y1m, seed)
    v11 = _hash2(x1m, y1m, seed)
    nx0 = v00 + (v10 - v00) * tx
    nx1 = v01 + (v11 - v01) * tx
    return nx0 + (nx1 - nx0) * ty


def _build_worley_points(period: int, seed: int) -> list[tuple[float, float]]:
    pts: list[tuple[float, float]] = []
    for cy in range(period):
        for cx in range(period):
            jx = 0.15 + 0.70 * _hash2(cx, cy, seed)
            jy = 0.15 + 0.70 * _hash2(cx, cy, seed + 97)
            pts.append((cx + jx, cy + jy))
    return pts


def _worley_ridge_periodic(u: float, v: float, period: int, pts: list[tuple[float, float]]) -> float:
    """Periodic Worley cellular ridge (F2 - F1) normalized cleanly into [0, 1]."""
    fx = (u % 1.0) * period
    fy = (v % 1.0) * period
    cx0 = int(math.floor(fx))
    cy0 = int(math.floor(fy))
    f1 = 1e9
    f2 = 1e9
    for dy in (-1, 0, 1):
        ny = (cy0 + dy) % period
        row = ny * period
        for dx in (-1, 0, 1):
            nx = (cx0 + dx) % period
            px, py = pts[row + nx]
            ddx = fx - (px + ((cx0 + dx) - nx))
            ddy = fy - (py + ((cy0 + dy) - ny))
            d2 = ddx * ddx + ddy * ddy
            if d2 < f1:
                f2 = f1
                f1 = d2
            elif d2 < f2:
                f2 = d2
    ridge = math.sqrt(f2) - math.sqrt(f1)
    # Typical F2 - F1 lies in [0.0, ~0.75]; remap gently to span [0, 1]
    return max(0.0, min(1.0, ridge / 0.65))


def _clamp_u8(val: float) -> int:
    return max(0, min(255, int(math.floor(val * 255.0 + 0.5))))


def generate_detail_noise_rgba(size: int = SIZE) -> bytes:
    """Generate deterministic `size x size` RGBA8 bytes for `T_AF_DetailNoise`."""
    worley_p = 12
    worley_pts = _build_worley_points(worley_p, seed=313)
    out = bytearray(size * size * 4)
    idx = 0
    inv = 1.0 / float(size)
    for y in range(size):
        v = y * inv
        for x in range(size):
            u = x * inv
            # R: 3-octave periodic value fBm (periods 8, 16, 32)
            r = (
                0.55 * _value_noise_periodic(u, v, 8, 8, 11)
                + 0.30 * _value_noise_periodic(u, v, 16, 16, 29)
                + 0.15 * _value_noise_periodic(u, v, 32, 32, 53)
            )
            # G: periodic Worley cellular ridge (rock fractures / hammered dimples)
            g = _worley_ridge_periodic(u, v, worley_p, worley_pts)
            # B: high-frequency micro-grain (periods 48, 96)
            b = (
                0.60 * _value_noise_periodic(u, v, 48, 48, 101)
                + 0.40 * _value_noise_periodic(u, v, 96, 96, 149)
            )
            # A: anisotropic horizontal strata streaks with subtle periodic wave warp
            warp = 0.035 * (r - 0.5)
            a = (
                0.62 * _value_noise_periodic(u, v + warp, 4, 24, 211)
                + 0.38 * _value_noise_periodic(u, v + 0.5 * warp, 8, 48, 257)
            )
            out[idx] = _clamp_u8(r)
            out[idx + 1] = _clamp_u8(g)
            out[idx + 2] = _clamp_u8(b)
            out[idx + 3] = _clamp_u8(a)
            idx += 4
    return bytes(out)


def main() -> int:
    rgba = generate_detail_noise_rgba(SIZE)
    changed = pngio.write_png(OUTPUT_PATH, SIZE, SIZE, rgba)
    state = "wrote" if changed else "unchanged"
    print(f"[noise_lut] {state} {OUTPUT_PATH} ({SIZE}x{SIZE} RGBA8)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
