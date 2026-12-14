"""Runs the whole content build twice against tests/fake_unreal.py (an in-memory `unreal` stand-in).

Checks the flow and the contract results (asset paths, skeleton sharing, slot assignment, sockets, additive clips,
outline sections without shadows, map file, MPC, masters) and that a second run with unchanged sources is a no-op.
Engine API names are checked separately (test_api_names.py).
"""
from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE))

import fake_unreal  # noqa: E402
from abyss_content import manifest, paths  # noqa: E402


class FlowTest(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        tmp = Path(self.tmp.name)
        self._saved = (paths.GENERATED_DIR, paths.CONTENT_DIR, paths.RUNTIME_MANIFEST_COPY)
        paths.GENERATED_DIR = tmp / "Generated"
        paths.CONTENT_DIR = tmp / "Content"
        paths.RUNTIME_MANIFEST_COPY = tmp / "Data" / "assets.json"   # absent: the build does not depend on Data/
        self.plan = manifest.build_plan(scan_textures=False)
        anim_meta = {c.asset: (c.length_ms, c.frames) for a in self.plan.assets for c in a.clips}
        fake_unreal.reset(paths.CONTENT_DIR, paths.UNREAL_DIR, anim_meta)
        sys.modules["unreal"] = fake_unreal.MOD
        for name in list(sys.modules):
            if name.startswith("abyss_content.ue") or name in ("build_content", "abyss_import_audio"):
                del sys.modules[name]
        import build_content
        self.build = build_content
        self.report_path = tmp / "report.json"

    def tearDown(self) -> None:
        paths.GENERATED_DIR, paths.CONTENT_DIR, paths.RUNTIME_MANIFEST_COPY = self._saved
        sys.modules.pop("unreal", None)
        self.tmp.cleanup()

    def run_build(self, *extra: str):
        return self.build.run(["--report", str(self.report_path), *extra])

    def test_full_build_then_noop_rebuild(self):
        report = self.run_build()
        self.assertTrue(report.ok, "\n".join(report.errors))
        self.assertEqual(report.warnings, [], "\n".join(report.warnings))
        data = json.loads(self.report_path.read_text(encoding="utf-8"))
        self.assertTrue(data["ok"])
        self.assertTrue(self.report_path.with_suffix(".md").is_file())

        reg = fake_unreal.REGISTRY
        root = paths.CONTENT_ROOT
        # skeletal mesh, shared skeleton, LOD, sockets, materials, shadows
        sk = reg[f"{root}/Characters/SK_Hero_Warrior"]
        skel = reg[f"{root}/Skeletons/SKEL_Human"]
        self.assertIs(sk.get_editor_property("skeleton"), skel)
        self.assertNotIn(f"{root}/Characters/SK_Hero_Warrior_Skeleton", reg)
        slots = sk.get_editor_property("materials")
        self.assertIs(slots[0].get_editor_property("material_interface"), reg[f"{paths.INSTANCES_DIR}/MI_AF_Toon_Heroes"])
        self.assertIs(slots[1].get_editor_property("material_interface"),
                      reg[f"{paths.INSTANCES_DIR}/MI_AF_Outline_Heroes_Hero"])
        self.assertFalse(sk._shadow[(0, 1)])
        self.assertNotIn((0, 0), sk._shadow)
        sockets = {str(s.get_editor_property("socket_name")) for s in sk._sockets}
        warrior = self.plan.asset("SK_Hero_Warrior")
        self.assertEqual(sockets, {s.name for s in warrior.sockets})
        infos = sk.get_editor_property("lod_info")
        self.assertEqual(len(infos), 2)
        self.assertAlmostEqual(infos[1].get_editor_property("screen_size").default, 0.15)
        # animations on the shared skeleton; the additive hurt clip
        for clip in warrior.clips:
            seq = reg[f"{root}/{clip.folder}/{clip.asset}"]
            self.assertIs(seq.get_editor_property("skeleton"), skel)
            self.assertEqual(seq.get_editor_property("loop"), clip.loop)
        hurt = reg[f"{root}/Characters/A_Hero_Warrior_HurtAdd"]
        self.assertEqual(hurt.get_editor_property("additive_anim_type"), "AdditiveAnimationType.AAT_LOCAL_SPACE_BASE")
        self.assertEqual(hurt.get_editor_property("ref_pose_type"), "AdditiveBasePoseType.ABPT_LOCAL_ANIM_FRAME")
        # static meshes: slots, sockets from the manifest, outline without shadow
        sword = reg[f"{root}/Weapons/SM_Hero_Warrior_Sword"]
        # the fake imports the static slots in reverse order: matched by name, not by index
        self.assertIs(sword.get_material(0), reg[f"{paths.INSTANCES_DIR}/MI_AF_Outline_Heroes_Weapon"])
        self.assertIs(sword.get_material(1), reg[f"{paths.INSTANCES_DIR}/MI_AF_Toon_Heroes"])
        self.assertEqual({str(s.get_editor_property("socket_name")) for s in sword._sockets}, {"tip", "mid", "guard"})
        self.assertFalse(sword._shadow[(0, 0)])
        self.assertNotIn((0, 1), sword._shadow)
        # instances bind the palette textures and the outline widths
        outline = reg[f"{paths.INSTANCES_DIR}/MI_AF_Outline_Heroes_Hero"]
        self.assertIs(outline.get_editor_property("parent"), reg[f"{paths.MATERIALS_DIR}/{paths.M_OUTLINE}"])
        self.assertEqual(outline._params[("s", "OutlinePx1080")], 3.5)
        self.assertEqual(outline._params[("s", "BakedWidthCm")], 1.8)
        self.assertIs(outline._params[("t", "PaletteBC")], reg[f"{paths.TEXTURES_DIR}/T_AF_Palette_Heroes_BC"])
        # the painted ground: MI_AF_Terrain_<Theme> = M_AF_Terrain_Painted with the manifest's layers + detail atlas
        # (imported even without the texture scan, which this flow skips)
        terrain_plans = [i for i in self.plan.instances.values() if i.parent == paths.M_TERRAIN_PAINTED]
        self.assertTrue(terrain_plans, "no painted terrain instance planned from manifest terrain.*")
        for inst in terrain_plans:
            mi = reg[f"{paths.INSTANCES_DIR}/{inst.name}"]
            self.assertIs(mi.get_editor_property("parent"), reg[f"{paths.MATERIALS_DIR}/{paths.M_TERRAIN_PAINTED}"])
            base_params = {paths.terrain_layer_param(t) for t in paths.TERRAIN_PAINT_TILES} | {paths.TERRAIN_DETAILS_PARAM}
            pbr_params = {f"TerrainPBR{i}_{ch}" for i in (0, 1) for ch in ("N", "ORM", "H")}
            self.assertTrue(base_params <= set(inst.textures), inst.name)
            self.assertTrue(set(inst.textures) <= (base_params | pbr_params), inst.name)
            for param, tex_name in inst.textures.items():
                self.assertIs(mi._params[("t", param)], reg[f"{paths.TEXTURES_DIR}/{tex_name}"])
            atlas = reg[f"{paths.TEXTURES_DIR}/{inst.textures[paths.TERRAIN_DETAILS_PARAM]}"]
            self.assertEqual(atlas.get_editor_property("compression_settings"), "TextureCompressionSettings.TC_BC7")
            self.assertEqual(atlas.get_editor_property("address_x"), "TextureAddress.TA_CLAMP")
        # every master material exists and has outputs; the MPC carries the key light
        from abyss_content.ue import materials as mats
        for m in mats.MASTERS:
            mat = reg[f"{m.folder}/{m.name}"]
            self.assertTrue(mat._expressions, m.name)
            self.assertTrue(mat._outputs, m.name)
        toon = reg[f"{paths.MATERIALS_DIR}/{paths.M_TOON}"]
        self.assertIn("MaterialProperty.MP_EMISSIVE_COLOR", toon._outputs)
        self.assertEqual(toon.get_editor_property("blend_mode"), "BlendMode.BLEND_OPAQUE")
        self.assertNotIn("MaterialProperty.MP_OPACITY_MASK", toon._outputs)
        mpc = reg[f"{paths.MATERIALS_DIR}/{paths.MPC_NAME}"]
        names = {str(p.get_editor_property("parameter_name")) for p in mpc.get_editor_property("vector_parameters")}
        slots = {f"Light{i}{k}" for i in range(8) for k in ("PosR", "Col")}   # toon light slots (UAbyssVfxSystem)
        grade = set(mats.GRADE_MPC_DEFAULTS)                                    # dark remake Wave 3: the zone grade
        self.assertEqual(grade, {"GradeAmbient", "GradeLightPosR", "GradeLightCol"})
        self.assertEqual(names, {"SunDir", "KeyLightDir", "SunColor", "Ambient", "RimColor"} | slots | grade)
        defaults = {str(p.get_editor_property("parameter_name")): p.get_editor_property("default_value")
                    for p in mpc.get_editor_property("vector_parameters")}
        amb = defaults["GradeAmbient"]
        self.assertEqual((amb.r, amb.g, amb.b, amb.a), (1.0, 1.0, 1.0, 1.0))    # neutral: every zone but a graded one
        self.assertEqual(defaults["GradeLightCol"].a, 0.0)                      # no pool
        scalars = {str(p.get_editor_property("parameter_name")): p.get_editor_property("default_value")
                   for p in mpc.get_editor_property("scalar_parameters")}
        self.assertEqual(set(scalars), {"CameraTanHalfFovY", "TimeSec", "SunScale", "InkScale"})
        self.assertEqual((scalars["SunScale"], scalars["InkScale"]), (0.55, 1.5))
        # 3A Stylized PBR (M_AF_Toon & M_AF_StylizedPBR): 25% stylized Emissive floor + 75% physically lit BaseColor
        # from AF_StylizedPBR, real tangent-space Normal via AF_NormalStrength, real Metallic / Roughness / AO from ORM,
        # Specular = 0.5.
        self.assertEqual(toon._output_pins["MaterialProperty.MP_BASE_COLOR"], "Lit")
        self.assertIs(toon._outputs["MaterialProperty.MP_BASE_COLOR"], toon._outputs["MaterialProperty.MP_EMISSIVE_COLOR"])
        for prop in ("MP_NORMAL", "MP_SPECULAR", "MP_METALLIC", "MP_ROUGHNESS", "MP_AMBIENT_OCCLUSION"):
            self.assertIn(f"MaterialProperty.{prop}", toon._outputs)
        self.assertTrue(toon.get_editor_property("tangent_space_normal"))
        custom = toon._outputs["MaterialProperty.MP_EMISSIVE_COLOR"]
        self.assertEqual([str(o.get_editor_property("output_name")) for o in custom.get_editor_property(
            "additional_outputs")], ["Lit", "Metallic", "Roughness", "AO"])
        self.assertEqual(custom.get_editor_property("description"), "AF_StylizedPBR")
        self.assertEqual(toon._outputs["MaterialProperty.MP_NORMAL"].get_editor_property("description"), "AF_NormalStrength")
        self.assertIn(f"{paths.MATERIALS_DIR}/{paths.M_STYLIZED_PBR}", reg)
        # 3A destructible Voronoi chunks and cooked Niagara GPU VFX systems
        self.assertIn(f"{paths.DESTRUCTIBLES_DIR}/SM_Frac_Barrel_0", reg)
        self.assertIn(f"{paths.DESTRUCTIBLES_DIR}/SM_Frac_TarCask_3", reg)
        self.assertIn(f"{paths.NIAGARA_DIR}/NS_WeaponTrail_Ember", reg)
        self.assertIn(f"{paths.NIAGARA_DIR}/NS_ParryClash", reg)
        self.assertIn(f"{paths.NIAGARA_DIR}/NS_LootBeam_Legendary", reg)
        # the enemy telegraph (dark remake U2): unlit translucency, the AF_Telegraph node's colour and alpha, five CPD
        # groups in the runtime's order, the contract's textures as the texture objects' defaults
        telegraph = reg[f"{paths.FX_MATERIALS_DIR}/{paths.M_TELEGRAPH}"]
        self.assertEqual(telegraph.get_editor_property("blend_mode"), "BlendMode.BLEND_TRANSLUCENT")
        self.assertEqual(telegraph.get_editor_property("shading_model"), "MaterialShadingModel.MSM_UNLIT")
        self.assertIn("MaterialProperty.MP_EMISSIVE_COLOR", telegraph._outputs)
        self.assertIn("MaterialProperty.MP_OPACITY", telegraph._outputs)
        customs = [e for e in telegraph._expressions if type(e).__name__ == "MaterialExpressionCustom"]
        self.assertEqual([c.get_editor_property("description") for c in customs], ["AF_Telegraph"])
        cpd = {str(e.get_editor_property("parameter_name")): e.get_editor_property("primitive_data_index")
               for e in telegraph._expressions if type(e).__name__ == "MaterialExpressionVectorParameter"
               and e.get_editor_property("use_custom_primitive_data")}
        self.assertEqual(cpd, {"ShapeP": 0, "QuadP": 4, "InnerP": 8, "ModeP": 12, "AlphaP": 16})
        # each group reaches the node as a float4 (2G review B1): AppendVector(the parameter's RGB output 0, its "A")
        links = customs[0]._props["_links"]
        for name in cpd:
            src, out = links[name]
            self.assertEqual(type(src).__name__, "MaterialExpressionAppendVector", name)
            self.assertEqual(fake_unreal.output_width(src, out), 4, name)
            (rgb, rgb_pin), (alpha, alpha_pin) = src._props["_links"]["A"], src._props["_links"]["B"]
            self.assertIs(rgb, alpha)
            self.assertEqual(str(rgb.get_editor_property("parameter_name")), name)
            self.assertEqual((rgb_pin, alpha_pin), ("", "A"))
        textures = {str(e.get_editor_property("parameter_name")): e.get_editor_property("texture")
                    for e in telegraph._expressions if type(e).__name__ == "MaterialExpressionTextureObjectParameter"}
        self.assertIs(textures["Rim"], reg[f"{paths.FX_TEXTURES_DIR}/T_FX_TelegraphRim"])
        self.assertIs(textures["Fill"], reg[f"{paths.FX_TEXTURES_DIR}/T_FX_TelegraphFill"])
        # the ash husk's twins (dark remake U3): M_AF_Toon's / M_AF_Outline's settings, the dissolve (and on the toon the
        # grey) after the original graph, per-body scalars (no custom primitive data), the noise as the default texture
        ash_toon = reg[f"{paths.MATERIALS_DIR}/{paths.M_TOON_ASH}"]
        ash_ink = reg[f"{paths.MATERIALS_DIR}/{paths.M_OUTLINE_ASH}"]
        outline = reg[f"{paths.MATERIALS_DIR}/{paths.M_OUTLINE}"]
        for twin, original in ((ash_toon, toon), (ash_ink, outline)):
            for prop in ("shading_model", "two_sided", "used_with_skeletal_mesh"):
                self.assertEqual(twin.get_editor_property(prop), original.get_editor_property(prop), prop)
            self.assertEqual(twin.get_editor_property("blend_mode"), "BlendMode.BLEND_MASKED")
            self.assertEqual(original.get_editor_property("blend_mode"), "BlendMode.BLEND_OPAQUE")
            self.assertEqual(set(twin._outputs), set(original._outputs) | {"MaterialProperty.MP_OPACITY_MASK"})
        self.assertEqual(ash_toon.get_editor_property("blend_mode"), "BlendMode.BLEND_MASKED")

        def described(mat):
            return sorted(str(e.get_editor_property("description")) for e in mat._expressions
                          if type(e).__name__ == "MaterialExpressionCustom")

        self.assertEqual(described(ash_toon), sorted(described(toon) + ["AF_Dither", "AF_DitherShadow", "AF_AshMask", "AF_AshGrey"]))
        self.assertEqual(described(ash_ink), sorted(described(outline) + ["AF_Dither", "AF_AshMask"]))
        self.assertEqual(ash_toon._outputs["MaterialProperty.MP_EMISSIVE_COLOR"].get_editor_property("description"),
                         "AF_AshGrey")
        self.assertEqual(ash_toon._output_pins["MaterialProperty.MP_BASE_COLOR"], "AshLit")
        for mat in (ash_toon, ash_ink):
            scalars = {str(e.get_editor_property("parameter_name")): e for e in mat._expressions
                       if type(e).__name__ == "MaterialExpressionScalarParameter"}
            for name in ("Dissolve", "HuskTopCm", "NoiseTileCm", "EdgeWidth"):
                self.assertIn(name, scalars)
                self.assertFalse(scalars[name].get_editor_property("use_custom_primitive_data"), name)
            textures = {str(e.get_editor_property("parameter_name")): e.get_editor_property("texture")
                        for e in mat._expressions if type(e).__name__ == "MaterialExpressionTextureObjectParameter"}
            self.assertIs(textures["Noise"], reg[f"{paths.FX_TEXTURES_DIR}/T_FX_AshNoise"])
        self.assertIn("Grey", {str(e.get_editor_property("parameter_name")) for e in ash_toon._expressions
                               if type(e).__name__ == "MaterialExpressionScalarParameter"})
        # the hero's Ashnumb twin (dark remake K6 / 2G stage H): M_AF_Toon's settings and outputs, the band after the
        # split (emissive AF_AshnumbBand, base colour its BandLit), per-hero scalars (no custom primitive data), the
        # AshnumbTint contract's look as parameter defaults
        band = reg[f"{paths.MATERIALS_DIR}/{paths.M_TOON_ASHNUMB}"]
        for prop in ("blend_mode", "shading_model", "two_sided", "used_with_skeletal_mesh"):
            self.assertEqual(band.get_editor_property(prop), toon.get_editor_property(prop), prop)
        self.assertEqual(set(band._outputs), set(toon._outputs))
        self.assertEqual(described(band), sorted(described(toon) + ["AF_AshnumbBand"]))
        self.assertEqual(band._outputs["MaterialProperty.MP_EMISSIVE_COLOR"].get_editor_property("description"),
                         "AF_AshnumbBand")
        self.assertEqual(band._output_pins["MaterialProperty.MP_BASE_COLOR"], "BandLit")
        band_scalars = {str(e.get_editor_property("parameter_name")): e for e in band._expressions
                        if type(e).__name__ == "MaterialExpressionScalarParameter"}
        for name, value in (("BandTop", 0.0), ("BandHeightCm", 176.0), ("BandSoftness", 0.06), ("BandStrength", 0.85),
                            ("BandEdgeWidth", 0.04)):
            self.assertIn(name, band_scalars)
            self.assertFalse(band_scalars[name].get_editor_property("use_custom_primitive_data"), name)
            self.assertAlmostEqual(band_scalars[name].get_editor_property("default_value"), value, places=6)
        band_vectors = {str(e.get_editor_property("parameter_name")): e.get_editor_property("default_value")
                        for e in band._expressions if type(e).__name__ == "MaterialExpressionVectorParameter"}
        from abyss_content.manifest import hex_to_linear
        for name, hexv in (("BandAshColor", "#8A8480"), ("BandAshShade", "#4C4944"), ("BandEdgeColor", "#B8B2A6")):
            got = band_vectors[name]
            for x, y in zip((got.r, got.g, got.b), hex_to_linear(hexv)):
                self.assertAlmostEqual(x, y, places=6)
        self.assertFalse({"Dissolve", "Grey", "HuskTopCm"} & set(band_scalars))
        # the originals carry none of it (chapters 2-5 keep today's materials: no rebuild, no recompile)
        for mat in (toon, outline):
            self.assertFalse({"Dissolve", "Grey", "HuskTopCm", "BandTop", "BandHeightCm"}
                             & {str(e.get_editor_property("parameter_name")) for e in mat._expressions
                                if type(e).__name__ == "MaterialExpressionScalarParameter"})
        # the selection rim instance and the art-pass look parameters
        rim = reg[f"{paths.INSTANCES_DIR}/{paths.MI_SELECT_RIM}"]
        self.assertIs(rim.get_editor_property("parent"), reg[f"{paths.MATERIALS_DIR}/{paths.M_SELECT_RIM}"])
        self.assertEqual(rim._params[("s", "RimPx720")], 2.0)
        heroes = reg[f"{paths.INSTANCES_DIR}/MI_AF_Toon_Heroes"]
        self.assertEqual(heroes._params[("s", "CastShadowStrength")], 0.7)
        # utility content
        self.assertIn(f"{paths.FX_DIR}/{paths.SM_FX_QUAD}", reg)
        self.assertIn(f"{paths.FX_TEXTURES_DIR}/{paths.T_DEFAULT_GLOW}", reg)
        self.assertIn(f"{paths.UI_PORTRAITS_DIR}/T_UI_Portrait_Hero_Warrior", reg)
        self.assertTrue((paths.CONTENT_DIR / "Abyssfire" / "Maps" / "L_Main.umap").is_file())
        self.assertTrue(any(p.startswith(paths.AUDIO_ROOT) for p in reg), "audio import did not run")

        # second run: nothing changed -> no import, no material rebuild
        imports, compiles = fake_unreal.STATE["imports"], fake_unreal.STATE["compiles"]
        report2 = self.run_build()
        self.assertTrue(report2.ok, "\n".join(report2.errors))
        self.assertEqual(fake_unreal.STATE["imports"], imports, "unchanged sources were re-imported")
        self.assertEqual(fake_unreal.STATE["compiles"], compiles, "unchanged materials were rebuilt")
        actions = {e["action"] for e in report2.assets.values()}
        self.assertLessEqual(actions, {"unchanged"}, f"second run actions: {actions}")

    def test_custom_node_inputs_compile_at_their_declared_width(self):
        """Every wire into a Custom node compiles to the width its NodeInput declares (the emulator compiles the code at
        that width). The engine types the input by the wire: a vector parameter's or texture sample's output 0 is RGB, so
        a float4 input fed from it is a float3 in the shader and `.a` fails (2G review B1). Unmodelled sources (MPC
        parameters, scene textures, switches) are skipped (fake_unreal.output_width)."""
        report = self.run_build("--skip", "audio")
        self.assertTrue(report.ok, "\n".join(report.errors))
        from abyss_content import hlsl
        specs = {n.key: n for n in hlsl.all_nodes(self.plan.shading)}
        widths = {"float": 1, "float2": 2, "float3": 3, "float4": 4}
        checked = 0
        bad = []
        for path, obj in sorted(fake_unreal.REGISTRY.items()):
            for e in getattr(obj, "_expressions", None) or []:
                if type(e).__name__ != "MaterialExpressionCustom":
                    continue
                spec = specs.get(e.get_editor_property("description"))
                self.assertIsNotNone(spec, f"{path}: unknown Custom node {e.get_editor_property('description')}")
                declared = {i.name: i.ctype for i in spec.inputs}
                for name, (src, out) in e._props.get("_links", {}).items():
                    need = widths.get(declared.get(name, ""))
                    have = fake_unreal.output_width(src, out)
                    if need is None or have is None:
                        continue
                    checked += 1
                    if have != need:
                        bad.append(f"{path}: {spec.key}.{name} is {declared[name]} but its wire "
                                   f"({type(src).__name__}.{out or '<0>'}) compiles to {have} component(s)")
        self.assertEqual(bad, [], "\n".join(bad))
        self.assertGreater(checked, 100)

    def test_vertex_only_expressions_reach_pixel_outputs_through_an_interpolator(self):
        """Shader frequency (2G review H-M1): PreSkinnedPosition compiles in the vertex shader only, so a colour /
        opacity graph (the ash dissolve's and the Ashnumb band's object-space position) takes it through a
        VertexInterpolator; only World Position Offset (the foliage wind) may wire it directly. The rule catches the
        direct wire the review found (fake_unreal.vertex_only_leaks)."""
        from unittest import mock

        from abyss_content.ue import materials as mats

        def masters():
            for m in mats.MASTERS:
                yield m.name, fake_unreal.REGISTRY[f"{m.folder}/{m.name}"]

        def pre_skinned_uses(mat):
            return [e for e in mat._expressions if type(e).__name__ == "MaterialExpressionPreSkinnedPosition"]

        report = self.run_build("--skip", "audio,level")
        self.assertTrue(report.ok, "\n".join(report.errors))
        leaks = [f"{name}: {leak}" for name, mat in masters() for leak in fake_unreal.vertex_only_leaks(mat)]
        self.assertEqual(leaks, [], "\n".join(leaks))
        interpolated = {name for name, mat in masters()
                        if any(type(e).__name__ == "MaterialExpressionVertexInterpolator"
                               and e._props["_links"]["VS"][0] in pre_skinned_uses(mat) for e in mat._expressions)}
        expected_ps = {paths.M_TOON, paths.M_STYLIZED_PBR, paths.M_TOON_FOLIAGE,
                       paths.M_TOON_ASH, paths.M_OUTLINE_ASH, paths.M_TOON_ASHNUMB}
        self.assertEqual(interpolated, expected_ps)
        wind_only = {name for name, mat in masters() if pre_skinned_uses(mat)} - interpolated
        self.assertTrue(wind_only, "no WPO-only PreSkinnedPosition (the foliage wind) left to exempt")
        # the review's graph (the position wired straight into the Custom nodes) fails the rule on every PS master
        with mock.patch.object(mats, "_pre_skinned_position_ps",
                               lambda g: g.node("MaterialExpressionPreSkinnedPosition")):
            report = self.run_build("--only", "materials", "--force-materials")
        self.assertTrue(report.ok, "\n".join(report.errors))
        leaked = {name for name, mat in masters() if fake_unreal.vertex_only_leaks(mat)}
        self.assertEqual(leaked, expected_ps)

    def test_force_materials_rebuilds_only_materials(self):
        self.assertTrue(self.run_build("--skip", "audio").ok)
        imports, compiles = fake_unreal.STATE["imports"], fake_unreal.STATE["compiles"]
        report = self.run_build("--only", "materials", "--force-materials")
        self.assertTrue(report.ok, "\n".join(report.errors))
        self.assertEqual(fake_unreal.STATE["imports"], imports)
        from abyss_content.ue import materials as mats
        self.assertEqual(fake_unreal.STATE["compiles"] - compiles, len(mats.MASTERS))

    def test_family_filter(self):
        report = self.run_build("--family", "weapons", "--skip", "audio,level")
        self.assertTrue(report.ok, "\n".join(report.errors))
        self.assertNotIn(f"{paths.CONTENT_ROOT}/Characters/SK_Hero_Warrior", fake_unreal.REGISTRY)
        self.assertIn(f"{paths.CONTENT_ROOT}/Weapons/SM_Hero_Warrior_Sword", fake_unreal.REGISTRY)


if __name__ == "__main__":
    unittest.main()
