"""The shipped exports (Export/*.ogg + audio_manifest.json), as UE will import them (audio.md 9.9: loudness and loop
checks CI can run). The other tests rebuild recipes and scores in memory; this one reads what is committed:

* every manifest asset is a file whose sha256 / size match, decodes to the manifest's frames and channels at 48 kHz,
  and no OGG in Export is missing from the manifest;
* the channel rule per kind (sfx / vocal / footstep mono; bells as their recipe: stereo except the cracked note and
  the far toll; emitters mono; beds, music, stingers stereo);
* loudness: music at its target (-16, or the AU3 track's own; under the momentary ceiling), ambience at its target,
  every hit-relative group (A7, AU1, AU2) at its offset; true peak <= -1 dBTP; no limiting;
* loops are whole-file (loopEndSample = frames) with a clean seam; no SFX cue loops (EvSfx has no stop);
* every table reference resolves (cues, vocal layer, voice families, zone overrides, music director, ambience,
  stingers, jukebox, cue triggers); a held zone override is not live, the released combat one is;
* the Chapter 1 package budget (README "Package budget"): OGG per folder, retained (ADPCM) memory under the import
  rules of ue/import_audio.py.

Decoding every file takes a few seconds; the slowest check (integrated loudness of the music) is limited to music and
ambience."""

from __future__ import annotations

import hashlib
import importlib.util
import json
import pathlib
import sys
import types

import numpy as np
import pytest

from abyss_audio import loops, master
from abyss_audio.recipes import dark_ambience, dark_music, dark_vox

AUDIO = pathlib.Path(__file__).resolve().parents[2]
EXPORT = AUDIO / "Export"
MANIFEST = EXPORT / "audio_manifest.json"
SR = 48000

pytestmark = pytest.mark.skipif(not MANIFEST.exists(), reason="no rendered exports in this checkout")

# Full-Campaign 5-Act package budget (v0.40 adds Ch3-5 4-stem adaptive suites, Ember Tower hearth, 5 biome ambiences,
# 5 real footstep banks & physiological heartbeat loop).
BUDGET_OGG_MB = {"Music": 34.0, "Ambience": 7.5, "SFX": 3.2, "Stingers": 1.2, "Footsteps": 0.25}
BUDGET_TOTAL_OGG_MB = 45.0
BUDGET_RETAINED_MB = 3.8  # RETAIN_ON_LOAD ADPCM, resident for the whole session (4 bits per sample)


@pytest.fixture(scope="module")
def manifest() -> dict:
    return json.loads(MANIFEST.read_text(encoding="utf-8"))


@pytest.fixture(scope="module")
def decoded(manifest) -> dict:
    out = {}
    for name, e in manifest["assets"].items():
        x, sr = master.read_audio(str(EXPORT / e["file"]))
        out[name] = (x, sr)
    return out


def _import_rules():
    """ue/import_audio.py's settings_for, loaded without the editor (its `unreal` import is stubbed)."""
    spec = importlib.util.spec_from_file_location("import_audio_rules", AUDIO / "ue" / "import_audio.py")
    mod = importlib.util.module_from_spec(spec)
    saved = sys.modules.get("unreal")
    sys.modules["unreal"] = types.ModuleType("unreal")
    try:
        spec.loader.exec_module(mod)
    finally:
        if saved is None:
            del sys.modules["unreal"]
        else:
            sys.modules["unreal"] = saved
    return mod


def test_files_match_the_manifest(manifest, decoded):
    for name, e in manifest["assets"].items():
        path = EXPORT / e["file"]
        data = path.read_bytes()
        assert hashlib.sha256(data).hexdigest() == e["sha256"] and len(data) == e["bytes"], name
        assert e["file"] == f"{path.parent.name}/{name}.ogg" and e["ue"].endswith(f"/{name}.{name}"), name
        x, sr = decoded[name]
        assert sr == SR == e["sampleRate"], name
        assert x.shape == (e["channels"], e["frames"]), (name, x.shape)
    on_disk = {p.relative_to(EXPORT).as_posix() for p in EXPORT.rglob("*.ogg")}
    assert on_disk == {e["file"] for e in manifest["assets"].values()}, "orphan or missing OGG files"


def test_channel_rule_per_kind(manifest):
    bells = {}
    for cue, (fn, n, *_rest) in dark_ambience.BELL_CUES.items():
        for v in range(n):
            bells[cue] = fn(v).channels
    emitters = {name for name, (_fn, _lv, role, _row) in dark_ambience.AMBIENCE.items() if role == "emitter"}
    for name, e in manifest["assets"].items():
        kind, ch = e["kind"], e["channels"]
        if kind in ("sfx", "vocal", "footstep"):
            assert ch == 1, name
        elif kind == "bell":
            assert ch == bells[e["cue"]], name
        elif kind == "ambience":
            assert ch == (1 if name in emitters else 2), name
        else:
            assert kind in ("music", "stinger") and ch == 2, name
    assert bells["bell_cracked"] == 1 and bells["bell_toll_far"] == 1 and bells["bell_toll"] == 2


def test_music_and_ambience_loudness(manifest, decoded):
    for name, e in manifest["assets"].items():
        if e["kind"] not in ("music", "ambience"):
            continue
        x, _ = decoded[name]
        lufs = master.integrated_lufs(x, SR)
        if e["kind"] == "music":
            target = e.get("targetLufs", manifest["levels"]["musicTargetLufs"])
            if "momentaryCeilingLufs" in e:  # AU3: the momentary maximum stays under target + the ceiling
                ceiling = e["momentaryCeilingLufs"]
                assert e["momentaryMaxLufs"] <= ceiling + 0.3, name
                if e.get("levelledBy") == "momentaryCeiling":
                    assert abs(e["momentaryMaxLufs"] - ceiling) <= 0.3 and lufs < target, name
                    continue
            assert abs(lufs - target) <= 0.5, (name, lufs, target)
        elif "targetLufs" in e:
            assert abs(lufs - e["targetLufs"]) <= 0.5, (name, lufs)
    lute = manifest["assets"]["SW_MUS_KnellwatchLute"]
    assert lute["momentaryMaxLufs"] <= -13.5  # the sparse lute never out-shouts the boss track


def test_hit_relative_groups(manifest):
    a = manifest["assets"]
    lv = manifest["levels"]
    hit = lv["hitMomentaryMaxLufs"]
    groups: dict[str, list] = {}
    for name, e in a.items():
        if "a7" in e and e["a7"] != "ambience":  # (the A7 plains bed is levelled on its integrated loudness)
            who = e.get("family", e.get("surface", e.get("cue")))
            groups.setdefault(f"{e['a7']}:{who}", []).append(e)
        elif "levelGroup" in e:
            groups.setdefault(f"ambience:{e['levelGroup']}", []).append(e)
    assert set(groups) == set(lv["a7"]), set(groups) ^ set(lv["a7"])
    for key, rows in groups.items():
        m = float(np.mean([r["momentaryMaxLufs"] for r in rows]))
        assert abs(m - (hit + lv["a7"][key]["relativeToHitLu"])) <= 0.5, (key, m - hit)
    knocks = [a[n]["momentaryMaxLufs"] for n in a if n.startswith("SW_AMB_AshwheatKnock_")]
    assert max(knocks) < hit  # the fist door stays under a combat hit


def test_peaks_and_limiting(manifest):
    for name, e in manifest["assets"].items():
        assert e["truePeakDbtp"] <= -1.0 + 0.05, name
        assert e["limiterGainReductionDb"] == 0.0, name


def test_loops_are_whole_file_and_seamless(manifest, decoded):
    for name, e in manifest["assets"].items():
        if e["loop"]:
            assert e["kind"] in ("music", "ambience", "stinger"), f"{name}: a looping {e['kind']} cannot be stopped"
            assert e["loopStartSample"] == 0 and e["loopEndSample"] == e["frames"], name
            assert loops.seam_ratio(decoded[name][0]) < 1.0, name
        else:
            assert e["loopEndSample"] == 0, name
    for cid, c in manifest["cues"].items():
        assert not c.get("loop", False), cid


def test_references_resolve(manifest):
    a, cues, music = manifest["assets"], manifest["cues"], manifest["music"]
    for cid, c in cues.items():
        assert c["assets"] and set(c["assets"]) <= set(a), cid
        if c["families"]:
            assert len(c["assets"]) == len(c["families"]) * c["variants"], cid
    layer = cues["monster_death"]["vocalLayer"]
    assert all(set(v) <= set(a) for v in layer["assets"].values())
    vf = manifest["voiceFamilies"]
    assert set(vf["monsters"].values()) <= set(vf["families"]) and not set(vf["silent"]) & set(vf["monsters"])
    for m, o in vf["overrides"].items():
        assert m in vf["monsters"] and set(o.values()) <= set(cues), m
        assert all(k in vf["overrideKeys"] or k.startswith("anim.") for k in o), m
    ct = manifest["cueTriggers"]
    assert ct["rows"] and all(r["on"] in ct["kinds"] for r in ct["rows"])
    for r in ct["rows"]:
        assert r["cue"] in cues and r.get("farCue", r["cue"]) in cues, r["id"]
        assert "nearRegion" not in r or any(x["id"] == r["nearRegion"] for x in manifest["musicDirector"]["regions"])
    assert not set(manifest["plannedCues"]) & set(cues)
    for key, row in music.items():
        assert row["asset"] in a and a[row["asset"]]["kind"] == "music", key
    for zone, table in manifest["zoneOverrides"].items():
        assert set(table.values()) <= set(music), zone
    md = manifest["musicDirector"]
    assert set(md["tracks"].values()) <= set(a) and all(s["asset"] in a for s in md["stingers"].values())
    for r in md["regions"]:
        assert r["track"] == "" or r["track"] in md["tracks"], r["id"]
    st = manifest["stingers"]
    assert {st["bossIntro"], st["whisper"], st["cutsceneIn"], *st["chapterCard"].values()} <= set(a)
    amb = manifest["ambience"]
    beds = set(amb["themes"].values()) | set(amb["zones"].values()) | {r["asset"] for r in amb["regions"].values()} | \
        {r["asset"] for r in amb["layers"].values()} | {n for e in amb["emitters"].values() for n in e["assets"]}
    assert beds <= set(a) and all(a[n]["kind"] == "ambience" for n in beds)
    assert all(row["track"] in music for row in manifest["jukebox"]["tracks"])
    for s in manifest["footsteps"]["surfaces"].values():
        assert set(s) <= set(a)


def test_held_overrides_are_not_live_and_combat_is(manifest):
    """A state held in dark_scores.json director.heldOverrides stays out of zoneOverrides. The combat row is live since
    U7 (UAbyssAudioSystem treats a zone-overridden request resolving to the track already sounding as a no-op even with
    restart = true): the remake's zone plays the drones through fights."""
    held = dark_music.load()["director"].get("heldOverrides", {})
    zone = manifest["musicDirector"]["zone"]
    for state in held:
        assert f"{zone}_{state}" not in manifest["zoneOverrides"].get(zone, {}), state
    assert set(manifest["musicDirector"].get("heldOverrides", {})) == set(held)
    over = manifest["zoneOverrides"][zone]
    assert over[f"{zone}_combat"] == over[f"{zone}_explore"] == manifest["musicDirector"]["zoneTracks"]["combat"]


def test_named_voice_tails_are_trimmed(manifest, decoded):
    """AU1 one-shots end right after the sound (dark_vox.trim_tail cuts 20 ms after the last sample above -72 dB re
    peak; the encoder can push that last sample a little earlier): under 80 ms below -72 dB (it was up to 260 ms)."""
    au1 = [n for n, e in manifest["assets"].items() if e["kind"] == "vocal" and
           (e.get("a7") == "named" or e.get("family") in dark_vox.FAMILIES)]
    assert len(au1) >= 40
    for name in au1:
        x, _ = decoded[name]
        env = np.max(np.abs(x), axis=0)
        loud = np.nonzero(env > float(env.max()) * 10 ** (dark_vox.TRIM_DB / 20))[0]
        assert x.shape[1] - int(loud[-1]) <= int(0.08 * SR), (name, (x.shape[1] - int(loud[-1])) / SR)


def test_package_budget(manifest):
    rules = _import_rules()
    ogg: dict[str, int] = {}
    retained = 0.0
    for e in manifest["assets"].values():
        folder = e["file"].split("/")[0]
        ogg[folder] = ogg.get(folder, 0) + e["bytes"]
        if rules.settings_for(e)[0] == "RETAIN_ON_LOAD":
            retained += e["frames"] * e["channels"] * 0.5
            assert e["lengthSec"] <= rules.LONG_ONESHOT_SEC, e["file"]
    for folder, cap in BUDGET_OGG_MB.items():
        assert ogg.get(folder, 0) / 1e6 <= cap, (folder, ogg.get(folder, 0) / 1e6)
    assert sum(ogg.values()) / 1e6 <= BUDGET_TOTAL_OGG_MB
    assert retained / 1e6 <= BUDGET_RETAINED_MB, retained / 1e6
    assert rules.settings_for({"kind": "bell", "lengthSec": 1.2})[0] == "PRIME_ON_LOAD"


def test_3a_stems_and_hybrid_foley_cues(manifest):
    """Wave 1 3A: 4 sample-synchronized seamless combat music stems + 16 hybrid sample-layered combat SFX."""
    rules = _import_rules()
    march_group = manifest["musicStems"]["march"]
    stems = march_group["stems"]
    expected_stems = {
        "Ambient": "SW_MUS_MarchStem_Ambient",
        "Tension": "SW_MUS_MarchStem_Tension",
        "Percussion": "SW_MUS_MarchStem_Percussion",
        "Choir": "SW_MUS_MarchStem_Choir",
    }
    expected_lower = {k.lower(): v for k, v in expected_stems.items()}
    assert stems == expected_stems
    assert set(march_group.get("tracks", [])) == {"march_drones", "red_field", "siege", "boss_ch1"}
    frame_counts = set()
    for name in expected_stems.values():
        e = manifest["assets"][name]
        assert e["kind"] == "music" and e["channels"] == 2 and e["loop"] is True
        # Interactive stems must stay in lockstep when faded to 0 volume (PlayWhenSilent)
        assert rules.settings_for(e)[3] is True, f"{name} must import with PLAY_WHEN_SILENT"
        frame_counts.add(e["frames"])
    assert len(frame_counts) == 1, f"interactive stems must be sample-synchronized: {frame_counts}"

    # Explicit stems live on looping March tracks only, never on non-looping or Plains tracks
    for tkey in ("march_drones", "red_field", "siege", "boss_ch1"):
        assert manifest["music"][tkey].get("stems") == expected_lower, tkey
        assert manifest["music"][tkey]["loop"] is True, tkey
    for tkey in ("valdras_falls", "emerald_plains_explore", "emerald_plains_combat", "emerald_plains_victory"):
        if tkey in manifest["music"]:
            assert "stems" not in manifest["music"][tkey], f"{tkey} must not attach March stems"

    expected_sfx = [
        "SW_SFX_ParryClang_01", "SW_SFX_ParryClang_02", "SW_SFX_ParryClang_03", "SW_SFX_ParryClang_04",
        "SW_SFX_PoiseBreak", "SW_SFX_ExecutionHit",
        "SW_SFX_Awaken_Warrior", "SW_SFX_Awaken_Mage", "SW_SFX_Awaken_Rogue",
        "SW_SFX_Reaction_Shatter", "SW_SFX_Reaction_Detonate", "SW_SFX_Reaction_Overload",
        "SW_SFX_WeaponSwap",
        "SW_SFX_PropSmash_01", "SW_SFX_PropSmash_02", "SW_SFX_PropSmash_03",
    ]
    for name in expected_sfx:
        assert name in manifest["assets"], name
        assert manifest["assets"][name]["channels"] == 1 and manifest["assets"][name]["loop"] is False

    # Combat signature impacts (ParryClang, PoiseBreak, ExecutionHit) sit at or above HitHeavy in peak & RMS
    heavy = manifest["assets"]["SW_SFX_HitHeavy_01"]
    for name in ("SW_SFX_ParryClang_01", "SW_SFX_ParryClang_02", "SW_SFX_ParryClang_03", "SW_SFX_ParryClang_04",
                 "SW_SFX_PoiseBreak", "SW_SFX_ExecutionHit"):
        e = manifest["assets"][name]
        assert e["peakDbfs"] >= heavy["peakDbfs"] - 0.5, (name, e["peakDbfs"], heavy["peakDbfs"])
        assert e["rmsDbfs"] >= heavy["rmsDbfs"], (name, e["rmsDbfs"], heavy["rmsDbfs"])


def test_wave2_labyrinth_stems_and_sfx_cues(manifest):
    """Wave 2 3A: 4-stem sample-synchronized Labyrinth adaptive music track + 8 normalized hybrid-foley SFX cues."""
    rules = _import_rules()
    lab_group = manifest["musicStems"]["labyrinth_combat"]
    expected_stems = {
        "Ambient": "SW_MUS_LabyrinthStem_Ambient",
        "Tension": "SW_MUS_LabyrinthStem_Tension",
        "Percussion": "SW_MUS_LabyrinthStem_Percussion",
        "Choir": "SW_MUS_LabyrinthStem_Choir",
    }
    expected_lower = {k.lower(): v for k, v in expected_stems.items()}
    assert lab_group["stems"] == expected_stems
    assert lab_group["tracks"] == ["labyrinth_combat"]
    assert lab_group["lengthSec"] == 32.0
    assert manifest["music"]["labyrinth_combat"]["loop"] is True
    assert manifest["music"]["labyrinth_combat"]["stems"] == expected_lower

    frame_counts = set()
    for name in expected_stems.values():
        e = manifest["assets"][name]
        assert e["kind"] == "music" and e["channels"] == 2 and e["loop"] is True
        assert rules.settings_for(e)[3] is True, f"{name} must import with PLAY_WHEN_SILENT"
        frame_counts.add(e["frames"])
    assert frame_counts == {1536000}, f"Labyrinth stems must be 32s sample-synchronized: {frame_counts}"

    w2_cues = (
        ("sfx_labyrinth_rift_enter", "SW_SFX_LabyrinthRiftEnter"),
        ("sfx_boon_pick", "SW_SFX_BoonPick"),
        ("sfx_cursed_floor_gong", "SW_SFX_CursedFloorGong"),
        ("sfx_tower_upgrade", "SW_SFX_TowerUpgrade"),
        ("sfx_tower_blessing", "SW_SFX_TowerBlessing"),
        ("sfx_unique_emberbrand", "SW_SFX_UniqueEmberbrand"),
        ("sfx_unique_bell_toll", "SW_SFX_UniqueBellToll"),
        ("sfx_unique_grave_cleave", "SW_SFX_UniqueGraveCleave"),
    )
    for cid, asset_name in w2_cues:
        assert cid in manifest["cues"], f"Missing Wave 2 cue: {cid}"
        assert manifest["cues"][cid]["assets"] == [asset_name], cid
        assert manifest["cues"][cid].get("loop", False) is False, cid
        e = manifest["assets"][asset_name]
        assert e["sampleRate"] == 48000 and e["channels"] == 1 and e["loop"] is False, asset_name
        assert -3.5 <= e["peakDbfs"] <= -2.5, f"{asset_name}: peak {e['peakDbfs']} dBFS outside -3.5..-2.5 dBFS"
        assert e["truePeakDbtp"] <= -1.0 and e["limiterGainReductionDb"] == 0.0, asset_name


def test_wave3_breach_and_armor_sfx_cues(manifest):
    """Wave 3 3A: 5 normalized hybrid-foley Dynamic Breach Fissure & Hero Armor Tier SFX cues."""
    w3_cues = (
        ("sfx_breach_open", "SW_SFX_BreachOpen"),
        ("sfx_breach_wave", "SW_SFX_BreachWave"),
        ("sfx_breach_seal", "SW_SFX_BreachSeal"),
        ("sfx_breach_collapse", "SW_SFX_BreachCollapse"),
        ("sfx_armor_tier_equip", "SW_SFX_ArmorTierEquip"),
    )
    for cid, asset_name in w3_cues:
        assert cid in manifest["cues"], f"Missing Wave 3 cue: {cid}"
        assert manifest["cues"][cid]["assets"] == [asset_name], cid
        assert manifest["cues"][cid].get("loop", False) is False, cid
        e = manifest["assets"][asset_name]
        assert e["sampleRate"] == 48000 and e["channels"] == 1 and e["loop"] is False, asset_name
        assert -3.5 <= e["peakDbfs"] <= -2.5, f"{asset_name}: peak {e['peakDbfs']} dBFS outside -3.5..-2.5 dBFS"
        assert e["truePeakDbtp"] <= -1.0 and e["limiterGainReductionDb"] == 0.0, asset_name


def test_wave4_hangwood_stems_and_sfx_cues(manifest):
    """Wave 4 3A: 4-stem sample-synchronized hangwood_eclipse adaptive track + 6 normalized Ch2 hybrid-foley SFX."""
    rules = _import_rules()
    hw_group = manifest["musicStems"]["hangwood_eclipse"]
    expected_stems = {
        "Ambient": "SW_MUS_HangwoodStem_Ambient",
        "Tension": "SW_MUS_HangwoodStem_Tension",
        "Percussion": "SW_MUS_HangwoodStem_Percussion",
        "Choir": "SW_MUS_HangwoodStem_Choir",
    }
    expected_lower = {k.lower(): v for k, v in expected_stems.items()}
    assert hw_group["stems"] == expected_stems
    assert hw_group["tracks"] == ["hangwood_eclipse"]
    assert hw_group["lengthSec"] == 32.0
    assert manifest["music"]["hangwood_eclipse"]["loop"] is True
    assert manifest["music"]["hangwood_eclipse"]["stems"] == expected_lower

    frame_counts = set()
    for name in expected_stems.values():
        e = manifest["assets"][name]
        assert e["kind"] == "music" and e["channels"] == 2 and e["loop"] is True
        assert rules.settings_for(e)[3] is True, f"{name} must import with PLAY_WHEN_SILENT"
        frame_counts.add(e["frames"])
    assert frame_counts == {1536000}, f"Hangwood stems must be 32s sample-synchronized: {frame_counts}"

    w4_cues = (
        ("sfx_volgan_chain_snap", "SW_SFX_VolganChainSnap"),
        ("sfx_volgan_howl", "SW_SFX_VolganHowl"),
        ("sfx_volgan_eclipse", "SW_SFX_VolganEclipse"),
        ("sfx_hanged_drop", "SW_SFX_HangedDrop"),
        ("sfx_unique_eclipse_howl", "SW_SFX_UniqueEclipseHowl"),
        ("sfx_unique_cantor_choir", "SW_SFX_UniqueCantorChoir"),
    )
    for cid, asset_name in w4_cues:
        assert cid in manifest["cues"], f"Missing Wave 4 cue: {cid}"
        assert manifest["cues"][cid]["assets"] == [asset_name], cid
        assert manifest["cues"][cid].get("loop", False) is False, cid
        e = manifest["assets"][asset_name]
        assert e["sampleRate"] == 48000 and e["channels"] == 1 and e["loop"] is False, asset_name
        assert -3.5 <= e["peakDbfs"] <= -2.5, f"{asset_name}: peak {e['peakDbfs']} dBFS outside -3.5..-2.5 dBFS"
        assert e["truePeakDbtp"] <= -1.0 and e["limiterGainReductionDb"] == 0.0, asset_name


def test_v040_full_campaign_stems_ambience_and_footsteps(manifest):
    """Immersive v0.40: Ch3-5 4-stem adaptive suites, Ember Tower hearth, 5 biome ambiences, 8 footstep banks & heartbeat."""
    rules = _import_rules()
    for suite_key, prefix in (
        ("anvil_forge", "SW_MUS_AnvilStem"),
        ("salt_pyre", "SW_MUS_SaltPyreStem"),
        ("abyss_wound", "SW_MUS_AbyssStem"),
    ):
        group = manifest["musicStems"][suite_key]
        assert group["lengthSec"] == 32.0, suite_key
        assert manifest["music"][suite_key]["loop"] is True, suite_key
        frame_counts = set()
        for stem in ("Ambient", "Tension", "Percussion", "Choir"):
            asset_name = f"{prefix}_{stem}"
            assert group["stems"][stem] == asset_name
            e = manifest["assets"][asset_name]
            assert e["kind"] == "music" and e["channels"] == 2 and e["loop"] is True
            assert rules.settings_for(e)[3] is True, f"{asset_name} must import with PLAY_WHEN_SILENT"
            frame_counts.add(e["frames"])
        assert frame_counts == {1536000}, (suite_key, frame_counts)

    assert "SW_MUS_EmberTowerHearth" in manifest["assets"]
    for amb_name in (
        "SW_AMB_HangwoodRopes", "SW_AMB_AnvilBlizzardForge", "SW_AMB_SaltPyreWind",
        "SW_AMB_AbyssWound", "SW_AMB_EmberTowerHearth", "SW_AMB_HeartbeatLoop",
    ):
        e = manifest["assets"][amb_name]
        assert e["kind"] == "ambience" and e["channels"] == 2 and e["loop"] is True, amb_name

    for surface in ("grass", "dirt", "stone", "snow", "sand", "ash", "water", "wood"):
        variants = manifest["footsteps"]["surfaces"][surface]
        assert len(variants) == 4, surface
        for vname in variants:
            e = manifest["assets"][vname]
            assert e["kind"] == "footstep" and e["channels"] == 1 and e["loop"] is False, vname
