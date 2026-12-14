// Phase-1 / Phase-2 3A presentation rules: dynamic spell light pool & Niagara/debris spectacle, two-bone foot terrain
// IK, Epic Tier 3 quality rules, extended 3A AnimAction rules, and 4-stem interactive combat music mixer.
#include <cmath>
#include <string>

#include "doctest/doctest.h"

#include "Actors/AbyssAnimActionRules.h"
#include "Anim/AbyssFootIkRules.h"
#include "Audio/AbyssMusicRules.h"
#include "Vfx/AbyssCombatSpectacleRules.h"
#include "World/AbyssQualityRules.h"

TEST_SUITE("combat3a_present")
{
	TEST_CASE("spectacle: dynamic light pool budgets, shadows, envelopes, and priority")
	{
		using namespace AbyssCombatSpectacleRules;

		CHECK(ActiveLightPoolBudget(0, false) == 4);
		CHECK(ActiveLightPoolBudget(1, false) == 8);
		CHECK(ActiveLightPoolBudget(2, false) == PoolLightCount);
		CHECK(ActiveLightPoolBudget(3, false) == PoolLightCount);
		CHECK(ActiveLightPoolBudget(0, true) == 0);
		CHECK(ActiveLightPoolBudget(1, true) == 0);
		CHECK(ActiveLightPoolBudget(2, true) == 4);

		CHECK_FALSE(ShouldCastDynamicLightShadows(0, false));
		CHECK_FALSE(ShouldCastDynamicLightShadows(1, false));
		CHECK_FALSE(ShouldCastDynamicLightShadows(2, false));
		CHECK(ShouldCastDynamicLightShadows(3, false));
		CHECK_FALSE(ShouldCastDynamicLightShadows(3, true));
		CHECK(ShadowCastingLightCount == 2);

		FLightEnvelope Env{ 0.04f, 0.06f, 0.30f };
		CHECK(Env.TotalSec() == doctest::Approx(0.40f));
		CHECK(EvaluateEnvelope(-0.01f, Env) == doctest::Approx(0.f));
		CHECK(EvaluateEnvelope(0.02f, Env) == doctest::Approx(0.5f));
		CHECK(EvaluateEnvelope(0.06f, Env) == doctest::Approx(1.f));
		CHECK(EvaluateEnvelope(0.25f, Env) == doctest::Approx(0.25f));
		CHECK(EvaluateEnvelope(0.41f, Env) == doctest::Approx(0.f));

		const float NearBurst = ComputeLightPriority(100.f * 100.f, 50.f, true, true);
		const float FarSteady = ComputeLightPriority(2000.f * 2000.f, 50.f, false, false);
		CHECK(NearBurst > FarSteady * 5.f);
	}

	TEST_CASE("spectacle: Niagara asset routing and destructible debris stems & fade")
	{
		using namespace AbyssCombatSpectacleRules;

		CHECK(ResolveNiagaraAssetName("trail.warrior") == "NS_WeaponTrail_Ember");
		CHECK(ResolveNiagaraAssetName("trail.mage") == "NS_WeaponTrail_Frost");
		CHECK(ResolveNiagaraAssetName("trail.rogue") == "NS_WeaponTrail_Shadow");
		CHECK(ResolveNiagaraAssetName("hit.parry") == "NS_ParryClash");
		CHECK(ResolveNiagaraAssetName("reaction.shatter") == "NS_ShatterIce");
		CHECK(ResolveNiagaraAssetName("reaction.detonate") == "NS_DetonateFire");
		CHECK(ResolveNiagaraAssetName("reaction.overload") == "NS_OverloadArc");
		CHECK(ResolveNiagaraAssetName("hero.awaken") == "NS_Awakening_Burst");
		CHECK(ResolveNiagaraAssetName("loot.legendary") == "NS_LootBeam_Legendary");
		CHECK(ResolveNiagaraAssetName("loot.set") == "NS_LootBeam_Set");
		CHECK(ResolveNiagaraAssetName("loot.rare") == "NS_LootBeam_Rare");
		CHECK(ResolveNiagaraAssetName("unknown.key").empty());

		CHECK(PropIdToDebrisStem("barrel") == "Barrel");
		CHECK(PropIdToDebrisStem("tar_cask") == "TarCask");
		CHECK(PropIdToDebrisStem("prop_ash_urn") == "AshUrn");
		CHECK(PropIdToDebrisStem("decor_bone_cairn") == "BoneCairn");
		CHECK(PropIdToDebrisStem("barricade") == "Barricade");

		CHECK(ComputeDebrisFade(0.f, 2.5f) == doctest::Approx(1.f));
		CHECK(ComputeDebrisFade(1.5f, 2.5f) == doctest::Approx(1.f));
		CHECK(ComputeDebrisFade(2.0625f, 2.5f) == doctest::Approx(0.5f));
		CHECK(ComputeDebrisFade(2.5f, 2.5f) == doctest::Approx(0.f));
	}

	TEST_CASE("foot IK: pelvis drop and exact non-stretching two-bone leg solution")
	{
		using namespace AbyssFootIkRules;

		const FPelvisAndFootTargets Targets = ComputePelvisAndFootTargets(-14.0, 6.0);
		CHECK(Targets.PelvisDropCm == doctest::Approx(-14.0));
		CHECK(Targets.LeftLiftCm == doctest::Approx(0.0));
		CHECK(Targets.RightLiftCm == doctest::Approx(20.0));

		// Clamp extreme offsets to +-MaxFootOffsetCm
		const FPelvisAndFootTargets Clamped = ComputePelvisAndFootTargets(-60.0, 60.0);
		CHECK(Clamped.PelvisDropCm == doctest::Approx(-MaxFootOffsetCm));
		CHECK(Clamped.RightLiftCm == doctest::Approx(MaxFootOffsetCm));

		// Realistic humanoid leg: thigh at Z=92, calf at Z=48 (upper=44), foot at Z=4 (lower=44)
		const FVec3 Thigh{ 10.0, 0.0, 92.0 };
		const FVec3 Calf{ 10.0, 4.0, 48.0 };
		const FVec3 Foot{ 10.0, 0.0, 4.0 };
		const double UpperLen = Length(Calf - Thigh);
		const double LowerLen = Length(Foot - Calf);

		const FVec3 Pole = ComputeKneeJointTarget(Thigh, Calf, Foot);
		CHECK(Pole.Y > Calf.Y);

		const FVec3 Effector{ 10.0, 0.0, 22.0 }; // 18 cm uphill step
		const FTwoBoneSolution Sol = SolveTwoBonePositions(Thigh, Calf, Foot, Pole, Effector);
		CHECK(Length(Sol.OutJointPos - Thigh) == doctest::Approx(UpperLen).epsilon(1e-4));
		CHECK(Length(Sol.OutEndPos - Sol.OutJointPos) == doctest::Approx(LowerLen).epsilon(1e-4));
		CHECK(Length(Sol.OutEndPos - Effector) == doctest::Approx(0.0).epsilon(1e-4));
		CHECK(Sol.OutJointPos.Y > Thigh.Y); // knee bends anatomically forward (+Y)
	}

	TEST_CASE("quality: Epic tier 3 next-gen desktop & native 100% resolution")
	{
		using namespace AbyssQualityRules;

		CHECK_FALSE(UsesNextGenDesktop(2, false));
		CHECK(UsesNextGenDesktop(3, false));
		CHECK_FALSE(UsesNextGenDesktop(3, true));
		CHECK(EpicMaxDynamicLights == 64);

		// Desktop Epic targets 1440p internal TSR resolution (66.7% on 4K, 60% floor on 5K, 100% on <=1440p)
		CHECK(ScreenPercentageForTier(1440, 2.f, 3, false, false) == doctest::Approx(100.f));
		CHECK(ScreenPercentageForTier(2160, 2.f, 3, false, false) == doctest::Approx(66.6667f).epsilon(0.01));
		CHECK(ScreenPercentageForTier(2880, 2.f, 3, false, false) == doctest::Approx(60.f));
		// Explicit scale override falls back to ScreenPercentage formula
		CHECK(ScreenPercentageForTier(2160, 1.5f, 3, false, true) == doctest::Approx(50.f));
		// High tier (2) and Mobile still apply the 720 * scale cap
		CHECK(ScreenPercentageForTier(2160, 1.5f, 2, false, false) == doctest::Approx(50.f));
		CHECK(ScreenPercentageForTier(2160, 1.5f, 3, true, false) == doctest::Approx(50.f));
	}

	TEST_CASE("anim actions: 3A combat actions map cleanly with fallback chains")
	{
		using namespace AbyssAnimActionRules;

		CHECK(KindOf(abyss::AnimAction::Attack03) == EActionKind::Attack);
		CHECK(KindOf(abyss::AnimAction::Parry) == EActionKind::Emote);
		CHECK(KindOf(abyss::AnimAction::Riposte) == EActionKind::Attack);
		CHECK(KindOf(abyss::AnimAction::HeavyCharge) == EActionKind::Cast);
		CHECK(KindOf(abyss::AnimAction::HeavyRelease) == EActionKind::Attack);
		CHECK(KindOf(abyss::AnimAction::Staggered) == EActionKind::Emote);
		CHECK(KindOf(abyss::AnimAction::Execution) == EActionKind::Signature);
		CHECK(KindOf(abyss::AnimAction::Awaken) == EActionKind::Signature);

		CHECK(NamedClip(abyss::AnimAction::Parry) == "Parry");
		CHECK(NamedClip(abyss::AnimAction::Execution) == "Execution");
		CHECK(NamedClip(abyss::AnimAction::Awaken) == "Awaken");

		CHECK(IsHoldAction(abyss::AnimAction::Staggered));
		CHECK(ForcesLoop(abyss::AnimAction::Staggered));
		CHECK_FALSE(StretchesToDuration(abyss::AnimAction::Attack03));
		CHECK_FALSE(StretchesToDuration(abyss::AnimAction::HeavyRelease));
		CHECK_FALSE(StretchesToDuration(abyss::AnimAction::Staggered));

		const FCombatClipFallbacks ParryFb = CombatClipFallbacks("Parry");
		CHECK(ParryFb.Count == 3);
		CHECK(ParryFb.Candidates[0] == "Parry");
		CHECK(ParryFb.Candidates[2] == "Attack01");

		const FCombatClipFallbacks ExecFb = CombatClipFallbacks("Execution");
		CHECK(ExecFb.Count == 4);
		CHECK(ExecFb.Candidates[0] == "Execution");
	}

	TEST_CASE("music: 4-stem interactive threat classification and smooth fade")
	{
		using namespace AbyssMusicRules;

		FThreatInputs In;
		CHECK(ClassifyCombatThreat(In) == ECombatThreat::Idle);

		In.ActiveHostiles = 2;
		CHECK(ClassifyCombatThreat(In) == ECombatThreat::PackCombat);

		In.bHasStaggered = true;
		CHECK(ClassifyCombatThreat(In) == ECombatThreat::EliteOrStagger);

		In.bHeroAwakening = true;
		CHECK(ClassifyCombatThreat(In) == ECombatThreat::BossOrAwakening);

		FStemMix Cur = TargetStemMix(ECombatThreat::Idle);
		const FStemMix Target = TargetStemMix(ECombatThreat::BossOrAwakening);
		CHECK(Cur.Gain[0] == doctest::Approx(1.f));
		CHECK(Cur.Gain[3] == doctest::Approx(0.f));
		CHECK(Target.Gain[3] == doctest::Approx(1.f));

		StepStemMix(Cur, Target, 0.55f, 1.1f, 2.4f);
		CHECK(Cur.Gain[3] == doctest::Approx(0.5f));
		StepStemMix(Cur, Target, 1.0f, 1.1f, 2.4f);
		CHECK(Cur.Gain[3] == doctest::Approx(1.f));
		CHECK(Cur.Gain[0] == doctest::Approx(0.55f));
	}
}
