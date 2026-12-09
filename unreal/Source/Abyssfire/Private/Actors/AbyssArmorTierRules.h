// Pure UE-free presentation rules for Wave 3 Hero Visual Armor Tier Progression (Tier 1..3).
//
// Covers:
//   * Mapping `(ClassId, ArmorTier 1..3)` to primary SkeletalMesh asset names (`SK_Hero_Warrior`, `SK_Hero_Warrior_T2`,
//     `SK_Hero_Warrior_T3`, `SK_Hero_Mage{,_T2,_T3}`, `SK_Hero_Rogue{,_T2,_T3}`) sharing `SKEL_Human`, with safe
//     fallback to the base Tier 1 mesh if optional T2/T3 assets are absent.
//   * Per-tier equip flash lighting and color specs (`T2 = Molten Amber 75 cd`, `T3 = Sovereign Gold-Ember 120 cd`,
//     strictly clamped <= 140 cd).
//
// UE-free and header-only (std only; no CoreMinimal, no UE macros), unit-tested in PresentationTests and checked by
// PureMacroShim.cpp.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace AbyssArmorTierRules
{
	// =================================================================================================================
	// Constants & calibrated Candela bounds (strictly <= 140 cd)
	// =================================================================================================================

	inline constexpr int MinArmorTier = 1;
	inline constexpr int MaxArmorTier = 3;
	inline constexpr float HardArmorLightCandelaCeiling = 140.f;
	inline constexpr std::string_view SharedHeroSkeletonName = "SKEL_Human";
	inline constexpr std::string_view HeroCharactersFolder = "Characters";
	inline constexpr std::string_view ArmorEquipSfxCueId = "sfx_armor_tier_equip";

	inline constexpr int ClampArmorTier(int Tier)
	{
		return Tier < MinArmorTier ? MinArmorTier : (Tier > MaxArmorTier ? MaxArmorTier : Tier);
	}

	inline constexpr float ClampArmorLightCandela(float IntensityCd)
	{
		return IntensityCd < 0.f
			? 0.f
			: (IntensityCd > HardArmorLightCandelaCeiling ? HardArmorLightCandelaCeiling : IntensityCd);
	}

	// =================================================================================================================
	// Class ID normalization & (ClassId, ArmorTier 1..3) -> SkeletalMesh asset routing
	// =================================================================================================================

	inline constexpr char AsciiLower(char C)
	{
		return (C >= 'A' && C <= 'Z') ? static_cast<char>(C - 'A' + 'a') : C;
	}

	inline constexpr bool EqualsIgnoreCase(std::string_view A, std::string_view B)
	{
		if (A.size() != B.size())
		{
			return false;
		}
		for (size_t I = 0; I < A.size(); ++I)
		{
			if (AsciiLower(A[I]) != AsciiLower(B[I]))
			{
				return false;
			}
		}
		return true;
	}

	inline constexpr bool StartsWithIgnoreCase(std::string_view Text, std::string_view Prefix)
	{
		if (Text.size() < Prefix.size())
		{
			return false;
		}
		return EqualsIgnoreCase(Text.substr(0, Prefix.size()), Prefix);
	}

	/**
	 * Normalizes raw hero class / def / art identifiers (`"warrior"`, `"Warrior"`, `"player_warrior"`,
	 * `"SK_Hero_Warrior"`, `"SK_Hero_Warrior_T2"`, etc.) to canonical lowercase class id (`"warrior"`, `"mage"`,
	 * `"rogue"`), or empty view if unrecognized.
	 */
	inline constexpr std::string_view NormalizeHeroClassId(std::string_view RawId)
	{
		if (RawId.empty())
		{
			return {};
		}
		if (StartsWithIgnoreCase(RawId, "player_"))
		{
			RawId = RawId.substr(7);
		}
		else if (StartsWithIgnoreCase(RawId, "sk_hero_"))
		{
			RawId = RawId.substr(8);
		}
		else if (StartsWithIgnoreCase(RawId, "hero_"))
		{
			RawId = RawId.substr(5);
		}

		// Strip optional `_T2` / `_T3` / `_T1` tier suffix if passed an already-tiered asset name.
		if (RawId.size() > 3 && RawId[RawId.size() - 3] == '_' && AsciiLower(RawId[RawId.size() - 2]) == 't'
			&& (RawId[RawId.size() - 1] >= '1' && RawId[RawId.size() - 1] <= '3'))
		{
			RawId = RawId.substr(0, RawId.size() - 3);
		}

		if (EqualsIgnoreCase(RawId, "warrior"))
		{
			return "warrior";
		}
		if (EqualsIgnoreCase(RawId, "mage"))
		{
			return "mage";
		}
		if (EqualsIgnoreCase(RawId, "rogue"))
		{
			return "rogue";
		}
		return {};
	}

	struct FHeroArmorClassRow
	{
		std::string_view ClassId;
		std::string_view TierMeshes[3];
	};

	inline constexpr size_t HeroClassCount = 3;

	inline constexpr std::array<FHeroArmorClassRow, HeroClassCount> HeroArmorClassTable = {{
		{ "warrior", { "SK_Hero_Warrior", "SK_Hero_Warrior_T2", "SK_Hero_Warrior_T3" } },
		{ "mage",    { "SK_Hero_Mage",    "SK_Hero_Mage_T2",    "SK_Hero_Mage_T3" } },
		{ "rogue",   { "SK_Hero_Rogue",   "SK_Hero_Rogue_T2",   "SK_Hero_Rogue_T3" } },
	}};

	struct FArmorTierMeshSpec
	{
		std::string_view ClassId;
		int Tier = MinArmorTier;
		std::string_view PrimaryAssetName;
		std::string_view FallbackAssetName;
		std::string_view ContentFolder = HeroCharactersFolder;
		std::string_view SkeletonName = SharedHeroSkeletonName;
	};

	/**
	 * Resolves `(ClassId, ArmorTier 1..3)` to primary + base Tier 1 fallback SkeletalMesh asset names.
	 * Returns false only if ClassId does not map to a known hero class.
	 */
	inline bool ResolveArmorTierMesh(std::string_view ClassId, int ArmorTier, FArmorTierMeshSpec& OutSpec)
	{
		const std::string_view Canonical = NormalizeHeroClassId(ClassId);
		if (Canonical.empty())
		{
			OutSpec = FArmorTierMeshSpec{};
			return false;
		}
		const int ClampedTier = ClampArmorTier(ArmorTier);
		for (const FHeroArmorClassRow& Row : HeroArmorClassTable)
		{
			if (Row.ClassId == Canonical)
			{
				OutSpec.ClassId = Row.ClassId;
				OutSpec.Tier = ClampedTier;
				OutSpec.PrimaryAssetName = Row.TierMeshes[static_cast<size_t>(ClampedTier - 1)];
				OutSpec.FallbackAssetName = Row.TierMeshes[0];
				OutSpec.ContentFolder = HeroCharactersFolder;
				OutSpec.SkeletonName = SharedHeroSkeletonName;
				return true;
			}
		}
		OutSpec = FArmorTierMeshSpec{};
		return false;
	}

	/** Picks PrimaryAssetName when present, otherwise safely falls back to the base Tier 1 mesh name. */
	inline constexpr std::string_view ResolveEffectiveMeshAsset(const FArmorTierMeshSpec& Spec, bool bPrimaryAssetAvailable)
	{
		return (bPrimaryAssetAvailable && !Spec.PrimaryAssetName.empty())
			? Spec.PrimaryAssetName
			: Spec.FallbackAssetName;
	}

	// =================================================================================================================
	// Per-tier equip flash light & color calibration (`T2 = Molten Amber 75 cd`, `T3 = Sovereign Gold-Ember 120 cd`)
	// =================================================================================================================

	struct FArmorTierFlashSpec
	{
		int Tier = MinArmorTier;
		std::string_view PaletteName;
		uint32_t FlashColorRgb = 0xFFFFFFu;
		float FlashColorLinearRgb[3] = { 1.0f, 1.0f, 1.0f };
		float LightIntensityCd = 0.f;
		float LightRadiusCm = 0.f;
		float LightAttackSec = 0.03f;
		float LightHoldSec = 0.12f;
		float LightDecaySec = 0.36f;
		float BodyFlashDurationSec = 0.12f;
		float NiagaraScale = 0.f;
		float CameraShakeDurationMs = 0.f;
		float CameraShakeIntensity = 0.f;
		bool bTriggerForgeFx = false;
		std::string_view SfxCueId = ArmorEquipSfxCueId;
	};

	inline constexpr std::array<FArmorTierFlashSpec, 3> ArmorTierFlashTable = {{
		{
			1,
			"Base Steel",
			0xE2DCD2u,
			{ 0.78f, 0.73f, 0.66f },
			0.f,
			0.f,
			0.02f, 0.05f, 0.18f,
			0.12f,
			0.f,
			0.f, 0.f,
			false,
			ArmorEquipSfxCueId
		},
		{
			2,
			"Molten Amber",
			0xFFA228u,
			{ 1.00f, 0.52f, 0.08f },
			75.f,
			480.f,
			0.03f, 0.12f, 0.38f,
			0.22f,
			1.00f,
			115.f, 0.0045f,
			true,
			ArmorEquipSfxCueId
		},
		{
			3,
			"Sovereign Gold-Ember",
			0xFFD452u,
			{ 1.00f, 0.76f, 0.20f },
			120.f,
			600.f,
			0.03f, 0.16f, 0.48f,
			0.30f,
			1.25f,
			155.f, 0.0070f,
			true,
			ArmorEquipSfxCueId
		},
	}};

	/** Returns the calibrated equip flash light/color spec for ArmorTier (clamped 1..3, strictly <= 140 cd). */
	inline const FArmorTierFlashSpec& ResolveArmorTierFlash(int ArmorTier)
	{
		const int Clamped = ClampArmorTier(ArmorTier);
		return ArmorTierFlashTable[static_cast<size_t>(Clamped - 1)];
	}
}
