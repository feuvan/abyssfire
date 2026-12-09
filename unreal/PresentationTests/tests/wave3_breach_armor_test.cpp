// Wave 3 presentation tests: Hero Visual Armor Tier 1..3 mesh routing & Candela flash bounds,
// Dynamic Breach Fissure storm atmosphere / prop / VFX / SFX rules (Candela <= 150 cd),
// and idempotent Breach 4-stem music overlay escalation from BaseMix.
#include <cmath>
#include <set>
#include <string>
#include <string_view>

#include "doctest/doctest.h"

#include "Actors/AbyssArmorTierRules.h"
#include "Audio/AbyssMusicRules.h"
#include "World/AbyssBreachPresentationRules.h"

TEST_SUITE("wave3_breach_armor")
{
	TEST_CASE("actors: Hero Armor Tier 1..3 mesh mapping, SKEL_Human contract, fallback & <= 140 cd flash")
	{
		using namespace AbyssArmorTierRules;

		// Class ID normalization accepts def IDs, prefixed game IDs, and SK_Hero_* asset names.
		CHECK(NormalizeHeroClassId("warrior") == "warrior");
		CHECK(NormalizeHeroClassId("Warrior") == "warrior");
		CHECK(NormalizeHeroClassId("player_warrior") == "warrior");
		CHECK(NormalizeHeroClassId("SK_Hero_Warrior") == "warrior");
		CHECK(NormalizeHeroClassId("SK_Hero_Warrior_T3") == "warrior");
		CHECK(NormalizeHeroClassId("player_mage") == "mage");
		CHECK(NormalizeHeroClassId("SK_Hero_Mage_T2") == "mage");
		CHECK(NormalizeHeroClassId("ROGUE") == "rogue");
		CHECK(NormalizeHeroClassId("SK_Hero_Rogue") == "rogue");
		CHECK(NormalizeHeroClassId("monster_goblin").empty());
		CHECK(NormalizeHeroClassId("").empty());

		// Tier clamping
		CHECK(ClampArmorTier(-5) == 1);
		CHECK(ClampArmorTier(0) == 1);
		CHECK(ClampArmorTier(1) == 1);
		CHECK(ClampArmorTier(2) == 2);
		CHECK(ClampArmorTier(3) == 3);
		CHECK(ClampArmorTier(9) == 3);

		// All 3 classes x 3 tiers resolve to exact SK_Hero_<Class>{,_T2,_T3} sharing SKEL_Human.
		struct FExpectedRow
		{
			std::string_view ClassId;
			std::string_view T1;
			std::string_view T2;
			std::string_view T3;
		};
		const FExpectedRow Expected[] = {
			{ "warrior", "SK_Hero_Warrior", "SK_Hero_Warrior_T2", "SK_Hero_Warrior_T3" },
			{ "mage",    "SK_Hero_Mage",    "SK_Hero_Mage_T2",    "SK_Hero_Mage_T3" },
			{ "rogue",   "SK_Hero_Rogue",   "SK_Hero_Rogue_T2",   "SK_Hero_Rogue_T3" },
		};
		for (const FExpectedRow& Row : Expected)
		{
			const std::string_view TierNames[3] = { Row.T1, Row.T2, Row.T3 };
			for (int Tier = 1; Tier <= 3; ++Tier)
			{
				FArmorTierMeshSpec Spec;
				REQUIRE(ResolveArmorTierMesh(Row.ClassId, Tier, Spec));
				CHECK(Spec.ClassId == Row.ClassId);
				CHECK(Spec.Tier == Tier);
				CHECK(Spec.PrimaryAssetName == TierNames[Tier - 1]);
				CHECK(Spec.FallbackAssetName == Row.T1);
				CHECK(Spec.SkeletonName == "SKEL_Human");
				CHECK(Spec.ContentFolder == "Characters");

				// Available primary returns tiered mesh; absent optional T2/T3 safely falls back to Tier 1.
				CHECK(ResolveEffectiveMeshAsset(Spec, true) == TierNames[Tier - 1]);
				CHECK(ResolveEffectiveMeshAsset(Spec, false) == Row.T1);
			}
		}

		// Unknown class fails cleanly without crashing
		FArmorTierMeshSpec BadSpec;
		CHECK_FALSE(ResolveArmorTierMesh("skeleton_archer", 2, BadSpec));
		CHECK(BadSpec.PrimaryAssetName.empty());

		// Per-tier equip flash light/color calibration: T2 = Molten Amber 75 cd, T3 = Sovereign Gold-Ember 120 cd, <= 140 cd
		const FArmorTierFlashSpec& T1Flash = ResolveArmorTierFlash(1);
		const FArmorTierFlashSpec& T2Flash = ResolveArmorTierFlash(2);
		const FArmorTierFlashSpec& T3Flash = ResolveArmorTierFlash(3);

		CHECK_FALSE(T1Flash.bTriggerForgeFx);
		CHECK(T1Flash.LightIntensityCd == doctest::Approx(0.f));

		CHECK(T2Flash.bTriggerForgeFx);
		CHECK(T2Flash.PaletteName == "Molten Amber");
		CHECK(T2Flash.LightIntensityCd == doctest::Approx(75.f));
		CHECK(T2Flash.LightIntensityCd <= HardArmorLightCandelaCeiling);
		CHECK(T2Flash.LightIntensityCd <= 140.f);
		CHECK(T2Flash.SfxCueId == "sfx_armor_tier_equip");

		CHECK(T3Flash.bTriggerForgeFx);
		CHECK(T3Flash.PaletteName == "Sovereign Gold-Ember");
		CHECK(T3Flash.LightIntensityCd == doctest::Approx(120.f));
		CHECK(T3Flash.LightIntensityCd > T2Flash.LightIntensityCd);
		CHECK(T3Flash.LightIntensityCd <= HardArmorLightCandelaCeiling);
		CHECK(T3Flash.LightIntensityCd <= 140.f);
		CHECK(T3Flash.SfxCueId == "sfx_armor_tier_equip");

		// Candela clamp guard strictly enforces [0, 140 cd]
		CHECK(ClampArmorLightCandela(-10.f) == doctest::Approx(0.f));
		CHECK(ClampArmorLightCandela(75.f) == doctest::Approx(75.f));
		CHECK(ClampArmorLightCandela(5000.f) == doctest::Approx(140.f));
	}

	TEST_CASE("world: Breach storm atmosphere proximity/instability blend & crisp ground visibility caps")
	{
		using namespace AbyssBreachPresentationRules;

		// Proximity falloff: 1.0 inside core, monotonic falloff in band, 0.0 outside outer radius
		const double Radius = 900.0;
		const float CoreProx = ComputeProximityFalloff(100.0, 100.0, 100.0, 100.0, Radius);
		const float EdgeProx = ComputeProximityFalloff(100.0 + Radius, 100.0, 100.0, 100.0, Radius);
		const float FarProx = ComputeProximityFalloff(100.0 + Radius * 2.0, 100.0, 100.0, 100.0, Radius);
		CHECK(CoreProx == doctest::Approx(1.f));
		CHECK(EdgeProx > 0.f);
		CHECK(EdgeProx < 1.f);
		CHECK(FarProx == doctest::Approx(0.f));
		CHECK(ComputeProximityFalloff(0.0, 0.0, 0.0, 0.0, 0.0) == doctest::Approx(0.f));

		// Inactive or zero-proximity storm produces zero blend and unity pulse
		const FBreachStormBlend Inactive = EvaluateBreachStormAtmosphere(false, 3, 1.f);
		CHECK_FALSE(Inactive.bActive);
		CHECK(Inactive.BlendWeight == doctest::Approx(0.f));
		CHECK(Inactive.RimTintWeight == doctest::Approx(0.f));
		CHECK(EvaluateBreachPulseScale(Inactive, 1.0) == doctest::Approx(1.f));

		const FBreachStormBlend ZeroProx = EvaluateBreachStormAtmosphere(true, 3, 0.f);
		CHECK_FALSE(ZeroProx.bActive);
		CHECK(ZeroProx.BlendWeight == doctest::Approx(0.f));

		// Instability Tiers 1..3 escalate smoothly while strictly respecting ground-visibility caps
		const FBreachStormBlend T1 = EvaluateBreachStormAtmosphere(true, 1, 1.f);
		const FBreachStormBlend T2 = EvaluateBreachStormAtmosphere(true, 2, 1.f);
		const FBreachStormBlend T3 = EvaluateBreachStormAtmosphere(true, 3, 1.f);
		const FBreachStormBlend T3Half = EvaluateBreachStormAtmosphere(true, 3, 0.5f);

		CHECK(T1.bActive);
		CHECK(T2.bActive);
		CHECK(T3.bActive);
		CHECK(T1.BlendWeight < T2.BlendWeight);
		CHECK(T2.BlendWeight < T3.BlendWeight);
		CHECK(T3Half.BlendWeight < T3.BlendWeight);
		CHECK(T1.RimTintWeight < T3.RimTintWeight);
		CHECK(T1.PulseHz < T3.PulseHz);

		for (const FBreachStormBlend& B : { T1, T2, T3, T3Half })
		{
			CHECK(B.FogDensityTarget <= MaxBreachFogDensity);
			CHECK(B.FogMaxOpacityTarget <= MaxBreachFogOpacity);
			CHECK(B.VolumetricScatteringDistribution <= MaxBreachScatteringDistribution);
			CHECK(B.VolumetricExtinctionScale <= MaxBreachExtinctionScale);
			for (int C = 0; C < 3; ++C)
			{
				CHECK(B.VolumetricEmissiveRgb[C] >= 0.f);
				CHECK(B.VolumetricEmissiveRgb[C] <= MaxBreachVolumetricEmissive);
			}
			// Crimson-violet dominance: red and blue exceed green in volumetric emissive haze
			CHECK(B.VolumetricEmissiveRgb[0] > B.VolumetricEmissiveRgb[1]);
			CHECK(B.VolumetricEmissiveRgb[2] > B.VolumetricEmissiveRgb[1]);
		}

		// Pulse oscillation stays bounded around 1.0
		const float Peak = EvaluateBreachPulseScale(T3, 0.25 / static_cast<double>(T3.PulseHz));
		const float Trough = EvaluateBreachPulseScale(T3, 0.75 / static_cast<double>(T3.PulseHz));
		CHECK(Peak > 1.05f);
		CHECK(Trough < 0.95f);
		CHECK(Peak <= 1.25f);
		CHECK(Trough >= 0.75f);
	}

	TEST_CASE("world & vfx: Breach Fissure prop descriptor, VFX routing, SFX registry & <= 150 cd ceiling")
	{
		using namespace AbyssBreachPresentationRules;

		// Breach Fissure prop descriptor & Candela calibration (60..130 cd, strictly <= 150 cd)
		CHECK(BreachFissurePropDescriptor.AssetName == "SM_Prop_BreachFissureRift");
		CHECK(BreachFissurePropDescriptor.PrimaryContentFolder == "/Game/Abyssfire/Props");
		CHECK_FALSE(BreachFissurePropDescriptor.FallbackGameIds[0].empty());
		CHECK_FALSE(BreachFissurePropDescriptor.EngineFallbackMeshPath.empty());
		CHECK(BreachFissurePropDescriptor.ActiveScale > BreachFissurePropDescriptor.DormantScale);

		const float DormantCd = EvaluateBreachPropLightCd(false, 1);
		const float ActiveT1Cd = EvaluateBreachPropLightCd(true, 1);
		const float ActiveT2Cd = EvaluateBreachPropLightCd(true, 2);
		const float ActiveT3Cd = EvaluateBreachPropLightCd(true, 3);
		CHECK(DormantCd >= MinBreachPropLightCd);
		CHECK(DormantCd <= MaxBreachPropLightCd);
		CHECK(ActiveT1Cd > DormantCd);
		CHECK(ActiveT2Cd > ActiveT1Cd);
		CHECK(ActiveT3Cd >= ActiveT2Cd);
		for (const float Cd : { DormantCd, ActiveT1Cd, ActiveT2Cd, ActiveT3Cd })
		{
			CHECK(Cd >= MinBreachPropLightCd);
			CHECK(Cd <= MaxBreachPropLightCd);
			CHECK(Cd <= HardCandelaCeiling);
		}
		CHECK(ClampPropCandela(10.f) == doctest::Approx(MinBreachPropLightCd));
		CHECK(ClampPropCandela(9999.f) == doctest::Approx(MaxBreachPropLightCd));

		// All 5 Breach/Armor VFX routes map to exact Niagara assets, Candela 50..135 cd (<= 150 cd), and Wave 3 SFX cues
		struct FExpectedVfx
		{
			std::string_view Kind;
			std::string_view AssetName;
			std::string_view SfxCue;
		};
		const FExpectedVfx ExpectedVfx[] = {
			{ "breach_open",      "NS_AF_BreachFissureIdle", "sfx_breach_open" },
			{ "breach_wave",      "NS_AF_BreachWavePulse",   "sfx_breach_wave" },
			{ "breach_seal",      "NS_AF_BreachSealBurst",   "sfx_breach_seal" },
			{ "breach_collapse",  "NS_AF_BreachWavePulse",   "sfx_breach_collapse" },
			{ "armor_tier_forge", "NS_AF_ArmorTierForge",    "sfx_armor_tier_equip" },
		};
		for (const FExpectedVfx& Row : ExpectedVfx)
		{
			const FBreachVfxSpec* Spec = FindBreachVfxSpec(Row.Kind);
			REQUIRE(Spec != nullptr);
			CHECK(Spec->NiagaraAssetName == Row.AssetName);
			CHECK(Spec->NiagaraAssetPath == std::string("/Game/Abyssfire/VFX/Niagara/") + std::string(Row.AssetName));
			CHECK(Spec->LightIntensityCd >= MinBreachVfxLightCd);
			CHECK(Spec->LightIntensityCd <= MaxBreachVfxLightCd);
			CHECK(Spec->LightIntensityCd <= HardCandelaCeiling);
			CHECK(Spec->CameraKickCm > 0.f);
			CHECK(Spec->CameraShakeIntensity > 0.f);
			CHECK(Spec->SfxCueId == Row.SfxCue);
			CHECK_FALSE(Spec->FallbackRecipes[0].empty());
			CHECK_FALSE(Spec->FallbackRecipes[1].empty());

			// Every VFX SFX cue ID resolves in Wave3SfxCues
			const FWave3SfxCueSpec* Cue = FindWave3SfxCue(Row.SfxCue);
			REQUIRE(Cue != nullptr);
			CHECK(Cue->CueId == Row.SfxCue);
			CHECK_FALSE(Cue->DefaultAssetName.empty());
			CHECK(Cue->ConcurrencyMax >= 1);
		}
		CHECK(FindBreachVfxSpec("unknown_breach_fx") == nullptr);
		CHECK(Wave3SfxCues.size() == 5);
		CHECK(ClampVfxCandela(0.f) == doctest::Approx(MinBreachVfxLightCd));
		CHECK(ClampVfxCandela(20000.f) == doctest::Approx(MaxBreachVfxLightCd));

		// Burst scale helper clamps cleanly
		const FBreachVfxSpec* SealSpec = FindBreachVfxSpec("breach_seal");
		REQUIRE(SealSpec != nullptr);
		CHECK(ComputeBreachBurstScale(*SealSpec, 0.f) == doctest::Approx(SealSpec->BaseScale));
		CHECK(ComputeBreachBurstScale(*SealSpec, 50000.f) == doctest::Approx(SealSpec->BaseScale * 2.25f));
	}

	TEST_CASE("audio: idempotent Breach 4-stem music overlay escalation from BaseMix")
	{
		using namespace AbyssMusicRules;

		const FStemMix Idle = TargetStemMix(ECombatThreat::Idle);
		const FStemMix Pack = TargetStemMix(ECombatThreat::PackCombat);

		// Outside Breach: BaseMix is returned unchanged
		const FStemMix OutsideIdle = ApplyBreachStemEscalation(Idle, FBreachMusicOverlay{ false, 0 });
		const FStemMix OutsidePack = ApplyBreachStemEscalation(Pack, FBreachMusicOverlay{ false, 3 });
		for (int S = 0; S < 4; ++S)
		{
			CHECK(OutsideIdle.Gain[S] == doctest::Approx(Idle.Gain[S]));
			CHECK(OutsidePack.Gain[S] == doctest::Approx(Pack.Gain[S]));
		}

		// Monotonic escalation across Waves 1 -> 2 -> 3
		const FStemMix Wave1 = ApplyBreachStemEscalation(Idle, FBreachMusicOverlay{ true, 1 });
		const FStemMix Wave2 = ApplyBreachStemEscalation(Idle, FBreachMusicOverlay{ true, 2 });
		const FStemMix Wave3 = ApplyBreachStemEscalation(Idle, FBreachMusicOverlay{ true, 3 });

		CHECK(Wave1.Gain[1] > Idle.Gain[1]);
		CHECK(Wave2.Gain[1] > Wave1.Gain[1]);
		CHECK(Wave3.Gain[1] >= Wave2.Gain[1]);
		CHECK(Wave3.Gain[1] == doctest::Approx(1.f));
		CHECK(Wave3.Gain[2] == doctest::Approx(1.f));
		CHECK(Wave1.Gain[3] < Wave2.Gain[3]);
		CHECK(Wave2.Gain[3] < Wave3.Gain[3]);
		CHECK(Wave3.Gain[3] >= 0.90f);
		CHECK(Wave1.Gain[0] >= Wave2.Gain[0]);
		CHECK(Wave2.Gain[0] >= Wave3.Gain[0]);

		// Wave number clamping (0 -> 1, 99 -> 3)
		const FStemMix WaveLow = ApplyBreachStemEscalation(Idle, FBreachMusicOverlay{ true, 0 });
		const FStemMix WaveHigh = ApplyBreachStemEscalation(Idle, FBreachMusicOverlay{ true, 99 });
		for (int S = 0; S < 4; ++S)
		{
			CHECK(WaveLow.Gain[S] == doctest::Approx(Wave1.Gain[S]));
			CHECK(WaveHigh.Gain[S] == doctest::Approx(Wave3.Gain[S]));
		}

		// Strict idempotency: re-evaluating from BaseMix across repeated calls never double-stacks,
		// and turning Breach off restores BaseMix cleanly.
		const FLabyrinthMusicContext NoLab{ false, false, false };
		const FStemMix FirstW2 = EvaluateCombinedStemMix(Pack, NoLab, FBreachMusicOverlay{ true, 2 });
		const FStemMix RepeatW2 = EvaluateCombinedStemMix(Pack, NoLab, FBreachMusicOverlay{ true, 2 });
		const FStemMix Deescalated = EvaluateCombinedStemMix(Pack, NoLab, FBreachMusicOverlay{ false, 0 });
		for (int S = 0; S < 4; ++S)
		{
			CHECK(FirstW2.Gain[S] >= 0.f);
			CHECK(FirstW2.Gain[S] <= 1.f);
			CHECK(RepeatW2.Gain[S] == doctest::Approx(FirstW2.Gain[S]));
			CHECK(Deescalated.Gain[S] == doctest::Approx(Pack.Gain[S]));
		}

		// Combined Labyrinth + Breach overlay stays strictly bounded in [0, 1] and idempotent
		const FLabyrinthMusicContext CursedLab{ true, true, false };
		const FStemMix Combined1 = EvaluateCombinedStemMix(Pack, CursedLab, FBreachMusicOverlay{ true, 3 });
		const FStemMix Combined2 = EvaluateCombinedStemMix(Pack, CursedLab, FBreachMusicOverlay{ true, 3 });
		for (int S = 0; S < 4; ++S)
		{
			CHECK(Combined1.Gain[S] >= 0.f);
			CHECK(Combined1.Gain[S] <= 1.f);
			CHECK(Combined2.Gain[S] == doctest::Approx(Combined1.Gain[S]));
		}
	}
}
