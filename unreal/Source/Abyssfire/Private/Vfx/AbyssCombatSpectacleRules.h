// Pure UE-free rules for 3A combat spectacle systems: shadow-casting dynamic spell light pool, Niagara asset routing
// (aligned with asset-forge's /Game/Abyssfire/VFX/Niagara/NS_* build), and fractured physics debris trajectories.
#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>

namespace AbyssCombatSpectacleRules
{
	inline constexpr int PoolLightCount = 12;
	inline constexpr int ShadowCastingLightCount = 2;
	/** Rank hysteresis: an active shadow-casting light keeps shadows until rank > 4 or hold >= 250 ms. */
	inline constexpr int ShadowHysteresisRank = 4;
	inline constexpr float ShadowMinHoldSec = 0.25f;
	inline constexpr float VolumetricScatteringIntensity = 1.10f;

	inline constexpr int DebrisMaxChunks = 48;
	inline constexpr float DebrisLifetimeSec = 2.5f;
	inline constexpr float DebrisGravityCmS2 = -1850.f;
	inline constexpr float DebrisRestitution = 0.42f;
	inline constexpr float DebrisBounceFriction = 0.68f;

	/** Desktop Epic (Tier 3) enables real-time whole-scene shadows on the top 2 dynamic spell lights (High keeps all 12 colorful lights shadow-free to avoid 36 cubemap shadow faces/frame). */
	inline constexpr bool ShouldCastDynamicLightShadows(int Tier, bool bMobile)
	{
		return !bMobile && Tier >= 3;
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

	/**
	 * Maps logical combat/world VFX keys to exact cooked Niagara asset names under /Game/Abyssfire/VFX/Niagara/
	 * matching asset-forge's ue/niagara_fx.py contract.
	 */
	inline std::string_view ResolveNiagaraAssetName(std::string_view LogicalKey)
	{
		// Weapon trails (attached to weapon_r during hero Attack/Signature swings)
		if (LogicalKey == "trail.ember" || LogicalKey == "trail.fire" || LogicalKey == "trail.warrior")
			return "NS_WeaponTrail_Ember";
		if (LogicalKey == "trail.frost" || LogicalKey == "trail.cold" || LogicalKey == "trail.ice" || LogicalKey == "trail.mage")
			return "NS_WeaponTrail_Frost";
		if (LogicalKey == "trail.shadow" || LogicalKey == "trail.arcane" || LogicalKey == "trail.poison" || LogicalKey == "trail.rogue")
			return "NS_WeaponTrail_Shadow";

		// Combat impacts, parries, and elemental reactions
		if (LogicalKey == "hit.parry")                                            return "NS_ParryClash";
		if (LogicalKey == "reaction.shatter" || LogicalKey == "skill.cold"
			|| LogicalKey == "skill.ice")                                         return "NS_ShatterIce";
		if (LogicalKey == "reaction.detonate" || LogicalKey == "skill.fire"
			|| LogicalKey == "hit.crit" || LogicalKey == "hit.kill")              return "NS_DetonateFire";
		if (LogicalKey == "reaction.overload" || LogicalKey == "skill.lightning") return "NS_OverloadArc";
		if (LogicalKey == "skill.arcane" || LogicalKey == "skill.poison")         return "NS_OverloadArc";
		if (LogicalKey == "skill.physical")                                       return "NS_ParryClash";

		// Awakening & level-up spectacle
		if (LogicalKey == "hero.awaken" || LogicalKey == "hero.levelup")          return "NS_Awakening_Burst";

		// Loot pillar beams
		if (LogicalKey == "loot.legendary")                                       return "NS_LootBeam_Legendary";
		if (LogicalKey == "loot.set")                                             return "NS_LootBeam_Set";
		if (LogicalKey == "loot.rare")                                            return "NS_LootBeam_Rare";

		// Wave 2: Labyrinth Rift, Patron Boons, and 6 Bespoke Boss Unique active procs
		if (LogicalKey == "labyrinth_rift_portal" || LogicalKey == "labyrinth.rift")
			return "NS_AF_LabyrinthRiftPortal";
		if (LogicalKey == "boon_acquire" || LogicalKey == "labyrinth.boon")
			return "NS_AF_BoonAcquire";
		if (LogicalKey == "emberbrand_wave" || LogicalKey == "unique.emberbrand_wave")
			return "NS_AF_Unique_EmberbrandWave";
		if (LogicalKey == "oath_counter" || LogicalKey == "unique.oath_counter")
			return "NS_AF_Unique_OathNova";
		if (LogicalKey == "bell_toll_echo" || LogicalKey == "unique.bell_toll_echo")
			return "NS_AF_Unique_BellToll";
		if (LogicalKey == "grave_cleave" || LogicalKey == "unique.grave_cleave")
			return "NS_AF_Unique_GraveEruption";
		if (LogicalKey == "abyss_volley" || LogicalKey == "unique.abyss_volley")
			return "NS_AF_Unique_AbyssVolley";
		if (LogicalKey == "ash_phoenix_pulse" || LogicalKey == "unique.ash_phoenix_pulse")
			return "NS_AF_Unique_AshPhoenix";

		// Wave 4: Chapter 2 Boss Uniques & Volgan Eclipse VFX
		if (LogicalKey == "eclipse_howl" || LogicalKey == "unique.eclipse_howl")
			return "NS_AF_Unique_EclipseHowl";
		if (LogicalKey == "cantor_choir_ring" || LogicalKey == "unique.cantor_choir_ring")
			return "NS_AF_Unique_CantorChoir";
		if (LogicalKey == "volgan_eclipse" || LogicalKey == "eclipse.moon_ring")
			return "NS_AF_EclipseMoonRing";
		if (LogicalKey == "moonbite_pool" || LogicalKey == "eclipse.moonbite_pool")
			return "NS_AF_MoonbitePool";
		return {};
	}

	/**
	 * Converts snake_case / prefixed prop ids (e.g. "tar_cask", "prop_ash_urn", "barrel") into the PascalCase stem
	 * used by asset-forge's /Game/Abyssfire/Meshes/Destructibles/SM_Frac_<PascalCase>_<0..3>.
	 */
	inline std::string PropIdToDebrisStem(std::string_view RawPropId)
	{
		if (RawPropId.size() > 5 && RawPropId.substr(0, 5) == "prop_")
		{
			RawPropId.remove_prefix(5);
		}
		else if (RawPropId.size() > 6 && RawPropId.substr(0, 6) == "decor_")
		{
			RawPropId.remove_prefix(6);
		}
		std::string Out;
		Out.reserve(RawPropId.size());
		bool bUpperNext = true;
		for (const char C : RawPropId)
		{
			if (C == '_' || C == '-' || C == ' ' || C == '.')
			{
				bUpperNext = true;
				continue;
			}
			if (bUpperNext && C >= 'a' && C <= 'z')
			{
				Out.push_back(static_cast<char>(C - 'a' + 'A'));
			}
			else
			{
				Out.push_back(C);
			}
			bUpperNext = false;
		}
		return Out;
	}
}
