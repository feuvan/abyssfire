// Pure UE-free rules for 3A combat spectacle systems: shadow-casting dynamic spell light pool, Niagara asset routing
// (aligned with asset-forge's /Game/Abyssfire/VFX/Niagara/NS_* build), and fractured physics debris trajectories.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

#include "abyss/data/CombatData.h"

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

	// ---- Immersive v0.40: 3A Weapon-Archetype Kinesthetics & Living Camp Micro-Life ----

	/** Per-hit kinesthetic feel profile scaled by hero weapon archetype and impact severity. */
	struct FWeaponKinesthetics
	{
		float HitStopMs = 40.f;
		float CameraKickCm = 24.f;
		float CameraKickSec = 0.15f;
		float SlashRibbonScale = 1.05f;
		float GroundDustRadiusCm = 0.f;
	};

	inline FWeaponKinesthetics EvaluateWeaponKinesthetics(
		abyss::WeaponArchetypeId Archetype, bool bCrit, bool bHeavy, bool bKilled)
	{
		FWeaponKinesthetics Out;
		switch (Archetype)
		{
		case abyss::WeaponArchetypeId::Dagger:
			Out = FWeaponKinesthetics{ 22.f, 14.f, 0.11f, 0.72f, 0.f };
			break;
		case abyss::WeaponArchetypeId::Bow:
			Out = FWeaponKinesthetics{ 26.f, 16.f, 0.12f, 0.80f, 0.f };
			break;
		case abyss::WeaponArchetypeId::Wand:
			Out = FWeaponKinesthetics{ 28.f, 16.f, 0.13f, 0.85f, 0.f };
			break;
		case abyss::WeaponArchetypeId::Staff:
			Out = FWeaponKinesthetics{ 34.f, 20.f, 0.14f, 1.00f, 0.f };
			break;
		case abyss::WeaponArchetypeId::Shield:
			Out = FWeaponKinesthetics{ 54.f, 30.f, 0.17f, 1.15f, 88.f };
			break;
		case abyss::WeaponArchetypeId::Axe:
			Out = FWeaponKinesthetics{ 64.f, 38.f, 0.19f, 1.40f, 112.f };
			break;
		case abyss::WeaponArchetypeId::Mace:
			Out = FWeaponKinesthetics{ 72.f, 44.f, 0.21f, 1.32f, 135.f };
			break;
		case abyss::WeaponArchetypeId::Sword:
		case abyss::WeaponArchetypeId::Unarmed:
		default:
			Out = FWeaponKinesthetics{ 40.f, 24.f, 0.15f, 1.05f, 0.f };
			break;
		}
		if (bHeavy)
		{
			Out.HitStopMs += 20.f;
			Out.CameraKickCm *= 1.28f;
			Out.CameraKickSec = (std::max)(Out.CameraKickSec, 0.18f);
			Out.SlashRibbonScale *= 1.18f;
			Out.GroundDustRadiusCm = (std::max)(Out.GroundDustRadiusCm, 100.f);
		}
		if (bCrit)
		{
			Out.HitStopMs += 16.f;
			Out.CameraKickCm *= 1.22f;
			Out.SlashRibbonScale *= 1.12f;
		}
		if (bKilled)
		{
			Out.HitStopMs += 24.f;
			Out.CameraKickCm *= 1.30f;
			Out.CameraKickSec = (std::max)(Out.CameraKickSec, 0.22f);
			Out.GroundDustRadiusCm = (std::max)(Out.GroundDustRadiusCm, 118.f);
		}
		Out.HitStopMs = (std::min)(Out.HitStopMs, 140.f);
		Out.CameraKickCm = (std::min)(Out.CameraKickCm, 72.f);
		Out.CameraKickSec = (std::min)(Out.CameraKickSec, 0.28f);
		Out.GroundDustRadiusCm = (std::min)(Out.GroundDustRadiusCm, 185.f);
		return Out;
	}

	inline bool ContainsAsciiInsensitive(std::string_view Haystack, std::string_view Needle)
	{
		if (Needle.empty() || Needle.size() > Haystack.size())
		{
			return false;
		}
		auto Lower = [](char C) -> char
		{
			return (C >= 'A' && C <= 'Z') ? static_cast<char>(C - 'A' + 'a') : C;
		};
		for (size_t i = 0; i + Needle.size() <= Haystack.size(); ++i)
		{
			bool bMatch = true;
			for (size_t j = 0; j < Needle.size(); ++j)
			{
				if (Lower(Haystack[i + j]) != Lower(Needle[j]))
				{
					bMatch = false;
					break;
				}
			}
			if (bMatch)
			{
				return true;
			}
		}
		return false;
	}

	/** Biome-matched ground shockwave dust/snow/sand/ash RGB hex tint for heavy/crit/kill impacts. */
	inline uint32_t EvaluateBiomeShockwaveColor(std::string_view MapOrTheme)
	{
		if (ContainsAsciiInsensitive(MapOrTheme, "mountain") || ContainsAsciiInsensitive(MapOrTheme, "anvil"))
		{
			return 0xDCE8F4u; // Alpine frost snow
		}
		if (ContainsAsciiInsensitive(MapOrTheme, "desert") || ContainsAsciiInsensitive(MapOrTheme, "salt")
			|| ContainsAsciiInsensitive(MapOrTheme, "scorching"))
		{
			return 0xDEC498u; // Sun-bleached salt & ochre sand
		}
		if (ContainsAsciiInsensitive(MapOrTheme, "abyss") || ContainsAsciiInsensitive(MapOrTheme, "rift"))
		{
			return 0xC87A52u; // Cinder & abyssal ash
		}
		if (ContainsAsciiInsensitive(MapOrTheme, "forest") || ContainsAsciiInsensitive(MapOrTheme, "hangwood")
			|| ContainsAsciiInsensitive(MapOrTheme, "twilight") || ContainsAsciiInsensitive(MapOrTheme, "barrow"))
		{
			return 0x787464u; // Damp Hangwood loam & moss
		}
		return 0xB4A898u; // Pale Burning March soot & gravel
	}

	/** Living-camp micro-life edge triggers evaluated deterministically per NPC per frame. */
	struct FLivingCampPulse
	{
		bool bEmitAnvilSparks = false;
		bool bEmitColdBreath = false;
		uint32_t BreathColorRgb = 0xCAD8E6u;
	};

	inline bool IsColdBreathZone(std::string_view MapOrTheme)
	{
		if (ContainsAsciiInsensitive(MapOrTheme, "desert") || ContainsAsciiInsensitive(MapOrTheme, "salt")
			|| ContainsAsciiInsensitive(MapOrTheme, "scorching") || ContainsAsciiInsensitive(MapOrTheme, "abyss")
			|| ContainsAsciiInsensitive(MapOrTheme, "rift") || ContainsAsciiInsensitive(MapOrTheme, "ember_tower")
			|| ContainsAsciiInsensitive(MapOrTheme, "homestead"))
		{
			return false;
		}
		return ContainsAsciiInsensitive(MapOrTheme, "mountain") || ContainsAsciiInsensitive(MapOrTheme, "anvil")
			|| ContainsAsciiInsensitive(MapOrTheme, "forest") || ContainsAsciiInsensitive(MapOrTheme, "hangwood")
			|| ContainsAsciiInsensitive(MapOrTheme, "twilight") || ContainsAsciiInsensitive(MapOrTheme, "barrow")
			|| ContainsAsciiInsensitive(MapOrTheme, "plains") || ContainsAsciiInsensitive(MapOrTheme, "march")
			|| ContainsAsciiInsensitive(MapOrTheme, "pit");
	}

	inline bool IsBlacksmithNpcId(std::string_view NpcId)
	{
		return ContainsAsciiInsensitive(NpcId, "blacksmith")
			|| ContainsAsciiInsensitive(NpcId, "smith")
			|| ContainsAsciiInsensitive(NpcId, "harl");
	}

	inline FLivingCampPulse EvaluateCampMicroLife(
		std::string_view MapOrTheme, bool bBlacksmithNpc, double TimeSec, double PrevTimeSec, int32_t EntitySeed)
	{
		FLivingCampPulse Out;
		if (TimeSec <= PrevTimeSec || PrevTimeSec < 0.0)
		{
			return Out;
		}
		const uint32_t HashA = static_cast<uint32_t>(EntitySeed) * 2654435761u;
		const uint32_t HashB = (static_cast<uint32_t>(EntitySeed) ^ 0x9E3779B9u) * 2246822519u;
		const double AnvilPeriodSec = 3.8;
		const double BreathPeriodSec = 3.2;
		const double OffsetA = static_cast<double>(HashA % 1000u) * (AnvilPeriodSec / 1000.0);
		const double OffsetB = static_cast<double>(HashB % 1000u) * (BreathPeriodSec / 1000.0);

		if (bBlacksmithNpc)
		{
			const int64_t PrevBucket = static_cast<int64_t>(std::floor((PrevTimeSec + OffsetA) / AnvilPeriodSec));
			const int64_t CurBucket = static_cast<int64_t>(std::floor((TimeSec + OffsetA) / AnvilPeriodSec));
			Out.bEmitAnvilSparks = CurBucket > PrevBucket;
		}
		if (IsColdBreathZone(MapOrTheme))
		{
			const int64_t PrevBucket = static_cast<int64_t>(std::floor((PrevTimeSec + OffsetB) / BreathPeriodSec));
			const int64_t CurBucket = static_cast<int64_t>(std::floor((TimeSec + OffsetB) / BreathPeriodSec));
			Out.bEmitColdBreath = CurBucket > PrevBucket;
			Out.BreathColorRgb = (ContainsAsciiInsensitive(MapOrTheme, "mountain") || ContainsAsciiInsensitive(MapOrTheme, "anvil"))
				? 0xDCECF8u : 0xCAD8E6u;
		}
		return Out;
	}

	/** One-shot biome-tinted ground shockwave ring + outward dust/snow/sand spray (for UAbyssVfxSystem::PlayRuntimeRecipe). */
	inline std::string_view BiomeShockwaveRecipeJson()
	{
		return "{\"palette\":\"event\",\"layers\":["
			"{\"sprite\":\"Ring\",\"orient\":\"ground\",\"blend\":\"translucent\",\"at\":\"target\",\"height\":9.0,"
			"\"unit\":\"radius\",\"sizeCm\":0.52,\"grow\":2.35,\"sizePow\":2.2,\"lifeMs\":260,\"alpha\":[0.48,0],"
			"\"fadeIn\":0.05,\"alphaPow\":1.5,\"color\":\"event\"},"
			"{\"sprite\":\"Dust\",\"orient\":\"billboard\",\"blend\":\"translucent\",\"at\":\"target\",\"height\":8.0,"
			"\"count\":5,\"spawnRadiusCm\":22,\"onRing\":true,\"dir\":\"out\",\"speedCmS\":[70,155],"
			"\"gravityCmS2\":-18,\"drag\":2.8,\"lifeMs\":[280,440],\"sizeCm\":[24,38],\"grow\":1.5,\"sizePow\":1.4,"
			"\"alpha\":[0.52,0],\"fadeIn\":0.08,\"alphaPow\":1.4,\"color\":\"event\"}"
			"]}";
	}

	/** One-shot subtle cold-biome breath mist exhaled in front of camp NPCs (for UAbyssVfxSystem::PlayRuntimeRecipe). */
	inline std::string_view ColdBreathRecipeJson()
	{
		return "{\"palette\":\"event\",\"layers\":["
			"{\"sprite\":\"Dust\",\"orient\":\"billboard\",\"blend\":\"translucent\",\"at\":\"origin\",\"height\":0.0,"
			"\"count\":2,\"spawnRadiusCm\":4,\"dir\":\"blow\",\"coneDeg\":32,\"speedCmS\":[16,30],\"upCmS\":[14,24],"
			"\"gravityCmS2\":-10,\"drag\":1.8,\"lifeMs\":[520,780],\"sizeCm\":[13,19],\"grow\":1.55,\"sizePow\":1.2,"
			"\"alpha\":[0.34,0],\"fadeIn\":0.20,\"alphaPow\":1.3,\"color\":\"event\"}"
			"]}";
	}
}
