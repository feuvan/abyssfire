// Pure UE-free presentation rules for Wave 3: Dynamic Breach Fissure Incursions & Armor Tier Forge VFX/SFX.
//
// Covers:
//   * Breach storm atmosphere blend parameters (`InstabilityTier 1..3`, proximity falloff `0..1`): shifts volumetric
//     fog albedo/emissive toward deep crimson-violet storm haze (calibrated so ground visibility stays crisp) + rim
//     light tint + subtle instability pulse.
//   * Breach Fissure prop descriptor (`SM_Prop_BreachFissureRift` with safe `/Game/Abyssfire/Props` lookup + fallback
//     chain) and Candela-calibrated point light (`60..130 cd`, strictly <= 150 cd).
//   * Breach & Armor Tier VFX routing (`breach_open`, `breach_wave`, `breach_seal`, `breach_collapse`,
//     `armor_tier_forge`) -> `/Game/Abyssfire/VFX/Niagara/NS_AF_{BreachFissureIdle,BreachWavePulse,BreachSealBurst,ArmorTierForge}`,
//     Candela intensities (`50..135 cd`), camera impulses, ISM fallback recipes, and the 5 Wave 3 SFX cue specs.
//
// UE-free and header-only (std only; no CoreMinimal, no UE macros), unit-tested in PresentationTests and checked by
// PureMacroShim.cpp.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace AbyssBreachPresentationRules
{
	// =================================================================================================================
	// Constants & calibrated Candela / volumetric visibility bounds
	// =================================================================================================================

	inline constexpr int MinInstabilityTier = 1;
	inline constexpr int MaxInstabilityTier = 3;

	// Prop & VFX point light bounds (ELightUnits::Candelas; strictly <= 150 cd)
	inline constexpr float MinBreachPropLightCd = 60.f;
	inline constexpr float MaxBreachPropLightCd = 130.f;
	inline constexpr float MinBreachVfxLightCd = 50.f;
	inline constexpr float MaxBreachVfxLightCd = 135.f;
	inline constexpr float HardCandelaCeiling = 150.f;

	// Ground visibility ceilings for Breach volumetric fog haze (keeps terrain & hero crisp!)
	inline constexpr float MaxBreachFogDensity = 0.42f;
	inline constexpr float MaxBreachFogOpacity = 0.24f;
	inline constexpr float MaxBreachVolumetricEmissive = 0.012f;
	inline constexpr float MaxBreachScatteringDistribution = 0.58f;
	inline constexpr float MaxBreachExtinctionScale = 1.15f;

	inline constexpr double TwoPiRad = 6.283185307179586;

	inline constexpr float ClampFloat(float Value, float Lo, float Hi)
	{
		return Value < Lo ? Lo : (Value > Hi ? Hi : Value);
	}

	inline constexpr int ClampInt(int Value, int Lo, int Hi)
	{
		return Value < Lo ? Lo : (Value > Hi ? Hi : Value);
	}

	inline constexpr float LerpFloat(float A, float B, float T)
	{
		const float U = ClampFloat(T, 0.f, 1.f);
		return A + (B - A) * U;
	}

	inline constexpr int ClampInstabilityTier(int Tier)
	{
		return ClampInt(Tier, MinInstabilityTier, MaxInstabilityTier);
	}

	inline constexpr float ClampPropCandela(float IntensityCd)
	{
		return ClampFloat(IntensityCd, MinBreachPropLightCd, MaxBreachPropLightCd);
	}

	inline constexpr float ClampVfxCandela(float IntensityCd)
	{
		return ClampFloat(IntensityCd, MinBreachVfxLightCd, MaxBreachVfxLightCd);
	}

	// =================================================================================================================
	// Breach storm atmosphere blend (`InstabilityTier 1..3`, proximity falloff `0..1`)
	// =================================================================================================================

	/**
	 * Smooth proximity weight `0..1` relative to a Breach Fissure center and radius (cm):
	 *   - Full strength (`1.0`) inside the core (`<= 0.55 * RadiusCm`)
	 *   - Smooth cubic falloff from `0.55 * RadiusCm` to `1.65 * RadiusCm`
	 *   - Zero (`0.0`) outside `1.65 * RadiusCm` or when `RadiusCm <= 1.0`.
	 */
	inline float ComputeProximityFalloff(double HeroX, double HeroY, double BreachX, double BreachY, double RadiusCm)
	{
		if (!(RadiusCm > 1.0))
		{
			return 0.f;
		}
		const double Dx = HeroX - BreachX;
		const double Dy = HeroY - BreachY;
		const double Dist = std::sqrt(Dx * Dx + Dy * Dy);
		const double Inner = RadiusCm * 0.55;
		const double Outer = RadiusCm * 1.65;
		if (Dist <= Inner)
		{
			return 1.f;
		}
		if (Dist >= Outer)
		{
			return 0.f;
		}
		const float Linear = static_cast<float>((Outer - Dist) / (Outer - Inner));
		const float U = ClampFloat(Linear, 0.f, 1.f);
		return U * U * (3.f - 2.f * U);
	}

	struct FBreachStormBlend
	{
		bool bActive = false;
		int InstabilityTier = MinInstabilityTier;
		float Proximity = 0.f;
		float BlendWeight = 0.f;

		// Height & volumetric fog storm haze (deep crimson-violet, calibrated for crisp ground readability)
		uint32_t StormFogColorRgb = 0x4A1844u;
		uint32_t VolumetricAlbedoRgb = 0x9A427Cu;
		float VolumetricEmissiveRgb[3] = { 0.f, 0.f, 0.f };
		float FogDensityTarget = 0.28f;
		float FogMaxOpacityTarget = 0.16f;
		float VolumetricScatteringDistribution = 0.38f;
		float VolumetricExtinctionScale = 0.96f;

		// Character rim & directional storm accent
		uint32_t RimLightTintRgb = 0xE6549Cu;
		float RimTintWeight = 0.f;
		float PulseHz = 0.f;
		float PulseAmplitude = 0.f;
	};

	/**
	 * Evaluates non-destructive Breach storm atmosphere blend parameters for `(bActive, InstabilityTier 1..3,
	 * Proximity01 0..1)`. Guarantees fog opacity/density/emissive stay strictly within crisp ground-visibility caps.
	 */
	inline FBreachStormBlend EvaluateBreachStormAtmosphere(bool bActive, int InstabilityTier, float Proximity01)
	{
		FBreachStormBlend Out;
		Out.InstabilityTier = ClampInstabilityTier(InstabilityTier);
		Out.Proximity = ClampFloat(Proximity01, 0.f, 1.f);
		if (!bActive || Out.Proximity <= 0.f)
		{
			Out.bActive = false;
			Out.BlendWeight = 0.f;
			return Out;
		}

		Out.bActive = true;
		const float TierAlpha = static_cast<float>(Out.InstabilityTier - MinInstabilityTier)
			/ static_cast<float>(MaxInstabilityTier - MinInstabilityTier); // 0.0, 0.5, 1.0
		const float TierStrength = LerpFloat(0.55f, 1.00f, TierAlpha);
		Out.BlendWeight = ClampFloat(Out.Proximity * TierStrength, 0.f, 1.f);

		// Deep crimson-violet storm haze (Tier 1: violet dusk, Tier 2: crimson-violet, Tier 3: intense blood-violet)
		switch (Out.InstabilityTier)
		{
		case 1:
			Out.StormFogColorRgb = 0x3E1A4Au;
			Out.VolumetricAlbedoRgb = 0x8A4A96u;
			Out.RimLightTintRgb = 0xC864E6u;
			break;
		case 2:
			Out.StormFogColorRgb = 0x4E1842u;
			Out.VolumetricAlbedoRgb = 0xA24280u;
			Out.RimLightTintRgb = 0xE6549Cu;
			break;
		case 3:
		default:
			Out.StormFogColorRgb = 0x5A1434u;
			Out.VolumetricAlbedoRgb = 0xB63E6Cu;
			Out.RimLightTintRgb = 0xFF4C7Eu;
			break;
		}

		// Calibrated subtle volumetric self-emissive (strictly <= MaxBreachVolumetricEmissive = 0.012f)
		const float RawEmissiveR = LerpFloat(0.0045f, 0.0105f, TierAlpha) * Out.Proximity;
		const float RawEmissiveG = LerpFloat(0.0014f, 0.0024f, TierAlpha) * Out.Proximity;
		const float RawEmissiveB = LerpFloat(0.0068f, 0.0112f, TierAlpha) * Out.Proximity;
		Out.VolumetricEmissiveRgb[0] = ClampFloat(RawEmissiveR, 0.f, MaxBreachVolumetricEmissive);
		Out.VolumetricEmissiveRgb[1] = ClampFloat(RawEmissiveG, 0.f, MaxBreachVolumetricEmissive);
		Out.VolumetricEmissiveRgb[2] = ClampFloat(RawEmissiveB, 0.f, MaxBreachVolumetricEmissive);

		Out.FogDensityTarget = ClampFloat(LerpFloat(0.28f, 0.40f, TierAlpha), 0.f, MaxBreachFogDensity);
		Out.FogMaxOpacityTarget = ClampFloat(LerpFloat(0.16f, 0.23f, TierAlpha), 0.f, MaxBreachFogOpacity);
		Out.VolumetricScatteringDistribution = ClampFloat(LerpFloat(0.38f, 0.54f, TierAlpha), 0.25f, MaxBreachScatteringDistribution);
		Out.VolumetricExtinctionScale = ClampFloat(LerpFloat(0.96f, 1.12f, TierAlpha), 0.5f, MaxBreachExtinctionScale);

		Out.RimTintWeight = ClampFloat(Out.BlendWeight * 0.62f, 0.f, 0.65f);
		Out.PulseHz = LerpFloat(0.42f, 0.82f, TierAlpha);
		Out.PulseAmplitude = LerpFloat(0.05f, 0.13f, TierAlpha) * Out.Proximity;
		return Out;
	}

	/** Evaluates the rim-light pulse multiplier for an active Breach storm at TimeSec. */
	inline float EvaluateBreachPulseScale(const FBreachStormBlend& Blend, double TimeSec)
	{
		if (!Blend.bActive || Blend.PulseHz <= 0.f || Blend.PulseAmplitude <= 0.f)
		{
			return 1.f;
		}
		const double Wave = std::sin(TimeSec * static_cast<double>(Blend.PulseHz) * TwoPiRad);
		return 1.f + static_cast<float>(Wave) * Blend.PulseAmplitude;
	}

	// =================================================================================================================
	// Breach Fissure world prop descriptor (`SM_Prop_BreachFissureRift` + fallback chain + 60..130 cd light)
	// =================================================================================================================

	struct FBreachPropDescriptor
	{
		std::string_view PropId;
		std::string_view AssetName;
		std::string_view PrimaryContentFolder;
		std::string_view FallbackGameIds[3];
		std::string_view EngineFallbackMeshPath;

		float DormantScale = 0.92f;
		float ActiveScale = 1.18f;
		float DormantLightCd = 65.f;
		float ActiveLightCd = 115.f;
		float ActiveTierBoostCd = 7.5f;
		float DormantLightRadiusCm = 420.f;
		float ActiveLightRadiusCm = 680.f;
		float LightHeightCm = 155.f;
		uint32_t DormantLightRgb = 0x8A38C8u;
		uint32_t ActiveLightRgb = 0xE62E78u;
	};

	inline constexpr FBreachPropDescriptor BreachFissurePropDescriptor = {
		"breach_fissure_rift",
		"SM_Prop_BreachFissureRift",
		"/Game/Abyssfire/Props",
		{ "breach_fissure", "exit_portal", "camp_hearth" },
		"/Engine/BasicShapes/Cone.Cone",
		0.92f,
		1.18f,
		65.f,
		115.f,
		7.5f,
		420.f,
		680.f,
		155.f,
		0x8A38C8u,
		0xE62E78u
	};

	/** Evaluates the calibrated Candela intensity (`60..130 cd`, strictly <= 150 cd) for a Breach Fissure prop light. */
	inline constexpr float EvaluateBreachPropLightCd(bool bActive, int InstabilityTier = MinInstabilityTier)
	{
		if (!bActive)
		{
			return ClampPropCandela(BreachFissurePropDescriptor.DormantLightCd);
		}
		const int ClampedTier = ClampInstabilityTier(InstabilityTier);
		const float RawCd = BreachFissurePropDescriptor.ActiveLightCd
			+ static_cast<float>(ClampedTier - MinInstabilityTier) * BreachFissurePropDescriptor.ActiveTierBoostCd;
		return ClampPropCandela(RawCd);
	}

	// =================================================================================================================
	// Wave 3 SFX cue registry (exact 5 cues matching w3-assets audio_manifest.json)
	// =================================================================================================================

	inline constexpr size_t Wave3SfxCueCount = 5;

	struct FWave3SfxCueSpec
	{
		std::string_view CueId;
		std::string_view DefaultAssetName;
		bool bSpatial3d = false;
		bool bUiBus = false;
		int ConcurrencyMax = 2;
		float MinRetriggerSec = 0.15f;
		float Gain = 1.0f;
	};

	inline constexpr std::array<FWave3SfxCueSpec, Wave3SfxCueCount> Wave3SfxCues = {{
		{ "sfx_breach_open",      "SW_SFX_BreachOpen",      true,  false, 2, 0.25f, 1.0f },
		{ "sfx_breach_wave",      "SW_SFX_BreachWave",      true,  false, 2, 0.20f, 1.0f },
		{ "sfx_breach_seal",      "SW_SFX_BreachSeal",      true,  false, 2, 0.30f, 1.0f },
		{ "sfx_breach_collapse",  "SW_SFX_BreachCollapse",  true,  false, 2, 0.30f, 1.0f },
		{ "sfx_armor_tier_equip", "SW_SFX_ArmorTierEquip",  false, true,  2, 0.15f, 1.0f },
	}};

	inline const FWave3SfxCueSpec* FindWave3SfxCue(std::string_view CueId)
	{
		for (const FWave3SfxCueSpec& Entry : Wave3SfxCues)
		{
			if (Entry.CueId == CueId)
			{
				return &Entry;
			}
		}
		return nullptr;
	}

	// =================================================================================================================
	// Breach & Armor Tier VFX routing (`50..135 cd`, Niagara paths, camera impulses, SFX cues, ISM fallback)
	// =================================================================================================================

	struct FBreachVfxSpec
	{
		std::string_view Kind;
		std::string_view NiagaraAssetName;
		std::string_view NiagaraAssetPath;

		// Candela-calibrated dynamic light (50..135 cd, strictly <= 150 cd)
		float LightIntensityCd = 95.f;
		float LightRadiusCm = 620.f;
		float LightAttackSec = 0.03f;
		float LightHoldSec = 0.14f;
		float LightDecaySec = 0.45f;
		float ColorLinearRgb[3] = { 0.86f, 0.18f, 0.54f };

		// Camera impulse kick & shake
		float CameraKickCm = 24.f;
		float CameraKickDurationSec = 0.15f;
		float CameraShakeDurationMs = 160.f;
		float CameraShakeIntensity = 0.0085f;

		// Audio cue & graceful ISM/particle fallback recipes when Niagara is uncooked
		std::string_view SfxCueId;
		std::string_view FallbackRecipes[2];
		float DefaultRadiusCm = 450.f;
		float BaseScale = 1.15f;
	};

	inline constexpr size_t BreachVfxSpecCount = 5;

	inline constexpr std::array<FBreachVfxSpec, BreachVfxSpecCount> BreachVfxSpecs = {{
		{
			"breach_open",
			"NS_AF_BreachFissureIdle",
			"/Game/Abyssfire/VFX/Niagara/NS_AF_BreachFissureIdle",
			110.f, 680.f, 0.04f, 0.18f, 0.58f,
			{ 0.86f, 0.18f, 0.54f },
			28.f, 0.16f, 180.f, 0.0095f,
			"sfx_breach_open",
			{ "exit.portal", "skill.arcane" },
			450.f, 1.20f
		},
		{
			"breach_wave",
			"NS_AF_BreachWavePulse",
			"/Game/Abyssfire/VFX/Niagara/NS_AF_BreachWavePulse",
			95.f, 620.f, 0.03f, 0.12f, 0.42f,
			{ 0.68f, 0.22f, 0.96f },
			22.f, 0.14f, 150.f, 0.0080f,
			"sfx_breach_wave",
			{ "skill.arcane", "hit.impact.heavy" },
			520.f, 1.15f
		},
		{
			"breach_seal",
			"NS_AF_BreachSealBurst",
			"/Game/Abyssfire/VFX/Niagara/NS_AF_BreachSealBurst",
			135.f, 780.f, 0.03f, 0.20f, 0.62f,
			{ 1.00f, 0.72f, 0.24f },
			38.f, 0.18f, 220.f, 0.0115f,
			"sfx_breach_seal",
			{ "hero.levelup", "reward.quest" },
			500.f, 1.30f
		},
		{
			"breach_collapse",
			"NS_AF_BreachWavePulse",
			"/Game/Abyssfire/VFX/Niagara/NS_AF_BreachWavePulse",
			78.f, 560.f, 0.03f, 0.10f, 0.48f,
			{ 0.78f, 0.14f, 0.28f },
			20.f, 0.14f, 160.f, 0.0075f,
			"sfx_breach_collapse",
			{ "hit.impact.heavy", "exit.portal" },
			460.f, 1.05f
		},
		{
			"armor_tier_forge",
			"NS_AF_ArmorTierForge",
			"/Game/Abyssfire/VFX/Niagara/NS_AF_ArmorTierForge",
			120.f, 580.f, 0.03f, 0.16f, 0.46f,
			{ 1.00f, 0.76f, 0.20f },
			18.f, 0.13f, 140.f, 0.0065f,
			"sfx_armor_tier_equip",
			{ "hero.levelup", "hero.resonance" },
			240.f, 1.15f
		},
	}};

	/** Looks up one of the 5 Wave 3 Breach/Armor VFX specs by kind ID; nullptr if unknown. */
	inline const FBreachVfxSpec* FindBreachVfxSpec(std::string_view Kind)
	{
		for (const FBreachVfxSpec& Spec : BreachVfxSpecs)
		{
			if (Spec.Kind == Kind)
			{
				return &Spec;
			}
		}
		return nullptr;
	}

	/** Computes a safe Niagara burst scale from runtime RadiusCm relative to the spec's default radius. */
	inline float ComputeBreachBurstScale(const FBreachVfxSpec& Spec, float RadiusCm)
	{
		if (!(RadiusCm > 1.f) || !(Spec.DefaultRadiusCm > 1.f))
		{
			return Spec.BaseScale;
		}
		const float Ratio = RadiusCm / Spec.DefaultRadiusCm;
		const float ClampedRatio = ClampFloat(Ratio, 0.65f, 2.25f);
		return Spec.BaseScale * ClampedRatio;
	}
}
