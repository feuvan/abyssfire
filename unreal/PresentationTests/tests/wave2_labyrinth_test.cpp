// Wave 2 presentation tests: Ember Tower Sanctuary & Abyss Labyrinth 2.0 world rules,
// Bespoke Boss Unique proc VFX & Candela lighting bounds, and Adaptive Labyrinth 4-stem music weights.
#include <cmath>
#include <set>
#include <string>
#include <string_view>

#include "doctest/doctest.h"

#include "Audio/AbyssMusicRules.h"
#include "Vfx/AbyssCombatSpectacleRules.h"
#include "Vfx/AbyssUniqueVfxRules.h"
#include "World/AbyssLabyrinthPresentationRules.h"
#include "World/AbyssThemeRules.h"

TEST_SUITE("wave2_labyrinth")
{
	TEST_CASE("world: ember_tower, labyrinth, and labyrinth_cursed atmosphere & modifier tints")
	{
		using namespace AbyssLabyrinthPresentationRules;

		// Profile resolution
		CHECK(ResolveZoneMoodProfile("ember_tower", false, false) == EZoneMoodProfile::EmberTower);
		CHECK(ResolveZoneMoodProfile("abyss_labyrinth", false, false) == EZoneMoodProfile::Labyrinth);
		CHECK(ResolveZoneMoodProfile("abyss_labyrinth", true, true) == EZoneMoodProfile::LabyrinthCursed);
		CHECK(ResolveZoneMoodProfile("emerald_plains", false, false) == EZoneMoodProfile::Default);
		CHECK(ResolveZoneMoodProfile("emerald_plains", true, false) == EZoneMoodProfile::Labyrinth);
		CHECK(ResolveZoneMoodProfile("emerald_plains", true, true) == EZoneMoodProfile::LabyrinthCursed);

		// AbyssThemeRules zone helpers
		CHECK(AbyssThemeRules::IsEmberTowerZone("ember_tower"));
		CHECK_FALSE(AbyssThemeRules::IsEmberTowerZone("emerald_plains"));
		CHECK(AbyssThemeRules::IsLabyrinthZone("abyss_labyrinth"));
		CHECK(AbyssThemeRules::IsLabyrinthZone("labyrinth_floor_3"));
		CHECK_FALSE(AbyssThemeRules::IsLabyrinthZone("ember_tower"));
		CHECK(AbyssThemeRules::TerrainMaterialOverrideName("abyss_labyrinth", false) == "LabyrinthObsidian");
		CHECK(AbyssThemeRules::TerrainMaterialOverrideName("emerald_plains", true) == "LabyrinthObsidian");
		CHECK(AbyssThemeRules::TerrainMaterialOverrideName("emerald_plains", false).empty());

		// Ember Tower sanctuary: warm amber key, calm sky atmosphere enabled, no cursed pulse
		const FMoodAtmosphereProfile Tower = EvaluateAtmosphere(EZoneMoodProfile::EmberTower, "", 1);
		CHECK(Tower.MoodKey == "ember_tower");
		CHECK(Tower.bEnableSkyAtmosphere);
		CHECK(Tower.bCalmSkyAtmosphere);
		CHECK(Tower.PulseHz == doctest::Approx(0.f));
		CHECK(EvaluatePulseScale(Tower, 1.25) == doctest::Approx(1.f));
		CHECK(Tower.TerrainPbrOverride.empty());

		// Normal Labyrinth: obsidian-violet volumetric fog, subterranean vault (no sky atmosphere), terrain override
		const FMoodAtmosphereProfile Lab = EvaluateAtmosphere(EZoneMoodProfile::Labyrinth, "", 1);
		CHECK(Lab.MoodKey == "labyrinth");
		CHECK_FALSE(Lab.bEnableSkyAtmosphere);
		CHECK(Lab.TerrainPbrOverride == "LabyrinthObsidian");
		CHECK(Lab.FogDensity > Tower.FogDensity);
		CHECK(Lab.VolumetricScatteringDistribution > Tower.VolumetricScatteringDistribution);
		CHECK(Lab.PulseHz == doctest::Approx(0.f));

		// Deeper Labyrinth floors tighten fog/extinction cleanly
		const FMoodAtmosphereProfile DeepLab = EvaluateAtmosphere(EZoneMoodProfile::Labyrinth, "", 9);
		CHECK(DeepLab.FogDensity > Lab.FogDensity);
		CHECK(DeepLab.VolumetricExtinctionScale > Lab.VolumetricExtinctionScale);
		CHECK(DeepLab.VignetteAlpha <= 0.72f);

		// Cursed Labyrinth: amplified volumetric scattering and pulsing directional/rim accents
		const FMoodAtmosphereProfile CursedBase = EvaluateAtmosphere(EZoneMoodProfile::LabyrinthCursed, "", 3);
		CHECK(CursedBase.MoodKey == "labyrinth_cursed");
		CHECK(CursedBase.VolumetricScatteringDistribution > Lab.VolumetricScatteringDistribution);
		CHECK(CursedBase.SunVolumetricScattering > Lab.SunVolumetricScattering);
		CHECK(CursedBase.PulseHz > 0.f);
		CHECK(CursedBase.PulseAmplitude > 0.f);
		const float PeakPulse = EvaluatePulseScale(CursedBase, 0.25 / static_cast<double>(CursedBase.PulseHz));
		const float TroughPulse = EvaluatePulseScale(CursedBase, 0.75 / static_cast<double>(CursedBase.PulseHz));
		CHECK(PeakPulse > 1.05f);
		CHECK(TroughPulse < 0.95f);

		// All 6 Cursed Floor Modifiers resolve with distinct accent tints and modify atmosphere cleanly
		const std::string_view ExpectedMods[] = {
			"cursed_blood_moon",
			"cursed_iron_poise",
			"cursed_volatile_ash",
			"cursed_haste_swarm",
			"cursed_chilling_mist",
			"cursed_ember_tax",
		};
		std::set<uint32_t> DistinctAccents;
		for (const std::string_view ModId : ExpectedMods)
		{
			const FCursedModifierAccent* Accent = FindCursedModifierAccent(ModId);
			REQUIRE(Accent != nullptr);
			DistinctAccents.insert(Accent->AccentRgb);

			const FMoodAtmosphereProfile ModAtmo = EvaluateAtmosphere(EZoneMoodProfile::LabyrinthCursed, ModId, 3);
			CHECK(ModAtmo.FogColorRgb != CursedBase.FogColorRgb);
			CHECK(ModAtmo.RimLightRgb != CursedBase.RimLightRgb);
			CHECK(ModAtmo.VolumetricScatteringDistribution >= CursedBase.VolumetricScatteringDistribution);
			CHECK(ModAtmo.PulseHz > CursedBase.PulseHz);
		}
		CHECK(DistinctAccents.size() == CursedModifierCount);
		CHECK(FindCursedModifierAccent("unknown_modifier") == nullptr);
	}

	TEST_CASE("world: Ember Tower 6-wing progression (Stages 0..2) and Candela 30..120 cd bounds")
	{
		using namespace AbyssLabyrinthPresentationRules;

		CHECK(ClampWingStage(-2) == EWingStage::Ruin);
		CHECK(ClampWingStage(0) == EWingStage::Ruin);
		CHECK(ClampWingStage(1) == EWingStage::Restored);
		CHECK(ClampWingStage(2) == EWingStage::Thriving);
		CHECK(ClampWingStage(5) == EWingStage::Thriving);

		CHECK(WingStageFromLevel(0) == EWingStage::Ruin);
		CHECK(WingStageFromLevel(1) == EWingStage::Restored);
		CHECK(WingStageFromLevel(2) == EWingStage::Restored);
		CHECK(WingStageFromLevel(3) == EWingStage::Thriving);
		CHECK(WingStageFromLevel(5) == EWingStage::Thriving);

		const std::string_view ExpectedWings[] = {
			"herb_garden",
			"pet_house",
			"gem_workshop",
			"training_ground",
			"altar",
			"warehouse",
		};
		for (const std::string_view WingId : ExpectedWings)
		{
			FEmberTowerWingVisual S0, S1, S2;
			REQUIRE(ResolveEmberTowerWingVisual(WingId, 0, S0));
			REQUIRE(ResolveEmberTowerWingVisual(WingId, 1, S1));
			REQUIRE(ResolveEmberTowerWingVisual(WingId, 2, S2));

			// Pedestal coordinates inside Ember Tower 48x48 sanctuary map & exact cm conversion
			CHECK(S0.TileX > 2.0);
			CHECK(S0.TileX < 46.0);
			CHECK(S0.TileY > 2.0);
			CHECK(S0.TileY < 46.0);
			CHECK(S0.WorldXCm == doctest::Approx(S0.TileX * TileSizeCm));
			CHECK(S0.WorldYCm == doctest::Approx(S0.TileY * TileSizeCm));

			// Strict Candela bounds (30..120 cd) & monotonic progression
			CHECK(S0.LightIntensityCd >= MinWingLightCd);
			CHECK(S0.LightIntensityCd <= MaxWingLightCd);
			CHECK(S1.LightIntensityCd >= MinWingLightCd);
			CHECK(S1.LightIntensityCd <= MaxWingLightCd);
			CHECK(S2.LightIntensityCd >= MinWingLightCd);
			CHECK(S2.LightIntensityCd <= MaxWingLightCd);
			CHECK(S2.LightIntensityCd <= HardCandelaCeiling);
			CHECK(S0.LightIntensityCd < S1.LightIntensityCd);
			CHECK(S1.LightIntensityCd < S2.LightIntensityCd);

			// Monotonic scale, radius, and emissive accents
			CHECK(S0.PropScale < S1.PropScale);
			CHECK(S1.PropScale < S2.PropScale);
			CHECK(S0.LightRadiusCm < S1.LightRadiusCm);
			CHECK(S1.LightRadiusCm < S2.LightRadiusCm);
			CHECK(S0.EmissiveStrength < S1.EmissiveStrength);
			CHECK(S1.EmissiveStrength < S2.EmissiveStrength);
			CHECK_FALSE(S0.PrimaryMeshName.empty());
			CHECK_FALSE(S0.FallbackMeshName.empty());
		}
		FEmberTowerWingVisual Unknown;
		CHECK_FALSE(ResolveEmberTowerWingVisual("nonexistent_wing", 1, Unknown));
	}

	TEST_CASE("world: Labyrinth Rift Gate and Boon Pedestal prop descriptors & safe fallbacks")
	{
		using namespace AbyssLabyrinthPresentationRules;

		const FLabyrinthPropDescriptor* Gate = FindLabyrinthPropDescriptor("SM_Prop_LabyrinthRiftGate");
		REQUIRE(Gate != nullptr);
		CHECK(Gate == FindLabyrinthPropDescriptor("labyrinth_rift_gate"));
		CHECK(Gate->PackagePath == "/Game/Abyssfire/Meshes/Props/SM_Prop_LabyrinthRiftGate");
		CHECK_FALSE(Gate->FallbackGameIds[0].empty());
		CHECK_FALSE(Gate->EngineFallbackMeshPath.empty());
		CHECK(Gate->AccentLightCd >= MinWingLightCd);
		CHECK(Gate->AccentLightCd <= MaxWingLightCd);
		CHECK(Gate->NiagaraAssetName == "NS_AF_LabyrinthRiftPortal");

		const FLabyrinthPropDescriptor* Pedestal = FindLabyrinthPropDescriptor("SM_Prop_BoonPedestal");
		REQUIRE(Pedestal != nullptr);
		CHECK(Pedestal == FindLabyrinthPropDescriptor("boon_pedestal"));
		CHECK(Pedestal->PackagePath == "/Game/Abyssfire/Meshes/Props/SM_Prop_BoonPedestal");
		CHECK_FALSE(Pedestal->FallbackGameIds[0].empty());
		CHECK_FALSE(Pedestal->EngineFallbackMeshPath.empty());
		CHECK(Pedestal->AccentLightCd >= MinWingLightCd);
		CHECK(Pedestal->AccentLightCd <= MaxWingLightCd);
		CHECK(Pedestal->NiagaraAssetName == "NS_AF_BoonAcquire");

		CHECK(FindLabyrinthPropDescriptor("missing_prop") == nullptr);
	}

	TEST_CASE("vfx: all 6 Boss Unique procs, 3 Boon Patrons, Rift Portal, and Candela <= 150 cd")
	{
		using namespace AbyssUniqueVfxRules;

		// Hard candela clamp prevents 100x lumen/candela blowouts
		CHECK(ClampCandela(0.f) == doctest::Approx(MinLightIntensityCd));
		CHECK(ClampCandela(90.f) == doctest::Approx(90.f));
		CHECK(ClampCandela(8500.f) == doctest::Approx(MaxLightIntensityCd));
		CHECK(MaxLightIntensityCd <= HardCandelaCeiling);

		// All 8 Wave 2 SFX cues registered
		const std::string_view ExpectedCues[] = {
			"sfx_unique_emberbrand",
			"sfx_unique_bell_toll",
			"sfx_unique_grave_cleave",
			"sfx_boon_pick",
			"sfx_labyrinth_rift_enter",
			"sfx_cursed_floor_gong",
			"sfx_tower_upgrade",
			"sfx_tower_blessing",
		};
		for (const std::string_view CueId : ExpectedCues)
		{
			const FWave2SfxCueSpec* Cue = FindWave2SfxCue(CueId);
			REQUIRE(Cue != nullptr);
			CHECK_FALSE(Cue->DefaultAssetName.empty());
			CHECK(Cue->ConcurrencyMax >= 1);
			CHECK(Cue->Gain > 0.f);
		}
		CHECK(FindWave2SfxCue("sfx_nonexistent") == nullptr);

		// All 6 Bespoke Boss Unique proc IDs
		const std::string_view ExpectedProcs[] = {
			"emberbrand_wave",
			"oath_counter",
			"bell_toll_echo",
			"grave_cleave",
			"abyss_volley",
			"ash_phoenix_pulse",
		};
		std::set<std::string_view> DistinctNiagara;
		for (const std::string_view ProcId : ExpectedProcs)
		{
			const FUniqueVfxSpec* Spec = FindUniqueProcSpec(ProcId);
			REQUIRE(Spec != nullptr);
			CHECK(Spec->NiagaraAssetPath.substr(0, 29) == "/Game/Abyssfire/VFX/Niagara/N");
			CHECK(Spec->NiagaraAssetPath.find(Spec->NiagaraAssetName) != std::string_view::npos);
			CHECK(AbyssCombatSpectacleRules::ResolveNiagaraAssetName(ProcId) == Spec->NiagaraAssetName);
			DistinctNiagara.insert(Spec->NiagaraAssetName);

			// Strict Candela bounds (45..135 cd, never > 150 cd)
			CHECK(Spec->LightIntensityCd >= MinLightIntensityCd);
			CHECK(Spec->LightIntensityCd <= MaxLightIntensityCd);
			CHECK(Spec->LightIntensityCd <= HardCandelaCeiling);
			CHECK(Spec->LightRadiusCm >= 300.f);
			CHECK(Spec->LightDurationSec == doctest::Approx(
				Spec->LightAttackSec + Spec->LightHoldSec + Spec->LightDecaySec));

			for (int C = 0; C < 3; ++C)
			{
				CHECK(Spec->ColorLinearRgb[C] >= 0.f);
				CHECK(Spec->ColorLinearRgb[C] <= 1.f);
			}
			CHECK(Spec->CameraKickCm > 0.f);
			CHECK(Spec->CameraShakeIntensity > 0.f);
			CHECK(FindWave2SfxCue(Spec->SfxCueId) != nullptr);
			CHECK_FALSE(Spec->FallbackRecipes[0].empty());

			const float Scaled = ComputeScaledBurstMultiplier(*Spec, Spec->DefaultRadiusCm * 1.5f);
			CHECK(Scaled > Spec->BaseScale);
		}
		CHECK(DistinctNiagara.size() == UniqueProcCount);
		CHECK(FindUniqueProcSpec("unknown_proc") == nullptr);

		// Labyrinth Rift Portal
		CHECK(LabyrinthRiftPortalSpec.NiagaraAssetPath == "/Game/Abyssfire/VFX/Niagara/NS_AF_LabyrinthRiftPortal");
		CHECK(LabyrinthRiftPortalSpec.LightIntensityCd >= MinLightIntensityCd);
		CHECK(LabyrinthRiftPortalSpec.LightIntensityCd <= MaxLightIntensityCd);
		CHECK(LabyrinthRiftPortalSpec.LightIntensityCd <= HardCandelaCeiling);
		CHECK(LabyrinthRiftPortalSpec.SfxCueId == "sfx_labyrinth_rift_enter");
		CHECK(AbyssCombatSpectacleRules::ResolveNiagaraAssetName("labyrinth_rift_portal") == "NS_AF_LabyrinthRiftPortal");

		// All 3 Patrons for boon_acquire
		const FUniqueVfxSpec& Ember = ResolveBoonAcquireSpec("ember");
		const FUniqueVfxSpec& Frost = ResolveBoonAcquireSpec("frost");
		const FUniqueVfxSpec& Breach = ResolveBoonAcquireSpec("breach");
		CHECK(Ember.NiagaraAssetPath == "/Game/Abyssfire/VFX/Niagara/NS_AF_BoonAcquire");
		CHECK(Frost.NiagaraAssetPath == "/Game/Abyssfire/VFX/Niagara/NS_AF_BoonAcquire");
		CHECK(Breach.NiagaraAssetPath == "/Game/Abyssfire/VFX/Niagara/NS_AF_BoonAcquire");
		CHECK(Ember.SfxCueId == "sfx_boon_pick");
		CHECK(Frost.SfxCueId == "sfx_boon_pick");
		CHECK(Breach.SfxCueId == "sfx_boon_pick");
		// Distinct Patron color signatures (Ember red-dominant, Frost blue-dominant, Breach violet R+B > G)
		CHECK(Ember.ColorLinearRgb[0] > Ember.ColorLinearRgb[2]);
		CHECK(Frost.ColorLinearRgb[2] > Frost.ColorLinearRgb[0]);
		CHECK(Breach.ColorLinearRgb[2] > Breach.ColorLinearRgb[1]);
		CHECK(Breach.ColorLinearRgb[0] > Breach.ColorLinearRgb[1]);
		for (const FUniqueVfxSpec* Boon : { &Ember, &Frost, &Breach })
		{
			CHECK(Boon->LightIntensityCd >= MinLightIntensityCd);
			CHECK(Boon->LightIntensityCd <= MaxLightIntensityCd);
			CHECK(Boon->LightIntensityCd <= HardCandelaCeiling);
		}
		// Unknown patron falls back safely to Ember
		CHECK(ResolveBoonAcquireSpec("unknown_patron").Id == "ember");
		CHECK(FindAnyWave2VfxSpec("boon_acquire") != nullptr);
		CHECK(FindAnyWave2VfxSpec("labyrinth_rift_portal") == &LabyrinthRiftPortalSpec);
	}

	TEST_CASE("audio: Adaptive Labyrinth 4-stem escalation on normal, Cursed, and Warden floors")
	{
		using namespace AbyssMusicRules;

		CHECK(LabyrinthCombatTrackKey == "labyrinth_combat");

		const FStemMix Idle = TargetStemMix(ECombatThreat::Idle);
		const FStemMix Pack = TargetStemMix(ECombatThreat::PackCombat);

		// Outside Labyrinth: unchanged
		const FStemMix Outside = ApplyLabyrinthStemEscalation(Idle, FLabyrinthMusicContext{ false, true, true });
		for (int S = 0; S < 4; ++S)
		{
			CHECK(Outside.Gain[S] == doctest::Approx(Idle.Gain[S]));
		}

		// Normal Labyrinth floor: lifts idle tension & percussion baseline
		const FStemMix LabIdle = ApplyLabyrinthStemEscalation(Idle, FLabyrinthMusicContext{ true, false, false });
		CHECK(LabIdle.Gain[1] >= 0.45f);
		CHECK(LabIdle.Gain[2] >= 0.25f);
		CHECK(LabIdle.Gain[3] == doctest::Approx(0.f));

		// Cursed floor: escalates tension, percussion, and choir above normal floor while trimming ambient
		const FStemMix CursedIdle = ApplyLabyrinthStemEscalation(Idle, FLabyrinthMusicContext{ true, true, false });
		const FStemMix CursedPack = ApplyLabyrinthStemEscalation(Pack, FLabyrinthMusicContext{ true, true, false });
		CHECK(CursedIdle.Gain[0] <= 0.72f);
		CHECK(CursedIdle.Gain[1] >= 0.85f);
		CHECK(CursedIdle.Gain[2] >= 0.75f);
		CHECK(CursedIdle.Gain[3] >= 0.55f);
		CHECK(CursedPack.Gain[1] > Pack.Gain[1]);
		CHECK(CursedPack.Gain[2] > Pack.Gain[2]);
		CHECK(CursedPack.Gain[3] > Pack.Gain[3]);

		// Warden Boss floor: maxes tension & percussion and drives choir >= 0.90 (1.00 when Cursed)
		const FStemMix Warden = ApplyLabyrinthStemEscalation(Idle, FLabyrinthMusicContext{ true, false, true });
		const FStemMix CursedWarden = ApplyLabyrinthStemEscalation(Idle, FLabyrinthMusicContext{ true, true, true });
		CHECK(Warden.Gain[0] <= 0.50f);
		CHECK(Warden.Gain[1] == doctest::Approx(1.00f));
		CHECK(Warden.Gain[2] == doctest::Approx(1.00f));
		CHECK(Warden.Gain[3] >= 0.90f);
		CHECK(CursedWarden.Gain[3] == doctest::Approx(1.00f));
		for (int S = 0; S < 4; ++S)
		{
			CHECK(CursedWarden.Gain[S] >= 0.f);
			CHECK(CursedWarden.Gain[S] <= 1.f);
		}

		// Re-evaluating from BaseMix is idempotent across repeated Cursed calls and de-escalates cleanly
		const FStemMix CursedRepeat = ApplyLabyrinthStemEscalation(Pack, FLabyrinthMusicContext{ true, true, false });
		const FStemMix DeescalatedToNormal = ApplyLabyrinthStemEscalation(Idle, FLabyrinthMusicContext{ true, false, false });
		const FStemMix DeescalatedOutside = ApplyLabyrinthStemEscalation(Idle, FLabyrinthMusicContext{ false, false, false });
		for (int S = 0; S < 4; ++S)
		{
			CHECK(CursedRepeat.Gain[S] == doctest::Approx(CursedPack.Gain[S]));
			CHECK(DeescalatedToNormal.Gain[S] == doctest::Approx(LabIdle.Gain[S]));
			CHECK(DeescalatedOutside.Gain[S] == doctest::Approx(Idle.Gain[S]));
		}
	}
}
