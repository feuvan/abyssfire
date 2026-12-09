// Pure UE-free presentation rules for Wave 2: Ember Tower Sanctuary & Abyss Labyrinth 2.0.
//
// Covers:
//   * Mood / lighting / volumetric-fog / SkyLight / SkyAtmosphere profiles for `ember_tower` (warm sanctuary hearth),
//     `labyrinth` (deep obsidian-violet), and `labyrinth_cursed` (crimson Blood-Moon with amplified volumetric
//     scattering and pulsing directional/rim accents), plus per-modifier accent tints for all 6 Cursed Floor Modifiers.
//   * Ember Tower 6-wing visual progression (`Stage 0 = Ruin`, `Stage 1 = Restored`, `Stage 2 = Thriving`): pedestal
//     world/tile coordinates aligned with Ember Tower's 48x48 sanctuary pads, Candela-calibrated pedestal lights
//     (`ELightUnits::Candelas`, strictly 30..120 cd), and prop mesh / scale accents.
//   * Labyrinth Rift Gate (`SM_Prop_LabyrinthRiftGate`) & Boon Pedestal (`SM_Prop_BoonPedestal`) prop descriptors with
//     safe fallback chains when optional art assets are absent.
//
// UE-free and header-only (std only; no CoreMinimal, no UE macros), unit-tested in PresentationTests and checked by
// PureMacroShim.cpp.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace AbyssLabyrinthPresentationRules
{
	// =================================================================================================================
	// Constants & calibrated Candela bounds (never thousands of cd)
	// =================================================================================================================

	inline constexpr double TileSizeCm = 100.0;
	inline constexpr float MinWingLightCd = 30.f;
	inline constexpr float MaxWingLightCd = 120.f;
	inline constexpr float HardCandelaCeiling = 150.f;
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

	inline constexpr uint32_t BlendHexRgb(uint32_t BaseRgb, uint32_t AccentRgb, float Weight)
	{
		const float T = ClampFloat(Weight, 0.f, 1.f);
		if (T <= 0.f)
		{
			return BaseRgb;
		}
		if (T >= 1.f)
		{
			return AccentRgb;
		}
		uint32_t Out = 0u;
		for (int Shift = 16; Shift >= 0; Shift -= 8)
		{
			const float Ca = static_cast<float>((BaseRgb >> Shift) & 0xFFu);
			const float Cb = static_cast<float>((AccentRgb >> Shift) & 0xFFu);
			const float C = Ca + (Cb - Ca) * T + 0.5f;
			const uint32_t Byte = static_cast<uint32_t>(ClampFloat(C, 0.f, 255.f));
			Out |= (Byte & 0xFFu) << Shift;
		}
		return Out;
	}

	inline void HexToLinearRgb(uint32_t HexRgb, float (&OutLinear)[3])
	{
		const float Srgb[3] = {
			static_cast<float>((HexRgb >> 16) & 0xFFu) / 255.f,
			static_cast<float>((HexRgb >> 8) & 0xFFu) / 255.f,
			static_cast<float>(HexRgb & 0xFFu) / 255.f,
		};
		for (int I = 0; I < 3; ++I)
		{
			const float C = ClampFloat(Srgb[I], 0.f, 1.f);
			OutLinear[I] = C <= 0.04045f ? (C / 12.92f) : std::pow((C + 0.055f) / 1.055f, 2.4f);
		}
	}

	// =================================================================================================================
	// Zone mood, lighting, volumetric fog, and Cursed Floor Modifier accents
	// =================================================================================================================

	enum class EZoneMoodProfile : uint8_t
	{
		Default = 0,
		EmberTower = 1,
		Labyrinth = 2,
		LabyrinthCursed = 3,
	};

	struct FMoodAtmosphereProfile
	{
		EZoneMoodProfile Profile = EZoneMoodProfile::Default;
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
		bool bCalmSkyAtmosphere = false;

		// Height & Volumetric Fog
		uint32_t FogColorRgb = 0x383842u;
		float FogDensity = 0.55f;
		float FogMaxOpacity = 0.35f;
		uint32_t VolumetricAlbedoRgb = 0xA8A4A0u;
		float VolumetricEmissiveRgb[3] = { 0.008f, 0.008f, 0.010f };
		float VolumetricScatteringDistribution = 0.35f;
		float VolumetricExtinctionScale = 1.25f;
		float SunVolumetricScattering = 1.25f;

		// Post-process grade nudges
		float VignetteAlpha = 0.35f;
		float Contrast = 1.0f;
		float Saturation = 1.0f;

		// Pulsing directional/rim accent (active on cursed Blood-Moon floors)
		float PulseHz = 0.f;
		float PulseAmplitude = 0.f;

		// Optional terrain PBR splat override name (empty = keep zone theme)
		std::string_view TerrainPbrOverride;
	};

	struct FCursedModifierAccent
	{
		std::string_view Id;
		uint32_t AccentRgb = 0xC82838u;
		float FogTintWeight = 0.28f;
		float RimTintWeight = 0.35f;
		float EmissiveBoost = 1.15f;
		float ScatteringBoost = 0.08f;
		float PulseHzBoost = 0.08f;
	};

	inline constexpr size_t CursedModifierCount = 6;

	inline constexpr std::array<FCursedModifierAccent, CursedModifierCount> CursedModifierAccents = {{
		{ "cursed_blood_moon",    0xD41C2Cu, 0.42f, 0.50f, 1.38f, 0.12f, 0.20f },
		{ "cursed_iron_poise",    0x7A8BA8u, 0.30f, 0.40f, 1.10f, 0.06f, 0.05f },
		{ "cursed_volatile_ash",  0xE8641Cu, 0.36f, 0.45f, 1.30f, 0.10f, 0.15f },
		{ "cursed_haste_swarm",   0xC83C7Cu, 0.32f, 0.42f, 1.24f, 0.08f, 0.25f },
		{ "cursed_chilling_mist", 0x3C9AD8u, 0.40f, 0.46f, 1.20f, 0.14f, 0.06f },
		{ "cursed_ember_tax",     0xD99624u, 0.34f, 0.44f, 1.22f, 0.08f, 0.10f },
	}};

	inline const FCursedModifierAccent* FindCursedModifierAccent(std::string_view ModifierId)
	{
		for (const FCursedModifierAccent& Entry : CursedModifierAccents)
		{
			if (Entry.Id == ModifierId)
			{
				return &Entry;
			}
		}
		return nullptr;
	}

	inline EZoneMoodProfile ResolveZoneMoodProfile(std::string_view MapId, bool bInLabyrinth, bool bCursed)
	{
		if (bInLabyrinth || MapId == "abyss_labyrinth"
			|| (MapId.size() >= 9 && MapId.substr(0, 9) == "labyrinth"))
		{
			return bCursed ? EZoneMoodProfile::LabyrinthCursed : EZoneMoodProfile::Labyrinth;
		}
		if (MapId == "ember_tower")
		{
			return EZoneMoodProfile::EmberTower;
		}
		return EZoneMoodProfile::Default;
	}

	inline FMoodAtmosphereProfile BaseAtmosphereProfile(EZoneMoodProfile Profile)
	{
		FMoodAtmosphereProfile Out;
		Out.Profile = Profile;
		switch (Profile)
		{
		case EZoneMoodProfile::EmberTower:
			Out.MoodKey = "ember_tower";
			Out.KeyLightRgb = 0xFFD094u;              // warm amber hearth key light
			Out.KeyLightIntensityScale = 1.06f;
			Out.RimLightRgb = 0xFFE2AEu;
			Out.AmbientFillRgb = 0x9C8A78u;
			Out.SkyTintRgb = 0xC8A882u;               // calm twilight amber sky
			Out.GroundBounceRgb = 0x5E4634u;
			Out.SkyIntensity = 0.62f;
			Out.bEnableSkyAtmosphere = true;
			Out.bCalmSkyAtmosphere = true;
			Out.FogColorRgb = 0x7A5842u;              // warm sanctuary hearth mist
			Out.FogDensity = 0.48f;
			Out.FogMaxOpacity = 0.28f;
			Out.VolumetricAlbedoRgb = 0xD8B48Cu;
			Out.VolumetricEmissiveRgb[0] = 0.016f;
			Out.VolumetricEmissiveRgb[1] = 0.009f;
			Out.VolumetricEmissiveRgb[2] = 0.004f;
			Out.VolumetricScatteringDistribution = 0.32f;
			Out.VolumetricExtinctionScale = 1.15f;
			Out.SunVolumetricScattering = 1.35f;
			Out.VignetteAlpha = 0.26f;
			Out.Contrast = 1.02f;
			Out.Saturation = 1.04f;
			Out.PulseHz = 0.f;
			Out.PulseAmplitude = 0.f;
			break;

		case EZoneMoodProfile::Labyrinth:
			Out.MoodKey = "labyrinth";
			Out.KeyLightRgb = 0xA89CE0u;              // cool obsidian-violet key light
			Out.KeyLightIntensityScale = 0.94f;
			Out.RimLightRgb = 0xD6C4FFu;              // high-contrast pale violet rim light
			Out.AmbientFillRgb = 0x585072u;
			Out.SkyTintRgb = 0x5A4882u;
			Out.GroundBounceRgb = 0x262034u;
			Out.SkyIntensity = 0.44f;
			Out.bEnableSkyAtmosphere = false;         // enclosed subterranean obsidian vault
			Out.bCalmSkyAtmosphere = false;
			Out.FogColorRgb = 0x2C1F48u;              // deep obsidian-violet volumetric fog
			Out.FogDensity = 0.88f;
			Out.FogMaxOpacity = 0.48f;
			Out.VolumetricAlbedoRgb = 0x7A62A8u;
			Out.VolumetricEmissiveRgb[0] = 0.012f;
			Out.VolumetricEmissiveRgb[1] = 0.006f;
			Out.VolumetricEmissiveRgb[2] = 0.026f;
			Out.VolumetricScatteringDistribution = 0.48f;
			Out.VolumetricExtinctionScale = 1.65f;
			Out.SunVolumetricScattering = 1.55f;
			Out.VignetteAlpha = 0.48f;
			Out.Contrast = 1.10f;
			Out.Saturation = 1.06f;
			Out.PulseHz = 0.f;
			Out.PulseAmplitude = 0.f;
			Out.TerrainPbrOverride = "LabyrinthObsidian";
			break;

		case EZoneMoodProfile::LabyrinthCursed:
			Out.MoodKey = "labyrinth_cursed";
			Out.KeyLightRgb = 0xE87A72u;              // crimson Blood-Moon key light
			Out.KeyLightIntensityScale = 1.08f;
			Out.RimLightRgb = 0xFF6B6Bu;              // high-contrast pulsing crimson rim
			Out.AmbientFillRgb = 0x6A3A48u;
			Out.SkyTintRgb = 0x882E3Eu;
			Out.GroundBounceRgb = 0x381620u;
			Out.SkyIntensity = 0.48f;
			Out.bEnableSkyAtmosphere = false;
			Out.bCalmSkyAtmosphere = false;
			Out.FogColorRgb = 0x5C1624u;              // crimson Blood-Moon volumetric fog
			Out.FogDensity = 1.05f;
			Out.FogMaxOpacity = 0.56f;
			Out.VolumetricAlbedoRgb = 0xB8485Cu;
			Out.VolumetricEmissiveRgb[0] = 0.034f;
			Out.VolumetricEmissiveRgb[1] = 0.007f;
			Out.VolumetricEmissiveRgb[2] = 0.014f;
			Out.VolumetricScatteringDistribution = 0.62f; // amplified volumetric scattering
			Out.VolumetricExtinctionScale = 2.05f;
			Out.SunVolumetricScattering = 2.15f;
			Out.VignetteAlpha = 0.58f;
			Out.Contrast = 1.16f;
			Out.Saturation = 1.12f;
			Out.PulseHz = 0.55f;                      // pulsing Blood-Moon directional/rim accents
			Out.PulseAmplitude = 0.16f;
			Out.TerrainPbrOverride = "LabyrinthObsidian";
			break;

		case EZoneMoodProfile::Default:
		default:
			Out.MoodKey = "";
			break;
		}
		return Out;
	}

	/**
	 * Evaluates the final atmosphere profile for a zone mood, optional Cursed Floor Modifier tint, and Labyrinth floor
	 * depth (FloorNumber >= 1 adds subtle depth fog/extinction tightening, clamped safely).
	 */
	inline FMoodAtmosphereProfile EvaluateAtmosphere(EZoneMoodProfile Profile, std::string_view CursedModifierId = {},
		int FloorNumber = 1)
	{
		FMoodAtmosphereProfile Out = BaseAtmosphereProfile(Profile);
		if (Profile == EZoneMoodProfile::Default)
		{
			return Out;
		}
		if (Profile == EZoneMoodProfile::Labyrinth || Profile == EZoneMoodProfile::LabyrinthCursed)
		{
			const int DepthSteps = ClampInt(FloorNumber - 1, 0, 12);
			const float DepthAlpha = static_cast<float>(DepthSteps) / 12.f;
			Out.FogDensity *= (1.0f + 0.18f * DepthAlpha);
			Out.VolumetricExtinctionScale *= (1.0f + 0.15f * DepthAlpha);
			Out.VignetteAlpha = ClampFloat(Out.VignetteAlpha + 0.06f * DepthAlpha, 0.f, 0.72f);
		}
		if (Profile == EZoneMoodProfile::LabyrinthCursed)
		{
			if (const FCursedModifierAccent* Mod = FindCursedModifierAccent(CursedModifierId))
			{
				Out.FogColorRgb = BlendHexRgb(Out.FogColorRgb, Mod->AccentRgb, Mod->FogTintWeight);
				Out.VolumetricAlbedoRgb = BlendHexRgb(Out.VolumetricAlbedoRgb, Mod->AccentRgb, Mod->FogTintWeight * 0.85f);
				Out.RimLightRgb = BlendHexRgb(Out.RimLightRgb, Mod->AccentRgb, Mod->RimTintWeight);
				Out.KeyLightRgb = BlendHexRgb(Out.KeyLightRgb, Mod->AccentRgb, Mod->RimTintWeight * 0.45f);
				Out.SkyTintRgb = BlendHexRgb(Out.SkyTintRgb, Mod->AccentRgb, Mod->FogTintWeight * 0.75f);

				float AccentLin[3] = { 0.f, 0.f, 0.f };
				HexToLinearRgb(Mod->AccentRgb, AccentLin);
				for (int C = 0; C < 3; ++C)
				{
					const float Mixed = LerpFloat(Out.VolumetricEmissiveRgb[C], AccentLin[C] * 0.042f, Mod->FogTintWeight);
					Out.VolumetricEmissiveRgb[C] = ClampFloat(Mixed * Mod->EmissiveBoost, 0.f, 0.08f);
				}
				Out.VolumetricScatteringDistribution = ClampFloat(
					Out.VolumetricScatteringDistribution + Mod->ScatteringBoost, 0.1f, 0.85f);
				Out.PulseHz += Mod->PulseHzBoost;
			}
		}
		return Out;
	}

	/** Deterministic pulse multiplier around 1.0 for cursed Blood-Moon directional/rim light animation. */
	inline float EvaluatePulseScale(const FMoodAtmosphereProfile& Profile, double TimeSec)
	{
		if (Profile.PulseHz <= 0.f || Profile.PulseAmplitude <= 0.f)
		{
			return 1.f;
		}
		const double Wave = std::sin(TwoPiRad * static_cast<double>(Profile.PulseHz) * TimeSec);
		return 1.f + Profile.PulseAmplitude * static_cast<float>(Wave);
	}

	// =================================================================================================================
	// Ember Tower 6-Wing Visual Progression (Stage 0 = Ruin, Stage 1 = Restored, Stage 2 = Thriving)
	// =================================================================================================================

	enum class EWingStage : uint8_t
	{
		Ruin = 0,
		Restored = 1,
		Thriving = 2,
	};

	inline constexpr EWingStage ClampWingStage(int Stage)
	{
		if (Stage <= 0)
		{
			return EWingStage::Ruin;
		}
		if (Stage == 1)
		{
			return EWingStage::Restored;
		}
		return EWingStage::Thriving;
	}

	/** Maps a homestead building level (0..5) onto the 3 visual stages: 0 = Ruin, 1..2 = Restored, 3+ = Thriving. */
	inline constexpr EWingStage WingStageFromLevel(int BuildingLevel)
	{
		if (BuildingLevel <= 0)
		{
			return EWingStage::Ruin;
		}
		if (BuildingLevel <= 2)
		{
			return EWingStage::Restored;
		}
		return EWingStage::Thriving;
	}

	struct FEmberTowerWingVisual
	{
		std::string_view WingId;
		EWingStage Stage = EWingStage::Ruin;
		// Pedestal tile coordinates inside Ember Tower's 48x48 sanctuary map (matching fieldNpcs pads)
		double TileX = 24.0;
		double TileY = 24.0;
		double WorldXCm = 2400.0;
		double WorldYCm = 2400.0;
		float YawDeg = 0.f;

		// Candela-calibrated dynamic pedestal light (ELightUnits::Candelas, strictly 30..120 cd)
		uint32_t LightColorRgb = 0xFFAE52u;
		float LightIntensityCd = 36.f;
		float LightRadiusCm = 360.f;
		float LightHeightCm = 135.f;

		// Prop mesh & scale accents with safe fallback chain
		std::string_view PrimaryMeshName;
		std::string_view FallbackMeshName;
		float PropScale = 1.0f;
		float EmissiveStrength = 0.35f;
		std::string_view AmbientVfxRecipe;
	};

	struct FEmberTowerWingBase
	{
		std::string_view WingId;
		double TileX = 24.0;
		double TileY = 24.0;
		float YawDeg = 0.f;
		uint32_t RuinColorRgb = 0x9C5832u;
		uint32_t RestoredColorRgb = 0xFFA448u;
		uint32_t ThrivingColorRgb = 0xFFD272u;
		float RuinCd = 34.f;
		float RestoredCd = 74.f;
		float ThrivingCd = 112.f;
		std::string_view PrimaryMeshName;
		std::string_view FallbackMeshName;
		std::string_view AmbientVfxRecipe;
	};

	inline constexpr size_t EmberTowerWingCount = 6;

	inline constexpr std::array<FEmberTowerWingBase, EmberTowerWingCount> EmberTowerWings = {{
		{
			"herb_garden", 11.5, 25.5, 35.f,
			0x6A7A4Cu, 0x72C868u, 0x9CF084u,
			34.f, 70.f, 108.f,
			"SM_Prop_BoonPedestal", "camp_well", "camp.campfire"
		},
		{
			"pet_house", 36.5, 25.5, 145.f,
			0x5A6E8Cu, 0x6CA8E8u, 0x9AD2FFu,
			34.f, 72.f, 110.f,
			"SM_Prop_BoonPedestal", "camp_well", "camp.torch"
		},
		{
			"gem_workshop", 11.5, 13.5, -35.f,
			0x8A563Cu, 0xF08A38u, 0xFFC25Eu,
			36.f, 78.f, 116.f,
			"SM_Prop_BoonPedestal", "camp_hearth", "camp.campfire"
		},
		{
			"training_ground", 36.5, 13.5, -145.f,
			0x84624Au, 0xE89E52u, 0xFFCE7Au,
			34.f, 72.f, 108.f,
			"SM_Prop_BoonPedestal", "camp_banner", "camp.torch"
		},
		{
			"altar", 24.0, 6.5, 90.f,
			0x8C3838u, 0xF2743Au, 0xFFB85Cu,
			40.f, 84.f, 118.f,
			"SM_Prop_BoonPedestal", "camp_hearth", "camp.campfire"
		},
		{
			"warehouse", 21.5, 37.5, -90.f,
			0x7C6A54u, 0xD8A868u, 0xF8D492u,
			32.f, 66.f, 102.f,
			"SM_Prop_BoonPedestal", "camp_crates", "camp.torch"
		},
	}};

	inline const FEmberTowerWingBase* FindEmberTowerWing(std::string_view WingId)
	{
		for (const FEmberTowerWingBase& Wing : EmberTowerWings)
		{
			if (Wing.WingId == WingId)
			{
				return &Wing;
			}
		}
		return nullptr;
	}

	inline bool ResolveEmberTowerWingVisual(std::string_view WingId, int StageOrIndex, FEmberTowerWingVisual& Out)
	{
		const FEmberTowerWingBase* Base = FindEmberTowerWing(WingId);
		if (Base == nullptr)
		{
			return false;
		}
		const EWingStage Stage = ClampWingStage(StageOrIndex);
		Out.WingId = Base->WingId;
		Out.Stage = Stage;
		Out.TileX = Base->TileX;
		Out.TileY = Base->TileY;
		Out.WorldXCm = Base->TileX * TileSizeCm;
		Out.WorldYCm = Base->TileY * TileSizeCm;
		Out.YawDeg = Base->YawDeg;
		Out.PrimaryMeshName = Base->PrimaryMeshName;
		Out.FallbackMeshName = Base->FallbackMeshName;
		Out.AmbientVfxRecipe = Base->AmbientVfxRecipe;

		switch (Stage)
		{
		case EWingStage::Ruin:
			Out.LightColorRgb = Base->RuinColorRgb;
			Out.LightIntensityCd = ClampFloat(Base->RuinCd, MinWingLightCd, MaxWingLightCd);
			Out.LightRadiusCm = 340.f;
			Out.LightHeightCm = 110.f;
			Out.PropScale = 0.80f;
			Out.EmissiveStrength = 0.25f;
			break;
		case EWingStage::Restored:
			Out.LightColorRgb = Base->RestoredColorRgb;
			Out.LightIntensityCd = ClampFloat(Base->RestoredCd, MinWingLightCd, MaxWingLightCd);
			Out.LightRadiusCm = 490.f;
			Out.LightHeightCm = 140.f;
			Out.PropScale = 1.00f;
			Out.EmissiveStrength = 0.72f;
			break;
		case EWingStage::Thriving:
			Out.LightColorRgb = Base->ThrivingColorRgb;
			Out.LightIntensityCd = ClampFloat(Base->ThrivingCd, MinWingLightCd, MaxWingLightCd);
			Out.LightRadiusCm = 620.f;
			Out.LightHeightCm = 165.f;
			Out.PropScale = 1.18f;
			Out.EmissiveStrength = 1.15f;
			break;
		}
		return true;
	}

	// =================================================================================================================
	// Labyrinth Rift Gate & Boon Pedestal Prop Descriptors (with safe fallback meshes)
	// =================================================================================================================

	struct FLabyrinthPropDescriptor
	{
		std::string_view PropId;
		std::string_view AssetName;
		std::string_view PackagePath;
		std::string_view ManifestGameId;
		std::string_view FallbackGameIds[2];
		std::string_view EngineFallbackMeshPath;
		double DefaultTileX = 24.0;
		double DefaultTileY = 20.0;
		float DefaultScale = 1.0f;
		float OccluderRadiusCm = 90.f;
		float OccluderHeightCm = 240.f;
		uint32_t AccentLightRgb = 0x9C4AF0u;
		float AccentLightCd = 85.f;
		float AccentLightRadiusCm = 540.f;
		float AccentLightHeightCm = 165.f;
		std::string_view NiagaraAssetName;
		std::string_view FallbackVfxRecipe;
	};

	inline constexpr FLabyrinthPropDescriptor LabyrinthRiftGateDescriptor = {
		"labyrinth_rift_gate",
		"SM_Prop_LabyrinthRiftGate",
		"/Game/Abyssfire/Meshes/Props/SM_Prop_LabyrinthRiftGate",
		"prop_labyrinth_rift_gate",
		{ "exit_portal", "camp_banner" },
		"/Engine/BasicShapes/Cylinder.Cylinder",
		24.0,
		20.0,
		1.0f,
		120.f,
		310.f,
		0x9A48F2u,
		92.f,
		580.f,
		180.f,
		"NS_AF_LabyrinthRiftPortal",
		"exit.portal"
	};

	inline constexpr FLabyrinthPropDescriptor BoonPedestalDescriptor = {
		"boon_pedestal",
		"SM_Prop_BoonPedestal",
		"/Game/Abyssfire/Meshes/Props/SM_Prop_BoonPedestal",
		"prop_boon_pedestal",
		{ "camp_hearth", "camp_well" },
		"/Engine/BasicShapes/Cylinder.Cylinder",
		18.0,
		18.0,
		1.0f,
		75.f,
		145.f,
		0xF2B84Au,
		76.f,
		460.f,
		135.f,
		"NS_AF_BoonAcquire",
		"camp.campfire"
	};

	inline const FLabyrinthPropDescriptor* FindLabyrinthPropDescriptor(std::string_view PropId)
	{
		if (PropId == LabyrinthRiftGateDescriptor.PropId || PropId == LabyrinthRiftGateDescriptor.AssetName
			|| PropId == LabyrinthRiftGateDescriptor.ManifestGameId)
		{
			return &LabyrinthRiftGateDescriptor;
		}
		if (PropId == BoonPedestalDescriptor.PropId || PropId == BoonPedestalDescriptor.AssetName
			|| PropId == BoonPedestalDescriptor.ManifestGameId)
		{
			return &BoonPedestalDescriptor;
		}
		return nullptr;
	}
}
