"""Tests for the shared 4-channel tileable detail noise LUT and Desktop BCn / Mobile ASTC texture budget gate."""
from __future__ import annotations

import math
import sys
import unittest
from pathlib import Path

TESTS_DIR = Path(__file__).resolve().parent
SCRIPTS_DIR = TESTS_DIR.parent
if str(SCRIPTS_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPTS_DIR))
if str(TESTS_DIR) not in sys.path:
    sys.path.insert(0, str(TESTS_DIR))

from abyss_content import manifest, paths, pngio, texture_budget  # noqa: E402
import fake_unreal  # noqa: E402


class DetailNoiseLutTests(unittest.TestCase):
    def test_detail_noise_exists_and_is_seamless_4ch_rgba(self) -> None:
        png_path = paths.EXPORT_DIR / "Textures" / f"{paths.T_DETAIL_NOISE}.png"
        self.assertTrue(png_path.is_file(), f"Missing shared detail noise LUT: {png_path}")
        info = pngio.read_png_info(png_path)
        self.assertEqual((info.width, info.height, info.bit_depth, info.color_type), (256, 256, 8, 6))

        w, h, rgba = pngio.decode_png_rgba(png_path.read_bytes())
        self.assertEqual((w, h), (256, 256))
        self.assertEqual(len(rgba), 256 * 256 * 4)

        # Verify every channel carries meaningful variance (not blank/flat) and seamless toroidal wrap edges.
        for ch, label in enumerate(("R:fBm", "G:WorleyRidge", "B:MicroGrain", "A:Strata")):
            vals = [rgba[i] for i in range(ch, len(rgba), 4)]
            mean = sum(vals) / len(vals)
            var = sum((v - mean) * (v - mean) for v in vals) / len(vals)
            std = math.sqrt(var)
            self.assertGreater(std, 18.0, f"{label} channel looks flat (std={std:.2f})")

            # Compare wrap-edge delta vs interior neighbor delta in both X and Y
            edge_x = sum(abs(vals[y * w + 0] - vals[y * w + (w - 1)]) for y in range(h)) / float(h)
            edge_y = sum(abs(vals[0 * w + x] - vals[(h - 1) * w + x]) for x in range(w)) / float(w)
            intr_x = sum(abs(vals[y * w + x + 1] - vals[y * w + x]) for y in range(h) for x in range(w - 1)) / float(
                h * (w - 1)
            )
            intr_y = sum(abs(vals[(y + 1) * w + x] - vals[y * w + x]) for y in range(h - 1) for x in range(w)) / float(
                (h - 1) * w
            )
            ratio_x = edge_x / max(intr_x, 1e-4)
            ratio_y = edge_y / max(intr_y, 1e-4)
            self.assertLess(ratio_x, 1.45, f"{label} X wrap seam ratio too high: {ratio_x:.2f}")
            self.assertLess(ratio_y, 1.45, f"{label} Y wrap seam ratio too high: {ratio_y:.2f}")

    def test_detail_noise_classification_and_wrap_import_settings(self) -> None:
        sys.modules["unreal"] = fake_unreal.MOD
        from abyss_content.ue import textures as ue_textures

        kind, folder, srgb = manifest.classify_texture(paths.T_DETAIL_NOISE)
        self.assertEqual((kind, folder, srgb), ("mask", paths.TEXTURES_DIR, False))
        cfg = ue_textures.settings_for(kind, 256, 256, name=paths.T_DETAIL_NOISE)
        self.assertFalse(cfg["srgb"])
        self.assertEqual(cfg["compression_settings"], "TextureCompressionSettings.TC_DEFAULT")
        self.assertEqual(cfg["filter"], "TextureFilter.TF_TRILINEAR")
        self.assertEqual(cfg["address_x"], "TextureAddress.TA_WRAP")
        self.assertEqual(cfg["address_y"], "TextureAddress.TA_WRAP")
        self.assertEqual(cfg["max_texture_size"], 0)


class TextureBudgetGateTests(unittest.TestCase):
    def test_manifest_texture_budgets_and_compression_contracts(self) -> None:
        sys.modules["unreal"] = fake_unreal.MOD
        from abyss_content.ue import textures as ue_textures

        plan = manifest.build_plan(paths.MANIFEST_PATH)
        self.assertEqual(plan.errors, [], "\n".join(str(p) for p in plan.errors))
        planned_names = {t.name for t in plan.textures}
        self.assertIn(paths.T_DETAIL_NOISE, planned_names)

        rep = texture_budget.estimate_plan_textures(plan.textures)
        self.assertEqual(len(rep.entries), len(plan.textures))
        self.assertGreater(len(rep.entries), 500)

        violations = texture_budget.check_budget(rep)
        self.assertEqual(violations, [], "\n".join(violations))

        # Mobile ASTC footprint must beat Desktop BCn significantly
        self.assertLess(rep.mobile_mib, rep.desktop_mib * 0.65)

        # Verify UI icons/portraits enforce SimpleAverage mips + BC7, palettes stay TF_NEAREST + NO_MIPMAPS
        for t in plan.textures:
            cfg = ue_textures.settings_for(t.kind, 0, 0, name=t.name)
            if t.kind in ("palette_bc", "palette_n", "palette_p", "palette_orm", "data"):
                self.assertEqual(cfg["filter"], "TextureFilter.TF_NEAREST", t.name)
                self.assertEqual(cfg["mip_gen_settings"], "TextureMipGenSettings.TMGS_NO_MIPMAPS", t.name)
                self.assertTrue(cfg["never_stream"], t.name)
            elif t.kind in ("ui_icon", "ui_portrait"):
                self.assertEqual(cfg["compression_settings"], "TextureCompressionSettings.TC_BC7", t.name)
                self.assertEqual(cfg["mip_gen_settings"], "TextureMipGenSettings.TMGS_SIMPLE_AVERAGE", t.name)
                self.assertTrue(cfg["never_stream"], t.name)

    def test_ring_annulus_geometry_matches_quad_uvs_and_cuts_overdraw(self) -> None:
        sys.modules["unreal"] = fake_unreal.MOD
        from abyss_content.ue import fxmeshes

        verts, uvs, tris = fxmeshes.ring_annulus_geometry()
        self.assertEqual(len(verts), fxmeshes.RING_ANNULUS_SEGMENTS * 2)
        self.assertEqual(len(uvs), len(verts))
        self.assertEqual(len(tris), fxmeshes.RING_ANNULUS_SEGMENTS * 2)

        # Every vertex UV must match SM_FX_Quad's exact linear mapping: u=(x+50)/100, v=(50-y)/100
        for (x, y), (u, v) in zip(verts, uvs):
            self.assertAlmostEqual(u, (x + 50.0) / 100.0, places=6)
            self.assertAlmostEqual(v, (50.0 - y) / 100.0, places=6)
            self.assertGreaterEqual(u, -1e-6)
            self.assertLessEqual(u, 1.0 + 1e-6)
            self.assertGreaterEqual(v, -1e-6)
            self.assertLessEqual(v, 1.0 + 1e-6)

        # Compute total triangle area vs full 100x100 cm quad (10000 cm^2): must eliminate >50% rasterized area
        area = 0.0
        for a, b, c in tris:
            x0, y0 = verts[a]
            x1, y1 = verts[b]
            x2, y2 = verts[c]
            area += 0.5 * abs((x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0))
        self.assertLess(area, 5000.0)
        self.assertGreater(area, 4000.0)


if __name__ == "__main__":
    unittest.main()
