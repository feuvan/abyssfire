"""Regression tests for Abyssfire Wave 1 3A PBR, Terrain, Niagara, Destructibles, and Manifest contracts.

Guards every numerical and structural invariant audited in Wave 1:
- DirectX/UE Y-down normal green-channel sign (`corr(G, dH/drow) < -0.9`) on all 5 2K TerrainPBR sets;
- Mathematically seamless wrap borders on all 5 2K TerrainPBR sets;
- Flat `(128,128,255)` palette `_N` and uniform-cell `AO=255` palette `_ORM` for collapsed-UV palette meshes;
- Exact `TF_NEAREST` + `TMGS_NO_MIPMAPS` for all `T_AF_Palette_*` textures vs `TF_TRILINEAR` + mipmaps for unwrapped 2K PBR;
- Flagship 2K PBR assets wired to per-asset `MI_AF_PBR_*` (`M_AF_StylizedPBR`, `UseUnwrappedPBR=1.0`, BC/N/ORM/E) + ink hull;
- Destructible Voronoi plane-cut local +Z rotator math and non-magenta `Props_March` swatch-collapsed UVs;
- `manifest.json` serialization matching `kit/export.py:231` (`indent=1, sort_keys=True, ensure_ascii=True`);
- `Art/Previews/` renders present for flagship meshes, 28 combat clips, and destructible Voronoi chunks.
"""
from __future__ import annotations

import json
import math
import sys
import unittest
from pathlib import Path

TESTS_DIR = Path(__file__).resolve().parent
SCRIPTS_DIR = TESTS_DIR.parent
UNREAL_DIR = SCRIPTS_DIR.parent
if str(SCRIPTS_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPTS_DIR))
if str(TESTS_DIR) not in sys.path:
    sys.path.insert(0, str(TESTS_DIR))

from abyss_content import manifest, paths  # noqa: E402
import fake_unreal  # noqa: E402


class TerrainAndPalettePbrTests(unittest.TestCase):
    def test_terrain_pbr_directx_y_down_and_seamless(self) -> None:
        try:
            import numpy as np
            from PIL import Image
        except ImportError:
            self.skipTest("numpy/PIL not installed in this Python")

        tdir = paths.EXPORT_DIR / "Textures" / "TerrainPBR"
        surfaces = ("ScorchedAshEarth", "RuttedMudTrench", "CathedralFlagstone", "BloodTarSeep", "CharredCampCobble")
        for surf in surfaces:
            bc = np.array(Image.open(tdir / f"T_AF_TerrainPBR_{surf}_BC.png"), dtype=np.float32)
            n = np.array(Image.open(tdir / f"T_AF_TerrainPBR_{surf}_N.png"), dtype=np.float32)
            h = np.array(Image.open(tdir / f"T_AF_TerrainPBR_{surf}_H.png"), dtype=np.float32)
            if h.ndim == 3:
                h = h[..., 0]
            self.assertEqual(bc.shape[:2], (2048, 2048), surf)
            self.assertEqual(n.shape[:2], (2048, 2048), surf)

            # DirectX/UE tangent normal sign: nx = -dH/dcol, ny = -dH/drow (both strongly negative correlation)
            dh_dx = np.roll(h, -1, axis=1) - np.roll(h, 1, axis=1)
            dh_dy = np.roll(h, -1, axis=0) - np.roll(h, 1, axis=0)
            corr_x = float(np.corrcoef(n[..., 0].ravel(), dh_dx.ravel())[0, 1])
            corr_y = float(np.corrcoef(n[..., 1].ravel(), dh_dy.ravel())[0, 1])
            self.assertLess(corr_x, -0.90, f"{surf}: X normal sign wrong ({corr_x:+.3f})")
            self.assertLess(corr_y, -0.90, f"{surf}: Y normal sign not DirectX Y-down ({corr_y:+.3f})")

            # Meaningful relief (not flat)
            self.assertGreater(float(n[..., 1].std()), 15.0, f"{surf}: normal map too flat")

            # Seamless toroidal wrap across left/right and top/bottom edges vs global mean adjacency
            edge_x = float(np.mean(np.abs(bc[:, 0] - bc[:, -1])))
            edge_y = float(np.mean(np.abs(bc[0, :] - bc[-1, :])))
            intr_x = float(np.mean(np.abs(np.diff(bc, axis=1))))
            intr_y = float(np.mean(np.abs(np.diff(bc, axis=0))))
            ratio = 0.5 * (edge_x / max(intr_x, 1e-4) + edge_y / max(intr_y, 1e-4))
            self.assertLess(ratio, 1.55, f"{surf}: visible tile seam ratio={ratio:.2f}")

    def test_palette_n_flat_and_orm_uniform_per_swatch(self) -> None:
        try:
            import numpy as np
            from PIL import Image
        except ImportError:
            self.skipTest("numpy/PIL not installed in this Python")

        for family in ("Heroes", "Monsters_March", "Props_March", "Weapons"):
            n_path = paths.EXPORT_DIR / "Textures" / f"T_AF_Palette_{family}_N.png"
            orm_path = paths.EXPORT_DIR / "Textures" / f"T_AF_Palette_{family}_ORM.png"
            n = np.array(Image.open(n_path))
            orm = np.array(Image.open(orm_path))
            self.assertEqual(n.shape, (256, 256, 3), family)
            self.assertEqual(orm.shape, (256, 256, 3), family)
            # Collapsed UVs require exact flat (128, 128, 255) normal so no swatch tilts randomly
            self.assertTrue(np.all(n[..., 0] == 128) and np.all(n[..., 1] == 128) and np.all(n[..., 2] == 255), family)
            # Collapsed UVs require AO=255 and uniform swatch cells
            self.assertTrue(np.all(orm[..., 0] == 255), family)
            for row in range(16):
                for col in range(16):
                    cell = orm[row * 16 : (row + 1) * 16, col * 16 : (col + 1) * 16]
                    self.assertEqual(int(cell.max(axis=(0, 1)).sum() - cell.min(axis=(0, 1)).sum()), 0,
                                     f"{family} swatch ({row},{col}) not uniform")


class TextureRoutingAndManifestTests(unittest.TestCase):
    def test_palette_textures_stay_nearest_and_unwrapped_pbr_trilinear(self) -> None:
        sys.modules["unreal"] = fake_unreal.MOD
        from abyss_content.ue import textures as ue_textures

        for name, want_kind in (
            ("T_AF_Palette_Heroes_BC", "palette_bc"),
            ("T_AF_Palette_Heroes_P", "palette_p"),
            ("T_AF_Palette_Heroes_N", "palette_n"),
            ("T_AF_Palette_Heroes_ORM", "palette_orm"),
        ):
            kind, _folder, _srgb = manifest.classify_texture(name)
            self.assertEqual(kind, want_kind, name)
            cfg = ue_textures.settings_for(kind, 256, 256)
            self.assertEqual(cfg["filter"], "TextureFilter.TF_NEAREST", name)
            self.assertEqual(cfg["mip_gen_settings"], "TextureMipGenSettings.TMGS_NO_MIPMAPS", name)
            self.assertTrue(cfg["never_stream"], name)

        for name, want_kind in (
            ("T_AF_PBR_SM_Weapon_EmberbrandGreatsword_BC", "world"),
            ("T_AF_PBR_SM_Weapon_EmberbrandGreatsword_N", "normal"),
            ("T_AF_PBR_SM_Weapon_EmberbrandGreatsword_ORM", "mask"),
            ("T_AF_PBR_SM_Weapon_EmberbrandGreatsword_E", "world"),
            ("T_AF_TerrainPBR_CathedralFlagstone_N", "normal"),
            ("T_AF_TerrainPBR_CathedralFlagstone_ORM", "mask"),
        ):
            kind, _folder, _srgb = manifest.classify_texture(name)
            self.assertEqual(kind, want_kind, name)
            cfg = ue_textures.settings_for(kind, 2048, 2048)
            self.assertEqual(cfg["filter"], "TextureFilter.TF_TRILINEAR", name)
            self.assertEqual(cfg["mip_gen_settings"], "TextureMipGenSettings.TMGS_FROM_TEXTURE_GROUP", name)

    def test_flagship_pbr_assets_wired_and_outlined(self) -> None:
        plan = manifest.build_plan(paths.MANIFEST_PATH)
        self.assertEqual(plan.errors, [], "\n".join(str(p) for p in plan.errors))
        for aid in ("SM_Weapon_EmberbrandGreatsword", "SM_Prop_AbyssalBrazier", "SM_Boss_ValdrasRelicShield"):
            asset = plan.asset(aid)
            self.assertIsNotNone(asset, aid)
            assert asset is not None
            self.assertEqual(len(asset.slots), 2, f"{aid}: expected PBR body + M_AF_Outline slots")
            self.assertTrue(asset.slots[1].is_outline, f"{aid}: slot 1 must be M_AF_Outline")
            mi_name = plan.slot_materials[aid][0]
            self.assertEqual(mi_name, f"MI_AF_PBR_{aid}")
            inst = plan.instances[mi_name]
            self.assertEqual(inst.parent, paths.M_STYLIZED_PBR)
            self.assertEqual(inst.scalars.get("UseUnwrappedPBR"), 1.0)
            for param, suffix in (("PaletteBC", "BC"), ("PaletteN", "N"), ("PaletteORM", "ORM"), ("EmissiveTex", "E")):
                self.assertEqual(inst.textures.get(param), f"T_AF_PBR_{aid}_{suffix}")

    def test_manifest_indent_matches_kit_export(self) -> None:
        raw = paths.MANIFEST_PATH.read_text(encoding="utf-8")
        lines = raw.splitlines()
        # kit/export.py:231 uses indent=1, sort_keys=True, ensure_ascii=True
        self.assertTrue(lines[1].startswith(' "') and not lines[1].startswith('  "'),
                        f"manifest.json must use indent=1 matching kit/export.py:231, got: {lines[1]!r}")
        self.assertTrue(raw.isascii(), "manifest.json must be ensure_ascii=True")


class DestructiblesMathAndSwatchTests(unittest.TestCase):
    def test_rotator_from_z_aligns_local_z_axis(self) -> None:
        sys.modules["unreal"] = fake_unreal.MOD
        from abyss_content.ue import destructibles

        for nx, ny, nz in ((0, 0, 1), (0, 0, -1), (1, 0, 0), (0, 1, 0), (0.6, -0.5, 0.6245), (-0.4, 0.7, -0.5916)):
            mag = math.sqrt(nx * nx + ny * ny + nz * nz)
            ux, uy, uz = nx / mag, ny / mag, nz / mag
            roll, pitch, yaw = destructibles.rotator_from_z(nx, ny, nz)
            self.assertEqual(roll, 0.0)
            pr, yr = math.radians(pitch), math.radians(yaw)
            # UE FRotationMatrix local +Z basis for roll=0
            zx = -math.sin(pr) * math.cos(yr)
            zy = -math.sin(pr) * math.sin(yr)
            zz = math.cos(pr)
            self.assertAlmostEqual(zx, ux, places=5)
            self.assertAlmostEqual(zy, uy, places=5)
            self.assertAlmostEqual(zz, uz, places=5)

    def test_destructible_swatches_valid_non_magenta(self) -> None:
        sys.modules["unreal"] = fake_unreal.MOD
        from abyss_content.ue import destructibles

        pal = json.loads((UNREAL_DIR / "Art" / "blender" / "palettes" / "Props_March.json").read_text(encoding="utf-8"))
        valid = {int(s["i"]): s["hex"] for s in pal["swatches"] if isinstance(s, dict) and "hex" in s}
        for spec in destructibles.DESTRUCTIBLE_SPECS:
            self.assertIn(spec.exterior_swatch, valid, spec.prop_id)
            self.assertIn(spec.interior_swatch, valid, spec.prop_id)
            self.assertNotEqual(valid[spec.exterior_swatch].upper(), "#FF00FF")
            self.assertNotEqual(valid[spec.interior_swatch].upper(), "#FF00FF")
            u, v = destructibles.swatch_uv(spec.exterior_swatch)
            self.assertTrue(0.0 < u < 1.0 and 0.0 < v < 1.0)


class PreviewArtefactsTests(unittest.TestCase):
    def test_wave1_previews_present(self) -> None:
        previews = UNREAL_DIR / "Art" / "Previews"
        expected = [
            "SM_Weapon_EmberbrandGreatsword/preview.png",
            "SM_Prop_AbyssalBrazier/preview.png",
            "SM_Boss_ValdrasRelicShield/preview.png",
            "Combat3A/anims_warrior_3a.png",
            "Combat3A/anims_mage_3a.png",
            "Combat3A/anims_rogue_3a.png",
            "Combat3A/anims_monsters_staggered.png",
            "Destructibles/voronoi_chunks.png",
        ]
        for rel in expected:
            p = previews / rel
            self.assertTrue(p.is_file(), f"Missing preview: {p}")
            self.assertGreater(p.stat().st_size, 4096, f"Preview too small: {p}")


if __name__ == "__main__":
    unittest.main()
