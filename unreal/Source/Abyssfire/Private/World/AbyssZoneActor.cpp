#include "World/AbyssZoneActor.h"

#include "Abyssfire.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstance.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "ProceduralMeshComponent.h"
#include "RHI.h"

#if WITH_EDITOR
#include "MaterialShared.h"
#endif

#include <string>
#include <string_view>

#include "abyss/base/Enums.h"
#include "abyss/base/Json.h"
#include "abyss/data/DataStore.h"
#include "abyss/data/MapData.h"
#include "abyss/data/MonsterData.h"
#include "abyss/quests/QuestSystem.h"
#include "abyss/sim/Snapshot.h"
#include "abyss/world/Grid.h"
#include "abyss/world/MapGen.h"

#include "Framework/AbyssText.h"
#include "Framework/AbyssUnits.h"
#include "World/AbyssArtManifest.h"
#include "World/AbyssAssetLibrary.h"
#include "World/AbyssBreachPresentationRules.h"
#include "World/AbyssChapter1PresentationRules.h"
#include "World/AbyssChapter2PresentationRules.h"
#include "World/AbyssLabyrinthPresentationRules.h"
#include "World/AbyssSetPieces.h"
#include "World/AbyssQualityRules.h"
#include "Vfx/AbyssVfxSystem.h"
#include "World/AbyssSetPieceRules.h"
#include "World/AbyssSubDungeonRules.h"
#include "World/AbyssSubDungeonState.h"
#include "World/AbyssThemeRules.h"
#include "World/AbyssWorldStateRules.h"

static TAutoConsoleVariable<float> CVarAbyssSunScale(
	TEXT("abyss.SunScale"),
	0.55f,
	TEXT("Sun term of the lit ground as a fraction of the pi-lux sun (MPC_AF_Lighting SunScale; ue58-platform.md 6.4 B'): ")
	TEXT("lit ground = base x (N.L x this + ambient). The sun itself is pi lux x SunColor (DECISIONS P11, art pass)."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarAbyssGroundAmbient(
	TEXT("abyss.GroundAmbient"),
	0.55f,
	TEXT("Ambient fill of the lit ground (MPC_AF_Lighting Ambient), so shadowed ground keeps the web's painted-shadow value."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarAbyssExposureBias(
	TEXT("abyss.ExposureBias"),
	0.263f,
	TEXT("Manual exposure bias (EV), applied live. Starts at log2(1.2) (an emissive 1.0 at display white without a tone ")
	TEXT("curve); with abyss.ToneCurve 0.4 recalibrate on the Mac so the T_AF_Palette mid-tones land within +-2/255 (DECISIONS P14)."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarAbyssToneCurve(
	TEXT("abyss.ToneCurve"),
	0.4f,
	TEXT("Post-process ToneCurveAmount on every tier (DECISIONS P14, art pass; 0.6 dulled the white selection rim and the ")
	TEXT("sword highlights in the look-dev). Applied live."),
	ECVF_Default);

static TAutoConsoleVariable<int32> CVarAbyssFog(
	TEXT("abyss.Fog"),
	1,
	TEXT("Zone height fog (DECISIONS P14): 1 = on (zone_moods.json port.fog), 0 = hidden. Applied live."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarAbyssFogScale(
	TEXT("abyss.FogScale"),
	1.f,
	TEXT("Multiplier on the mood's fog density (UE FogDensity = port.fog density / ln 2 x this). Applied live."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarAbyssBloom(
	TEXT("abyss.Bloom"),
	-1.f,
	TEXT("Bloom intensity of the zone post-process on tiers with bloom (threshold 1). < 0 = the art manifest's hero ")
	TEXT("fx.bloom.strength (the reviewed emissive bloom, 0.8), 0.6 when the manifest has none. Applied live."),
	ECVF_Default);

static TAutoConsoleVariable<int32> CVarAbyssFadeGhost(
	TEXT("abyss.FadeGhost"),
	1,
	TEXT("Occlusion fade of the zone dressing (DECISIONS R1). 0 = the masked toon / ink materials dither it on every ")
	TEXT("tier (a pattern that changes every TSR / TAA jitter sample, a fixed screen door without temporal AA). ")
	TEXT("1 = auto (default): dithered under TSR / TAA; otherwise (desktop low FXAA, mobile MSAA) an instance faded by .3 ")
	TEXT("or more is hidden and drawn by a translucent copy (M_AF_Toon_Fade / M_AF_Toon_Foliage_Fade, ink hull hidden). ")
	TEXT("2 = the translucent copy on every tier."),
	ECVF_Default);

#if WITH_EDITOR
// Uncooked runs compile a master on demand when the DDC has no shader map for this RHI ("Preparing Shaders (N)"), and
// UE draws its meshes with the engine default material meanwhile: lit WorldGrid, black where the sun does not reach
// (the zones have no sky light), e.g. the plains grass tufts and berry bushes (M_AF_Toon_Foliage / M_AF_Outline_Foliage).
static TAutoConsoleVariable<int32> CVarAbyssDecorShaderGate(
	TEXT("abyss.DecorShaderGate"),
	1,
	TEXT("Uncooked editor-binary runs only: zone dressing whose material is still compiling for this RHI. 0 = draw it at ")
	TEXT("once (engine default material until the shaders finish), 1 = hide it until its shaders are ready (default), ")
	TEXT("2 = finish those shaders while the zone builds (blocks the game thread). build_content.sh --shaders precompiles ")
	TEXT("every master so nothing waits."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarAbyssDecorShaderGateMaxSec(
	TEXT("abyss.DecorShaderGateMaxSec"),
	60.f,
	TEXT("abyss.DecorShaderGate 1: seconds of frames after the zone build after which still-hidden dressing is shown anyway ")
	TEXT("(each frame counts at most 0.25 s, so the zone-entry compile wait of abyss.WaitForCompilation does not count)."),
	ECVF_Default);
#endif

namespace AbyssZonePrivate
{
	constexpr uint8 TileWater = 3;
	constexpr uint8 TileWall = 4;
	constexpr uint8 TileCampWall = 6;
	constexpr int32 BucketTiles = 8;
	constexpr float DecorFadeTarget = 0.75f;   // alpha .25 (world-map-nav.md 15.6)
	constexpr float WallFadeTarget = 0.55f;    // alpha .45
	constexpr float FadeTimeConstantSec = 0.11f;
	constexpr float ShadowCasterMinHeightCm = 45.f;
	// Low dressing (not an R1 occluder) that can hide ground loot: anything taller than the 30 cm height floor of
	// PlaceArt (berry bush 73 cm, grass tufts 32-38, rocks 37-42, camp props). Lily pads and flat bits stay out.
	constexpr float LootCoverMinHeightCm = 30.5f;
	// Lateral slack of the cylinder occlusion test (walls, low dressing over loot): a character's body half-width along a
	// wall line (stakes / outcrops one tile apart fade without gaps); a ground item's footprint is smaller.
	constexpr double OccluderSlackCm = 25.0;
	constexpr double LootOccluderSlackCm = 12.0;
	// Fade ghosts (abyss.FadeGhost) take over a faded instance from fade .3 (alpha .7) and hand it back below .2 (alpha
	// .8; the gap keeps a fade that hovers around one value from switching every frame): the translucent copy has no ink
	// hull and blends its own overlapping parts (trunk, inner lobes) in triangle order, which reads as a broken mesh while
	// it is nearly opaque. Outside it, i.e. the first ~3 frames of a fade-in and the last ~0.25 s of a fade-out (110 ms
	// approach, snap at .02), the masked instance dithers sparsely (at most 5 of 16 pixels dropped, none below fade 1/32)
	// with its outline.
	constexpr float GhostEnterFade = 0.3f;
	constexpr float GhostLeaveFade = 0.2f;

	// ---- light and look (DECISIONS P10 / P11 / P14, art pass) ----
	// Sun CSM: distance = 1.35 x the live camera distance (2870 cm at the 2125 cm default; the top screen edge's ground is
	// ~26 m away), ONE cascade on desktop and on high-tier mobile (AbyssQualityRules::SunCascades; performance audit F7).
	// Re-fitted when the camera distance moves by more than 2 % (zoom, level-up pulse). UE splits from the near plane
	// (DirectionalLightComponent GetSplitDistance), and at pitch -50 the visible ground lies at 66-90 % of the distance
	// in view depth (1907-2573 cm at the default framing, the same ratio at every zoom): with 2 linear cascades all of
	// it fell in the far one [0.5, 1] x distance (0.55 cm per texel at 4096) while the near one covered the air under
	// the camera, drew next to nothing on screen and still took every zone-sized caster's draw. One cascade is 0.79 cm
	// per texel at 4096; blob and contact shadows seat the feet. The CSM fades over the last 5 % of the distance
	// (SunShadowFadeoutFraction, a property of the light component: there is no console variable for it).
	constexpr float ShadowDistanceScale = 1.35f;
	constexpr float CascadeDistributionExponent = 1.f;
	constexpr float ViewRefitFraction = 0.02f;
	// Shadow acne on the shadow-catcher toon (its fake normal is the key light direction): a little more bias than UE's
	// directional defaults (0.5 / 0.5). Tune on the Mac.
	constexpr float SunShadowBias = 0.6f;
	constexpr float SunShadowSlopeBias = 0.8f;
	constexpr float ContactShadowLength = 0.03f;   // screen-space fraction, desktop balanced / high
	// Height fog: starts 1 m beyond the camera's focus distance (the hero's rows are never fogged), gentle falloff.
	constexpr float FogStartBeyondFocusCm = 100.f;
	constexpr float FogHeightFalloff = 0.2f;
	// zone_moods port.fog density is the look-dev extinction: opacity 1 - 2^(-density x metres / 10) past the start near
	// the ground (plains 0.85 -> 2^(-0.085 per m)). UE's height-fog line integral carries a ln 2 (HeightFogCommon.ush
	// CalculateLineIntegralShared: (1 - exp2(-F)) / F, Taylor log(2) at F -> 0; SceneCore.cpp FogDensity / 1000), so
	// transmittance = exp2(-ln2 x FogDensity / 1000 x cm): FogDensity = density / ln 2.
	constexpr float FogDensityToUE = 1.f / 0.69314718f;
	// Built-in grade at 55 % of the zone mood, +6 % saturation (the art pass's look-dev grade).
	constexpr float GradeMoodFraction = 0.55f;
	constexpr float GradeSaturationBoost = 1.06f;
	constexpr float ToneCurveFallback = 0.4f;
	// SSAO (desktop balanced / high): composited at 0.25 by M_AF_PP_AOComposite.
	constexpr float AOIntensity = 1.f;
	constexpr float AORadiusCm = 80.f;
	constexpr float AOQuality = 50.f;

	/** Unified Dark-Fantasy Atmosphere Profile for Chapters 3-5 (matching Ch1 March & Ch2 Hangwood dark-remake look). */
	struct FLateChapterAtmo
	{
		bool bValid = false;
		uint32 KeyLightRgb = 0xFFFFFFu;
		float KeyLightIntensityScale = 1.f;
		uint32 AmbientFillRgb = 0x808080u;
		uint32 RimLightRgb = 0xFFFFFFu;
		uint32 SkyTintRgb = 0x606060u;
		uint32 GroundBounceRgb = 0x303030u;
		float SkyIntensity = 0.45f;
		uint32 FogColorRgb = 0x202028u;
		float FogDensity = 0.28f;
		float FogMaxOpacity = 0.20f;
		uint32 VolumetricAlbedoRgb = 0x505060u;
		float VolumetricEmissiveRgb[3] = { 0.002f, 0.002f, 0.003f };
		float VolumetricScatteringDistribution = 0.36f;
		float VolumetricExtinctionScale = 0.58f;
		float SunVolumetricScattering = 0.72f;
		float VignetteAlpha = 0.52f;
		float Contrast = 1.14f;
		float Saturation = 0.72f;
	};

	FLateChapterAtmo EvaluateLateChapterAtmo(abyss::MapTheme InTheme)
	{
		FLateChapterAtmo Out;
		if (InTheme == abyss::MapTheme::Mountain)
		{
			// Ch3 Anvil Mountains: grim iron-storm alpine dusk (cold slate shadows, warm forge fire contrast, dark storm mist)
			Out.bValid = true;
			Out.KeyLightRgb = 0x8EA4C0u;
			Out.KeyLightIntensityScale = 0.88f;
			Out.AmbientFillRgb = 0x5E7088u;
			Out.RimLightRgb = 0xAAC8E8u;
			Out.SkyTintRgb = 0x4E627Cu;
			Out.GroundBounceRgb = 0x26303Cu;
			Out.SkyIntensity = 0.44f;
			Out.FogColorRgb = 0x1A2434u;
			Out.FogDensity = 0.28f;
			Out.FogMaxOpacity = 0.20f;
			Out.VolumetricAlbedoRgb = 0x4A627Cu;
			Out.VolumetricEmissiveRgb[0] = 0.0022f;
			Out.VolumetricEmissiveRgb[1] = 0.0032f;
			Out.VolumetricEmissiveRgb[2] = 0.0046f;
			Out.VolumetricScatteringDistribution = 0.36f;
			Out.VolumetricExtinctionScale = 0.58f;
			Out.SunVolumetricScattering = 0.72f;
			Out.VignetteAlpha = 0.54f;
			Out.Contrast = 1.15f;
			Out.Saturation = 0.70f;
		}
		else if (InTheme == abyss::MapTheme::Desert)
		{
			// Ch4 Scorching Desert: brooding burnt-copper blood-dusk wasteland (deep terracotta shadows, smouldering dusk air)
			Out.bValid = true;
			Out.KeyLightRgb = 0xCC9C6Eu;
			Out.KeyLightIntensityScale = 0.94f;
			Out.AmbientFillRgb = 0x6E5442u;
			Out.RimLightRgb = 0xE8B274u;
			Out.SkyTintRgb = 0x6E4A32u;
			Out.GroundBounceRgb = 0x362216u;
			Out.SkyIntensity = 0.46f;
			Out.FogColorRgb = 0x321E14u;
			Out.FogDensity = 0.26f;
			Out.FogMaxOpacity = 0.18f;
			Out.VolumetricAlbedoRgb = 0x6E4C34u;
			Out.VolumetricEmissiveRgb[0] = 0.0036f;
			Out.VolumetricEmissiveRgb[1] = 0.0018f;
			Out.VolumetricEmissiveRgb[2] = 0.0009f;
			Out.VolumetricScatteringDistribution = 0.34f;
			Out.VolumetricExtinctionScale = 0.52f;
			Out.SunVolumetricScattering = 0.70f;
			Out.VignetteAlpha = 0.50f;
			Out.Contrast = 1.14f;
			Out.Saturation = 0.76f;
		}
		else if (InTheme == abyss::MapTheme::Abyss)
		{
			// Ch5 Abyss Rift: oppressive volcanic void eclipse (deep obsidian-violet shadows, ember-crimson mist & rim)
			Out.bValid = true;
			Out.KeyLightRgb = 0xAA7894u;
			Out.KeyLightIntensityScale = 0.86f;
			Out.AmbientFillRgb = 0x523650u;
			Out.RimLightRgb = 0xE86C5Cu;
			Out.SkyTintRgb = 0x522A44u;
			Out.GroundBounceRgb = 0x2A1216u;
			Out.SkyIntensity = 0.42f;
			Out.FogColorRgb = 0x220E1Au;
			Out.FogDensity = 0.32f;
			Out.FogMaxOpacity = 0.22f;
			Out.VolumetricAlbedoRgb = 0x5E2C44u;
			Out.VolumetricEmissiveRgb[0] = 0.0048f;
			Out.VolumetricEmissiveRgb[1] = 0.0016f;
			Out.VolumetricEmissiveRgb[2] = 0.0034f;
			Out.VolumetricScatteringDistribution = 0.42f;
			Out.VolumetricExtinctionScale = 0.68f;
			Out.SunVolumetricScattering = 0.82f;
			Out.VignetteAlpha = 0.58f;
			Out.Contrast = 1.17f;
			Out.Saturation = 0.78f;
		}
		return Out;
	}

	/**
	 * R1 decor occlusion (trees, boulders, tall camp props, story props; world-map-nav.md 15.6: the camera -> target ray
	 * against the prop): does the ray from a target point toward the camera enter the occluder's bounds ellipsoid
	 * (horizontal semi-axis R, vertical semi-axis H / 2, centred H / 2 over its ground point)? Canopies are widest in their
	 * upper half (plains fruit tree: 104-123 cm at 200-260 cm of 318, an 18-33 cm trunk below), which the ellipsoid
	 * follows, as it does boulders; the bounding cylinder with 25 cm slack counted targets beside a prop as covered (third
	 * Mac playtest: a boulder faded for a goblin next to it, whose chest ray passes over the rock), and a half-spheroid
	 * resting on the ground is narrowest where a canopy is widest (goblins half hidden by a crown stayed unfaded).
	 * Along / Lateral: the occluder centre in the target's frame (Along toward the camera), Z0: the
	 * target height over the ellipsoid centre. With s >= 0 the horizontal distance along the ray:
	 * ((Along - s)^2 + Lateral^2) / R^2 + (Z0 + s TanElevation)^2 / Hs^2 <= 1 for some s, a quadratic in s.
	 */
	bool EllipsoidCoversRay(double Along, double Lateral, double Z0, double TanElevation, double RadiusCm, double SemiHeightCm)
	{
		const double InvR2 = 1.0 / FMath::Max(RadiusCm * RadiusCm, 1.0);
		const double InvH2 = 1.0 / FMath::Max(SemiHeightCm * SemiHeightCm, 1.0);
		const double A = InvR2 + TanElevation * TanElevation * InvH2;
		const double B = 2.0 * (Z0 * TanElevation * InvH2 - Along * InvR2);
		const double C = (Along * Along + Lateral * Lateral) * InvR2 + Z0 * Z0 * InvH2 - 1.0;
		const double S = FMath::Max(0.0, -B / (2.0 * A));
		return (A * S + B) * S + C <= 0.0;
	}

	/** The anti-aliasing in use resolves a dither that changes per jitter sample: TAA (2) or TSR (4); FXAA, MSAA, none do not. */
	bool IsTemporalAntiAliasing(bool bMobile)
	{
		const TCHAR* Name = TEXT("r.AntiAliasingMethod");
		if (bMobile)
		{
			Name = TEXT("r.Mobile.AntiAliasing");   // the mobile renderer's own setting (DefaultEngine.ini: 3 = MSAA)
		}
		// Read every frame (RefreshQuality and the console can change it): no frequent-lookup warning.
		const IConsoleVariable* Method = IConsoleManager::Get().FindConsoleVariable(Name, /*bTrackFrequentCalls*/ false);
		const int32 Value = Method != nullptr ? Method->GetInt() : (bMobile ? 3 : 4);
		return Value == 2 || Value == 4;
	}

	// Asset / parameter id from a pattern with exactly one "%s" (e.g. TEXT("decor_%s")). Not FString::Printf: with
	// checked format strings (UE 5.4+, DefaultBuildSettings Latest) the format must be a TCHAR array literal, so a
	// runtime `const TCHAR*` pattern does not compile.
	FName Id(const TCHAR* Pattern, const FString& A)
	{
		return FName(*FString(Pattern).Replace(TEXT("%s"), *A, ESearchCase::CaseSensitive));
	}

	FString ToF(std::string_view Text)
	{
		return AbyssText::ToFString(Text);
	}

	FLinearColor JsonColor(const abyss::JsonValue& Value, const FLinearColor& Fallback)
	{
		if (Value.IsNumber())
		{
			return AbyssWorldUtil::ColorFromRgb(static_cast<uint32>(Value.AsInt64()));
		}
		FLinearColor Parsed;
		if (Value.IsString() && AbyssWorldUtil::ParseHexColor(AbyssText::ToFString(Value.AsString()), Parsed))
		{
			return Parsed;
		}
		return Fallback;
	}

	FIntPoint BucketOf(const FVector& Location)
	{
		return FIntPoint(FMath::FloorToInt32(Location.X / (AbyssUnits::TileUU * BucketTiles)),
			FMath::FloorToInt32(Location.Y / (AbyssUnits::TileUU * BucketTiles)));
	}

	float HashUnit(uint32 Hash)
	{
		return static_cast<float>(Hash & 0xFFFFu) / 65535.f;
	}

	/** Builds primary + deterministic fallback game IDs for map decorations & story props across all 5 chapter themes. */
	void BuildDecorIds(const FString& Type, TArray<FName, TInlineAllocator<8>>& OutIds, float& OutScaleMul)
	{
		OutIds.Reset();
		OutScaleMul = 1.f;
		if (!Type.IsEmpty())
		{
			OutIds.Add(FName(*Type));
			OutIds.Add(Id(TEXT("decor_%s"), Type));
		}
		// Forest (Chapter 2 Hanging Wood — Phase B1 bespoke SM_Foliage_Hangwood_Oak_A/B resolve directly on tree_forest/tree_forest_tall!)
		if (Type == TEXT("tree_forest"))
		{
			OutIds.Add(FName(TEXT("tree")));
		}
		else if (Type == TEXT("tree_forest_tall"))
		{
			OutIds.Add(FName(TEXT("tree")));
			OutIds.Add(FName(TEXT("tree_round")));
		}
		else if (Type == TEXT("fern") || Type == TEXT("dry_shrub") || Type == TEXT("cactus") || Type == TEXT("cactus_barrel"))
		{
			OutIds.Add(FName(TEXT("bush")));
		}
		else if (Type == TEXT("grass_forest") || Type == TEXT("grass_dry") || Type == TEXT("grass_ash"))
		{
			OutIds.Add(FName(TEXT("grass")));
		}
		else if (Type == TEXT("mushroom"))
		{
			OutIds.Add(FName(TEXT("mushroom_red")));
		}
		else if (Type == TEXT("rock_moss") || Type == TEXT("rock_slate") || Type == TEXT("rock_sand")
			|| Type == TEXT("rock_basalt") || Type == TEXT("bones"))
		{
			OutIds.Add(FName(TEXT("rock")));
			OutIds.Add(FName(TEXT("boulder")));
		}
		else if (Type == TEXT("boulder_snow") || Type == TEXT("boulder_sand") || Type == TEXT("boulder_basalt"))
		{
			OutIds.Add(FName(TEXT("boulder")));
			OutIds.Add(FName(TEXT("rock")));
		}
		else if (Type == TEXT("crystal_blue") || Type == TEXT("crystal"))
		{
			OutIds.Add(FName(TEXT("lore_crystal_shard")));
			OutIds.Add(FName(TEXT("rock")));
		}
		else if (Type == TEXT("pine"))
		{
			OutIds.Add(FName(TEXT("tree")));
		}
		else if (Type == TEXT("dead_tree") || Type == TEXT("charred_tree"))
		{
			OutIds.Add(FName(TEXT("tree_round")));
			OutIds.Add(FName(TEXT("tree")));
		}
		// Story landmark sprite types
		else if (Type == TEXT("skeletal_remains"))
		{
			OutIds.Add(FName(TEXT("hangwood_lantern_post")));
			OutIds.Add(FName(TEXT("decor_event_puzzle_rune_pillar")));
			OutIds.Add(FName(TEXT("rock")));
		}
		else if (Type == TEXT("collapsed_pillar") || Type == TEXT("ancient_statue") || Type == TEXT("sand_buried_structure"))
		{
			OutIds.Add(FName(TEXT("decor_ruins")));
		}
		else if (Type == TEXT("ritual_circle"))
		{
			OutIds.Add(FName(TEXT("setpiece_ritual_circle")));
			OutIds.Add(FName(TEXT("decor_broken_altar")));
		}
		else if (Type == TEXT("frozen_corpse"))
		{
			OutIds.Add(FName(TEXT("decor_broken_altar")));
			OutIds.Add(FName(TEXT("boulder")));
		}
	}

	/** Weighted pick from a decor pool by a hash. */
	const std::string* PickWeighted(const std::vector<abyss::WeightedDecor>& Pool, uint32 Hash)
	{
		double Total = 0.0;
		for (const abyss::WeightedDecor& Entry : Pool)
		{
			Total += Entry.weight;
		}
		if (Pool.empty() || Total <= 0.0)
		{
			return nullptr;
		}
		double X = HashUnit(Hash) * Total;
		for (const abyss::WeightedDecor& Entry : Pool)
		{
			X -= Entry.weight;
			if (X <= 0.0)
			{
				return &Entry.type;
			}
		}
		return &Pool.back().type;
	}

#if WITH_EDITOR
	// UMaterialInterface::GetMaterialResource takes the shader platform in recent engines and the feature level in older
	// ones (same shim as UAbyssContentBuildLibrary; own name, unity builds may join both files in one translation unit).
	template <typename MaterialType>
	FMaterialResource* ShaderGateResource(MaterialType* Material)
	{
		if constexpr (requires(MaterialType* M) { M->GetMaterialResource(GMaxRHIShaderPlatform); })
		{
			return Material->GetMaterialResource(GMaxRHIShaderPlatform);
		}
		else
		{
			return Material->GetMaterialResource(GMaxRHIFeatureLevel);
		}
	}

	/** One warning per run when this engine has no shader-map query, so an inactive gate shows up in the log. */
	void WarnShaderGateInactive()
	{
		static bool bWarned = false;
		if (bWarned)
		{
			return;
		}
		bWarned = true;
		UE_LOG(LogAbyss, Warning, TEXT("Shader gate: FMaterial::IsCompilationFinished not found on this engine, so "
			"abyss.DecorShaderGate is inactive (zone dressing draws with the engine default material while its shaders "
			"compile; abyss.WaitForCompilation still waits at zone entry in -game runs)"));
	}

	/** True while the shader map of this material resource is still being compiled (or fetched from the DDC). */
	template <typename ResourceType>
	bool IsShaderMapPending(ResourceType& Resource)
	{
		if constexpr (requires(ResourceType& R) { R.IsCompilationFinished(); })
		{
			return !Resource.IsCompilationFinished();
		}
		else
		{
			WarnShaderGateInactive();   // no query on this engine: the gate never hides anything
			return false;
		}
	}

	/** Material resources of the component's slots still compiling (a parameter-only instance resolves to its master's). */
	void CollectCompilingMaterials(const UInstancedStaticMeshComponent& Component, TArray<FMaterialResource*>& Out)
	{
		const int32 NumMaterials = Component.GetNumMaterials();
		for (int32 Slot = 0; Slot < NumMaterials; ++Slot)
		{
			UMaterialInterface* Material = Component.GetMaterial(Slot);
			FMaterialResource* Resource = Material != nullptr ? ShaderGateResource(Material) : nullptr;
			if (Resource != nullptr && IsShaderMapPending(*Resource))
			{
				Out.AddUnique(Resource);
			}
		}
	}
#endif
}

AAbyssZoneActor::AAbyssZoneActor()
{
#if WITH_EDITOR
	// Ticks (every frame, so dressing appears the frame its shaders are ready) only while the shader gate holds hidden
	// dressing: FlushInstances enables it, UpdateShaderGate disables it. Post-update work: after the tickable sim driver,
	// so when UAbyssWorldBuilder's zone-entry compile wait (abyss.WaitForCompilation) has just finished the shaders, the
	// dressing is shown in that same frame.
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	PrimaryActorTick.bTickEvenWhenPaused = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
#else
	PrimaryActorTick.bCanEverTick = false;
#endif
	SetActorEnableCollision(false);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(SceneRoot);

	TerrainMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Terrain"));
	TerrainMesh->SetupAttachment(SceneRoot);
	TerrainMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	TerrainMesh->SetGenerateOverlapEvents(false);
	TerrainMesh->SetCanEverAffectNavigation(false);
	TerrainMesh->bUseAsyncCooking = false;
	TerrainMesh->SetCastShadow(false);   // the ground receives sun shadows; hills casting is not worth the cost
	// The water sections are translucent and sort by the whole terrain's bounds (the map centre, not the shore): draw
	// them before the other default-priority translucency (the slime shell, R12) and the VFX (1 / 2); the blob
	// shadows (-10) and prop light pools (-5) stay under them.
	TerrainMesh->SetTranslucentSortPriority(-2);

	Sun = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("Sun"));
	Sun->SetupAttachment(SceneRoot);
	Sun->SetMobility(EComponentMobility::Movable);
	Sun->SetCastShadows(true);
	// Lighting channel 0 only (P11): the shadow-catcher toon's fake normal would mis-light under any other light, so a
	// future desktop point light goes on channel 1.
	Sun->SetLightingChannels(/*bChannel0*/ true, /*bChannel1*/ false, /*bChannel2*/ false);
	Sun->SetShadowBias(AbyssZonePrivate::SunShadowBias);
	Sun->SetShadowSlopeBias(AbyssZonePrivate::SunShadowSlopeBias);

	// Movable SkyLight + SkyAtmosphere: supplies specular environment reflections for StylizedPBR metals (0.78..0.90
	// metallic armor/weapons) on every tier and real-time Lumen sky GI on desktop Epic.
	SkyAtmosphere = CreateDefaultSubobject<USkyAtmosphereComponent>(TEXT("SkyAtmosphere"));
	SkyAtmosphere->SetupAttachment(SceneRoot);
	SkyAtmosphere->SetMobility(EComponentMobility::Movable);
	SkyAtmosphere->SetVisibility(false);

	SkyLight = CreateDefaultSubobject<USkyLightComponent>(TEXT("SkyLight"));
	SkyLight->SetupAttachment(SceneRoot);
	SkyLight->SetMobility(EComponentMobility::Movable);
	SkyLight->SourceType = ESkyLightSourceType::SLS_CapturedScene;
	SkyLight->bLowerHemisphereIsBlack = false;
	SkyLight->SetCastShadows(false);
	SkyLight->SetIntensity(0.55f);
	SkyLight->SetRealTimeCapture(false);

	// Height fog of the zone mood (P14), at the zone origin's height; configured by BuildLighting / UpdateView.
	HeightFog = CreateDefaultSubobject<UExponentialHeightFogComponent>(TEXT("HeightFog"));
	HeightFog->SetupAttachment(SceneRoot);
	HeightFog->SetMobility(EComponentMobility::Movable);
	HeightFog->SetRelativeLocation(FVector::ZeroVector);

	PostProcess = CreateDefaultSubobject<UPostProcessComponent>(TEXT("PostProcess"));
	PostProcess->SetupAttachment(SceneRoot);
	PostProcess->bUnbound = true;
	PostProcess->Priority = 0.f;
	PostProcess->BlendWeight = 1.f;
}

// =====================================================================================================================
// Build / clear
// =====================================================================================================================

void AAbyssZoneActor::ClearZone()
{
	for (UInstancedStaticMeshComponent* Component : DecorInstanceComponents)
	{
		if (Component != nullptr)
		{
			Component->DestroyComponent();
		}
	}
	DecorInstanceComponents.Reset();
	for (UInstancedStaticMeshComponent* Ghost : FadeGhostComponents)
	{
		if (Ghost != nullptr)
		{
			Ghost->DestroyComponent();
		}
	}
	FadeGhostComponents.Reset();
	FadeGhosts.Reset();
	for (UStaticMeshComponent* SpecialMesh : SpecialPropMeshes)
	{
		if (SpecialMesh != nullptr)
		{
			SpecialMesh->DestroyComponent();
		}
	}
	SpecialPropMeshes.Reset();
	for (UPointLightComponent* SpecialLight : SpecialPropLights)
	{
		if (SpecialLight != nullptr)
		{
			SpecialLight->DestroyComponent();
		}
	}
	SpecialPropLights.Reset();
	if (EclipseLanternLight != nullptr)
	{
		EclipseLanternLight->DestroyComponent();
		EclipseLanternLight = nullptr;
	}
	for (UPointLightComponent* HearthLight : HearthLights)
	{
		if (HearthLight != nullptr)
		{
			HearthLight->DestroyComponent();
		}
	}
	HearthLights.Reset();
	HearthBaseCandelas.Reset();
	HearthPhaseOffsets.Reset();
	HearthFlickerClockSec = 0.0;
	WingVisualSlots.Reset();
	LabyrinthPropSlots.Reset();
	BreachPropSlots.Reset();
	bBreachStormActive = false;
	BreachStormCenter = FVector::ZeroVector;
	BreachStormRadiusCm = 900.f;
	BreachInstabilityTier = 1;
	BreachProximity = 0.f;
	BreachPulseClockSec = 0.0;
	AppliedBreachPulseScale = 1.f;
	BaseAtmosphereSunColor = FLinearColor::White;
	BaseAtmosphereAmbientFill = FLinearColor(0.55f, 0.55f, 0.6f);
	BaseAtmosphereSunIntensityScale = 1.f;
	BaseAtmosphereVignetteAlpha = 0.f;
	ActiveMoodDominant = abyss::MapTheme::Plains;
	bHasActiveMoodDominant = false;
	bEclipseArenaActive = false;
	EclipseArenaCenter = FVector::ZeroVector;
	EclipseArenaRadiusCm = 1000.f;
	EclipseLanternFocusPos = FVector::ZeroVector;
	EclipseBlendAlpha = 0.f;
	EclipseOutsideFactor = 0.f;
	RootBarrowGateSlot = INDEX_NONE;
	bRootBarrowGateSealed = true;
	ZoneMapId.clear();
	AtmospherePulseClockSec = 0.0;
	AppliedPulseScale = 1.f;
	bFadeGhostMode = false;
	ShaderGatedComponents.Reset();
	SetActorTickEnabled(false);
	ComponentByMesh.Reset();
	PendingInstances.Reset();
	PendingStories.Reset();
	Occluders.Reset();
	OccluderBuckets.Reset();
	StoryInstances.Reset();
	FocusedStory = NAME_None;
	EffectSpots.Reset();
	ExitTiles.Reset();
	SetPieceState.Reset();
	SubDungeonState.Reset();
	ThemeChainNames.Reset();
	MissingArtIds.Reset();
	PlacedArtCount = 0;
	UnresolvedArtCount = 0;
	UnloadedArtCount = 0;
	for (UProceduralMeshComponent* ChunkComp : TerrainChunkMeshes)
	{
		if (ChunkComp != nullptr)
		{
			ChunkComp->DestroyComponent();
		}
	}
	TerrainChunkMeshes.Reset();
	ActiveFadingOccluders.Reset();
	OcclusionCoveringScratch.Reset();
	OcclusionDirtyScratch.Reset();
	OcclusionDirtyGhostsScratch.Reset();
	bSkyCaptured = false;
	bLastSkyUseAtmo = false;
	if (TerrainMesh != nullptr)
	{
		TerrainMesh->ClearAllMeshSections();
	}
	TileTexture = nullptr;
	TerrainMaterial = nullptr;
	WaterMaterial = nullptr;
	AOCompositeMaterial = nullptr;
	Terrain.Reset();
}

void AAbyssZoneActor::BuildZone(const abyss::Snapshot& Snap, const abyss::DataStore& Data, UAbyssAssetLibrary& Assets,
	const FAbyssQualityProfile& Quality)
{
	ClearZone();
	AssetLibrary = &Assets;
	QualityProfile = Quality;
	// Fade ghost masters (abyss.FadeGhost), loaded with the zone so an uncooked run compiles them in the zone-entry wait.
	FadeToonMaster = Assets.LoadMaterial(TEXT("M_AF_Toon_Fade"));
	FadeFoliageMaster = Assets.LoadMaterial(TEXT("M_AF_Toon_Foliage_Fade"));
	const FAbyssArtShading& Shading = Assets.GetManifest().GetShading();
	MeshYawOffsetDeg = Shading.MeshYawOffsetDeg;
	CameraYawDeg = Shading.CameraYawDeg;
	DirToLight = Shading.DirToLight;
	RimColor = Shading.RimColor;
	BaseMoodRimColor = Shading.RimColor;
	BaseWave2RimColor = Shading.RimColor;

	// Emissive bloom strength of the reviewed hero art (manifest fx.bloom; the visor / blade emissive regions).
	ArtBloomStrength = 0.f;
	{
		const FName HeroId(*(FString(TEXT("player_")) + AbyssZonePrivate::ToF(abyss::EnumName(Snap.hero.cls))));
		const FName HeroIds[] = { HeroId };
		if (const FAbyssArtAsset* HeroArt = Assets.GetManifest().ResolveFirst(HeroIds); HeroArt != nullptr && HeroArt->Fx.bHasBloom)
		{
			ArtBloomStrength = HeroArt->Fx.BloomStrength;
		}
	}

	Theme = Snap.zone.theme;
	ThemeName = std::string(abyss::EnumName(Theme));
	ZoneMapId = Snap.zone.mapId;
	if (!AbyssThemeRules::IsLabyrinthZone(ZoneMapId))
	{
		bLabyrinthActive = false;
		bLabyrinthCursed = false;
		LabyrinthCursedModifier = NAME_None;
		LabyrinthFloorNumber = 1;
	}
	else
	{
		bLabyrinthActive = true;
	}
	WallPaintTile = Data.World().mapGen.Theme(Theme).primaryTile;
	// Presentation theme (U1): derived here from the map id, never cached across zones (spawns of the next zone are
	// announced before this build; the world builder resolves their art from the snapshot's map id itself).
	const abyss::MapDef* PresentationMap = Data.FindMap(Snap.zone.mapId);
	const std::string_view PresentationThemeName = AbyssThemeRules::ThemeOf(PresentationMap);
	PresentationTheme = PresentationThemeName.empty() ? NAME_None : FName(*AbyssZonePrivate::ToF(PresentationThemeName));
	// U6: the theme's parent chain (terrain_styles.json themeParents: pit -> march). Art ids resolve through the manifest
	// (it holds the same parents: UAbyssAssetLibrary::SetThemeParents); recipes and the terrain style through this list.
	const abyss::JsonValue* TerrainStyles = Data.RawTable("terrain_styles.json");
	const std::vector<std::string> ThemeChain = AbyssThemeRules::ThemeChain(TerrainStyles, PresentationThemeName);
	ThemeChainNames.Reset();
	for (const std::string& Name : ThemeChain)
	{
		ThemeChainNames.Add(FName(*AbyssZonePrivate::ToF(Name)));
	}
	// The style the floor paints: the first theme of the chain with a terrain style (pit), else the generator theme.
	TerrainThemeName = AbyssThemeRules::StyleThemeName(TerrainStyles, ThemeChain, ThemeName);
	bMoodApplied = false;
	UE_CLOG(AbyssThemeRules::ThemeChainCut(TerrainStyles, PresentationThemeName), LogAbyss, Warning,
		TEXT("Zone %s: the parent chain of theme %s is longer than %d names and was cut - its root's art and floor style are not reached (terrain_styles.json themeParents)"),
		*AbyssText::ToFString(Snap.zone.mapId), *PresentationTheme.ToString(), static_cast<int32>(AbyssThemeRules::MaxThemeChain));
	BeginSubDungeon(Snap, Data);

	BuildLighting(Snap, Data);
	BuildTerrain(Snap, Data);
	BuildWalls(Snap);
	BuildSetPieces(Snap, Data);
	BuildDecorations(Snap, Data);
	BuildCamps(Snap, Data);
	BuildMarkers(Snap, Data);
	BuildSkirt(Data);
	FlushInstances();
	ApplyLampStates();
	ApplyQuality(Quality);
	if (AbyssThemeRules::IsEmberTowerZone(ZoneMapId))
	{
		EnsureEmberTowerDefaultProps();
	}
	UE_LOG(LogAbyss, Log, TEXT("Zone %s built: %d instanced meshes (%d art placed, %d unresolved, %d not loaded), %d occluders, %d effect spots, presentation theme %s"),
		*AbyssText::ToFString(Snap.zone.mapId), DecorInstanceComponents.Num(), PlacedArtCount, UnresolvedArtCount, UnloadedArtCount,
		Occluders.Num(), EffectSpots.Num(), PresentationTheme.IsNone() ? TEXT("none") : *PresentationTheme.ToString());
	if (SubDungeonState.IsValid() && (SubDungeonState->bInside || SubDungeonState->Spec.bValid))
	{
		const FAbyssSubDungeonState& Sub = *SubDungeonState;
		UE_LOG(LogAbyss, Log, TEXT("Zone %s sub-dungeon layer: theme chain %d, %d of %d wall tiles carry a block (themed %d), ")
			TEXT("floor style %s (themed %d), graded %d, %d lamps (%d lit), niche %d with %d marks, entered %s"),
			*AbyssText::ToFString(Snap.zone.mapId), ThemeChainNames.Num(), Sub.WallBlocks, Sub.WallTiles, Sub.bThemedWall ? 1 : 0,
			*AbyssZonePrivate::ToF(TerrainThemeName), Sub.bThemedFloor ? 1 : 0, Sub.Spec.bValid ? 1 : 0, Sub.Lamps.Num(),
			Sub.Cleanse.LampsLit, Sub.bHasNiche ? 1 : 0, Sub.Marks.Num(),
			Sub.Cleanse.Phase == AbyssSubDungeonRules::ECleansePhase::Lit ? TEXT("cleansed") : TEXT("dark"));
	}
	if (MissingArtIds.Num() > 0)
	{
		// A stale Data/assets.json (UAbyssAssetLibrary warns) or an id the art pipeline has not shipped yet.
		TArray<FString> Names;
		for (const FName MissingId : MissingArtIds)
		{
			Names.Add(MissingId.ToString());
		}
		Names.Sort();
		UE_LOG(LogAbyss, Warning, TEXT("Zone %s: %d art placements skipped, no manifest asset for %d ids: %s"),
			*AbyssText::ToFString(Snap.zone.mapId), UnresolvedArtCount, Names.Num(), *FString::Join(Names, TEXT(", ")));
	}
}

FVector AAbyssZoneActor::GroundPoint(double TileX, double TileY) const
{
	const double X = TileX * AbyssUnits::TileUU;
	const double Y = TileY * AbyssUnits::TileUU;
	return FVector(X, Y, Terrain.GetHeight(X, Y));
}

double AAbyssZoneActor::GetGroundHeight(double WorldX, double WorldY) const
{
	return Terrain.GetHeight(WorldX, WorldY);
}

bool AAbyssZoneActor::RaycastGround(const FVector& Origin, const FVector& Direction, FVector& OutHit) const
{
	return Terrain.Raycast(Origin, Direction, 1.0e6, OutHit);
}

// =====================================================================================================================
// Terrain
// =====================================================================================================================

void AAbyssZoneActor::BuildTerrain(const abyss::Snapshot& Snap, const abyss::DataStore& Data)
{
	const abyss::ZoneGrid* Grid = Snap.zone.grid;
	if (Grid == nullptr || Grid->Cols() <= 0 || Grid->Rows() <= 0)
	{
		UE_LOG(LogAbyss, Warning, TEXT("Zone has no grid: terrain skipped"));
		return;
	}
	FAbyssTerrainSettings Settings;
	Settings.SkirtTiles = 26;
	if (QualityProfile.bMobile && QualityProfile.Tier == 0)
	{
		Settings.SkirtTiles = 18;
	}
	if (SubDungeonState.IsValid() && SubDungeonState->bCutFromRock)
	{
		// U6 (3D notes 23 / 24): a hand-authored sub-dungeon - the rock the rooms are cut from and everything beyond the map is void
		// (vertex alpha 0: black), flat (no hills to light) and wide enough for 2.35x overhead camera framing.
		Settings.bVoidRock = true;
		Settings.bEnableRelief = false;
		Settings.SkirtHillCm = 0.f;
		Settings.SkirtTiles = 22;
	}
	else if (bLabyrinthActive || AbyssThemeRules::IsLabyrinthZone(ZoneMapId))
	{
		// Wave 2 (Abyss Labyrinth 2.0): crisp sculpted obsidian arena floor with a subtle central dais and wide skirt for 2.35x zoom.
		Settings.bLabyrinthArena = true;
		Settings.SkirtTiles = 22;
		Settings.SkirtHillCm = 90.f;
		Settings.ReliefScale = 0.25f;
		FAbyssTerrainDais ArenaDais;
		ArenaDais.TileCenter = FVector2D(Grid->Cols() * 0.5, Grid->Rows() * 0.5);
		ArenaDais.RadiusTiles = 4.5f;
		ArenaDais.ElevationCm = 18.f;
		ArenaDais.BlendTiles = 2.5f;
		Settings.DaisPoints.Add(ArenaDais);
	}
	else
	{
		// Populate elevated camp & boss daises so major landmarks sit on sculpted plateaus.
		for (const abyss::Vec2& Camp : Snap.zone.camps)
		{
			FAbyssTerrainDais Dais;
			Dais.TileCenter = FVector2D(Camp.x, Camp.y);
			Dais.RadiusTiles = 3.5f;
			Dais.ElevationCm = 36.f;
			Dais.BlendTiles = 2.5f;
			Settings.DaisPoints.Add(Dais);
		}
		if (const abyss::MapDef* MapDef = Data.FindMap(Snap.zone.mapId))
		{
			for (const abyss::MapSpawnDef& Spawn : MapDef->spawns)
			{
				const abyss::MonsterDef* Monster = Data.FindMonster(Spawn.monsterId);
				if (Monster != nullptr && (Monster->isMiniBoss || Monster->isSubDungeonMiniBoss || !Monster->phases.empty()))
				{
					FAbyssTerrainDais BossDais;
					BossDais.TileCenter = FVector2D(static_cast<double>(Spawn.pos.col), static_cast<double>(Spawn.pos.row));
					BossDais.RadiusTiles = 5.0f;
					BossDais.ElevationCm = 52.f;
					BossDais.BlendTiles = 3.5f;
					Settings.DaisPoints.Add(BossDais);
				}
			}
			for (const abyss::MapRegionDef& Region : MapDef->regions)
			{
				if (Region.radius >= 4.0)
				{
					FAbyssTerrainDais RegionDais;
					RegionDais.TileCenter = FVector2D(static_cast<double>(Region.center.col), static_cast<double>(Region.center.row));
					RegionDais.RadiusTiles = FMath::Clamp(static_cast<float>(Region.radius * 0.45), 3.0f, 7.0f);
					RegionDais.ElevationCm = 46.f;
					RegionDais.BlendTiles = 3.5f;
					Settings.DaisPoints.Add(RegionDais);
				}
			}
		}
	}
	Terrain.Build(*Grid, Settings);

	// Tile-id texture (M_AF_Terrain: TileIds, point sampled, clamped).
	TArray<uint8> Pixels;
	Terrain.BuildTileTexture(Pixels, static_cast<uint8>(WallPaintTile));
	const int32 Cols = Terrain.GetCols();
	const int32 Rows = Terrain.GetRows();
	TileTexture = UTexture2D::CreateTransient(Cols, Rows, PF_B8G8R8A8, FName(TEXT("T_Zone_TileIds")));
	if (TileTexture != nullptr)
	{
		TileTexture->Filter = TF_Nearest;
		TileTexture->SRGB = false;
		TileTexture->CompressionSettings = TC_VectorDisplacementmap;
		TileTexture->AddressX = TA_Clamp;
		TileTexture->AddressY = TA_Clamp;
		TileTexture->NeverStream = true;
		TileTexture->UpdateResource();
		uint8* Copy = new uint8[Pixels.Num()];
		FMemory::Memcpy(Copy, Pixels.GetData(), Pixels.Num());
		FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(0, 0, 0, 0, static_cast<uint32>(Cols), static_cast<uint32>(Rows));
		TileTexture->UpdateTextureRegions(0, 1, Region, static_cast<uint32>(Cols * 4), 4u, Copy,
			[](uint8* SrcData, const FUpdateTextureRegion2D* Regions)
			{
				delete[] SrcData;
				delete Regions;
			});
	}

	UAbyssAssetLibrary* Assets = AssetLibrary.Get();
	FString TerrainMaterialName(TEXT("NONE"));
	FString WaterMaterialName(TEXT("NONE"));
	// The painted ground (WorldContract 3.1): MI_AF_Terrain_<Theme> is M_AF_Terrain_Painted with the theme's art layers
	// and detail atlas bound by the content build (manifest terrain.<theme>). Themes without painted art keep the
	// procedural M_AF_Terrain; both take the same TileIds / Tile<i>* / Water* parameters (ApplyTerrainStyle). A zone with a
	// presentation theme paints that theme (MI_AF_Terrain_March; before the content build made it, the procedural
	// material in the march style colours).
	UMaterialInterface* TerrainBase = nullptr;
	if (Assets != nullptr)
	{
		const std::string_view OverrideSuffix = AbyssThemeRules::TerrainMaterialOverrideName(ZoneMapId, bLabyrinthActive);
		if (!OverrideSuffix.empty())
		{
			const FString OverrideName = FString(TEXT("MI_AF_Terrain_")) + AbyssZonePrivate::ToF(OverrideSuffix);
			if (Assets->DoesAssetExist(FAbyssArtManifest::MakeObjectPath(TEXT("Materials/Instances"), FName(*OverrideName))))
			{
				TerrainBase = Assets->LoadMaterial(*OverrideName);
			}
		}
		if (TerrainBase == nullptr)
		{
			const FString ThemeKey = AbyssZonePrivate::ToF(TerrainThemeName);
			const FString PaintedName = FString(TEXT("MI_AF_Terrain_")) + ThemeKey.Left(1).ToUpper() + ThemeKey.Mid(1);
			if (!ThemeKey.IsEmpty()
				&& Assets->DoesAssetExist(FAbyssArtManifest::MakeObjectPath(TEXT("Materials/Instances"), FName(*PaintedName))))
			{
				TerrainBase = Assets->LoadMaterial(*PaintedName);
			}
		}
		if (TerrainBase == nullptr)
		{
			TerrainBase = Assets->LoadMaterial(TEXT("M_AF_Terrain"));
		}
	}
	if (TerrainBase != nullptr)
	{
		TerrainMaterial = UMaterialInstanceDynamic::Create(TerrainBase, this);
		TerrainMaterialName = TerrainBase->GetName();
		// Chapter 2 Hanging Wood: restore all 5 distinct hand-painted ground layers (leafmould forest floor, root-earth
		// Rope Road paths, wet stone, dark pond water, and Hollow Mill straw yard) over MI_AF_Terrain_HangingWood's 2K
		// PBR normal/ORM/height splat maps so roads, camp yards, and forest floor read distinctly instead of uniform moss.
		if (TerrainMaterial != nullptr && Assets != nullptr && AbyssThemeRules::IsHangingWoodZone(ZoneMapId)
			&& TerrainMaterialName == TEXT("MI_AF_Terrain_HangingWood"))
		{
			auto BindLayer = [this, Assets](const TCHAR* ParamName, const TCHAR* TexName)
			{
				if (UTexture2D* Tex = Assets->LoadTexture(TexName))
				{
					TerrainMaterial->SetTextureParameterValue(FName(ParamName), Tex);
				}
			};
			BindLayer(TEXT("Tile0Layer"), TEXT("T_Terrain_Hangwood_LeafMould_BC"));
			BindLayer(TEXT("Tile1Layer"), TEXT("T_Terrain_Hangwood_RootEarth_BC"));
			BindLayer(TEXT("Tile2Layer"), TEXT("T_Terrain_Hangwood_WetStone_BC"));
			BindLayer(TEXT("Tile3Layer"), TEXT("T_Water_Hangwood_BC"));
			BindLayer(TEXT("Tile5Layer"), TEXT("T_Terrain_Hangwood_Yard_BC"));
			BindLayer(TEXT("Details"), TEXT("T_Terrain_Hangwood_Details_BC"));
		}
	}
	if (SubDungeonState.IsValid())
	{
		// The probe: the floor paints a style of the theme chain (not the generator theme's).
		SubDungeonState->bThemedFloor = !PresentationTheme.IsNone() && TerrainThemeName != ThemeName;
	}
	if (UMaterialInterface* Base = Assets != nullptr ? Assets->LoadMaterial(TEXT("M_AF_Water")) : nullptr)
	{
		WaterMaterial = UMaterialInstanceDynamic::Create(Base, this);
		WaterMaterialName = Base->GetName();
	}
	ApplyTerrainStyle(Data);

	auto BuildProcTangents = [](const FAbyssTerrainMesh& Mesh, TArray<FProcMeshTangent>& Out)
	{
		const int32 Count = Mesh.Vertices.Num();
		Out.Reset(Count);
		const bool bHasTangents = Mesh.TangentX.Num() == Count && Mesh.FlipTangentY.Num() == Count;
		for (int32 Idx = 0; Idx < Count; ++Idx)
		{
			if (bHasTangents)
			{
				Out.Emplace(Mesh.TangentX[Idx], Mesh.FlipTangentY[Idx]);
			}
			else
			{
				Out.Emplace(FVector(1.0, 0.0, 0.0), false);
			}
		}
	};
	TArray<FProcMeshTangent> SectionTangents;
	int32 GroundSections = 0;
	int32 WaterSections = 0;
	for (int32 ChunkY = 0; ChunkY < Terrain.GetNumChunksY(); ++ChunkY)
	{
		for (int32 ChunkX = 0; ChunkX < Terrain.GetNumChunksX(); ++ChunkX)
		{
			FAbyssTerrainMesh Ground;
			FAbyssTerrainMesh Water;
			Terrain.BuildChunkMeshes(ChunkX, ChunkY, Ground, Water);
			if (Ground.IsEmpty() && Water.IsEmpty())
			{
				continue;
			}
			// Give each 32x32 chunk its own UProceduralMeshComponent with tight world bounds so UE's frustum culler
			// skips 75-85% of off-screen ground triangles in both BasePass and CustomDepth.
			UProceduralMeshComponent* ChunkComp = NewObject<UProceduralMeshComponent>(this, NAME_None, RF_Transient);
			ChunkComp->SetupAttachment(SceneRoot);
			ChunkComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			ChunkComp->SetGenerateOverlapEvents(false);
			ChunkComp->SetCanEverAffectNavigation(false);
			ChunkComp->bUseAsyncCooking = false;
			ChunkComp->SetCastShadow(false);
			ChunkComp->SetTranslucentSortPriority(-2);
			ChunkComp->SetRenderCustomDepth(bTerrainAOComposite);
			ChunkComp->RegisterComponent();
			int32 LocalSection = 0;
			if (!Ground.IsEmpty())
			{
				if (GroundSections == 0 && Ground.Triangles.Num() >= 3)
				{
					// UE's front face is (P2 - P0) ^ (P1 - P0); M_AF_Terrain is one-sided, so a down-facing ground is
					// back-face culled from the overhead camera and the world shows the black clear colour.
					const FVector& P0 = Ground.Vertices[Ground.Triangles[0]];
					const FVector FrontNormal = FVector::CrossProduct(Ground.Vertices[Ground.Triangles[2]] - P0,
						Ground.Vertices[Ground.Triangles[1]] - P0);
					UE_CLOG(FrontNormal.Z <= 0.0, LogAbyss, Error,
						TEXT("Terrain triangles face down (front normal %s): the ground is back-face culled"), *FrontNormal.ToString());
				}
				BuildProcTangents(Ground, SectionTangents);
				ChunkComp->CreateMeshSection_LinearColor(LocalSection, Ground.Vertices, Ground.Triangles, Ground.Normals, Ground.UV0,
					Ground.Colors, SectionTangents, /*bCreateCollision*/ false);
				if (TerrainMaterial != nullptr)
				{
					ChunkComp->SetMaterial(LocalSection, TerrainMaterial);
				}
				++LocalSection;
				++GroundSections;
			}
			if (!Water.IsEmpty())
			{
				BuildProcTangents(Water, SectionTangents);
				ChunkComp->CreateMeshSection_LinearColor(LocalSection, Water.Vertices, Water.Triangles, Water.Normals, Water.UV0,
					Water.Colors, SectionTangents, /*bCreateCollision*/ false);
				if (WaterMaterial != nullptr)
				{
					ChunkComp->SetMaterial(LocalSection, WaterMaterial);
				}
				++LocalSection;
				++WaterSections;
			}
			TerrainChunkMeshes.Add(ChunkComp);
		}
	}
	// Without M_AF_Terrain / M_AF_Water (LoadMaterial warns) the sections draw with the engine default material.
	UE_LOG(LogAbyss, Log, TEXT("Terrain %dx%d: %d ground + %d water sections, bounds %s, material %s, water %s, tile ids %s"),
		Cols, Rows, GroundSections, WaterSections, *Terrain.GetWorldBounds().ToString(),
		*TerrainMaterialName, *WaterMaterialName, TileTexture != nullptr ? TEXT("ok") : TEXT("FAILED"));
}

void AAbyssZoneActor::ApplyTerrainStyle(const abyss::DataStore& Data)
{
	using namespace AbyssZonePrivate;
	if (TerrainMaterial != nullptr)
	{
		if (TileTexture != nullptr)
		{
			TerrainMaterial->SetTextureParameterValue(FName(TEXT("TileIds")), TileTexture);
		}
		TerrainMaterial->SetScalarParameterValue(FName(TEXT("MapCols")), static_cast<float>(Terrain.GetCols()));
		TerrainMaterial->SetScalarParameterValue(FName(TEXT("MapRows")), static_cast<float>(Terrain.GetRows()));
		TerrainMaterial->SetScalarParameterValue(FName(TEXT("WallPaintTile")), static_cast<float>(WallPaintTile));
	}
	if (WaterMaterial != nullptr && TileTexture != nullptr)
	{
		WaterMaterial->SetTextureParameterValue(FName(TEXT("TileIds")), TileTexture);
		WaterMaterial->SetScalarParameterValue(FName(TEXT("MapCols")), static_cast<float>(Terrain.GetCols()));
		WaterMaterial->SetScalarParameterValue(FName(TEXT("MapRows")), static_cast<float>(Terrain.GetRows()));
	}

	// terrain_styles.json (raw table): themes.<theme>.ground.<tile>{base, rank, lip, layers[], accents[], liquid{}}.
	const abyss::JsonValue* Styles = Data.RawTable("terrain_styles.json");
	if (Styles == nullptr)
	{
		UE_LOG(LogAbyss, Warning, TEXT("terrain_styles.json not loaded: M_AF_Terrain draws its default tile colours"));
		return;
	}
	// The presentation theme's style (themes.march), else the generator theme's (a theme without a style keeps today's).
	std::string StyleName = TerrainThemeName.empty() ? ThemeName : TerrainThemeName;
	if (!Styles->Get("themes").Get(StyleName).Get("ground").IsObject())
	{
		StyleName = ThemeName;
	}
	const abyss::JsonValue& ThemeStyle = Styles->Get("themes").Get(StyleName);
	const abyss::JsonValue& Ground = ThemeStyle.Get("ground");
	int32 GroundStyles = 0;
	for (const abyss::JsonMember& Member : Ground.Members())
	{
		++GroundStyles;
		const FString Tile = ToF(Member.key);
		const abyss::JsonValue& Style = Member.value;
		const FLinearColor Base = JsonColor(Style.Get("base"), FLinearColor(0.2f, 0.35f, 0.1f));
		FLinearColor PatchA = Base;
		FLinearColor PatchB = Base;
		const abyss::JsonValue& FirstLayer = Style.Get("layers").At(0);
		if (FirstLayer.Get("colors").IsArray())
		{
			PatchA = JsonColor(FirstLayer.Get("colors").At(0), Base);
			PatchB = JsonColor(FirstLayer.Get("colors").At(1), PatchA);
		}
		const bool bHasLip = Style.Has("lip");
		const FLinearColor Lip = bHasLip ? JsonColor(Style.Get("lip"), Base) : FMath::Lerp(Base, FLinearColor(1.f, 0.88f, 0.67f), 0.25f);
		const FLinearColor Accent = JsonColor(Style.Get("accents").At(0), Base);
		if (TerrainMaterial != nullptr)
		{
			TerrainMaterial->SetVectorParameterValue(Id(TEXT("Tile%sBase"), Tile), Base);
			TerrainMaterial->SetVectorParameterValue(Id(TEXT("Tile%sPatchA"), Tile), PatchA);
			TerrainMaterial->SetVectorParameterValue(Id(TEXT("Tile%sPatchB"), Tile), PatchB);
			TerrainMaterial->SetVectorParameterValue(Id(TEXT("Tile%sLip"), Tile), Lip);
			TerrainMaterial->SetVectorParameterValue(Id(TEXT("Tile%sAccent"), Tile), Accent);
			TerrainMaterial->SetScalarParameterValue(Id(TEXT("Tile%sRank"), Tile), static_cast<float>(Style.Get("rank").AsDouble(0.0)));
		}
		const abyss::JsonValue& Liquid = Style.Get("liquid");
		if (Liquid.IsObject())
		{
			const FLinearColor Shallow = JsonColor(Liquid.Get("shallow"), Base);
			const FLinearColor Foam = JsonColor(Liquid.Get("foam"), FLinearColor::White);
			const FLinearColor Bank = JsonColor(Liquid.Get("bank"), Base * 0.6f);
			FLinearColor Wave = FLinearColor::White;
			for (const abyss::JsonValue& Layer : Style.Get("layers").Items())
			{
				if (Layer.Get("kind").AsString() == std::string_view("wave"))
				{
					Wave = JsonColor(Layer.Get("color"), Wave);
				}
			}
			for (UMaterialInstanceDynamic* Material : { TerrainMaterial.Get(), WaterMaterial.Get() })
			{
				if (Material == nullptr)
				{
					continue;
				}
				Material->SetVectorParameterValue(FName(TEXT("WaterBase")), Base);
				Material->SetVectorParameterValue(FName(TEXT("WaterShallow")), Shallow);
				Material->SetVectorParameterValue(FName(TEXT("WaterFoam")), Foam);
				Material->SetVectorParameterValue(FName(TEXT("WaterBank")), Bank);
				Material->SetVectorParameterValue(FName(TEXT("WaterWave")), Wave);
			}
		}
	}
	UE_CLOG(GroundStyles == 0, LogAbyss, Warning, TEXT("terrain_styles.json has no ground styles for theme '%s': "
		"M_AF_Terrain draws its default tile colours"), *ToF(StyleName));
	UE_CLOG(GroundStyles > 0, LogAbyss, Log, TEXT("Terrain style '%s': %d ground tile styles"), *ToF(StyleName), GroundStyles);
}

// =====================================================================================================================
// Instances
// =====================================================================================================================

const FAbyssArtAsset* AAbyssZoneActor::ResolveArt(TConstArrayView<FName> GameIds, uint32 Hash) const
{
	const UAbyssAssetLibrary* Assets = AssetLibrary.Get();
	// U1: `<id>@<theme>` of the whole chain first in a zone with a presentation theme, then today's chain.
	return Assets != nullptr ? Assets->GetManifest().ResolveFirst(GameIds, Hash, PresentationTheme) : nullptr;
}

bool AAbyssZoneActor::PlaceArt(TConstArrayView<FName> GameIds, uint32 Hash, const FVector& Location, float YawDeg, float Scale,
	bool bOccluder, float FadeTarget, FName StoryId, const FAbyssArtAsset** OutArt, FTransform* OutTransform)
{
	return PlaceResolvedArt(ResolveArt(GameIds, Hash), GameIds, Hash, Location, YawDeg, Scale, bOccluder, FadeTarget, StoryId, OutArt,
		OutTransform);
}

bool AAbyssZoneActor::PlaceResolvedArt(const FAbyssArtAsset* Art, TConstArrayView<FName> GameIds, uint32 Hash, const FVector& Location,
	float YawDeg, float Scale, bool bOccluder, float FadeTarget, FName StoryId, const FAbyssArtAsset** OutArt, FTransform* OutTransform)
{
	UAbyssAssetLibrary* Assets = AssetLibrary.Get();
	if (Art == nullptr || Assets == nullptr)
	{
		++UnresolvedArtCount;
		if (GameIds.Num() > 0)
		{
			MissingArtIds.Add(GameIds[0]);
		}
		return false;
	}
	UStaticMesh* Mesh = Art->IsSkeletal() ? nullptr : Assets->LoadStaticMesh(*Art);
	if (Mesh == nullptr)
	{
		++UnloadedArtCount;   // LoadStaticMesh logs the missing path once
		return false;
	}
	++PlacedArtCount;
	const float FinalScale = FMath::Max(0.05f, Scale * Art->Scale);
	const FTransform Transform(FRotator(0.f, YawDeg, 0.f), Location, FVector(FinalScale));
	if (OutArt != nullptr)
	{
		*OutArt = Art;
	}
	if (OutTransform != nullptr)
	{
		*OutTransform = Transform;
	}
	const FBox Bounds = Art->BoundsCm.IsValid ? Art->BoundsCm : Mesh->GetBoundingBox();
	const FVector Extent = Bounds.GetExtent() * FinalScale;
	// R1 occlusion radius: the bounds (the camp tents' canvas-width override went with the tents, DECISIONS W11 / R1).
	const float Radius = static_cast<float>(FMath::Max(Extent.X, Extent.Y));
	const float Height = static_cast<float>(Bounds.Max.Z * FinalScale);
	return AddInstance(Mesh, Transform, AbyssZonePrivate::HashUnit(Hash >> 3), bOccluder, FadeTarget, FMath::Max(25.f, Radius),
		FMath::Max(30.f, Height), StoryId);
}

bool AAbyssZoneActor::AddInstance(UStaticMesh* Mesh, const FTransform& Transform, float RandomValue, bool bOccluder,
	float FadeTarget, float RadiusCm, float HeightCm, FName StoryId)
{
	using namespace AbyssZonePrivate;
	if (Mesh == nullptr)
	{
		return false;
	}
	FInstanceBatch& Batch = PendingInstances.FindOrAdd(Mesh);
	const int32 InstanceIndex = Batch.Transforms.Add(Transform);
	Batch.CustomData.Append({ 0.f, RandomValue, 0.f });
	int32 OccluderIndex = INDEX_NONE;
	// Low dressing inside the map can hide ground loot: it fades for loot targets only (UpdateOcclusion).
	const FVector InstanceLocation = Transform.GetLocation();
	const double TileCm = AbyssUnits::TileUU;
	const bool bInsideMap = InstanceLocation.X > -TileCm && InstanceLocation.Y > -TileCm
		&& InstanceLocation.X < Terrain.GetCols() * TileCm && InstanceLocation.Y < Terrain.GetRows() * TileCm;
	const bool bLootCover = !bOccluder && bInsideMap && HeightCm > LootCoverMinHeightCm;
	if (bOccluder || bLootCover)
	{
		FOccluder& Occluder = Occluders.AddDefaulted_GetRef();
		Occluder.Instance = InstanceIndex;   // component resolved in FlushInstances
		Occluder.Location = InstanceLocation;
		Occluder.Transform = Transform;
		Occluder.RandomValue = RandomValue;
		Occluder.RadiusCm = RadiusCm;
		Occluder.HeightCm = HeightCm;
		Occluder.FadeTarget = FadeTarget > 0.f ? FadeTarget : DecorFadeTarget;
		Occluder.bLootOnly = bLootCover;
		// Walls, palisade stakes and camp gates (placed with WallFadeTarget) keep the cylinder test with slack, so a wall
		// line fades without gaps; the other R1 dressing is tested against its bounds ellipsoid (EllipsoidCoversRay).
		Occluder.bEllipsoid = bOccluder && Occluder.FadeTarget != WallFadeTarget;
		OccluderIndex = Occluders.Num() - 1;
		OccluderBuckets.FindOrAdd(BucketOf(Occluder.Location)).Add(OccluderIndex);
	}
	Batch.OccluderSlots.Add(OccluderIndex);
	if (!StoryId.IsNone())
	{
		// The component exists only after FlushInstances: remember the mesh, resolve there.
		PendingStories.Add(FPendingStory{ StoryId, Mesh, InstanceIndex });
	}
	return true;
}

void AAbyssZoneActor::FlushInstances()
{
	using namespace AbyssZonePrivate;
	TSet<TObjectPtr<UStaticMesh>> StoryMeshes;
	for (const FPendingStory& Story : PendingStories)
	{
		StoryMeshes.Add(Story.Mesh);
	}
	for (TPair<TObjectPtr<UStaticMesh>, FInstanceBatch>& Pair : PendingInstances)
	{
		UStaticMesh* Mesh = Pair.Key.Get();
		FInstanceBatch& Batch = Pair.Value;
		if (Mesh == nullptr || Batch.Transforms.Num() == 0)
		{
			continue;
		}
		// HISM builds a cluster BVH for automatic frustum culling and per-cluster LOD switching across the entire zone.
		UHierarchicalInstancedStaticMeshComponent* Component = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
		Component->SetStaticMesh(Mesh);
		const bool bNeedsDynamicUpdate = (Batch.OccluderSlots.Num() > 0) || StoryMeshes.Contains(Mesh);
		// Non-occluder, non-story scenery stays Static so Virtual Shadow Maps cache its shadows in static pages.
		Component->SetMobility(bNeedsDynamicUpdate ? EComponentMobility::Movable : EComponentMobility::Static);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetGenerateOverlapEvents(false);
		Component->SetCanEverAffectNavigation(false);
		Component->SetNumCustomDataFloats(AbyssDecorIcd::Count);
		const float MeshHeight = static_cast<float>(Mesh->GetBoundingBox().Max.Z);
		Component->SetCastShadow(MeshHeight >= ShadowCasterMinHeightCm);
		if (!bNeedsDynamicUpdate && MeshHeight < 65.f)
		{
			// Cull tiny grass tufts, pebbles and ground scatter beyond camera reach.
			Component->SetCullDistances(2800, 4200);
		}
		Component->SetupAttachment(SceneRoot);
		// Hidden before registering, so no proxy is ever drawn with the default material (UpdateShaderGate shows it).
		const bool bShaderGated = GateUntilShadersReady(*Component);
		if (bShaderGated)
		{
			Component->SetVisibility(false);
		}
		Component->RegisterComponent();
		Component->AddInstances(Batch.Transforms, /*bShouldReturnIndices*/ false, /*bWorldSpace*/ true);
		for (int32 Index = 0; Index < Batch.Transforms.Num(); ++Index)
		{
			Component->SetCustomData(Index,
				TArrayView<const float>(Batch.CustomData.GetData() + Index * AbyssDecorIcd::Count, AbyssDecorIcd::Count),
				/*bMarkRenderStateDirty*/ false);
		}
		Component->MarkRenderStateDirty();
		const int32 ComponentIndex = DecorInstanceComponents.Add(Component);
		FadeGhostComponents.AddDefaulted();   // null until the first ghosted fade (GetFadeGhost)
		FadeGhosts.AddDefaulted();
		ComponentByMesh.Add(Mesh, ComponentIndex);
		if (bShaderGated)
		{
			ShaderGatedComponents.Add(ComponentIndex);
		}
		for (int32 Index = 0; Index < Batch.OccluderSlots.Num(); ++Index)
		{
			if (Occluders.IsValidIndex(Batch.OccluderSlots[Index]))
			{
				Occluders[Batch.OccluderSlots[Index]].Component = ComponentIndex;
			}
		}
	}
	for (const FPendingStory& Story : PendingStories)
	{
		if (const int32* ComponentIndex = ComponentByMesh.Find(Story.Mesh))
		{
			StoryInstances.Add(Story.Id, TPair<int32, int32>(*ComponentIndex, Story.Instance));
		}
	}
	PendingStories.Reset();
	PendingInstances.Reset();
	if (ShaderGatedComponents.Num() > 0)
	{
		ShaderGateStartSec = ShaderGateLastSec = FPlatformTime::Seconds();
		ShaderGateWaitedSec = 0.0;
		UE_LOG(LogAbyss, Log, TEXT("Shader gate: %d of %d instanced meshes hidden until their materials finish compiling for "
			"this RHI (uncooked run; Scripts/build_content.sh --shaders precompiles the masters, abyss.DecorShaderGate 0 "
			"draws them at once)"), ShaderGatedComponents.Num(), DecorInstanceComponents.Num());
		SetActorTickEnabled(true);
	}
}

// =====================================================================================================================
// Shader gate (uncooked runs)
// =====================================================================================================================

bool AAbyssZoneActor::GateUntilShadersReady(const UInstancedStaticMeshComponent& Component)
{
#if WITH_EDITOR
	using namespace AbyssZonePrivate;
	const int32 Mode = CVarAbyssDecorShaderGate.GetValueOnGameThread();
	if (Mode <= 0)
	{
		return false;
	}
	TArray<FMaterialResource*> Compiling;
	CollectCompilingMaterials(Component, Compiling);
	if (Compiling.Num() == 0)
	{
		return false;
	}
	if (Mode >= 2)
	{
		for (FMaterialResource* Resource : Compiling)
		{
			Resource->FinishCompilation();   // blocks until this shader map is compiled and applied
		}
		return false;
	}
	return true;
#else
	(void)Component;
	return false;
#endif
}

void AAbyssZoneActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateShaderGate();
}

void AAbyssZoneActor::UpdateShaderGate()
{
#if WITH_EDITOR
	using namespace AbyssZonePrivate;
	// The timeout counts the frames the gate waits through, not wall time: a frame longer than 0.25 s counts 0.25 s.
	// The zone-entry compile wait (abyss.WaitForCompilation) blocks the game thread between FlushInstances and this
	// tick, possibly for longer than the timeout, and must not time the gate out by itself.
	const double NowSec = FPlatformTime::Seconds();
	ShaderGateWaitedSec += FMath::Clamp(NowSec - ShaderGateLastSec, 0.0, 0.25);
	ShaderGateLastSec = NowSec;
	const bool bTimedOut = ShaderGateWaitedSec >= static_cast<double>(CVarAbyssDecorShaderGateMaxSec.GetValueOnGameThread());
	const bool bGateOff = CVarAbyssDecorShaderGate.GetValueOnGameThread() <= 0;
	int32 ShownCompiling = 0;
	TArray<FMaterialResource*> Compiling;
	for (int32 Pending = ShaderGatedComponents.Num() - 1; Pending >= 0; --Pending)
	{
		const int32 ComponentIndex = ShaderGatedComponents[Pending];
		UInstancedStaticMeshComponent* Component =
			DecorInstanceComponents.IsValidIndex(ComponentIndex) ? DecorInstanceComponents[ComponentIndex].Get() : nullptr;
		if (Component != nullptr && !bGateOff)
		{
			// Checked after the timeout too: only a component that is really still compiling is shown with the
			// engine default material (and counted in the warning).
			Compiling.Reset();
			CollectCompilingMaterials(*Component, Compiling);
			if (Compiling.Num() > 0)
			{
				if (!bTimedOut)
				{
					continue;
				}
				++ShownCompiling;
			}
		}
		if (Component != nullptr)
		{
			Component->SetVisibility(true);
		}
		ShaderGatedComponents.RemoveAtSwap(Pending, 1, EAllowShrinking::No);
	}
	if (ShaderGatedComponents.Num() == 0)
	{
		SetActorTickEnabled(false);
		const double WallSec = NowSec - ShaderGateStartSec;
		UE_CLOG(ShownCompiling == 0, LogAbyss, Log, TEXT("Shader gate: zone dressing shown after %.1f s"), WallSec);
		UE_CLOG(ShownCompiling > 0, LogAbyss, Warning, TEXT("Shader gate: %d instanced meshes still compiling after %.0f s "
			"of frames (%.0f s since the zone build), shown with the engine default material until their shaders finish "
			"(abyss.DecorShaderGateMaxSec)"), ShownCompiling, ShaderGateWaitedSec, WallSec);
	}
#else
	ShaderGatedComponents.Reset();
	SetActorTickEnabled(false);
#endif
}

// =====================================================================================================================
// Walls, palisades, decorations, camps, markers, skirt
// =====================================================================================================================

void AAbyssZoneActor::BuildWalls(const abyss::Snapshot& Snap)
{
	using namespace AbyssZonePrivate;
	const abyss::ZoneGrid* Grid = Snap.zone.grid;
	if (Grid == nullptr)
	{
		return;
	}
	for (const abyss::WorldMarkerView& Marker : Snap.markers)
	{
		if (Marker.kind == abyss::MarkerKind::Exit)
		{
			ExitTiles.Add(FIntPoint(FMath::RoundToInt32(Marker.pos.x), FMath::RoundToInt32(Marker.pos.y)));
		}
	}
	auto NearExit = [this](int32 Col, int32 Row)
	{
		for (const FIntPoint& Exit : ExitTiles)
		{
			if (FMath::Abs(Exit.X - Col) <= 1 && FMath::Abs(Exit.Y - Row) <= 1)
			{
				return true;
			}
		}
		return false;
	};
	const FString ThemeText = ToF(ThemeName);
	// U6 (AbyssSubDungeonRules): inside a hand-authored sub-dungeon (CutFromRock) only a wall tile that touches an open
	// tile carries a block (the rooms are cut out of solid rock; the rest is void terrain), and a block whose art says
	// placement.yawStepDeg (the crypt blocks abut face to face) turns in those steps. The surface and the generated
	// caves keep every outcrop and its hashed yaw.
	const bool bInsideSubDungeon = SubDungeonState.IsValid() && SubDungeonState->bCutFromRock;
	TArray<FName, TInlineAllocator<6>> OutcropIds;
	OutcropIds.Add(Id(TEXT("outcrop_%s"), ThemeText));
	OutcropIds.Add(Id(TEXT("wall_%s"), ThemeText));
	if (bInsideSubDungeon)
	{
		OutcropIds.Add(FName(TEXT("wall_pit")));
	}
	OutcropIds.Add(FName(TEXT("outcrop")));
	OutcropIds.Add(FName(TEXT("wall")));
	OutcropIds.Add(FName(TEXT("outcrop_plains")));
	const FName StakeIds[] = { Id(TEXT("palisade_%s"), ThemeText), FName(TEXT("palisade")), FName(TEXT("camp_wall")),
		FName(TEXT("palisade_plains")) };
	auto IsCampWall = [Grid](int32 Col, int32 Row)
	{
		return Grid->InBounds(Col, Row) && Grid->Tile(Col, Row) == abyss::TileType::CampWall;
	};
	auto IsWallTile = [Grid](int32 Col, int32 Row)
	{
		const abyss::TileType Tile = Grid->Tile(Col, Row);
		return Tile == abyss::TileType::Wall || Tile == abyss::TileType::CampWall;
	};
	const bool bForestCanopyWalls = !bInsideSubDungeon && Theme == abyss::MapTheme::Forest;
	const bool bMountainAlpineWalls = !bInsideSubDungeon && Theme == abyss::MapTheme::Mountain;
	const bool bDesertMesaWalls = !bInsideSubDungeon && Theme == abyss::MapTheme::Desert;
	const bool bAbyssVolcanicWalls = !bInsideSubDungeon && Theme == abyss::MapTheme::Abyss;
	const bool bRootBarrowCrypt = bInsideSubDungeon && AbyssThemeRules::IsRootBarrowZone(ZoneMapId);
	const FName ForestWallTreeIds[] = { FName(TEXT("tree_forest")), FName(TEXT("tree_forest_tall")),
		FName(TEXT("tree")), FName(TEXT("tree_round")) };
	const FName MountainWallPineIds[] = { FName(TEXT("pine")), FName(TEXT("tree")) };
	const FName DesertWallCactusIds[] = { FName(TEXT("cactus")), FName(TEXT("bush")) };
	const FName AbyssWallCharredIds[] = { FName(TEXT("charred_tree")), FName(TEXT("crystal")) };
	const FName BarrowPillarIds[] = { FName(TEXT("barrow_root_pillar")) };

	for (int32 Row = 0; Row < Grid->Rows(); ++Row)
	{
		for (int32 Col = 0; Col < Grid->Cols(); ++Col)
		{
			const abyss::TileType Type = Grid->Tile(Col, Row);
			if (Type == abyss::TileType::Wall)
			{
				if (SubDungeonState.IsValid())
				{
					++SubDungeonState->WallTiles;
				}
				if (NearExit(Col, Row))
				{
					continue;   // the exit gate / portal stands there (world-map-nav.md 15.2)
				}
				if (!AbyssSubDungeonRules::BuildsWallBlock(bInsideSubDungeon,
						bInsideSubDungeon && AbyssSubDungeonRules::WallTouchesOpen(Grid->Cols(), Grid->Rows(), Col, Row, IsWallTile)))
				{
					continue;   // deep rock: no block, void terrain
				}
				// Variant v = tileHash(c, r, 3) % variants (the manifest sorts the variants by name: V0..V5). The art is
				// resolved once per tile (its yaw step decides the yaw) and handed to the placement.
				const uint32 Hash = AbyssWorldUtil::TileHash(Col, Row, 3);
				const FAbyssArtAsset* WallArt = ResolveArt(OutcropIds, Hash);
				const float Yaw = AbyssSubDungeonRules::WallYawDeg(Hash, WallArt != nullptr ? WallArt->YawStepDeg : 0.f);
				const FVector WallLoc = GroundPoint(Col, Row);
				if (PlaceResolvedArt(WallArt, OutcropIds, Hash, WallLoc, Yaw, 1.f, /*bOccluder*/ true, WallFadeTarget)
					&& SubDungeonState.IsValid())
				{
					++SubDungeonState->WallBlocks;
					// The probe: the block is art of the theme chain (`outcrop_<theme>@pit`), not the plain outcrop's.
					SubDungeonState->bThemedWall = SubDungeonState->bThemedWall
						|| (!PresentationTheme.IsNone() && WallArt != nullptr && !WallArt->GameIds.Contains(OutcropIds[0]));
				}
				// In Hanging Wood / forest zones, dress forest barrier walls with bespoke rope-draped Moon-Oak canopies
				// so the 17% wall clusters read as dense ancient woods overhanging the paths instead of bare rock ledges.
				if (bForestCanopyWalls && (Hash % 5u < 3u))
				{
					const float TreeScale = 0.92f + 0.30f * HashUnit(Hash >> 9);
					const float TreeYaw = static_cast<float>((Hash >> 4) % 360u);
					const double Jx = (HashUnit(Hash >> 12) - 0.5) * 0.25;
					const double Jy = (HashUnit(Hash >> 16) - 0.5) * 0.25;
					const FName PickedWallTree[] = {
						(Hash & 1u) != 0u ? FName(TEXT("tree_forest_tall")) : FName(TEXT("tree_forest")),
						FName(TEXT("tree")),
					};
					PlaceArt(PickedWallTree, Hash >> 2, GroundPoint(Col + Jx, Row + Jy), TreeYaw, TreeScale,
						/*bOccluder*/ true, WallFadeTarget);
				}
				else if (bMountainAlpineWalls && (Hash % 7u == 0u))
				{
					// Phase B2: dot alpine slate ridges with wind-bent snow pines for vertical silhouette contrast.
					const float PineScale = 0.85f + 0.30f * HashUnit(Hash >> 9);
					const float PineYaw = static_cast<float>((Hash >> 4) % 360u);
					const double Jx = (HashUnit(Hash >> 12) - 0.5) * 0.25;
					const double Jy = (HashUnit(Hash >> 16) - 0.5) * 0.25;
					PlaceArt(MountainWallPineIds, Hash >> 2, GroundPoint(Col + Jx, Row + Jy), PineYaw, PineScale,
						/*bOccluder*/ true, WallFadeTarget);
				}
				else if (bDesertMesaWalls && (Hash % 9u == 0u))
				{
					// Phase B3: frame sandstone canyon ledges with occasional saguaro cactus clusters.
					const float CacScale = 0.85f + 0.30f * HashUnit(Hash >> 9);
					const float CacYaw = static_cast<float>((Hash >> 4) % 360u);
					const double Jx = (HashUnit(Hash >> 12) - 0.5) * 0.25;
					const double Jy = (HashUnit(Hash >> 16) - 0.5) * 0.25;
					PlaceArt(DesertWallCactusIds, Hash >> 2, GroundPoint(Col + Jx, Row + Jy), CacYaw, CacScale,
						/*bOccluder*/ true, WallFadeTarget);
				}
				else if (bAbyssVolcanicWalls && (Hash % 8u == 0u))
				{
					// Phase B4: accent volcanic basalt ridges with charred ember trees & levitating void crystal clusters.
					const float AbScale = 0.88f + 0.28f * HashUnit(Hash >> 9);
					const float AbYaw = static_cast<float>((Hash >> 4) % 360u);
					const double Jx = (HashUnit(Hash >> 12) - 0.5) * 0.25;
					const double Jy = (HashUnit(Hash >> 16) - 0.5) * 0.25;
					const FName PickedAbyss[] = {
						(Hash & 1u) != 0u ? FName(TEXT("charred_tree")) : FName(TEXT("crystal")),
						FName(TEXT("charred_tree")),
					};
					PlaceArt(PickedAbyss, Hash >> 2, GroundPoint(Col + Jx, Row + Jy), AbYaw, AbScale,
						/*bOccluder*/ true, WallFadeTarget);
				}
				else if (bRootBarrowCrypt && (Hash % 6u == 0u))
				{
					// Phase B1: line Root Barrow crypt walls with root-strangled Well-Ring stone pillars.
					PlaceArt(BarrowPillarIds, Hash >> 3, WallLoc, Yaw, 1.0f, /*bOccluder*/ true, WallFadeTarget);
				}
			}
			else if (Type == abyss::TileType::CampWall)
			{
				// Centre stake + stakes at 0.2 and 0.4 of the line toward every camp-wall neighbour (OutcropPainter mask).
				const FIntPoint Neighbours[] = { FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1) };
				TArray<FVector2D, TInlineAllocator<9>> Spots;
				Spots.Add(FVector2D(Col, Row));
				for (const FIntPoint& D : Neighbours)
				{
					if (IsCampWall(Col + D.X, Row + D.Y))
					{
						Spots.Add(FVector2D(Col + D.X * 0.2, Row + D.Y * 0.2));
						Spots.Add(FVector2D(Col + D.X * 0.4, Row + D.Y * 0.4));
					}
				}
				for (int32 Index = 0; Index < Spots.Num(); ++Index)
				{
					const uint32 Hash = AbyssWorldUtil::TileHash(Col * 5 + Index, Row, 17);
					const float Yaw = static_cast<float>(Hash % 360u);
					PlaceArt(StakeIds, Hash, GroundPoint(Spots[Index].X, Spots[Index].Y), Yaw, 1.f, /*bOccluder*/ true, WallFadeTarget);
				}
			}
			else if (Type == abyss::TileType::Water)
			{
				// Lily pads / marsh reeds on ~1 in 6 water tiles (art-inventory-ch1.md 6.1), floating on the surface.
				const uint32 Hash = AbyssWorldUtil::TileHash(Col, Row, 13);
				if (Hash % 6u == 0u)
				{
					const FName PadIds[] = { Id(TEXT("lily_pad_%s"), ThemeText), FName(TEXT("decor_lily_pad")),
						FName(TEXT("lily_pad")), FName(TEXT("lily_pad_plains")) };
					FVector Location = AbyssUnits::TileToWorld(abyss::Vec2(Col + (HashUnit(Hash >> 4) - 0.5f) * 0.4f,
						Row + (HashUnit(Hash >> 9) - 0.5f) * 0.4f));
					Location.Z = Terrain.GetSettings().WaterSurfaceCm + 0.5f;
					PlaceArt(PadIds, Hash, Location, static_cast<float>(Hash % 360u), 0.9f + 0.2f * HashUnit(Hash >> 13), false, 0.f);
				}
			}
		}
	}

	// Gate posts at the 2-tile gate of every camp (optional asset, art-inventory-ch1.md 6.3).
	const FName GateIds[] = { Id(TEXT("palisade_gate_%s"), ThemeText), FName(TEXT("palisade_gate")),
		FName(TEXT("palisade_gate_plains")) };
	if (ResolveArt(GateIds, 0) != nullptr)
	{
		for (const abyss::Vec2& Camp : Snap.zone.camps)
		{
			const double GateRow = Camp.y - 5.0;
			PlaceArt(GateIds, 1, GroundPoint(Camp.x - 1.5, GateRow), MeshYawOffsetDeg + 90.f, 1.f, true, WallFadeTarget);
			PlaceArt(GateIds, 2, GroundPoint(Camp.x + 0.5, GateRow), MeshYawOffsetDeg + 90.f, 1.f, true, WallFadeTarget);
		}
	}
}

void AAbyssZoneActor::BuildDecorations(const abyss::Snapshot& Snap, const abyss::DataStore& Data)
{
	using namespace AbyssZonePrivate;
	const abyss::ZoneGrid* Grid = Snap.zone.grid;
	if (Grid == nullptr)
	{
		return;
	}
	const abyss::MapThemeDef& ThemeDef = Data.World().mapGen.Theme(Theme);
	for (const abyss::Decoration& Decor : Grid->Decorations())
	{
		const FString Type = ToF(Decor.type);
		TArray<FName, TInlineAllocator<8>> Ids;
		float ScaleMul = 1.f;
		BuildDecorIds(Type, Ids, ScaleMul);
		const int32 Col = FMath::RoundToInt32(Decor.col);
		const int32 Row = FMath::RoundToInt32(Decor.row);
		// U4: no grass, flowers or bushes through a set piece (a cottage floor, the dais, the bridge's ditch bed); a
		// blocking decoration stays (the core blocks its tile, and CoreTests keeps every piece off them).
		if (SetPieceState.IsValid() && AbyssSetPieceRules::HidesDecoration(SetPieceState->Spots, abyss::TilePos(Col, Row), Decor.blocking))
		{
			continue;
		}
		const uint32 Hash = AbyssWorldUtil::TileHash(Col, Row, 5);
		bool bTall = Decor.blocking;
		for (const std::string& Tall : ThemeDef.tall)
		{
			bTall = bTall || Tall == Decor.type;
		}
		PlaceArt(Ids, Hash, GroundPoint(Decor.col + Decor.offsetCol, Decor.row + Decor.offsetRow), static_cast<float>(Decor.yawDeg),
			static_cast<float>(Decor.scale) * ScaleMul, bTall, DecorFadeTarget);
	}
}

void AAbyssZoneActor::BuildCamps(const abyss::Snapshot& Snap, const abyss::DataStore& Data)
{
	using namespace AbyssZonePrivate;
	const abyss::MapDef* Map = Data.FindMap(Snap.zone.mapId);
	if (Map == nullptr)
	{
		return;
	}
	const float FaceCameraYaw = CameraYawDeg + 180.f;   // toward the viewer
	const std::string_view CampTheme = AbyssThemeRules::ThemeOf(Map);
	for (const abyss::CampProp& Prop : abyss::CampProps(*Map))
	{
		if (!AbyssThemeRules::PlacesCampProp(CampTheme, Prop.campIndex, Prop.type))
		{
			continue;   // themed zone: only the hub camp flies the hub's banner (Crowmarket is not Knellwatch)
		}
		const FString Type = ToF(Prop.type);
		const FName Ids[] = { Id(TEXT("camp_%s"), Type), Id(TEXT("decor_camp_%s"), Type), FName(*Type) };
		// Camp layout v2 (DECISIONS W11, abyss/world/CampLayout.h; no tents): the core gives the sub-tile centre and the
		// front (the well, barrels and crates turn to the camp centre); a prop without a front faces the camera.
		const FVector Location = GroundPoint(Prop.centre.x, Prop.centre.y);
		const bool bHasFront = Prop.front.x != 0.0 || Prop.front.y != 0.0;
		const float FacingYaw = bHasFront
			? static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Prop.front.y, Prop.front.x)))
			: FaceCameraYaw;
		const bool bTall = Prop.type == "well" || Prop.type == "banner";
		const uint32 Hash = AbyssWorldUtil::TileHash(Prop.pos.col, Prop.pos.row, 23);
		PlaceArt(Ids, Hash, Location, FacingYaw + MeshYawOffsetDeg, 1.f, bTall, DecorFadeTarget);
		if (Prop.type == "campfire")
		{
			AddEffectSpot(FName(TEXT("camp.campfire")), Location);
		}
		else if (Prop.type == "torch")
		{
			// Hanging Wood: Hollow Mill (camp 0) and Crow Carts (camp 1) burn warm camp firelight; Dark Lantern (camp 2,
			// Bran the Lampless) stays deliberately unlit (smouldering brazier, matching "灯我不点了").
			// Chapter 1 Red Field (`march`): Knellwatch (camp 0) and Crowmarket (camp 1) emit genuine warm firelight
			// pools fulfilling Tone Pillar 5 ("Warmth is rare and earned"), contrasting sharply with the ash-grey march.
			if ((AbyssThemeRules::IsHangingWoodZone(ZoneMapId) && Prop.campIndex != 2)
				|| (ZoneMapId == "emerald_plains" && (Prop.campIndex == 0 || Prop.campIndex == 1)))
			{
				FAbyssZoneEffectSpot LitSpot;
				LitSpot.RecipeId = FName(TEXT("camp.torch"));
				LitSpot.Location = Location;
				EffectSpots.Add(MoveTemp(LitSpot));
			}
			else
			{
				AddEffectSpot(FName(TEXT("camp.torch")), Location);
			}
		}
	}

	// Immersive v0.40: Chapter 1 Burn Pit awakening beacon & camp hearth pools (calibrated Candelas <= 145 cd,
	// contrasting warm amber sanctuary pools against the cold ash-slate dusk — Tone Pillar 5: "Warmth is rare and earned").
	if (ZoneMapId == "emerald_plains")
	{
		auto SpawnWarmHearthLight = [this](const FVector& WorldPos, uint32 Rgb, float IntensityCd, float RadiusCm, double PhaseRad)
		{
			UPointLightComponent* HearthLight = NewObject<UPointLightComponent>(this, NAME_None, RF_Transient);
			HearthLight->SetMobility(EComponentMobility::Movable);
			HearthLight->SetIntensityUnits(ELightUnits::Candelas);
			HearthLight->bUseInverseSquaredFalloff = true;
			HearthLight->SetSourceRadius(22.f);
			HearthLight->SetSoftSourceRadius(36.f);
			HearthLight->SetCastShadows(false);
			HearthLight->SetCastVolumetricShadow(false);
			HearthLight->SetVolumetricScatteringIntensity(0.45f);
			HearthLight->SetAttenuationRadius(RadiusCm);
			HearthLight->SetLightColor(AbyssWorldUtil::ColorFromRgb(Rgb), /*bSRGB*/ true);
			const float ClampedCd = FMath::Clamp(IntensityCd, 0.f, AbyssChapter1PresentationRules::HardCandelaCeiling);
			HearthLight->SetIntensity(ClampedCd);
			HearthLight->SetWorldLocation(WorldPos);
			HearthLight->SetupAttachment(SceneRoot);
			HearthLight->RegisterComponent();
			HearthLights.Add(HearthLight);
			HearthBaseCandelas.Add(ClampedCd);
			HearthPhaseOffsets.Add(PhaseRad);
		};

		const AbyssChapter1PresentationRules::FHearthBeaconSpec PitBeacon =
			AbyssChapter1PresentationRules::BurnPitAwakeningBeacon();
		const FVector PitPos = GroundPoint(PitBeacon.Col, PitBeacon.Row) + FVector(0.0, 0.0, static_cast<double>(PitBeacon.HeightCm));
		FAbyssZoneEffectSpot PitEmberSpot;
		PitEmberSpot.RecipeId = FName(TEXT("camp.torch"));
		PitEmberSpot.Location = PitPos;
		EffectSpots.Add(MoveTemp(PitEmberSpot));
		SpawnWarmHearthLight(PitPos, PitBeacon.LightRgb, PitBeacon.IntensityCd, PitBeacon.RadiusCm, 0.4);

		for (int32 CampIdx = 0; CampIdx < static_cast<int32>(Map->camps.size()) && CampIdx < 2; ++CampIdx)
		{
			const double Cx = static_cast<double>(Map->camps[CampIdx].pos.col);
			const double Cy = static_cast<double>(Map->camps[CampIdx].pos.row);
			const float CampCd = (CampIdx == 0)
				? AbyssChapter1PresentationRules::KnellwatchHearthCd
				: AbyssChapter1PresentationRules::CrowmarketHearthCd;
			const float CampRadius = (CampIdx == 0) ? 740.f : 620.f;
			SpawnWarmHearthLight(GroundPoint(Cx, Cy) + FVector(0.0, 0.0, 125.0), 0xFF8836u, CampCd, CampRadius,
				1.3 + static_cast<double>(CampIdx) * 1.9);
		}
	}

	// Chapter 2 Hanging Wood (`twilight_forest`) narrative camp architecture & landmarks (chapter2.md §2, §3.1):
	// Placed on the far (+y) camp perimeter behind NPC slots (never occluding NPCs or blocking walkable lanes).
	if (AbyssThemeRules::IsHangingWoodZone(ZoneMapId))
	{
		const FName HollowMillIds[] = { FName(TEXT("setpiece_hollow_mill")), FName(TEXT("setpiece_ashwheat_cottage")) };
		const FName HookRackIds[] = { FName(TEXT("hangwood_hook_rack")), FName(TEXT("setpiece_ashwheat_cottage")) };
		const FName CottageIds[] = { FName(TEXT("setpiece_ashwheat_cottage")) };
		const FName WagonIds[] = { FName(TEXT("setpiece_sheepfold_wagon")) };
		const FName HearthDressIds[] = { FName(TEXT("setpiece_hearth_dressing")) };
		const FName AnvilIds[] = { FName(TEXT("npc_scenery_anvil")) };
		const FName LanternPostIds[] = { FName(TEXT("hangwood_lantern_post")), FName(TEXT("decor_event_puzzle_rune_pillar")) };
		const FName AltarIds[] = { FName(TEXT("decor_broken_altar")) };
		const FName RuinsIds[] = { FName(TEXT("decor_ruins")) };
		const FName RitualIds[] = { FName(TEXT("setpiece_ritual_circle")) };
		const FName DaisIds[] = { FName(TEXT("setpiece_breach_dais")) };
		const FName MotherOakIds[] = { FName(TEXT("tree_forest_tall")), FName(TEXT("tree")) };
		const FName FlankOakIds[] = { FName(TEXT("tree_forest")), FName(TEXT("tree_round")) };

		auto FaceToward = [this](double FromCol, double FromRow, double ToCol, double ToRow) -> float
		{
			return static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(ToRow - FromRow, ToCol - FromCol))) + MeshYawOffsetDeg;
		};

		for (int32 CampIdx = 0; CampIdx < static_cast<int32>(Map->camps.size()); ++CampIdx)
		{
			const double Cx = static_cast<double>(Map->camps[CampIdx].pos.col);
			const double Cy = static_cast<double>(Map->camps[CampIdx].pos.row);
			if (CampIdx == 0)
			{
				// Camp 1: 空磨坊 / The Hollow Mill (18, 52) — bespoke stopped-wheel Hollow Mill, Gret's cutting-hook rack & ladder,
				// threshing hearth stools & blankets, and Harl's millstone anvil stump.
				PlaceArt(HearthDressIds, 101u, GroundPoint(Cx, Cy), FaceCameraYaw + MeshYawOffsetDeg, 1.f, false, 0.f);
				PlaceArt(HollowMillIds, 0u, GroundPoint(Cx + 3.2, Cy + 4.3), FaceToward(Cx + 3.2, Cy + 4.3, Cx, Cy), 1.0f, true, DecorFadeTarget);
				PlaceArt(HookRackIds, 0u, GroundPoint(Cx - 2.9, Cy + 3.9), FaceToward(Cx - 2.9, Cy + 3.9, Cx, Cy), 1.0f, true, DecorFadeTarget);
				PlaceArt(AnvilIds, 102u, GroundPoint(Cx + 0.5, Cy + 3.1), FaceToward(Cx + 0.5, Cy + 3.1, Cx, Cy), 1.f, false, 0.f);
			}
			else if (CampIdx == 1)
			{
				// Camp 2: 鸦车 / The Crow Carts (105, 100) — Gleaner salvage wagons framing the cookfire
				PlaceArt(HearthDressIds, 201u, GroundPoint(Cx, Cy), FaceCameraYaw + MeshYawOffsetDeg, 1.f, false, 0.f);
				PlaceArt(WagonIds, 0u, GroundPoint(Cx + 2.8, Cy + 3.6), FaceToward(Cx + 2.8, Cy + 3.6, Cx, Cy), 1.f, true, DecorFadeTarget);
				PlaceArt(WagonIds, 1u, GroundPoint(Cx - 2.8, Cy + 3.6), FaceToward(Cx - 2.8, Cy + 3.6, Cx, Cy), 1.f, true, DecorFadeTarget);
			}
			else if (CampIdx == 2)
			{
				// Camp 3: 熄灯庐 / The Dark Lantern (100, 62) — Bran's timber hut, unlit Lamp-Bearer lantern pole, stone lectern
				PlaceArt(CottageIds, 0u, GroundPoint(Cx + 2.8, Cy + 3.9), FaceToward(Cx + 2.8, Cy + 3.9, Cx, Cy), 0.92f, true, DecorFadeTarget);
				PlaceArt(LanternPostIds, 301u, GroundPoint(Cx + 1.0, Cy + 3.2), FaceCameraYaw + MeshYawOffsetDeg, 1.f, true, DecorFadeTarget);
				PlaceArt(AltarIds, 302u, GroundPoint(Cx - 2.6, Cy + 3.2), FaceToward(Cx - 2.6, Cy + 3.2, Cx, Cy), 0.9f, false, 0.f);
			}
		}

		// Key chapter landmarks: Lantern Row (48,28), Chantry of Lamps (55,30), Gallows-Oak Boss Clearing (90,90)
		for (const double OffsetCol : { -2.2, 2.2 })
		{
			const FVector PostLoc = GroundPoint(48.0 + OffsetCol, 28.0);
			PlaceArt(LanternPostIds, static_cast<uint32>(500 + static_cast<int32>(OffsetCol * 10.0)), PostLoc,
				FaceCameraYaw + MeshYawOffsetDeg, 1.f, true, DecorFadeTarget);
			FAbyssZoneEffectSpot LanternGlow;
			LanternGlow.RecipeId = FName(TEXT("camp.torch"));
			LanternGlow.Location = PostLoc + FVector(0.0, 0.0, 220.0);
			EffectSpots.Add(MoveTemp(LanternGlow));
		}
		PlaceArt(RuinsIds, 601u, GroundPoint(55.0, 26.2), FaceToward(55.0, 26.2, 55.0, 30.0), 1.15f, true, DecorFadeTarget);
		PlaceArt(RitualIds, 602u, GroundPoint(55.0, 30.0), FaceCameraYaw + MeshYawOffsetDeg, 1.f, false, 0.f);
		PlaceArt(DaisIds, 701u, GroundPoint(90.0, 90.0), FaceCameraYaw + MeshYawOffsetDeg, 1.1f, false, 0.f);
		PlaceArt(MotherOakIds, 0u, GroundPoint(90.0, 86.8), FaceCameraYaw + MeshYawOffsetDeg, 1.65f, true, WallFadeTarget);
		PlaceArt(FlankOakIds, 1u, GroundPoint(86.2, 87.2), 40.f, 1.15f, true, WallFadeTarget);
		PlaceArt(FlankOakIds, 2u, GroundPoint(93.8, 87.2), 195.f, 1.15f, true, WallFadeTarget);
	}
	else if (ZoneMapId == "anvil_mountains")
	{
		// Phase B2: Chapter 3 Anvil Mountains dwarf forge camp & iron-ridge landmarks.
		const FName ForgeIds[] = { FName(TEXT("setpiece_dwarf_forge")), FName(TEXT("decor_ruins")) };
		const FName StatueIds[] = { FName(TEXT("ancient_statue")), FName(TEXT("decor_ruins")) };
		const FName PillarIds[] = { FName(TEXT("collapsed_pillar")), FName(TEXT("decor_ruins")) };
		const FName HearthDressIds[] = { FName(TEXT("setpiece_hearth_dressing")) };
		const FName AnvilIds[] = { FName(TEXT("npc_scenery_anvil")) };

		auto FaceToward = [this](double FromCol, double FromRow, double ToCol, double ToRow) -> float
		{
			return static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(ToRow - FromRow, ToCol - FromCol))) + MeshYawOffsetDeg;
		};

		for (int32 CampIdx = 0; CampIdx < static_cast<int32>(Map->camps.size()); ++CampIdx)
		{
			const double Cx = static_cast<double>(Map->camps[CampIdx].pos.col);
			const double Cy = static_cast<double>(Map->camps[CampIdx].pos.row);
			if (CampIdx == 0)
			{
				// Camp 1 (15, 48): Ironhearth Dwarf Outpost — stone hearth forge, King Brun statue, blacksmith anvil.
				PlaceArt(HearthDressIds, 801u, GroundPoint(Cx, Cy), FaceCameraYaw + MeshYawOffsetDeg, 1.f, false, 0.f);
				const FVector ForgeLoc = GroundPoint(Cx + 3.2, Cy + 4.3);
				PlaceArt(ForgeIds, 0u, ForgeLoc, FaceToward(Cx + 3.2, Cy + 4.3, Cx, Cy), 1.0f, true, DecorFadeTarget);
				PlaceArt(StatueIds, 0u, GroundPoint(Cx - 3.0, Cy + 4.0), FaceToward(Cx - 3.0, Cy + 4.0, Cx, Cy), 1.0f, true, DecorFadeTarget);
				PlaceArt(AnvilIds, 802u, GroundPoint(Cx + 0.5, Cy + 3.1), FaceToward(Cx + 0.5, Cy + 3.1, Cx, Cy), 1.f, false, 0.f);
				FAbyssZoneEffectSpot ForgeGlow;
				ForgeGlow.RecipeId = FName(TEXT("camp.torch"));
				ForgeGlow.Location = ForgeLoc + FVector(0.0, 0.0, 85.0);
				EffectSpots.Add(MoveTemp(ForgeGlow));
			}
			else if (CampIdx == 1)
			{
				// Camp 2 (88, 100): High-Pass Merchant Watch — weathered dwarf bridge pillar & camp hearth.
				PlaceArt(HearthDressIds, 811u, GroundPoint(Cx, Cy), FaceCameraYaw + MeshYawOffsetDeg, 1.f, false, 0.f);
				PlaceArt(PillarIds, 0u, GroundPoint(Cx + 2.8, Cy + 3.8), FaceToward(Cx + 2.8, Cy + 3.8, Cx, Cy), 1.0f, true, DecorFadeTarget);
			}
		}
	}
	else if (ZoneMapId == "scorching_desert")
	{
		// Phase B3: Chapter 4 Scorching Desert nomad oasis camps & buried sun-temple landmarks.
		const FName TentIds[] = { FName(TEXT("setpiece_nomad_tent")), FName(TEXT("decor_ruins")) };
		const FName PalaceIds[] = { FName(TEXT("sand_buried_structure")), FName(TEXT("decor_ruins")) };
		const FName BonesIds[] = { FName(TEXT("bones")), FName(TEXT("rock")) };
		const FName HearthDressIds[] = { FName(TEXT("setpiece_hearth_dressing")) };
		const FName AnvilIds[] = { FName(TEXT("npc_scenery_anvil")) };

		auto FaceToward = [this](double FromCol, double FromRow, double ToCol, double ToRow) -> float
		{
			return static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(ToRow - FromRow, ToCol - FromCol))) + MeshYawOffsetDeg;
		};

		for (int32 CampIdx = 0; CampIdx < static_cast<int32>(Map->camps.size()); ++CampIdx)
		{
			const double Cx = static_cast<double>(Map->camps[CampIdx].pos.col);
			const double Cy = static_cast<double>(Map->camps[CampIdx].pos.row);
			if (CampIdx == 0)
			{
				// Camp 1 (15, 15): Oasis Nomad Caravan — crimson-canvas shade tents, camp rugs, blacksmith anvil.
				PlaceArt(HearthDressIds, 901u, GroundPoint(Cx, Cy), FaceCameraYaw + MeshYawOffsetDeg, 1.f, false, 0.f);
				PlaceArt(TentIds, 0u, GroundPoint(Cx + 3.0, Cy + 4.1), FaceToward(Cx + 3.0, Cy + 4.1, Cx, Cy), 1.0f, true, DecorFadeTarget);
				PlaceArt(TentIds, 1u, GroundPoint(Cx - 3.0, Cy + 3.9), FaceToward(Cx - 3.0, Cy + 3.9, Cx, Cy), 0.92f, true, DecorFadeTarget);
				PlaceArt(AnvilIds, 902u, GroundPoint(Cx + 0.5, Cy + 3.0), FaceToward(Cx + 0.5, Cy + 3.0, Cx, Cy), 1.f, false, 0.f);
			}
			else if (CampIdx == 1)
			{
				// Camp 2 (95, 95): Deep-Dune Outpost — shade tent & sun-bleached desert beast ribcage.
				PlaceArt(HearthDressIds, 911u, GroundPoint(Cx, Cy), FaceCameraYaw + MeshYawOffsetDeg, 1.f, false, 0.f);
				PlaceArt(TentIds, 2u, GroundPoint(Cx + 2.8, Cy + 3.8), FaceToward(Cx + 2.8, Cy + 3.8, Cx, Cy), 0.96f, true, DecorFadeTarget);
				PlaceArt(BonesIds, 0u, GroundPoint(Cx - 3.2, Cy + 3.5), FaceToward(Cx - 3.2, Cy + 3.5, Cx, Cy), 1.0f, false, 0.f);
			}
		}
		// Extra flanking rib bones near Scorpion Nest story landmark (88, 50)
		PlaceArt(BonesIds, 921u, GroundPoint(86.2, 51.4), 35.f, 1.15f, false, 0.f);
		PlaceArt(PalaceIds, 922u, GroundPoint(70.0, 22.8), FaceCameraYaw + MeshYawOffsetDeg, 0.95f, true, DecorFadeTarget);
	}
	else if (ZoneMapId == "abyss_rift")
	{
		// Phase B4: Chapter 5 Abyss Rift obsidian outpost forts, void-crystal wards & Throne of Chaos approach.
		const FName FortIds[] = { FName(TEXT("setpiece_abyss_outpost")), FName(TEXT("decor_ruins")) };
		const FName SealIds[] = { FName(TEXT("story_ar_corrupted_seal")), FName(TEXT("ritual_circle")) };
		const FName CrystalIds[] = { FName(TEXT("crystal")), FName(TEXT("lore_crystal_shard")) };
		const FName HearthDressIds[] = { FName(TEXT("setpiece_hearth_dressing")) };
		const FName AnvilIds[] = { FName(TEXT("npc_scenery_anvil")) };

		auto FaceToward = [this](double FromCol, double FromRow, double ToCol, double ToRow) -> float
		{
			return static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(ToRow - FromRow, ToCol - FromCol))) + MeshYawOffsetDeg;
		};

		for (int32 CampIdx = 0; CampIdx < static_cast<int32>(Map->camps.size()); ++CampIdx)
		{
			const double Cx = static_cast<double>(Map->camps[CampIdx].pos.col);
			const double Cy = static_cast<double>(Map->camps[CampIdx].pos.row);
			if (CampIdx == 0)
			{
				// Camp 1 (15, 22): Rift Vanguard Bastion — obsidian fortified wall, ward crystals, war anvil.
				PlaceArt(HearthDressIds, 1001u, GroundPoint(Cx, Cy), FaceCameraYaw + MeshYawOffsetDeg, 1.f, false, 0.f);
				const FVector FortLoc = GroundPoint(Cx + 3.0, Cy + 4.3);
				PlaceArt(FortIds, 0u, FortLoc, FaceToward(Cx + 3.0, Cy + 4.3, Cx, Cy), 1.0f, true, DecorFadeTarget);
				PlaceArt(CrystalIds, 0u, GroundPoint(Cx - 3.1, Cy + 3.8), FaceToward(Cx - 3.1, Cy + 3.8, Cx, Cy), 1.05f, true, DecorFadeTarget);
				PlaceArt(AnvilIds, 1002u, GroundPoint(Cx + 0.5, Cy + 3.1), FaceToward(Cx + 0.5, Cy + 3.1, Cx, Cy), 1.f, false, 0.f);
				FAbyssZoneEffectSpot FortTorch;
				FortTorch.RecipeId = FName(TEXT("camp.torch"));
				FortTorch.Location = FortLoc + FVector(0.0, 0.0, 220.0);
				EffectSpots.Add(MoveTemp(FortTorch));
			}
			else if (CampIdx == 1)
			{
				// Camp 2 (88, 100): Outer Rift Sanctuary — obsidian bastion & flanking void crystals.
				PlaceArt(HearthDressIds, 1011u, GroundPoint(Cx, Cy), FaceCameraYaw + MeshYawOffsetDeg, 1.f, false, 0.f);
				PlaceArt(FortIds, 1u, GroundPoint(Cx + 2.8, Cy + 4.0), FaceToward(Cx + 2.8, Cy + 4.0, Cx, Cy), 0.96f, true, DecorFadeTarget);
				PlaceArt(CrystalIds, 1u, GroundPoint(Cx - 2.9, Cy + 3.6), FaceToward(Cx - 2.9, Cy + 3.6, Cx, Cy), 0.95f, true, DecorFadeTarget);
			}
		}
		// Throne of Chaos Demon Lord boss arena framing (55, 105)
		PlaceArt(SealIds, 1021u, GroundPoint(55.0, 105.0), FaceCameraYaw + MeshYawOffsetDeg, 1.25f, false, 0.f);
		PlaceArt(CrystalIds, 1022u, GroundPoint(51.5, 102.5), 30.f, 1.15f, true, DecorFadeTarget);
		PlaceArt(CrystalIds, 1023u, GroundPoint(58.5, 102.5), 150.f, 1.15f, true, DecorFadeTarget);
	}
}

void AAbyssZoneActor::BuildMarkers(const abyss::Snapshot& Snap, const abyss::DataStore& Data)
{
	using namespace AbyssZonePrivate;
	const abyss::MapDef* Map = Data.FindMap(Snap.zone.mapId);
	const FVector2D MapCentre(Snap.zone.cols * 0.5, Snap.zone.rows * 0.5);
	for (const abyss::WorldMarkerView& Marker : Snap.markers)
	{
		if (Marker.id != abyss::kNoEntity)
		{
			continue;   // entity markers are prop actors (world builder)
		}
		const FVector Location = GroundPoint(Marker.pos.x, Marker.pos.y);
		if (Marker.kind == abyss::MarkerKind::Exit)
		{
			const FVector2D Inward = (MapCentre - FVector2D(Marker.pos.x, Marker.pos.y)).GetSafeNormal();
			float FacingYaw = FMath::RadiansToDegrees(FMath::Atan2(Inward.Y, Inward.X));
			const bool bStair = SubDungeonState.IsValid() && SubDungeonState->bCutFromRock && Snap.zone.grid != nullptr;
			if (bStair)
			{
				// U6 (3D notes 3 / 25): a hand-authored sub-dungeon's exit is a stair in a wall; it faces the floor - the walkable
				// neighbour with the wall behind it (AbyssSubDungeonRules::ExitFloorSide) -, not the map centre.
				const abyss::ZoneGrid* Grid = Snap.zone.grid;
				const AbyssSubDungeonRules::FFloorSide Side = AbyssSubDungeonRules::ExitFloorSide(
					FMath::RoundToInt32(Marker.pos.x), FMath::RoundToInt32(Marker.pos.y),
					[Grid](int32 Col, int32 Row) { return Grid->Walkable(Col, Row); });
				if (Side.bFound)
				{
					FacingYaw = static_cast<float>(AbyssSubDungeonRules::FacingDeg(Side.Dc, Side.Dr));
				}
			}
			const FName SealedIds[] = { FName(TEXT("exit_gate_sealed")), FName(TEXT("exit_sealed")), FName(TEXT("exit_portal")) };
			const FName OpenIds[] = { FName(TEXT("exit_portal")) };
			const FAbyssArtAsset* ExitArt = nullptr;
			FTransform ExitTransform = FTransform::Identity;
			if (Marker.sealed)
			{
				PlaceArt(SealedIds, 0, Location, FacingYaw + MeshYawOffsetDeg, 1.f, true, DecorFadeTarget, NAME_None, &ExitArt, &ExitTransform);
			}
			else
			{
				PlaceArt(OpenIds, 0, Location, FacingYaw + MeshYawOffsetDeg, 1.f, true, DecorFadeTarget, NAME_None, &ExitArt, &ExitTransform);
			}
			// The loop plays on the exit tile; a stair plays it at its `fx_vortex` socket (in the stair's passage, 3D note 3).
			FVector RecipeLocation = Location;
			if (bStair && ExitArt != nullptr)
			{
				const FName FxSocket(*ToF(AbyssSubDungeonRules::ExitFxSocket));
				for (const FAbyssArtSocket& Socket : ExitArt->Sockets)
				{
					if (Socket.Name == FxSocket)
					{
						RecipeLocation = ExitTransform.TransformPosition(Socket.LocCm);
					}
				}
			}
			AddEffectSpot(Marker.sealed ? FName(TEXT("exit.sealed")) : FName(TEXT("exit.portal")), RecipeLocation);
		}
		else if (Marker.kind == abyss::MarkerKind::StoryDecoration)
		{
			FString SpriteType;
			if (Map != nullptr)
			{
				for (const abyss::StoryDecorationDef& Story : Map->storyDecorations)
				{
					if (Story.id == Marker.key)
					{
						SpriteType = ToF(Story.spriteType);
					}
				}
			}
			const FString DecorId = ToF(Marker.key);
			TArray<FName, TInlineAllocator<8>> Ids;
			float ScaleMul = 1.f;
			if (DecorId == TEXT("story_hw_first_stump"))
			{
				// The First Stump: cut oak stump rather than an upright charred tree.
				Ids.Add(FName(TEXT("npc_scenery_anvil")));
				ScaleMul = 1.35f;
			}
			else if (DecorId == TEXT("story_am_abandoned_forge"))
			{
				// Chapter 3 Anvil Mountains abandoned dwarf forge landmark.
				Ids.Add(FName(TEXT("setpiece_dwarf_forge")));
				Ids.Add(FName(TEXT("decor_ruins")));
			}
			else if (DecorId == TEXT("story_sd_scorpion_nest_remains"))
			{
				// Chapter 4 Scorching Desert giant ribcage remains at scorpion nest.
				Ids.Add(FName(TEXT("bones")));
				Ids.Add(FName(TEXT("rock")));
			}
			else if (DecorId == TEXT("story_ar_corrupted_seal"))
			{
				// Chapter 5 Abyss Rift shattered corrupted void seal.
				Ids.Add(FName(TEXT("story_ar_corrupted_seal")));
				Ids.Add(FName(TEXT("ritual_circle")));
			}
			else
			{
				BuildDecorIds(SpriteType, Ids, ScaleMul);
			}
			Ids.Add(Id(TEXT("story_%s"), DecorId));
			const uint32 Hash = AbyssWorldUtil::TileHash(FMath::RoundToInt32(Marker.pos.x), FMath::RoundToInt32(Marker.pos.y), 31);
			PlaceArt(Ids, Hash, Location, CameraYawDeg + 180.f + MeshYawOffsetDeg, ScaleMul, true, DecorFadeTarget, FName(*DecorId));
			if (DecorId == TEXT("story_hw_lantern_row"))
			{
				FAbyssZoneEffectSpot LanternGlow;
				LanternGlow.RecipeId = FName(TEXT("camp.torch"));
				LanternGlow.Location = Location;
				EffectSpots.Add(MoveTemp(LanternGlow));
			}
		}
	}
}

void AAbyssZoneActor::BuildSkirt(const abyss::DataStore& Data)
{
	using namespace AbyssZonePrivate;
	if (!Terrain.IsValid())
	{
		return;
	}
	if (SubDungeonState.IsValid() && SubDungeonState->bCutFromRock)
	{
		return;   // U6 (3D note 24): cut from rock - no grove ring, beyond the walls is void
	}
	// Rolling skirt dressing so the camera never shows bare hills (art-inventory-ch1.md 6.10): the theme's grove pool.
	const abyss::MapThemeDef& ThemeDef = Data.World().mapGen.Theme(Theme);
	const std::vector<abyss::WeightedDecor>& Grove = ThemeDef.grove;
	const int32 Skirt = Terrain.GetSettings().SkirtTiles;
	const int32 Cols = Terrain.GetCols();
	const int32 Rows = Terrain.GetRows();
	const uint32 Density = QualityProfile.bMobile && QualityProfile.Tier == 0 ? 11u : 6u;
	for (int32 Row = -Skirt; Row < Rows + Skirt; ++Row)
	{
		for (int32 Col = -Skirt; Col < Cols + Skirt; ++Col)
		{
			const int32 Outside = FMath::Max(FMath::Max(-Col, Col - (Cols - 1)), FMath::Max(-Row, Row - (Rows - 1)));
			if (Outside < 2)
			{
				continue;
			}
			const uint32 Hash = AbyssWorldUtil::TileHash(Col, Row, 29);
			if (Hash % Density != 0u)
			{
				continue;
			}
			const std::string* Type = PickWeighted(Grove, Hash >> 5);
			if (Type == nullptr)
			{
				continue;
			}
			const FString TypeText = ToF(*Type);
			TArray<FName, TInlineAllocator<8>> Ids;
			float ScaleMul = 1.f;
			BuildDecorIds(TypeText, Ids, ScaleMul);
			const double Jx = (HashUnit(Hash >> 7) - 0.5) * 0.8;
			const double Jy = (HashUnit(Hash >> 11) - 0.5) * 0.8;
			PlaceArt(Ids, Hash, GroundPoint(Col + Jx, Row + Jy), static_cast<float>((Hash >> 3) % 360u),
				(0.9f + 0.25f * HashUnit(Hash >> 15)) * ScaleMul, /*bOccluder*/ Outside <= 4, DecorFadeTarget);
		}
	}
}

// =====================================================================================================================
// Lighting and look
// =====================================================================================================================

void AAbyssZoneActor::BuildLighting(const abyss::Snapshot& Snap, const abyss::DataStore& Data)
{
	using namespace AbyssZonePrivate;
	// The mood at the hero's tile (sun, fog, grade values; ambience; light scale; wind-up tints). The post-process is
	// applied by ApplyQuality at the end of BuildZone.
	bMoodApplied = false;
	UpdateMood(Snap, Data);

	// SSAO composite (P14; desktop balanced / high). The exact web grade (M_AF_PP_Grade) is no longer bound: the built-in
	// grade at 55 % of the mood replaces it (ApplyPostProcess).
	AOCompositeMaterial = nullptr;
	if (UAbyssAssetLibrary* Assets = AssetLibrary.Get())
	{
		static const TCHAR* const Folders[] = { TEXT("Materials"), TEXT("Materials/PostProcess") };
		AOCompositeMaterial = Cast<UMaterialInterface>(
			Assets->LoadFromFolders(Folders, FName(TEXT("M_AF_PP_AOComposite")), UMaterialInterface::StaticClass()));
	}
}

void AAbyssZoneActor::UpdateMood(const abyss::Snapshot& Snap, const abyss::DataStore& Data)
{
	using namespace AbyssZonePrivate;
	// zone_moods.json (world-map-nav.md 14.1-14.2): the zone's mood theme (themeByZone; an unknown zone id uses its
	// generator theme), the dawn mood after the chapter and the mood regions of the dark remake (AbyssThemeRules).
	AbyssThemeRules::FMoodInputs In;
	In.Moods = &Data.World().moods;
	In.Map = Data.FindMap(Snap.zone.mapId);
	In.ZoneId = Snap.zone.mapId;
	In.GeneratorTheme = Theme;
	// Dawn (2G stage H, AbyssWorldStateRules::ChapterDawn): a world flag the closing quest sets (rf_chapter_dawn, the flag
	// the core's dawn spawn variants read) is set; a closing quest without flags keeps Wave 1's rule (its turn-in).
	// DR18 [R1]: the row of the hero's zone (its dawnFlag, else its closing quest's flags / turn-in).
	const abyss::ChapterDef* ChapterRow = Data.FindChapter(Snap.zone.mapId);
	const std::string ChapterQuest = ChapterRow != nullptr ? ChapterRow->chapterCompleteQuest : std::string();
	const abyss::QuestDef* ClosingQuest = ChapterQuest.empty() ? nullptr : Data.FindQuest(ChapterQuest);
	const bool bClosingTurnedIn = ClosingQuest != nullptr && Snap.quests != nullptr && Snap.quests->IsTurnedIn(ChapterQuest);
	In.bChapterComplete = AbyssWorldStateRules::ChapterRowDawn(ChapterRow, ClosingQuest, Snap.worldFlags, bClosingTurnedIn);
	In.bHasHero = true;
	In.HeroCol = Snap.hero.pos.x;
	In.HeroRow = Snap.hero.pos.y;
	In.bRegionWasDominant = bMoodApplied && bMoodRegionDominant;
	AbyssThemeRules::FMoodState State = AbyssThemeRules::EffectiveMood(In);
	// U6: a cleansed sub-dungeon's mood (pit -> pit_cleansed) blended in by the cleanse's progress - 1 at once when the
	// zone was entered cleansed, the grade's 6 s after EvAreaCleansed (AbyssSubDungeonRules::StateAlpha).
	// The cleansed mood was resolved at the zone build (BeginSubDungeon): no name lookup and no blend while dark.
	if (SubDungeonState.IsValid())
	{
		SubDungeonState->Alpha = AbyssSubDungeonRules::StateAlpha(SubDungeonState->Spec, SubDungeonState->Cleanse, Snap.simNowMs);
		if (SubDungeonState->bHasCleansedMood && SubDungeonState->Alpha > 0.0)
		{
			AbyssThemeRules::BlendCleansed(State, *In.Moods, SubDungeonState->CleansedMood, SubDungeonState->Alpha,
				!AbyssThemeRules::ThemeOf(In.Map).empty());
		}
	}

	// Wave 4: record State.Dominant before ApplyMoodDef so ResolveActiveChapter2MoodProfile() always sees the
	// current mood on frame 1 and on instant dawn/cleanse transitions (hangwood -> hangwood_dawn, barrow -> barrow_cleansed).
	ActiveMoodDominant = State.Dominant;
	bHasActiveMoodDominant = true;

	AbyssThemeRules::FMoodState Applied;
	Applied.Base = AppliedMoodBase;
	Applied.Region = AppliedMoodRegion;
	Applied.bHasRegion = bAppliedMoodHasRegion;
	Applied.RegionWeight = AppliedMoodRegionWeight;
	Applied.CleanseAlpha = AppliedCleanseAlpha;
	if (!bMoodApplied || AbyssThemeRules::LookChanged(Applied, State))
	{
		// Live changes (dawn, walking into the Breach Rim) re-apply the fog and post-process now; the zone build applies
		// them once at its end (ApplyQuality).
		ApplyMoodDef(State.Mood, /*bLive*/ bMoodApplied);
		AppliedMoodBase = State.Base;
		AppliedMoodRegion = State.Region;
		bAppliedMoodHasRegion = State.bHasRegion;
		AppliedMoodRegionWeight = State.RegionWeight;
		AppliedCleanseAlpha = State.CleanseAlpha;
		if (bMoodApplied)
		{
			UE_LOG(LogAbyss, Verbose, TEXT("Zone mood %s -> %s weight %.2f"), *ToF(abyss::EnumName(State.Base)),
				*ToF(abyss::EnumName(State.Region)), State.RegionWeight);
		}
	}
	const bool bFirstFrame = !bMoodApplied;
	bMoodRegionDominant = State.bRegionDominant;
	bMoodApplied = true;

	// DECISIONS R18 override (port.lightScale), blended over the region; < 0 keeps the formula (UAbyssVfxSystem).
	MoodLightScaleOverride = State.bLightScaleOverride ? State.LightScale : -1.f;

	// The ambience and the wind-up tints depend on the dominant and base moods only (the zone and its map are fixed for
	// this actor's build): recomputed when one of them changes or the zone was (re)built, not every frame.
	if (bFirstFrame || !bMoodLookCached || State.Dominant != CachedLookDominant || State.Base != CachedLookBase)
	{
		bMoodLookCached = true;
		CachedLookDominant = State.Dominant;
		CachedLookBase = State.Base;
		// Weather / ambience (world-map-nav.md 14.2): the dominant mood's port.moodWeather, else the zone's own weather;
		// the weather tint colours the recipe only in a zone with a presentation theme (ashfall #CFCAC0, the Rim's sparks).
		const std::string Recipe = AbyssThemeRules::AmbienceRecipeId(State);
		AmbienceRecipe = Recipe.empty() ? NAME_None : FName(*ToF(Recipe));
		bAmbienceHasColor = State.bHasTint;
		AmbienceColor = State.bHasTint ? AbyssWorldUtil::ColorFromRgb(State.Tint) : FLinearColor::White;
		// DR5 wind-up tint of the dominant mood (port.windupTint), else the base mood's, else the web port's tints.
		const AbyssThemeRules::FWindupTints Tints = AbyssThemeRules::WindupTintFor(Data.RawTable("zone_moods.json"),
			abyss::EnumName(State.Dominant), abyss::EnumName(State.Base));
		WindupTintNormal = AbyssWorldUtil::ColorFromRgb(Tints.Normal);
		WindupTintElite = AbyssWorldUtil::ColorFromRgb(Tints.Elite);
	}
}

void AAbyssZoneActor::ApplyMoodDef(const abyss::ZoneMoodDef& MoodDef, bool bLive)
{
	using namespace AbyssZonePrivate;
	Mood.Ambient = AbyssWorldUtil::ColorFromRgb(MoodDef.ambient);
	Mood.AmbientAlpha = static_cast<float>(MoodDef.ambientAlpha);
	Mood.Vignette = AbyssWorldUtil::ColorFromRgb(MoodDef.vignette);
	Mood.VignetteAlpha = static_cast<float>(MoodDef.vignetteAlpha);
	Mood.Haze = AbyssWorldUtil::ColorFromRgb(MoodDef.haze);
	Mood.HazeAlpha = static_cast<float>(MoodDef.hazeAlpha);
	Mood.Saturation = static_cast<float>(MoodDef.saturation);
	Mood.Contrast = static_cast<float>(MoodDef.contrast);
	Mood.Lift = FVector(MoodDef.lift[0], MoodDef.lift[1], MoodDef.lift[2]);
	Mood.Gain = FVector(MoodDef.gain[0], MoodDef.gain[1], MoodDef.gain[2]);

	// Sun: the manifest key light (the toon materials and the ground must agree), warm mood tint. DECISIONS P11 (art
	// pass): the shadow-catcher toon is DefaultLit with BaseColor k (lit - shade) under a fake normal = KeyLightDir, so a
	// pi-lux sun of SunColor (N.L = 1) gives exactly the toon colour in full sun and the shade band in a cast shadow. The
	// lit ground keeps its own sun term through MPC_AF_Lighting SunScale (abyss.SunScale, written by the world builder).
	// The light keeps its colour as 8-bit sRGB bytes and the renderer decodes them (ULightComponent::SetLightColor ->
	// FLinearColor::ToFColor(bSRGB); GetColoredLightBrightness -> FLinearColor(FColor), the sRGB table): the bytes are
	// sRGB-encoded here and SunColor (MPC_AF_Lighting) is their decoded value, so the toon's BaseColor / SunColor and
	// the light colour cancel exactly. (Storing the linear value as raw bytes decoded it twice: up to 48 % less per
	// channel on toon and ground than the MPC said.)
	FColor SunBytes = FMath::Lerp(FLinearColor::White, Mood.Ambient, 0.5f).ToFColor(/*bSRGB*/ true);
	SunBytes.A = 255;
	SunColor = FLinearColor(SunBytes);
	const float Fill = CVarAbyssGroundAmbient.GetValueOnGameThread();
	AmbientFill = FLinearColor(Fill * 0.92f, Fill * 0.95f, Fill * 1.08f, 1.f);
	if (Sun != nullptr)
	{
		Sun->SetWorldRotation((-DirToLight).Rotation());
		Sun->SetIntensity(UE_PI * 1.f);
		Sun->SetLightFColor(SunBytes);
		if (!Sun->GetLightColor().Equals(SunColor, 1.e-6f))
		{
			UE_LOG(LogAbyss, Warning, TEXT("Sun light colour %s differs from MPC SunColor %s: the lit toon will not match"),
				*Sun->GetLightColor().ToString(), *SunColor.ToString());
		}
	}

	// Height fog (P14, zone_moods.json port.fog) and environment SkyLight (StylizedPBR metallic reflections + Lumen sky).
	Mood.FogColor = AbyssWorldUtil::ColorFromRgb(MoodDef.fogColor);
	Mood.FogMaxOpacity = static_cast<float>(FMath::Clamp(MoodDef.fogMaxOpacity, 0.0, 1.0));
	Mood.FogDensity = static_cast<float>(FMath::Max(0.0, MoodDef.fogDensity));
	BaseAtmosphereSunColor = SunColor;
	BaseAtmosphereAmbientFill = AmbientFill;
	BaseAtmosphereSunIntensityScale = 1.f;
	BaseAtmosphereVignetteAlpha = Mood.VignetteAlpha;
	ApplyWave2Atmosphere(bLive);
}

void AAbyssZoneActor::SetUserExposureEv(float Ev)
{
	UserExposureEv = FMath::IsFinite(Ev) ? Ev : 0.f;
	if (!FMath::IsNearlyEqual(UserExposureEv, AppliedUserExposureEv, 1.e-4f))
	{
		ApplyPostProcess();
	}
}

void AAbyssZoneActor::AddEffectSpot(FName RecipeId, const FVector& Location)
{
	EffectSpots.Add(MakeEffectSpot(RecipeId, Location));
}

FAbyssZoneEffectSpot AAbyssZoneActor::MakeEffectSpot(FName RecipeId, const FVector& Location) const
{
	FAbyssZoneEffectSpot Spot;
	Spot.RecipeId = RecipeId;
	Spot.Location = Location;
	// AbyssThemeRules::RecipeChain: `<recipe>@<theme>` for every theme of the chain (pit, march), then the plain recipe
	// unless it is a themed-only loop; an id that names its theme already (a set piece's camp.torch@march) is played as
	// it is.
	const std::string Id = AbyssText::ToStd(RecipeId.ToString());
	if (ThemeChainNames.Num() > 0 && Id.find(AbyssThemeRules::ThemeSeparator) == std::string::npos)
	{
		for (const FName ChainTheme : ThemeChainNames)
		{
			Spot.ThemedRecipeIds.Add(FName(*(RecipeId.ToString() + TEXT("@") + ChainTheme.ToString())));
		}
		Spot.bThemedOnly = AbyssThemeRules::ThemedOnlyRecipe(Id);
	}
	return Spot;
}

// =====================================================================================================================
// Sub-dungeons (U6): the grade, the lamps, the cleanse
// =====================================================================================================================

void AAbyssZoneActor::BeginSubDungeon(const abyss::Snapshot& Snap, const abyss::DataStore& Data)
{
	SubDungeonState = MakeShared<FAbyssSubDungeonState>();
	FAbyssSubDungeonState& Sub = *SubDungeonState;
	Sub.bInside = Snap.zone.subDungeon.inside;
	// Only a hand-authored sub-dungeon is cut from rock; the generated caves keep the surface's zone rules.
	const abyss::SubDungeonDef* Def = Sub.bInside ? Data.World().FindSubDungeon(Snap.zone.mapId) : nullptr;
	Sub.bCutFromRock = AbyssSubDungeonRules::CutFromRock(Sub.bInside, Def != nullptr && Def->hasMap);
	// The theme's dark contract (vfx_recipes.json dark.<theme>: the first theme of the chain that has one).
	if (const UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this))
	{
		for (const FName ChainTheme : ThemeChainNames)
		{
			const abyss::JsonValue* Contract = Vfx->GetLibrary().FindDarkContract(AbyssText::ToStd(ChainTheme.ToString()));
			if (Contract != nullptr)
			{
				Sub.Spec = AbyssSubDungeonRules::ParseCleanseSpec(*Contract);
				break;
			}
		}
	}
	UE_CLOG(Sub.Spec.bHasCleanse && !(Sub.Spec.bLampFirstRead && Sub.Spec.bNicheAtRead), LogAbyss, Warning,
		TEXT("Zone %s: the cleanse contract names no moment for the lamps (%d) / the niche (%d) - cleanse.lampFirstMs / nicheAtMs or a sequence step that opens with the words; the defaults %.0f / %.0f ms are used"),
		*AbyssText::ToFString(Snap.zone.mapId), Sub.Spec.bLampFirstRead ? 1 : 0, Sub.Spec.bNicheAtRead ? 1 : 0,
		Sub.Spec.LampFirstMs, Sub.Spec.NicheAtMs);
	// The mood the cleanse blends to: the contract's own (grade.to.mood), else `<mood>_cleansed` of the zone's mood;
	// resolved here once, UpdateMood blends by the enum.
	if (Sub.bInside)
	{
		AbyssThemeRules::FMoodInputs MoodIn;
		MoodIn.Moods = &Data.World().moods;
		MoodIn.Map = Data.FindMap(Snap.zone.mapId);
		MoodIn.ZoneId = Snap.zone.mapId;
		MoodIn.GeneratorTheme = Theme;
		const abyss::MapTheme BaseMood = AbyssThemeRules::EffectiveMood(MoodIn).Base;
		Sub.bHasCleansedMood = AbyssThemeRules::FindCleansedMood(Data.World().moods, BaseMood, Sub.CleansedMood, Sub.Spec.MoodTo)
			|| AbyssThemeRules::FindCleansedMood(Data.World().moods, BaseMood, Sub.CleansedMood);
	}
	// Entered cleansed: everything lit at once, no sequence (the lamp count follows in BuildSetPieces).
	Sub.Cleanse = AbyssSubDungeonRules::EnterState(Sub.bInside && Snap.zone.subDungeon.cleansed, 0);
	AppliedCleanseAlpha = 0.0;
}

void AAbyssZoneActor::ApplyLampStates()
{
	if (!SubDungeonState.IsValid())
	{
		return;
	}
	FAbyssSubDungeonState& Sub = *SubDungeonState;
	const bool bLit = Sub.Cleanse.Phase == AbyssSubDungeonRules::ECleansePhase::Lit;
	for (FAbyssSubDungeonLamp& Lamp : Sub.Lamps)
	{
		Lamp.bLit = bLit;
		SetSetPieceHidden(bLit ? Lamp.UnlitKey : Lamp.LitKey, true);
	}
	if (bLit)
	{
		Sub.Cleanse.LampsLit = Sub.Lamps.Num();
	}
}

void AAbyssZoneActor::StartCleanse(const abyss::Vec2& Pos, double SimNowMs)
{
	if (!SubDungeonState.IsValid() || !SubDungeonState->bInside)
	{
		return;
	}
	FAbyssSubDungeonState& Sub = *SubDungeonState;
	std::vector<abyss::Vec2> LampTiles;
	LampTiles.reserve(static_cast<size_t>(Sub.Lamps.Num()));
	for (const FAbyssSubDungeonLamp& Lamp : Sub.Lamps)
	{
		LampTiles.push_back(Lamp.Tile);
	}
	AbyssSubDungeonRules::StartCleanse(Sub.Cleanse, LampTiles, Pos, SimNowMs);
	UE_LOG(LogAbyss, Log, TEXT("Cleanse sequence started at (%.1f, %.1f): %d lamps, %.0f ms apart from %.0f ms, the grade over %.0f ms"),
		Pos.x, Pos.y, Sub.Lamps.Num(), Sub.Spec.LampStepMs, Sub.Spec.LampFirstMs, Sub.Spec.GradeMs);
}

void AAbyssZoneActor::TickSubDungeon(const abyss::Snapshot& Snap, TArray<FAbyssZoneEffectSpot>& OutBursts,
	TArray<FAbyssZoneEffectSpot>& OutLoops)
{
	using namespace AbyssZonePrivate;
	if (!SubDungeonState.IsValid())
	{
		return;
	}
	FAbyssSubDungeonState& Sub = *SubDungeonState;
	// Ticked while the sequence plays and, after it, while the niche's glow or a mark is still owed: the glow needs the
	// niche in view ("if the Flame Niche is on screen"), and a cleanse in the Pitwarden's Cut is 14 tiles from it, so
	// the rules hold the beat until the hero first comes near (AbyssSubDungeonRules::AdvanceCleanse).
	const int32 MarkCount = Sub.bHasNiche ? Sub.Marks.Num() : 0;
	if (Sub.Cleanse.Phase != AbyssSubDungeonRules::ECleansePhase::Playing
		&& !(Sub.bHasNiche && AbyssSubDungeonRules::NichePending(Sub.Cleanse, MarkCount)))
	{
		return;
	}
	const bool bNicheInView = Sub.bHasNiche && AbyssSubDungeonRules::NicheInView(Sub.NicheTile, Snap.hero.pos);
	const AbyssSubDungeonRules::FCleanseStep Step =
		AbyssSubDungeonRules::AdvanceCleanse(Sub.Spec, Sub.Cleanse, MarkCount, Snap.simNowMs, bNicheInView);
	for (const int LampIndex : Step.LightLamps)
	{
		if (!Sub.Lamps.IsValidIndex(LampIndex))
		{
			continue;
		}
		FAbyssSubDungeonLamp& Lamp = Sub.Lamps[LampIndex];
		Lamp.bLit = true;
		SetSetPieceHidden(Lamp.UnlitKey, true);
		SetSetPieceHidden(Lamp.LitKey, false);
		OutBursts.Add(MakeEffectSpot(FName(*ToF(AbyssSubDungeonRules::LampLightRecipe)), Lamp.Flame));
		OutLoops.Add(MakeLampFlameSpot(Lamp));
	}
	if (Step.bPlayNiche)
	{
		OutBursts.Add(MakeEffectSpot(FName(*ToF(AbyssSubDungeonRules::NicheRecipe)), Sub.Niche));
		UE_LOG(LogAbyss, Log, TEXT("Cleanse: the niche's glow plays %.0f ms after the cleanse (%s)"),
			Snap.simNowMs - Sub.Cleanse.StartMs, Sub.Cleanse.bNicheHeld ? TEXT("held until the niche came into view") : TEXT("on time"));
	}
	for (const int Mark : Step.PlayMarks)
	{
		if (Sub.Marks.IsValidIndex(Mark - 1))
		{
			OutBursts.Add(MakeEffectSpot(FName(*ToF(AbyssSubDungeonRules::MarkRecipe)), Sub.Marks[Mark - 1]));
		}
	}
	if (Step.bJustFinished)
	{
		UE_LOG(LogAbyss, Log, TEXT("Cleanse sequence finished: %d of %d lamps lit"), Sub.Cleanse.LampsLit, Sub.Lamps.Num());
	}
}

FAbyssZoneEffectSpot AAbyssZoneActor::MakeLampFlameSpot(const FAbyssSubDungeonLamp& Lamp) const
{
	// The flame loop burns at the lit mesh's `flame` socket; its light pool lies at the `light` socket (0.75 m in front
	// of the wall), with the colour and radius of the contract's lamp light (dark.<theme>.cleanse.grade.lamp). The
	// strength stays the recipe's own (DECISIONS R18 light: alpha x the mood's light scale) - see DR17 (12).
	FAbyssZoneEffectSpot Spot = MakeEffectSpot(FName(*AbyssZonePrivate::ToF(AbyssSubDungeonRules::LampFlameRecipe)), Lamp.Flame);
	Spot.bHasLightSpot = true;
	Spot.LightSpot = Lamp.Light;
	Spot.LightHeightCm = Lamp.LightHeightCm;
	if (SubDungeonState.IsValid() && SubDungeonState->Spec.Lamp.RadiusTiles > 0.0)
	{
		const AbyssSubDungeonRules::FGradeLight& Light = SubDungeonState->Spec.Lamp;
		Spot.LightRadiusCm = static_cast<float>(Light.RadiusTiles * AbyssUnits::TileUU);
		Spot.bHasLightColor = true;
		Spot.LightColor = FLinearColor(static_cast<float>(Light.Color[0]), static_cast<float>(Light.Color[1]),
			static_cast<float>(Light.Color[2]), 1.f);
	}
	return Spot;
}

bool AAbyssZoneActor::GetGrade(FAbyssZoneGrade& Out) const
{
	Out = FAbyssZoneGrade();
	if (!SubDungeonState.IsValid() || !SubDungeonState->Spec.bValid)
	{
		return false;
	}
	const FAbyssSubDungeonState& Sub = *SubDungeonState;
	double Ambient[3];
	AbyssSubDungeonRules::AmbientAt(Sub.Spec, Sub.Alpha, Ambient);
	Out.AmbientCeil = FLinearColor(static_cast<float>(Ambient[0]), static_cast<float>(Ambient[1]), static_cast<float>(Ambient[2]),
		static_cast<float>(Sub.Spec.Ceil));
	const AbyssSubDungeonRules::FGradeLight& Hero = Sub.Spec.Hero;
	if (Hero.IsOn())
	{
		Out.HeroColorPower = FLinearColor(static_cast<float>(Hero.Color[0] * Hero.Gain), static_cast<float>(Hero.Color[1] * Hero.Gain),
			static_cast<float>(Hero.Color[2] * Hero.Gain), static_cast<float>(Hero.Power));   // clamped where it is read (ReadLight)
		Out.HeroRadiusCm = static_cast<float>(Hero.RadiusTiles * AbyssUnits::TileUU);
	}
	return true;
}

FAbyssSubDungeonStatus AAbyssZoneActor::GetSubDungeonStatus() const
{
	FAbyssSubDungeonStatus Out;
	if (!SubDungeonState.IsValid())
	{
		return Out;
	}
	const FAbyssSubDungeonState& Sub = *SubDungeonState;
	Out.bInside = Sub.bInside;
	Out.bCutFromRock = Sub.bCutFromRock;
	Out.bGraded = Sub.Spec.bValid;
	Out.LampsExpected = Sub.LampsExpected;
	Out.bThemeResolved = Sub.bThemedWall && Sub.bThemedFloor;
	Out.WallTiles = Sub.WallTiles;
	Out.WallBlocks = Sub.WallBlocks;
	Out.Lamps = Sub.Lamps.Num();
	for (const FAbyssSubDungeonLamp& Lamp : Sub.Lamps)
	{
		Out.LampsLit += Lamp.bLit ? 1 : 0;
	}
	Out.bCleansing = Sub.Cleanse.Phase == AbyssSubDungeonRules::ECleansePhase::Playing;
	Out.bSequenceFinished = Sub.Cleanse.bFinished;
	Out.CleanseAlpha = static_cast<float>(Sub.Alpha);
	return Out;
}

float AAbyssZoneActor::GetSunScale()
{
	return FMath::Max(0.f, CVarAbyssSunScale.GetValueOnGameThread());
}

void AAbyssZoneActor::ApplyQuality(const FAbyssQualityProfile& Quality)
{
	using namespace AbyssZonePrivate;
	QualityProfile = Quality;
	if (Sun != nullptr)
	{
		// DECISIONS P10 (revised, art pass; binding over ue58-platform.md 6.2 / 6.8; audit F7: one cascade): CSM with 1
		// cascade on desktop (every tier) and on high-tier mobile; low / mid mobile have no shadow-depth pass at all
		// (blob shadows only, matching UAbyssWorldBuilder's bCsm = !mobile || tier >= 2). Device profiles cap
		// r.Shadow.CSM.MaxMobileCascades the same way; the world builder sets r.Shadow.MaxCSMResolution & co. The
		// distance follows the camera (ApplyViewDistance).
		const bool bShadows = Quality.bMobile ? Quality.Tier >= 2 : true;
		Sun->SetCastShadows(bShadows);
		Sun->SetDynamicShadowCascades(AbyssQualityRules::SunCascades(Quality.bMobile));
		Sun->SetCascadeDistributionExponent(CascadeDistributionExponent);
		// The 5 % fade at the shadow distance (audit F1: it was a console variable that does not exist).
		Sun->SetShadowDistanceFadeoutFraction(AbyssQualityRules::SunShadowFadeoutFraction);
		// Screen-space contact shadows (the feet / blade on the ground) on desktop balanced / high / epic.
		const float Contact = !Quality.bMobile && Quality.Tier >= 1 ? ContactShadowLength : 0.f;
		if (!FMath::IsNearlyEqual(Sun->ContactShadowLength, Contact))
		{
			Sun->ContactShadowLength = Contact;
			Sun->MarkRenderStateDirty();
		}
		const bool bVolumetricSun = AbyssQualityRules::UsesNextGenDesktop(Quality.Tier, Quality.bMobile);
		float SunVolScatter = 0.f;
		if (bVolumetricSun)
		{
			SunVolScatter = 0.45f;
			const AbyssLabyrinthPresentationRules::EZoneMoodProfile Wave2Profile =
				AbyssLabyrinthPresentationRules::ResolveZoneMoodProfile(ZoneMapId, bLabyrinthActive, bLabyrinthCursed);
			if (Wave2Profile != AbyssLabyrinthPresentationRules::EZoneMoodProfile::Default)
			{
				const std::string ModStd = LabyrinthCursedModifier.IsNone()
					? std::string() : AbyssText::ToStd(LabyrinthCursedModifier.ToString());
				const AbyssLabyrinthPresentationRules::FMoodAtmosphereProfile Atmo =
					AbyssLabyrinthPresentationRules::EvaluateAtmosphere(Wave2Profile, ModStd, LabyrinthFloorNumber);
				SunVolScatter = Atmo.SunVolumetricScattering;
			}
			else if (const AbyssChapter2PresentationRules::EChapter2MoodProfile Ch2Profile =
					static_cast<AbyssChapter2PresentationRules::EChapter2MoodProfile>(ResolveActiveChapter2MoodProfile());
				Ch2Profile != AbyssChapter2PresentationRules::EChapter2MoodProfile::Default)
			{
				const AbyssChapter2PresentationRules::FChapter2AtmosphereProfile Ch2Atmo =
					AbyssChapter2PresentationRules::EvaluateChapter2Atmosphere(Ch2Profile);
				SunVolScatter = Ch2Atmo.SunVolumetricScattering;
			}
			else if (const AbyssChapter1PresentationRules::EChapter1MoodProfile Ch1Profile =
					static_cast<AbyssChapter1PresentationRules::EChapter1MoodProfile>(ResolveActiveChapter1MoodProfile());
				Ch1Profile != AbyssChapter1PresentationRules::EChapter1MoodProfile::Default)
			{
				const AbyssChapter1PresentationRules::FChapter1AtmosphereProfile Ch1Atmo =
					AbyssChapter1PresentationRules::EvaluateChapter1Atmosphere(Ch1Profile);
				SunVolScatter = Ch1Atmo.SunVolumetricScattering;
			}
			else if (const FLateChapterAtmo LateAtmo = EvaluateLateChapterAtmo(Theme); LateAtmo.bValid)
			{
				SunVolScatter = LateAtmo.SunVolumetricScattering;
			}
		}
		Sun->SetVolumetricScatteringIntensity(SunVolScatter);
		Sun->SetCastVolumetricShadow(bVolumetricSun);
	}
	AppliedViewDistanceCm = -1.f;
	ApplyViewDistance();
	ApplyFog();
	ApplySkyLight();
	ApplyPostProcess();
}

void AAbyssZoneActor::UpdateView(float CameraDistanceCm)
{
	using namespace AbyssZonePrivate;
	if (CameraDistanceCm > 1.f)
	{
		ViewDistanceCm = CameraDistanceCm;
	}
	if (AppliedViewDistanceCm <= 0.f || FMath::Abs(ViewDistanceCm - AppliedViewDistanceCm) > ViewRefitFraction * AppliedViewDistanceCm)
	{
		ApplyViewDistance();
	}
	// Look console variables, live (a handful of reads per frame).
	const float FogScale = CVarAbyssFogScale.GetValueOnGameThread();
	const int32 FogMode = CVarAbyssFog.GetValueOnGameThread();
	if (FogMode != AppliedFogMode || FogScale != AppliedFogScale)
	{
		ApplyFog();
	}
	if (CVarAbyssExposureBias.GetValueOnGameThread() != AppliedExposureBias
		|| CVarAbyssToneCurve.GetValueOnGameThread() != AppliedToneCurve
		|| CVarAbyssBloom.GetValueOnGameThread() != AppliedBloom)
	{
		ApplyPostProcess();
	}
}

void AAbyssZoneActor::ApplyViewDistance()
{
	using namespace AbyssZonePrivate;
	AppliedViewDistanceCm = ViewDistanceCm;
	if (Sun != nullptr)
	{
		Sun->SetDynamicShadowDistanceMovableLight(ShadowDistanceScale * ViewDistanceCm);
	}
	if (HeightFog != nullptr)
	{
		HeightFog->SetStartDistance(ViewDistanceCm + FogStartBeyondFocusCm);
		if (AbyssQualityRules::UsesNextGenDesktop(QualityProfile.Tier, QualityProfile.bMobile))
		{
			ApplyFog();
		}
	}
}

void AAbyssZoneActor::ApplyFog()
{
	using namespace AbyssZonePrivate;
	AppliedFogMode = CVarAbyssFog.GetValueOnGameThread();
	AppliedFogScale = CVarAbyssFogScale.GetValueOnGameThread();
	if (HeightFog == nullptr)
	{
		return;
	}
	// UE's height fog: transmittance = 2^(-ln2 x FogDensity / 1000 x height term x cm along the ray past the start),
	// capped at FogMaxOpacity. Desktop Epic (Tier 3) additionally enables 3D Volumetric Fog tuned per zone mood so
	// hearthfires, spell lights, Breach Rim violet uplight, and Pit lamps cast real volumetric light shafts through ash.
	FLinearColor EffectiveFogColor = Mood.FogColor;
	float EffectiveFogDensity = Mood.FogDensity;
	float EffectiveFogMaxOpacity = Mood.FogMaxOpacity;
	const AbyssBreachPresentationRules::FBreachStormBlend BreachStorm =
		AbyssBreachPresentationRules::EvaluateBreachStormAtmosphere(bBreachStormActive, BreachInstabilityTier, BreachProximity);
	if (BreachStorm.bActive && BreachStorm.BlendWeight > 0.f)
	{
		const FLinearColor StormFogColor = AbyssWorldUtil::ColorFromRgb(BreachStorm.StormFogColorRgb);
		EffectiveFogColor = FMath::Lerp(EffectiveFogColor, StormFogColor, BreachStorm.BlendWeight * 0.65f);
		EffectiveFogDensity = FMath::Min(
			FMath::Lerp(EffectiveFogDensity, BreachStorm.FogDensityTarget, BreachStorm.BlendWeight),
			AbyssBreachPresentationRules::MaxBreachFogDensity);
		EffectiveFogMaxOpacity = FMath::Min(
			FMath::Lerp(EffectiveFogMaxOpacity, BreachStorm.FogMaxOpacityTarget, BreachStorm.BlendWeight),
			AbyssBreachPresentationRules::MaxBreachFogOpacity);
	}
	const AbyssChapter2PresentationRules::FEclipseArenaAtmosphere EclipseAtmo =
		AbyssChapter2PresentationRules::EvaluateEclipseArenaAtmosphere(
			bEclipseArenaActive, EclipseBlendAlpha, EclipseArenaRadiusCm, EclipseOutsideFactor);
	if (EclipseAtmo.bActive && EclipseAtmo.BlendAlpha > 0.f)
	{
		const FLinearColor EclipseFog = AbyssWorldUtil::ColorFromRgb(EclipseAtmo.EclipseFogColorRgb);
		EffectiveFogColor = FMath::Lerp(EffectiveFogColor, EclipseFog, EclipseAtmo.BlendAlpha * 0.85f);
		EffectiveFogDensity = FMath::Min(
			FMath::Lerp(EffectiveFogDensity, EclipseAtmo.FogDensityTarget, EclipseAtmo.BlendAlpha),
			AbyssChapter2PresentationRules::MaxChapter2FogDensity);
		EffectiveFogMaxOpacity = FMath::Min(
			FMath::Lerp(EffectiveFogMaxOpacity, EclipseAtmo.FogMaxOpacityTarget, EclipseAtmo.BlendAlpha),
			AbyssChapter2PresentationRules::MaxChapter2FogOpacity);
	}

	const bool bVolumetric = AbyssQualityRules::UsesNextGenDesktop(QualityProfile.Tier, QualityProfile.bMobile);
	const bool bOn = AppliedFogMode != 0 && ((EffectiveFogMaxOpacity > 0.f && EffectiveFogDensity > 0.f) || bVolumetric);
	HeightFog->SetVisibility(bOn);
	HeightFog->SetFogInscatteringColor(EffectiveFogColor);
	HeightFog->SetFogMaxOpacity(EffectiveFogMaxOpacity);
	HeightFog->SetFogDensity(EffectiveFogDensity * FogDensityToUE * FMath::Max(0.f, AppliedFogScale));
	HeightFog->SetFogHeightFalloff(FogHeightFalloff);
	HeightFog->SetDirectionalInscatteringColor(bVolumetric ? (EffectiveFogColor * 0.25f) : FLinearColor::Black);
	HeightFog->SetVolumetricFog(bOn && bVolumetric);
	if (bOn && bVolumetric)
	{
		const bool bSubDungeon = SubDungeonState.IsValid() && SubDungeonState->bInside;
		const bool bBreachMood = bMoodRegionDominant || Theme == abyss::MapTheme::Abyss || Theme == abyss::MapTheme::BreachRim;
		const AbyssLabyrinthPresentationRules::EZoneMoodProfile Wave2Profile =
			AbyssLabyrinthPresentationRules::ResolveZoneMoodProfile(ZoneMapId, bLabyrinthActive, bLabyrinthCursed);
		// Calibrated overhead volumetric fog: because UE5 volumetric fog ignores analytical StartDistance and integrates
		// across the full ~22 m camera-to-ground column, keep default albedo/emissive/extinction crisp and low so bright
		// themes (Mountain, Desert, Plains) stay sharp without milky haze or blown-out campfire fog halos.
		FLinearColor ScatterAlbedo = FMath::Lerp(EffectiveFogColor, FLinearColor(0.28f, 0.28f, 0.30f, 1.f), 0.55f);
		FLinearColor EmissiveLift = EffectiveFogColor * 0.0012f;
		float ScatteringDistribution = 0.25f;
		float ExtinctionScale = 0.16f;
		if (Wave2Profile != AbyssLabyrinthPresentationRules::EZoneMoodProfile::Default)
		{
			const std::string ModStd = LabyrinthCursedModifier.IsNone()
				? std::string() : AbyssText::ToStd(LabyrinthCursedModifier.ToString());
			const AbyssLabyrinthPresentationRules::FMoodAtmosphereProfile Atmo =
				AbyssLabyrinthPresentationRules::EvaluateAtmosphere(Wave2Profile, ModStd, LabyrinthFloorNumber);
			ScatterAlbedo = AbyssWorldUtil::ColorFromRgb(Atmo.VolumetricAlbedoRgb);
			// Keep volumetric self-emissive subtle (0.002..0.007) so the 2K Labyrinth obsidian terrain, walls,
			// heroes, and dynamic spell lights stay crisp and legible through the Blood-Moon volumetric mist.
			const float EmissiveScale = (Wave2Profile == AbyssLabyrinthPresentationRules::EZoneMoodProfile::EmberTower) ? 0.35f : 0.14f;
			EmissiveLift = FLinearColor(Atmo.VolumetricEmissiveRgb[0] * EmissiveScale,
				Atmo.VolumetricEmissiveRgb[1] * EmissiveScale,
				Atmo.VolumetricEmissiveRgb[2] * EmissiveScale, 1.f);
			ScatteringDistribution = FMath::Clamp(Atmo.VolumetricScatteringDistribution, 0.25f, 0.60f);
			ExtinctionScale = FMath::Min(Atmo.VolumetricExtinctionScale, 1.10f);
		}
		else if (const AbyssChapter2PresentationRules::EChapter2MoodProfile Ch2Profile =
				static_cast<AbyssChapter2PresentationRules::EChapter2MoodProfile>(ResolveActiveChapter2MoodProfile());
			Ch2Profile != AbyssChapter2PresentationRules::EChapter2MoodProfile::Default)
		{
			const AbyssChapter2PresentationRules::FChapter2AtmosphereProfile Ch2Atmo =
				AbyssChapter2PresentationRules::EvaluateChapter2Atmosphere(Ch2Profile);
			ScatterAlbedo = AbyssWorldUtil::ColorFromRgb(Ch2Atmo.VolumetricAlbedoRgb);
			EmissiveLift = FLinearColor(Ch2Atmo.VolumetricEmissiveRgb[0], Ch2Atmo.VolumetricEmissiveRgb[1],
				Ch2Atmo.VolumetricEmissiveRgb[2], 1.f);
			ScatteringDistribution = FMath::Clamp(Ch2Atmo.VolumetricScatteringDistribution, 0.20f,
				AbyssChapter2PresentationRules::MaxChapter2ScatteringDistribution);
			ExtinctionScale = FMath::Min(Ch2Atmo.VolumetricExtinctionScale,
				AbyssChapter2PresentationRules::MaxChapter2ExtinctionScale);
		}
		else if (const AbyssChapter1PresentationRules::EChapter1MoodProfile Ch1Profile =
				static_cast<AbyssChapter1PresentationRules::EChapter1MoodProfile>(ResolveActiveChapter1MoodProfile());
			Ch1Profile != AbyssChapter1PresentationRules::EChapter1MoodProfile::Default)
		{
			const AbyssChapter1PresentationRules::FChapter1AtmosphereProfile Ch1Atmo =
				AbyssChapter1PresentationRules::EvaluateChapter1Atmosphere(Ch1Profile);
			ScatterAlbedo = AbyssWorldUtil::ColorFromRgb(Ch1Atmo.VolumetricAlbedoRgb);
			EmissiveLift = FLinearColor(Ch1Atmo.VolumetricEmissiveRgb[0], Ch1Atmo.VolumetricEmissiveRgb[1],
				Ch1Atmo.VolumetricEmissiveRgb[2], 1.f);
			ScatteringDistribution = Ch1Atmo.VolumetricScatteringDistribution;
			ExtinctionScale = Ch1Atmo.VolumetricExtinctionScale;
		}
		else if (const FLateChapterAtmo LateAtmo = EvaluateLateChapterAtmo(Theme); LateAtmo.bValid)
		{
			// Unified Dark-Fantasy Ch3-Ch5 volumetric mist: moody dark albedo & calibrated extinction (zero milky veil, zero cartoon flatness).
			ScatterAlbedo = AbyssWorldUtil::ColorFromRgb(LateAtmo.VolumetricAlbedoRgb);
			EmissiveLift = FLinearColor(LateAtmo.VolumetricEmissiveRgb[0], LateAtmo.VolumetricEmissiveRgb[1],
				LateAtmo.VolumetricEmissiveRgb[2], 1.f);
			ScatteringDistribution = LateAtmo.VolumetricScatteringDistribution;
			ExtinctionScale = LateAtmo.VolumetricExtinctionScale;
		}
		else if (bBreachMood)
		{
			// Breach Rim / Void: crisp dark violet-crimson atmospheric haze without milky washout.
			ScatterAlbedo = FLinearColor(0.32f, 0.16f, 0.28f, 1.f);
			EmissiveLift = FLinearColor(0.0022f, 0.0007f, 0.0018f, 1.f);
			ScatteringDistribution = 0.32f;
			ExtinctionScale = 0.22f;
		}
		else if (bSubDungeon)
		{
			// Pit of the Faithful: dark catacomb mist catching lamp & spell shafts.
			ScatterAlbedo = FMath::Lerp(ScatterAlbedo, FLinearColor(0.38f, 0.40f, 0.46f, 1.f), 0.35f);
			EmissiveLift = FLinearColor(0.0015f, 0.0018f, 0.0025f, 1.f);
			ScatteringDistribution = 0.34f;
			ExtinctionScale = 0.42f;
		}
		// Wave 3: non-destructive Breach storm volumetric haze blend (calibrated so ground visibility stays crisp).
		if (BreachStorm.bActive && BreachStorm.BlendWeight > 0.f)
		{
			const FLinearColor StormAlbedo = AbyssWorldUtil::ColorFromRgb(BreachStorm.VolumetricAlbedoRgb);
			const FLinearColor StormEmissive(BreachStorm.VolumetricEmissiveRgb[0], BreachStorm.VolumetricEmissiveRgb[1],
				BreachStorm.VolumetricEmissiveRgb[2], 1.f);
			ScatterAlbedo = FMath::Lerp(ScatterAlbedo, StormAlbedo, BreachStorm.BlendWeight * 0.72f);
			EmissiveLift = FMath::Lerp(EmissiveLift, StormEmissive, BreachStorm.BlendWeight);
			EmissiveLift.R = FMath::Min(EmissiveLift.R, AbyssBreachPresentationRules::MaxBreachVolumetricEmissive);
			EmissiveLift.G = FMath::Min(EmissiveLift.G, AbyssBreachPresentationRules::MaxBreachVolumetricEmissive);
			EmissiveLift.B = FMath::Min(EmissiveLift.B, AbyssBreachPresentationRules::MaxBreachVolumetricEmissive);
			ScatteringDistribution = FMath::Clamp(
				FMath::Lerp(ScatteringDistribution, BreachStorm.VolumetricScatteringDistribution, BreachStorm.BlendWeight),
				0.25f, AbyssBreachPresentationRules::MaxBreachScatteringDistribution);
			ExtinctionScale = FMath::Min(
				FMath::Lerp(ExtinctionScale, BreachStorm.VolumetricExtinctionScale, BreachStorm.BlendWeight),
				AbyssBreachPresentationRules::MaxBreachExtinctionScale);
		}
		// Wave 4: non-destructive Volgan Act-3 Eclipse pitch-indigo volumetric shroud (calibrated for crisp ring clarity).
		if (EclipseAtmo.bActive && EclipseAtmo.BlendAlpha > 0.f)
		{
			const FLinearColor EclipseAlbedo = AbyssWorldUtil::ColorFromRgb(EclipseAtmo.EclipseVolumetricAlbedoRgb);
			const FLinearColor EclipseEmissive(EclipseAtmo.EclipseVolumetricEmissiveRgb[0],
				EclipseAtmo.EclipseVolumetricEmissiveRgb[1], EclipseAtmo.EclipseVolumetricEmissiveRgb[2], 1.f);
			ScatterAlbedo = FMath::Lerp(ScatterAlbedo, EclipseAlbedo, EclipseAtmo.BlendAlpha * 0.80f);
			EmissiveLift = FMath::Lerp(EmissiveLift, EclipseEmissive, EclipseAtmo.BlendAlpha);
			EmissiveLift.R = FMath::Min(EmissiveLift.R, AbyssChapter2PresentationRules::MaxChapter2VolumetricEmissive);
			EmissiveLift.G = FMath::Min(EmissiveLift.G, AbyssChapter2PresentationRules::MaxChapter2VolumetricEmissive);
			EmissiveLift.B = FMath::Min(EmissiveLift.B, AbyssChapter2PresentationRules::MaxChapter2VolumetricEmissive);
			ScatteringDistribution = FMath::Clamp(
				FMath::Lerp(ScatteringDistribution, EclipseAtmo.VolumetricScatteringDistribution, EclipseAtmo.BlendAlpha),
				0.20f, AbyssChapter2PresentationRules::MaxChapter2ScatteringDistribution);
			ExtinctionScale = FMath::Min(
				FMath::Lerp(ExtinctionScale, EclipseAtmo.VolumetricExtinctionScale, EclipseAtmo.BlendAlpha),
				AbyssChapter2PresentationRules::MaxChapter2ExtinctionScale);
		}
		// Normalize volumetric fog optical depth against overhead camera distance (2.35x zoom has 2.35x longer air column).
		const float ZoomFogNorm = FMath::Clamp(2125.f / FMath::Max(2125.f, ViewDistanceCm), 0.35f, 1.0f);
		HeightFog->SetVolumetricFogScatteringDistribution(ScatteringDistribution);
		HeightFog->SetVolumetricFogAlbedo(ScatterAlbedo.ToFColor(/*bSRGB*/ true));
		HeightFog->SetVolumetricFogEmissive(EmissiveLift * ZoomFogNorm);
		HeightFog->SetVolumetricFogExtinctionScale(ExtinctionScale * ZoomFogNorm * FMath::Clamp(AppliedFogScale, 0.25f, 2.5f));
		HeightFog->SetVolumetricFogDistance(FMath::Clamp(ViewDistanceCm * 1.90f, 4500.f, 7500.f));
	}
}

void AAbyssZoneActor::ApplySkyLight()
{
	const bool bNextGenDesktop = AbyssQualityRules::UsesNextGenDesktop(QualityProfile.Tier, QualityProfile.bMobile);
	const bool bDarkSubDungeon = SubDungeonState.IsValid() && SubDungeonState->bInside && SubDungeonState->Alpha < 0.5;
	const AbyssLabyrinthPresentationRules::EZoneMoodProfile Wave2Profile =
		AbyssLabyrinthPresentationRules::ResolveZoneMoodProfile(ZoneMapId, bLabyrinthActive, bLabyrinthCursed);
	const bool bHasWave2Atmo = Wave2Profile != AbyssLabyrinthPresentationRules::EZoneMoodProfile::Default;
	AbyssLabyrinthPresentationRules::FMoodAtmosphereProfile Wave2Atmo;
	if (bHasWave2Atmo)
	{
		const std::string ModStd = LabyrinthCursedModifier.IsNone()
			? std::string() : AbyssText::ToStd(LabyrinthCursedModifier.ToString());
		Wave2Atmo = AbyssLabyrinthPresentationRules::EvaluateAtmosphere(Wave2Profile, ModStd, LabyrinthFloorNumber);
	}
	const AbyssChapter2PresentationRules::EChapter2MoodProfile Ch2Profile = bHasWave2Atmo
		? AbyssChapter2PresentationRules::EChapter2MoodProfile::Default
		: static_cast<AbyssChapter2PresentationRules::EChapter2MoodProfile>(ResolveActiveChapter2MoodProfile());
	const bool bHasCh2Atmo = Ch2Profile != AbyssChapter2PresentationRules::EChapter2MoodProfile::Default;
	AbyssChapter2PresentationRules::FChapter2AtmosphereProfile Ch2Atmo;
	if (bHasCh2Atmo)
	{
		Ch2Atmo = AbyssChapter2PresentationRules::EvaluateChapter2Atmosphere(Ch2Profile);
	}
	const AbyssChapter1PresentationRules::EChapter1MoodProfile Ch1Profile = (bHasWave2Atmo || bHasCh2Atmo)
		? AbyssChapter1PresentationRules::EChapter1MoodProfile::Default
		: static_cast<AbyssChapter1PresentationRules::EChapter1MoodProfile>(ResolveActiveChapter1MoodProfile());
	const bool bHasCh1Atmo = Ch1Profile != AbyssChapter1PresentationRules::EChapter1MoodProfile::Default;
	AbyssChapter1PresentationRules::FChapter1AtmosphereProfile Ch1Atmo;
	if (bHasCh1Atmo)
	{
		Ch1Atmo = AbyssChapter1PresentationRules::EvaluateChapter1Atmosphere(Ch1Profile);
	}
	const bool bUseSkyAtmo = !QualityProfile.bMobile && !bDarkSubDungeon
		&& (!bHasWave2Atmo || Wave2Atmo.bEnableSkyAtmosphere)
		&& (!bHasCh2Atmo || Ch2Atmo.bEnableSkyAtmosphere)
		&& (!bHasCh1Atmo || Ch1Atmo.bEnableSkyAtmosphere);
	if (Sun != nullptr)
	{
		// Only feed Sun into SkyAtmosphere transmittance on Epic (Tier 3) where Lumen + Volumetric Fog are active;
		// Low-High keep exact look-dev calibrated sun color without atmospheric transmittance tint shift.
		const bool bWantAtmoSun = bNextGenDesktop && bUseSkyAtmo;
		if (!bSunAtmosphereLightSet || bSunAtmosphereLightEnabled != bWantAtmoSun)
		{
			Sun->SetAtmosphereSunLight(bWantAtmoSun);
			bSunAtmosphereLightSet = true;
			bSunAtmosphereLightEnabled = bWantAtmoSun;
		}
	}
	if (SkyAtmosphere != nullptr)
	{
		// Keep SkyAtmosphere visible across desktop tiers so static RecaptureSky() captures a real sky hemisphere
		// (zero per-frame cost on Low/Balanced/High; real-time capture + Lumen sky GI on Epic).
		SkyAtmosphere->SetVisibility(bUseSkyAtmo);
	}
	if (SkyLight == nullptr)
	{
		return;
	}

	// Mood-tinted environment reflection color balanced against MPC AmbientFill (diffuse floor stays calibrated while
	// StylizedPBR metallic armor/weapons at 0.78..0.90 metallic reflect a rich moody sky + earth bounce).
	FLinearColor SkyTint = FMath::Lerp(AmbientFill, Mood.FogColor, 0.40f).GetClamped(0.22f, 1.0f);
	FLinearColor GroundBounce = FMath::Lerp(AmbientFill * 0.48f, Mood.Ambient * 0.40f, 0.5f).GetClamped(0.10f, 0.55f);
	float BaseIntensity = bDarkSubDungeon ? 0.34f : (bNextGenDesktop ? 0.65f : 0.55f);
	if (bHasWave2Atmo)
	{
		SkyTint = AbyssWorldUtil::ColorFromRgb(Wave2Atmo.SkyTintRgb).GetClamped(0.18f, 1.0f);
		GroundBounce = AbyssWorldUtil::ColorFromRgb(Wave2Atmo.GroundBounceRgb).GetClamped(0.08f, 0.55f);
		BaseIntensity = bNextGenDesktop ? (Wave2Atmo.SkyIntensity * 1.12f) : Wave2Atmo.SkyIntensity;
	}
	else if (bHasCh2Atmo)
	{
		SkyTint = AbyssWorldUtil::ColorFromRgb(Ch2Atmo.SkyTintRgb).GetClamped(0.14f, 1.0f);
		GroundBounce = AbyssWorldUtil::ColorFromRgb(Ch2Atmo.GroundBounceRgb).GetClamped(0.06f, 0.55f);
		BaseIntensity = bNextGenDesktop ? (Ch2Atmo.SkyIntensity * 1.08f) : Ch2Atmo.SkyIntensity;
	}
	else if (bHasCh1Atmo)
	{
		SkyTint = AbyssWorldUtil::ColorFromRgb(Ch1Atmo.SkyTintRgb).GetClamped(0.14f, 1.0f);
		GroundBounce = AbyssWorldUtil::ColorFromRgb(Ch1Atmo.GroundBounceRgb).GetClamped(0.06f, 0.55f);
		BaseIntensity = bNextGenDesktop ? (Ch1Atmo.SkyIntensity * 1.08f) : Ch1Atmo.SkyIntensity;
	}
	else if (const AbyssZonePrivate::FLateChapterAtmo LateAtmo = AbyssZonePrivate::EvaluateLateChapterAtmo(Theme);
		LateAtmo.bValid)
	{
		SkyTint = AbyssWorldUtil::ColorFromRgb(LateAtmo.SkyTintRgb).GetClamped(0.12f, 1.0f);
		GroundBounce = AbyssWorldUtil::ColorFromRgb(LateAtmo.GroundBounceRgb).GetClamped(0.05f, 0.55f);
		BaseIntensity = bNextGenDesktop ? (LateAtmo.SkyIntensity * 1.06f) : LateAtmo.SkyIntensity;
	}

	const AbyssChapter2PresentationRules::FEclipseArenaAtmosphere EclipseAtmo =
		AbyssChapter2PresentationRules::EvaluateEclipseArenaAtmosphere(
			bEclipseArenaActive, EclipseBlendAlpha, EclipseArenaRadiusCm, EclipseOutsideFactor);
	if (EclipseAtmo.bActive && EclipseAtmo.BlendAlpha > 0.f)
	{
		const FLinearColor EclipseSky = AbyssWorldUtil::ColorFromRgb(EclipseAtmo.EclipseSkyTintRgb);
		const FLinearColor EclipseBounce = AbyssWorldUtil::ColorFromRgb(EclipseAtmo.EclipseGroundBounceRgb);
		SkyTint = FMath::Lerp(SkyTint, EclipseSky, EclipseAtmo.BlendAlpha * 0.85f).GetClamped(0.04f, 1.0f);
		GroundBounce = FMath::Lerp(GroundBounce, EclipseBounce, EclipseAtmo.BlendAlpha * 0.85f).GetClamped(0.02f, 0.55f);
		BaseIntensity = FMath::Max(0.06f, BaseIntensity * EclipseAtmo.SkyIntensityMul);
	}

	SkyLight->SkyDistanceThreshold = bUseSkyAtmo ? 150000.f : 600.f;
	SkyLight->SetLightColor(SkyTint);
	SkyLight->SetLowerHemisphereColor(GroundBounce);
	SkyLight->SetIntensity(BaseIntensity);
	// Never enable expensive per-frame real-time sky capture (fixed overhead sun): capture once per zone or when the
	// sky dome toggles, and let live SetLightColor / SetLowerHemisphereColor / SetIntensity drive smooth mood blends.
	SkyLight->SetRealTimeCapture(false);
	if (!bSkyCaptured || bLastSkyUseAtmo != bUseSkyAtmo)
	{
		SkyLight->RecaptureSky();
		bSkyCaptured = true;
		bLastSkyUseAtmo = bUseSkyAtmo;
	}
}

void AAbyssZoneActor::ApplyPostProcess()
{
	using namespace AbyssZonePrivate;
	AppliedExposureBias = CVarAbyssExposureBias.GetValueOnGameThread();
	AppliedToneCurve = CVarAbyssToneCurve.GetValueOnGameThread();
	AppliedBloom = CVarAbyssBloom.GetValueOnGameThread();
	if (PostProcess == nullptr)
	{
		return;
	}
	FPostProcessSettings& S = PostProcess->Settings;
	S = FPostProcessSettings();

	// Stable toon colours (ue58-platform.md 6.7): manual exposure, recalibrated for the tone curve (P14).
	S.bOverride_AutoExposureMethod = true;
	S.AutoExposureMethod = EAutoExposureMethod::AEM_Manual;
	S.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	S.AutoExposureApplyPhysicalCameraExposure = false;
	S.bOverride_AutoExposureBias = true;
	// The brightness setting (U1, settings.json video.brightness: log2 of 0.5..1.5) adds to the calibrated bias.
	AppliedUserExposureEv = UserExposureEv;
	S.AutoExposureBias = AppliedExposureBias + AppliedUserExposureEv;
	// DECISIONS P14 (art pass): a partial filmic tone curve on every tier (Film* keep the engine defaults), no blue
	// correction / gamut expansion, no local exposure.
	S.bOverride_ToneCurveAmount = true;
	S.ToneCurveAmount = FMath::Clamp(AppliedToneCurve >= 0.f ? AppliedToneCurve : ToneCurveFallback, 0.f, 1.f);
	S.bOverride_BlueCorrection = true;
	S.BlueCorrection = 0.f;
	S.bOverride_ExpandGamut = true;
	S.ExpandGamut = 0.f;
	S.bOverride_LocalExposureHighlightContrastScale = true;
	S.LocalExposureHighlightContrastScale = 1.f;
	S.bOverride_LocalExposureShadowContrastScale = true;
	S.LocalExposureShadowContrastScale = 1.f;
	S.bOverride_MotionBlurAmount = true;
	S.MotionBlurAmount = 0.f;
	S.bOverride_SceneFringeIntensity = true;
	S.SceneFringeIntensity = 0.f;
	// Film grain (5.1+ FilmGrain*; the legacy GrainIntensity fields are *_DEPRECATED). 0 is the default; kept explicit.
	S.bOverride_FilmGrainIntensity = true;
	S.FilmGrainIntensity = 0.f;

	// SSAO (P14): desktop balanced / high only (r.AmbientOcclusionLevels 1 / 2 from the world builder), composited by
	// M_AF_PP_AOComposite when the content build made it. Low tier and mobile: none.
	const bool bAO = !QualityProfile.bMobile && QualityProfile.Tier >= 1;
	S.bOverride_AmbientOcclusionIntensity = true;
	S.AmbientOcclusionIntensity = bAO ? AOIntensity : 0.f;
	if (bAO)
	{
		S.bOverride_AmbientOcclusionRadius = true;
		S.AmbientOcclusionRadius = AORadiusCm;
		S.bOverride_AmbientOcclusionQuality = true;
		S.AmbientOcclusionQuality = AOQuality;
	}

	// Bloom (balanced / high only).
	S.bOverride_BloomIntensity = true;
	const float Bloom = AppliedBloom >= 0.f ? AppliedBloom : (ArtBloomStrength > 0.f ? ArtBloomStrength : 0.6f);
	S.BloomIntensity = QualityProfile.bBloom ? Bloom : 0.f;
	S.bOverride_BloomThreshold = true;
	S.BloomThreshold = 1.f;

	// Mood vignette (dark mood colour at the edges).
	S.bOverride_VignetteIntensity = true;
	S.VignetteIntensity = QualityProfile.bColorGrading ? Mood.VignetteAlpha * 0.9f : 0.f;

	S.WeightedBlendables.Array.Reset();
	if (QualityProfile.bColorGrading)
	{
		// DECISIONS P14: the engine's grade at 55 % of the zone mood (no exact web grade): ambient multiply -> gain (at half
		// its alpha), saturation (+6 %) / contrast, lift -> shadows offset, gain -> highlights offset. The web haze is the
		// height fog now (no global ColorOffset).
		const float K = GradeMoodFraction;
		const FLinearColor AmbientMul = FMath::Lerp(FLinearColor::White, Mood.Ambient, Mood.AmbientAlpha * 0.5f);
		S.bOverride_ColorGain = true;
		S.ColorGain = FVector4(AmbientMul.R, AmbientMul.G, AmbientMul.B, 1.0);
		S.bOverride_ColorSaturation = true;
		S.ColorSaturation = FVector4(1.0, 1.0, 1.0, GradeSaturationBoost * (1.f + (Mood.Saturation - 1.f) * K));
		S.bOverride_ColorContrast = true;
		S.ColorContrast = FVector4(1.0, 1.0, 1.0, 1.f + (Mood.Contrast - 1.f) * K);
		S.bOverride_ColorOffsetShadows = true;
		S.ColorOffsetShadows = FVector4(Mood.Lift.X * K, Mood.Lift.Y * K, Mood.Lift.Z * K, 0.0);
		S.bOverride_ColorOffsetHighlights = true;
		S.ColorOffsetHighlights = FVector4(Mood.Gain.X * K, Mood.Gain.Y * K, Mood.Gain.Z * K, 0.0);
	}
	const bool bAOComposite = bAO && AOCompositeMaterial != nullptr;
	if (bAOComposite)
	{
		S.WeightedBlendables.Array.Add(FWeightedBlendable(1.f, AOCompositeMaterial));
	}
	// The composite darkens the visible ground only: the terrain alone renders custom depth while it is bound, and a pixel
	// is ground where the scene depth reaches it (hlsl.ao_composite_node). Characters, props and foliage keep their
	// colour: the lit toon's GBuffer normal is the constant KeyLightDir (P11), which classic SSAO orients its hemisphere by.
	bTerrainAOComposite = bAOComposite;
	if (TerrainMesh != nullptr)
	{
		TerrainMesh->SetRenderCustomDepth(bAOComposite);
	}
	for (UProceduralMeshComponent* ChunkComp : TerrainChunkMeshes)
	{
		if (ChunkComp != nullptr)
		{
			ChunkComp->SetRenderCustomDepth(bAOComposite);
		}
	}
	PostProcess->MarkRenderStateDirty();
}

// =====================================================================================================================
// Occlusion fade and story focus
// =====================================================================================================================

void AAbyssZoneActor::UpdateOcclusion(TConstArrayView<FVector> Targets, TConstArrayView<FVector> LootTargets,
	const FVector& CameraLocation, float DeltaSec)
{
	using namespace AbyssZonePrivate;
	if (Occluders.Num() == 0)
	{
		return;
	}
	OcclusionCoveringScratch.Reset();
	TSet<int32>& Covering = OcclusionCoveringScratch;
	const int32 TargetCount = Targets.Num() + LootTargets.Num();
	for (int32 TargetIndex = 0; TargetIndex < TargetCount; ++TargetIndex)
	{
		// Characters first (R1 occluders only); ground loot fades only the low dressing (bLootOnly), with a narrower
		// footprint. Trees, walls and camp structures never fade for loot: ground loot persists, so such a fade would
		// last until pickup (the web draws loot behind its decor, ZoneScene.dropLootAtPosition; the nameplate stays).
		const bool bLoot = TargetIndex >= Targets.Num();
		const FVector& Target = bLoot ? LootTargets[TargetIndex - Targets.Num()] : Targets[TargetIndex];
		const double SlackCm = bLoot ? LootOccluderSlackCm : OccluderSlackCm;
		const FVector ToCamera = CameraLocation - Target;
		const FVector2D Flat(ToCamera.X, ToCamera.Y);
		const double FlatLength = Flat.Size();
		if (FlatLength < 1.0)
		{
			continue;
		}
		const FVector2D Dir = Flat / FlatLength;
		const double TanElevation = ToCamera.Z / FlatLength;
		// Buckets around the target, extended toward the camera (tall props up to ~10 m in front can cover it).
		const FIntPoint Centre = BucketOf(Target);
		for (int32 By = Centre.Y - 2; By <= Centre.Y + 2; ++By)
		{
			for (int32 Bx = Centre.X - 2; Bx <= Centre.X + 2; ++Bx)
			{
				const TArray<int32>* Bucket = OccluderBuckets.Find(FIntPoint(Bx, By));
				if (Bucket == nullptr)
				{
					continue;
				}
				for (const int32 Index : *Bucket)
				{
					const FOccluder& Occluder = Occluders[Index];
					if (Occluder.bLootOnly != bLoot || Occluder.bSuppressed)
					{
						continue;
					}
					const FVector2D Rel(Occluder.Location.X - Target.X, Occluder.Location.Y - Target.Y);
					const double Along = FVector2D::DotProduct(Rel, Dir);
					if (Along < -Occluder.RadiusCm || Along > 1200.0)
					{
						continue;
					}
					const double Lateral = FMath::Abs(FVector2D::CrossProduct(Dir, Rel));
					if (Occluder.bStructure)
					{
						// A set-piece structure (belfry, cottage, name wall): its upright bounding cylinder.
						if (AbyssSetPieceRules::StructureCoversRay(Along, Lateral, Target.Z - Occluder.Location.Z, TanElevation,
							Occluder.RadiusCm, Occluder.HeightCm))
						{
							Covering.Add(Index);
						}
						continue;
					}
					if (Occluder.bEllipsoid)
					{
						// R1 decor: a target standing behind the prop (15.6; behind its centre, seen from the camera)
						// whose ray toward the camera enters the prop's bounds ellipsoid.
						const double SemiHeightCm = Occluder.HeightCm * 0.5;
						if (Along >= 0.0 && Lateral <= Occluder.RadiusCm
							&& EllipsoidCoversRay(Along, Lateral, Target.Z - Occluder.Location.Z - SemiHeightCm, TanElevation,
								Occluder.RadiusCm, SemiHeightCm))
						{
							Covering.Add(Index);
						}
						continue;
					}
					if (Lateral > Occluder.RadiusCm + SlackCm)
					{
						continue;
					}
					const double RayZ = Target.Z + FMath::Max(0.0, Along - Occluder.RadiusCm * 0.5) * TanElevation;
					if (RayZ < Occluder.Location.Z + Occluder.HeightCm)
					{
						Covering.Add(Index);
					}
				}
			}
		}
	}

	// Ghost mode (abyss.FadeGhost) can change with the quality tier or the console: re-apply every faded occluder then.
	const bool bGhostMode = UseFadeGhosts();
	const bool bModeChanged = bGhostMode != bFadeGhostMode;
	bFadeGhostMode = bGhostMode;
	OcclusionDirtyScratch.Reset();
	OcclusionDirtyGhostsScratch.Reset();
	TSet<int32>& Dirty = OcclusionDirtyScratch;
	TSet<int32>& DirtyGhosts = OcclusionDirtyGhostsScratch;
	const float Blend = FMath::Min(1.f, DeltaSec / FadeTimeConstantSec);

	// Only evaluate occluders currently covering a target or actively fading/ghosted (O(~15) vs scanning 2,000+ every frame).
	for (const int32 Index : Covering)
	{
		ActiveFadingOccluders.Add(Index);
	}
	TArray<int32, TInlineAllocator<32>> Finished;
	for (const int32 Index : ActiveFadingOccluders)
	{
		FOccluder& Occluder = Occluders[Index];
		const bool bNowCovering = Covering.Contains(Index);
		const float Target = bNowCovering ? Occluder.FadeTarget : 0.f;
		if (Occluder.Fade == Target && !(bModeChanged && (Occluder.Fade > 0.f || Occluder.bGhosted)))
		{
			if (!bNowCovering && Occluder.Fade <= 0.f && !Occluder.bGhosted)
			{
				Finished.Add(Index);
			}
			continue;
		}
		float Fade = Occluder.Fade + (Target - Occluder.Fade) * Blend;
		if (FMath::Abs(Fade - Target) < 0.02f)
		{
			Fade = Target;
		}
		Occluder.Fade = Fade;
		ApplyOccluderFade(Index, bGhostMode, Dirty, DirtyGhosts);
		if (!bNowCovering && Occluder.Fade <= 0.f && !Occluder.bGhosted)
		{
			Finished.Add(Index);
		}
	}
	for (const int32 Index : Finished)
	{
		ActiveFadingOccluders.Remove(Index);
	}
	// Incremental instance-data update (5.4+ instance data manager); MarkRenderStateDirty would re-create the decor
	// proxy every frame of a fade (and reset its TSR history).
	for (const int32 ComponentIndex : Dirty)
	{
		AbyssWorldUtil::MarkInstancesDirty(*DecorInstanceComponents[ComponentIndex]);
	}
	for (const int32 ComponentIndex : DirtyGhosts)
	{
		UpdateFadeGhost(ComponentIndex);
	}
}

bool AAbyssZoneActor::UseFadeGhosts() const
{
	using namespace AbyssZonePrivate;
	const int32 Mode = CVarAbyssFadeGhost.GetValueOnGameThread();
	if (Mode <= 0 || FadeToonMaster == nullptr)
	{
		return false;
	}
	// Primary toon/PBR/foliage materials are BLEND_OPAQUE for Apple Silicon Early-Z/HSR, so ghost-fading onto
	// translucent twins is always preferred whenever FadeToonMaster is available (clean translucent fade, zero dither).
	return true;
}

void AAbyssZoneActor::ApplyOccluderFade(int32 Index, bool bGhostMode, TSet<int32>& DirtyComponents, TSet<int32>& DirtyGhosts)
{
	FOccluder& Occluder = Occluders[Index];
	UInstancedStaticMeshComponent* Component =
		DecorInstanceComponents.IsValidIndex(Occluder.Component) ? DecorInstanceComponents[Occluder.Component].Get() : nullptr;
	if (Component == nullptr)
	{
		return;
	}
	const bool bWasGhosted = Occluder.bGhosted;
	const float MinFade = bWasGhosted ? AbyssZonePrivate::GhostLeaveFade : AbyssZonePrivate::GhostEnterFade;
	const bool bGhost = bGhostMode && Occluder.Fade >= MinFade && GetFadeGhost(Occluder.Component) != nullptr;
	if (bGhost != bWasGhosted)
	{
		FFadeGhost& Ghost = FadeGhosts[Occluder.Component];
		if (bGhost)
		{
			Ghost.Occluders.Add(Index);
			// Primary mesh is BLEND_OPAQUE (Early-Z): collapse its scale to 0 while the translucent ghost draws in its place.
			FTransform HiddenTransform = Occluder.Transform;
			HiddenTransform.SetScale3D(FVector::ZeroVector);
			Component->UpdateInstanceTransform(Occluder.Instance, HiddenTransform, /*bWorldSpace*/ true, /*bMarkRenderStateDirty*/ false, /*bTeleport*/ true);
		}
		else
		{
			Ghost.Occluders.Remove(Index);
			Component->UpdateInstanceTransform(Occluder.Instance, Occluder.Transform, /*bWorldSpace*/ true, /*bMarkRenderStateDirty*/ false, /*bTeleport*/ true);
		}
		Ghost.bDirty = true;
		Occluder.bGhosted = bGhost;
		DirtyComponents.Add(Occluder.Component);
	}
	// Keep custom-data Fade updated (for legacy/fallback masked materials when FadeToonMaster is absent).
	if (!bGhost || !bWasGhosted)
	{
		Component->SetCustomDataValue(Occluder.Instance, AbyssDecorIcd::Fade, bGhost ? 1.f : Occluder.Fade, false);
		DirtyComponents.Add(Occluder.Component);
	}
	if (bGhost || bWasGhosted)
	{
		DirtyGhosts.Add(Occluder.Component);
	}
}

UInstancedStaticMeshComponent* AAbyssZoneActor::GetFadeGhost(int32 ComponentIndex)
{
	if (!FadeGhosts.IsValidIndex(ComponentIndex) || !FadeGhostComponents.IsValidIndex(ComponentIndex)
		|| !DecorInstanceComponents.IsValidIndex(ComponentIndex))
	{
		return nullptr;
	}
	FFadeGhost& Ghost = FadeGhosts[ComponentIndex];
	if (!Ghost.bResolved)
	{
		Ghost.bResolved = true;
		UInstancedStaticMeshComponent* Source = DecorInstanceComponents[ComponentIndex].Get();
		FadeGhostComponents[ComponentIndex] = Source != nullptr ? CreateFadeGhost(*Source) : nullptr;
	}
	UInstancedStaticMeshComponent* GhostComponent = FadeGhostComponents[ComponentIndex].Get();
	// Uncooked runs: not while the dressing itself waits for its shaders, nor while the ghost's materials compile (the
	// dithered fade stays meanwhile instead of a ghost drawn with the engine default material).
	if (GhostComponent == nullptr || ShaderGatedComponents.Contains(ComponentIndex) || GateUntilShadersReady(*GhostComponent))
	{
		return nullptr;
	}
	return GhostComponent;
}

UInstancedStaticMeshComponent* AAbyssZoneActor::CreateFadeGhost(UInstancedStaticMeshComponent& Source)
{
	using namespace AbyssZonePrivate;
	UStaticMesh* Mesh = Source.GetStaticMesh();
	if (Mesh == nullptr)
	{
		return nullptr;
	}
	// Slot materials of the ghost: the toon body -> its translucent twin with the instance's parameters (palette
	// textures, look scalars); the ink hull -> hidden (a blended inverted hull would show its far side through the
	// body; BodyOpacity 0 makes M_AF_Outline's mask keep no pixel). Any other master: no ghost, the dither stays.
	const FName ToonName(TEXT("M_AF_Toon"));
	const FName StylizedPbrName(TEXT("M_AF_StylizedPBR"));
	const FName ToonFoliageName(TEXT("M_AF_Toon_Foliage"));
	const FName OutlineName(TEXT("M_AF_Outline"));
	const FName OutlineFoliageName(TEXT("M_AF_Outline_Foliage"));
	TArray<UMaterialInterface*, TInlineAllocator<4>> Materials;
	const int32 NumMaterials = Source.GetNumMaterials();
	for (int32 Slot = 0; Slot < NumMaterials; ++Slot)
	{
		UMaterialInterface* Material = Source.GetMaterial(Slot);
		UMaterial* Base = Material != nullptr ? Material->GetBaseMaterial() : nullptr;
		const FName BaseName = Base != nullptr ? Base->GetFName() : NAME_None;
		UMaterialInterface* Twin = (BaseName == ToonName || BaseName == StylizedPbrName) ? FadeToonMaster.Get()
			: (BaseName == ToonFoliageName ? FadeFoliageMaster.Get() : nullptr);
		if (Twin != nullptr)
		{
			UMaterialInstanceDynamic* Body = UMaterialInstanceDynamic::Create(Twin, this);
			if (Body == nullptr)
			{
				return nullptr;
			}
			if (UMaterialInstance* Instance = Cast<UMaterialInstance>(Material))
			{
				Body->CopyParameterOverrides(Instance);
			}
			Materials.Add(Body);
		}
		else if (BaseName == OutlineName || BaseName == OutlineFoliageName)
		{
			// M_AF_Outline is BLEND_OPAQUE for Early-Z: hide the ghost's hull using a translucent FadeToonMaster at 0 opacity.
			UMaterialInterface* InvisibleMaster = FadeToonMaster.Get() != nullptr ? FadeToonMaster.Get() : Material;
			UMaterialInstanceDynamic* Hull = UMaterialInstanceDynamic::Create(InvisibleMaster, this);
			if (Hull == nullptr)
			{
				return nullptr;
			}
			Hull->SetScalarParameterValue(FName(TEXT("BodyOpacity")), 0.f);
			Materials.Add(Hull);
		}
		else
		{
			return nullptr;
		}
	}
	if (Materials.Num() == 0)
	{
		return nullptr;
	}
	UInstancedStaticMeshComponent* Ghost = NewObject<UInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
	Ghost->SetStaticMesh(Mesh);
	Ghost->SetMobility(EComponentMobility::Movable);
	Ghost->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Ghost->SetGenerateOverlapEvents(false);
	Ghost->SetCanEverAffectNavigation(false);
	Ghost->SetNumCustomDataFloats(AbyssDecorIcd::Count);
	// The hidden source instance keeps casting the shadow (M_AF_Toon's shadow pass ignores the instance fade).
	Ghost->SetCastShadow(false);
	// Translucent sorting: the default priority, like the slime shell; water (-2) and blob shadows (-10) draw before,
	// VFX (1 / 2) after.
	Ghost->SetTranslucentSortPriority(0);
	for (int32 Slot = 0; Slot < Materials.Num(); ++Slot)
	{
		Ghost->SetMaterial(Slot, Materials[Slot]);
	}
	Ghost->SetupAttachment(SceneRoot);
	Ghost->SetVisibility(false);   // shown while it holds instances (UpdateFadeGhost)
	Ghost->RegisterComponent();
	UE_LOG(LogAbyss, Verbose, TEXT("Fade ghost created for %s"), *Mesh->GetName());
	return Ghost;
}

void AAbyssZoneActor::UpdateFadeGhost(int32 ComponentIndex)
{
	using namespace AbyssZonePrivate;
	UInstancedStaticMeshComponent* Ghost =
		FadeGhostComponents.IsValidIndex(ComponentIndex) ? FadeGhostComponents[ComponentIndex].Get() : nullptr;
	if (Ghost == nullptr || !FadeGhosts.IsValidIndex(ComponentIndex))
	{
		return;
	}
	FFadeGhost& State = FadeGhosts[ComponentIndex];
	const int32 Count = State.Occluders.Num();
	if (!State.bDirty && Count == 0)
	{
		return;
	}
	if (State.bDirty)
	{
		// The ghosted set changed (rare: a fade starts or ends): rebuild the few instances.
		State.bDirty = false;
		Ghost->ClearInstances();
		if (Count > 0)
		{
			TArray<FTransform> Transforms;
			Transforms.Reserve(Count);
			for (const int32 Index : State.Occluders)
			{
				Transforms.Add(Occluders[Index].Transform);
			}
			Ghost->AddInstances(Transforms, /*bShouldReturnIndices*/ false, /*bWorldSpace*/ true);
		}
		Ghost->SetVisibility(Count > 0);
	}
	const TPair<int32, int32>* Focus = FocusedStory.IsNone() ? nullptr : StoryInstances.Find(FocusedStory);
	for (int32 Slot = 0; Slot < Count; ++Slot)
	{
		const FOccluder& Occluder = Occluders[State.Occluders[Slot]];
		const bool bFocused = Focus != nullptr && Focus->Key == ComponentIndex && Focus->Value == Occluder.Instance;
		float Data[AbyssDecorIcd::Count] = {};
		Data[AbyssDecorIcd::Fade] = Occluder.Fade;   // M_AF_Toon_Fade: alpha 1 - fade
		Data[AbyssDecorIcd::Random] = Occluder.RandomValue;
		Data[AbyssDecorIcd::Highlight] = bFocused ? 1.f : 0.f;
		Ghost->SetCustomData(Slot, TArrayView<const float>(Data, AbyssDecorIcd::Count), /*bMarkRenderStateDirty*/ false);
	}
	AbyssWorldUtil::MarkInstancesDirty(*Ghost);
}

void AAbyssZoneActor::SetStoryFocus(FName DecorId)
{
	auto Apply = [this](FName Story, float Value)
	{
		const TPair<int32, int32>* Found = StoryInstances.Find(Story);
		if (Found == nullptr || !DecorInstanceComponents.IsValidIndex(Found->Key) || DecorInstanceComponents[Found->Key] == nullptr)
		{
			return;
		}
		DecorInstanceComponents[Found->Key]->SetCustomDataValue(Found->Value, AbyssDecorIcd::Highlight, Value, true);
	};
	if (FocusedStory == DecorId)
	{
		return;
	}
	const FName Previous = FocusedStory;
	if (!FocusedStory.IsNone())
	{
		Apply(FocusedStory, 0.f);
	}
	FocusedStory = DecorId;
	if (!DecorId.IsNone())
	{
		Apply(DecorId, 1.f);
	}
	// A story decoration drawn by its fade ghost shows the focus rim on the ghost (UpdateFadeGhost reads FocusedStory).
	for (const FName& Story : { Previous, DecorId })
	{
		if (const TPair<int32, int32>* Found = StoryInstances.Find(Story))
		{
			UpdateFadeGhost(Found->Key);
		}
	}
}

// =====================================================================================================================
// Wave 2: Ember Tower Sanctuary & Abyss Labyrinth 2.0 World Presentation
// =====================================================================================================================

void AAbyssZoneActor::ApplyWave2Atmosphere(bool bLive)
{
	const AbyssLabyrinthPresentationRules::EZoneMoodProfile Profile =
		AbyssLabyrinthPresentationRules::ResolveZoneMoodProfile(ZoneMapId, bLabyrinthActive, bLabyrinthCursed);
	if (Profile != AbyssLabyrinthPresentationRules::EZoneMoodProfile::Default)
	{
		const std::string ModStd = LabyrinthCursedModifier.IsNone()
			? std::string() : AbyssText::ToStd(LabyrinthCursedModifier.ToString());
		const AbyssLabyrinthPresentationRules::FMoodAtmosphereProfile Atmo =
			AbyssLabyrinthPresentationRules::EvaluateAtmosphere(Profile, ModStd, LabyrinthFloorNumber);

		// Keep exact sRGB-roundtrip agreement between Sun component and MPC_AF_Lighting SunColor.
		FColor KeyBytes = AbyssWorldUtil::ColorFromRgb(Atmo.KeyLightRgb).ToFColor(/*bSRGB*/ true);
		KeyBytes.A = 255;
		SunColor = FLinearColor(KeyBytes);
		AmbientFill = AbyssWorldUtil::ColorFromRgb(Atmo.AmbientFillRgb);
		BaseWave2RimColor = AbyssWorldUtil::ColorFromRgb(Atmo.RimLightRgb);
		RimColor = BaseWave2RimColor;

		Mood.FogColor = AbyssWorldUtil::ColorFromRgb(Atmo.FogColorRgb);
		Mood.FogDensity = FMath::Min(Atmo.FogDensity, 0.42f);
		Mood.FogMaxOpacity = FMath::Min(Atmo.FogMaxOpacity, 0.24f);
		Mood.VignetteAlpha = Atmo.VignetteAlpha;
		Mood.Contrast = Atmo.Contrast;
		Mood.Saturation = Atmo.Saturation;

		AppliedPulseScale = AbyssLabyrinthPresentationRules::EvaluatePulseScale(Atmo, AtmospherePulseClockSec);
		BaseAtmosphereSunColor = SunColor;
		BaseAtmosphereAmbientFill = AmbientFill;
		BaseAtmosphereSunIntensityScale = FMath::Max(1.08f, Atmo.KeyLightIntensityScale) * AppliedPulseScale;
		BaseAtmosphereVignetteAlpha = Mood.VignetteAlpha;
		if (Sun != nullptr)
		{
			Sun->SetLightFColor(KeyBytes);
			Sun->SetIntensity(UE_PI * BaseAtmosphereSunIntensityScale);
			const bool bVolumetricSun = AbyssQualityRules::UsesNextGenDesktop(QualityProfile.Tier, QualityProfile.bMobile);
			Sun->SetVolumetricScatteringIntensity(bVolumetricSun ? FMath::Min(Atmo.SunVolumetricScattering, 1.45f) : 0.f);
		}
	}
	else
	{
		ApplyChapter2Atmosphere(/*bLive*/ false);
		const AbyssChapter2PresentationRules::EChapter2MoodProfile Ch2Profile =
			static_cast<AbyssChapter2PresentationRules::EChapter2MoodProfile>(ResolveActiveChapter2MoodProfile());
		if (Ch2Profile == AbyssChapter2PresentationRules::EChapter2MoodProfile::Default)
		{
			ApplyChapter1Atmosphere(/*bLive*/ false);
			const AbyssChapter1PresentationRules::EChapter1MoodProfile Ch1Profile =
				static_cast<AbyssChapter1PresentationRules::EChapter1MoodProfile>(ResolveActiveChapter1MoodProfile());
			if (Ch1Profile == AbyssChapter1PresentationRules::EChapter1MoodProfile::Default)
			{
				if (const AbyssZonePrivate::FLateChapterAtmo LateAtmo = AbyssZonePrivate::EvaluateLateChapterAtmo(Theme);
					LateAtmo.bValid)
				{
					FColor KeyBytes = AbyssWorldUtil::ColorFromRgb(LateAtmo.KeyLightRgb).ToFColor(/*bSRGB*/ true);
					KeyBytes.A = 255;
					SunColor = FLinearColor(KeyBytes);
					AmbientFill = AbyssWorldUtil::ColorFromRgb(LateAtmo.AmbientFillRgb);
					BaseMoodRimColor = AbyssWorldUtil::ColorFromRgb(LateAtmo.RimLightRgb);
					RimColor = BaseMoodRimColor;

					Mood.FogColor = AbyssWorldUtil::ColorFromRgb(LateAtmo.FogColorRgb);
					Mood.FogDensity = LateAtmo.FogDensity;
					Mood.FogMaxOpacity = LateAtmo.FogMaxOpacity;
					Mood.VignetteAlpha = LateAtmo.VignetteAlpha;
					Mood.Contrast = LateAtmo.Contrast;
					Mood.Saturation = LateAtmo.Saturation;

					BaseAtmosphereSunColor = SunColor;
					BaseAtmosphereAmbientFill = AmbientFill;
					BaseAtmosphereSunIntensityScale = LateAtmo.KeyLightIntensityScale;
					BaseAtmosphereVignetteAlpha = Mood.VignetteAlpha;
					if (Sun != nullptr)
					{
						Sun->SetLightFColor(KeyBytes);
						Sun->SetIntensity(UE_PI * BaseAtmosphereSunIntensityScale);
						const bool bVolumetricSun = AbyssQualityRules::UsesNextGenDesktop(QualityProfile.Tier, QualityProfile.bMobile);
						Sun->SetVolumetricScatteringIntensity(bVolumetricSun ? LateAtmo.SunVolumetricScattering : 0.f);
					}
				}
			}
		}
	}

	ApplyEclipseAtmosphere(/*bLive*/ false);
	ApplyFog();
	ApplySkyLight();
	if (bBreachStormActive || EclipseBlendAlpha > 0.f)
	{
		ApplyBreachRimOverlay();
	}
	if (bLive)
	{
		ApplyPostProcess();
	}
}

void AAbyssZoneActor::SetLabyrinthVisualState(bool bInLabyrinth, bool bCursed, FName CursedModifierId, int32 FloorNumber)
{
	const int32 ClampedFloor = FMath::Max(1, FloorNumber);
	const bool bChanged = (bLabyrinthActive != bInLabyrinth) || (bLabyrinthCursed != bCursed)
		|| (LabyrinthCursedModifier != CursedModifierId) || (LabyrinthFloorNumber != ClampedFloor);
	bLabyrinthActive = bInLabyrinth;
	bLabyrinthCursed = bInLabyrinth && bCursed;
	LabyrinthCursedModifier = bLabyrinthCursed ? CursedModifierId : NAME_None;
	LabyrinthFloorNumber = ClampedFloor;
	if (!bChanged && bMoodApplied)
	{
		return;
	}
	AtmospherePulseClockSec = 0.0;
	ApplyWave2Atmosphere(/*bLive*/ true);
	UE_LOG(LogAbyss, Log, TEXT("Zone Labyrinth visual state: active=%d cursed=%d modifier=%s floor=%d"),
		bLabyrinthActive ? 1 : 0, bLabyrinthCursed ? 1 : 0,
		LabyrinthCursedModifier.IsNone() ? TEXT("none") : *LabyrinthCursedModifier.ToString(), LabyrinthFloorNumber);
}

void AAbyssZoneActor::TickAtmosphere(float DeltaSec)
{
	if (DeltaSec <= 0.f)
	{
		return;
	}
	if (bLabyrinthActive && bLabyrinthCursed)
	{
		AtmospherePulseClockSec += static_cast<double>(DeltaSec);
		const std::string ModStd = LabyrinthCursedModifier.IsNone()
			? std::string() : AbyssText::ToStd(LabyrinthCursedModifier.ToString());
		const AbyssLabyrinthPresentationRules::FMoodAtmosphereProfile Atmo =
			AbyssLabyrinthPresentationRules::EvaluateAtmosphere(
				AbyssLabyrinthPresentationRules::EZoneMoodProfile::LabyrinthCursed, ModStd, LabyrinthFloorNumber);
		const float Pulse = AbyssLabyrinthPresentationRules::EvaluatePulseScale(Atmo, AtmospherePulseClockSec);
		if (FMath::Abs(Pulse - AppliedPulseScale) >= 0.005f)
		{
			AppliedPulseScale = Pulse;
			if (Sun != nullptr)
			{
				Sun->SetIntensity(UE_PI * Atmo.KeyLightIntensityScale * Pulse);
			}
			RimColor = (BaseWave2RimColor * Pulse).GetClamped(0.f, 2.5f);
		}
	}
	if (bBreachStormActive)
	{
		BreachPulseClockSec += static_cast<double>(DeltaSec);
		const AbyssBreachPresentationRules::FBreachStormBlend Storm =
			AbyssBreachPresentationRules::EvaluateBreachStormAtmosphere(true, BreachInstabilityTier, BreachProximity);
		const float Pulse = AbyssBreachPresentationRules::EvaluateBreachPulseScale(Storm, BreachPulseClockSec);
		if (FMath::Abs(Pulse - AppliedBreachPulseScale) >= 0.005f)
		{
			AppliedBreachPulseScale = Pulse;
			ApplyBreachRimOverlay();
		}
	}
	if (bEclipseArenaActive || EclipseBlendAlpha > 0.f)
	{
		const float NextAlpha = AbyssChapter2PresentationRules::StepEclipseBlendAlpha(
			EclipseBlendAlpha, bEclipseArenaActive, DeltaSec);
		if (FMath::Abs(NextAlpha - EclipseBlendAlpha) >= 0.005f
			|| (NextAlpha != EclipseBlendAlpha && (NextAlpha <= 0.f || NextAlpha >= 1.f)))
		{
			EclipseBlendAlpha = NextAlpha;
			ApplyEclipseAtmosphere(/*bLive*/ true);
		}
	}
	if (HearthLights.Num() > 0)
	{
		HearthFlickerClockSec += static_cast<double>(DeltaSec);
		for (int32 Index = 0; Index < HearthLights.Num(); ++Index)
		{
			if (UPointLightComponent* Light = HearthLights[Index].Get())
			{
				const float BaseCd = HearthBaseCandelas.IsValidIndex(Index) ? HearthBaseCandelas[Index] : 75.f;
				const double Phase = HearthPhaseOffsets.IsValidIndex(Index) ? HearthPhaseOffsets[Index] : 0.0;
				const float Flicker = AbyssChapter1PresentationRules::EvaluateHearthFlicker(HearthFlickerClockSec, Phase);
				Light->SetIntensity(FMath::Clamp(BaseCd * Flicker, 0.f, AbyssChapter1PresentationRules::HardCandelaCeiling));
			}
		}
	}
}

UStaticMesh* AAbyssZoneActor::ResolveSpecialPropMesh(FName PrimaryAssetName, TConstArrayView<FName> FallbackGameIds,
	const TCHAR* EngineFallbackPath) const
{
	UAbyssAssetLibrary* Assets = AssetLibrary.Get();
	if (Assets != nullptr)
	{
		if (!PrimaryAssetName.IsNone())
		{
			const TCHAR* PropFolders[] = {
				TEXT("/Game/Abyssfire/Props"),
				TEXT("/Game/Abyssfire/Meshes/Props"),
			};
			for (const TCHAR* Folder : PropFolders)
			{
				const FString PropsPackage = FString::Printf(TEXT("%s/%s"), Folder, *PrimaryAssetName.ToString());
				if (FPackageName::DoesPackageExist(PropsPackage))
				{
					const FSoftObjectPath PropsPath(FString::Printf(TEXT("%s.%s"), *PropsPackage, *PrimaryAssetName.ToString()));
					if (UStaticMesh* Loaded = Cast<UStaticMesh>(Assets->LoadObjectAt(PropsPath, UStaticMesh::StaticClass())))
					{
						return Loaded;
					}
				}
			}
			if (UStaticMesh* ByName = Assets->LoadStaticMeshByName(PrimaryAssetName))
			{
				return ByName;
			}
		}
		if (FallbackGameIds.Num() > 0)
		{
			if (const FAbyssArtAsset* FallbackArt = Assets->GetManifest().ResolveFirst(FallbackGameIds, 0u, PresentationTheme))
			{
				if (!FallbackArt->IsSkeletal())
				{
					if (UStaticMesh* FallbackMesh = Assets->LoadStaticMesh(*FallbackArt))
					{
						return FallbackMesh;
					}
				}
			}
		}
	}
	if (EngineFallbackPath != nullptr && *EngineFallbackPath != TEXT('\0'))
	{
		return LoadObject<UStaticMesh>(nullptr, EngineFallbackPath);
	}
	return nullptr;
}

void AAbyssZoneActor::EnsureEmberTowerDefaultProps()
{
	// Place the central Labyrinth Rift Gate on Ember Tower's rift dais so the player sees it immediately upon arrival.
	const AbyssLabyrinthPresentationRules::FLabyrinthPropDescriptor& Gate =
		AbyssLabyrinthPresentationRules::LabyrinthRiftGateDescriptor;
	SpawnOrUpdateLabyrinthProp(FName(TEXT("labyrinth_rift_gate")), GroundPoint(Gate.DefaultTileX, Gate.DefaultTileY), 0.f);

	// Initialize baseline Ruin-stage wing pedestals until SyncEmberTowerWingVisuals updates them from HomesteadSnapshot.
	if (WingVisualSlots.Num() == 0)
	{
		TArray<TPair<FName, int32>> DefaultStages;
		DefaultStages.Reserve(static_cast<int32>(AbyssLabyrinthPresentationRules::EmberTowerWingCount));
		for (const AbyssLabyrinthPresentationRules::FEmberTowerWingBase& Wing : AbyssLabyrinthPresentationRules::EmberTowerWings)
		{
			DefaultStages.Emplace(FName(*AbyssText::ToFString(Wing.WingId)), 0);
		}
		SyncEmberTowerWingVisuals(DefaultStages);
	}
}

void AAbyssZoneActor::SyncEmberTowerWingVisuals(const TArray<TPair<FName, int32>>& WingStages)
{
	if (SceneRoot == nullptr)
	{
		return;
	}
	const bool bDesktopShadows = !QualityProfile.bMobile && QualityProfile.Tier >= 2;
	const bool bVolumetric = AbyssQualityRules::UsesNextGenDesktop(QualityProfile.Tier, QualityProfile.bMobile);

	for (const TPair<FName, int32>& Entry : WingStages)
	{
		const std::string WingStd = AbyssText::ToStd(Entry.Key.ToString());
		AbyssLabyrinthPresentationRules::FEmberTowerWingVisual Visual;
		if (!AbyssLabyrinthPresentationRules::ResolveEmberTowerWingVisual(WingStd, Entry.Value, Visual))
		{
			continue;
		}
		int32 SlotIndex = INDEX_NONE;
		if (const int32* Existing = WingVisualSlots.Find(Entry.Key))
		{
			SlotIndex = *Existing;
		}
		else
		{
			SlotIndex = SpecialPropMeshes.Num();
			UStaticMeshComponent* MeshComp = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
			MeshComp->SetMobility(EComponentMobility::Movable);
			MeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			MeshComp->SetGenerateOverlapEvents(false);
			MeshComp->SetCanEverAffectNavigation(false);
			MeshComp->SetCastShadow(bDesktopShadows);
			MeshComp->SetupAttachment(SceneRoot);
			MeshComp->RegisterComponent();

			UPointLightComponent* LightComp = NewObject<UPointLightComponent>(this, NAME_None, RF_Transient);
			LightComp->SetMobility(EComponentMobility::Movable);
			LightComp->SetIntensityUnits(ELightUnits::Candelas);
			LightComp->bUseInverseSquaredFalloff = true;
			LightComp->SetSourceRadius(16.f);
			LightComp->SetSoftSourceRadius(26.f);
			LightComp->SetCastShadows(false);
			LightComp->SetCastVolumetricShadow(false);
			LightComp->SetupAttachment(SceneRoot);
			LightComp->RegisterComponent();

			SpecialPropMeshes.Add(MeshComp);
			SpecialPropLights.Add(LightComp);
			WingVisualSlots.Add(Entry.Key, SlotIndex);
		}

		const FVector GroundPos = GroundPoint(Visual.TileX, Visual.TileY);
		if (SpecialPropMeshes.IsValidIndex(SlotIndex) && SpecialPropMeshes[SlotIndex] != nullptr)
		{
			UStaticMeshComponent* MeshComp = SpecialPropMeshes[SlotIndex].Get();
			if (MeshComp->GetStaticMesh() == nullptr)
			{
				const FName PrimaryMesh(*AbyssText::ToFString(Visual.PrimaryMeshName));
				const FName Fallbacks[] = { FName(*AbyssText::ToFString(Visual.FallbackMeshName)), FName(TEXT("camp_hearth")) };
				if (UStaticMesh* Mesh = ResolveSpecialPropMesh(PrimaryMesh, Fallbacks, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")))
				{
					MeshComp->SetStaticMesh(Mesh);
				}
			}
			MeshComp->SetWorldLocationAndRotation(GroundPos, FRotator(0.f, Visual.YawDeg + MeshYawOffsetDeg, 0.f));
			MeshComp->SetWorldScale3D(FVector(Visual.PropScale));
			MeshComp->SetVisibility(MeshComp->GetStaticMesh() != nullptr);
		}
		if (SpecialPropLights.IsValidIndex(SlotIndex) && SpecialPropLights[SlotIndex] != nullptr)
		{
			UPointLightComponent* LightComp = SpecialPropLights[SlotIndex].Get();
			const float CalibratedCd = FMath::Clamp(Visual.LightIntensityCd,
				AbyssLabyrinthPresentationRules::MinWingLightCd, AbyssLabyrinthPresentationRules::MaxWingLightCd);
			LightComp->SetWorldLocation(GroundPos + FVector(0.0, 0.0, static_cast<double>(Visual.LightHeightCm)));
			LightComp->SetLightColor(AbyssWorldUtil::ColorFromRgb(Visual.LightColorRgb), /*bSRGB*/ true);
			LightComp->SetIntensity(CalibratedCd);
			LightComp->SetAttenuationRadius(Visual.LightRadiusCm);
			LightComp->SetVolumetricScatteringIntensity(bVolumetric ? 1.8f : 0.f);
			LightComp->SetVisibility(true);
		}
	}
}

void AAbyssZoneActor::SpawnOrUpdateLabyrinthProp(FName PropId, const FVector& WorldPos, float YawDeg)
{
	if (SceneRoot == nullptr || PropId.IsNone())
	{
		return;
	}
	const std::string PropStd = AbyssText::ToStd(PropId.ToString());
	const AbyssLabyrinthPresentationRules::FLabyrinthPropDescriptor* Desc =
		AbyssLabyrinthPresentationRules::FindLabyrinthPropDescriptor(PropStd);
	if (Desc == nullptr)
	{
		return;
	}
	const FName CanonicalKey(*AbyssText::ToFString(Desc->PropId));
	const bool bDesktopShadows = !QualityProfile.bMobile && QualityProfile.Tier >= 2;
	const bool bVolumetric = AbyssQualityRules::UsesNextGenDesktop(QualityProfile.Tier, QualityProfile.bMobile);

	int32 SlotIndex = INDEX_NONE;
	if (const int32* Existing = LabyrinthPropSlots.Find(CanonicalKey))
	{
		SlotIndex = *Existing;
	}
	else
	{
		SlotIndex = SpecialPropMeshes.Num();
		UStaticMeshComponent* MeshComp = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
		MeshComp->SetMobility(EComponentMobility::Movable);
		MeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		MeshComp->SetGenerateOverlapEvents(false);
		MeshComp->SetCanEverAffectNavigation(false);
		MeshComp->SetCastShadow(bDesktopShadows);
		MeshComp->SetupAttachment(SceneRoot);
		MeshComp->RegisterComponent();

		UPointLightComponent* LightComp = NewObject<UPointLightComponent>(this, NAME_None, RF_Transient);
		LightComp->SetMobility(EComponentMobility::Movable);
		LightComp->SetIntensityUnits(ELightUnits::Candelas);
		LightComp->bUseInverseSquaredFalloff = true;
		LightComp->SetSourceRadius(20.f);
		LightComp->SetSoftSourceRadius(32.f);
		LightComp->SetCastShadows(false);
		LightComp->SetCastVolumetricShadow(false);
		LightComp->SetupAttachment(SceneRoot);
		LightComp->RegisterComponent();

		SpecialPropMeshes.Add(MeshComp);
		SpecialPropLights.Add(LightComp);
		LabyrinthPropSlots.Add(CanonicalKey, SlotIndex);
	}

	if (SpecialPropMeshes.IsValidIndex(SlotIndex) && SpecialPropMeshes[SlotIndex] != nullptr)
	{
		UStaticMeshComponent* MeshComp = SpecialPropMeshes[SlotIndex].Get();
		if (MeshComp->GetStaticMesh() == nullptr)
		{
			const FName PrimaryAsset(*AbyssText::ToFString(Desc->AssetName));
			const FName Fallbacks[] = {
				FName(*AbyssText::ToFString(Desc->ManifestGameId)),
				FName(*AbyssText::ToFString(Desc->FallbackGameIds[0])),
				FName(*AbyssText::ToFString(Desc->FallbackGameIds[1])),
			};
			const FString EngineFallback = AbyssText::ToFString(Desc->EngineFallbackMeshPath);
			if (UStaticMesh* Mesh = ResolveSpecialPropMesh(PrimaryAsset, Fallbacks, *EngineFallback))
			{
				MeshComp->SetStaticMesh(Mesh);
			}
		}
		MeshComp->SetWorldLocationAndRotation(WorldPos, FRotator(0.f, YawDeg + MeshYawOffsetDeg, 0.f));
		MeshComp->SetWorldScale3D(FVector(Desc->DefaultScale));
		MeshComp->SetVisibility(MeshComp->GetStaticMesh() != nullptr);
	}
	if (SpecialPropLights.IsValidIndex(SlotIndex) && SpecialPropLights[SlotIndex] != nullptr)
	{
		UPointLightComponent* LightComp = SpecialPropLights[SlotIndex].Get();
		const float CalibratedCd = FMath::Clamp(Desc->AccentLightCd,
			AbyssLabyrinthPresentationRules::MinWingLightCd, AbyssLabyrinthPresentationRules::MaxWingLightCd);
		LightComp->SetWorldLocation(WorldPos + FVector(0.0, 0.0, static_cast<double>(Desc->AccentLightHeightCm)));
		LightComp->SetLightColor(AbyssWorldUtil::ColorFromRgb(Desc->AccentLightRgb), /*bSRGB*/ true);
		LightComp->SetIntensity(CalibratedCd);
		LightComp->SetAttenuationRadius(Desc->AccentLightRadiusCm);
		LightComp->SetVolumetricScatteringIntensity(bVolumetric ? 2.2f : 0.f);
		LightComp->SetVisibility(true);
	}
}

// =====================================================================================================================
// Wave 3: Dynamic Breach Fissure Atmosphere & World Props
// =====================================================================================================================

void AAbyssZoneActor::ApplyBreachRimOverlay()
{
	const AbyssLabyrinthPresentationRules::EZoneMoodProfile Wave2Profile =
		AbyssLabyrinthPresentationRules::ResolveZoneMoodProfile(ZoneMapId, bLabyrinthActive, bLabyrinthCursed);
	FLinearColor EffectiveRim = (Wave2Profile != AbyssLabyrinthPresentationRules::EZoneMoodProfile::Default)
		? (BaseWave2RimColor * AppliedPulseScale)
		: BaseMoodRimColor;

	if (bBreachStormActive)
	{
		const AbyssBreachPresentationRules::FBreachStormBlend Storm =
			AbyssBreachPresentationRules::EvaluateBreachStormAtmosphere(true, BreachInstabilityTier, BreachProximity);
		if (Storm.bActive && Storm.RimTintWeight > 0.f)
		{
			const FLinearColor StormRim = AbyssWorldUtil::ColorFromRgb(Storm.RimLightTintRgb);
			EffectiveRim = FMath::Lerp(EffectiveRim, StormRim, Storm.RimTintWeight) * AppliedBreachPulseScale;
		}
	}

	const AbyssChapter2PresentationRules::FEclipseArenaAtmosphere EclipseAtmo =
		AbyssChapter2PresentationRules::EvaluateEclipseArenaAtmosphere(
			bEclipseArenaActive, EclipseBlendAlpha, EclipseArenaRadiusCm, EclipseOutsideFactor);
	if (EclipseAtmo.bActive && EclipseAtmo.BlendAlpha > 0.f)
	{
		const FLinearColor EclipseRim = AbyssWorldUtil::ColorFromRgb(EclipseAtmo.EclipseRimRgb);
		EffectiveRim = FMath::Lerp(EffectiveRim, EclipseRim, EclipseAtmo.BlendAlpha * 0.72f);
	}
	RimColor = EffectiveRim.GetClamped(0.f, 2.5f);
}

void AAbyssZoneActor::SetBreachStormState(bool bActive, const FVector& WorldPos, float RadiusCm, int32 InstabilityTier)
{
	const int32 ClampedTier = AbyssBreachPresentationRules::ClampInstabilityTier(InstabilityTier);
	const float SafeRadiusCm = FMath::Max(100.f, RadiusCm);
	const bool bWasActive = bBreachStormActive;
	const bool bChanged = (bBreachStormActive != bActive)
		|| (bActive && (!BreachStormCenter.Equals(WorldPos, 1.0)
			|| !FMath::IsNearlyEqual(BreachStormRadiusCm, SafeRadiusCm, 1.f)
			|| BreachInstabilityTier != ClampedTier));

	bBreachStormActive = bActive;
	if (bActive)
	{
		BreachStormCenter = WorldPos;
		BreachStormRadiusCm = SafeRadiusCm;
		BreachInstabilityTier = ClampedTier;
		if (!bWasActive)
		{
			BreachProximity = 1.f;
			BreachPulseClockSec = 0.0;
			AppliedBreachPulseScale = 1.f;
		}
	}
	else
	{
		BreachProximity = 0.f;
		BreachPulseClockSec = 0.0;
		AppliedBreachPulseScale = 1.f;
	}

	if (!bChanged)
	{
		return;
	}

	// Refresh active Breach fissure prop lights to reflect the updated InstabilityTier Candela (60..130 cd).
	for (const TPair<int32, FBreachPropSlot>& Entry : BreachPropSlots)
	{
		if (Entry.Value.bActive && SpecialPropLights.IsValidIndex(Entry.Value.SlotIndex)
			&& SpecialPropLights[Entry.Value.SlotIndex] != nullptr)
		{
			const float CalibratedCd = AbyssBreachPresentationRules::EvaluateBreachPropLightCd(true, BreachInstabilityTier);
			SpecialPropLights[Entry.Value.SlotIndex]->SetIntensity(CalibratedCd);
		}
	}

	ApplyFog();
	ApplyBreachRimOverlay();
	UE_LOG(LogAbyss, Log, TEXT("Zone Breach storm state: active=%d tier=%d radiusCm=%.0f"),
		bBreachStormActive ? 1 : 0, BreachInstabilityTier, BreachStormRadiusCm);
}

void AAbyssZoneActor::UpdateBreachProximity(const FVector& HeroWorldPos)
{
	if (!bBreachStormActive)
	{
		return;
	}
	const float NewProx = AbyssBreachPresentationRules::ComputeProximityFalloff(
		HeroWorldPos.X, HeroWorldPos.Y,
		BreachStormCenter.X, BreachStormCenter.Y,
		static_cast<double>(BreachStormRadiusCm));
	if (FMath::Abs(NewProx - BreachProximity) < 0.015f)
	{
		return;
	}
	BreachProximity = NewProx;
	ApplyFog();
	ApplyBreachRimOverlay();
}

void AAbyssZoneActor::SpawnOrUpdateBreachFissureProp(int32 FissureId, const FVector& WorldPos, bool bActive)
{
	if (SceneRoot == nullptr)
	{
		return;
	}
	const AbyssBreachPresentationRules::FBreachPropDescriptor& Desc =
		AbyssBreachPresentationRules::BreachFissurePropDescriptor;
	const bool bDesktopShadows = !QualityProfile.bMobile && QualityProfile.Tier >= 2;
	const bool bVolumetric = AbyssQualityRules::UsesNextGenDesktop(QualityProfile.Tier, QualityProfile.bMobile);

	int32 SlotIndex = INDEX_NONE;
	if (FBreachPropSlot* Existing = BreachPropSlots.Find(FissureId))
	{
		SlotIndex = Existing->SlotIndex;
		Existing->bActive = bActive;
	}
	else
	{
		SlotIndex = SpecialPropMeshes.Num();
		UStaticMeshComponent* MeshComp = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
		MeshComp->SetMobility(EComponentMobility::Movable);
		MeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		MeshComp->SetGenerateOverlapEvents(false);
		MeshComp->SetCanEverAffectNavigation(false);
		MeshComp->SetCastShadow(bDesktopShadows);
		MeshComp->SetupAttachment(SceneRoot);
		MeshComp->RegisterComponent();

		UPointLightComponent* LightComp = NewObject<UPointLightComponent>(this, NAME_None, RF_Transient);
		LightComp->SetMobility(EComponentMobility::Movable);
		LightComp->SetIntensityUnits(ELightUnits::Candelas);
		LightComp->bUseInverseSquaredFalloff = true;
		LightComp->SetSourceRadius(22.f);
		LightComp->SetSoftSourceRadius(36.f);
		LightComp->SetCastShadows(false);
		LightComp->SetCastVolumetricShadow(false);
		LightComp->SetupAttachment(SceneRoot);
		LightComp->RegisterComponent();

		SpecialPropMeshes.Add(MeshComp);
		SpecialPropLights.Add(LightComp);
		BreachPropSlots.Add(FissureId, FBreachPropSlot{ SlotIndex, bActive });
	}

	if (SpecialPropMeshes.IsValidIndex(SlotIndex) && SpecialPropMeshes[SlotIndex] != nullptr)
	{
		UStaticMeshComponent* MeshComp = SpecialPropMeshes[SlotIndex].Get();
		if (MeshComp->GetStaticMesh() == nullptr)
		{
			const FName PrimaryAsset(*AbyssText::ToFString(Desc.AssetName));
			const FName Fallbacks[] = {
				FName(*AbyssText::ToFString(Desc.FallbackGameIds[0])),
				FName(*AbyssText::ToFString(Desc.FallbackGameIds[1])),
				FName(*AbyssText::ToFString(Desc.FallbackGameIds[2])),
			};
			const FString EngineFallback = AbyssText::ToFString(Desc.EngineFallbackMeshPath);
			if (UStaticMesh* Mesh = ResolveSpecialPropMesh(PrimaryAsset, Fallbacks, *EngineFallback))
			{
				MeshComp->SetStaticMesh(Mesh);
			}
		}
		const float PropScale = bActive ? Desc.ActiveScale : Desc.DormantScale;
		MeshComp->SetWorldLocationAndRotation(WorldPos, FRotator(0.f, MeshYawOffsetDeg, 0.f));
		MeshComp->SetWorldScale3D(FVector(PropScale));
		MeshComp->SetVisibility(MeshComp->GetStaticMesh() != nullptr);
	}
	if (SpecialPropLights.IsValidIndex(SlotIndex) && SpecialPropLights[SlotIndex] != nullptr)
	{
		UPointLightComponent* LightComp = SpecialPropLights[SlotIndex].Get();
		const float CalibratedCd = AbyssBreachPresentationRules::EvaluateBreachPropLightCd(bActive, BreachInstabilityTier);
		const uint32 LightRgb = bActive ? Desc.ActiveLightRgb : Desc.DormantLightRgb;
		const float LightRadiusCm = bActive ? Desc.ActiveLightRadiusCm : Desc.DormantLightRadiusCm;
		LightComp->SetWorldLocation(WorldPos + FVector(0.0, 0.0, static_cast<double>(Desc.LightHeightCm)));
		LightComp->SetLightColor(AbyssWorldUtil::ColorFromRgb(LightRgb), /*bSRGB*/ true);
		LightComp->SetIntensity(CalibratedCd);
		LightComp->SetAttenuationRadius(LightRadiusCm);
		LightComp->SetVolumetricScatteringIntensity(bVolumetric ? (bActive ? 2.4f : 1.4f) : 0.f);
		LightComp->SetVisibility(true);
	}
}

// =====================================================================================================================
// Wave 4: Chapter 2 Hanging Wood, Root Barrow, Volgan Act-3 Eclipse Darkening & Root Barrow Gate
// =====================================================================================================================

uint8 AAbyssZoneActor::ResolveActiveChapter2MoodProfile() const
{
	using namespace AbyssChapter2PresentationRules;
	if (bLabyrinthActive || AbyssThemeRules::IsEmberTowerZone(ZoneMapId))
	{
		return static_cast<uint8>(EChapter2MoodProfile::Default);
	}

	// Prefer the active resolved mood theme recorded before ApplyMoodDef (supports frame 1 dawn/cleanse loads,
	// gallows_oak region, hangwood_dawn, and barrow_cleansed transitions without one-frame lag).
	const abyss::MapTheme ActiveTheme = bHasActiveMoodDominant ? ActiveMoodDominant : Theme;
	switch (ActiveTheme)
	{
	case abyss::MapTheme::Hangwood:       return static_cast<uint8>(EChapter2MoodProfile::Hangwood);
	case abyss::MapTheme::HangwoodDawn:   return static_cast<uint8>(EChapter2MoodProfile::HangwoodDawn);
	case abyss::MapTheme::GallowsOak:     return static_cast<uint8>(EChapter2MoodProfile::GallowsOak);
	case abyss::MapTheme::Barrow:         return static_cast<uint8>(EChapter2MoodProfile::Barrow);
	case abyss::MapTheme::BarrowCleansed: return static_cast<uint8>(EChapter2MoodProfile::BarrowCleansed);
	default: break;
	}

	const bool bCleansed = SubDungeonState.IsValid() && SubDungeonState->Alpha >= 0.5;
	return static_cast<uint8>(ResolveChapter2MoodProfile(ZoneMapId, bCleansed, /*bInGallowsOakRegion*/ false));
}

void AAbyssZoneActor::ApplyChapter2Atmosphere(bool bLive)
{
	using namespace AbyssChapter2PresentationRules;
	const EChapter2MoodProfile Profile = static_cast<EChapter2MoodProfile>(ResolveActiveChapter2MoodProfile());
	if (Profile == EChapter2MoodProfile::Default)
	{
		return;
	}
	const FChapter2AtmosphereProfile Atmo = EvaluateChapter2Atmosphere(Profile);

	FColor KeyBytes = AbyssWorldUtil::ColorFromRgb(Atmo.KeyLightRgb).ToFColor(/*bSRGB*/ true);
	KeyBytes.A = 255;
	SunColor = FLinearColor(KeyBytes);
	AmbientFill = AbyssWorldUtil::ColorFromRgb(Atmo.AmbientFillRgb);
	BaseMoodRimColor = AbyssWorldUtil::ColorFromRgb(Atmo.RimLightRgb);
	RimColor = BaseMoodRimColor;

	Mood.FogColor = AbyssWorldUtil::ColorFromRgb(Atmo.FogColorRgb);
	Mood.FogDensity = FMath::Min(Atmo.FogDensity, MaxChapter2FogDensity);
	Mood.FogMaxOpacity = FMath::Min(Atmo.FogMaxOpacity, MaxChapter2FogOpacity);
	Mood.VignetteAlpha = Atmo.VignetteAlpha;
	Mood.Contrast = Atmo.Contrast;
	Mood.Saturation = Atmo.Saturation;

	BaseAtmosphereSunColor = SunColor;
	BaseAtmosphereAmbientFill = AmbientFill;
	BaseAtmosphereSunIntensityScale = Atmo.KeyLightIntensityScale;
	BaseAtmosphereVignetteAlpha = Mood.VignetteAlpha;

	if (Sun != nullptr)
	{
		Sun->SetLightFColor(KeyBytes);
		Sun->SetIntensity(UE_PI * BaseAtmosphereSunIntensityScale);
		const bool bVolumetricSun = AbyssQualityRules::UsesNextGenDesktop(QualityProfile.Tier, QualityProfile.bMobile);
		Sun->SetVolumetricScatteringIntensity(bVolumetricSun ? FMath::Min(Atmo.SunVolumetricScattering, 1.45f) : 0.f);
	}

	if (bLive)
	{
		ApplyEclipseAtmosphere(/*bLive*/ false);
		ApplyFog();
		ApplySkyLight();
		ApplyBreachRimOverlay();
		ApplyPostProcess();
	}
}

uint8 AAbyssZoneActor::ResolveActiveChapter1MoodProfile() const
{
	using namespace AbyssChapter1PresentationRules;
	if (bLabyrinthActive || AbyssThemeRules::IsEmberTowerZone(ZoneMapId))
	{
		return static_cast<uint8>(EChapter1MoodProfile::Default);
	}
	const abyss::MapTheme ActiveTheme = bHasActiveMoodDominant ? ActiveMoodDominant : Theme;
	switch (ActiveTheme)
	{
	case abyss::MapTheme::March:       return static_cast<uint8>(EChapter1MoodProfile::MarchAshDusk);
	case abyss::MapTheme::BreachRim:   return static_cast<uint8>(EChapter1MoodProfile::MarchBreachRim);
	case abyss::MapTheme::MarchDawn:   return static_cast<uint8>(EChapter1MoodProfile::MarchDawn);
	case abyss::MapTheme::Pit:         return static_cast<uint8>(EChapter1MoodProfile::PitDark);
	case abyss::MapTheme::PitCleansed: return static_cast<uint8>(EChapter1MoodProfile::PitCleansed);
	default: break;
	}
	const bool bCleansed = SubDungeonState.IsValid() && SubDungeonState->Alpha >= 0.5;
	return static_cast<uint8>(ResolveChapter1MoodProfile(ZoneMapId, bCleansed, bMoodRegionDominant));
}

void AAbyssZoneActor::ApplyChapter1Atmosphere(bool bLive)
{
	using namespace AbyssChapter1PresentationRules;
	const EChapter1MoodProfile Profile = static_cast<EChapter1MoodProfile>(ResolveActiveChapter1MoodProfile());
	if (Profile == EChapter1MoodProfile::Default)
	{
		return;
	}
	const FChapter1AtmosphereProfile Atmo = EvaluateChapter1Atmosphere(Profile);

	FColor KeyBytes = AbyssWorldUtil::ColorFromRgb(Atmo.KeyLightRgb).ToFColor(/*bSRGB*/ true);
	KeyBytes.A = 255;
	SunColor = FLinearColor(KeyBytes);
	AmbientFill = AbyssWorldUtil::ColorFromRgb(Atmo.AmbientFillRgb);
	BaseMoodRimColor = AbyssWorldUtil::ColorFromRgb(Atmo.RimLightRgb);
	RimColor = BaseMoodRimColor;

	Mood.FogColor = AbyssWorldUtil::ColorFromRgb(Atmo.FogColorRgb);
	Mood.FogDensity = Atmo.FogDensity;
	Mood.FogMaxOpacity = Atmo.FogMaxOpacity;
	Mood.VignetteAlpha = Atmo.VignetteAlpha;
	Mood.Contrast = Atmo.Contrast;
	Mood.Saturation = Atmo.Saturation;

	BaseAtmosphereSunColor = SunColor;
	BaseAtmosphereAmbientFill = AmbientFill;
	BaseAtmosphereSunIntensityScale = Atmo.KeyLightIntensityScale;
	BaseAtmosphereVignetteAlpha = Mood.VignetteAlpha;

	if (Sun != nullptr)
	{
		Sun->SetLightFColor(KeyBytes);
		Sun->SetIntensity(UE_PI * BaseAtmosphereSunIntensityScale);
		const bool bVolumetricSun = AbyssQualityRules::UsesNextGenDesktop(QualityProfile.Tier, QualityProfile.bMobile);
		Sun->SetVolumetricScatteringIntensity(bVolumetricSun ? Atmo.SunVolumetricScattering : 0.f);
	}

	if (bLive)
	{
		ApplyFog();
		ApplySkyLight();
		ApplyBreachRimOverlay();
		ApplyPostProcess();
	}
}

void AAbyssZoneActor::ApplyEclipseAtmosphere(bool bLive)
{
	using namespace AbyssChapter2PresentationRules;
	const FEclipseArenaAtmosphere EclipseAtmo = EvaluateEclipseArenaAtmosphere(
		bEclipseArenaActive, EclipseBlendAlpha, EclipseArenaRadiusCm, EclipseOutsideFactor);

	if (EclipseAtmo.bActive && EclipseAtmo.BlendAlpha > 0.f)
	{
		const FLinearColor EclipseKey = AbyssWorldUtil::ColorFromRgb(EclipseAtmo.EclipseKeyRgb);
		FColor KeyBytes = FMath::Lerp(BaseAtmosphereSunColor, EclipseKey, EclipseAtmo.BlendAlpha * 0.80f).ToFColor(/*bSRGB*/ true);
		KeyBytes.A = 255;
		SunColor = FLinearColor(KeyBytes);
		AmbientFill = (BaseAtmosphereAmbientFill * EclipseAtmo.AmbientFillMul).GetClamped(0.04f, 1.0f);
		Mood.VignetteAlpha = FMath::Lerp(BaseAtmosphereVignetteAlpha, EclipseAtmo.VignetteTarget, EclipseAtmo.BlendAlpha);

		if (Sun != nullptr)
		{
			Sun->SetLightFColor(KeyBytes);
			Sun->SetIntensity(UE_PI * BaseAtmosphereSunIntensityScale * EclipseAtmo.DirectionalIntensityMul);
		}

		// Hero / arena-center personal lantern light (`85 cd` at full eclipse, strictly <= 140 cd)
		const bool bVolumetric = AbyssQualityRules::UsesNextGenDesktop(QualityProfile.Tier, QualityProfile.bMobile);
		if (EclipseLanternLight == nullptr && SceneRoot != nullptr)
		{
			EclipseLanternLight = NewObject<UPointLightComponent>(this, NAME_None, RF_Transient);
			EclipseLanternLight->SetMobility(EComponentMobility::Movable);
			EclipseLanternLight->SetIntensityUnits(ELightUnits::Candelas);
			EclipseLanternLight->bUseInverseSquaredFalloff = true;
			EclipseLanternLight->SetSourceRadius(24.f);
			EclipseLanternLight->SetSoftSourceRadius(44.f);
			EclipseLanternLight->SetAttenuationRadius(EclipseAtmo.LanternRadiusCm);
			EclipseLanternLight->SetVolumetricScatteringIntensity(bVolumetric ? 2.0f : 0.f);
			EclipseLanternLight->SetCastShadows(false);
			EclipseLanternLight->SetCastVolumetricShadow(false);
			EclipseLanternLight->SetupAttachment(SceneRoot);
			EclipseLanternLight->RegisterComponent();
		}
		if (EclipseLanternLight != nullptr)
		{
			const float CalibratedCd = ClampEclipseLanternCandela(EclipseAtmo.LanternIntensityCd);
			EclipseLanternLight->SetWorldLocation(
				EclipseLanternFocusPos + FVector(0.0, 0.0, static_cast<double>(EclipseAtmo.LanternHeightCm)));
			EclipseLanternLight->SetLightColor(AbyssWorldUtil::ColorFromRgb(EclipseAtmo.LanternColorRgb), /*bSRGB*/ true);
			EclipseLanternLight->SetIntensity(CalibratedCd);
			bool bNeedsRenderStateDirty = false;
			if (!FMath::IsNearlyEqual(EclipseLanternLight->AttenuationRadius, EclipseAtmo.LanternRadiusCm, 1.f))
			{
				EclipseLanternLight->SetAttenuationRadius(EclipseAtmo.LanternRadiusCm);
				bNeedsRenderStateDirty = true;
			}
			const float WantVolScatter = bVolumetric ? 2.0f : 0.f;
			if (!FMath::IsNearlyEqual(EclipseLanternLight->VolumetricScatteringIntensity, WantVolScatter, 0.01f))
			{
				EclipseLanternLight->SetVolumetricScatteringIntensity(WantVolScatter);
				bNeedsRenderStateDirty = true;
			}
			const bool bWantVisible = CalibratedCd > 0.01f;
			if (EclipseLanternLight->IsVisible() != bWantVisible)
			{
				EclipseLanternLight->SetVisibility(bWantVisible);
				bNeedsRenderStateDirty = true;
			}
			if (bNeedsRenderStateDirty)
			{
				EclipseLanternLight->MarkRenderStateDirty();
			}
		}
	}
	else
	{
		// Cleanly restore base directional/ambient/vignette & extinguish personal eclipse lantern
		FColor KeyBytes = BaseAtmosphereSunColor.ToFColor(/*bSRGB*/ true);
		KeyBytes.A = 255;
		SunColor = FLinearColor(KeyBytes);
		AmbientFill = BaseAtmosphereAmbientFill;
		Mood.VignetteAlpha = BaseAtmosphereVignetteAlpha;
		if (Sun != nullptr)
		{
			Sun->SetLightFColor(KeyBytes);
			Sun->SetIntensity(UE_PI * BaseAtmosphereSunIntensityScale);
		}
		if (EclipseLanternLight != nullptr)
		{
			EclipseLanternLight->SetIntensity(0.f);
			if (EclipseLanternLight->IsVisible())
			{
				EclipseLanternLight->SetVisibility(false);
				EclipseLanternLight->MarkRenderStateDirty();
			}
		}
	}

	if (bLive)
	{
		ApplyFog();
		ApplySkyLight();
		ApplyBreachRimOverlay();
		ApplyPostProcess();
	}
}

void AAbyssZoneActor::SetEclipseArenaState(bool bActive, const FVector& CenterWorld, float RadiusCm)
{
	const float SafeRadiusCm = FMath::Max(100.f, RadiusCm);
	const bool bWasActive = bEclipseArenaActive;
	const bool bChanged = (bEclipseArenaActive != bActive)
		|| (bActive && (!EclipseArenaCenter.Equals(CenterWorld, 1.0)
			|| !FMath::IsNearlyEqual(EclipseArenaRadiusCm, SafeRadiusCm, 1.f)));

	bEclipseArenaActive = bActive;
	if (bActive)
	{
		EclipseArenaCenter = CenterWorld;
		EclipseArenaRadiusCm = SafeRadiusCm;
		if (!bWasActive)
		{
			EclipseLanternFocusPos = CenterWorld;
			EclipseOutsideFactor = 0.f;
			// Begin smooth darkening immediately; TickAtmosphere smoothly ramps EclipseBlendAlpha to 1.0.
			EclipseBlendAlpha = FMath::Max(EclipseBlendAlpha, 0.15f);
		}
	}
	else
	{
		// Clean immediate reset on bActive=false (and ClearZone).
		EclipseBlendAlpha = 0.f;
		EclipseOutsideFactor = 0.f;
		EclipseArenaCenter = FVector::ZeroVector;
		EclipseLanternFocusPos = FVector::ZeroVector;
		if (EclipseLanternLight != nullptr)
		{
			EclipseLanternLight->SetIntensity(0.f);
			if (EclipseLanternLight->IsVisible())
			{
				EclipseLanternLight->SetVisibility(false);
				EclipseLanternLight->MarkRenderStateDirty();
			}
		}
	}

	if (!bChanged && !bWasActive)
	{
		return;
	}

	ApplyEclipseAtmosphere(/*bLive*/ true);
	UE_LOG(LogAbyss, Log, TEXT("Zone Volgan Eclipse arena state: active=%d radiusCm=%.0f blend=%.2f"),
		bEclipseArenaActive ? 1 : 0, EclipseArenaRadiusCm, EclipseBlendAlpha);
}

void AAbyssZoneActor::UpdateEclipseLanternFocus(const FVector& HeroWorldPos)
{
	if (!bEclipseArenaActive)
	{
		return;
	}
	EclipseLanternFocusPos = HeroWorldPos;
	if (EclipseLanternLight != nullptr && EclipseLanternLight->IsVisible())
	{
		EclipseLanternLight->SetWorldLocation(
			EclipseLanternFocusPos + FVector(0.0, 0.0, static_cast<double>(
				AbyssChapter2PresentationRules::FEclipseArenaAtmosphere().LanternHeightCm)));
	}
	const float NewOutside = AbyssChapter2PresentationRules::EvaluateEclipseRingOutsideFactor(
		HeroWorldPos.X, HeroWorldPos.Y,
		EclipseArenaCenter.X, EclipseArenaCenter.Y,
		static_cast<double>(EclipseArenaRadiusCm));
	if (FMath::Abs(NewOutside - EclipseOutsideFactor) >= 0.015f)
	{
		EclipseOutsideFactor = NewOutside;
		ApplyEclipseAtmosphere(/*bLive*/ true);
	}
}

void AAbyssZoneActor::SpawnOrUpdateRootBarrowGate(const FVector& WorldPos, bool bSealed)
{
	if (SceneRoot == nullptr)
	{
		return;
	}
	const AbyssChapter2PresentationRules::FRootBarrowGateDescriptor& Desc =
		AbyssChapter2PresentationRules::RootBarrowGateDescriptor;
	const bool bDesktopShadows = !QualityProfile.bMobile && QualityProfile.Tier >= 2;
	const bool bVolumetric = AbyssQualityRules::UsesNextGenDesktop(QualityProfile.Tier, QualityProfile.bMobile);
	bRootBarrowGateSealed = bSealed;

	int32 SlotIndex = RootBarrowGateSlot;
	if (SlotIndex == INDEX_NONE || !SpecialPropMeshes.IsValidIndex(SlotIndex))
	{
		SlotIndex = SpecialPropMeshes.Num();
		UStaticMeshComponent* MeshComp = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
		MeshComp->SetMobility(EComponentMobility::Movable);
		MeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		MeshComp->SetGenerateOverlapEvents(false);
		MeshComp->SetCanEverAffectNavigation(false);
		MeshComp->SetCastShadow(bDesktopShadows);
		MeshComp->SetupAttachment(SceneRoot);
		MeshComp->RegisterComponent();

		UPointLightComponent* LightComp = NewObject<UPointLightComponent>(this, NAME_None, RF_Transient);
		LightComp->SetMobility(EComponentMobility::Movable);
		LightComp->SetIntensityUnits(ELightUnits::Candelas);
		LightComp->bUseInverseSquaredFalloff = true;
		LightComp->SetSourceRadius(20.f);
		LightComp->SetSoftSourceRadius(34.f);
		LightComp->SetCastShadows(false);
		LightComp->SetCastVolumetricShadow(false);
		LightComp->SetupAttachment(SceneRoot);
		LightComp->RegisterComponent();

		SpecialPropMeshes.Add(MeshComp);
		SpecialPropLights.Add(LightComp);
		RootBarrowGateSlot = SlotIndex;
	}

	UStaticMeshComponent* GateMeshComp = SpecialPropMeshes.IsValidIndex(SlotIndex) ? SpecialPropMeshes[SlotIndex].Get() : nullptr;
	if (GateMeshComp != nullptr)
	{
		if (GateMeshComp->GetStaticMesh() == nullptr)
		{
			const FName PrimaryAsset(*AbyssText::ToFString(Desc.AssetName));
			const FName Fallbacks[] = {
				FName(*AbyssText::ToFString(Desc.FallbackGameIds[0])),
				FName(*AbyssText::ToFString(Desc.FallbackGameIds[1])),
				FName(*AbyssText::ToFString(Desc.FallbackGameIds[2])),
			};
			const FString EngineFallback = AbyssText::ToFString(Desc.EngineFallbackMeshPath);
			if (UStaticMesh* Mesh = ResolveSpecialPropMesh(PrimaryAsset, Fallbacks, *EngineFallback))
			{
				GateMeshComp->SetStaticMesh(Mesh);
			}
		}
		const float PropScale = bSealed ? Desc.SealedScale : Desc.UnsealedScale;
		GateMeshComp->SetWorldLocationAndRotation(WorldPos, FRotator(0.f, MeshYawOffsetDeg, 0.f));
		GateMeshComp->SetWorldScale3D(FVector(PropScale));
		GateMeshComp->SetVisibility(GateMeshComp->GetStaticMesh() != nullptr);
	}

	if (SpecialPropLights.IsValidIndex(SlotIndex) && SpecialPropLights[SlotIndex] != nullptr)
	{
		UPointLightComponent* LightComp = SpecialPropLights[SlotIndex].Get();
		const float CalibratedCd = AbyssChapter2PresentationRules::EvaluateRootBarrowGateLightCd(bSealed);
		const uint32 LightRgb = bSealed ? Desc.SealedLightRgb : Desc.UnsealedLightRgb;
		const float LightRadiusCm = bSealed ? Desc.SealedLightRadiusCm : Desc.UnsealedLightRadiusCm;
		const FName SealSocket(*AbyssText::ToFString(Desc.SealSocketName));
		const FVector LightPos = (GateMeshComp != nullptr && GateMeshComp->DoesSocketExist(SealSocket))
			? GateMeshComp->GetSocketLocation(SealSocket)
			: (WorldPos + FVector(0.0, 0.0, static_cast<double>(Desc.LightHeightCm)));
		LightComp->SetWorldLocation(LightPos);
		LightComp->SetLightColor(AbyssWorldUtil::ColorFromRgb(LightRgb), /*bSRGB*/ true);
		LightComp->SetIntensity(CalibratedCd);
		LightComp->SetAttenuationRadius(LightRadiusCm);
		LightComp->SetVolumetricScatteringIntensity(bVolumetric ? (bSealed ? 1.3f : 2.1f) : 0.f);
		LightComp->SetVisibility(true);
		LightComp->MarkRenderStateDirty();
	}
}
