// Pure UE-free presentation rules for Wave 4: Chapter 2 (The Hanging Wood, Root Barrow, Volgan Act-3 Eclipse
// Darkening, Hanged overhead ambush drop animation, and Root Barrow Gate prop descriptor).
//
// Covers:
//   * Mood / lighting / volumetric-fog / SkyLight / SkyAtmosphere profiles for `hangwood` (cold silver-teal moonlight
//     canopy haze), `hangwood_dawn` (soft silver-gold cleansed moonrise), `gallows_oak` (oppressive indigo mist),
//     `barrow` & `barrow_cleansed` (subterranean root-crypt mist) — all calibrated for crisp ground visibility.
//   * Volgan Act-3 Eclipse Darkening blend parameters: smoothly dims directional/sky ambient into pitch-indigo eclipse
//     darkness outside the arena ring while boosting the hero/center personal lantern light (`85 cd`, strictly <= 140 cd).
//   * Root Barrow Gate prop descriptor (`SM_Prop_RootBarrowGate` via `/Game/Abyssfire/Props` lookup + safe fallback
//     chain + `SOCKET_fx_seal` Candela light <= 150 cd).
//   * Hanged overhead ambush drop ease curve (`HangedDropOffsetCm(ElapsedMs)`): smoothly eases from `+420 cm` canopy
//     height down to `0 cm` over `320 ms` with impact dust beat and damped bounce settle, strictly `0 cm` once landed.
//
// UE-free and header-only (std only; no CoreMinimal, no UE macros), unit-tested in PresentationTests and checked by
// PureMacroShim.cpp.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace AbyssChapter2PresentationRules
{
	// =================================================================================================================
	// Constants & calibrated Candela / volumetric visibility bounds
	// =================================================================================================================

	inline constexpr double PiRad = 3.14159265358979323846;
	inline constexpr double TwoPiRad = 6.28318530717958647692;

	// Candela ceilings (ELightUnits::Candelas; strictly <= 140 cd for Eclipse lantern, <= 150 cd global hard ceiling)
	inline constexpr float EclipseLanternLightCd = 85.f;
	inline constexpr float MaxEclipseLanternLightCd = 140.f;
	inline constexpr float MinGateLightCd = 40.f;
	inline constexpr float MaxGateLightCd = 135.f;
	inline constexpr float HardCandelaCeiling = 150.f;

	// Crisp ground-visibility ceilings for Chapter 2 volumetric fog & Eclipse haze
	inline constexpr float MaxChapter2FogDensity = 0.44f;
	inline constexpr float MaxChapter2FogOpacity = 0.25f;
	inline constexpr float MaxChapter2VolumetricEmissive = 0.012f;
	inline constexpr float MaxChapter2ScatteringDistribution = 0.58f;
	inline constexpr float MaxChapter2ExtinctionScale = 1.20f;

	// Volgan Act-3 Eclipse transition durations
	inline constexpr float EclipseBlendInSec = 1.60f;
	inline constexpr float EclipseBlendOutSec = 1.10f;

	// Hanged overhead ambush drop timing & heights
	inline constexpr float HangedDropStartHeightCm = 420.f;
	inline constexpr float HangedDropImpactMs = 250.f;
	inline constexpr float HangedDropDurationMs = 320.f;
	inline constexpr float HangedDropBouncePeakCm = 14.f;

	inline constexpr float ClampFloat(float Value, float Lo, float Hi)
	{
		return Value < Lo ? Lo : (Value > Hi ? Hi : Value);
	}

	inline constexpr float LerpFloat(float A, float B, float T)
	{
		const float U = ClampFloat(T, 0.f, 1.f);
		return A + (B - A) * U;
	}

	inline constexpr float SmoothStep01(float X)
	{
		const float T = ClampFloat(X, 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
	}

	inline constexpr float ClampEclipseLanternCandela(float IntensityCd)
	{
		return ClampFloat(IntensityCd, 0.f, MaxEclipseLanternLightCd);
	}

	inline constexpr float ClampGateCandela(float IntensityCd)
	{
		return ClampFloat(IntensityCd, MinGateLightCd, MaxGateLightCd);
	}

	// =================================================================================================================
	// Chapter 2 Mood / Lighting / Volumetric-Fog Profiles
	// =================================================================================================================

	enum class EChapter2MoodProfile : uint8_t
	{
		Default = 0,
		Hangwood = 1,
		HangwoodDawn = 2,
		GallowsOak = 3,
		Barrow = 4,
		BarrowCleansed = 5,
	};

	struct FChapter2AtmosphereProfile
	{
		EChapter2MoodProfile Profile = EChapter2MoodProfile::Default;
		std::string_view MoodKey;

		// Directional key, rim, and ambient fill
		uint32_t KeyLightRgb = 0xFFFFFFu;
		float KeyLightIntensityScale = 1.0f;
		uint32_t RimLightRgb = 0xFFECC8u;
		uint32_t AmbientFillRgb = 0x8C8C99u;

		// SkyLight & SkyAtmosphere
		uint32_t SkyTintRgb = 0x8C96A8u;
		uint32_t GroundBounceRgb = 0x423E3Au;
		float SkyIntensity = 0.55f;
		bool bEnableSkyAtmosphere = true;

		// Height & Volumetric Fog (calibrated for crisp ground visibility)
		uint32_t FogColorRgb = 0x263E42u;
		float FogDensity = 0.34f;
		float FogMaxOpacity = 0.20f;
		uint32_t VolumetricAlbedoRgb = 0x6EA6AAu;
		float VolumetricEmissiveRgb[3] = { 0.004f, 0.007f, 0.008f };
		float VolumetricScatteringDistribution = 0.42f;
		float VolumetricExtinctionScale = 1.04f;
		float SunVolumetricScattering = 1.25f;

		// Post-process grade nudges
		float VignetteAlpha = 0.44f;
		float Contrast = 1.08f;
		float Saturation = 0.88f;

		// Optional painted PBR terrain suffix override (`MI_AF_Terrain_<Suffix>`)
		std::string_view TerrainPbrOverride;
	};

	/** Resolves a Chapter 2 mood profile directly from a mood key (`hangwood`, `hangwood_dawn`, `gallows_oak`, `barrow`, `barrow_cleansed`). */
	inline EChapter2MoodProfile ResolveMoodByKey(std::string_view MoodKey)
	{
		if (MoodKey == "hangwood")        return EChapter2MoodProfile::Hangwood;
		if (MoodKey == "hangwood_dawn")   return EChapter2MoodProfile::HangwoodDawn;
		if (MoodKey == "gallows_oak")     return EChapter2MoodProfile::GallowsOak;
		if (MoodKey == "barrow")          return EChapter2MoodProfile::Barrow;
		if (MoodKey == "barrow_cleansed") return EChapter2MoodProfile::BarrowCleansed;
		return EChapter2MoodProfile::Default;
	}

	/**
	 * Resolves a Chapter 2 mood profile from either an explicit mood key or a Chapter 2 zone map ID
	 * (`twilight_forest` or `sub_hw_barrow`) plus chapter dawn / cleanse / Gallows-Oak region flags.
	 */
	inline EChapter2MoodProfile ResolveChapter2MoodProfile(std::string_view MapOrMoodKey,
		bool bChapterDawnOrCleansed = false, bool bInGallowsOakRegion = false)
	{
		const EChapter2MoodProfile Direct = ResolveMoodByKey(MapOrMoodKey);
		if (Direct != EChapter2MoodProfile::Default)
		{
			return Direct;
		}
		if (MapOrMoodKey == "twilight_forest")
		{
			if (bInGallowsOakRegion)
			{
				return EChapter2MoodProfile::GallowsOak;
			}
			return bChapterDawnOrCleansed ? EChapter2MoodProfile::HangwoodDawn : EChapter2MoodProfile::Hangwood;
		}
		if (MapOrMoodKey == "sub_hw_barrow")
		{
			return bChapterDawnOrCleansed ? EChapter2MoodProfile::BarrowCleansed : EChapter2MoodProfile::Barrow;
		}
		return EChapter2MoodProfile::Default;
	}

	/** Evaluates the calibrated Chapter 2 atmosphere profile (all fog/emissive caps strictly enforced). */
	inline FChapter2AtmosphereProfile EvaluateChapter2Atmosphere(EChapter2MoodProfile Profile)
	{
		FChapter2AtmosphereProfile Out;
		Out.Profile = Profile;
		switch (Profile)
		{
		case EChapter2MoodProfile::Hangwood:
			// Cold silver-teal moonlight canopy haze (sRGB-calibrated for crisp linear ambient fill & readable props)
			Out.MoodKey = "hangwood";
			Out.KeyLightRgb = 0xBEDCE2u;
			Out.KeyLightIntensityScale = 1.04f;
			Out.RimLightRgb = 0xD2F4F0u;
			Out.AmbientFillRgb = 0xA4C0C8u;
			Out.SkyTintRgb = 0x7BA4AEu;
			Out.GroundBounceRgb = 0x485E62u;
			Out.SkyIntensity = 0.66f;
			Out.bEnableSkyAtmosphere = true;
			Out.FogColorRgb = 0x2C464Cu;
			Out.FogDensity = 0.30f;
			Out.FogMaxOpacity = 0.18f;
			Out.VolumetricAlbedoRgb = 0x7EB4B8u;
			Out.VolumetricEmissiveRgb[0] = 0.0042f;
			Out.VolumetricEmissiveRgb[1] = 0.0078f;
			Out.VolumetricEmissiveRgb[2] = 0.0086f;
			Out.VolumetricScatteringDistribution = 0.42f;
			Out.VolumetricExtinctionScale = 1.00f;
			Out.SunVolumetricScattering = 1.30f;
			Out.VignetteAlpha = 0.36f;
			Out.Contrast = 1.06f;
			Out.Saturation = 0.90f;
			Out.TerrainPbrOverride = "HangingWood";
			break;

		case EChapter2MoodProfile::HangwoodDawn:
			// Soft silver-gold cleansed moonrise
			Out.MoodKey = "hangwood_dawn";
			Out.KeyLightRgb = 0xEFE4C8u;
			Out.KeyLightIntensityScale = 1.12f;
			Out.RimLightRgb = 0xFFF2CCu;
			Out.AmbientFillRgb = 0xC4CCD8u;
			Out.SkyTintRgb = 0x9CB0C8u;
			Out.GroundBounceRgb = 0x58564Cu;
			Out.SkyIntensity = 0.72f;
			Out.bEnableSkyAtmosphere = true;
			Out.FogColorRgb = 0x465264u;
			Out.FogDensity = 0.24f;
			Out.FogMaxOpacity = 0.14f;
			Out.VolumetricAlbedoRgb = 0xBCB8A2u;
			Out.VolumetricEmissiveRgb[0] = 0.0076f;
			Out.VolumetricEmissiveRgb[1] = 0.0072f;
			Out.VolumetricEmissiveRgb[2] = 0.0056f;
			Out.VolumetricScatteringDistribution = 0.34f;
			Out.VolumetricExtinctionScale = 0.92f;
			Out.SunVolumetricScattering = 1.25f;
			Out.VignetteAlpha = 0.28f;
			Out.Contrast = 1.04f;
			Out.Saturation = 0.96f;
			Out.TerrainPbrOverride = "HangingWood";
			break;

		case EChapter2MoodProfile::GallowsOak:
			// Oppressive indigo mist around Volgan's clearing (readable ground & combat telegraphs)
			Out.MoodKey = "gallows_oak";
			Out.KeyLightRgb = 0x948ED0u;
			Out.KeyLightIntensityScale = 0.92f;
			Out.RimLightRgb = 0xB8AEF6u;
			Out.AmbientFillRgb = 0x8A88B4u;
			Out.SkyTintRgb = 0x5A5492u;
			Out.GroundBounceRgb = 0x363258u;
			Out.SkyIntensity = 0.54f;
			Out.bEnableSkyAtmosphere = true;
			Out.FogColorRgb = 0x242048u;
			Out.FogDensity = 0.36f;
			Out.FogMaxOpacity = 0.21f;
			Out.VolumetricAlbedoRgb = 0x6A62A4u;
			Out.VolumetricEmissiveRgb[0] = 0.0046f;
			Out.VolumetricEmissiveRgb[1] = 0.0034f;
			Out.VolumetricEmissiveRgb[2] = 0.0098f;
			Out.VolumetricScatteringDistribution = 0.50f;
			Out.VolumetricExtinctionScale = 1.08f;
			Out.SunVolumetricScattering = 1.38f;
			Out.VignetteAlpha = 0.44f;
			Out.Contrast = 1.10f;
			Out.Saturation = 0.86f;
			Out.TerrainPbrOverride = "HangingWood";
			break;

		case EChapter2MoodProfile::Barrow:
			// Subterranean root-crypt mist (enclosed crypt, no sky atmosphere)
			Out.MoodKey = "barrow";
			Out.KeyLightRgb = 0x8CB0A6u;
			Out.KeyLightIntensityScale = 0.90f;
			Out.RimLightRgb = 0xA8DCCAu;
			Out.AmbientFillRgb = 0x829C94u;
			Out.SkyTintRgb = 0x48625Au;
			Out.GroundBounceRgb = 0x2C3E38u;
			Out.SkyIntensity = 0.48f;
			Out.bEnableSkyAtmosphere = false;
			Out.FogColorRgb = 0x1C2E28u;
			Out.FogDensity = 0.38f;
			Out.FogMaxOpacity = 0.22f;
			Out.VolumetricAlbedoRgb = 0x5A7C72u;
			Out.VolumetricEmissiveRgb[0] = 0.0028f;
			Out.VolumetricEmissiveRgb[1] = 0.0056f;
			Out.VolumetricEmissiveRgb[2] = 0.0052f;
			Out.VolumetricScatteringDistribution = 0.48f;
			Out.VolumetricExtinctionScale = 1.10f;
			Out.SunVolumetricScattering = 1.15f;
			Out.VignetteAlpha = 0.44f;
			Out.Contrast = 1.10f;
			Out.Saturation = 0.86f;
			Out.TerrainPbrOverride = "Barrow";
			break;

		case EChapter2MoodProfile::BarrowCleansed:
			// Cleansed subterranean root-crypt silver moonlight
			Out.MoodKey = "barrow_cleansed";
			Out.KeyLightRgb = 0xD4E2F6u;
			Out.KeyLightIntensityScale = 1.06f;
			Out.RimLightRgb = 0xE8F4FFu;
			Out.AmbientFillRgb = 0xB4C4DAu;
			Out.SkyTintRgb = 0x768EA8u;
			Out.GroundBounceRgb = 0x48566Au;
			Out.SkyIntensity = 0.64f;
			Out.bEnableSkyAtmosphere = false;
			Out.FogColorRgb = 0x324256u;
			Out.FogDensity = 0.26f;
			Out.FogMaxOpacity = 0.15f;
			Out.VolumetricAlbedoRgb = 0x90ACC8u;
			Out.VolumetricEmissiveRgb[0] = 0.0054f;
			Out.VolumetricEmissiveRgb[1] = 0.0068f;
			Out.VolumetricEmissiveRgb[2] = 0.0092f;
			Out.VolumetricScatteringDistribution = 0.36f;
			Out.VolumetricExtinctionScale = 0.96f;
			Out.SunVolumetricScattering = 1.20f;
			Out.VignetteAlpha = 0.30f;
			Out.Contrast = 1.05f;
			Out.Saturation = 0.96f;
			Out.TerrainPbrOverride = "Barrow";
			break;

		case EChapter2MoodProfile::Default:
		default:
			Out.MoodKey = "";
			break;
		}

		// Enforce crisp ground-visibility ceilings unconditionally
		Out.FogDensity = ClampFloat(Out.FogDensity, 0.f, MaxChapter2FogDensity);
		Out.FogMaxOpacity = ClampFloat(Out.FogMaxOpacity, 0.f, MaxChapter2FogOpacity);
		Out.VolumetricScatteringDistribution = ClampFloat(Out.VolumetricScatteringDistribution, 0.20f, MaxChapter2ScatteringDistribution);
		Out.VolumetricExtinctionScale = ClampFloat(Out.VolumetricExtinctionScale, 0.50f, MaxChapter2ExtinctionScale);
		for (int C = 0; C < 3; ++C)
		{
			Out.VolumetricEmissiveRgb[C] = ClampFloat(Out.VolumetricEmissiveRgb[C], 0.f, MaxChapter2VolumetricEmissive);
		}
		return Out;
	}

	// =================================================================================================================
	// Volgan Act-3 Eclipse Darkening Atmosphere & Personal Lantern Rules
	// =================================================================================================================

	struct FEclipseArenaAtmosphere
	{
		bool bActive = false;
		float BlendAlpha = 0.f;
		float OutsideRingFactor = 0.f;

		// Smooth directional / sky / ambient dimming multipliers (1.0 when inactive -> pitch-indigo eclipse darkness)
		float DirectionalIntensityMul = 1.f;
		float SkyIntensityMul = 1.f;
		float AmbientFillMul = 1.f;

		// Dramatic pitch-indigo Eclipse palette
		uint32_t EclipseKeyRgb = 0x38347Au;
		uint32_t EclipseSkyTintRgb = 0x16143Au;
		uint32_t EclipseGroundBounceRgb = 0x0B0A1Eu;
		uint32_t EclipseRimRgb = 0xA896FFu;

		// Volumetric & height fog eclipse shroud (bounded for crisp arena ring readability)
		uint32_t EclipseFogColorRgb = 0x0C0B22u;
		uint32_t EclipseVolumetricAlbedoRgb = 0x3A3470u;
		float EclipseVolumetricEmissiveRgb[3] = { 0.0040f, 0.0022f, 0.0102f };
		float FogDensityTarget = 0.42f;
		float FogMaxOpacityTarget = 0.24f;
		float VolumetricScatteringDistribution = 0.52f;
		float VolumetricExtinctionScale = 1.15f;

		// Post-process vignette tightening during Eclipse
		float VignetteTarget = 0.72f;

		// Hero / arena-center personal lantern boost (85 cd at full eclipse, strictly <= 140 cd)
		float LanternIntensityCd = 0.f;
		float LanternRadiusCm = 720.f;
		float LanternHeightCm = 185.f;
		uint32_t LanternColorRgb = 0xDCE8FFu;
	};

	/** Advances Eclipse blend alpha smoothly in [0, 1] over EclipseBlendInSec / EclipseBlendOutSec. */
	inline float StepEclipseBlendAlpha(float CurrentAlpha, bool bTargetActive, float DeltaSec)
	{
		const float Clamped = ClampFloat(CurrentAlpha, 0.f, 1.f);
		if (!(DeltaSec > 0.f))
		{
			return Clamped;
		}
		if (bTargetActive)
		{
			const float Step = DeltaSec / EclipseBlendInSec;
			return ClampFloat(Clamped + Step, 0.f, 1.f);
		}
		const float Step = DeltaSec / EclipseBlendOutSec;
		return ClampFloat(Clamped - Step, 0.f, 1.f);
	}

	/**
	 * Evaluates how far outside the shrinking Volgan Eclipse arena ring a world position stands:
	 *   - `0.0` comfortably inside the arena (`<= 0.85 * RadiusCm`)
	 *   - smoothstep `0..1` across the ring border (`0.85 * RadiusCm .. 1.25 * RadiusCm`)
	 *   - `1.0` deep in the pitch-indigo darkness outside the arena ring.
	 */
	inline float EvaluateEclipseRingOutsideFactor(double PosX, double PosY, double CenterX, double CenterY, double RadiusCm)
	{
		if (!(RadiusCm > 1.0))
		{
			return 0.f;
		}
		const double Dx = PosX - CenterX;
		const double Dy = PosY - CenterY;
		const double Dist = std::sqrt(Dx * Dx + Dy * Dy);
		const double Inner = RadiusCm * 0.85;
		const double Outer = RadiusCm * 1.25;
		if (Dist <= Inner)
		{
			return 0.f;
		}
		if (Dist >= Outer)
		{
			return 1.f;
		}
		const float Linear = static_cast<float>((Dist - Inner) / (Outer - Inner));
		return SmoothStep01(Linear);
	}

	/**
	 * Evaluates Volgan Act-3 Eclipse darkening parameters for `(bActive, BlendAlpha01, RadiusCm, OutsideRingFactor01)`.
	 * Non-destructive and strictly bounded: lantern light reaches `85 cd` at full eclipse (strictly <= 140 cd),
	 * volumetric fog stays crisp, and `bActive=false` with `BlendAlpha01=0` returns neutral identity (`mul = 1.0`, `0 cd`).
	 */
	inline FEclipseArenaAtmosphere EvaluateEclipseArenaAtmosphere(bool bActive, float BlendAlpha01, float RadiusCm,
		float OutsideRingFactor01 = 0.f)
	{
		FEclipseArenaAtmosphere Out;
		const float RawAlpha = ClampFloat(BlendAlpha01, 0.f, 1.f);
		if (!bActive && RawAlpha <= 0.f)
		{
			Out.bActive = false;
			Out.BlendAlpha = 0.f;
			Out.DirectionalIntensityMul = 1.f;
			Out.SkyIntensityMul = 1.f;
			Out.AmbientFillMul = 1.f;
			Out.LanternIntensityCd = 0.f;
			return Out;
		}

		const float T = SmoothStep01(RawAlpha);
		const float Outside = ClampFloat(OutsideRingFactor01, 0.f, 1.f);
		Out.bActive = T > 0.f;
		Out.BlendAlpha = T;
		Out.OutsideRingFactor = Outside;

		// Dramatic pitch-indigo darkening, intensifying further if hero steps outside the collapsing ring
		const float TargetDirMul = 0.26f - 0.08f * Outside;
		const float TargetSkyMul = 0.22f - 0.07f * Outside;
		const float TargetAmbMul = 0.30f - 0.09f * Outside;
		Out.DirectionalIntensityMul = LerpFloat(1.f, TargetDirMul, T);
		Out.SkyIntensityMul = LerpFloat(1.f, TargetSkyMul, T);
		Out.AmbientFillMul = LerpFloat(1.f, TargetAmbMul, T);

		Out.FogDensityTarget = ClampFloat(LerpFloat(0.36f, 0.42f, Outside), 0.f, MaxChapter2FogDensity);
		Out.FogMaxOpacityTarget = ClampFloat(LerpFloat(0.20f, 0.24f, Outside), 0.f, MaxChapter2FogOpacity);
		Out.VolumetricScatteringDistribution = ClampFloat(0.50f, 0.20f, MaxChapter2ScatteringDistribution);
		Out.VolumetricExtinctionScale = ClampFloat(1.14f, 0.50f, MaxChapter2ExtinctionScale);
		Out.EclipseVolumetricEmissiveRgb[0] = ClampFloat(0.0040f * T, 0.f, MaxChapter2VolumetricEmissive);
		Out.EclipseVolumetricEmissiveRgb[1] = ClampFloat(0.0022f * T, 0.f, MaxChapter2VolumetricEmissive);
		Out.EclipseVolumetricEmissiveRgb[2] = ClampFloat(0.0102f * T, 0.f, MaxChapter2VolumetricEmissive);

		Out.VignetteTarget = ClampFloat(0.68f + 0.14f * Outside, 0.f, 0.84f);

		// Personal lantern boost: 85 cd at full eclipse (strictly <= 140 cd)
		Out.LanternIntensityCd = ClampEclipseLanternCandela(EclipseLanternLightCd * T);
		Out.LanternRadiusCm = ClampFloat(RadiusCm > 1.f ? RadiusCm * 0.95f : 720.f, 520.f, 1150.f);
		return Out;
	}

	// =================================================================================================================
	// Root Barrow Gate Prop Descriptor (`SM_Prop_RootBarrowGate` + `/Game/Abyssfire/Props` + safe fallback chain)
	// =================================================================================================================

	struct FRootBarrowGateDescriptor
	{
		std::string_view PropId;
		std::string_view AssetName;
		std::string_view PrimaryContentFolder;
		std::string_view SealSocketName;
		std::string_view FallbackGameIds[3];
		std::string_view EngineFallbackMeshPath;

		float SealedScale = 1.00f;
		float UnsealedScale = 1.04f;
		float SealedLightCd = 62.f;
		float UnsealedLightCd = 110.f;
		float SealedLightRadiusCm = 420.f;
		float UnsealedLightRadiusCm = 660.f;
		float LightHeightCm = 240.f;
		uint32_t SealedLightRgb = 0x5E7A9Au;
		uint32_t UnsealedLightRgb = 0xB8F0DCu;
	};

	inline constexpr FRootBarrowGateDescriptor RootBarrowGateDescriptor = {
		"root_barrow_gate",
		"SM_Prop_RootBarrowGate",
		"/Game/Abyssfire/Props",
		"SOCKET_fx_seal",
		{ "prop_root_barrow_gate", "exit_portal", "camp_hearth" },
		"/Engine/BasicShapes/Cylinder.Cylinder",
		1.00f,
		1.04f,
		62.f,
		110.f,
		420.f,
		660.f,
		240.f,
		0x5E7A9Au,
		0xB8F0DCu
	};

	/** Evaluates the calibrated Candela intensity (strictly <= 150 cd) for the Root Barrow Gate Moon-Seal keystone light. */
	inline constexpr float EvaluateRootBarrowGateLightCd(bool bSealed)
	{
		return ClampGateCandela(bSealed ? RootBarrowGateDescriptor.SealedLightCd : RootBarrowGateDescriptor.UnsealedLightCd);
	}

	// =================================================================================================================
	// Hanged Overhead Ambush Drop Animation (`+420 cm` canopy height -> `0 cm` over `320 ms` with bounce settle)
	// =================================================================================================================

	/**
	 * Vertical drop offset (cm above ground) for a Hanged overhead ambush drop at `ElapsedMs`:
	 *   - `ElapsedMs <= 0 ms`: perched in canopy at `+420 cm`.
	 *   - `0 .. 250 ms`: gravity-accelerated descent from `+420 cm` down to `0 cm` impact.
	 *   - `250 .. 320 ms`: damped ground-impact bounce settle (`0 -> +14 cm -> 0 cm`, always >= 0 cm).
	 *   - `ElapsedMs >= 320 ms`: strictly `0 cm` so normal walking / nav height is never disturbed once landed.
	 */
	inline float HangedDropOffsetCm(float ElapsedMs)
	{
		if (!(ElapsedMs > 0.f))
		{
			return HangedDropStartHeightCm;
		}
		if (ElapsedMs >= HangedDropDurationMs)
		{
			return 0.f;
		}
		if (ElapsedMs < HangedDropImpactMs)
		{
			const float U = ElapsedMs / HangedDropImpactMs;
			// Gravity-accelerated ease-in descent (quadratic free-fall from canopy)
			const float Remaining = 1.f - (U * U);
			return HangedDropStartHeightCm * ClampFloat(Remaining, 0.f, 1.f);
		}
		// Impact bounce settle over [HangedDropImpactMs, HangedDropDurationMs]
		const float BounceSpan = HangedDropDurationMs - HangedDropImpactMs;
		const float V = ClampFloat((ElapsedMs - HangedDropImpactMs) / BounceSpan, 0.f, 1.f);
		const float Bounce = static_cast<float>(std::sin(static_cast<double>(V) * PiRad));
		return HangedDropBouncePeakCm * Bounce;
	}

	/** True on the exact tick that crosses the Hanged drop ground-impact beat (`250 ms`), triggering dust & drop SFX. */
	inline constexpr bool IsHangedDropImpactDue(float PrevElapsedMs, float CurElapsedMs)
	{
		return PrevElapsedMs < HangedDropImpactMs && CurElapsedMs >= HangedDropImpactMs;
	}

	/** Brief landing squash factor along Z (`1.0` while falling/landed, dips to `0.86` right on ground impact). */
	inline float HangedDropSquashZ(float ElapsedMs)
	{
		if (ElapsedMs < HangedDropImpactMs || ElapsedMs >= HangedDropDurationMs)
		{
			return 1.f;
		}
		const float BounceSpan = HangedDropDurationMs - HangedDropImpactMs;
		const float V = ClampFloat((ElapsedMs - HangedDropImpactMs) / BounceSpan, 0.f, 1.f);
		// Immediate compression at V=0 relaxing smoothly back to 1.0 by V=1
		const float Compression = (1.f - V) * (1.f - V);
		return 1.f - 0.14f * Compression;
	}
}
