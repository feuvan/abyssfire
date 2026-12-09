// Pure UE-free rules for 3A combat spectacle systems: shadow-casting dynamic spell light pool, Niagara asset routing,
// and fractured physics debris trajectories (tested outside UE alongside PresentationTests).
#pragma once

#include <algorithm>
#include <cmath>
#include <string_view>

namespace AbyssCombatSpectacleRules
{
	inline constexpr int PoolLightCount = 12;
	inline constexpr int ShadowCastingLightCount = 6;
	inline constexpr float VolumetricScatteringIntensity = 2.5f;

	inline constexpr int DebrisMaxChunks = 48;
	inline constexpr float DebrisLifetimeSec = 2.5f;
	inline constexpr float DebrisGravityCmS2 = -1850.f;
	inline constexpr float DebrisRestitution = 0.42f;
	inline constexpr float DebrisBounceFriction = 0.68f;

	/** Desktop High (Tier 2) and Epic (Tier 3) enable real-time whole-scene shadows on the top dynamic spell lights. */
	inline constexpr bool ShouldCastDynamicLightShadows(int Tier, bool bMobile)
	{
		return !bMobile && Tier >= 2;
	}

	/** Number of active dynamic point-light slots by platform & tier (up to 12 on High/Epic desktop). */
	inline constexpr int ActiveLightPoolBudget(int Tier, bool bMobile)
	{
		if (bMobile)
		{
			return Tier >= 2 ? 4 : 0;
		}
		if (Tier <= 0)
		{
			return 4;
		}
		if (Tier == 1)
		{
			return 8;
		}
		return PoolLightCount;
	}

	/** Smooth attack / hold / exponential-decay envelope for transient spell & combat flash lights. */
	struct FLightEnvelope
	{
		float AttackSec = 0.04f;
		float HoldSec = 0.06f;
		float DecaySec = 0.35f;

		float TotalSec() const
		{
			return (std::max)(0.f, AttackSec) + (std::max)(0.f, HoldSec) + (std::max)(0.01f, DecaySec);
		}
	};

	inline float EvaluateEnvelope(float AgeSec, const FLightEnvelope& Env)
	{
		if (AgeSec < 0.f)
		{
			return 0.f;
		}
		const float Attack = (std::max)(0.f, Env.AttackSec);
		const float Hold = (std::max)(0.f, Env.HoldSec);
		const float Decay = (std::max)(0.01f, Env.DecaySec);
		if (Attack > 0.f && AgeSec < Attack)
		{
			const float T = AgeSec / Attack;
			return T * T * (3.f - 2.f * T);
		}
		const float AfterAttack = AgeSec - Attack;
		if (AfterAttack < Hold)
		{
			return 1.f;
		}
		const float DecayElapsed = AfterAttack - Hold;
		if (DecayElapsed >= Decay)
		{
			return 0.f;
		}
		const float U = DecayElapsed / Decay;
		const float Inv = 1.f - U;
		return Inv * Inv;
	}

	/** Priority score for selecting the top 12 dynamic lights around the camera focus (higher wins). */
	inline float ComputeLightPriority(float DistSqCm, float Intensity, bool bBurst, bool bPreferShadows)
	{
		const float DistTerm = 1.f / (1.f + DistSqCm / (900.f * 900.f));
		const float BurstBoost = bBurst ? 1.65f : 1.0f;
		const float ShadowBoost = bPreferShadows ? 1.25f : 1.0f;
		return (std::max)(0.01f, Intensity) * DistTerm * BurstBoost * ShadowBoost;
	}

	/** Debris fade factor [0..1]: solid for the first 65 % of life, then smoothly shrinks/fades out over the rest. */
	inline float ComputeDebrisFade(float AgeSec, float LifeSec)
	{
		if (!(LifeSec > 0.f) || AgeSec >= LifeSec)
		{
			return 0.f;
		}
		if (AgeSec <= 0.f)
		{
			return 1.f;
		}
		const float U = AgeSec / LifeSec;
		if (U <= 0.65f)
		{
			return 1.f;
		}
		const float T = (U - 0.65f) / 0.35f;
		return 1.f - T * T * (3.f - 2.f * T);
	}

	/** Maps logical combat/world VFX keys to Niagara asset names under /Game/Abyssfire/VFX/Niagara/. */
	inline std::string_view ResolveNiagaraAssetName(std::string_view LogicalKey)
	{
		if (LogicalKey == "hit.crit")        return "NS_Hit_Crit";
		if (LogicalKey == "hit.kill")        return "NS_Hit_Kill";
		if (LogicalKey == "hit.parry")       return "NS_Parry_Clash";
		if (LogicalKey == "skill.fire")      return "NS_Skill_Fire";
		if (LogicalKey == "skill.cold")      return "NS_Skill_Frost";
		if (LogicalKey == "skill.lightning") return "NS_Skill_Lightning";
		if (LogicalKey == "skill.poison")    return "NS_Skill_Poison";
		if (LogicalKey == "skill.arcane")    return "NS_Skill_Arcane";
		if (LogicalKey == "skill.physical")  return "NS_Skill_Physical";
		if (LogicalKey == "loot.legendary")  return "NS_Loot_Legendary";
		if (LogicalKey == "loot.set")        return "NS_Loot_Set";
		if (LogicalKey == "hero.awaken")     return "NS_Hero_Awaken";
		if (LogicalKey == "hero.levelup")    return "NS_Hero_LevelUp";
		return {};
	}
}
