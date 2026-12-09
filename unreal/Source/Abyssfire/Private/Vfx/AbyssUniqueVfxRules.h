// Pure UE-free presentation rules for Wave 2 Boss Unique active proc VFX, Labyrinth Rift Portal VFX,
// Patron-tinted Boon Acquire VFX, Candela-calibrated dynamic lighting (45..135 cd), camera impulse kick,
// and Wave 2 SFX cue routing.
//
// UE-free and header-only (std only; no CoreMinimal, no UE macros), unit-tested in PresentationTests and checked by
// PureMacroShim.cpp.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace AbyssUniqueVfxRules
{
	// =================================================================================================================
	// Candela calibration bounds (ELightUnits::Candelas; strictly 45..135 cd, NEVER thousands!)
	// =================================================================================================================

	inline constexpr float MinLightIntensityCd = 45.f;
	inline constexpr float MinChapter2LightIntensityCd = 55.f;
	inline constexpr float MaxLightIntensityCd = 135.f;
	inline constexpr float HardCandelaCeiling = 150.f;

	inline constexpr float ClampCandela(float IntensityCd)
	{
		return IntensityCd < MinLightIntensityCd
			? MinLightIntensityCd
			: (IntensityCd > MaxLightIntensityCd ? MaxLightIntensityCd : IntensityCd);
	}

	inline constexpr float ClampChapter2Candela(float IntensityCd)
	{
		return IntensityCd < MinChapter2LightIntensityCd
			? MinChapter2LightIntensityCd
			: (IntensityCd > MaxLightIntensityCd ? MaxLightIntensityCd : IntensityCd);
	}

	// =================================================================================================================
	// Wave 2 SFX cue registry (exact 8 cues matching w2-assets audio_manifest.json)
	// =================================================================================================================

	inline constexpr size_t Wave2SfxCueCount = 8;

	struct FWave2SfxCueSpec
	{
		std::string_view CueId;
		std::string_view DefaultAssetName;
		bool bSpatial3d = false;
		bool bUiBus = false;
		int ConcurrencyMax = 2;
		float MinRetriggerSec = 0.08f;
		float Gain = 1.0f;
	};

	inline constexpr std::array<FWave2SfxCueSpec, Wave2SfxCueCount> Wave2SfxCues = {{
		{ "sfx_unique_emberbrand",   "SW_SFX_UniqueEmberbrand",   true,  false, 3, 0.08f, 1.0f },
		{ "sfx_unique_bell_toll",    "SW_SFX_UniqueBellToll",     true,  false, 3, 0.10f, 1.0f },
		{ "sfx_unique_grave_cleave", "SW_SFX_UniqueGraveCleave",  true,  false, 3, 0.08f, 1.0f },
		{ "sfx_boon_pick",           "SW_SFX_BoonPick",           false, true,  2, 0.10f, 1.0f },
		{ "sfx_labyrinth_rift_enter","SW_SFX_LabyrinthRiftEnter", false, false, 2, 0.25f, 1.0f },
		{ "sfx_cursed_floor_gong",   "SW_SFX_CursedFloorGong",    false, false, 2, 0.30f, 1.0f },
		{ "sfx_tower_upgrade",       "SW_SFX_TowerUpgrade",       false, true,  2, 0.12f, 1.0f },
		{ "sfx_tower_blessing",      "SW_SFX_TowerBlessing",      false, true,  2, 0.15f, 1.0f },
	}};

	inline const FWave2SfxCueSpec* FindWave2SfxCue(std::string_view CueId)
	{
		for (const FWave2SfxCueSpec& Entry : Wave2SfxCues)
		{
			if (Entry.CueId == CueId)
			{
				return &Entry;
			}
		}
		return nullptr;
	}

	// =================================================================================================================
	// Wave 4 SFX cue registry (exact 6 Chapter 2 cues matching w4-assets audio_manifest.json)
	// =================================================================================================================

	inline constexpr size_t Wave4SfxCueCount = 6;

	using FWave4SfxCueSpec = FWave2SfxCueSpec;

	inline constexpr std::array<FWave4SfxCueSpec, Wave4SfxCueCount> Wave4SfxCues = {{
		{ "sfx_volgan_chain_snap",   "SW_SFX_VolganChainSnap",   true,  false, 2, 0.20f, 1.0f },
		{ "sfx_volgan_howl",         "SW_SFX_VolganHowl",        true,  false, 2, 0.30f, 1.0f },
		{ "sfx_volgan_eclipse",      "SW_SFX_VolganEclipse",     true,  false, 2, 0.35f, 1.0f },
		{ "sfx_hanged_drop",         "SW_SFX_HangedDrop",        true,  false, 3, 0.12f, 1.0f },
		{ "sfx_unique_eclipse_howl", "SW_SFX_UniqueEclipseHowl", true,  false, 3, 0.10f, 1.0f },
		{ "sfx_unique_cantor_choir", "SW_SFX_UniqueCantorChoir", true,  false, 3, 0.10f, 1.0f },
	}};

	inline const FWave4SfxCueSpec* FindWave4SfxCue(std::string_view CueId)
	{
		for (const FWave4SfxCueSpec& Entry : Wave4SfxCues)
		{
			if (Entry.CueId == CueId)
			{
				return &Entry;
			}
		}
		return nullptr;
	}

	// =================================================================================================================
	// Unique Proc, Rift Portal, and Boon Acquire VFX descriptors
	// =================================================================================================================

	struct FUniqueVfxSpec
	{
		std::string_view Id;
		std::string_view NiagaraAssetName;
		std::string_view NiagaraAssetPath;

		// Candela-calibrated dynamic spell light (45..135 cd)
		float LightIntensityCd = 90.f;
		float LightRadiusCm = 540.f;
		float LightAttackSec = 0.025f;
		float LightHoldSec = 0.09f;
		float LightDecaySec = 0.34f;
		float LightDurationSec = 0.455f;
		float ColorLinearRgb[3] = { 1.0f, 0.65f, 0.20f };

		// Camera impulse kick & shake
		float CameraKickCm = 24.f;
		float CameraKickDurationSec = 0.14f;
		float CameraShakeDurationMs = 150.f;
		float CameraShakeIntensity = 0.008f;

		// Audio cue & graceful ISM/particle fallback recipes when Niagara is uncooked
		std::string_view SfxCueId;
		std::string_view FallbackRecipes[2];
		float DefaultRadiusCm = 260.f;
		float BaseScale = 1.0f;
	};

	inline constexpr size_t UniqueProcCount = 6;

	inline constexpr std::array<FUniqueVfxSpec, UniqueProcCount> UniqueProcSpecs = {{
		{
			"emberbrand_wave",
			"NS_AF_Unique_EmberbrandWave",
			"/Game/Abyssfire/VFX/Niagara/NS_AF_Unique_EmberbrandWave",
			115.f, 640.f, 0.02f, 0.10f, 0.36f, 0.48f,
			{ 1.00f, 0.38f, 0.06f },
			34.f, 0.16f, 165.f, 0.0095f,
			"sfx_unique_emberbrand",
			{ "skill.fire", "hit.impact.heavy" },
			320.f, 1.10f
		},
		{
			"oath_counter",
			"NS_AF_Unique_OathNova",
			"/Game/Abyssfire/VFX/Niagara/NS_AF_Unique_OathNova",
			105.f, 580.f, 0.02f, 0.08f, 0.32f, 0.42f,
			{ 1.00f, 0.58f, 0.14f },
			30.f, 0.14f, 145.f, 0.0085f,
			"sfx_unique_emberbrand",
			{ "skill.fire", "hit.impact.crit" },
			280.f, 1.05f
		},
		{
			"bell_toll_echo",
			"NS_AF_Unique_BellToll",
			"/Game/Abyssfire/VFX/Niagara/NS_AF_Unique_BellToll",
			110.f, 620.f, 0.03f, 0.11f, 0.38f, 0.52f,
			{ 0.58f, 0.22f, 0.96f },
			28.f, 0.16f, 175.f, 0.0090f,
			"sfx_unique_bell_toll",
			{ "skill.arcane", "hit.impact.heavy" },
			350.f, 1.15f
		},
		{
			"grave_cleave",
			"NS_AF_Unique_GraveEruption",
			"/Game/Abyssfire/VFX/Niagara/NS_AF_Unique_GraveEruption",
			120.f, 600.f, 0.02f, 0.10f, 0.34f, 0.46f,
			{ 0.92f, 0.28f, 0.14f },
			40.f, 0.18f, 185.f, 0.0110f,
			"sfx_unique_grave_cleave",
			{ "hit.impact.kill", "hit.impact.heavy" },
			300.f, 1.15f
		},
		{
			"abyss_volley",
			"NS_AF_Unique_AbyssVolley",
			"/Game/Abyssfire/VFX/Niagara/NS_AF_Unique_AbyssVolley",
			88.f, 520.f, 0.02f, 0.07f, 0.29f, 0.38f,
			{ 0.44f, 0.30f, 1.00f },
			22.f, 0.12f, 125.f, 0.0065f,
			"sfx_unique_bell_toll",
			{ "proj.default.launch", "hit.impact.crit" },
			260.f, 1.00f
		},
		{
			"ash_phoenix_pulse",
			"NS_AF_Unique_AshPhoenix",
			"/Game/Abyssfire/VFX/Niagara/NS_AF_Unique_AshPhoenix",
			135.f, 760.f, 0.03f, 0.16f, 0.49f, 0.68f,
			{ 1.00f, 0.74f, 0.18f },
			44.f, 0.20f, 220.f, 0.0125f,
			"sfx_tower_blessing",
			{ "hero.resonance", "hero.levelup" },
			380.f, 1.30f
		},
	}};

	inline constexpr FUniqueVfxSpec LabyrinthRiftPortalSpec = {
		"labyrinth_rift_portal",
		"NS_AF_LabyrinthRiftPortal",
		"/Game/Abyssfire/VFX/Niagara/NS_AF_LabyrinthRiftPortal",
		96.f, 620.f, 0.04f, 0.16f, 0.55f, 0.75f,
		{ 0.56f, 0.20f, 0.94f },
		24.f, 0.16f, 160.f, 0.0080f,
		"sfx_labyrinth_rift_enter",
		{ "exit.portal", "hero.resonance" },
		300.f, 1.20f
	};

	inline constexpr size_t PatronCount = 3;

	inline constexpr std::array<FUniqueVfxSpec, PatronCount> BoonAcquireSpecs = {{
		{
			"ember",
			"NS_AF_BoonAcquire",
			"/Game/Abyssfire/VFX/Niagara/NS_AF_BoonAcquire",
			105.f, 580.f, 0.03f, 0.12f, 0.40f, 0.55f,
			{ 1.00f, 0.52f, 0.12f },
			18.f, 0.14f, 130.f, 0.0060f,
			"sfx_boon_pick",
			{ "hero.levelup", "reward.quest" },
			240.f, 1.10f
		},
		{
			"frost",
			"NS_AF_BoonAcquire",
			"/Game/Abyssfire/VFX/Niagara/NS_AF_BoonAcquire",
			95.f, 560.f, 0.03f, 0.12f, 0.40f, 0.55f,
			{ 0.28f, 0.78f, 1.00f },
			16.f, 0.14f, 125.f, 0.0055f,
			"sfx_boon_pick",
			{ "hero.levelup", "skill.ice" },
			240.f, 1.10f
		},
		{
			"breach",
			"NS_AF_BoonAcquire",
			"/Game/Abyssfire/VFX/Niagara/NS_AF_BoonAcquire",
			108.f, 600.f, 0.03f, 0.13f, 0.42f, 0.58f,
			{ 0.66f, 0.24f, 0.98f },
			20.f, 0.15f, 135.f, 0.0065f,
			"sfx_boon_pick",
			{ "hero.levelup", "skill.arcane" },
			240.f, 1.15f
		},
	}};

	// =================================================================================================================
	// Wave 4 Chapter 2 Unique Procs & Volgan Eclipse VFX descriptors (`55..135 cd <= 150 cd`)
	// =================================================================================================================

	inline constexpr size_t Chapter2VfxCount = 4;

	inline constexpr std::array<FUniqueVfxSpec, Chapter2VfxCount> Chapter2VfxSpecs = {{
		{
			"eclipse_howl",
			"NS_AF_Unique_EclipseHowl",
			"/Game/Abyssfire/VFX/Niagara/NS_AF_Unique_EclipseHowl",
			125.f, 660.f, 0.025f, 0.12f, 0.395f, 0.54f,
			{ 0.56f, 0.34f, 0.98f },
			36.f, 0.17f, 180.f, 0.0105f,
			"sfx_unique_eclipse_howl",
			{ "skill.arcane", "hit.impact.heavy" },
			340.f, 1.15f
		},
		{
			"cantor_choir_ring",
			"NS_AF_Unique_CantorChoir",
			"/Game/Abyssfire/VFX/Niagara/NS_AF_Unique_CantorChoir",
			110.f, 600.f, 0.03f, 0.11f, 0.38f, 0.52f,
			{ 0.64f, 0.54f, 1.00f },
			28.f, 0.15f, 160.f, 0.0085f,
			"sfx_unique_cantor_choir",
			{ "skill.arcane", "skill.ice" },
			320.f, 1.12f
		},
		{
			"volgan_eclipse",
			"NS_AF_EclipseMoonRing",
			"/Game/Abyssfire/VFX/Niagara/NS_AF_EclipseMoonRing",
			130.f, 780.f, 0.04f, 0.18f, 0.56f, 0.78f,
			{ 0.48f, 0.24f, 0.94f },
			40.f, 0.19f, 210.f, 0.0115f,
			"sfx_volgan_eclipse",
			{ "exit.portal", "skill.arcane" },
			600.f, 1.25f
		},
		{
			"moonbite_pool",
			"NS_AF_MoonbitePool",
			"/Game/Abyssfire/VFX/Niagara/NS_AF_MoonbitePool",
			72.f, 460.f, 0.03f, 0.12f, 0.42f, 0.57f,
			{ 0.42f, 0.86f, 0.76f },
			18.f, 0.12f, 120.f, 0.0060f,
			"sfx_volgan_howl",
			{ "ground.default", "skill.arcane" },
			240.f, 1.05f
		},
	}};

	/** Looks up one of the 4 Wave 4 Chapter 2 VFX specs (`eclipse_howl`, `cantor_choir_ring`, `volgan_eclipse`, `moonbite_pool`). */
	inline const FUniqueVfxSpec* FindChapter2VfxSpec(std::string_view Id)
	{
		for (const FUniqueVfxSpec& Spec : Chapter2VfxSpecs)
		{
			if (Spec.Id == Id)
			{
				return &Spec;
			}
		}
		return nullptr;
	}

	/** Looks up any Bespoke Boss Unique proc spec (Wave 2's 6 uniques + Wave 4's Chapter 2 specs); nullptr if unknown. */
	inline const FUniqueVfxSpec* FindUniqueProcSpec(std::string_view ProcId)
	{
		for (const FUniqueVfxSpec& Spec : UniqueProcSpecs)
		{
			if (Spec.Id == ProcId)
			{
				return &Spec;
			}
		}
		return FindChapter2VfxSpec(ProcId);
	}

	/** Looks up a Boon Acquire spec by Patron ID (`ember`, `frost`, `breach`); returns Ember default if unknown. */
	inline const FUniqueVfxSpec& ResolveBoonAcquireSpec(std::string_view PatronId)
	{
		for (const FUniqueVfxSpec& Spec : BoonAcquireSpecs)
		{
			if (Spec.Id == PatronId)
			{
				return Spec;
			}
		}
		return BoonAcquireSpecs[0];
	}

	/** Looks up any Wave 2 VFX spec (6 uniques, `labyrinth_rift_portal`, or `boon_acquire` / patron ID). */
	inline const FUniqueVfxSpec* FindAnyWave2VfxSpec(std::string_view Id)
	{
		if (const FUniqueVfxSpec* Proc = FindUniqueProcSpec(Id))
		{
			return Proc;
		}
		if (Id == LabyrinthRiftPortalSpec.Id)
		{
			return &LabyrinthRiftPortalSpec;
		}
		if (Id == "boon_acquire")
		{
			return &BoonAcquireSpecs[0];
		}
		for (const FUniqueVfxSpec& Boon : BoonAcquireSpecs)
		{
			if (Boon.Id == Id)
			{
				return &Boon;
			}
		}
		return nullptr;
	}

	/** Computes a safe Niagara burst scale from runtime RadiusCm relative to the spec's default radius. */
	inline float ComputeScaledBurstMultiplier(const FUniqueVfxSpec& Spec, float RadiusCm)
	{
		if (!(RadiusCm > 1.f) || !(Spec.DefaultRadiusCm > 1.f))
		{
			return Spec.BaseScale;
		}
		const float Ratio = RadiusCm / Spec.DefaultRadiusCm;
		const float ClampedRatio = Ratio < 0.65f ? 0.65f : (Ratio > 2.25f ? 2.25f : Ratio);
		return Spec.BaseScale * ClampedRatio;
	}
}
