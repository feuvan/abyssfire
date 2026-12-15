// Pure UE-free presentation rules for Chapter 1 (The Red Field / Knellwatch / Pit of the Faithful) Next-Gen
// Atmosphere parity, warm hearth sanctuary contrast, and ambient-adaptive hero selection rim.
//
// Covers:
//   * Mood / lighting / volumetric-fog / SkyLight / SkyAtmosphere profiles for `march` (cold ash-slate battleground
//     dusk with crisp ground micro-contrast), `breach_rim` (oppressive breach-violet uplight haze), `march_dawn`
//     (pale golden-amber sunrise after `rf_chapter_dawn`), `pit` (subterranean crypt mist), and `pit_cleansed`
//     (warm Heartflame niche glow) — ending Chapter 1's fallback into the flat unlit `Default` branch.
//   * Warm hearth & Burn Pit sanctuary beacon descriptors (ELightUnits::Candelas, strictly <= 145 cd, dual-sine
//     organic hearth flicker `EvaluateHearthFlicker`) fulfilling Tone Pillar 5 ("Warmth is rare and earned").
//   * Ambient-adaptive hero selection rim (`EvaluateHeroRim`): softens the hero's outline in calm exploration /
//     camps so the hero sits grounded inside the 3D scene instead of looking like a white cutout sticker, while
//     sharpening instantly during combat or foreground occlusion.
//
// UE-free and header-only (std only; no CoreMinimal, no UE macros), unit-tested in PresentationTests and checked by
// PureMacroShim.cpp.
#pragma once

#include <cmath>
#include <cstdint>
#include <string_view>

namespace AbyssChapter1PresentationRules
{
	inline constexpr double TwoPiRad = 6.28318530717958647692;

	// Calibrated Candela ceilings (ELightUnits::Candelas, strictly <= 145 cd)
	inline constexpr float BurnPitBeaconCd = 52.f;
	inline constexpr float KnellwatchHearthCd = 105.f;
	inline constexpr float CrowmarketHearthCd = 78.f;
	inline constexpr float HardCandelaCeiling = 145.f;

	// Crisp ground-visibility ceilings for Chapter 1 fog & volumetric mist
	inline constexpr float MaxChapter1FogDensity = 0.40f;
	inline constexpr float MaxChapter1FogOpacity = 0.24f;
	inline constexpr float MaxChapter1VolumetricEmissive = 0.010f;
	inline constexpr float MaxChapter1ScatteringDistribution = 0.52f;
	inline constexpr float MaxChapter1ExtinctionScale = 0.95f;

	inline constexpr float ClampFloat(float Value, float Lo, float Hi)
	{
		return Value < Lo ? Lo : (Value > Hi ? Hi : Value);
	}

	inline constexpr float LerpFloat(float A, float B, float T)
	{
		const float U = ClampFloat(T, 0.f, 1.f);
		return A + (B - A) * U;
	}

	enum class EChapter1MoodProfile : uint8_t
	{
		Default = 0,
		MarchAshDusk = 1,
		MarchBreachRim = 2,
		MarchDawn = 3,
		PitDark = 4,
		PitCleansed = 5,
	};

	struct FChapter1AtmosphereProfile
	{
		EChapter1MoodProfile Profile = EChapter1MoodProfile::Default;
		std::string_view MoodKey;

		// Directional key, rim, and ambient fill
		uint32_t KeyLightRgb = 0xD4C2AEu;
		float KeyLightIntensityScale = 1.04f;
		uint32_t RimLightRgb = 0xE6D4BCu;
		uint32_t AmbientFillRgb = 0x7A7E8Au;

		// SkyLight & SkyAtmosphere
		uint32_t SkyTintRgb = 0x7A8898u;
		uint32_t GroundBounceRgb = 0x42352Eu;
		float SkyIntensity = 0.56f;
		bool bEnableSkyAtmosphere = true;

		// Height & Volumetric Fog
		uint32_t FogColorRgb = 0x282A30u;
		float FogDensity = 0.28f;
		float FogMaxOpacity = 0.18f;
		uint32_t VolumetricAlbedoRgb = 0x706C74u;
		float VolumetricEmissiveRgb[3] = { 0.0028f, 0.0026f, 0.0032f };
		float VolumetricScatteringDistribution = 0.38f;
		float VolumetricExtinctionScale = 0.72f;
		float SunVolumetricScattering = 1.05f;

		// Post-process grade nudges
		float VignetteAlpha = 0.38f;
		float Contrast = 1.12f;
		float Saturation = 0.80f;
	};

	inline EChapter1MoodProfile ResolveMoodByKey(std::string_view MoodKey)
	{
		if (MoodKey == "march")        return EChapter1MoodProfile::MarchAshDusk;
		if (MoodKey == "breach_rim")   return EChapter1MoodProfile::MarchBreachRim;
		if (MoodKey == "march_dawn")   return EChapter1MoodProfile::MarchDawn;
		if (MoodKey == "pit")          return EChapter1MoodProfile::PitDark;
		if (MoodKey == "pit_cleansed") return EChapter1MoodProfile::PitCleansed;
		return EChapter1MoodProfile::Default;
	}

	inline EChapter1MoodProfile ResolveChapter1MoodProfile(std::string_view MapOrMoodKey,
		bool bChapterDawnOrCleansed = false, bool bInBreachRimRegion = false)
	{
		const EChapter1MoodProfile Direct = ResolveMoodByKey(MapOrMoodKey);
		if (Direct != EChapter1MoodProfile::Default)
		{
			return Direct;
		}
		if (MapOrMoodKey == "emerald_plains")
		{
			if (bInBreachRimRegion)
			{
				return EChapter1MoodProfile::MarchBreachRim;
			}
			return bChapterDawnOrCleansed ? EChapter1MoodProfile::MarchDawn : EChapter1MoodProfile::MarchAshDusk;
		}
		if (MapOrMoodKey == "sub_rf_pit")
		{
			return bChapterDawnOrCleansed ? EChapter1MoodProfile::PitCleansed : EChapter1MoodProfile::PitDark;
		}
		return EChapter1MoodProfile::Default;
	}

	inline FChapter1AtmosphereProfile EvaluateChapter1Atmosphere(EChapter1MoodProfile Profile)
	{
		FChapter1AtmosphereProfile Out;
		Out.Profile = Profile;
		switch (Profile)
		{
		case EChapter1MoodProfile::MarchAshDusk:
			// Cold ash-slate dusk over the Red Field: crisp dark-fantasy contrast so Knellwatch's warm hearth shines
			Out.MoodKey = "march";
			Out.KeyLightRgb = 0xD8C6B2u;
			Out.KeyLightIntensityScale = 1.06f;
			Out.RimLightRgb = 0xE8D6BEu;
			Out.AmbientFillRgb = 0x828896u;
			Out.SkyTintRgb = 0x7C8C9Eu;
			Out.GroundBounceRgb = 0x463830u;
			Out.SkyIntensity = 0.58f;
			Out.bEnableSkyAtmosphere = true;
			Out.FogColorRgb = 0x2A2D34u;
			Out.FogDensity = 0.27f;
			Out.FogMaxOpacity = 0.17f;
			Out.VolumetricAlbedoRgb = 0x76747Eu;
			Out.VolumetricEmissiveRgb[0] = 0.0028f;
			Out.VolumetricEmissiveRgb[1] = 0.0026f;
			Out.VolumetricEmissiveRgb[2] = 0.0032f;
			Out.VolumetricScatteringDistribution = 0.38f;
			Out.VolumetricExtinctionScale = 0.72f;
			Out.SunVolumetricScattering = 1.05f;
			Out.VignetteAlpha = 0.38f;
			Out.Contrast = 1.12f;
			Out.Saturation = 0.80f;
			break;

		case EChapter1MoodProfile::MarchBreachRim:
			// Oppressive breach-violet uplight haze around Lord-Marshal Valdras's dais
			Out.MoodKey = "breach_rim";
			Out.KeyLightRgb = 0xAE8AB8u;
			Out.KeyLightIntensityScale = 0.94f;
			Out.RimLightRgb = 0xD88CF2u;
			Out.AmbientFillRgb = 0x6E567Cu;
			Out.SkyTintRgb = 0x624474u;
			Out.GroundBounceRgb = 0x381E38u;
			Out.SkyIntensity = 0.46f;
			Out.bEnableSkyAtmosphere = true;
			Out.FogColorRgb = 0x26142Au;
			Out.FogDensity = 0.33f;
			Out.FogMaxOpacity = 0.21f;
			Out.VolumetricAlbedoRgb = 0x70387Cu;
			Out.VolumetricEmissiveRgb[0] = 0.0042f;
			Out.VolumetricEmissiveRgb[1] = 0.0014f;
			Out.VolumetricEmissiveRgb[2] = 0.0046f;
			Out.VolumetricScatteringDistribution = 0.44f;
			Out.VolumetricExtinctionScale = 0.84f;
			Out.SunVolumetricScattering = 0.95f;
			Out.VignetteAlpha = 0.48f;
			Out.Contrast = 1.15f;
			Out.Saturation = 0.84f;
			break;

		case EChapter1MoodProfile::MarchDawn:
			// Pale golden-amber dawn over the Red Field after the Boneyard Gate siege (`rf_chapter_dawn`)
			Out.MoodKey = "march_dawn";
			Out.KeyLightRgb = 0xF2D4A6u;
			Out.KeyLightIntensityScale = 1.14f;
			Out.RimLightRgb = 0xFFF0CCu;
			Out.AmbientFillRgb = 0xB8B2A6u;
			Out.SkyTintRgb = 0xA8B8CAu;
			Out.GroundBounceRgb = 0x5E4E3Eu;
			Out.SkyIntensity = 0.68f;
			Out.bEnableSkyAtmosphere = true;
			Out.FogColorRgb = 0x4C443Cu;
			Out.FogDensity = 0.22f;
			Out.FogMaxOpacity = 0.14f;
			Out.VolumetricAlbedoRgb = 0xC6B49Au;
			Out.VolumetricEmissiveRgb[0] = 0.0052f;
			Out.VolumetricEmissiveRgb[1] = 0.0042f;
			Out.VolumetricEmissiveRgb[2] = 0.0030f;
			Out.VolumetricScatteringDistribution = 0.34f;
			Out.VolumetricExtinctionScale = 0.64f;
			Out.SunVolumetricScattering = 1.18f;
			Out.VignetteAlpha = 0.26f;
			Out.Contrast = 1.06f;
			Out.Saturation = 0.94f;
			break;

		case EChapter1MoodProfile::PitDark:
			// Pit of the Faithful (sub_rf_pit) pre-cleanse: dark stone catacomb with crisp readable masonry
			Out.MoodKey = "pit";
			Out.KeyLightRgb = 0x9CA6BAu;
			Out.KeyLightIntensityScale = 0.78f;
			Out.RimLightRgb = 0xC4D0E4u;
			Out.AmbientFillRgb = 0x565C6Cu;
			Out.SkyTintRgb = 0x4E5668u;
			Out.GroundBounceRgb = 0x2A2628u;
			Out.SkyIntensity = 0.36f;
			Out.bEnableSkyAtmosphere = false;
			Out.FogColorRgb = 0x161820u;
			Out.FogDensity = 0.34f;
			Out.FogMaxOpacity = 0.22f;
			Out.VolumetricAlbedoRgb = 0x545C6Cu;
			Out.VolumetricEmissiveRgb[0] = 0.0018f;
			Out.VolumetricEmissiveRgb[1] = 0.0020f;
			Out.VolumetricEmissiveRgb[2] = 0.0028f;
			Out.VolumetricScatteringDistribution = 0.42f;
			Out.VolumetricExtinctionScale = 0.76f;
			Out.SunVolumetricScattering = 0.60f;
			Out.VignetteAlpha = 0.52f;
			Out.Contrast = 1.14f;
			Out.Saturation = 0.76f;
			break;

		case EChapter1MoodProfile::PitCleansed:
			// Pit of the Faithful cleansed: warm golden Heartflame niche glow
			Out.MoodKey = "pit_cleansed";
			Out.KeyLightRgb = 0xF0CFA0u;
			Out.KeyLightIntensityScale = 1.04f;
			Out.RimLightRgb = 0xFFE6BCu;
			Out.AmbientFillRgb = 0x9C8A74u;
			Out.SkyTintRgb = 0x9E8468u;
			Out.GroundBounceRgb = 0x4C3828u;
			Out.SkyIntensity = 0.54f;
			Out.bEnableSkyAtmosphere = false;
			Out.FogColorRgb = 0x2C241Eu;
			Out.FogDensity = 0.24f;
			Out.FogMaxOpacity = 0.15f;
			Out.VolumetricAlbedoRgb = 0xB09070u;
			Out.VolumetricEmissiveRgb[0] = 0.0044f;
			Out.VolumetricEmissiveRgb[1] = 0.0030f;
			Out.VolumetricEmissiveRgb[2] = 0.0018f;
			Out.VolumetricScatteringDistribution = 0.36f;
			Out.VolumetricExtinctionScale = 0.62f;
			Out.SunVolumetricScattering = 0.90f;
			Out.VignetteAlpha = 0.30f;
			Out.Contrast = 1.06f;
			Out.Saturation = 0.92f;
			break;

		case EChapter1MoodProfile::Default:
		default:
			break;
		}
		Out.FogDensity = ClampFloat(Out.FogDensity, 0.f, MaxChapter1FogDensity);
		Out.FogMaxOpacity = ClampFloat(Out.FogMaxOpacity, 0.f, MaxChapter1FogOpacity);
		Out.VolumetricScatteringDistribution = ClampFloat(Out.VolumetricScatteringDistribution, 0.15f, MaxChapter1ScatteringDistribution);
		Out.VolumetricExtinctionScale = ClampFloat(Out.VolumetricExtinctionScale, 0.10f, MaxChapter1ExtinctionScale);
		return Out;
	}

	// =================================================================================================================
	// Warm Hearth & Burn Pit Sanctuary Beacons (strictly <= 145 cd)
	// =================================================================================================================

	struct FHearthBeaconSpec
	{
		double Col = 0.0;
		double Row = 0.0;
		float HeightCm = 110.f;
		uint32_t LightRgb = 0xFF8634u;
		float IntensityCd = 85.f;
		float RadiusCm = 620.f;
	};

	/** Returns the calibrated warm beacon at the Chapter 1 Burn Pit ladder (19,10) so cold-open spawn has dramatic firelight. */
	inline FHearthBeaconSpec BurnPitAwakeningBeacon()
	{
		return FHearthBeaconSpec{ 19.0, 10.0, 75.f, 0xFF6E24u, ClampFloat(BurnPitBeaconCd, 0.f, HardCandelaCeiling), 480.f };
	}

	/** Organic dual-sine campfire / hearth flicker multiplier in [0.91, 1.09]. */
	inline float EvaluateHearthFlicker(double TimeSec, double PhaseOffsetRad = 0.0)
	{
		const double W1 = std::sin(TimeSec * 2.3 * TwoPiRad + PhaseOffsetRad);
		const double W2 = std::sin(TimeSec * 5.7 * TwoPiRad + PhaseOffsetRad * 1.7);
		return static_cast<float>(1.0 + 0.055 * W1 + 0.035 * W2);
	}

	// =================================================================================================================
	// Ambient-Adaptive Hero Selection Rim (eliminates pasted-sticker look in dark exteriors)
	// =================================================================================================================

	struct FHeroRimSpec
	{
		uint32_t Rgb = 0xD8C2A2u;
		float Px720 = 1.15f;
	};

	/**
	 * Evaluates hero selection rim thickness and warmth:
	 * - Calm camp / open exploration: subtle warm ember-ivory (1.15 px) grounded inside the 3D scene.
	 * - Combat threat or foreground canopy occlusion: bright legible ivory (1.85 px) so the hero never gets lost.
	 */
	inline FHeroRimSpec EvaluateHeroRim(bool bInCombatOrThreat, bool bOccluded = false)
	{
		if (bInCombatOrThreat || bOccluded)
		{
			return FHeroRimSpec{ 0xF4E4C8u, 1.85f };
		}
		return FHeroRimSpec{ 0xD8C2A2u, 1.15f };
	}
}
