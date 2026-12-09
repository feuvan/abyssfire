// Wave 4 presentation tests: Chapter 2 Hanging Wood & Root Barrow moods, terrain overrides,
// Volgan Act-3 Eclipse darkening & 85 cd (<= 140 cd) personal lantern, Root Barrow Gate prop descriptor,
// Hanged overhead ambush drop curve (+420 cm -> 0 cm over 320 ms), Chapter 2 Unique & Eclipse VFX routing
// (55..135 cd <= 150 cd), 6 Wave 4 SFX cues, and idempotent `hangwood_eclipse` 4-stem music phase escalation.
#include <cmath>
#include <set>
#include <string>
#include <string_view>

#include "doctest/doctest.h"

#include "Audio/AbyssMusicRules.h"
#include "Vfx/AbyssCombatSpectacleRules.h"
#include "Vfx/AbyssUniqueVfxRules.h"
#include "World/AbyssChapter2PresentationRules.h"
#include "World/AbyssThemeRules.h"

TEST_SUITE("wave4_chapter2")
{
	TEST_CASE("world: Chapter 2 moods, crisp ground visibility caps & terrain material overrides")
	{
		using namespace AbyssChapter2PresentationRules;

		// Mood key & zone map resolution
		CHECK(ResolveMoodByKey("hangwood") == EChapter2MoodProfile::Hangwood);
		CHECK(ResolveMoodByKey("hangwood_dawn") == EChapter2MoodProfile::HangwoodDawn);
		CHECK(ResolveMoodByKey("gallows_oak") == EChapter2MoodProfile::GallowsOak);
		CHECK(ResolveMoodByKey("barrow") == EChapter2MoodProfile::Barrow);
		CHECK(ResolveMoodByKey("barrow_cleansed") == EChapter2MoodProfile::BarrowCleansed);
		CHECK(ResolveMoodByKey("march") == EChapter2MoodProfile::Default);

		CHECK(ResolveChapter2MoodProfile("twilight_forest", false, false) == EChapter2MoodProfile::Hangwood);
		CHECK(ResolveChapter2MoodProfile("twilight_forest", true, false) == EChapter2MoodProfile::HangwoodDawn);
		CHECK(ResolveChapter2MoodProfile("twilight_forest", false, true) == EChapter2MoodProfile::GallowsOak);
		CHECK(ResolveChapter2MoodProfile("twilight_forest", true, true) == EChapter2MoodProfile::GallowsOak);
		CHECK(ResolveChapter2MoodProfile("sub_hw_barrow", false, false) == EChapter2MoodProfile::Barrow);
		CHECK(ResolveChapter2MoodProfile("sub_hw_barrow", true, false) == EChapter2MoodProfile::BarrowCleansed);
		CHECK(ResolveChapter2MoodProfile("emerald_plains", false, false) == EChapter2MoodProfile::Default);

		// AbyssThemeRules terrain material overrides: twilight_forest -> HangingWood, sub_hw_barrow -> Barrow
		CHECK(AbyssThemeRules::IsHangingWoodZone("twilight_forest"));
		CHECK_FALSE(AbyssThemeRules::IsHangingWoodZone("emerald_plains"));
		CHECK(AbyssThemeRules::IsRootBarrowZone("sub_hw_barrow"));
		CHECK_FALSE(AbyssThemeRules::IsRootBarrowZone("sub_rf_pit"));
		CHECK(AbyssThemeRules::TerrainMaterialOverrideName("twilight_forest", false) == "HangingWood");
		CHECK(AbyssThemeRules::TerrainMaterialOverrideName("sub_hw_barrow", false) == "Barrow");
		CHECK(AbyssThemeRules::TerrainMaterialOverrideName("abyss_labyrinth", false) == "LabyrinthObsidian");
		CHECK(AbyssThemeRules::TerrainMaterialOverrideName("twilight_forest", true) == "LabyrinthObsidian");
		CHECK(AbyssThemeRules::TerrainMaterialOverrideName("emerald_plains", false).empty());

		// Evaluate all 5 Chapter 2 moods & verify crisp visibility ceilings + distinct palettes
		const FChapter2AtmosphereProfile Hangwood = EvaluateChapter2Atmosphere(EChapter2MoodProfile::Hangwood);
		const FChapter2AtmosphereProfile HangwoodDawn = EvaluateChapter2Atmosphere(EChapter2MoodProfile::HangwoodDawn);
		const FChapter2AtmosphereProfile GallowsOak = EvaluateChapter2Atmosphere(EChapter2MoodProfile::GallowsOak);
		const FChapter2AtmosphereProfile Barrow = EvaluateChapter2Atmosphere(EChapter2MoodProfile::Barrow);
		const FChapter2AtmosphereProfile BarrowCleansed = EvaluateChapter2Atmosphere(EChapter2MoodProfile::BarrowCleansed);

		CHECK(Hangwood.MoodKey == "hangwood");
		CHECK(HangwoodDawn.MoodKey == "hangwood_dawn");
		CHECK(GallowsOak.MoodKey == "gallows_oak");
		CHECK(Barrow.MoodKey == "barrow");
		CHECK(BarrowCleansed.MoodKey == "barrow_cleansed");

		// Sky atmosphere enabled outdoors (Hanging Wood) and disabled indoors (subterranean Root Barrow)
		CHECK(Hangwood.bEnableSkyAtmosphere);
		CHECK(HangwoodDawn.bEnableSkyAtmosphere);
		CHECK(GallowsOak.bEnableSkyAtmosphere);
		CHECK_FALSE(Barrow.bEnableSkyAtmosphere);
		CHECK_FALSE(BarrowCleansed.bEnableSkyAtmosphere);

		// Terrain PBR override names align with MI_AF_Terrain_{HangingWood,Barrow}
		CHECK(Hangwood.TerrainPbrOverride == "HangingWood");
		CHECK(HangwoodDawn.TerrainPbrOverride == "HangingWood");
		CHECK(GallowsOak.TerrainPbrOverride == "HangingWood");
		CHECK(Barrow.TerrainPbrOverride == "Barrow");
		CHECK(BarrowCleansed.TerrainPbrOverride == "Barrow");

		// Cleansed/Dawn moods brighten & clear mist relative to dark base moods
		CHECK(HangwoodDawn.KeyLightIntensityScale > Hangwood.KeyLightIntensityScale);
		CHECK(HangwoodDawn.FogDensity < Hangwood.FogDensity);
		CHECK(HangwoodDawn.VignetteAlpha < Hangwood.VignetteAlpha);
		CHECK(BarrowCleansed.KeyLightIntensityScale > Barrow.KeyLightIntensityScale);
		CHECK(BarrowCleansed.FogDensity < Barrow.FogDensity);
		CHECK(BarrowCleansed.VignetteAlpha < Barrow.VignetteAlpha);

		// Gallows Oak oppressive indigo mist is darker & more blue-indigo dominant than Hangwood
		CHECK(GallowsOak.KeyLightIntensityScale < Hangwood.KeyLightIntensityScale);
		CHECK(GallowsOak.VolumetricEmissiveRgb[2] > GallowsOak.VolumetricEmissiveRgb[1]);
		CHECK(GallowsOak.VolumetricEmissiveRgb[2] > GallowsOak.VolumetricEmissiveRgb[0]);

		// All 5 profiles strictly respect crisp ground-visibility ceilings
		std::set<uint32_t> DistinctFogColors;
		for (const FChapter2AtmosphereProfile& P : { Hangwood, HangwoodDawn, GallowsOak, Barrow, BarrowCleansed })
		{
			DistinctFogColors.insert(P.FogColorRgb);
			CHECK(P.FogDensity > 0.f);
			CHECK(P.FogDensity <= MaxChapter2FogDensity);
			CHECK(P.FogMaxOpacity > 0.f);
			CHECK(P.FogMaxOpacity <= MaxChapter2FogOpacity);
			CHECK(P.VolumetricScatteringDistribution <= MaxChapter2ScatteringDistribution);
			CHECK(P.VolumetricExtinctionScale <= MaxChapter2ExtinctionScale);
			for (int C = 0; C < 3; ++C)
			{
				CHECK(P.VolumetricEmissiveRgb[C] >= 0.f);
				CHECK(P.VolumetricEmissiveRgb[C] <= MaxChapter2VolumetricEmissive);
			}
		}
		CHECK(DistinctFogColors.size() == 5);
	}

	TEST_CASE("world: Volgan Act-3 Eclipse darkening, 85 cd (<= 140 cd) lantern & Root Barrow Gate prop")
	{
		using namespace AbyssChapter2PresentationRules;

		// Smooth blend alpha stepping in [0, 1]
		float Alpha = 0.f;
		Alpha = StepEclipseBlendAlpha(Alpha, true, EclipseBlendInSec * 0.5f);
		CHECK(Alpha == doctest::Approx(0.5f));
		Alpha = StepEclipseBlendAlpha(Alpha, true, EclipseBlendInSec);
		CHECK(Alpha == doctest::Approx(1.f));
		Alpha = StepEclipseBlendAlpha(Alpha, false, EclipseBlendOutSec * 0.5f);
		CHECK(Alpha == doctest::Approx(0.5f));
		Alpha = StepEclipseBlendAlpha(Alpha, false, EclipseBlendOutSec);
		CHECK(Alpha == doctest::Approx(0.f));

		// Outside-ring darkness factor: 0 inside safe arena, monotonic across ring border, 1 outside
		const double RingRadius = 600.0;
		CHECK(EvaluateEclipseRingOutsideFactor(0.0, 0.0, 0.0, 0.0, RingRadius) == doctest::Approx(0.f));
		const float OnEdge = EvaluateEclipseRingOutsideFactor(RingRadius, 0.0, 0.0, 0.0, RingRadius);
		CHECK(OnEdge > 0.f);
		CHECK(OnEdge < 1.f);
		CHECK(EvaluateEclipseRingOutsideFactor(RingRadius * 1.5, 0.0, 0.0, 0.0, RingRadius) == doctest::Approx(1.f));
		CHECK(EvaluateEclipseRingOutsideFactor(100.0, 100.0, 0.0, 0.0, 0.0) == doctest::Approx(0.f));

		// Inactive / reset Eclipse returns clean neutral multipliers and 0 cd lantern
		const FEclipseArenaAtmosphere Reset = EvaluateEclipseArenaAtmosphere(false, 0.f, 600.f, 0.f);
		CHECK_FALSE(Reset.bActive);
		CHECK(Reset.BlendAlpha == doctest::Approx(0.f));
		CHECK(Reset.DirectionalIntensityMul == doctest::Approx(1.f));
		CHECK(Reset.SkyIntensityMul == doctest::Approx(1.f));
		CHECK(Reset.AmbientFillMul == doctest::Approx(1.f));
		CHECK(Reset.LanternIntensityCd == doctest::Approx(0.f));

		// Full Eclipse inside ring vs outside ring
		const FEclipseArenaAtmosphere Inside = EvaluateEclipseArenaAtmosphere(true, 1.f, 600.f, 0.f);
		const FEclipseArenaAtmosphere Outside = EvaluateEclipseArenaAtmosphere(true, 1.f, 600.f, 1.f);
		CHECK(Inside.bActive);
		CHECK(Inside.DirectionalIntensityMul < 0.35f);
		CHECK(Inside.SkyIntensityMul < 0.30f);
		CHECK(Inside.AmbientFillMul < 0.40f);
		CHECK(Outside.DirectionalIntensityMul < Inside.DirectionalIntensityMul);
		CHECK(Outside.SkyIntensityMul < Inside.SkyIntensityMul);
		CHECK(Outside.AmbientFillMul < Inside.AmbientFillMul);
		CHECK(Outside.VignetteTarget > Inside.VignetteTarget);

		// Personal lantern strictly hits 85 cd at full eclipse and is bounded <= 140 cd (<= 150 cd global cap)
		CHECK(Inside.LanternIntensityCd == doctest::Approx(85.f));
		CHECK(Inside.LanternIntensityCd <= MaxEclipseLanternLightCd);
		CHECK(Inside.LanternIntensityCd <= HardCandelaCeiling);
		CHECK(ClampEclipseLanternCandela(-5.f) == doctest::Approx(0.f));
		CHECK(ClampEclipseLanternCandela(85.f) == doctest::Approx(85.f));
		CHECK(ClampEclipseLanternCandela(12000.f) == doctest::Approx(140.f));

		// Eclipse fog stays within crisp visibility bounds
		for (const FEclipseArenaAtmosphere& E : { Inside, Outside })
		{
			CHECK(E.FogDensityTarget <= MaxChapter2FogDensity);
			CHECK(E.FogMaxOpacityTarget <= MaxChapter2FogOpacity);
			for (int C = 0; C < 3; ++C)
			{
				CHECK(E.EclipseVolumetricEmissiveRgb[C] <= MaxChapter2VolumetricEmissive);
			}
			// Pitch-indigo blue dominance
			CHECK(E.EclipseVolumetricEmissiveRgb[2] > E.EclipseVolumetricEmissiveRgb[1]);
			CHECK(E.EclipseVolumetricEmissiveRgb[2] > E.EclipseVolumetricEmissiveRgb[0]);
		}

		// Root Barrow Gate prop descriptor & Candela bounds (<= 150 cd)
		CHECK(RootBarrowGateDescriptor.PropId == "root_barrow_gate");
		CHECK(RootBarrowGateDescriptor.AssetName == "SM_Prop_RootBarrowGate");
		CHECK(RootBarrowGateDescriptor.PrimaryContentFolder == "/Game/Abyssfire/Props");
		CHECK(RootBarrowGateDescriptor.SealSocketName == "SOCKET_fx_seal");
		CHECK_FALSE(RootBarrowGateDescriptor.FallbackGameIds[0].empty());
		CHECK_FALSE(RootBarrowGateDescriptor.EngineFallbackMeshPath.empty());

		const float SealedCd = EvaluateRootBarrowGateLightCd(true);
		const float UnsealedCd = EvaluateRootBarrowGateLightCd(false);
		CHECK(SealedCd >= MinGateLightCd);
		CHECK(SealedCd <= MaxGateLightCd);
		CHECK(UnsealedCd > SealedCd);
		CHECK(UnsealedCd <= MaxGateLightCd);
		CHECK(UnsealedCd <= HardCandelaCeiling);
		CHECK(ClampGateCandela(5.f) == doctest::Approx(MinGateLightCd));
		CHECK(ClampGateCandela(9999.f) == doctest::Approx(MaxGateLightCd));
	}

	TEST_CASE("actors: Hanged overhead ambush drop curve (+420 cm -> 0 cm over 320 ms with bounce settle)")
	{
		using namespace AbyssChapter2PresentationRules;

		// Perched at +420 cm at or before 0 ms
		CHECK(HangedDropOffsetCm(-10.f) == doctest::Approx(420.f));
		CHECK(HangedDropOffsetCm(0.f) == doctest::Approx(420.f));

		// Monotonic gravity-accelerated descent from 0 ms to 250 ms impact
		float Prev = HangedDropOffsetCm(0.f);
		for (int Ms = 25; Ms <= 250; Ms += 25)
		{
			const float Cur = HangedDropOffsetCm(static_cast<float>(Ms));
			CHECK(Cur < Prev);
			CHECK(Cur >= 0.f);
			Prev = Cur;
		}
		CHECK(HangedDropOffsetCm(HangedDropImpactMs) == doctest::Approx(0.f));

		// Impact dust beat fires strictly once across 250 ms
		CHECK_FALSE(IsHangedDropImpactDue(200.f, 249.f));
		CHECK(IsHangedDropImpactDue(240.f, 255.f));
		CHECK_FALSE(IsHangedDropImpactDue(250.f, 270.f));

		// Damped bounce settle over 250..320 ms (strictly non-negative, peaks at ~14 cm, settles to 0 cm)
		const float MidBounce = HangedDropOffsetCm(285.f);
		CHECK(MidBounce > 0.f);
		CHECK(MidBounce <= HangedDropBouncePeakCm + 0.01f);
		CHECK(HangedDropSquashZ(255.f) < 1.f);
		CHECK(HangedDropSquashZ(255.f) >= 0.85f);

		// Landed at and after 320 ms: strictly 0 cm and 1.0 squash (zero walking/nav interference)
		CHECK(HangedDropOffsetCm(320.f) == doctest::Approx(0.f));
		CHECK(HangedDropOffsetCm(350.f) == doctest::Approx(0.f));
		CHECK(HangedDropOffsetCm(1000.f) == doctest::Approx(0.f));
		CHECK(HangedDropSquashZ(0.f) == doctest::Approx(1.f));
		CHECK(HangedDropSquashZ(320.f) == doctest::Approx(1.f));
		CHECK(HangedDropSquashZ(600.f) == doctest::Approx(1.f));
	}

	TEST_CASE("vfx & sfx: Chapter 2 Unique/Eclipse VFX routing, 55..135 cd (<= 150 cd) & 6 Wave 4 SFX cues")
	{
		using namespace AbyssUniqueVfxRules;

		CHECK(ClampChapter2Candela(10.f) == doctest::Approx(MinChapter2LightIntensityCd));
		CHECK(ClampChapter2Candela(95.f) == doctest::Approx(95.f));
		CHECK(ClampChapter2Candela(9999.f) == doctest::Approx(MaxLightIntensityCd));
		CHECK(MaxLightIntensityCd <= HardCandelaCeiling);

		// All 6 Wave 4 SFX cues match w4-assets audio_manifest.json 1:1
		struct FExpectedSfx
		{
			std::string_view CueId;
			std::string_view AssetName;
		};
		const FExpectedSfx ExpectedSfx[] = {
			{ "sfx_volgan_chain_snap",   "SW_SFX_VolganChainSnap" },
			{ "sfx_volgan_howl",         "SW_SFX_VolganHowl" },
			{ "sfx_volgan_eclipse",      "SW_SFX_VolganEclipse" },
			{ "sfx_hanged_drop",         "SW_SFX_HangedDrop" },
			{ "sfx_unique_eclipse_howl", "SW_SFX_UniqueEclipseHowl" },
			{ "sfx_unique_cantor_choir", "SW_SFX_UniqueCantorChoir" },
		};
		CHECK(Wave4SfxCues.size() == 6);
		for (const FExpectedSfx& Row : ExpectedSfx)
		{
			const FWave4SfxCueSpec* Cue = FindWave4SfxCue(Row.CueId);
			REQUIRE(Cue != nullptr);
			CHECK(Cue->CueId == Row.CueId);
			CHECK(Cue->DefaultAssetName == Row.AssetName);
			CHECK(Cue->ConcurrencyMax >= 1);
			CHECK(Cue->Gain > 0.f);
		}
		CHECK(FindWave4SfxCue("sfx_unknown_ch2") == nullptr);

		// All 4 Chapter 2 VFX specs route cleanly to exact cooked Niagara assets & Candela 55..135 cd (<= 150 cd)
		struct FExpectedVfx
		{
			std::string_view Id;
			std::string_view NiagaraName;
			std::string_view SfxCue;
		};
		const FExpectedVfx ExpectedVfx[] = {
			{ "eclipse_howl",      "NS_AF_Unique_EclipseHowl", "sfx_unique_eclipse_howl" },
			{ "cantor_choir_ring", "NS_AF_Unique_CantorChoir", "sfx_unique_cantor_choir" },
			{ "volgan_eclipse",    "NS_AF_EclipseMoonRing",    "sfx_volgan_eclipse" },
			{ "moonbite_pool",     "NS_AF_MoonbitePool",       "sfx_volgan_howl" },
		};
		std::set<std::string_view> DistinctNiagara;
		for (const FExpectedVfx& Row : ExpectedVfx)
		{
			const FUniqueVfxSpec* Spec = FindChapter2VfxSpec(Row.Id);
			REQUIRE(Spec != nullptr);
			CHECK(FindUniqueProcSpec(Row.Id) == Spec);
			CHECK(Spec->NiagaraAssetName == Row.NiagaraName);
			CHECK(Spec->NiagaraAssetPath == std::string("/Game/Abyssfire/VFX/Niagara/") + std::string(Row.NiagaraName));
			CHECK(AbyssCombatSpectacleRules::ResolveNiagaraAssetName(Row.Id) == Row.NiagaraName);
			DistinctNiagara.insert(Spec->NiagaraAssetName);

			CHECK(Spec->LightIntensityCd >= MinChapter2LightIntensityCd);
			CHECK(Spec->LightIntensityCd <= MaxLightIntensityCd);
			CHECK(Spec->LightIntensityCd <= HardCandelaCeiling);
			CHECK(Spec->LightDurationSec == doctest::Approx(
				Spec->LightAttackSec + Spec->LightHoldSec + Spec->LightDecaySec));
			CHECK(Spec->CameraKickCm > 0.f);
			CHECK(Spec->CameraShakeIntensity > 0.f);
			CHECK(Spec->SfxCueId == Row.SfxCue);
			CHECK(FindWave4SfxCue(Spec->SfxCueId) != nullptr);
			CHECK_FALSE(Spec->FallbackRecipes[0].empty());
			CHECK_FALSE(Spec->FallbackRecipes[1].empty());
		}
		CHECK(DistinctNiagara.size() == Chapter2VfxCount);
		CHECK(FindChapter2VfxSpec("unknown_ch2_vfx") == nullptr);
	}

	TEST_CASE("audio: idempotent `hangwood_eclipse` 4-stem Volgan phase escalation from BaseMix")
	{
		using namespace AbyssMusicRules;

		CHECK(HangwoodEclipseTrackKey == "hangwood_eclipse");
		CHECK(ClampEclipseMusicPhase(-3) == 0);
		CHECK(ClampEclipseMusicPhase(0) == 0);
		CHECK(ClampEclipseMusicPhase(2) == 2);
		CHECK(ClampEclipseMusicPhase(4) == 4);
		CHECK(ClampEclipseMusicPhase(99) == 4);

		const FStemMix Idle = TargetStemMix(ECombatThreat::Idle);
		const FStemMix Pack = TargetStemMix(ECombatThreat::PackCombat);

		// Phase 0 restores BaseMix cleanly
		const FStemMix P0Idle = ApplyEclipseStemEscalation(Idle, 0);
		const FStemMix P0Pack = ApplyEclipseStemEscalation(Pack, 0);
		for (int S = 0; S < 4; ++S)
		{
			CHECK(P0Idle.Gain[S] == doctest::Approx(Idle.Gain[S]));
			CHECK(P0Pack.Gain[S] == doctest::Approx(Pack.Gain[S]));
		}

		// Phase 1 (Chain -> tension), Phase 2 (Chain Breaks -> percussion+tension), Phase 4 (Eclipse -> full choir+percussion)
		const FStemMix P1 = ApplyEclipseStemEscalation(Idle, 1);
		const FStemMix P2 = ApplyEclipseStemEscalation(Idle, 2);
		const FStemMix P3 = ApplyEclipseStemEscalation(Idle, 3);
		const FStemMix P4 = ApplyEclipseStemEscalation(Idle, 4);

		CHECK(P1.Gain[1] >= 0.75f);
		CHECK(P1.Gain[1] > Idle.Gain[1]);
		CHECK(P2.Gain[1] > P1.Gain[1]);
		CHECK(P2.Gain[2] > P1.Gain[2]);
		CHECK(P2.Gain[2] >= 0.85f);
		CHECK(P3.Gain[3] > P2.Gain[3]);
		CHECK(P4.Gain[1] == doctest::Approx(1.00f));
		CHECK(P4.Gain[2] == doctest::Approx(1.00f));
		CHECK(P4.Gain[3] == doctest::Approx(1.00f));
		CHECK(P4.Gain[0] <= P2.Gain[0]);
		CHECK(P2.Gain[0] <= P1.Gain[0]);

		// Strict idempotency from BaseMix through EvaluateCombinedStemMix (never double-stacks, 0 restores base cleanly)
		const FLabyrinthMusicContext NoLab{ false, false, false };
		const FBreachMusicOverlay NoBreach{ false, 0 };
		const FStemMix FirstP2 = EvaluateCombinedStemMix(Pack, NoLab, NoBreach, 2);
		const FStemMix RepeatP2 = EvaluateCombinedStemMix(Pack, NoLab, NoBreach, 2);
		const FStemMix FirstP4 = EvaluateCombinedStemMix(Pack, NoLab, NoBreach, 4);
		const FStemMix RepeatP4 = EvaluateCombinedStemMix(Pack, NoLab, NoBreach, 4);
		const FStemMix Restored = EvaluateCombinedStemMix(Pack, NoLab, NoBreach, 0);
		for (int S = 0; S < 4; ++S)
		{
			CHECK(FirstP2.Gain[S] >= 0.f);
			CHECK(FirstP2.Gain[S] <= 1.f);
			CHECK(RepeatP2.Gain[S] == doctest::Approx(FirstP2.Gain[S]));
			CHECK(RepeatP4.Gain[S] == doctest::Approx(FirstP4.Gain[S]));
			CHECK(Restored.Gain[S] == doctest::Approx(Pack.Gain[S]));
		}
	}
}
