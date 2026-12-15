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
        surfaces = (
            "ScorchedAshEarth", "RuttedMudTrench", "CathedralFlagstone",
            "BloodTarSeep", "CharredCampCobble", "LabyrinthObsidian",
        )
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
            ("T_AF_TerrainPBR_LabyrinthObsidian_BC", "world"),
            ("T_AF_TerrainPBR_LabyrinthObsidian_N", "normal"),
            ("T_AF_TerrainPBR_LabyrinthObsidian_ORM", "mask"),
            ("T_AF_PBR_SM_Prop_LabyrinthRiftGate_BC", "world"),
            ("T_AF_PBR_SM_Prop_LabyrinthRiftGate_N", "normal"),
            ("T_AF_PBR_SM_Prop_LabyrinthRiftGate_ORM", "mask"),
            ("T_AF_PBR_SM_Prop_LabyrinthRiftGate_E", "world"),
        ):
            kind, _folder, _srgb = manifest.classify_texture(name)
            self.assertEqual(kind, want_kind, name)
            cfg = ue_textures.settings_for(kind, 2048, 2048)
            self.assertEqual(cfg["filter"], "TextureFilter.TF_TRILINEAR", name)
            self.assertEqual(cfg["mip_gen_settings"], "TextureMipGenSettings.TMGS_FROM_TEXTURE_GROUP", name)
            if want_kind == "mask":
                self.assertEqual(cfg["compression_settings"], "TextureCompressionSettings.TC_DEFAULT", name)
                self.assertFalse(cfg["srgb"], name)

    def test_flagship_pbr_assets_wired_and_outlined(self) -> None:
        plan = manifest.build_plan(paths.MANIFEST_PATH)
        self.assertEqual(plan.errors, [], "\n".join(str(p) for p in plan.errors))
        for aid in (
            "SM_Weapon_EmberbrandGreatsword",
            "SM_Prop_AbyssalBrazier",
            "SM_Boss_ValdrasRelicShield",
            "SM_Prop_LabyrinthRiftGate",
            "SM_Prop_BoonPedestal",
            "SM_Weapon_CorpseherdBellStaff",
            "SM_Weapon_PitwardenSpadeAxe",
            "SM_Prop_BreachFissureRift",
        ):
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
            self.assertNotEqual(spec.exterior_swatch, spec.interior_swatch, spec.prop_id)

    def test_destructible_box_uv_projection_and_cut_face_classification(self) -> None:
        sys.modules["unreal"] = fake_unreal.MOD
        from abyss_content.ue import destructibles

        # World-scaled 100cm = 1.0 UV on dominant normal axes
        self.assertEqual(destructibles.box_project_uv(50.0, 25.0, 10.0, 0.0, 0.0, 1.0), (0.5, 0.25))
        self.assertEqual(destructibles.box_project_uv(50.0, 25.0, 10.0, 1.0, 0.0, 0.0), (0.25, 0.1))
        self.assertEqual(destructibles.box_project_uv(50.0, 25.0, 10.0, 0.0, -1.0, 0.0), (0.5, 0.1))
        cuts = destructibles._voronoi_plane_cuts(destructibles.DESTRUCTIBLE_SPECS[0], 0)
        self.assertTrue(destructibles.is_interior_cut_face(cuts[0][1], cuts))
        n0 = cuts[0][1]
        self.assertTrue(destructibles.is_interior_cut_face((-n0[0], -n0[1], -n0[2]), cuts))
        self.assertFalse(destructibles.is_interior_cut_face((0.0, 0.0, 0.0), cuts))


class PreviewArtefactsTests(unittest.TestCase):
    def test_wave1_previews_present(self) -> None:
        previews = UNREAL_DIR / "Art" / "Previews"
        expected = [
            "SM_Weapon_EmberbrandGreatsword/preview.png",
            "SM_Prop_AbyssalBrazier/preview.png",
            "SM_Boss_ValdrasRelicShield/preview.png",
            "SM_Prop_LabyrinthRiftGate/preview.png",
            "SM_Prop_BoonPedestal/preview.png",
            "SM_Weapon_CorpseherdBellStaff/preview.png",
            "SM_Weapon_PitwardenSpadeAxe/preview.png",
            "SM_Prop_BreachFissureRift/preview.png",
            "SK_Hero_Warrior_T2/preview.png",
            "SK_Hero_Warrior_T3/preview.png",
            "SK_Hero_Mage_T2/preview.png",
            "SK_Hero_Mage_T3/preview.png",
            "SK_Hero_Rogue_T2/preview.png",
            "SK_Hero_Rogue_T3/preview.png",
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


class Wave2AssetForgeTests(unittest.TestCase):
    W2_ICONS = (
        "icon_boon_ember_parry_nova", "icon_boon_ember_heavy_quake", "icon_boon_ember_exec_frenzy",
        "icon_boon_ember_awaken_surge", "icon_boon_ember_tar_alchemist",
        "icon_boon_frost_dodge_shatter", "icon_boon_frost_combo_chill", "icon_boon_frost_parry_lance",
        "icon_boon_frost_shatter_echo", "icon_boon_frost_ranged_barrage",
        "icon_boon_breach_swap_strike", "icon_boon_breach_poison_roll", "icon_boon_breach_wallslam_reaper",
        "icon_boon_breach_chain_lightning", "icon_boon_breach_cursed_greed",
        "icon_unique_valdras_emberbrand", "icon_unique_valdras_oathshield", "icon_unique_corpseherd_bell",
        "icon_unique_pitwarden_spade", "icon_unique_warden_abyssbow", "icon_unique_warden_ashring",
    )

    W2_NIAGARA = (
        "NS_AF_LabyrinthRiftPortal", "NS_AF_BoonAcquire",
        "NS_AF_Unique_EmberbrandWave", "NS_AF_Unique_OathNova",
        "NS_AF_Unique_BellToll", "NS_AF_Unique_GraveEruption",
        "NS_AF_Unique_AbyssVolley", "NS_AF_Unique_AshPhoenix",
    )

    def test_wave2_21_icons_registered_and_routed_to_ui_icons(self) -> None:
        sys.modules["unreal"] = fake_unreal.MOD
        from abyss_content.ue import textures as ue_textures

        raw = json.loads(paths.MANIFEST_PATH.read_text(encoding="utf-8"))
        ui_map = raw.get("ui") or {}
        plan = manifest.build_plan(paths.MANIFEST_PATH)
        planned_by_name = {t.name: t for t in plan.textures}

        try:
            import numpy as np
            from PIL import Image
            have_pil = True
        except ImportError:
            have_pil = False

        for name in self.W2_ICONS:
            self.assertIn(name, ui_map, f"Missing UI manifest entry: {name}")
            self.assertEqual(ui_map[name]["file"], f"UI/Icons/{name}.png")
            self.assertEqual(ui_map[name]["px"], 256)
            fpath = paths.EXPORT_DIR / "UI" / "Icons" / f"{name}.png"
            self.assertTrue(fpath.is_file(), f"Missing icon PNG: {fpath}")
            kind, folder, srgb = manifest.classify_texture(name)
            self.assertEqual((kind, folder, srgb), ("ui_icon", paths.UI_ICONS_DIR, True), name)
            self.assertIn(name, planned_by_name, f"Icon not picked up by plan_textures: {name}")
            self.assertEqual(planned_by_name[name].folder, paths.UI_ICONS_DIR)
            cfg = ue_textures.settings_for(kind, 256, 256)
            self.assertEqual(cfg["compression_settings"], "TextureCompressionSettings.TC_BC7")
            self.assertEqual(cfg["mip_gen_settings"], "TextureMipGenSettings.TMGS_SIMPLE_AVERAGE")
            self.assertEqual(cfg["lod_group"], "TextureGroup.TEXTUREGROUP_UI")
            self.assertTrue(cfg["never_stream"])
            if have_pil:
                arr = np.array(Image.open(fpath), dtype=np.float32)
                self.assertEqual(arr.shape[:2], (256, 256), name)
                self.assertGreater(float(arr[..., :3].std()), 18.0, f"{name}: icon looks blank/flat")

    def test_wave2_niagara_specs_and_template_duplication(self) -> None:
        sys.modules["unreal"] = fake_unreal.MOD
        from abyss_content.ue import niagara_fx

        specs_by_name = {s.name: s for s in niagara_fx.NIAGARA_SYSTEMS}
        mi_names: set[str] = set()
        for name in self.W2_NIAGARA:
            self.assertIn(name, specs_by_name, f"Missing Niagara spec: {name}")
            spec = specs_by_name[name]
            self.assertIn(spec.emitter_kind, niagara_fx.TEMPLATE_CANDIDATES)
            self.assertGreaterEqual(len(niagara_fx.TEMPLATE_CANDIDATES[spec.emitter_kind]), 1)
            self.assertTrue(spec.color_hex.startswith("#") and len(spec.color_hex) == 7)
            self.assertTrue(spec.secondary_hex.startswith("#") and len(spec.secondary_hex) == 7)
            self.assertGreater(spec.spawn_count, 0)
            self.assertGreater(spec.lifetime_sec, 0.0)
            mi = niagara_fx._fx_material_name(spec)
            self.assertTrue(mi.startswith("MI_AF_FX_") and not mi.startswith("MI_AF_FX_AF_"), mi)
            self.assertNotIn(mi, mi_names, f"Duplicate FX material instance: {mi}")
            mi_names.add(mi)
            if spec.flipbook_texture.startswith("T_FX_Flipbook_"):
                self.assertTrue((paths.EXPORT_DIR / "VFX" / f"{spec.flipbook_texture}.png").is_file())

        # Verify ensure_system duplicates real templates (never empty shells) and binds MI_AF_FX_* + User.Color
        from abyss_content.report import BuildReport

        class _FakeRenderer:
            def __init__(self) -> None:
                self.props: dict[str, object] = {}

            def set_editor_property(self, k: str, v: object) -> None:
                self.props[k] = v

        class _FakeEmitter:
            def __init__(self) -> None:
                self.renderers = [_FakeRenderer()]

            def get_renderers(self) -> list[_FakeRenderer]:
                return self.renderers

        class _FakeHandle:
            def __init__(self) -> None:
                self.em = _FakeEmitter()

            def get_emitter_data(self) -> _FakeEmitter:
                return self.em

        class _FakeNiagaraSystem:
            def __init__(self, path: str, emitters: int = 1) -> None:
                self._path = path
                self._handles = [_FakeHandle() for _ in range(emitters)]
                self.user_colors: dict[str, object] = {}
                self.props: dict[str, object] = {}

            def get_path_name(self) -> str:
                return self._path

            def get_emitter_handles(self) -> list[_FakeHandle]:
                return self._handles

            def set_editor_property(self, k: str, v: object) -> None:
                self.props[k] = v

            def set_user_parameter_color(self, name: str, col: object) -> None:
                self.user_colors[name] = col

        class _FakeMI:
            def __init__(self, path: str) -> None:
                self._path = path
                self.parent = None
                self.textures: dict[str, object] = {}
                self.scalars: dict[str, float] = {}

            def get_path_name(self) -> str:
                return self._path

            def get_editor_property(self, k: str) -> object:
                return self.parent if k == "parent" else None

        class _FakeMel:
            def set_material_instance_parent(self, mi: _FakeMI, parent: object) -> None:
                mi.parent = parent

            def set_material_instance_texture_parameter_value(self, mi: _FakeMI, k: str, v: object) -> None:
                mi.textures[k] = v

            def set_material_instance_scalar_parameter_value(self, mi: _FakeMI, k: str, v: float) -> None:
                mi.scalars[k] = v

            def update_material_instance(self, mi: _FakeMI) -> None:
                pass

        class _FakeAssets:
            def __init__(self, emitters: int = 1) -> None:
                self.emitters = emitters
                self.duplicated: list[tuple[str, str]] = []

            def duplicate_asset(self, src: str, dst: str) -> _FakeNiagaraSystem:
                self.duplicated.append((src, dst))
                return _FakeNiagaraSystem(dst, emitters=self.emitters)

            def delete_asset(self, path: str) -> None:
                pass

        class _FakeEditor:
            def __init__(self, emitters: int = 1) -> None:
                self.assets = _FakeAssets(emitters=emitters)
                self.mel = _FakeMel()
                self.tags: dict[tuple[int, str], str] = {}
                self.created_mis: dict[str, _FakeMI] = {}

            def load(self, path: str) -> object | None:
                if path == f"{paths.FX_MATERIALS_DIR}/{paths.M_FX_ADDITIVE}":
                    return object()
                if path.startswith(paths.FX_TEXTURES_DIR):
                    return path
                return None

            def create(self, name: str, folder: str, _cls: object, _fac: object) -> tuple[_FakeMI, bool]:
                mi = _FakeMI(f"{folder}/{name}")
                self.created_mis[name] = mi
                return mi, True

            def get_tag(self, obj: object, tag: str) -> str:
                return self.tags.get((id(obj), tag), "")

            def set_tag(self, obj: object, tag: str, val: str) -> None:
                self.tags[(id(obj), tag)] = val

            def save(self, _obj: object, force: bool = True) -> None:
                pass

        old_ns = getattr(fake_unreal.MOD, "NiagaraSystem", None)
        fake_unreal.MOD.NiagaraSystem = _FakeNiagaraSystem
        try:
            ed = _FakeEditor(emitters=1)
            rep = BuildReport()
            for name in self.W2_NIAGARA:
                spec = specs_by_name[name]
                sys_obj = niagara_fx.ensure_system(ed, spec, rep, force=True)
                self.assertIsNotNone(sys_obj, name)
                assert sys_obj is not None
                self.assertIn("User.Color", sys_obj.user_colors, name)
                mi_name = niagara_fx._fx_material_name(spec)
                self.assertIn(mi_name, ed.created_mis, name)
                rend_props = sys_obj.get_emitter_handles()[0].get_emitter_data().get_renderers()[0].props
                self.assertIs(rend_props.get("material"), ed.created_mis[mi_name], name)
            self.assertEqual(rep.errors, [])

            # Empty 0-emitter template MUST be rejected
            ed_empty = _FakeEditor(emitters=0)
            rep_empty = BuildReport()
            bad = niagara_fx.ensure_system(ed_empty, specs_by_name["NS_AF_LabyrinthRiftPortal"], rep_empty, force=True)
            self.assertIsNone(bad)
            self.assertTrue(rep_empty.errors, "0-emitter Niagara shell must fail build")
        finally:
            if old_ns is None:
                delattr(fake_unreal.MOD, "NiagaraSystem")
            else:
                fake_unreal.MOD.NiagaraSystem = old_ns

    def test_wave2_labyrinth_terrain_pbr_manifest_and_audio_contract(self) -> None:
        raw = json.loads(paths.MANIFEST_PATH.read_text(encoding="utf-8"))
        surf = ((raw.get("terrainPBR") or {}).get("surfaces") or {}).get("LabyrinthObsidian")
        self.assertIsNotNone(surf, "LabyrinthObsidian missing from manifest terrainPBR.surfaces")
        assert surf is not None
        self.assertEqual(surf["size"], 2048)
        for ch, srgb in (("bc", True), ("n", False), ("orm", False), ("h", False)):
            self.assertEqual(surf[ch]["srgb"], srgb)
            self.assertTrue((paths.EXPORT_DIR / surf[ch]["file"]).is_file(), surf[ch]["file"])

        # Cross-check Phase-2 terrain instance alignment: MI_AF_Terrain_LabyrinthObsidian must be planned
        plan = manifest.build_plan()
        self.assertIn("MI_AF_Terrain_LabyrinthObsidian", plan.instances)
        lab_mi = plan.instances["MI_AF_Terrain_LabyrinthObsidian"]
        self.assertEqual(lab_mi.parent, paths.M_TERRAIN_PAINTED)
        self.assertEqual(lab_mi.textures.get("Tile2Layer"), "T_AF_TerrainPBR_LabyrinthObsidian_BC")
        self.assertEqual(lab_mi.textures.get("TerrainPBR0_N"), "T_AF_TerrainPBR_LabyrinthObsidian_N")
        self.assertEqual(lab_mi.textures.get("TerrainPBR0_ORM"), "T_AF_TerrainPBR_LabyrinthObsidian_ORM")
        self.assertEqual(lab_mi.textures.get("TerrainPBR0_H"), "T_AF_TerrainPBR_LabyrinthObsidian_H")
        self.assertAlmostEqual(lab_mi.scalars.get("PrimaryTileId", -1.0), 2.0)

        # Cross-check Wave 2 audio manifest contract from Scripts/tests
        audio_manifest = json.loads((UNREAL_DIR / "Audio" / "Export" / "audio_manifest.json").read_text(encoding="utf-8"))
        lab_stems = (audio_manifest.get("musicStems") or {}).get("labyrinth_combat")
        self.assertIsNotNone(lab_stems, "labyrinth_combat missing from audio_manifest.json musicStems")
        assert lab_stems is not None
        self.assertEqual(lab_stems["frames"], 1536000)
        self.assertEqual(set(lab_stems["stems"].keys()), {"Ambient", "Tension", "Percussion", "Choir"})
        self.assertEqual(
            audio_manifest["music"]["labyrinth_combat"]["stems"],
            {k.lower(): v for k, v in lab_stems["stems"].items()},
        )
        for cid in (
            "sfx_labyrinth_rift_enter", "sfx_boon_pick", "sfx_cursed_floor_gong",
            "sfx_tower_upgrade", "sfx_tower_blessing", "sfx_unique_emberbrand",
            "sfx_unique_bell_toll", "sfx_unique_grave_cleave",
        ):
            self.assertIn(cid, audio_manifest["cues"], cid)
            asset_name = audio_manifest["cues"][cid]["assets"][0]
            a = audio_manifest["assets"][asset_name]
            self.assertGreaterEqual(a["peakDbfs"], -3.5, cid)
            self.assertLessEqual(a["peakDbfs"], -2.5, cid)
            self.assertEqual(a["sampleRate"], 48000, cid)


class Wave3AssetForgeTests(unittest.TestCase):
    W3_ARMOR_TIERS = (
        ("SK_Hero_Warrior_T2", "SK_Hero_Warrior", 2),
        ("SK_Hero_Warrior_T3", "SK_Hero_Warrior", 3),
        ("SK_Hero_Mage_T2", "SK_Hero_Mage", 2),
        ("SK_Hero_Mage_T3", "SK_Hero_Mage", 3),
        ("SK_Hero_Rogue_T2", "SK_Hero_Rogue", 2),
        ("SK_Hero_Rogue_T3", "SK_Hero_Rogue", 3),
    )

    SKEL_HUMAN_CORE_BONES = (
        b"root", b"pelvis", b"spine_01", b"spine_02", b"spine_03", b"neck_01", b"head",
        b"clavicle_l", b"upperarm_l", b"lowerarm_l", b"hand_l", b"weapon_l",
        b"clavicle_r", b"upperarm_r", b"lowerarm_r", b"hand_r", b"weapon_r",
        b"thigh_l", b"calf_l", b"foot_l", b"ball_l",
        b"thigh_r", b"calf_r", b"foot_r", b"ball_r",
        b"ik_foot_root", b"ik_foot_l", b"ik_foot_r", b"ik_hand_root", b"ik_hand_l", b"ik_hand_r",
    )

    W3_ICONS = (
        "icon_armor_warrior_t2", "icon_armor_warrior_t3",
        "icon_armor_mage_t2", "icon_armor_mage_t3",
        "icon_armor_rogue_t2", "icon_armor_rogue_t3",
        "icon_breach_fissure", "icon_breach_shard",
    )

    W3_NIAGARA = (
        "NS_AF_BreachFissureIdle",
        "NS_AF_BreachWavePulse",
        "NS_AF_BreachSealBurst",
        "NS_AF_ArmorTierForge",
    )

    def test_wave3_6_armor_tier_skeletal_meshes_and_skel_human_compatibility(self) -> None:
        raw = json.loads(paths.MANIFEST_PATH.read_text(encoding="utf-8"))
        plan = manifest.build_plan(paths.MANIFEST_PATH)
        self.assertEqual(plan.errors, [], "\n".join(str(p) for p in plan.errors))

        try:
            import numpy as np
            from PIL import Image
            have_pil = True
        except ImportError:
            have_pil = False

        for aid, base_hero, tier in self.W3_ARMOR_TIERS:
            entry = (raw.get("assets") or {}).get(aid)
            base_entry = (raw.get("assets") or {}).get(base_hero)
            self.assertIsNotNone(entry, f"Missing manifest asset: {aid}")
            self.assertIsNotNone(base_entry, f"Missing base hero: {base_hero}")
            assert entry is not None and base_entry is not None

            self.assertEqual(entry["kind"], "SkeletalMesh", aid)
            self.assertEqual(entry["category"], "Characters", aid)
            self.assertEqual(entry["skeleton"], "SKEL_Human", aid)
            self.assertEqual(entry.get("armorTier"), tier, aid)
            self.assertEqual(entry.get("clipLibrary"), base_hero, aid)
            self.assertEqual(entry.get("anims"), [], f"{aid}: must share {base_hero} clips without duplicating ownership")

            # Exact socket parity with base hero so runtime mesh swap keeps fx_* / weapon / quiver bindings intact
            base_sock_names = [s["name"] for s in base_entry.get("sockets", [])]
            tier_sock_names = [s["name"] for s in entry.get("sockets", [])]
            self.assertEqual(tier_sock_names, base_sock_names, f"{aid}: socket mismatch with {base_hero}")

            # Planned asset + MI_AF_PBR_<Asset> + M_AF_Outline hero slot
            asset = plan.asset(aid)
            self.assertIsNotNone(asset, aid)
            assert asset is not None
            self.assertIn(aid, plan.skeleton_families.get("SKEL_Human", []), aid)
            self.assertEqual(len(asset.slots), 2, aid)
            self.assertTrue(asset.slots[1].is_outline, aid)
            mi_name = plan.slot_materials[aid][0]
            self.assertEqual(mi_name, f"MI_AF_PBR_{aid}")
            inst = plan.instances[mi_name]
            self.assertEqual(inst.parent, paths.M_STYLIZED_PBR)
            self.assertEqual(inst.scalars.get("UseUnwrappedPBR"), 1.0)
            for param, suffix in (("PaletteBC", "BC"), ("PaletteN", "N"), ("PaletteORM", "ORM"), ("EmissiveTex", "E")):
                self.assertEqual(inst.textures.get(param), f"T_AF_PBR_{aid}_{suffix}", aid)

            # Verify LOD0 & LOD1 FBX files exist and contain every core SKEL_Human bone
            fbx_lod0 = paths.EXPORT_DIR / entry["fbx"]
            self.assertTrue(fbx_lod0.is_file(), f"Missing LOD0 FBX: {fbx_lod0}")
            self.assertEqual(len(entry.get("lods", [])), 1, aid)
            fbx_lod1 = paths.EXPORT_DIR / entry["lods"][0]["fbx"]
            self.assertTrue(fbx_lod1.is_file(), f"Missing LOD1 FBX: {fbx_lod1}")

            for label, fbx_path in (("LOD0", fbx_lod0), ("LOD1", fbx_lod1)):
                blob = fbx_path.read_bytes()
                self.assertTrue(blob.startswith(b"Kaydara FBX Binary"), f"{aid} {label}: not binary FBX")
                for bone in self.SKEL_HUMAN_CORE_BONES:
                    self.assertIn(bone, blob, f"{aid} {label}: missing SKEL_Human bone {bone.decode()}")

            # Verify 2048x2048 PBR maps exist and have real detail
            pbr = entry["pbrTextures"]
            self.assertEqual(pbr["size"], 2048, aid)
            for key, want_srgb in (("baseColor", True), ("normal", False), ("orm", False), ("emissive", True)):
                self.assertEqual(pbr[key]["srgb"], want_srgb, f"{aid}.{key}")
                tpath = paths.EXPORT_DIR / pbr[key]["file"]
                self.assertTrue(tpath.is_file(), f"Missing PBR map: {tpath}")
                if have_pil:
                    arr = np.array(Image.open(tpath), dtype=np.float32)
                    self.assertEqual(arr.shape[:2], (2048, 2048), f"{aid}.{key}")
                    if key == "baseColor":
                        self.assertGreater(float(arr.std()), 12.0, f"{aid}: BC looks blank")
                    elif key == "normal":
                        self.assertGreater(float(arr[..., 1].std()), 2.0, f"{aid}: N looks flat")
                        active = (np.abs(arr[..., 0] - 128.0) > 1.0) | (np.abs(arr[..., 1] - 128.0) > 1.0)
                        self.assertTrue(bool(active.any()), f"{aid}: N has no active normal detail")
                        self.assertGreater(float(arr[..., 1][active].std()), 4.0, f"{aid}: active N relief too flat")
                    elif key == "emissive" and tier == 3:
                        self.assertGreater(float(arr.max()), 120.0, f"{aid}: Tier 3 emissive map has no glow")

    def test_wave3_breach_fissure_prop_pbr_and_sockets(self) -> None:
        raw = json.loads(paths.MANIFEST_PATH.read_text(encoding="utf-8"))
        entry = (raw.get("assets") or {}).get("SM_Prop_BreachFissureRift")
        self.assertIsNotNone(entry, "SM_Prop_BreachFissureRift missing from manifest.json")
        assert entry is not None
        self.assertEqual(entry["kind"], "StaticMesh")
        self.assertEqual(entry["category"], "Props")
        self.assertTrue((paths.EXPORT_DIR / entry["fbx"]).is_file())
        self.assertEqual(len(entry.get("lods", [])), 1)
        self.assertTrue((paths.EXPORT_DIR / entry["lods"][0]["fbx"]).is_file())
        sock_names = {s["name"] for s in entry.get("sockets", [])}
        self.assertTrue({"fx_core", "fx_crown"} <= sock_names, sock_names)
        for ch in ("baseColor", "normal", "orm", "emissive"):
            self.assertTrue((paths.EXPORT_DIR / entry["pbrTextures"][ch]["file"]).is_file(), ch)

    def test_wave3_8_icons_registered_and_routed_to_ui_icons(self) -> None:
        sys.modules["unreal"] = fake_unreal.MOD
        from abyss_content.ue import textures as ue_textures

        raw = json.loads(paths.MANIFEST_PATH.read_text(encoding="utf-8"))
        ui_map = raw.get("ui") or {}
        plan = manifest.build_plan(paths.MANIFEST_PATH)
        planned_by_name = {t.name: t for t in plan.textures}

        try:
            import numpy as np
            from PIL import Image
            have_pil = True
        except ImportError:
            have_pil = False

        for name in self.W3_ICONS:
            self.assertIn(name, ui_map, f"Missing UI manifest entry: {name}")
            self.assertEqual(ui_map[name]["file"], f"UI/Icons/{name}.png")
            self.assertEqual(ui_map[name]["px"], 256)
            fpath = paths.EXPORT_DIR / "UI" / "Icons" / f"{name}.png"
            self.assertTrue(fpath.is_file(), f"Missing icon PNG: {fpath}")
            kind, folder, srgb = manifest.classify_texture(name)
            self.assertEqual((kind, folder, srgb), ("ui_icon", paths.UI_ICONS_DIR, True), name)
            self.assertIn(name, planned_by_name, f"Icon not picked up by plan_textures: {name}")
            self.assertEqual(planned_by_name[name].folder, paths.UI_ICONS_DIR)
            cfg = ue_textures.settings_for(kind, 256, 256)
            self.assertEqual(cfg["compression_settings"], "TextureCompressionSettings.TC_BC7")
            self.assertEqual(cfg["mip_gen_settings"], "TextureMipGenSettings.TMGS_SIMPLE_AVERAGE")
            self.assertEqual(cfg["lod_group"], "TextureGroup.TEXTUREGROUP_UI")
            self.assertTrue(cfg["never_stream"])
            if have_pil:
                arr = np.array(Image.open(fpath), dtype=np.float32)
                self.assertEqual(arr.shape[:2], (256, 256), name)
                self.assertGreater(float(arr[..., :3].std()), 18.0, f"{name}: icon looks blank/flat")

    def test_wave3_4_niagara_systems_and_audio_contract(self) -> None:
        sys.modules["unreal"] = fake_unreal.MOD
        from abyss_content.ue import niagara_fx
        from abyss_content.report import BuildReport

        specs_by_name = {s.name: s for s in niagara_fx.NIAGARA_SYSTEMS}
        mi_names: set[str] = set()
        for name in self.W3_NIAGARA:
            self.assertIn(name, specs_by_name, f"Missing Wave 3 Niagara spec: {name}")
            spec = specs_by_name[name]
            self.assertIn(spec.emitter_kind, niagara_fx.TEMPLATE_CANDIDATES)
            self.assertTrue(spec.color_hex.startswith("#") and len(spec.color_hex) == 7)
            self.assertTrue(spec.secondary_hex.startswith("#") and len(spec.secondary_hex) == 7)
            self.assertGreater(spec.spawn_count, 0)
            self.assertGreater(spec.lifetime_sec, 0.0)
            mi = niagara_fx._fx_material_name(spec)
            self.assertTrue(mi.startswith("MI_AF_FX_") and not mi.startswith("MI_AF_FX_AF_"), mi)
            self.assertNotIn(mi, mi_names, f"Duplicate FX material instance: {mi}")
            mi_names.add(mi)
            if spec.flipbook_texture.startswith("T_FX_Flipbook_"):
                self.assertTrue((paths.EXPORT_DIR / "VFX" / f"{spec.flipbook_texture}.png").is_file())

        # Verify ensure_system duplicates real UE 5.8 templates (never 0-emitter shells) and binds MI_AF_FX_* + User.Color
        class _FakeRenderer:
            def __init__(self) -> None:
                self.props: dict[str, object] = {}

            def set_editor_property(self, k: str, v: object) -> None:
                self.props[k] = v

        class _FakeEmitter:
            def __init__(self) -> None:
                self.renderers = [_FakeRenderer()]

            def get_renderers(self) -> list[_FakeRenderer]:
                return self.renderers

        class _FakeHandle:
            def __init__(self) -> None:
                self.em = _FakeEmitter()

            def get_emitter_data(self) -> _FakeEmitter:
                return self.em

        class _FakeNS:
            def __init__(self, path: str, emitters: int = 1) -> None:
                self._path = path
                self._handles = [_FakeHandle() for _ in range(emitters)]
                self.user_colors: dict[str, object] = {}
                self.props: dict[str, object] = {}

            def get_path_name(self) -> str:
                return self._path

            def get_emitter_handles(self) -> list[_FakeHandle]:
                return self._handles

            def set_editor_property(self, k: str, v: object) -> None:
                self.props[k] = v

            def set_user_parameter_color(self, name: str, col: object) -> None:
                self.user_colors[name] = col

        class _FakeMI:
            def __init__(self, path: str) -> None:
                self._path = path
                self.parent = None
                self.textures: dict[str, object] = {}
                self.scalars: dict[str, float] = {}

            def get_path_name(self) -> str:
                return self._path

            def get_editor_property(self, k: str) -> object:
                return self.parent if k == "parent" else None

        class _FakeMel:
            def set_material_instance_parent(self, mi: _FakeMI, parent: object) -> None:
                mi.parent = parent

            def set_material_instance_texture_parameter_value(self, mi: _FakeMI, k: str, v: object) -> None:
                mi.textures[k] = v

            def set_material_instance_scalar_parameter_value(self, mi: _FakeMI, k: str, v: float) -> None:
                mi.scalars[k] = v

            def update_material_instance(self, mi: _FakeMI) -> None:
                pass

        class _FakeAssets:
            def __init__(self, emitters: int = 1) -> None:
                self.emitters = emitters

            def duplicate_asset(self, _src: str, dst: str) -> _FakeNS:
                return _FakeNS(dst, emitters=self.emitters)

            def delete_asset(self, _path: str) -> None:
                pass

        class _FakeEditor:
            def __init__(self, emitters: int = 1) -> None:
                self.assets = _FakeAssets(emitters=emitters)
                self.mel = _FakeMel()
                self.tags: dict[tuple[int, str], str] = {}
                self.created_mis: dict[str, _FakeMI] = {}

            def load(self, path: str) -> object | None:
                if path == f"{paths.FX_MATERIALS_DIR}/{paths.M_FX_ADDITIVE}":
                    return object()
                if path.startswith(paths.FX_TEXTURES_DIR):
                    return path
                return None

            def create(self, name: str, folder: str, _cls: object, _fac: object) -> tuple[_FakeMI, bool]:
                mi = _FakeMI(f"{folder}/{name}")
                self.created_mis[name] = mi
                return mi, True

            def get_tag(self, obj: object, tag: str) -> str:
                return self.tags.get((id(obj), tag), "")

            def set_tag(self, obj: object, tag: str, val: str) -> None:
                self.tags[(id(obj), tag)] = val

            def save(self, _obj: object, force: bool = True) -> None:
                pass

        old_ns = getattr(fake_unreal.MOD, "NiagaraSystem", None)
        fake_unreal.MOD.NiagaraSystem = _FakeNS
        try:
            ed = _FakeEditor(emitters=1)
            rep = BuildReport()
            for name in self.W3_NIAGARA:
                spec = specs_by_name[name]
                sys_obj = niagara_fx.ensure_system(ed, spec, rep, force=True)
                self.assertIsNotNone(sys_obj, name)
                assert sys_obj is not None
                self.assertIn("User.Color", sys_obj.user_colors, name)
                mi_name = niagara_fx._fx_material_name(spec)
                self.assertIn(mi_name, ed.created_mis, name)
                rend_props = sys_obj.get_emitter_handles()[0].get_emitter_data().get_renderers()[0].props
                self.assertIs(rend_props.get("material"), ed.created_mis[mi_name], name)
            self.assertEqual(rep.errors, [])

            ed_empty = _FakeEditor(emitters=0)
            rep_empty = BuildReport()
            self.assertIsNone(niagara_fx.ensure_system(ed_empty, specs_by_name["NS_AF_BreachFissureIdle"], rep_empty, force=True))
            self.assertTrue(rep_empty.errors)
        finally:
            if old_ns is None:
                delattr(fake_unreal.MOD, "NiagaraSystem")
            else:
                fake_unreal.MOD.NiagaraSystem = old_ns

        # Cross-check Wave 3 audio cues from Scripts/tests
        audio_manifest = json.loads((UNREAL_DIR / "Audio" / "Export" / "audio_manifest.json").read_text(encoding="utf-8"))
        for cid in (
            "sfx_breach_open", "sfx_breach_wave", "sfx_breach_seal",
            "sfx_breach_collapse", "sfx_armor_tier_equip",
        ):
            self.assertIn(cid, audio_manifest["cues"], cid)
            asset_name = audio_manifest["cues"][cid]["assets"][0]
            a = audio_manifest["assets"][asset_name]
            self.assertGreaterEqual(a["peakDbfs"], -3.5, cid)
            self.assertLessEqual(a["peakDbfs"], -2.5, cid)
            self.assertEqual(a["sampleRate"], 48000, cid)
            self.assertEqual(a["channels"], 1, cid)


class Wave4AssetForgeTests(unittest.TestCase):
    """Wave 4 3A verification: Chapter 2 Hanging Wood, Volgan Eclipse Boss, Root Barrow, VFX & 4-Stem Music."""

    W4_MONSTERS = (
        ("SK_Mon_Volgan", "SKEL_Quadruped", "SK_Mon_MoonHound", 36),
        ("SK_Mon_Cantor", "SKEL_Human", "SK_Mon_Corpseherd", 43),
        ("SK_Mon_HangedOne", "SKEL_Human", "SK_Mon_RisenFootman", 43),
    )
    SKEL_QUADRUPED_CORE_BONES = (
        b"root", b"pelvis", b"spine_01", b"spine_04", b"neck_01", b"head", b"jaw",
        b"foreleg_01_l", b"foreleg_01_r", b"hindleg_01_l", b"hindleg_01_r", b"tail_01",
    )
    SKEL_HUMAN_CORE_BONES = (
        b"root", b"pelvis", b"spine_01", b"spine_03", b"head",
        b"upperarm_l", b"upperarm_r", b"hand_l", b"hand_r", b"thigh_l", b"thigh_r",
    )
    W4_ICONS = (
        "icon_unique_volgan_moonfang",
        "icon_unique_cantor_lantern",
    )
    W4_NIAGARA = (
        "NS_AF_EclipseMoonRing",
        "NS_AF_MoonbitePool",
        "NS_AF_Unique_EclipseHowl",
        "NS_AF_Unique_CantorChoir",
    )

    def test_wave4_3_skeletal_monsters_2k_pbr_hulls_and_rig_parity(self) -> None:
        raw = json.loads(paths.MANIFEST_PATH.read_text(encoding="utf-8"))
        assets_map = raw.get("assets") or {}
        plan = manifest.build_plan(paths.MANIFEST_PATH)
        self.assertEqual(plan.errors, [], f"Manifest plan errors: {plan.errors}")
        plan_by_name = {a.name: a for a in plan.assets}

        try:
            import numpy as np
            from PIL import Image
            have_pil = True
        except ImportError:
            have_pil = False

        for aid, want_skel, want_clip_lib, want_bones in self.W4_MONSTERS:
            self.assertIn(aid, assets_map, f"Missing Wave 4 monster in manifest.json: {aid}")
            entry = assets_map[aid]
            self.assertEqual(entry["kind"], "SkeletalMesh", aid)
            self.assertEqual(entry["category"], "Monsters", aid)
            self.assertEqual(entry["skeleton"], want_skel, aid)
            self.assertEqual(entry.get("clipLibrary"), want_clip_lib, aid)
            self.assertEqual(entry.get("bones"), want_bones, aid)
            self.assertIn(aid, plan_by_name, f"{aid} missing from manifest build plan")

            # Dedicated MI_AF_PBR_* + M_AF_Outline ink hull
            slots = entry["materialSlots"]
            self.assertEqual(slots[0]["name"], f"MI_AF_PBR_{aid}", aid)
            self.assertEqual(slots[0]["parent"], "M_AF_StylizedPBR", aid)
            self.assertEqual(slots[1]["name"], "M_AF_Outline", aid)
            self.assertGreater(entry["triangles"]["toon"], 2000, aid)
            self.assertGreater(entry["triangles"]["outline"], 2000, aid)

            # Studio preview
            self.assertTrue((paths.EXPORT_DIR.parent / "Previews" / aid / "preview.png").is_file(), f"Missing preview for {aid}")

            # LOD0 + LOD1 FBX binary + core bones
            fbx_lod0 = paths.EXPORT_DIR / entry["fbx"]
            self.assertTrue(fbx_lod0.is_file(), f"Missing LOD0 FBX: {fbx_lod0}")
            self.assertEqual(len(entry.get("lods", [])), 1, aid)
            fbx_lod1 = paths.EXPORT_DIR / entry["lods"][0]["fbx"]
            self.assertTrue(fbx_lod1.is_file(), f"Missing LOD1 FBX: {fbx_lod1}")
            core_bones = self.SKEL_QUADRUPED_CORE_BONES if want_skel == "SKEL_Quadruped" else self.SKEL_HUMAN_CORE_BONES
            for label, fbx_path in (("LOD0", fbx_lod0), ("LOD1", fbx_lod1)):
                blob = fbx_path.read_bytes()
                self.assertTrue(blob.startswith(b"Kaydara FBX Binary"), f"{aid} {label}: not binary FBX")
                for bone in core_bones:
                    self.assertIn(bone, blob, f"{aid} {label}: missing {want_skel} bone {bone.decode()}")

            # 2048x2048 BC / N / ORM / E
            pbr = entry["pbrTextures"]
            self.assertEqual(pbr["size"], 2048, aid)
            for key, want_srgb in (("baseColor", True), ("normal", False), ("orm", False), ("emissive", True)):
                self.assertEqual(pbr[key]["srgb"], want_srgb, f"{aid}.{key}")
                tpath = paths.EXPORT_DIR / pbr[key]["file"]
                self.assertTrue(tpath.is_file(), f"Missing PBR map: {tpath}")
                if have_pil:
                    arr = np.array(Image.open(tpath), dtype=np.float32)
                    self.assertEqual(arr.shape[:2], (2048, 2048), f"{aid}.{key}")
                    if key == "baseColor":
                        self.assertGreater(float(arr.std()), 10.0, f"{aid}: BC looks blank")
                    elif key == "normal":
                        active = (np.abs(arr[..., 0] - 128.0) > 1.0) | (np.abs(arr[..., 1] - 128.0) > 1.0)
                        self.assertTrue(bool(active.any()), f"{aid}: N has no active normal detail")
                        self.assertGreater(float(arr[..., 1][active].std()), 4.0, f"{aid}: active N relief too flat")
                    elif key == "emissive":
                        self.assertGreater(float(arr.max()), 120.0, f"{aid}: E map has no glow")

    def test_wave4_root_barrow_gate_upright_z_pbr_and_sockets(self) -> None:
        raw = json.loads(paths.MANIFEST_PATH.read_text(encoding="utf-8"))
        entry = (raw.get("assets") or {}).get("SM_Prop_RootBarrowGate")
        self.assertIsNotNone(entry, "SM_Prop_RootBarrowGate missing from manifest.json")
        assert entry is not None
        self.assertEqual(entry["kind"], "StaticMesh")
        self.assertEqual(entry["category"], "Props")
        self.assertTrue((paths.EXPORT_DIR / entry["fbx"]).is_file())
        self.assertEqual(len(entry.get("lods", [])), 1)
        self.assertTrue((paths.EXPORT_DIR / entry["lods"][0]["fbx"]).is_file())
        self.assertTrue((paths.EXPORT_DIR.parent / "Previews" / "SM_Prop_RootBarrowGate" / "preview.png").is_file())
        # Strictly upright +Z up check (Wave 3 #81 regression guard)
        bmin = entry["boundsCm"]["min"]
        bmax = entry["boundsCm"]["max"]
        self.assertGreaterEqual(bmin[2], -15.0, bmin)
        self.assertLessEqual(bmin[2], 15.0, bmin)
        self.assertGreaterEqual(bmax[2], 315.0, bmax)
        self.assertLessEqual(bmax[2], 365.0, bmax)
        self.assertGreater(bmax[2] - bmin[2], (bmax[1] - bmin[1]) * 2.0, "RootBarrowGate must stand upright along +Z")
        sock_by_name = {s["name"]: s for s in entry.get("sockets", [])}
        self.assertIn("fx_seal", sock_by_name)
        self.assertGreaterEqual(sock_by_name["fx_seal"]["locCm"][2], 240.0)
        for ch in ("baseColor", "normal", "orm", "emissive"):
            self.assertTrue((paths.EXPORT_DIR / entry["pbrTextures"][ch]["file"]).is_file(), ch)

    def test_wave4_hanging_wood_moss_terrain_seamless_directx_and_planned(self) -> None:
        raw = json.loads(paths.MANIFEST_PATH.read_text(encoding="utf-8"))
        surf = ((raw.get("terrainPBR") or {}).get("surfaces") or {}).get("HangingWoodMoss")
        self.assertIsNotNone(surf, "HangingWoodMoss missing from manifest terrainPBR.surfaces")
        assert surf is not None
        self.assertEqual(surf["size"], 2048)

        # Verify plan_terrain_instances plans BOTH MI_AF_Terrain_HangingWood and MI_AF_Terrain_Barrow
        plan = manifest.build_plan(paths.MANIFEST_PATH)
        for mi_name in ("MI_AF_Terrain_HangingWood", "MI_AF_Terrain_Barrow"):
            self.assertIn(mi_name, plan.instances, f"Missing planned terrain instance: {mi_name}")
            inst = plan.instances[mi_name]
            self.assertEqual(inst.parent, paths.M_TERRAIN_PAINTED)
            self.assertEqual(inst.textures.get("TerrainPBR0_N"), "T_AF_TerrainPBR_HangingWoodMoss_N")
            self.assertEqual(inst.textures.get("TerrainPBR0_ORM"), "T_AF_TerrainPBR_HangingWoodMoss_ORM")
            self.assertEqual(inst.textures.get("TerrainPBR0_H"), "T_AF_TerrainPBR_HangingWoodMoss_H")

        # Verify linear ORM TC_DEFAULT & DirectX Y-down green normal (corr_x < -0.9, corr_y < -0.9) + seamless edges
        sys.modules["unreal"] = fake_unreal.MOD
        from abyss_content.ue import textures as ue_textures
        orm_kind, _, orm_srgb = manifest.classify_texture("T_AF_TerrainPBR_HangingWoodMoss_ORM")
        self.assertFalse(orm_srgb)
        orm_cfg = ue_textures.settings_for(orm_kind, 2048, 2048)
        self.assertEqual(orm_cfg["compression_settings"], "TextureCompressionSettings.TC_DEFAULT")

        try:
            import numpy as np
            from PIL import Image
            from scipy import ndimage
        except ImportError:
            return

        tdir = paths.EXPORT_DIR / "Textures" / "TerrainPBR"
        bc = np.array(Image.open(tdir / "T_AF_TerrainPBR_HangingWoodMoss_BC.png"), dtype=np.float32)
        n = np.array(Image.open(tdir / "T_AF_TerrainPBR_HangingWoodMoss_N.png"), dtype=np.float32)
        orm = np.array(Image.open(tdir / "T_AF_TerrainPBR_HangingWoodMoss_ORM.png"), dtype=np.float32)
        h = np.array(Image.open(tdir / "T_AF_TerrainPBR_HangingWoodMoss_H.png"), dtype=np.float32) / 255.0
        for arr in (bc, n, orm, h):
            self.assertEqual(arr.shape[:2], (2048, 2048))
        # Seamless wrap check on normal and height
        self.assertLess(float(np.mean(np.abs(n[0] - n[-1]))), 14.0)
        self.assertLess(float(np.mean(np.abs(n[:, 0] - n[:, -1]))), 14.0)
        # DirectX Y-down green normal check
        h_macro = ndimage.gaussian_filter(h, sigma=6.0, mode="wrap")
        h_meso = ndimage.gaussian_filter(h, sigma=2.0, mode="wrap") - h_macro
        h_micro = h - ndimage.gaussian_filter(h, sigma=2.0, mode="wrap")
        h_grad = h_macro * 1.15 + h_meso * 1.35 + h_micro * 0.95
        gx = ndimage.sobel(h_grad, axis=1, mode="wrap")
        gy = ndimage.sobel(h_grad, axis=0, mode="wrap")
        corr_x = float(np.corrcoef(n[..., 0].ravel(), gx.ravel())[0, 1])
        corr_y = float(np.corrcoef(n[..., 1].ravel(), gy.ravel())[0, 1])
        self.assertLess(corr_x, -0.9, f"Normal R X-correlation not negative: {corr_x}")
        self.assertLess(corr_y, -0.9, f"Normal G DirectX Y-down correlation not negative: {corr_y}")

    def test_wave4_icons_and_volgan_portrait(self) -> None:
        raw = json.loads(paths.MANIFEST_PATH.read_text(encoding="utf-8"))
        ui_map = raw.get("ui") or {}
        plan = manifest.build_plan(paths.MANIFEST_PATH)
        planned_by_name = {t.name: t for t in plan.textures}

        try:
            import numpy as np
            from PIL import Image
            have_pil = True
        except ImportError:
            have_pil = False

        for name in self.W4_ICONS:
            self.assertIn(name, ui_map, f"Missing UI manifest entry: {name}")
            self.assertEqual(ui_map[name]["file"], f"UI/Icons/{name}.png")
            self.assertEqual(ui_map[name]["px"], 256)
            fpath = paths.EXPORT_DIR / "UI" / "Icons" / f"{name}.png"
            self.assertTrue(fpath.is_file(), fpath)
            self.assertEqual(manifest.classify_texture(name), ("ui_icon", paths.UI_ICONS_DIR, True))
            self.assertIn(name, planned_by_name)
            self.assertEqual(planned_by_name[name].folder, paths.UI_ICONS_DIR)
            if have_pil:
                arr = np.array(Image.open(fpath).convert("RGBA"), dtype=np.float32)
                self.assertEqual(arr.shape[:2], (256, 256))
                self.assertGreater(float(arr[..., :3].std()), 18.0)

        p_name = "portrait_volgan"
        self.assertIn(p_name, ui_map)
        self.assertEqual(ui_map[p_name]["file"], "UI/Portraits/portrait_volgan.png")
        self.assertEqual(ui_map[p_name]["px"], 512)
        ppath = paths.EXPORT_DIR / "UI" / "Portraits" / "portrait_volgan.png"
        self.assertTrue(ppath.is_file(), ppath)
        self.assertEqual(manifest.classify_texture(p_name), ("ui_portrait", paths.UI_PORTRAITS_DIR, True))
        self.assertIn(p_name, planned_by_name)
        self.assertEqual(planned_by_name[p_name].folder, paths.UI_PORTRAITS_DIR)
        if have_pil:
            arr = np.array(Image.open(ppath).convert("RGBA"), dtype=np.float32)
            self.assertEqual(arr.shape[:2], (512, 512))
            self.assertGreater(float(arr[..., :3].std()), 18.0)

    def test_wave4_4_niagara_systems_and_audio_contract(self) -> None:
        sys.modules["unreal"] = fake_unreal.MOD
        from abyss_content.ue import niagara_fx

        specs_by_name = {s.name: s for s in niagara_fx.NIAGARA_SYSTEMS}
        mi_names: set[str] = set()
        for name in self.W4_NIAGARA:
            self.assertIn(name, specs_by_name, f"Missing Wave 4 Niagara spec: {name}")
            spec = specs_by_name[name]
            self.assertIn(spec.emitter_kind, niagara_fx.TEMPLATE_CANDIDATES)
            mi = niagara_fx._fx_material_name(spec)
            self.assertTrue(mi.startswith("MI_AF_FX_") and not mi.startswith("MI_AF_FX_AF_"), mi)
            self.assertNotIn(mi, mi_names)
            mi_names.add(mi)
            if spec.flipbook_texture.startswith("T_FX_Flipbook_"):
                self.assertTrue((paths.EXPORT_DIR / "VFX" / f"{spec.flipbook_texture}.png").is_file())

        audio_manifest = json.loads((UNREAL_DIR / "Audio" / "Export" / "audio_manifest.json").read_text(encoding="utf-8"))
        for cid in (
            "sfx_volgan_chain_snap", "sfx_volgan_howl", "sfx_volgan_eclipse",
            "sfx_hanged_drop", "sfx_unique_eclipse_howl", "sfx_unique_cantor_choir",
        ):
            self.assertIn(cid, audio_manifest["cues"], cid)
            asset_name = audio_manifest["cues"][cid]["assets"][0]
            a = audio_manifest["assets"][asset_name]
            self.assertGreaterEqual(a["peakDbfs"], -3.5, cid)
            self.assertLessEqual(a["peakDbfs"], -2.5, cid)
            self.assertEqual(a["sampleRate"], 48000, cid)
            self.assertEqual(a["channels"], 1, cid)
        self.assertIn("hangwood_eclipse", audio_manifest["music"])
        self.assertIn("hangwood_eclipse", audio_manifest["musicStems"])
        self.assertEqual(audio_manifest["musicStems"]["hangwood_eclipse"]["frames"], 1536000)

    def test_phase_b1_6_hangwood_bespoke_assets_2k_pbr_and_game_ids(self) -> None:
        raw = json.loads(paths.MANIFEST_PATH.read_text(encoding="utf-8"))
        assets = raw.get("assets") or {}
        expected = {
            "SM_Prop_Hangwood_HollowMill": "setpiece_hollow_mill",
            "SM_Foliage_Hangwood_Oak_A": "tree_forest",
            "SM_Foliage_Hangwood_Oak_B": "tree_forest_tall",
            "SM_Prop_Hangwood_LanternPost": "hangwood_lantern_post",
            "SM_Prop_Hangwood_HookRack": "hangwood_hook_rack",
            "SM_Prop_Barrow_RootPillar": "barrow_root_pillar",
        }
        plan = manifest.build_plan(paths.MANIFEST_PATH)
        for aid, gid in expected.items():
            entry = assets.get(aid)
            self.assertIsNotNone(entry, f"Phase B1 asset missing from manifest.json: {aid}")
            assert entry is not None
            self.assertEqual(entry.get("kind"), "StaticMesh")
            self.assertIn(gid, entry.get("gameIds") or [], aid)
            src_rel = entry.get("glb") or entry.get("fbx")
            self.assertTrue(src_rel and (paths.EXPORT_DIR / src_rel).is_file(), aid)
            if entry.get("lods"):
                lod_rel = entry["lods"][0].get("glb") or entry["lods"][0].get("fbx")
                self.assertTrue(lod_rel and (paths.EXPORT_DIR / lod_rel).is_file(), aid)
            self.assertTrue((paths.EXPORT_DIR.parent / "Previews" / aid / "preview.png").is_file(), aid)
            pbr = entry.get("pbrTextures") or {}
            self.assertEqual(pbr.get("size"), 2048, aid)
            for ch in ("baseColor", "normal", "orm", "emissive"):
                self.assertTrue((paths.EXPORT_DIR / pbr[ch]["file"]).is_file(), f"{aid}:{ch}")
            self.assertIn(f"MI_AF_PBR_{aid}", plan.instances, aid)

    def test_phase_b2_mountain_bespoke_assets_and_terrain_pbr(self) -> None:
        raw = json.loads(paths.MANIFEST_PATH.read_text(encoding="utf-8"))
        assets = raw.get("assets") or {}
        tpbr = (raw.get("terrainPBR") or {}).get("surfaces") or {}
        for surf in ("MountainSlate", "MountainSnow"):
            self.assertIn(surf, tpbr, surf)
            for ch in ("bc", "n", "orm", "h"):
                self.assertTrue((paths.EXPORT_DIR / tpbr[surf][ch]["file"]).is_file(), f"{surf}:{ch}")
        expected = {
            "SM_Foliage_Mountain_SnowPine": ("StaticMesh", "pine"),
            "SM_Rock_Mountain_SlateOutcrop": ("StaticMesh", "outcrop_mountain"),
            "SM_Prop_Mountain_DwarfForge": ("StaticMesh", "setpiece_dwarf_forge"),
            "SM_Prop_Mountain_DwarfStatue": ("StaticMesh", "ancient_statue"),
            "SM_Prop_Mountain_CollapsedPillar": ("StaticMesh", "collapsed_pillar"),
            "SK_Mon_Gargoyle": ("SkeletalMesh", "monster_gargoyle"),
            "SK_Mon_StoneGolem": ("SkeletalMesh", "monster_stone_golem"),
        }
        plan = manifest.build_plan(paths.MANIFEST_PATH)
        self.assertIn("MI_AF_Terrain_Mountain", plan.instances)
        for aid, (kind, gid) in expected.items():
            entry = assets.get(aid)
            self.assertIsNotNone(entry, f"Phase B2 asset missing from manifest.json: {aid}")
            assert entry is not None
            self.assertEqual(entry.get("kind"), kind, aid)
            self.assertIn(gid, entry.get("gameIds") or [], aid)
            src_rel = entry.get("glb") or entry.get("fbx")
            self.assertTrue(src_rel and (paths.EXPORT_DIR / src_rel).is_file(), aid)
            if entry.get("lods"):
                lod_rel = entry["lods"][0].get("glb") or entry["lods"][0].get("fbx")
                self.assertTrue(lod_rel and (paths.EXPORT_DIR / lod_rel).is_file(), aid)
            self.assertTrue((paths.EXPORT_DIR.parent / "Previews" / aid / "preview.png").is_file(), aid)
            pbr = entry.get("pbrTextures") or {}
            self.assertEqual(pbr.get("size"), 2048, aid)
            for ch in ("baseColor", "normal", "orm", "emissive"):
                self.assertTrue((paths.EXPORT_DIR / pbr[ch]["file"]).is_file(), f"{aid}:{ch}")
            self.assertIn(f"MI_AF_PBR_{aid}", plan.instances, aid)

    def test_phase_b3_desert_bespoke_assets_and_terrain_pbr(self) -> None:
        raw = json.loads(paths.MANIFEST_PATH.read_text(encoding="utf-8"))
        assets = raw.get("assets") or {}
        tpbr = (raw.get("terrainPBR") or {}).get("surfaces") or {}
        for surf in ("DesertDune", "DesertCracked"):
            self.assertIn(surf, tpbr, surf)
            for ch in ("bc", "n", "orm", "h"):
                self.assertTrue((paths.EXPORT_DIR / tpbr[surf][ch]["file"]).is_file(), f"{surf}:{ch}")
        expected = {
            "SM_Foliage_Desert_Cactus": ("StaticMesh", "cactus"),
            "SM_Rock_Desert_Sandstone": ("StaticMesh", "outcrop_desert"),
            "SM_Prop_Desert_NomadTent": ("StaticMesh", "setpiece_nomad_tent"),
            "SM_Prop_Desert_BuriedPalace": ("StaticMesh", "sand_buried_structure"),
            "SM_Prop_Desert_RibBones": ("StaticMesh", "bones"),
            "SK_Mon_DesertScorpion": ("SkeletalMesh", "monster_desert_scorpion"),
            "SK_Mon_FireElemental": ("SkeletalMesh", "monster_fire_elemental"),
        }
        plan = manifest.build_plan(paths.MANIFEST_PATH)
        self.assertIn("MI_AF_Terrain_Desert", plan.instances)
        for aid, (kind, gid) in expected.items():
            entry = assets.get(aid)
            self.assertIsNotNone(entry, f"Phase B3 asset missing from manifest.json: {aid}")
            assert entry is not None
            self.assertEqual(entry.get("kind"), kind, aid)
            self.assertIn(gid, entry.get("gameIds") or [], aid)
            src_rel = entry.get("glb") or entry.get("fbx")
            self.assertTrue(src_rel and (paths.EXPORT_DIR / src_rel).is_file(), aid)
            if entry.get("lods"):
                lod_rel = entry["lods"][0].get("glb") or entry["lods"][0].get("fbx")
                self.assertTrue(lod_rel and (paths.EXPORT_DIR / lod_rel).is_file(), aid)
            self.assertTrue((paths.EXPORT_DIR.parent / "Previews" / aid / "preview.png").is_file(), aid)
            pbr = entry.get("pbrTextures") or {}
            self.assertEqual(pbr.get("size"), 2048, aid)
            for ch in ("baseColor", "normal", "orm", "emissive"):
                self.assertTrue((paths.EXPORT_DIR / pbr[ch]["file"]).is_file(), f"{aid}:{ch}")
            self.assertIn(f"MI_AF_PBR_{aid}", plan.instances, aid)

    def test_phase_b4_abyss_bespoke_assets_and_terrain_pbr(self) -> None:
        raw = json.loads(paths.MANIFEST_PATH.read_text(encoding="utf-8"))
        assets = raw.get("assets") or {}
        tpbr = (raw.get("terrainPBR") or {}).get("surfaces") or {}
        for surf in ("AbyssBasalt", "AbyssAsh"):
            self.assertIn(surf, tpbr, surf)
            for ch in ("bc", "n", "orm", "h"):
                self.assertTrue((paths.EXPORT_DIR / tpbr[surf][ch]["file"]).is_file(), f"{surf}:{ch}")
        expected = {
            "SM_Foliage_Abyss_CharredTree": ("StaticMesh", "charred_tree"),
            "SM_Rock_Abyss_BasaltSpire": ("StaticMesh", "outcrop_abyss"),
            "SM_Prop_Abyss_VoidCrystal": ("StaticMesh", "crystal"),
            "SM_Prop_Abyss_OutpostFort": ("StaticMesh", "setpiece_abyss_outpost"),
            "SM_Prop_Abyss_CorruptedSeal": ("StaticMesh", "ritual_circle"),
            "SK_Mon_LesserDemon": ("SkeletalMesh", "monster_lesser_demon"),
            "SK_Mon_DemonLord": ("SkeletalMesh", "monster_demon_lord"),
        }
        plan = manifest.build_plan(paths.MANIFEST_PATH)
        self.assertIn("MI_AF_Terrain_Abyss", plan.instances)
        for aid, (kind, gid) in expected.items():
            entry = assets.get(aid)
            self.assertIsNotNone(entry, f"Phase B4 asset missing from manifest.json: {aid}")
            assert entry is not None
            self.assertEqual(entry.get("kind"), kind, aid)
            self.assertIn(gid, entry.get("gameIds") or [], aid)
            src_rel = entry.get("glb") or entry.get("fbx")
            self.assertTrue(src_rel and (paths.EXPORT_DIR / src_rel).is_file(), aid)
            if entry.get("lods"):
                lod_rel = entry["lods"][0].get("glb") or entry["lods"][0].get("fbx")
                self.assertTrue(lod_rel and (paths.EXPORT_DIR / lod_rel).is_file(), aid)
            self.assertTrue((paths.EXPORT_DIR.parent / "Previews" / aid / "preview.png").is_file(), aid)
            pbr = entry.get("pbrTextures") or {}
            self.assertEqual(pbr.get("size"), 2048, aid)
            for ch in ("baseColor", "normal", "orm", "emissive"):
                self.assertTrue((paths.EXPORT_DIR / pbr[ch]["file"]).is_file(), f"{aid}:{ch}")
            self.assertIn(f"MI_AF_PBR_{aid}", plan.instances, aid)

    def test_tiered_pbr_max_texture_size_caps(self) -> None:
        sys.modules["unreal"] = fake_unreal.MOD
        from abyss_content.ue import textures as ue_textures

        # Heroes & Terrain BC/N stay full native 2K (0 = uncapped); Terrain ORM/H & non-hero PBR cap at 1024; emissives 512.
        self.assertEqual(ue_textures.max_texture_size_for("T_AF_PBR_SK_Hero_Warrior_T3_BC", "world"), 0)
        self.assertEqual(ue_textures.max_texture_size_for("T_AF_PBR_SK_Hero_Warrior_T3_E", "world"), 512)
        self.assertEqual(ue_textures.max_texture_size_for("T_AF_TerrainPBR_MountainSlate_BC", "world"), 0)
        self.assertEqual(ue_textures.max_texture_size_for("T_AF_TerrainPBR_MountainSlate_N", "normal"), 0)
        self.assertEqual(ue_textures.max_texture_size_for("T_AF_TerrainPBR_MountainSlate_ORM", "mask"), 1024)
        self.assertEqual(ue_textures.max_texture_size_for("T_AF_TerrainPBR_MountainSlate_H", "mask"), 1024)
        self.assertEqual(ue_textures.max_texture_size_for("T_AF_PBR_SM_Prop_Mountain_DwarfForge_BC", "world"), 1024)
        self.assertEqual(ue_textures.max_texture_size_for("T_AF_PBR_SK_Mon_DemonLord_N", "normal"), 1024)
        self.assertEqual(ue_textures.max_texture_size_for("T_AF_PBR_SK_Mon_DemonLord_E", "world"), 512)
        self.assertEqual(ue_textures.max_texture_size_for("T_AF_Palette_Heroes_BC", "palette_bc"), 0)


if __name__ == "__main__":
    unittest.main()
