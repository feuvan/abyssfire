"""Tests for the Pure-Rust 3D Asset Forge (`sculta` + `hullyeah` + `bonedry`) & UE 5.8 `.glb`/`.ue.glb` manifest support."""
from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPTS_DIR = Path(__file__).resolve().parent.parent
UNREAL_DIR = SCRIPTS_DIR.parent
PIPELINE_DIR = UNREAL_DIR / "Art" / "pipeline"
sys.path.insert(0, str(SCRIPTS_DIR))
sys.path.insert(0, str(PIPELINE_DIR))

from abyss_content import manifest  # noqa: E402
import rust_forge  # noqa: E402


def _minimal_glb_manifest(root: Path) -> Path:
    """Create a minimal manifest using `.glb` (static) and `.ue.glb` (skeletal + clips + LOD) sources."""
    (root / "Textures").mkdir(parents=True, exist_ok=True)
    (root / "Props").mkdir(parents=True, exist_ok=True)
    (root / "Monsters").mkdir(parents=True, exist_ok=True)

    (root / "Textures" / "T_AF_Palette_Props_BC.png").write_bytes(b"png")
    (root / "Textures" / "T_AF_Palette_Props_P.png").write_bytes(b"png")
    (root / "Props" / "SM_Prop_ScultaSealAltar.glb").write_bytes(b"glTF")
    (root / "Monsters" / "SK_Mon_ScultaWarden.ue.glb").write_bytes(b"glTF")
    (root / "Monsters" / "SK_Mon_ScultaWarden_LOD1.ue.glb").write_bytes(b"glTF")
    (root / "Monsters" / "A_Mon_ScultaWarden_Idle.ue.glb").write_bytes(b"glTF")

    data = {
        "schemaVersion": 1,
        "shading": {
            "bands": {"shadow": 0.42, "mid": 0.78, "rim": 0.25},
            "outline": {
                "color": {"ink": "#111014"},
                "classes": {"prop": {"px1080": 2.0, "widthCm": 1.2}},
            },
        },
        "palettes": {
            "Props": {
                "baseColor": {"name": "T_AF_Palette_Props_BC", "file": "Textures/T_AF_Palette_Props_BC.png"},
                "params": {"name": "T_AF_Palette_Props_P", "file": "Textures/T_AF_Palette_Props_P.png"},
            }
        },
        "assets": {
            "SM_Prop_ScultaSealAltar": {
                "kind": "StaticMesh",
                "category": "Props",
                "glb": "Props/SM_Prop_ScultaSealAltar.glb",
                "materialSlots": [{"index": 0, "name": "M_Base", "parent": "M_AF_Toon", "palette": "Props"}],
            },
            "SK_Mon_ScultaWarden": {
                "kind": "SkeletalMesh",
                "category": "Monsters",
                "glb": "Monsters/SK_Mon_ScultaWarden.ue.glb",
                "skeleton": "SKEL_ScultaWarden",
                "materialSlots": [{"index": 0, "name": "M_Body", "parent": "M_AF_Toon", "palette": "Props"}],
                "lods": [{"index": 1, "asset": "SK_Mon_ScultaWarden_LOD1", "glb": "Monsters/SK_Mon_ScultaWarden_LOD1.ue.glb", "screenSize": 0.35}],
                "anims": [
                    {
                        "name": "Idle",
                        "asset": "A_Mon_ScultaWarden_Idle",
                        "glb": "Monsters/A_Mon_ScultaWarden_Idle.ue.glb",
                        "lengthMs": 1200,
                        "frames": 36,
                        "fps": 30,
                        "loop": True,
                    }
                ],
            },
        },
    }
    mpath = root / "manifest.json"
    mpath.write_text(json.dumps(data), encoding="utf-8")
    return mpath


class ManifestGltfTest(unittest.TestCase):
    def test_glb_and_ue_glb_assets_clips_and_lods_plan_cleanly(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            mpath = _minimal_glb_manifest(root)
            plan = manifest.build_plan(mpath, root, scan_textures=False)
            self.assertEqual(plan.errors, [], [str(p) for p in plan.problems])
            # Zero filename-mismatch warnings for `.ue.glb` compound extension!
            warnings = [p for p in plan.problems if p.level == "warning"]
            self.assertEqual(warnings, [], [str(w) for w in warnings])

            altar = plan.asset("SM_Prop_ScultaSealAltar")
            self.assertIsNotNone(altar)
            self.assertTrue(altar.is_gltf)
            self.assertEqual(altar.source.name, "SM_Prop_ScultaSealAltar.glb")

            warden = plan.asset("SK_Mon_ScultaWarden")
            self.assertIsNotNone(warden)
            self.assertTrue(warden.is_gltf)
            self.assertEqual(warden.source.name, "SK_Mon_ScultaWarden.ue.glb")
            self.assertEqual(len(warden.lods), 1)
            self.assertTrue(warden.lods[0].is_gltf)
            self.assertEqual(len(warden.clips), 1)
            self.assertTrue(warden.clips[0].is_gltf)
            self.assertEqual(warden.clips[0].source.name, "A_Mon_ScultaWarden_Idle.ue.glb")


class RustForgeToolchainTest(unittest.TestCase):
    def test_rust_forge_end_to_end_demo_builds_valid_glbs(self):
        status = rust_forge.check_toolchain()
        if not all(v.get("available") for v in status.values()):
            self.skipTest(f"Rust 3D Forge binaries not installed on this runner: {status}")

        self.assertTrue(status["bonedry"].get("ue_addon"), "bonedry-ue addon must be enabled")
        with tempfile.TemporaryDirectory() as tmp:
            out_dir = Path(tmp)
            summary = rust_forge.run_demo(out_dir)

            altar = Path(summary["static_altar"]["path"])
            sword = Path(summary["static_sword"]["path"])
            warden = Path(summary["skeletal_warden"]["path"])
            for p in (altar, sword, warden):
                self.assertTrue(p.is_file(), f"missing {p}")
                # glTF 2.0 binary magic header: b"glTF"
                self.assertEqual(p.read_bytes()[:4], b"glTF")

            clips = summary["skeletal_warden"]["clips"]
            self.assertEqual(
                sorted(clips.keys()),
                ["A_Mon_ScultaWarden_Attack01", "A_Mon_ScultaWarden_Idle", "A_Mon_ScultaWarden_Run"],
            )
            for info in clips.values():
                cp = Path(info["path"])
                self.assertTrue(cp.is_file())
                self.assertEqual(cp.read_bytes()[:4], b"glTF")

            # Verify pure-Python inverted-hull outline post-processor produces a valid 2-slot GLB (Slot 0 + M_AF_Outline)
            outline_info = rust_forge.add_outline_hull_to_glb(
                altar,
                width_cm=1.3,
                base_mat_name="MI_AF_PBR_SM_Prop_ScultaSealAltar",
                outline_mat_name="M_AF_Outline",
            )
            self.assertGreater(outline_info["toon_tris"], 100)
            self.assertEqual(outline_info["toon_tris"], outline_info["outline_tris"])
            self.assertGreater(outline_info["height_cm"], 200.0)
            # Parse written GLB JSON chunk and assert 2 material slots & 2 primitives
            raw = altar.read_bytes()
            self.assertEqual(raw[:4], b"glTF")
            jlen = int.from_bytes(raw[12:16], "little")
            gltf = json.loads(raw[20:20 + jlen].decode("utf-8"))
            self.assertEqual([m["name"] for m in gltf["materials"]], ["MI_AF_PBR_SM_Prop_ScultaSealAltar", "M_AF_Outline"])
            self.assertEqual(len(gltf["meshes"][0]["primitives"]), 2)

    def test_immersion_pack_resolves_all_8_pets_and_ch3_5_bosses(self):
        """Immersive v0.40: all 8 ley-beast pets & Ch3-5 bosses/mobs resolve to distinct assets (zero placeholder clones)."""
        mpath = UNREAL_DIR / "Art" / "Export" / "manifest.json"
        if not mpath.is_file():
            self.skipTest("no Art/Export/manifest.json")
        data = json.loads(mpath.read_text(encoding="utf-8"))
        gid_to_assets: dict[str, list[str]] = {}
        for name, entry in (data.get("assets") or {}).items():
            for gid in entry.get("gameIds") or []:
                gid_to_assets.setdefault(gid, []).append(name)

        expected_pets = {
            "pet_sprite": "SK_Pet_Lanternwisp",
            "pet_storm_wolf": "SK_Pet_StormWolf",
            "pet_owl": "SK_Pet_Owl",
            "pet_cat": "SK_Pet_Cat",
            "pet_jade_tortoise": "SK_Pet_JadeTortoise",
            "pet_dragon": "SK_Pet_Dragon",
            "pet_phoenix": "SK_Pet_Phoenix",
            "pet_void_butterfly": "SK_Pet_VoidButterfly",
        }
        for gid, expected_asset in expected_pets.items():
            self.assertEqual(gid_to_assets.get(gid), [expected_asset], f"{gid} must map exclusively to {expected_asset}")

        expected_monsters = {
            "mountain_troll": "SK_Mon_Gorm",
            "phoenix": "SK_Mon_Helia",
            "sandworm": "SK_Mon_Sandworm",
            "imp": "SK_Mon_RiftGrub",
            "succubus": "SK_Mon_Keening",
            "miniboss_void_herald": "SK_Mon_Hierarch",
            "dungeon_abyss_lord": "SK_Mon_Kassanor",
            "demon_lord": "SK_Mon_DemonLord",
        }
        for gid, expected_asset in expected_monsters.items():
            self.assertEqual(gid_to_assets.get(gid), [expected_asset], f"{gid} must map exclusively to {expected_asset}")


if __name__ == "__main__":
    unittest.main()
