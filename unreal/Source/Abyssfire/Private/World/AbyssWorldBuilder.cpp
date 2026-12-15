#include "World/AbyssWorldBuilder.h"

#include "Abyssfire.h"
#include "Animation/AnimSequence.h"
#include "Camera/CameraComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"

#include <string>
#include <string_view>

#include "abyss/base/Enums.h"
#include "abyss/combat/HitFeedback.h"
#include "abyss/data/CombatData.h"
#include "abyss/data/DataStore.h"
#include "abyss/data/ItemData.h"
#include "abyss/data/LoreData.h"
#include "abyss/data/MapData.h"
#include "abyss/data/MonsterData.h"
#include "abyss/data/NpcData.h"
#include "abyss/data/PetData.h"
#include "abyss/data/StoryData.h"
#include "abyss/data/UiData.h"
#include "abyss/items/Inventory.h"
#include "abyss/items/Item.h"
#include "abyss/quests/Dialogue.h"
#include "abyss/quests/QuestGuide.h"
#include "abyss/quests/QuestWorld.h"
#include "abyss/sim/Events.h"
#include "abyss/sim/Snapshot.h"

#include "Actors/AbyssCharacterActor.h"
#include "Actors/AbyssCorpses.h"
#include "Actors/AbyssMonsterLookRules.h"
#include "Actors/AbyssPropActor.h"
#include "Audio/AbyssAudioSystem.h"
#include "Camera/AbyssCameraRig.h"
#include "Framework/AbyssActorRegistry.h"
#include "Framework/AbyssConsoleVars.h"
#include "Framework/AbyssGameInstance.h"
#include "Framework/AbyssPerfProbe.h"
#include "Framework/AbyssSimDriver.h"
#include "Framework/AbyssText.h"
#include "Framework/AbyssUiRoot.h"
#include "Framework/AbyssUnits.h"
#include "Input/AbyssInputSubsystem.h"
#include "Platform/AbyssPlatform.h"
#include "Platform/AbyssSettings.h"
#include "Vfx/AbyssCombatSpectacleRules.h"
#include "Vfx/AbyssTelegraphs.h"
#include "Vfx/AbyssVfxSystem.h"
#include "World/AbyssArtManifest.h"
#include "World/AbyssAssetLibrary.h"
#include "World/AbyssChapter1PresentationRules.h"
#include "World/AbyssQualityRules.h"
#include "World/AbyssSetPieceRules.h"
#include "World/AbyssSubDungeonRules.h"
#include "World/AbyssLabyrinthPresentationRules.h"
#include "World/AbyssThemeRules.h"
#include "World/AbyssWorldStateRules.h"
#include "World/AbyssZoneActor.h"

static TAutoConsoleVariable<float> CVarAbyssInkScale(
	TEXT("abyss.InkScale"),
	1.5f,
	TEXT("Ink (inverted hull) width scale, MPC_AF_Lighting InkScale (DECISIONS R3, art pass): the hull is widened to a ")
	TEXT("screen-space OutlinePx1080 x this px per 1080 rows on every tier, so at 1.5 the class widths read as px per 720 ")
	TEXT("rows (hero / weapon / NPC 3.5, monster 3.0, interactive 2.0, decor 1.4, foliage 1.2). Applied live."),
	ECVF_Default);

/** 2G stage H: the beats a quest event queued and the NPCs they name (Public/World/AbyssWorldBuilder.h). */
struct FAbyssStoryNpcHolds
{
	AbyssWorldStateRules::FStoryNpcHolds Rules;
};

struct FAbyssQualityRefresh
{
	AbyssQualityRules::FRefreshState Rules;
};

namespace AbyssWorldBuilderPrivate
{
	/** U6: a zone effect spot's own light spot, radius and colour (a lit lamp: FAbyssZoneEffectSpot) to the VFX context. */
	void CopyLightSpot(const FAbyssZoneEffectSpot& Spot, FAbyssVfxContext& Context)
	{
		Context.bHasLightSpot = Spot.bHasLightSpot;
		Context.LightSpot = Spot.LightSpot;
		Context.LightHeightCm = Spot.LightHeightCm;
		Context.LightRadiusCm = Spot.LightRadiusCm;
		Context.bHasLightColor = Spot.bHasLightColor;
		Context.LightColor = Spot.LightColor;
	}

	constexpr float NearMonsterOcclusionTiles = 6.f;   // world-map-nav.md 15.6: monsters within ~6 tiles fade props too
	constexpr float NearLootOcclusionTiles = 9.f;      // ground loot on screen around the hero fades the dressing it is in
	constexpr int32 MaxLootOcclusionTargets = 24;
	constexpr float GuideRadiusCm = 110.f;             // art-inventory-ch1.md 6.8: ~1.1 m ring around the hero
	constexpr float GuideHeightCm = 30.f;
	constexpr float FlyingHoverCm = 45.f;
	constexpr float LootFlySec = 0.3f;                 // ZoneScene.ts:4030-4065
	constexpr float QuestItemFlySec = 0.42f;           // QuestWorld.ts:286-330
	// Uncooked runs: frames after a zone build whose end waits for pending shader / asset compilation
	// (UAbyssAssetLibrary::WaitForPendingCompilation): the build frame (zone dressing, first characters, zone loops) and
	// two more for whatever the next steps spawn (pets, equipment, story props).
	constexpr int32 ZoneCompileWaitFrames = 3;

	FString ToF(std::string_view Text)
	{
		return AbyssText::ToFString(Text);
	}

	FName N(const FString& Text)
	{
		return Text.IsEmpty() ? NAME_None : FName(*Text);
	}

	bool StartsWith(const std::string& Text, std::string_view Prefix)
	{
		return Text.size() >= Prefix.size() && std::string_view(Text).substr(0, Prefix.size()) == Prefix;
	}

	/**
	 * Game ids of the entity props that can appear after a zone is built, as SpawnProp's fallback chains resolve them
	 * (keep in step): quest gather / quest-item nodes, lore pickups, random-event chests and rune pillars, revealed
	 * hidden rewards (gold pile, chest). A theme variant id (`gather_herb@march`) is matched by its plain id.
	 */
	bool IsLateEntityPropGameId(FName InGameId)
	{
		FName GameId = InGameId;
		std::string_view Base;
		std::string_view ThemeName;
		const std::string IdText = AbyssText::ToStd(InGameId.ToString());
		if (AbyssThemeRules::SplitThemedId(IdText, Base, ThemeName))
		{
			GameId = FName(*AbyssText::ToFString(Base));
		}
		static const TCHAR* const Prefixes[] = { TEXT("gather_"), TEXT("quest_item_"), TEXT("lore_") };
		static const TCHAR* const Exact[] = { TEXT("gather_node"), TEXT("decor_treasure_chest"), TEXT("treasure_chest"),
			TEXT("decor_event_puzzle_rune_pillar"), TEXT("decor_gold_pile"), TEXT("gold_pile") };
		const FString Id = GameId.ToString();
		for (const TCHAR* Prefix : Prefixes)
		{
			if (Id.StartsWith(Prefix, ESearchCase::IgnoreCase))
			{
				return true;
			}
		}
		for (const TCHAR* Name : Exact)
		{
			if (Id.Equals(Name, ESearchCase::IgnoreCase))   // FName ids compare case-insensitively
			{
				return true;
			}
		}
		return false;
	}

	/**
	 * Whether an asset is what SpawnProp resolves for one of its late entity-prop ids in a zone of presentation theme
	 * Theme: a plain id without a variant of that theme, or the theme's own variant (U1; other themes' variants are
	 * never shown there).
	 */
	bool IsLateEntityPropArtFor(const FAbyssArtManifest& Manifest, const FAbyssArtAsset& Asset, FName Theme)
	{
		for (const FName GameId : Asset.GameIds)
		{
			if (!IsLateEntityPropGameId(GameId))
			{
				continue;
			}
			std::string_view Base;
			std::string_view ThemeName;
			const std::string IdText = AbyssText::ToStd(GameId.ToString());
			if (AbyssThemeRules::SplitThemedId(IdText, Base, ThemeName))
			{
				// U6: the theme's own variant or one of a parent theme (pit shows `gather_herb@march`).
				if (!Theme.IsNone() && Manifest.ThemeChainContains(Theme, FName(*AbyssText::ToFString(ThemeName))))
				{
					return true;
				}
			}
			else if (Manifest.FindThemedGameId(GameId, Theme).IsNone())
			{
				return true;
			}
		}
		return false;
	}

	/** Loads the art of IsLateEntityPropGameId (mesh, and a skeletal chest's clips) for the current zone; returns the meshes. */
	int32 WarmLateEntityPropArt(UAbyssAssetLibrary& Assets, FName Theme)
	{
		int32 Count = 0;
		for (const FAbyssArtAsset& Asset : Assets.GetManifest().GetAssets())
		{
			if (!IsLateEntityPropArtFor(Assets.GetManifest(), Asset, Theme))
			{
				continue;
			}
			if (Asset.IsSkeletal())
			{
				if (Assets.LoadSkeletalMesh(Asset) == nullptr)
				{
					continue;
				}
				for (const FAbyssArtClip& Clip : Asset.Clips)
				{
					if (!Clip.bStaticPose)
					{
						Assets.LoadClip(Clip);
					}
				}
			}
			else if (Assets.LoadStaticMesh(Asset) == nullptr)
			{
				continue;
			}
			++Count;
		}
		return Count;
	}

	FLinearColor QualityTint(abyss::ItemQuality Quality)
	{
		switch (Quality)
		{
		case abyss::ItemQuality::Magic: return AbyssWorldUtil::ColorFromRgb(0x4F8CFF);
		case abyss::ItemQuality::Rare: return AbyssWorldUtil::ColorFromRgb(0xFFD84A);
		case abyss::ItemQuality::Legendary: return AbyssWorldUtil::ColorFromRgb(0xFF8A2A);
		case abyss::ItemQuality::Set: return AbyssWorldUtil::ColorFromRgb(0x3ECF6A);
		case abyss::ItemQuality::Normal: break;
		}
		return FLinearColor::White;
	}

	/** Lore pool colours of the web lore props (LoreProps.ts; art-inventory-ch1.md 6.7); echoes: MI_AF_Echo's tint. */
	FLinearColor LorePoolColor(const std::string& SpriteType)
	{
		if (AbyssThemeRules::IsEchoSpriteType(SpriteType)) return AbyssWorldUtil::ColorFromRgb(AbyssThemeRules::DefaultEchoRgb);
		if (SpriteType == "ancient_tablet") return AbyssWorldUtil::ColorFromRgb(0xFFC850);
		if (SpriteType == "crystal_shard") return AbyssWorldUtil::ColorFromRgb(0x66D8FF);
		if (SpriteType == "carved_stone") return AbyssWorldUtil::ColorFromRgb(0xB0D0FF);
		if (SpriteType == "rune_pillar") return AbyssWorldUtil::ColorFromRgb(0x9A7CFF);
		return AbyssWorldUtil::ColorFromRgb(0xFFE6A8);
	}

	FVector2D ToFlat(const abyss::Vec2& V)
	{
		return FVector2D(V.x, V.y);
	}

	FVector2D DirectionTo(const abyss::Vec2& From, const abyss::Vec2& To)
	{
		const FVector2D Delta(To.x - From.x, To.y - From.y);
		return Delta.IsNearlyZero(1e-6) ? FVector2D::ZeroVector : Delta.GetSafeNormal();
	}
}

// =====================================================================================================================
// Lifecycle
// =====================================================================================================================

UAbyssWorldBuilder* UAbyssWorldBuilder::Get(const UObject* WorldContextObject)
{
	const UWorld* OwningWorld = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	return OwningWorld ? OwningWorld->GetSubsystem<UAbyssWorldBuilder>() : nullptr;
}

bool UAbyssWorldBuilder::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UAbyssWorldBuilder::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UAbyssActorRegistry>();
	Collection.InitializeDependency<UAbyssVfxSystem>();
	Collection.InitializeDependency<UAbyssTelegraphSystem>();
	Collection.InitializeDependency<UAbyssCorpseLayer>();
	StoryNpcHolds = MakeShared<FAbyssStoryNpcHolds>();
	QualityRefresh = MakeShared<FAbyssQualityRefresh>();
	AbyssConsoleVars::ForgetWishes();   // a new world asserts its console variables once (the ledger outlives a PIE session)
	if (UAbyssSimDriver* Driver = Collection.InitializeDependency<UAbyssSimDriver>())
	{
		Driver->RegisterWorldView(this);
		bRegistered = true;
	}
	BindEvents();
}

void UAbyssWorldBuilder::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	BindEvents();
	RefreshQuality(/*bForce*/ true);
	EnsureCameraRig();
	EnsureHelpers();
}

void UAbyssWorldBuilder::Deinitialize()
{
	if (bRegistered)
	{
		if (UAbyssSimDriver* Driver = UAbyssSimDriver::Get(this))
		{
			Driver->UnregisterWorldView(this);
		}
		bRegistered = false;
	}
	UnbindEvents();
	DestroyEchoes();
	DestroyAllEntities(/*bKeepHero*/ false);
	if (ZoneActor != nullptr)
	{
		ZoneActor->Destroy();
		ZoneActor = nullptr;
	}
	if (CameraRig != nullptr)
	{
		CameraRig->Destroy();
		CameraRig = nullptr;
	}
	if (HelperActor != nullptr)
	{
		HelperActor->Destroy();
		HelperActor = nullptr;
	}
	ExitTitleDiorama();
	TargetRing = nullptr;
	GuideArrow = nullptr;
	WorldUi.Reset();
	Super::Deinitialize();
}

UAbyssGameInstance* UAbyssWorldBuilder::GetAbyssGameInstance() const
{
	const UWorld* OwningWorld = GetWorld();
	return OwningWorld ? Cast<UAbyssGameInstance>(OwningWorld->GetGameInstance()) : nullptr;
}

const abyss::DataStore* UAbyssWorldBuilder::GetData() const
{
	const UAbyssGameInstance* GameInstance = GetAbyssGameInstance();
	return GameInstance != nullptr && GameInstance->IsDataReady() ? GameInstance->GetData() : nullptr;
}

UAbyssAssetLibrary* UAbyssWorldBuilder::GetAssets() const
{
	return UAbyssAssetLibrary::Get(this);
}

void UAbyssWorldBuilder::BindEvents()
{
	if (bEventsBound)
	{
		return;
	}
	UAbyssGameInstance* GameInstance = GetAbyssGameInstance();
	if (GameInstance == nullptr)
	{
		return;
	}
	FAbyssEventRouter& Router = GameInstance->GetEventRouter();
	Router.On<abyss::EvCameraShake>().AddUObject(this, &UAbyssWorldBuilder::HandleCameraShake);
	Router.On<abyss::EvCameraFlash>().AddUObject(this, &UAbyssWorldBuilder::HandleCameraFlash);
	Router.On<abyss::EvZone>().AddUObject(this, &UAbyssWorldBuilder::HandleZone);
	Router.On<abyss::EvHeroDied>().AddUObject(this, &UAbyssWorldBuilder::HandleHeroDied);
	Router.On<abyss::EvHeroRespawned>().AddUObject(this, &UAbyssWorldBuilder::HandleHeroRespawned);
	Router.On<abyss::EvLevelUp>().AddUObject(this, &UAbyssWorldBuilder::HandleLevelUp);
	Router.On<abyss::EvLootDropped>().AddUObject(this, &UAbyssWorldBuilder::HandleLootDropped);
	Router.On<abyss::EvPotionDropped>().AddUObject(this, &UAbyssWorldBuilder::HandlePotionDropped);
	Router.On<abyss::EvFloatingText>().AddUObject(this, &UAbyssWorldBuilder::HandleFloatingText);
	Router.On<abyss::EvHit>().AddUObject(this, &UAbyssWorldBuilder::HandleHit);
	Router.On<abyss::EvDodgeStarted>().AddUObject(this, &UAbyssWorldBuilder::HandleDodge);
	Router.On<abyss::EvStoryStep>().AddUObject(this, &UAbyssWorldBuilder::HandleStoryStep);
	Router.On<abyss::EvStoryBeat>().AddUObject(this, &UAbyssWorldBuilder::HandleStoryBeat);
	Router.On<abyss::EvStoryDecorFocus>().AddUObject(this, &UAbyssWorldBuilder::HandleStoryDecorFocus);
	Router.On<abyss::EvEquipmentChanged>().AddUObject(this, &UAbyssWorldBuilder::HandleEquipment);
	Router.On<abyss::EvPet>().AddUObject(this, &UAbyssWorldBuilder::HandlePet);
	Router.On<abyss::EvMonsterRenamed>().AddUObject(this, &UAbyssWorldBuilder::HandleRenamed);
	Router.On<abyss::EvEmbersGained>().AddUObject(this, &UAbyssWorldBuilder::HandleEmbersGained);
	Router.On<abyss::EvLoreCollected>().AddUObject(this, &UAbyssWorldBuilder::HandleLoreCollected);
	Router.On<abyss::EvQuestUpdate>().AddUObject(this, &UAbyssWorldBuilder::HandleQuestUpdate);
	Router.On<abyss::EvAreaCleansed>().AddUObject(this, &UAbyssWorldBuilder::HandleAreaCleansed);
	Router.On<abyss::EvParry>().AddUObject(this, &UAbyssWorldBuilder::HandleParry);
	Router.On<abyss::EvPerfectDodge>().AddUObject(this, &UAbyssWorldBuilder::HandlePerfectDodge);
	Router.On<abyss::EvPoiseBroken>().AddUObject(this, &UAbyssWorldBuilder::HandlePoiseBroken);
	Router.On<abyss::EvExecution>().AddUObject(this, &UAbyssWorldBuilder::HandleExecution);
	Router.On<abyss::EvWeaponSetSwapped>().AddUObject(this, &UAbyssWorldBuilder::HandleWeaponSetSwapped);
	Router.On<abyss::EvSpiritUltimate>().AddUObject(this, &UAbyssWorldBuilder::HandleSpiritUltimate);
	Router.On<abyss::EvElementalReaction>().AddUObject(this, &UAbyssWorldBuilder::HandleElementalReaction);
	Router.On<abyss::EvPropDestroyed>().AddUObject(this, &UAbyssWorldBuilder::HandlePropDestroyed);
	Router.On<abyss::EvWallSlam>().AddUObject(this, &UAbyssWorldBuilder::HandleWallSlam);
	// Wave 2: Abyss Labyrinth 2.0, Ember Tower & Bespoke Boss Uniques.
	Router.On<abyss::EvUniqueProc>().AddUObject(this, &UAbyssWorldBuilder::HandleUniqueProc);
	Router.On<abyss::EvLabyrinthBoonOffered>().AddUObject(this, &UAbyssWorldBuilder::HandleLabyrinthBoonOffered);
	Router.On<abyss::EvLabyrinthBoonPicked>().AddUObject(this, &UAbyssWorldBuilder::HandleLabyrinthBoonPicked);
	Router.On<abyss::EvLabyrinthFloorCleared>().AddUObject(this, &UAbyssWorldBuilder::HandleLabyrinthFloorCleared);
	Router.On<abyss::EvLabyrinthRunEnded>().AddUObject(this, &UAbyssWorldBuilder::HandleLabyrinthRunEnded);
	Router.On<abyss::EvEmberTowerUpdated>().AddUObject(this, &UAbyssWorldBuilder::HandleEmberTowerUpdated);
	// Wave 3: Dynamic Breach Fissure Incursions & Visual Armor Tiers.
	Router.On<abyss::EvBreachOpened>().AddUObject(this, &UAbyssWorldBuilder::HandleBreachOpened);
	Router.On<abyss::EvBreachWaveStarted>().AddUObject(this, &UAbyssWorldBuilder::HandleBreachWaveStarted);
	Router.On<abyss::EvBreachSealed>().AddUObject(this, &UAbyssWorldBuilder::HandleBreachSealed);
	Router.On<abyss::EvBreachCollapsed>().AddUObject(this, &UAbyssWorldBuilder::HandleBreachCollapsed);
	Router.On<abyss::EvArmorTierChanged>().AddUObject(this, &UAbyssWorldBuilder::HandleArmorTierChanged);
	// Wave 4: Chapter 2 Hanging Wood overhead ambush drop-in (`hanged_one`).
	Router.On<abyss::EvMonsterAmbushDrop>().AddUObject(this, &UAbyssWorldBuilder::HandleMonsterAmbushDrop);
	Router.OnSessionEnded.AddUObject(this, &UAbyssWorldBuilder::HandleSessionEnded);
	SettingsHandle = GameInstance->OnSettingsChanged.AddUObject(this, &UAbyssWorldBuilder::ApplySettings);
	if (UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this))
	{
		VfxShakeHandle = Vfx->OnShake.AddUObject(this, &UAbyssWorldBuilder::HandleVfxShake);
		VfxKickHandle = Vfx->OnDirectionalKick.AddUObject(this, &UAbyssWorldBuilder::HandleVfxDirectionalKick);
	}
	BindAudioCues();
	ApplySettings(GameInstance->GetUserSettings());
	bEventsBound = true;
}

void UAbyssWorldBuilder::BindAudioCues()
{
	if (CueHandle.IsValid() && CueAudio.IsValid())
	{
		return;
	}
	if (UAbyssAudioSystem* Audio = UAbyssAudioSystem::Get(this))
	{
		CueHandle = Audio->OnCuePlayed.AddUObject(this, &UAbyssWorldBuilder::HandleCuePlayed);
		CueAudio = Audio;
	}
}

void UAbyssWorldBuilder::UnbindEvents()
{
	if (!bEventsBound)
	{
		return;
	}
	if (UAbyssGameInstance* GameInstance = GetAbyssGameInstance())
	{
		GameInstance->GetEventRouter().RemoveAll(this);
		GameInstance->OnSettingsChanged.Remove(SettingsHandle);
	}
	if (UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this))
	{
		Vfx->OnShake.Remove(VfxShakeHandle);
		Vfx->OnDirectionalKick.Remove(VfxKickHandle);
	}
	if (UAbyssAudioSystem* Audio = CueAudio.Get())
	{
		Audio->OnCuePlayed.Remove(CueHandle);
	}
	SettingsHandle.Reset();
	VfxShakeHandle.Reset();
	VfxKickHandle.Reset();
	CueHandle.Reset();
	CueAudio.Reset();
	bEventsBound = false;
}

void UAbyssWorldBuilder::ApplySettings(const FAbyssUserSettings& Settings)
{
	bCameraShakeEnabled = Settings.bCameraShake;
	bDamageNumbers = Settings.bDamageNumbers;
	// Brightness (U1): log2 of the 0.5..1.5 setting, added to the zone's exposure bias.
	BrightnessEv = AbyssThemeRules::BrightnessToEv(Settings.Brightness);
	if (ZoneActor != nullptr)
	{
		ZoneActor->SetUserExposureEv(BrightnessEv);
	}
	if (CameraRig != nullptr)
	{
		CameraRig->SetShakeEnabled(bCameraShakeEnabled);
		if (!bCameraShakeEnabled)
		{
			CameraRig->StopShake();
		}
	}
	RefreshQuality();
}

void UAbyssWorldBuilder::RefreshQuality(bool bForce)
{
	const AbyssPerfProbe::FScope ProbeScope(AbyssPerfProbe::ECounter::QualityRefreshCalls);
	const UAbyssGameInstance* GameInstance = GetAbyssGameInstance();
	const abyss::DataStore* Data = GetData();
	if (GameInstance == nullptr || !QualityRefresh.IsValid())
	{
		return;
	}
	const EAbyssQualityTier Tier = GameInstance->GetQualityTier();
	FAbyssQualityProfile Profile;
	switch (Tier)
	{
	case EAbyssQualityTier::Low: Profile.Tier = 0; break;
	case EAbyssQualityTier::Balanced: Profile.Tier = 1; break;
	case EAbyssQualityTier::High: Profile.Tier = 2; break;
	case EAbyssQualityTier::Epic: Profile.Tier = 3; break;
	}
	Profile.bMobile = AbyssPlatform::IsMobilePlatform();
	const int32 TableTier = FMath::Clamp(Profile.Tier, 0, 3);
	if (Data != nullptr)
	{
		const abyss::RenderQualityProfileDef& Def = Data->RenderQualityProfiles().profiles[static_cast<size_t>(TableTier)];
		Profile.MaxDynamicLights = Def.maxDynamicLights;
		Profile.LightingUpdateIntervalMs = static_cast<float>(Def.lightingUpdateIntervalMs);
		Profile.ParticleFrequencyMultiplier = static_cast<float>(Def.particleFrequencyMultiplier);
		Profile.bBloom = Def.bloom;
		Profile.bColorGrading = Def.colorGrading;
		Profile.ResolutionScale = static_cast<float>(Def.resolutionScale);
	}
	else
	{
		static const float Scales[] = { 1.f, 1.5f, 2.f, 2.f };
		Profile.ResolutionScale = Scales[TableTier];
		Profile.bBloom = Profile.bColorGrading = Profile.Tier > 0;
	}
	if (AbyssQualityRules::UsesNextGenDesktop(Profile.Tier, Profile.bMobile))
	{
		Profile.MaxDynamicLights = FMath::Max(Profile.MaxDynamicLights, AbyssQualityRules::EpicMaxDynamicLights);
		Profile.LightingUpdateIntervalMs = 16.f;
		Profile.ParticleFrequencyMultiplier = FMath::Min(Profile.ParticleFrequencyMultiplier > 0.f ? Profile.ParticleFrequencyMultiplier : 1.f, 0.85f);
		Profile.bBloom = true;
		Profile.bColorGrading = true;
		Profile.ResolutionScale = 2.f;
	}
	const float Override = AbyssPlatform::GetRenderScaleOverride();
	if (Override > 0.f)
	{
		Profile.ResolutionScale = Override;
	}
	Quality = Profile;

	// Apply on change only (audit F1, AbyssQualityRules): this runs at world begin, on settings, after each zone build
	// (forced: new receivers) and as a poll every 60th frame for the window size.
	int32 ViewportHeight = 0;
	if (GEngine != nullptr && GEngine->GameViewport != nullptr)
	{
		FVector2D Size;
		GEngine->GameViewport->GetViewportSize(Size);
		ViewportHeight = static_cast<int32>(Size.Y);
	}
	AbyssQualityRules::FProfileKey Key;
	Key.Tier = Profile.Tier;
	Key.MaxDynamicLights = Profile.MaxDynamicLights;
	Key.LightingUpdateIntervalMs = Profile.LightingUpdateIntervalMs;
	Key.ParticleFrequencyMultiplier = Profile.ParticleFrequencyMultiplier;
	Key.ResolutionScale = Profile.ResolutionScale;
	Key.bBloom = Profile.bBloom;
	Key.bColorGrading = Profile.bColorGrading;
	Key.bMobile = Profile.bMobile;
	const AbyssQualityRules::FRefreshPlan Plan = AbyssQualityRules::PlanRefresh(QualityRefresh->Rules, Key, ViewportHeight, bForce);
	if (Plan.bConsole || Plan.bProfile)
	{
		AbyssPerfProbe::Count(AbyssPerfProbe::ECounter::QualityRefreshApplied);
	}

	if (Plan.bConsole)
	{
		// Each write goes through AbyssConsoleVars: only when the value we want changed and the engine's differs, so a
		// console A/B survives; an unknown name logs one Warning and is listed by the autotest report.
		// 3D resolution cap: native 100 % uncapped on desktop Epic (Tier 3) unless overridden, else 720 x scale px.
		const float Percentage = AbyssQualityRules::ScreenPercentageForTier(
			ViewportHeight, Quality.ResolutionScale, Quality.Tier, Quality.bMobile, Override > 0.f);
		if (Percentage > 0.f)
		{
			AbyssConsoleVars::Apply(TEXT("r.ScreenPercentage"), Percentage);
		}
		if (!Quality.bMobile)
		{
			// FXAA on low, TSR otherwise (desktop deferred; mobile keeps MSAA from the config).
			AbyssConsoleVars::Apply(TEXT("r.AntiAliasingMethod"), Quality.Tier == 0 ? 1 : 4);
			// Crisp oblique ARPG clarity: 16x anisotropic filtering, TSR post-tonemap sharpen, and slight negative mip
			// bias when TSR upsamples so ground stone/moss/armor textures stay razor-sharp on 4K/5K Retina displays.
			AbyssConsoleVars::Apply(TEXT("r.MaxAnisotropy"), Quality.Tier == 0 ? 8 : 16);
			AbyssConsoleVars::Apply(TEXT("r.Tonemapper.Sharpen"), Quality.Tier == 0 ? 0.35f : 0.65f);
			const float MipBias = (Percentage > 0.f && Percentage < 95.f && Quality.Tier >= 1) ? -0.35f : 0.f;
			AbyssConsoleVars::Apply(TEXT("r.MipMapLODBias"), MipBias);
			// DECISIONS P10 (revised, art pass): sun CSM resolution per tier; cull tiny pebble/clutter shadows.
			AbyssConsoleVars::Apply(TEXT("r.Shadow.MaxCSMResolution"), Quality.Tier == 0 ? 2048 : 4096);
			AbyssConsoleVars::Apply(TEXT("r.Shadow.RadiusThreshold"), 0.025f);
			// DECISIONS P14: SSAO on balanced (1 level) / high & epic (2 levels); the zone post-process sets intensity.
			AbyssConsoleVars::Apply(TEXT("r.AmbientOcclusionLevels"), Quality.Tier == 0 ? 0 : (Quality.Tier == 1 ? 1 : 2));
			// UE 5.8 Desktop Epic (Tier 3): Lumen GI & Reflections, Virtual Shadow Maps, Volumetric Fog.
			const bool bNextGen = AbyssQualityRules::UsesNextGenDesktop(Quality.Tier, Quality.bMobile);
			AbyssConsoleVars::Apply(TEXT("r.DynamicGlobalIlluminationMethod"), bNextGen ? 1 : 0);
			AbyssConsoleVars::Apply(TEXT("r.ReflectionMethod"), bNextGen ? 1 : 0);
			AbyssConsoleVars::Apply(TEXT("r.Shadow.Virtual.Enable"), bNextGen ? 1 : 0);
			AbyssConsoleVars::Apply(TEXT("r.VolumetricFog"), bNextGen ? 1 : 0);
#if PLATFORM_MAC
			const uint32 TotalMemGb = FPlatformMemory::GetConstants().TotalPhysicalGB;
			AbyssConsoleVars::Apply(TEXT("r.Streaming.PoolSize"), TotalMemGb <= 8 ? 450 : 600);
#endif
		}
	}
	if (!Plan.bProfile)
	{
		return;
	}

	if (UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this))
	{
		Vfx->ApplyQuality(Quality);
	}
	if (UAbyssTelegraphSystem* Telegraphs = UAbyssTelegraphSystem::Get(this))
	{
		Telegraphs->ApplyQuality(Quality);   // 2G: the decal cap, the arena's outer wash (off on mobile low)
	}
	if (UAbyssCorpseLayer* Corpses = UAbyssCorpseLayer::Get(this))
	{
		Corpses->ApplyQuality(Quality);   // 2G (U3): the visible husk cap
	}
	if (ZoneActor != nullptr)
	{
		ZoneActor->ApplyQuality(Quality);
	}
	// DECISIONS P10 (revised): a blob under every character on every tier (contact / ground read), and the sun CSM cast
	// wherever the sun has one (desktop, high-tier mobile); the actor draws the blob at 0.7 alpha under CSM.
	const bool bCsm = !Quality.bMobile || Quality.Tier >= 2;
	for (const TPair<uint32, TObjectPtr<AAbyssCharacterActor>>& Pair : Characters)
	{
		if (Pair.Value != nullptr)
		{
			Pair.Value->SetShadowMode(/*bBlob*/ true, /*bCastDynamic*/ bCsm);
		}
	}
}

void UAbyssWorldBuilder::EnsureCameraRig()
{
	UWorld* OwningWorld = GetWorld();
	if (CameraRig != nullptr || OwningWorld == nullptr || !OwningWorld->HasBegunPlay())
	{
		return;
	}
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	CameraRig = OwningWorld->SpawnActor<AAbyssCameraRig>(AAbyssCameraRig::StaticClass(), FTransform::Identity, Params);
	if (CameraRig == nullptr)
	{
		return;
	}
	const abyss::DataStore* Data = GetData();
	const UAbyssAssetLibrary* Assets = GetAssets();
	FAbyssArtShading Shading;
	if (Assets != nullptr)
	{
		Shading = Assets->GetManifest().GetShading();
	}
	CameraRig->Configure(Shading, Data != nullptr ? &Data->World().constants : nullptr);
	if (const UAbyssGameInstance* GameInstance = GetAbyssGameInstance())
	{
		CameraRig->SnapZoomFactor(GameInstance->GetUserSettings().CameraZoom);
	}
	CameraRig->SetShakeEnabled(bCameraShakeEnabled);
	if (Data != nullptr)
	{
		ZoneFadeSec = static_cast<float>(Data->World().constants.zoneFadeInMs / 1000.0);
	}
}

void UAbyssWorldBuilder::EnsureHelpers()
{
	UWorld* OwningWorld = GetWorld();
	UAbyssAssetLibrary* Assets = GetAssets();
	if (HelperActor != nullptr || OwningWorld == nullptr || Assets == nullptr || !OwningWorld->HasBegunPlay())
	{
		return;
	}
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	HelperActor = OwningWorld->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
	if (HelperActor == nullptr)
	{
		return;
	}
	USceneComponent* Root = NewObject<USceneComponent>(HelperActor, TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	HelperActor->SetRootComponent(Root);
	Root->RegisterComponent();

	auto MakeComponent = [this, Root](const TCHAR* Name, UStaticMesh* Mesh, UMaterialInterface* Material)
	{
		UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(HelperActor, Name);
		Component->SetMobility(EComponentMobility::Movable);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetGenerateOverlapEvents(false);
		Component->SetCanEverAffectNavigation(false);
		Component->SetCastShadow(false);
		Component->SetStaticMesh(Mesh);
		if (Material != nullptr)
		{
			Component->SetMaterial(0, Material);
		}
		Component->SetupAttachment(Root);
		Component->SetUsingAbsoluteLocation(true);
		Component->SetUsingAbsoluteRotation(true);
		Component->SetUsingAbsoluteScale(true);
		Component->RegisterComponent();
		Component->SetVisibility(false);
		return Component;
	};
	static const TCHAR* const FxFolders[] = { TEXT("FX"), TEXT("FX/Meshes") };
	UStaticMesh* Quad = Cast<UStaticMesh>(Assets->LoadFromFolders(FxFolders, FName(TEXT("SM_FX_Quad")), UStaticMesh::StaticClass()));
	UMaterialInterface* RingMaterial = Assets->LoadMaterial(TEXT("M_AF_TargetRing"));
	if (Quad != nullptr && RingMaterial != nullptr)
	{
		TargetRing = MakeComponent(TEXT("TargetRing"), Quad, RingMaterial);
		TargetRing->SetCustomPrimitiveDataVector4(AbyssCpd::TintR, FVector4(1.0, 0.07, 0.07, 0.6));   // #FF4444 alpha .6
	}
	if (UStaticMesh* Arrow = Assets->LoadStaticMeshByName(FName(TEXT("SM_FX_GuideArrow"))))
	{
		GuideArrow = MakeComponent(TEXT("GuideArrow"), Arrow, nullptr);
	}
	GhostMaterial = Assets->LoadMaterial(TEXT("M_AF_Ghost"));
}

// =====================================================================================================================
// IAbyssWorldView: zone
// =====================================================================================================================

void UAbyssWorldBuilder::BuildZone(const abyss::Snapshot& Snap)
{
	using namespace AbyssWorldBuilderPrivate;
	const AbyssPerfProbe::FScope ProbeScope(AbyssPerfProbe::ECounter::ZoneBuilds);
	UWorld* OwningWorld = GetWorld();
	UAbyssAssetLibrary* Assets = GetAssets();
	const abyss::DataStore* Data = GetData();
	if (OwningWorld == nullptr || Assets == nullptr || Data == nullptr)
	{
		return;
	}
	EnsureCameraRig();
	EnsureHelpers();
	EnsureThemeParents();
	ExitTitleDiorama();
	if (ZoneActor != nullptr)
	{
		ZoneActor->ClearZone();
		ZoneActor->Destroy();
		ZoneActor = nullptr;
	}
	bEclipseVisualActive = false;
	EclipseVisualPhase = 0;
	EclipseVisualCenter = FVector::ZeroVector;
	EclipseVisualRadiusCm = 0.f;
	bRootBarrowGateSynced = false;
	if (UAbyssAudioSystem* Audio = UAbyssAudioSystem::Get(this))
	{
		Audio->SetEclipseMusicPhase(0);
	}
	Assets->BeginZone();

	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ZoneActor = OwningWorld->SpawnActor<AAbyssZoneActor>(AAbyssZoneActor::StaticClass(), FTransform::Identity, Params);
	if (ZoneActor == nullptr)
	{
		UE_LOG(LogAbyss, Error, TEXT("Could not spawn the zone actor"));
		return;
	}
	if (CameraRig != nullptr)
	{
		ZoneActor->UpdateView(CameraRig->GetCurrentDistance());   // shadow distance / fog start before the first frame
	}
	ZoneActor->SetUserExposureEv(BrightnessEv);
	ZoneActor->BuildZone(Snap, *Data, *Assets, Quality);
	bLabyrinthBoonPedestalPlaced = false;
	SyncedBreachFissures.Reset();
	bRootBarrowGateSynced = false;
	// Wave 2: synchronize Ember Tower wings or Labyrinth visual + adaptive music context on zone build.
	SyncWave2Presentation(Snap, /*bForce*/ true);
	// Wave 3: synchronize Breach Fissure props, storm haze, Breach music overlay & Hero Visual Armor Tier on zone build.
	SyncWave3Presentation(Snap, /*bForce*/ true);
	// Wave 4: synchronize Chapter 2 Volgan Eclipse darkening, Root Barrow Gate (`entrance_hw_barrow`) & Eclipse 4-stem music.
	SyncWave4Presentation(Snap, /*bForce*/ true);
	// U4: the set pieces' audio emitter spots (Ashwheat's barred doors knock from their knock sockets). The audio system
	// cleared the last zone's on EvZone{Exited}; its EvZone{Entered} handler runs after this build.
	BindAudioCues();
	if (UAbyssAudioSystem* Audio = UAbyssAudioSystem::Get(this))
	{
		TArray<TPair<FName, TArray<FVector2D>>> EmitterSpots;
		ZoneActor->GetSetPieceEmitterSpots(EmitterSpots);
		for (const TPair<FName, TArray<FVector2D>>& Emitter : EmitterSpots)
		{
			Audio->SetZoneEmitterSpots(Emitter.Key, Emitter.Value);
		}
		const bool bWardenFloor = bLabyrinthVisualActive && LabyrinthVisualFloor > 0 && (LabyrinthVisualFloor % 3) == 0;
		Audio->SetLabyrinthMusicContext(bLabyrinthVisualActive, bLabyrinthVisualCursed, bWardenFloor);
	}
	const FName ZoneTheme = PresentationThemeOf(Snap.zone.mapId);
	if (UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this))
	{
		// 2G review X4 (AbyssVfxBudgetRules): a themed zone's loops keep a quarter of the particle cap free for bursts, spawn
		// nothing far off screen and emit at the balanced density at most on mobile; other zones as before.
		Vfx->SetPresentationTheme(!ZoneTheme.IsNone());
	}
	if (UAbyssCorpseLayer* Corpses = !ZoneTheme.IsNone() ? UAbyssCorpseLayer::Get(this) : nullptr)
	{
		// 2G review X5: the ash twins' pipeline states precache behind the zone fade, not at the first kill's grey.
		Corpses->WarmAshPipelines(Snap);
	}
	// Ground loot (bags, gold, potions, gems, scrolls, quest items, the reward.gold coin): loaded behind the zone fade
	// instead of on the first kill, where the synchronous load (and, uncooked, the "Waiting on static mesh" build) was a
	// hitch. Uncooked, the zone entry's compile wait finishes their builds before the first frame.
	const int32 LootMeshes = Assets->LoadCategoryStaticMeshes(FName(TEXT("Pickups")));
	// Likewise the Props meshes of entity props that appear mid-zone (random-event chests and rune pillars, revealed
	// hidden rewards, quest gather nodes, lore pickups). The second playtest's log line ("Waiting on static mesh
	// /Game/Abyssfire/?rops/...", cut off) named a Props mesh: there is no Drops folder.
	const int32 LatePropMeshes = AbyssWorldBuilderPrivate::WarmLateEntityPropArt(*Assets, ZoneTheme);
	// Echo lore figures (U1): their NPC meshes and frozen clips, so reading an echo does not load on the spot.
	int32 EchoAssets = 0;
	if (const abyss::MapDef* EchoMap = Data->FindMap(Snap.zone.mapId); EchoMap != nullptr)
	{
		const AbyssThemeRules::FEchoLook EchoLook = AbyssThemeRules::ParseEchoLook(Assets->GetManifest().GetMaterialsJson().Get("MI_AF_Echo"));
		for (const abyss::LoreEntryDef* Lore : Data->Lore().ForZone(Snap.zone.mapId))
		{
			const AbyssThemeRules::FEchoEntry* Echo = Lore != nullptr && AbyssThemeRules::IsEchoSpriteType(Lore->spriteType)
				? EchoLook.Find(Lore->id) : nullptr;
			if (Echo == nullptr)
			{
				continue;
			}
			for (const AbyssThemeRules::FEchoFigure& Figure : Echo->Figures)
			{
				const FAbyssArtAsset* Art = Assets->GetManifest().FindAsset(FName(*AbyssText::ToFString(Figure.Asset)));
				const FAbyssArtAsset* ClipOwner = Figure.ClipAsset.empty() ? Art
					: Assets->GetManifest().FindAsset(FName(*AbyssText::ToFString(Figure.ClipAsset)));
				const FAbyssArtClip* Clip = ClipOwner != nullptr ? ClipOwner->FindClip(FName(*AbyssText::ToFString(Figure.Clip))) : nullptr;
				if (Art != nullptr && Art->IsSkeletal() && Assets->LoadSkeletalMesh(*Art) != nullptr && Clip != nullptr
					&& Assets->LoadClip(*Clip) != nullptr)
				{
					++EchoAssets;
				}
			}
		}
	}
	UE_LOG(LogAbyss, Log, TEXT("Zone build: %d ground-loot and %d late entity-prop meshes loaded, %d echo figures warmed"),
		LootMeshes, LatePropMeshes, EchoAssets);
	const UAbyssGameInstance* GameInstance = GetAbyssGameInstance();
	Assets->TrimToRecentZones(GameInstance != nullptr && GameInstance->IsTouchMode() ? 1 : 2);

	// Zone loops: campfires, torches, exits, the ambience volume (world-map-nav.md 14.2).
	if (UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this))
	{
		for (const FAbyssZoneEffectSpot& Spot : ZoneActor->GetEffectSpots())
		{
			FAbyssVfxContext Context;
			Context.Origin = Context.Target = Context.Point = Spot.Location;
			Context.bHasColor = Spot.bHasColor;
			Context.Color = Spot.Color;
			AbyssWorldBuilderPrivate::CopyLightSpot(Spot, Context);   // U6: a lit lamp's pool under its `light` socket
			// U1 / U6: the theme chain's variants first (camp.torch@march: the brazier's smoulder, no light pool; the Pit's
			// exit.portal@pit before exit.portal@march), else today's recipe (not for a themed-only loop: the march's
			// sealed exit plays nothing until exit.sealed@march exists).
			TArray<FName, TInlineAllocator<4>> Recipes;
			Spot.GetRecipes(Recipes);
			if (const int32 Handle = Vfx->PlayFirst(Recipes, Context))
			{
				ZoneVfxHandles.Add(Handle);
			}
		}
	}
	AmbienceHandle = 0;
	PlayingAmbience = NAME_None;
	bPlayingAmbienceColor = false;
	RefreshAmbience(Snap);

	// Actors spawned before the zone existed sit at Z = 0: they are placed on the terrain by SyncFrame. The camera
	// snaps onto the hero and the zone fades in (zoneFadeInMs).
	if (CameraRig != nullptr)
	{
		const float FocusZ = Assets->GetManifest().GetShading().CameraFocusZCm;
		const FVector HeroGround = GroundAt(Snap.hero.pos);
		const FVector SnapFocus = HeroGround + FVector(0.0, 0.0, FocusZ);
		CameraRig->EndStoryFocus();
		CameraRig->SnapToFocus(SnapFocus);
		CameraRig->FadeTo(0.f, FLinearColor::Black, ZoneFadeSec);
		// The rig only moves on its next UpdateRig, so log where the snap will put it (UpdateRig's placement without
		// shake), not the camera's current, previous-zone location.
		const FRotator SnapView(CameraRig->GetPitchDegrees(), CameraRig->GetYawDegrees(), 0.f);
		const FVector SnapCamera = SnapFocus - SnapView.Vector() * CameraRig->GetCurrentDistance();
		UE_LOG(LogAbyss, Log, TEXT("Zone camera snaps to %s pitch %.1f (distance %.0f cm, focus %s), hero ground %s"),
			*SnapCamera.ToString(), CameraRig->GetPitchDegrees(), CameraRig->GetCurrentDistance(), *SnapFocus.ToString(),
			*HeroGround.ToString());
	}
	// U6: the sub-dungeon probe of this visit (the autotest), and the grade written from the first frame. Only a
	// hand-authored sub-dungeon is a visit: the generated caves have no theme chain, lamps or grade to answer for.
	EndSubDungeonVisit();
	bGradeWritten = true;   // the next UpdateGradeCollection writes this zone's values (or the neutral ones once)
	bGradeInstanceKnown = false;   // the collection instance and its Grade* parameters are looked up once per zone
	bGradeValuesKnown = false;
	if (const FAbyssSubDungeonStatus Status = ZoneActor->GetSubDungeonStatus(); Status.bCutFromRock)
	{
		++SubDungeonProbe.Visits;
		SubDungeonProbe.bThemeResolved = Status.bThemeResolved;
		SubDungeonProbe.WallTiles = Status.WallTiles;
		SubDungeonProbe.WallBlocks = Status.WallBlocks;
		SubDungeonProbe.LampsExpected = Status.LampsExpected;
		SubDungeonProbe.Lamps = Status.Lamps;
		SubDungeonProbe.bGradeExpected = Status.bGraded;
		SubDungeonProbe.PeakLampsLit = FMath::Max(SubDungeonProbe.PeakLampsLit, Status.LampsLit);
	}
	bStoryFocusActive = false;
	bZoneBuilt = true;
	CompileWaitFrames = ZoneCompileWaitFrames;
	ReconcileMarkers(Snap);
	RefreshQuality(/*bForce*/ true);   // the new zone actor and its characters
}

void UAbyssWorldBuilder::ClearZone()
{
	if (UAbyssTelegraphSystem* Telegraphs = UAbyssTelegraphSystem::Get(this))
	{
		Telegraphs->ClearAll();   // 2G: decals, markers and their loop handles (the VFX clear below ends the loops)
	}
	if (UAbyssCorpseLayer* Corpses = UAbyssCorpseLayer::Get(this))
	{
		Corpses->ClearAll();   // 2G (U3): a zone change drops every body silently (the husk actors go with it)
	}
	if (UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this))
	{
		Vfx->ClearAll();
	}
	ZoneVfxHandles.Reset();
	AmbienceHandle = 0;
	PlayingAmbience = NAME_None;
	bPlayingAmbienceColor = false;
	DestroyEchoes();
	DestroyAllEntities(/*bKeepHero*/ true);
	if (ZoneActor != nullptr)
	{
		ZoneActor->ClearZone();
		ZoneActor->Destroy();
		ZoneActor = nullptr;
	}
	bEclipseVisualActive = false;
	EclipseVisualPhase = 0;
	EclipseVisualCenter = FVector::ZeroVector;
	EclipseVisualRadiusCm = 0.f;
	bRootBarrowGateSynced = false;
	if (UAbyssAudioSystem* Audio = UAbyssAudioSystem::Get(this))
	{
		Audio->SetEclipseMusicPhase(0);
	}
	Tracks.Reset();
	HitSlots.Reset();
	FocusedStoryDecor = NAME_None;
	bStoryFocusActive = false;
	StoryFocusEntity = abyss::kNoEntity;
	if (TargetRing != nullptr)
	{
		TargetRing->SetVisibility(false);
	}
	if (GuideArrow != nullptr)
	{
		GuideArrow->SetVisibility(false);
	}
	bZoneBuilt = false;
	CompileWaitFrames = 0;
	bBreachVisualActive = false;
	BreachVisualFissureId = 0;
	BreachVisualInstability = 0;
	BreachVisualWave = 0;
	SyncedBreachFissures.Reset();
	if (UAbyssAudioSystem* Audio = UAbyssAudioSystem::Get(this))
	{
		Audio->SetBreachMusicOverlay(false, 0);
	}
}

double UAbyssWorldBuilder::GetGroundHeight(double WorldX, double WorldY) const
{
	return ZoneActor != nullptr ? ZoneActor->GetGroundHeight(WorldX, WorldY) : 0.0;
}

FVector UAbyssWorldBuilder::GroundAt(const abyss::Vec2& Tile) const
{
	FVector Location = AbyssUnits::TileToWorld(Tile);
	Location.Z = GetGroundHeight(Location.X, Location.Y);
	return Location;
}

bool UAbyssWorldBuilder::RaycastGround(const FVector& Origin, const FVector& Direction, FVector& OutHit) const
{
	if (ZoneActor != nullptr && ZoneActor->RaycastGround(Origin, Direction, OutHit))
	{
		return true;
	}
	if (Direction.Z > -UE_KINDA_SMALL_NUMBER)
	{
		return false;
	}
	const double T = -Origin.Z / Direction.Z;
	if (T < 0.0)
	{
		return false;
	}
	OutHit = Origin + Direction * T;
	return true;
}

bool UAbyssWorldBuilder::PickGround(const APlayerController& Controller, const FVector2D& ScreenPosition, FVector& OutWorld,
	abyss::Vec2& OutTile) const
{
	FVector Origin;
	FVector Direction;
	if (!Controller.DeprojectScreenPositionToWorld(static_cast<float>(ScreenPosition.X), static_cast<float>(ScreenPosition.Y),
			Origin, Direction))
	{
		return false;
	}
	if (!RaycastGround(Origin, Direction, OutWorld))
	{
		return false;
	}
	OutTile = AbyssUnits::WorldToTile(OutWorld);
	return true;
}

// =====================================================================================================================
// IAbyssWorldView: entities
// =====================================================================================================================

void UAbyssWorldBuilder::EnsureThemeParents() const
{
	if (bThemeParentsSet)
	{
		return;
	}
	const abyss::DataStore* Data = GetData();
	UAbyssAssetLibrary* Assets = GetAssets();
	if (Data == nullptr || Assets == nullptr)
	{
		return;
	}
	// DECISIONS DR17 (9): terrain_styles.json themeParents (pit -> march); every themed art lookup then follows the chain.
	Assets->SetThemeParents(Data->RawTable("terrain_styles.json"));
	bThemeParentsSet = true;
}

FName UAbyssWorldBuilder::PresentationThemeOf(const std::string& MapId) const
{
	EnsureThemeParents();   // every themed lookup of this class starts here
	const abyss::DataStore* Data = GetData();
	const std::string_view Theme = AbyssThemeRules::ThemeOf(Data != nullptr ? Data->FindMap(MapId) : nullptr);
	return Theme.empty() ? NAME_None : FName(*AbyssText::ToFString(Theme));
}

const FAbyssArtAsset* UAbyssWorldBuilder::ResolveCharacterArt(abyss::EntityKind Kind, const std::string& DefId,
	const std::string& ArtId, FName Theme) const
{
	using namespace AbyssWorldBuilderPrivate;
	const UAbyssAssetLibrary* Assets = GetAssets();
	if (Assets == nullptr)
	{
		return nullptr;
	}
	const FString Art = ToF(ArtId);
	const FString Def = ToF(DefId);
	TArray<FName, TInlineAllocator<8>> Ids;
	switch (Kind)
	{
	case abyss::EntityKind::Hero:
		Ids = { N(TEXT("player_") + Art), N(Art), N(TEXT("player_") + Def) };
		break;
	case abyss::EntityKind::Monster:
	{
		Ids = { N(Art), N(TEXT("monster_") + Art), N(Def), N(TEXT("monster_") + Def) };
		// Safe category-matched skeletal fallback so Ch3-5 / Labyrinth monsters never spawn hidden when bespoke art is absent.
		const abyss::DataStore* Data = GetData();
		const abyss::MonsterDef* Mon = Data != nullptr ? Data->FindMonster(DefId) : nullptr;
		const abyss::AnimRig Rig = Mon != nullptr ? Mon->animCategory : abyss::AnimRig::Humanoid;
		switch (Rig)
		{
		case abyss::AnimRig::Beast:
			Ids.Add(FName(TEXT("monster_moon_hound")));
			Ids.Add(FName(TEXT("monster_bonegorger")));
			break;
		case abyss::AnimRig::Large:
			Ids.Add(FName(TEXT("monster_valdras")));
			Ids.Add(FName(TEXT("monster_sub_pitwarden")));
			Ids.Add(FName(TEXT("monster_goblin_chief")));
			break;
		case abyss::AnimRig::Demonic:
			Ids.Add(FName(TEXT("monster_miniboss_corpseherd")));
			Ids.Add(FName(TEXT("monster_oath_zealot")));
			Ids.Add(FName(TEXT("monster_breachclot")));
			break;
		case abyss::AnimRig::Flying:
			Ids.Add(FName(TEXT("monster_breachclot")));
			Ids.Add(FName(TEXT("monster_cinderbloat")));
			Ids.Add(FName(TEXT("monster_miniboss_cantor")));
			break;
		case abyss::AnimRig::Serpentine:
			Ids.Add(FName(TEXT("monster_bonegorger")));
			Ids.Add(FName(TEXT("monster_gravegnawer")));
			break;
		case abyss::AnimRig::Humanoid:
		default:
			Ids.Add(FName(TEXT("monster_risen_footman")));
			Ids.Add(FName(TEXT("monster_oath_zealot")));
			Ids.Add(FName(TEXT("monster_hanged_one")));
			break;
		}
		break;
	}
	case abyss::EntityKind::Npc:
	{
		const abyss::DataStore* Data = GetData();
		const abyss::NpcDef* Npc = Data != nullptr ? Data->FindNpc(DefId) : nullptr;
		if (Npc != nullptr && !Npc->spriteId.empty())
		{
			const FString Sprite = ToF(Npc->spriteId);
			Ids.Add(N(TEXT("npc_") + Sprite));
			Ids.Add(N(Sprite));
		}
		Ids.Add(N(TEXT("npc_") + Def));
		Ids.Add(N(Def));
		Ids.Add(N(Art));
		// Deterministic role/character fallbacks so Chapter 2-5 and Ember Tower NPCs (e.g. Hanging Wood's mill_* camp NPCs)
		// always render with distinct, role-appropriate skeletal rigs instead of hiding when no bespoke NPC mesh exists.
		if (DefId == "crow_carter")
		{
			Ids.Add(FName(TEXT("npc_crow_trader")));
			Ids.Add(FName(TEXT("npc_wandering_merchant")));
		}
		else if (DefId == "quest_scout" || DefId == "forest_tracker" || DefId == "desert_archaeologist"
			|| DefId == "abyss_fallen_knight")
		{
			Ids.Add(FName(TEXT("npc_plains_wanderer")));
		}
		else if (DefId == "mill_wick" || DefId == "quest_warden" || DefId == "tower_warden"
			|| DefId == "mountain_miner" || DefId == "quest_dwarf" || DefId == "tower_dwarf")
		{
			Ids.Add(FName(TEXT("npc_knell_chaplain")));
		}
		else if (DefId == "forest_spirit_medium" || DefId == "desert_water_diviner"
			|| DefId == "quest_nomad" || DefId == "tower_nomad")
		{
			Ids.Add(FName(TEXT("npc_plains_herbalist")));
		}
		if (Npc != nullptr)
		{
			switch (Npc->type)
			{
			case abyss::NpcType::Blacksmith:
				Ids.Add(FName(TEXT("npc_blacksmith")));
				break;
			case abyss::NpcType::Stash:
				Ids.Add(FName(TEXT("npc_stash")));
				break;
			case abyss::NpcType::Merchant:
				Ids.Add(FName(TEXT("npc_merchant")));
				Ids.Add(FName(TEXT("npc_plains_herbalist")));
				break;
			case abyss::NpcType::Quest:
			default:
				Ids.Add(FName(TEXT("npc_quest_elder")));
				Ids.Add(FName(TEXT("npc_plains_wanderer")));
				break;
			}
		}
		Ids.Add(FName(TEXT("npc_quest_elder")));
		break;
	}
	case abyss::EntityKind::Pet:
		Ids = { N(Art), N(TEXT("beast_") + Def), N(TEXT("pet_") + Def), N(Def),
			FName(TEXT("beast_pet_sprite")), FName(TEXT("pet_sprite")) };
		break;
	default:
		Ids = { N(Art), N(TEXT("npc_") + Art), N(Def), N(TEXT("decor_") + Art) };
		break;
	}
	Ids.RemoveAll([](FName Name) { return Name.IsNone(); });
	// U1: NPC looks, monsters, pets, escorts and defend targets take the zone theme's variants (npc_quest_elder@march);
	// the hero keeps its own look everywhere.
	const FName ArtTheme = Kind == abyss::EntityKind::Hero ? NAME_None : Theme;
	return Assets->GetManifest().ResolveFirst(Ids, AbyssWorldUtil::TileHash(static_cast<int32>(DefId.size()), 7, 41), ArtTheme);
}

void UAbyssWorldBuilder::SpawnEntity(const abyss::EvEntitySpawned& Event, const abyss::Snapshot& Snap)
{
	const AbyssPerfProbe::FScope ProbeScope(AbyssPerfProbe::ECounter::Spawns);
	// 2G stage H: an NPC that shows again while its hidden self is still held for a beat (its entity id is kept): the held
	// actor goes, the announced one takes its place.
	TObjectPtr<AAbyssCharacterActor> HeldBefore;
	if (Event.kind == abyss::EntityKind::Npc && HeldNpcs.RemoveAndCopyValue(Event.id, HeldBefore) && HeldBefore != nullptr)
	{
		HeldBefore->Destroy();
	}
	switch (Event.kind)
	{
	case abyss::EntityKind::Hero:
	case abyss::EntityKind::Monster:
	case abyss::EntityKind::Npc:
	case abyss::EntityKind::Pet:
	case abyss::EntityKind::Escort:
		SpawnCharacter(Event, Snap);
		return;
	case abyss::EntityKind::DefendTarget:
	{
		const FAbyssArtAsset* Art = ResolveCharacterArt(Event.kind, Event.defId, Event.artId, PresentationThemeOf(Snap.zone.mapId));
		if (Art != nullptr && Art->IsSkeletal())
		{
			SpawnCharacter(Event, Snap);
		}
		else
		{
			SpawnProp(Event.id, Event.kind, Event.defId, Event.artId, Event.pos, &Snap);
		}
		return;
	}
	case abyss::EntityKind::Prop:
	case abyss::EntityKind::GroundItem:
	case abyss::EntityKind::PotionDrop:
		SpawnProp(Event.id, Event.kind, Event.defId, Event.artId, Event.pos, &Snap);
		return;
	case abyss::EntityKind::Projectile:
	case abyss::EntityKind::GroundEffect:
	case abyss::EntityKind::None:
		return;   // the VFX system presents them
	}
}

AAbyssCharacterActor* UAbyssWorldBuilder::SpawnCharacter(const abyss::EvEntitySpawned& Event, const abyss::Snapshot& Snap)
{
	using namespace AbyssWorldBuilderPrivate;
	UWorld* OwningWorld = GetWorld();
	UAbyssAssetLibrary* Assets = GetAssets();
	const abyss::DataStore* Data = GetData();
	UAbyssActorRegistry* Registry = UAbyssActorRegistry::Get(this);
	if (OwningWorld == nullptr || Assets == nullptr || Data == nullptr || Registry == nullptr)
	{
		return nullptr;
	}
	const FVector Location = GroundAt(Event.pos);
	const FVector2D Facing = ToFlat(Event.facing).GetSafeNormal();

	// The hero is re-announced on every zone entry without a despawn: reuse its actor.
	if (TObjectPtr<AAbyssCharacterActor>* Existing = Characters.Find(Event.id))
	{
		if (AAbyssCharacterActor* Actor = Existing->Get())
		{
			Actor->ResetPresentation();
			Actor->SnapTo(Location, Facing);
			Registry->Register(Event.id, Actor, Event.kind);
			Tracks.Remove(Event.id);
			if (Event.kind == abyss::EntityKind::Hero)
			{
				ApplyHeroEquipment(Snap);
			}
			return Actor;
		}
	}

	FAbyssCharacterSetup Setup;
	Setup.Id = Event.id;
	Setup.Kind = Event.kind;
	Setup.DefId = ToF(Event.defId);
	Setup.ArtId = ToF(Event.artId);
	// The theme of the snapshot's zone: on a zone change the spawns come before BuildZone, but the snapshot already
	// describes the zone being entered.
	const FName ZoneTheme = PresentationThemeOf(Snap.zone.mapId);
	Setup.Art = ResolveCharacterArt(Event.kind, Event.defId, Event.artId, ZoneTheme);
	Setup.VisualScale = static_cast<float>(Event.visualScale > 0.0 ? Event.visualScale : 1.0);
	Setup.AnimTiming = &Data->Combat().anim;
	const abyss::HitFeedbackTable& Feedback = Data->Combat().hitFeedback;
	Setup.PainTintColor = AbyssWorldUtil::ColorFromRgb(Feedback.painTintColor != 0 ? Feedback.painTintColor : 0xFF6B6B);
	Setup.PainTintMs = static_cast<float>(Feedback.painTintMs);

	abyss::AnimRig Rig = abyss::AnimRig::Humanoid;
	switch (Event.kind)
	{
	case abyss::EntityKind::Hero:
		Rig = abyss::HeroRig(Snap.hero.cls);
		break;
	case abyss::EntityKind::Monster:
		if (const abyss::MonsterDef* Def = Data->FindMonster(Event.defId))
		{
			Rig = Def->animCategory;
		}
		Setup.bOptimizeAnimation = true;
		break;
	case abyss::EntityKind::Pet:
		if (const abyss::PetDef* Def = Data->FindPet(Event.defId))
		{
			Rig = Def->animCategory;
			Setup.bFlying = Def->flying;
		}
		break;
	case abyss::EntityKind::Npc:
		Setup.bOptimizeAnimation = true;
		break;
	default:
		break;
	}
	FillRigSetup(Rig, Setup);
	const bool bCsm = Setup.bCastShadow;
	if (Event.kind == abyss::EntityKind::Monster)
	{
		ApplyCorpseHold(Event.defId, Setup);   // 2G (U3): a death that holds its pose for the corpse layer
	}

	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FRotator Rotation(0.0, Facing.IsNearlyZero() ? 0.0 : FMath::RadiansToDegrees(FMath::Atan2(Facing.Y, Facing.X)), 0.0);
	AAbyssCharacterActor* Actor = OwningWorld->SpawnActor<AAbyssCharacterActor>(AAbyssCharacterActor::StaticClass(), Location,
		Rotation, Params);
	if (Actor == nullptr)
	{
		return nullptr;
	}
	Actor->InitCharacter(Setup, *Assets);
	Actor->SetShadowMode(/*bBlob*/ true, /*bCastDynamic*/ bCsm);
	Actor->SnapTo(Location, Facing);
	Actor->OnCharacterNotify.AddUObject(this, &UAbyssWorldBuilder::HandleCharacterNotify);
	Characters.Add(Event.id, Actor);
	Registry->Register(Event.id, Actor, Event.kind);

	switch (Event.kind)
	{
	case abyss::EntityKind::Hero:
		ApplyHeroEquipment(Snap);
		Actor->SetArmorVisualTier(Snap.hero.armorVisualTier);
		AppliedHeroArmorTier = Snap.hero.armorVisualTier;
		break;
	case abyss::EntityKind::Monster:
		for (const abyss::MonsterView& Monster : Snap.monsters)
		{
			if (Monster.id == Event.id)
			{
				UpdateElite(*Actor, Monster, ZoneTheme);
				break;
			}
		}
		AddWidget(Event.id, EAbyssWorldWidgetKind::Monster, Event.kind, Setup.DefId, Actor);
		break;
	case abyss::EntityKind::Npc:
		AddWidget(Event.id, EAbyssWorldWidgetKind::Npc, Event.kind, Setup.DefId, Actor);
		break;
	case abyss::EntityKind::Pet:
		AddWidget(Event.id, EAbyssWorldWidgetKind::Pet, Event.kind, Setup.DefId, Actor);
		break;
	case abyss::EntityKind::Escort:
		AddWidget(Event.id, EAbyssWorldWidgetKind::Escort, Event.kind, Setup.DefId, Actor);
		break;
	case abyss::EntityKind::DefendTarget:
		AddWidget(Event.id, EAbyssWorldWidgetKind::DefendTarget, Event.kind, Setup.DefId, Actor);
		break;
	default:
		break;
	}
	return Actor;
}

void UAbyssWorldBuilder::FillRigSetup(abyss::AnimRig Rig, FAbyssCharacterSetup& Setup) const
{
	using namespace AbyssWorldBuilderPrivate;
	const UAbyssAssetLibrary* Assets = GetAssets();
	const abyss::DataStore* Data = GetData();
	if (Assets == nullptr || Data == nullptr)
	{
		return;
	}
	// Radial rigs have one front view in the web (Slime.ts: no back view, mirrored only): the actor keeps it toward the
	// camera.
	Setup.bSingleView = Rig == abyss::AnimRig::Slime;
	Setup.CameraYawDeg = CameraRig != nullptr ? CameraRig->GetYawDegrees() : Assets->GetManifest().GetShading().CameraYawDeg;
	const abyss::AnimConfigDef& Preset = Data->Combat().anim.Preset(Rig);
	Setup.HurtKnockbackPx = static_cast<float>(Preset.hurtKnockback > 0.0 ? Preset.hurtKnockback : 8.0);
	Setup.HurtDurationMs = static_cast<float>(Preset.hurtDuration > 0.0 ? Preset.hurtDuration : 200.0);
	Setup.DeathDurationMs = static_cast<float>(Preset.deathDuration > 0.0 ? Preset.deathDuration : 500.0);
	Setup.DodgeDurationMs = static_cast<float>(Preset.dodgeDuration > 0.0 ? Preset.dodgeDuration : 260.0);
	if (Rig == abyss::AnimRig::Flying)
	{
		Setup.bFlying = true;
	}
	if (Setup.bFlying)
	{
		Setup.HoverCm = FlyingHoverCm;
	}
	if (Setup.Art != nullptr && Setup.Art->bHasSpiritColor)
	{
		Setup.SpiritColor = Setup.Art->SpiritColor;
	}
	// DECISIONS P10 (revised): blob on every tier, sun CSM cast wherever the sun has one (RefreshQuality).
	Setup.bCastShadow = !Quality.bMobile || Quality.Tier >= 2;
}

void UAbyssWorldBuilder::ApplyCorpseHold(const std::string& DefId, FAbyssCharacterSetup& Setup)
{
	UAbyssCorpseLayer* Corpses = UAbyssCorpseLayer::Get(this);
	float HoldFromMs = 0.f;
	float TopCm = 0.f;
	Setup.bCorpseHold = Corpses != nullptr && Setup.Art != nullptr
		&& Corpses->CorpseHoldFor(DefId, Setup.Art->Name, HoldFromMs, TopCm);
	Setup.CorpseHoldFromMs = Setup.bCorpseHold ? HoldFromMs : 0.f;
	Setup.HuskTopCm = Setup.bCorpseHold ? TopCm : 0.f;
}

AAbyssCharacterActor* UAbyssWorldBuilder::ReleaseCorpseActor(abyss::EntityId Id)
{
	TObjectPtr<AAbyssCharacterActor>* Found = Id != abyss::kHeroEntityId ? Characters.Find(Id) : nullptr;
	AAbyssCharacterActor* Actor = Found != nullptr ? Found->Get() : nullptr;
	if (Actor == nullptr || !Actor->HoldsCorpsePose())
	{
		return nullptr;
	}
	// The body leaves the entity maps (the corpse layer presents it from now on); its registry entry and nameplate widget
	// stay until the core despawns the instance (the label hides with the life).
	Characters.Remove(Id);
	Tracks.Remove(Id);
	if (DormantShown.Remove(Id) > 0)
	{
		// The body changes hands in the step it died, before a frame showed it dead: it fell in its still pose.
		++VisitDormantFell;
		SubDungeonProbe.DormantFell = FMath::Max(SubDungeonProbe.DormantFell, VisitDormantFell);
	}
	if (RimmedCharacters.Remove(Id) > 0)
	{
		Actor->SetSelectionRim(EAbyssSelectionRim::None);
	}
	return Actor;
}

AAbyssCharacterActor* UAbyssWorldBuilder::SpawnHuskActor(const std::string& DefId, const std::string& ArtId,
	const abyss::Vec2& Pos, float YawDeg)
{
	using namespace AbyssWorldBuilderPrivate;
	UWorld* OwningWorld = GetWorld();
	UAbyssAssetLibrary* Assets = GetAssets();
	const abyss::DataStore* Data = GetData();
	if (OwningWorld == nullptr || Assets == nullptr || Data == nullptr)
	{
		return nullptr;
	}
	// The theme of the zone the sim describes (seeds arrive at zone entry, before BuildZone; a new game's in the session's
	// first batch, before the driver's snapshot index exists).
	const UAbyssGameInstance* GameInstance = GetAbyssGameInstance();
	const abyss::Snapshot* Snap = GameInstance != nullptr ? GameInstance->GetSnapshot() : nullptr;
	FAbyssCharacterSetup Setup;
	Setup.Id = abyss::kNoEntity;
	Setup.Kind = abyss::EntityKind::Monster;
	Setup.DefId = ToF(DefId);
	Setup.ArtId = ToF(ArtId);
	Setup.Art = ResolveCharacterArt(abyss::EntityKind::Monster, DefId, ArtId, Snap != nullptr ? PresentationThemeOf(Snap->zone.mapId) : NAME_None);
	Setup.VisualScale = 1.f;
	Setup.AnimTiming = &Data->Combat().anim;
	const abyss::HitFeedbackTable& Feedback = Data->Combat().hitFeedback;
	Setup.PainTintColor = AbyssWorldUtil::ColorFromRgb(Feedback.painTintColor != 0 ? Feedback.painTintColor : 0xFF6B6B);
	Setup.PainTintMs = static_cast<float>(Feedback.painTintMs);
	Setup.bOptimizeAnimation = true;
	const abyss::MonsterDef* Def = AbyssMonsterLookRules::FindMonsterDef(*Data, DefId);
	FillRigSetup(Def != nullptr ? Def->animCategory : abyss::AnimRig::Humanoid, Setup);
	ApplyCorpseHold(DefId, Setup);
	if (!Setup.bCorpseHold)
	{
		return nullptr;   // its art draws no husk
	}
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FVector Location = GroundAt(Pos);
	AAbyssCharacterActor* Actor = OwningWorld->SpawnActor<AAbyssCharacterActor>(AAbyssCharacterActor::StaticClass(), Location,
		FRotator(0.0, YawDeg, 0.0), Params);
	if (Actor == nullptr)
	{
		return nullptr;
	}
	if (!Actor->InitCharacter(Setup, *Assets) || !Actor->HasArt())
	{
		Actor->Destroy();
		return nullptr;
	}
	Actor->SetShadowMode(/*bBlob*/ true, /*bCastDynamic*/ Setup.bCastShadow);
	const float YawRad = FMath::DegreesToRadians(YawDeg);
	Actor->SnapTo(Location, FVector2D(FMath::Cos(YawRad), FMath::Sin(YawRad)));
	return Actor;
}

void UAbyssWorldBuilder::UpdateElite(AAbyssCharacterActor& Actor, const abyss::MonsterView& Monster, FName Theme)
{
	UAbyssAssetLibrary* Assets = GetAssets();
	const abyss::DataStore* Data = GetData();
	if (Assets == nullptr || Data == nullptr)
	{
		return;
	}
	// U6 (3D note 37): a spent guardian (this save has killed him before; his kill gives nothing) wears no marker.
	const bool bMarked = AbyssSubDungeonRules::ShowsEliteMarker(Monster.elite || Monster.miniBoss, Monster.spent);
	TArray<FLinearColor> Colors;
	for (const abyss::EliteAffixType Affix : Monster.affixes)
	{
		Colors.Add(AbyssWorldUtil::ColorFromRgb(Data->Combat().eliteAffixes.Def(Affix).vfxColor));
	}
	UStaticMesh* Crown = nullptr;
	FAbyssEliteMarker Marker;
	// 2G (U3, AbyssMonsterLookRules::EliteMarkerFor): in a zone with a presentation theme the Wave 2 sigil (elite_sigil,
	// resolved on its own: a themed crown must not win over it), none for art that opts out (eliteMarker "none": Valdras);
	// elsewhere, or without a sigil asset, the crown chain below.
	const FAbyssArtManifest& Manifest = Assets->GetManifest();
	const AbyssMonsterLookRules::EEliteMarker MarkerKind = AbyssMonsterLookRules::EliteMarkerFor(bMarked, !Theme.IsNone(),
		Manifest.GetAssetJson(Actor.GetArtName()).Get("eliteMarker").AsString());
	if (MarkerKind == AbyssMonsterLookRules::EEliteMarker::Sigil)
	{
		const FName SigilIds[] = { FName(TEXT("elite_sigil")) };
		if (const FAbyssArtAsset* SigilArt = Manifest.ResolveFirst(SigilIds, 0, Theme))
		{
			Crown = Assets->LoadStaticMesh(*SigilArt);
			if (Crown != nullptr)
			{
				const AbyssMonsterLookRules::FSigilMotion Motion = AbyssMonsterLookRules::ParseSigilMotion(Manifest.GetAssetJson(SigilArt->Name));
				Marker.bSigil = true;
				Marker.Socket = FName(*AbyssText::ToFString(Motion.Socket));
				Marker.FallbackSocket = FName(*AbyssText::ToFString(Motion.FallbackSocket));
				Marker.FloatCm = static_cast<float>(Motion.FloatCm);
				Marker.BobCm = static_cast<float>(Motion.BobCm);
				Marker.BobPeriodMs = static_cast<float>(Motion.BobPeriodMs);
				Marker.SpinDegPerSec = static_cast<float>(Motion.SpinDegPerSec);
				Marker.bAbsoluteScale = Motion.bAbsoluteScale;
			}
		}
	}
	if (Crown == nullptr && MarkerKind != AbyssMonsterLookRules::EEliteMarker::None)
	{
		// U1: the theme's crown (elite_crown@march, SM_FX_EliteCrown_March: tarnished), else today's SM_FX_EliteCrown.
		const FName ThemedCrown = Assets->GetManifest().FindThemedGameId(FName(TEXT("elite_crown")), Theme);
		if (const FAbyssArtAsset* CrownArt = ThemedCrown.IsNone() ? nullptr : Assets->GetManifest().ResolveGameId(ThemedCrown))
		{
			Crown = Assets->LoadStaticMesh(*CrownArt);
		}
		if (Crown == nullptr)
		{
			Crown = Assets->LoadStaticMeshByName(FName(TEXT("SM_FX_EliteCrown")));
		}
	}
	static const TCHAR* const FxFolders[] = { TEXT("FX"), TEXT("FX/Meshes") };
	UStaticMesh* Quad = Colors.Num() > 0
		? Cast<UStaticMesh>(Assets->LoadFromFolders(FxFolders, FName(TEXT("SM_FX_Quad")), UStaticMesh::StaticClass()))
		: nullptr;
	UMaterialInterface* AuraMaterial = Colors.Num() > 0 ? Assets->LoadMaterial(TEXT("M_AF_AffixAura")) : nullptr;
	Actor.SetElite(bMarked, Colors, Crown, Quad, AuraMaterial, Marker);
}

AAbyssPropActor* UAbyssWorldBuilder::SpawnProp(abyss::EntityId Id, abyss::EntityKind Kind, const std::string& DefId,
	const std::string& ArtId, const abyss::Vec2& Pos, const abyss::Snapshot* Snap, abyss::ItemQuality DropQuality)
{
	using namespace AbyssWorldBuilderPrivate;
	UWorld* OwningWorld = GetWorld();
	UAbyssAssetLibrary* Assets = GetAssets();
	const abyss::DataStore* Data = GetData();
	UAbyssActorRegistry* Registry = UAbyssActorRegistry::Get(this);
	if (OwningWorld == nullptr || Assets == nullptr || Registry == nullptr || Id == abyss::kNoEntity)
	{
		return nullptr;
	}
	if (TObjectPtr<AAbyssPropActor>* Existing = Props.Find(Id))
	{
		if (Existing->Get() != nullptr)
		{
			return Existing->Get();
		}
	}

	const FString Art = ToF(ArtId);
	const FString Def = ToF(DefId);
	FAbyssPropSetup Setup;
	Setup.Id = Id;
	Setup.Kind = Kind;
	TArray<FName, TInlineAllocator<8>> Ids;
	FName LoopRecipe;
	FLinearColor LoopColor = FLinearColor::White;
	bool bLoopColor = false;
	EAbyssWorldWidgetKind WidgetKind = EAbyssWorldWidgetKind::Prop;
	bool bWidget = false;
	FString WidgetDef = Def;

	if (Kind == abyss::EntityKind::GroundItem)
	{
		abyss::ItemQuality ItemQuality = DropQuality;
		if (Snap != nullptr)
		{
			for (const abyss::GroundItemView& Item : Snap->groundItems)
			{
				if (Item.id == Id)
				{
					ItemQuality = Item.quality;
					WidgetDef = ToF(Item.baseId);
				}
			}
		}
		Setup.Style = EAbyssPropStyle::Loot;
		// DECISIONS R17 (art pass): the item's own pickup mesh (loot_<baseId>: potions, scrolls, ley fruit, gem tiers),
		// else the bag. Only the bag takes the quality tint (0.85); a pickup mesh keeps its painted colours.
		const FName PickupId = WidgetDef.IsEmpty() ? NAME_None : N(TEXT("loot_") + WidgetDef);
		Ids = { PickupId, FName(TEXT("loot_bag")), FName(TEXT("SM_Loot_Bag")) };
		const FName PickupIds[] = { PickupId };
		const bool bPickupMesh = !PickupId.IsNone() && Assets->GetManifest().ResolveFirst(PickupIds) != nullptr;
		if (ItemQuality != abyss::ItemQuality::Normal && !bPickupMesh)
		{
			Setup.Tint = QualityTint(ItemQuality);
			Setup.TintAmount = 0.85f;
		}
		// Rarity read: magic and better loop their loot beam (fx_palettes lootQualityColors: #4F8CFF, #FFD84A, #FF8A2A,
		// #3ECF6A) instead of a prop light pool: magic a ground pool only, rare / legendary / set pool + pillar.
		switch (ItemQuality)
		{
		case abyss::ItemQuality::Magic: LoopRecipe = FName(TEXT("loot.beam.magic")); break;
		case abyss::ItemQuality::Rare: LoopRecipe = FName(TEXT("loot.beam.rare")); break;
		case abyss::ItemQuality::Legendary: LoopRecipe = FName(TEXT("loot.beam.legendary")); break;
		case abyss::ItemQuality::Set: LoopRecipe = FName(TEXT("loot.beam.set")); break;
		case abyss::ItemQuality::Normal: break;
		}
		WidgetKind = EAbyssWorldWidgetKind::GroundItem;
		bWidget = true;
	}
	else if (Kind == abyss::EntityKind::PotionDrop)
	{
		const bool bMana = Def == TEXT("mp") || Art == TEXT("mp");
		Setup.Style = EAbyssPropStyle::Potion;
		Ids = bMana ? TArray<FName, TInlineAllocator<8>>{ FName(TEXT("potion_drop_mp")), FName(TEXT("SM_Pickup_PotionMP")) }
					: TArray<FName, TInlineAllocator<8>>{ FName(TEXT("potion_drop_hp")), FName(TEXT("SM_Pickup_PotionHP")) };
		Setup.PoolRadiusCm = 22.f;
		Setup.PoolColor = AbyssWorldUtil::ColorFromRgb(bMana ? 0x4A8AFF : 0xFF4A4A);
		Setup.PoolAlphaMin = 0.3f;
		Setup.PoolAlphaMax = 0.45f;
		Setup.PoolPeriodSec = 1.2f;
	}
	else if (DefId == "soul_echo")
	{
		Setup.Style = EAbyssPropStyle::Ghost;
		Ids = { N(TEXT("player_") + Art), N(Art) };
		Setup.Tint = AbyssWorldUtil::ColorFromRgb(0x9FE6FF);
		Setup.TintAmount = 1.f;
		LoopRecipe = FName(TEXT("prop.soul_echo"));
		bWidget = true;
	}
	else if (DefId == "quest_clue")
	{
		Setup.Style = EAbyssPropStyle::Pickup;
		Ids = { N(Art), FName(TEXT("clue_mark")), FName(TEXT("fx_clue")), FName(TEXT("SM_FX_ClueMagnifier")) };
		LoopRecipe = FName(TEXT("prop.clue"));
	}
	else if (StartsWith(DefId, "quest_node:"))
	{
		Setup.Style = EAbyssPropStyle::Pickup;
		Ids = { N(TEXT("gather_") + Art), N(TEXT("quest_item_") + Art), N(Art), FName(TEXT("gather_node")) };
		Setup.PhaseSec = static_cast<float>(Id % 7u) * 0.173f;
		LoopRecipe = FName(TEXT("prop.gather"));
	}
	else if (StartsWith(DefId, "lore:"))
	{
		Setup.Style = EAbyssPropStyle::Lore;
		// Echo lore (U1, MI_AF_Echo): no mesh, only the prop.lore ground mark in the echo's cold tint; reading it shows the
		// ghost figure (HandleLoreCollected).
		if (!AbyssThemeRules::IsEchoSpriteType(ArtId))
		{
			Ids = { N(TEXT("lore_") + Art), N(Art), N(TEXT("decor_") + Art) };
		}
		LoopRecipe = FName(TEXT("prop.lore"));
		LoopColor = LorePoolColor(ArtId);
		bLoopColor = true;
		WidgetKind = EAbyssWorldWidgetKind::Lore;
		WidgetDef = ToF(std::string_view(DefId).substr(5));
		bWidget = true;
	}
	else if (StartsWith(DefId, "hidden_reward:"))
	{
		const std::string Type = DefId.substr(14);
		if (Type == "chest")
		{
			Setup.Style = EAbyssPropStyle::Chest;
			Ids = { N(Art), FName(TEXT("decor_treasure_chest")), FName(TEXT("treasure_chest")) };
			LoopRecipe = FName(TEXT("prop.chest"));
		}
		else
		{
			Setup.Style = EAbyssPropStyle::Static;
			Ids = { N(Art), N(TEXT("decor_") + ToF(Type)), N(ToF(Type)) };
		}
		bWidget = true;
	}
	else if (DefId == "treasure_cache")
	{
		Setup.Style = EAbyssPropStyle::Chest;
		Ids = { N(Art), FName(TEXT("decor_treasure_chest")), FName(TEXT("treasure_chest")) };
		LoopRecipe = FName(TEXT("prop.chest"));
		bWidget = true;
	}
	else if (DefId == "environmental_puzzle")
	{
		Setup.Style = EAbyssPropStyle::Static;
		Ids = { N(Art), FName(TEXT("decor_event_puzzle_rune_pillar")) };
		LoopRecipe = FName(TEXT("prop.event"));
		bWidget = true;
	}
	else if (StartsWith(DefId, "destructible:"))
	{
		const std::string KindStr = DefId.substr(13);
		Setup.Style = EAbyssPropStyle::Static;
		if (KindStr == "tarBarrel")
		{
			Ids = { FName(TEXT("SM_Prop_Camp_Barrel")), FName(TEXT("decor_camp_barrel")) };
			Setup.Tint = FLinearColor(0.95f, 0.28f, 0.08f, 1.f);
			Setup.TintAmount = 0.45f;
			Setup.PoolRadiusCm = 40.f;
			Setup.PoolColor = AbyssWorldUtil::ColorFromRgb(0xFF5418);
			Setup.PoolAlphaMin = 0.25f;
			Setup.PoolAlphaMax = 0.48f;
			Setup.PoolPeriodSec = 1.1f;
		}
		else if (KindStr == "barrel")
		{
			Ids = { FName(TEXT("SM_Prop_Camp_Barrel")), FName(TEXT("decor_camp_barrel")) };
		}
		else if (KindStr == "crate")
		{
			Ids = { FName(TEXT("SM_Prop_Camp_Crate")), FName(TEXT("SM_Prop_Goblin_Crates")) };
		}
		else if (KindStr == "urn")
		{
			Ids = { FName(TEXT("SM_Prop_AbyssalBrazier")), FName(TEXT("SM_Prop_March_Brazier")), FName(TEXT("SM_Prop_Camp_Barrel")) };
		}
		else if (KindStr == "boneCairn")
		{
			Ids = { FName(TEXT("SM_Prop_Goblin_BoneTotem")), FName(TEXT("SM_Prop_Camp_Crate")) };
		}
		else
		{
			// barricade or fallback
			Ids = { FName(TEXT("SM_Prop_Goblin_SpearRack")), FName(TEXT("SM_Prop_Camp_Crate")) };
		}
		bWidget = false;
	}
	else if (Kind == abyss::EntityKind::DefendTarget)
	{
		Setup.Style = EAbyssPropStyle::Static;
		Ids = { N(Art), N(TEXT("decor_") + Art), N(Def) };
		WidgetKind = EAbyssWorldWidgetKind::DefendTarget;
		bWidget = true;
	}
	else
	{
		// Random-event NPC-likes (wandering merchant, rescue) and any other prop: their art id, NPC looks first.
		Setup.Style = EAbyssPropStyle::Static;
		Ids = { N(Art), N(TEXT("npc_") + Art), N(TEXT("decor_") + Art), N(Def) };
		bWidget = DefId == "wandering_merchant" || DefId == "rescue";
	}
	Ids.RemoveAll([](FName Name) { return Name.IsNone(); });
	// U1: the zone theme's variants (lore_ancient_tablet@march, treasure_chest@march, gather_herb@march, the random
	// events' npc_*@march); the soul echo keeps the hero's look. The snapshot's map id is the zone the prop is in.
	const FName PropTheme = Snap != nullptr && DefId != "soul_echo" ? PresentationThemeOf(Snap->zone.mapId) : NAME_None;
	Setup.Art = Ids.Num() > 0 ? Assets->GetManifest().ResolveFirst(Ids, Id, PropTheme) : nullptr;
	Setup.YawDeg = Setup.Style == EAbyssPropStyle::Ghost ? 0.f : static_cast<float>(AbyssWorldUtil::TileHash(static_cast<int32>(Id), 3, 19) % 360u);
	Setup.bCastShadow = !Quality.bMobile && (Setup.Style == EAbyssPropStyle::Static || Setup.Style == EAbyssPropStyle::Chest);

	const FVector Location = GroundAt(Pos);
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AAbyssPropActor* Actor = OwningWorld->SpawnActor<AAbyssPropActor>(AAbyssPropActor::StaticClass(), Location, FRotator::ZeroRotator,
		Params);
	if (Actor == nullptr)
	{
		return nullptr;
	}
	Actor->InitProp(Setup, *Assets);
	Props.Add(Id, Actor);
	Registry->Register(Id, Actor, Kind);
	if (bWidget)
	{
		AddWidget(Id, WidgetKind, Kind, WidgetDef, Actor);
	}
	if (!LoopRecipe.IsNone())
	{
		if (UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this))
		{
			FAbyssVfxContext Context;
			Context.Origin = Context.Target = Context.Point = Location;
			Context.OriginActor = Actor;
			Context.TargetActor = Actor;
			Context.bHasColor = bLoopColor;
			Context.Color = LoopColor;
			if (const int32 Handle = Vfx->Play(LoopRecipe, Context))
			{
				Actor->Tags.Add(FName(*FString::Printf(TEXT("vfx:%d"), Handle)));
			}
		}
	}
	return Actor;
}

void UAbyssWorldBuilder::DespawnEntity(const abyss::EvEntityDespawned& Event)
{
	if (Event.kind == abyss::EntityKind::Npc && Event.reason == abyss::DespawnReason::Removed && HoldNpcForStory(Event.id))
	{
		return;   // 2G stage H: a queued / playing beat names it (ReleaseHeldNpcs lets it go)
	}
	const bool bImmediate = Event.reason == abyss::DespawnReason::ZoneUnload || Event.reason == abyss::DespawnReason::Removed;
	RemoveEntity(Event.id, bImmediate, Event.reason);
}

void UAbyssWorldBuilder::RemoveEntity(abyss::EntityId Id, bool bImmediate, abyss::DespawnReason Reason)
{
	using namespace AbyssWorldBuilderPrivate;
	if (Id == abyss::kHeroEntityId)
	{
		return;   // the hero actor lives for the whole session
	}
	if (UAbyssActorRegistry* Registry = UAbyssActorRegistry::Get(this))
	{
		Registry->Unregister(Id);
	}
	RemoveWidget(Id);
	Tracks.Remove(Id);
	ReconciledProps.Remove(Id);

	TObjectPtr<AAbyssCharacterActor> Character;
	if (Characters.RemoveAndCopyValue(Id, Character) && Character != nullptr)
	{
		if (bImmediate || Character->IsDeathFinished() || !Character->HasArt())
		{
			Character->Destroy();
		}
		else
		{
			FLeaving& Entry = Leaving.AddDefaulted_GetRef();
			Entry.Actor = Character;
			Entry.Start = Character->GetActorLocation();
		}
		return;
	}

	TObjectPtr<AAbyssPropActor> Prop;
	if (Props.RemoveAndCopyValue(Id, Prop) && Prop != nullptr)
	{
		// The prop's looping VFX (tagged at spawn).
		if (UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this))
		{
			for (const FName& Tag : Prop->Tags)
			{
				const FString Text = Tag.ToString();
				if (Text.StartsWith(TEXT("vfx:")))
				{
					Vfx->Stop(FCString::Atoi(*Text.RightChop(4)), Reason != abyss::DespawnReason::Collected
						&& Reason != abyss::DespawnReason::PickedUp);
				}
			}
		}
		if (bImmediate)
		{
			Prop->Destroy();
			return;
		}
		FLeaving& Entry = Leaving.AddDefaulted_GetRef();
		Entry.Actor = Prop;
		Entry.Start = Prop->GetActorLocation();
		switch (Reason)
		{
		case abyss::DespawnReason::PickedUp:
			Prop->BeginCollect(LootFlySec);
			Entry.FlySec = Prop->GetStyle() == EAbyssPropStyle::Chest ? 0.f : LootFlySec;
			break;
		case abyss::DespawnReason::Collected:
			Prop->BeginCollect(Prop->GetStyle() == EAbyssPropStyle::Pickup ? QuestItemFlySec : 0.5f);
			Entry.FlySec = Prop->GetStyle() == EAbyssPropStyle::Pickup ? QuestItemFlySec : 0.f;
			break;
		case abyss::DespawnReason::Expired:
		case abyss::DespawnReason::Died:
		default:
			Prop->BeginExpire(Prop->GetStyle() == EAbyssPropStyle::Chest ? 1.2f : 0.25f);
			break;
		}
	}
}

void UAbyssWorldBuilder::DestroyAllEntities(bool bKeepHero)
{
	UAbyssActorRegistry* Registry = UAbyssActorRegistry::Get(this);
	for (auto It = Characters.CreateIterator(); It; ++It)
	{
		if (bKeepHero && It.Key() == abyss::kHeroEntityId)
		{
			continue;
		}
		if (Registry != nullptr)
		{
			Registry->Unregister(It.Key());
		}
		RemoveWidget(It.Key());
		if (It.Value() != nullptr)
		{
			It.Value()->Destroy();
		}
		It.RemoveCurrent();
	}
	for (auto It = Props.CreateIterator(); It; ++It)
	{
		if (Registry != nullptr)
		{
			Registry->Unregister(It.Key());
		}
		RemoveWidget(It.Key());
		if (It.Value() != nullptr)
		{
			It.Value()->Destroy();
		}
		It.RemoveCurrent();
	}
	for (const FLeaving& Entry : Leaving)
	{
		if (AActor* Actor = Entry.Actor.Get())
		{
			Actor->Destroy();
		}
	}
	Leaving.Reset();
	ReconciledProps.Reset();
	ReleaseHeldNpcs(/*bAll*/ true);   // 2G stage H: a zone change / session end drops the holds (the queue is discarded too)
	if (!bKeepHero)
	{
		Widgets.Reset();
		if (IAbyssWorldUi* Ui = WorldUi.Get())
		{
			Ui->ClearWorldWidgets();
		}
	}
}

void UAbyssWorldBuilder::ReconcileMarkers(const abyss::Snapshot& Snap)
{
	// Entity markers the core never announced (e.g. quest-item pickups) get a prop; reconciled props whose marker left
	// the snapshot are removed. Announced props are handled by Spawn / DespawnEntity.
	if (!bZoneBuilt)
	{
		return;
	}
	TSet<uint32> Present;
	for (const abyss::WorldMarkerView& Marker : Snap.markers)
	{
		if (Marker.id == abyss::kNoEntity || Marker.kind == abyss::MarkerKind::Exit || Marker.kind == abyss::MarkerKind::Camp
			|| Marker.kind == abyss::MarkerKind::StoryDecoration || Marker.kind == abyss::MarkerKind::BreachFissure
			|| Marker.kind == abyss::MarkerKind::SubDungeonEntrance)
		{
			continue;
		}
		Present.Add(Marker.id);
		if (Characters.Contains(Marker.id) || Props.Contains(Marker.id))
		{
			continue;
		}
		std::string DefId;
		switch (Marker.kind)
		{
		case abyss::MarkerKind::GatherNode: DefId = "quest_node:" + Marker.key; break;
		case abyss::MarkerKind::Clue: DefId = "quest_clue"; break;
		case abyss::MarkerKind::QuestItemPickup: DefId = "quest_node:" + Marker.key; break;
		case abyss::MarkerKind::LorePickup: DefId = "lore:" + Marker.key; break;
		case abyss::MarkerKind::HiddenReward: DefId = "hidden_reward:" + Marker.key; break;
		case abyss::MarkerKind::SoulEcho: DefId = "soul_echo"; break;
		case abyss::MarkerKind::WorldShrine: DefId = "shrine:" + Marker.key; break;
		default: DefId = Marker.key; break;
		}
		const abyss::EntityKind Kind = Marker.kind == abyss::MarkerKind::EscortNpc ? abyss::EntityKind::Escort
			: (Marker.kind == abyss::MarkerKind::DefendTarget ? abyss::EntityKind::DefendTarget : abyss::EntityKind::Prop);
		if (Kind == abyss::EntityKind::Escort)
		{
			continue;   // escorts are announced (EvEntitySpawned); never invent a character
		}
		std::string ArtId = Marker.key;
		if (Marker.kind == abyss::MarkerKind::SoulEcho)
		{
			ArtId = std::string(abyss::EnumName(Snap.hero.cls));
		}
		else if (Marker.kind == abyss::MarkerKind::WorldShrine)
		{
			ArtId = "decor_puzzle_stone";
		}
		if (SpawnProp(Marker.id, Kind, DefId, ArtId, Marker.pos, &Snap) != nullptr)
		{
			ReconciledProps.Add(Marker.id);
		}
	}
	// 3A Action-RPG destructible props (barrels, tar-casks, crates, urns, bone cairns, barricades).
	for (const abyss::DestructiblePropView& Prop : Snap.props)
	{
		if (Prop.id == abyss::kNoEntity || Prop.destroyed)
		{
			continue;
		}
		Present.Add(Prop.id);
		if (Props.Contains(Prop.id))
		{
			continue;
		}
		const std::string KindName(abyss::EnumName(Prop.kind));
		if (SpawnProp(Prop.id, abyss::EntityKind::Prop, "destructible:" + KindName, KindName, Prop.pos, &Snap) != nullptr)
		{
			ReconciledProps.Add(Prop.id);
		}
	}
	TArray<uint32> Gone;
	for (const uint32 Id : ReconciledProps)
	{
		if (!Present.Contains(Id))
		{
			Gone.Add(Id);
		}
	}
	for (const uint32 Id : Gone)
	{
		RemoveEntity(Id, /*bImmediate*/ false, abyss::DespawnReason::Collected);
	}
}

void UAbyssWorldBuilder::ApplyHeroEquipment(const abyss::Snapshot& Snap)
{
	using namespace AbyssWorldBuilderPrivate;
	AAbyssCharacterActor* Hero = FindCharacter(abyss::kHeroEntityId);
	const abyss::DataStore* Data = GetData();
	const UAbyssAssetLibrary* Assets = GetAssets();
	UAbyssAssetLibrary* MutableAssets = GetAssets();
	if (Hero == nullptr || Data == nullptr || Assets == nullptr || Snap.inventory == nullptr)
	{
		return;
	}
	const FAbyssArtAsset* HeroArt = ResolveCharacterArt(abyss::EntityKind::Hero, std::string(abyss::EnumName(Snap.hero.cls)),
		std::string(abyss::EnumName(Snap.hero.cls)));
	const FName HeldBy = HeroArt != nullptr ? HeroArt->Name : NAME_None;
	// I6 / R4: the equipped weapon / offhand base type picks the mesh; nullptr keeps the class default attachment.
	auto MeshFor = [&](abyss::EquipSlot Slot, FName& OutSocket) -> UStaticMesh*
	{
		const abyss::ItemInstance* Item = Snap.inventory->Equipped(Slot);
		const abyss::ItemBaseDef* Base = Item != nullptr ? Data->FindItemBase(Item->baseId) : nullptr;
		if (Base == nullptr || !Base->hasWeaponType)
		{
			return nullptr;
		}
		const FAbyssArtAsset* WeaponArt = Assets->GetManifest().FindWeapon(N(ToF(abyss::EnumName(Base->weaponType))), HeldBy);
		if (WeaponArt == nullptr)
		{
			return nullptr;
		}
		OutSocket = WeaponArt->AttachSocket;
		return MutableAssets->LoadStaticMesh(*WeaponArt);
	};
	FName MainSocket;
	FName OffSocket;
	UStaticMesh* Main = MeshFor(abyss::EquipSlot::Weapon, MainSocket);
	UStaticMesh* Off = MeshFor(abyss::EquipSlot::Offhand, OffSocket);
	Hero->SetWeaponMeshes(Main, MainSocket, Off, OffSocket);
}

AAbyssCharacterActor* UAbyssWorldBuilder::FindCharacter(abyss::EntityId Id) const
{
	const TObjectPtr<AAbyssCharacterActor>* Found = Characters.Find(Id);
	return Found != nullptr ? Found->Get() : nullptr;
}

AAbyssPropActor* UAbyssWorldBuilder::FindProp(abyss::EntityId Id) const
{
	const TObjectPtr<AAbyssPropActor>* Found = Props.Find(Id);
	return Found != nullptr ? Found->Get() : nullptr;
}

void UAbyssWorldBuilder::HandleCharacterNotify(AAbyssCharacterActor* Actor, FName Notify)
{
	if (UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this))
	{
		Vfx->PlayNotify(Actor, Notify);
	}
}

// =====================================================================================================================
// World UI
// =====================================================================================================================

void UAbyssWorldBuilder::SetWorldUi(IAbyssWorldUi* Ui)
{
	WorldUi = TWeakInterfacePtr<IAbyssWorldUi>(Ui);
	if (Ui != nullptr)
	{
		Ui->ClearWorldWidgets();
		for (const TPair<uint32, FWidgetEntry>& Pair : Widgets)
		{
			Ui->AddWorldWidget(Pair.Value.Desc);
		}
	}
}

IAbyssWorldUi* UAbyssWorldBuilder::GetWorldUi() const
{
	return WorldUi.Get();
}

void UAbyssWorldBuilder::AddWidget(abyss::EntityId Id, EAbyssWorldWidgetKind Kind, abyss::EntityKind EntityKind, const FString& DefId,
	AActor* Actor)
{
	FWidgetEntry& Entry = Widgets.FindOrAdd(Id);
	Entry.Desc.Id = Id;
	Entry.Desc.Kind = Kind;
	Entry.Desc.EntityKind = EntityKind;
	Entry.Desc.DefId = DefId;
	Entry.Actor = Actor;
	if (IAbyssWorldUi* Ui = GetWorldUi())
	{
		Ui->AddWorldWidget(Entry.Desc);
	}
}

void UAbyssWorldBuilder::RemoveWidget(abyss::EntityId Id)
{
	if (Widgets.Remove(Id) > 0)
	{
		if (IAbyssWorldUi* Ui = GetWorldUi())
		{
			Ui->RemoveWorldWidget(Id);
		}
	}
}

void UAbyssWorldBuilder::UpdateWorldWidgets()
{
	// Automatic discovery: a UI root object that also implements IAbyssWorldUi.
	if (!WorldUi.IsValid())
	{
		if (const UAbyssGameInstance* GameInstance = GetAbyssGameInstance())
		{
			if (IAbyssUiRoot* Root = GameInstance->GetUiRoot())
			{
				if (IAbyssWorldUi* Ui = Cast<IAbyssWorldUi>(Root))
				{
					SetWorldUi(Ui);
				}
			}
		}
	}
	IAbyssWorldUi* Ui = GetWorldUi();
	if (Ui == nullptr)
	{
		return;
	}
	TArray<FAbyssWorldWidgetFrame, TInlineAllocator<64>> Frames;
	for (const TPair<uint32, FWidgetEntry>& Pair : Widgets)
	{
		const AActor* Actor = Pair.Value.Actor.Get();
		if (Actor == nullptr)
		{
			continue;
		}
		FAbyssWorldWidgetFrame& Frame = Frames.AddDefaulted_GetRef();
		Frame.Id = Pair.Key;
		Frame.FeetLocation = Actor->GetActorLocation();
		if (const AAbyssCharacterActor* Character = Cast<AAbyssCharacterActor>(Actor))
		{
			Frame.OverheadLocation = Character->GetAnchorLocation(EAbyssAnchor::Overhead);
			Frame.Opacity = Character->GetPresentationOpacity();
		}
		else if (const AAbyssPropActor* Prop = Cast<AAbyssPropActor>(Actor))
		{
			Frame.OverheadLocation = Prop->GetAnchorLocation(EAbyssAnchor::Overhead);
			Frame.Opacity = Prop->IsFading() ? 0.f : 1.f;
		}
		else
		{
			Frame.OverheadLocation = Frame.FeetLocation + FVector(0.0, 0.0, 200.0);
		}
		Frame.bVisible = !Actor->IsHidden() && Frame.Opacity > 0.01f && !LastFrame.bCinematic;
	}
	Ui->UpdateWorldWidgets(Frames);
}

// =====================================================================================================================
// Per frame
// =====================================================================================================================

FVector2D UAbyssWorldBuilder::TrackedTile(abyss::EntityId Id, const abyss::Vec2& Current, double Alpha, float& OutSpeedTilesPerSec)
{
	FTrack& Track = Tracks.FindOrAdd(Id);
	const FVector2D Now(Current.x, Current.y);
	if (!Track.bValid)
	{
		Track.Prev = Track.Last = Now;
		Track.bValid = true;
	}
	else if (!Track.Last.Equals(Now, 1e-6))
	{
		Track.Prev = Track.Last;
		Track.Last = Now;
	}
	else if (LastFrame.StepsThisFrame > 0)
	{
		Track.Prev = Track.Last;   // it did not move this step
	}
	OutSpeedTilesPerSec = static_cast<float>(FVector2D::Distance(Track.Prev, Track.Last) * abyss::kSimTickHz);
	return FMath::Lerp(Track.Prev, Track.Last, Alpha);
}

void UAbyssWorldBuilder::PresentCharacters(const abyss::Snapshot& Snap, const FAbyssFrameInfo& Frame, float VisualDelta,
	float RealDelta)
{
	using namespace AbyssWorldBuilderPrivate;
	const UAbyssSimDriver* Driver = UAbyssSimDriver::Get(this);
	const FAbyssSnapshotIndex* Index = Driver != nullptr ? &Driver->GetSnapshotIndex() : nullptr;
	const double Alpha = Frame.Alpha;
	const abyss::Vec2 HeroTile = AbyssUnits::LerpTile(Snap.hero.prevPos, Snap.hero.pos, Alpha);

	for (const TPair<uint32, TObjectPtr<AAbyssCharacterActor>>& Pair : Characters)
	{
		AAbyssCharacterActor* Actor = Pair.Value.Get();
		if (Actor == nullptr)
		{
			continue;
		}
		const abyss::EntityId Id = Pair.Key;
		FAbyssCharacterFrame CharacterFrame;
		CharacterFrame.CameraYawDeg = CameraRig != nullptr ? CameraRig->GetYawDegrees() : 45.f;
		abyss::Vec2 Tile;
		switch (Actor->GetEntityKind())
		{
		case abyss::EntityKind::Hero:
		{
			Tile = HeroTile;
			CharacterFrame.Facing = ToFlat(Snap.hero.facing).GetSafeNormal();
			const FVector2D StepDelta(
				(Snap.hero.pos.x - Snap.hero.prevPos.x) * AbyssUnits::TileUU,
				(Snap.hero.pos.y - Snap.hero.prevPos.y) * AbyssUnits::TileUU);
			CharacterFrame.MoveDir = StepDelta.SizeSquared() > 1e-4 ? StepDelta.GetSafeNormal() : CharacterFrame.Facing;
			CharacterFrame.SpeedCmS = static_cast<float>(Snap.hero.speedTilesPerSec * AbyssUnits::TileUU);
			CharacterFrame.bMoving = Snap.hero.moving;
			CharacterFrame.bAlive = Snap.hero.life == abyss::HeroLife::Alive;
			CharacterFrame.StatusMask = Snap.hero.statusMask;
			// 2G stage H (K6): the Ashnumb band (mobile low: the tint fallback; AbyssWorldStateRules).
			CharacterFrame.AshnumbStacks = Snap.hero.ashnumbStacks;
			CharacterFrame.bAshnumbBand = AbyssWorldStateRules::BandAllowed(Quality.Tier, Quality.bMobile);
			break;
		}
		case abyss::EntityKind::Monster:
		{
			const abyss::MonsterView* Monster = Index != nullptr ? Index->FindMonster(Id) : nullptr;
			if (Monster == nullptr)
			{
				continue;
			}
			Tile = AbyssUnits::LerpTile(Monster->prevPos, Monster->pos, Alpha);
			// Its heading, but the hero while it attacks (a blocker keeps its shield front: AbyssMonsterLookRules); a
			// fleeing monster walks / runs like a chasing one (2G U3).
			const bool bFacesHeading = AbyssMonsterLookRules::FacesHeading(Monster->state, Monster->blockArcDeg);
			CharacterFrame.Facing = bFacesHeading ? ToFlat(Monster->heading).GetSafeNormal() : DirectionTo(Tile, HeroTile);
			CharacterFrame.SpeedCmS = static_cast<float>(Monster->speedTilesPerSec * AbyssUnits::TileUU);
			CharacterFrame.bMoving = AbyssMonsterLookRules::CountsAsMoving(Monster->state, Monster->speedTilesPerSec);
			CharacterFrame.bAlive = Monster->alive;
			CharacterFrame.bWindingUp = Monster->windingUp;
			CharacterFrame.StatusMask = Monster->statusMask;
			CharacterFrame.bElite = Monster->elite;
			// K1 holds (the mini-boss's Taunt while its dialogue holds it) and the stun pose (status Stun).
			CharacterFrame.HoldAction = Monster->holdAction;
			CharacterFrame.bStunned = (Monster->statusMask & (1u << static_cast<uint32>(abyss::StatusType::Stun))) != 0;
			// K7 (U6): a dormant monster holds a still pose facing its heading; one after the hero plays no idle variant.
			CharacterFrame.bDormant = Monster->dormant && Monster->alive;
			CharacterFrame.bAggro = Monster->state != abyss::MonsterState::Idle && Monster->state != abyss::MonsterState::Patrol;
			if (CharacterFrame.bDormant)
			{
				// Its rank along its line (RankDormant, a frame after it is first seen): the actor keeps the last one
				// and delays its Rise by it, so the rank rises as a ripple from one end whatever the entity ids are.
				if (const FDormantShown* Shown = DormantShown.Find(Id))
				{
					CharacterFrame.DormantRank = Shown->Rank;
				}
				else
				{
					FDormantShown& Added = DormantShown.Add(Id);
					Added.PackId = Monster->packId;
					Added.Tile = Monster->pos;
					bDormantRanksDirty = true;
					++VisitDormantSeen;
					SubDungeonProbe.DormantSeen = FMath::Max(SubDungeonProbe.DormantSeen, VisitDormantSeen);
				}
			}
			else if (DormantShown.Remove(Id) > 0)
			{
				if (Monster->alive)
				{
					++VisitDormantWakes;
					SubDungeonProbe.DormantWakes = FMath::Max(SubDungeonProbe.DormantWakes, VisitDormantWakes);
				}
				else
				{
					// it died in its still pose (a kill in one blow, the cleanse's collapse)
					++VisitDormantFell;
					SubDungeonProbe.DormantFell = FMath::Max(SubDungeonProbe.DormantFell, VisitDormantFell);
				}
			}
			// DR5: the mood's wind-up tint (zone_moods.json port.windupTint; else the web port's #FFC4B0 / #FF7A5C).
			if (ZoneActor != nullptr)
			{
				CharacterFrame.bHasWindupTint = true;
				CharacterFrame.WindupTint = ZoneActor->GetWindupTint(/*bElite*/ false);
				CharacterFrame.WindupTintElite = ZoneActor->GetWindupTint(/*bElite*/ true);
			}
			break;
		}
		case abyss::EntityKind::Npc:
		{
			const abyss::NpcView* Npc = Index != nullptr ? Index->FindNpc(Id) : nullptr;
			if (Npc == nullptr)
			{
				continue;
			}
			Tile = Npc->pos;
			CharacterFrame.Facing = Npc->heroNear ? DirectionTo(Npc->pos, HeroTile) : ToFlat(Npc->facing).GetSafeNormal();
			CharacterFrame.bTalking = Npc->talking;
			break;
		}
		case abyss::EntityKind::Pet:
		{
			if (!Snap.pet.present || Snap.pet.id != Id)
			{
				continue;
			}
			Tile = AbyssUnits::LerpTile(Snap.pet.prevPos, Snap.pet.pos, Alpha);
			CharacterFrame.Facing = ToFlat(Snap.pet.facing).GetSafeNormal();
			const double StepTiles = FVector2D::Distance(ToFlat(Snap.pet.prevPos), ToFlat(Snap.pet.pos));
			CharacterFrame.SpeedCmS = static_cast<float>(StepTiles * abyss::kSimTickHz * AbyssUnits::TileUU);
			CharacterFrame.bMoving = StepTiles > 1e-4;
			CharacterFrame.bExhausted = Snap.pet.exhausted;
			break;
		}
		default:
		{
			// Escort / defend targets: markers without prevPos -> tracked interpolation.
			const abyss::WorldMarkerView* Marker = Index != nullptr ? Index->FindMarker(Id) : nullptr;
			if (Marker == nullptr)
			{
				continue;
			}
			float SpeedTiles = 0.f;
			const FVector2D Tracked = TrackedTile(Id, Marker->pos, Alpha, SpeedTiles);
			Tile = abyss::Vec2(Tracked.X, Tracked.Y);
			const FTrack* Track = Tracks.Find(Id);
			if (Track != nullptr && !Track->Prev.Equals(Track->Last, 1e-6))
			{
				CharacterFrame.Facing = (Track->Last - Track->Prev).GetSafeNormal();
			}
			CharacterFrame.SpeedCmS = SpeedTiles * static_cast<float>(AbyssUnits::TileUU);
			CharacterFrame.bMoving = SpeedTiles > 0.05f;
			CharacterFrame.bAlive = Marker->maxHp <= 0.0 || Marker->hp > 0.0;
			break;
		}
		}
		CharacterFrame.Location = GroundAt(Tile);
		Actor->PresentFrame(CharacterFrame, Frame, VisualDelta, RealDelta);
	}
	// Wave 3 close-out (the autotest's verdict): every monster this visit showed dormant still stands dormant, or was seen
	// waking or falling above. One whose actor or view is gone without either is unaccounted for.
	if (DormantShown.Num() > 0)
	{
		int32 Standing = 0;
		for (const TPair<uint32, FDormantShown>& Pair : DormantShown)
		{
			Standing += Characters.Contains(Pair.Key) && Index != nullptr && Index->FindMonster(Pair.Key) != nullptr ? 1 : 0;
		}
		SubDungeonProbe.DormantUnaccounted = FMath::Max(SubDungeonProbe.DormantUnaccounted,
			AbyssSubDungeonRules::DormantUnaccounted(VisitDormantSeen, VisitDormantWakes, VisitDormantFell, Standing));
	}
}

void UAbyssWorldBuilder::PresentProps(const abyss::Snapshot& Snap, const FAbyssFrameInfo& Frame, float VisualDelta)
{
	const UAbyssSimDriver* Driver = UAbyssSimDriver::Get(this);
	const FAbyssSnapshotIndex* Index = Driver != nullptr ? &Driver->GetSnapshotIndex() : nullptr;
	for (const TPair<uint32, TObjectPtr<AAbyssPropActor>>& Pair : Props)
	{
		AAbyssPropActor* Actor = Pair.Value.Get();
		if (Actor == nullptr)
		{
			continue;
		}
		FVector Location = Actor->GetActorLocation();
		if (Index != nullptr)
		{
			if (const abyss::GroundItemView* Item = Index->FindGroundItem(Pair.Key))
			{
				Location = GroundAt(Item->pos + Item->visualOffset);
			}
			else if (const abyss::PotionDropView* Potion = Index->FindPotion(Pair.Key))
			{
				Location = GroundAt(Potion->pos);
			}
			else if (const abyss::WorldMarkerView* Marker = Index->FindMarker(Pair.Key))
			{
				Location = GroundAt(Marker->pos);
				// U4: a defend target standing on a yielding set piece (the Boneyard Gate) takes the piece's facing.
				float FacingYawDeg = 0.f;
				if (Marker->kind == abyss::MarkerKind::DefendTarget && ZoneActor != nullptr
					&& ZoneActor->GetSetPieceYieldFacing(Marker->pos, FacingYawDeg))
				{
					Actor->SetFacingYaw(FacingYawDeg);
				}
			}
			else
			{
				Location.Z = GetGroundHeight(Location.X, Location.Y);
			}
		}
		Actor->PresentFrame(Location, VisualDelta, TimeSec);
	}
}

void UAbyssWorldBuilder::UpdateLeaving(float VisualDelta)
{
	using namespace AbyssWorldBuilderPrivate;
	const AAbyssCharacterActor* Hero = FindCharacter(abyss::kHeroEntityId);
	const FVector HeroChest = Hero != nullptr ? Hero->GetAnchorLocation(EAbyssAnchor::Chest) : FVector::ZeroVector;
	for (int32 Index = 0; Index < Leaving.Num();)
	{
		FLeaving& Entry = Leaving[Index];
		AActor* Actor = Entry.Actor.Get();
		bool bDone = Actor == nullptr;
		if (AAbyssCharacterActor* Character = Cast<AAbyssCharacterActor>(Actor))
		{
			FAbyssCharacterFrame Frame;
			Frame.Location = Character->GetActorLocation();
			Frame.CameraYawDeg = CameraRig != nullptr ? CameraRig->GetYawDegrees() : 45.f;
			Frame.bAlive = false;
			Character->PresentFrame(Frame, LastFrame, VisualDelta, VisualDelta);
			Entry.ElapsedSec += VisualDelta;
			bDone = Character->IsDeathFinished() || Entry.ElapsedSec > 5.f;
		}
		else if (AAbyssPropActor* Prop = Cast<AAbyssPropActor>(Actor))
		{
			Entry.ElapsedSec += VisualDelta;
			FVector Location = Entry.Start;
			if (Entry.FlySec > 0.f && Hero != nullptr)
			{
				const float T = FMath::Clamp(Entry.ElapsedSec / Entry.FlySec, 0.f, 1.f);
				Location = FMath::Lerp(Entry.Start, HeroChest - FVector(0.0, 0.0, Prop->GetVisualHeightCm() * 0.5f),
					AbyssWorldUtil::EaseInCubic(T));
				Location.Z += 18.f * AbyssWorldUtil::VfxPxToCm * FMath::Sin(UE_PI * T);   // 18 px arc
			}
			Prop->PresentFrame(Location, VisualDelta, TimeSec);
			bDone = Prop->IsFadeFinished() || Entry.ElapsedSec > 5.f;
		}
		if (bDone)
		{
			if (Actor != nullptr)
			{
				Actor->Destroy();
			}
			Leaving.RemoveAtSwap(Index, 1, EAllowShrinking::No);
		}
		else
		{
			++Index;
		}
	}
}

void UAbyssWorldBuilder::UpdateCamera(const abyss::Snapshot& Snap, float RealDelta)
{
	EnsureCameraRig();
	if (CameraRig == nullptr)
	{
		return;
	}
	const UAbyssAssetLibrary* Assets = GetAssets();
	const float FocusZ = Assets != nullptr ? Assets->GetManifest().GetShading().CameraFocusZCm : 50.f;
	const AAbyssCharacterActor* Hero = FindCharacter(abyss::kHeroEntityId);
	const bool bHasHero = Hero != nullptr;
	const FVector HeroFocus = (bHasHero ? Hero->GetActorLocation() : GroundAt(Snap.hero.pos)) + FVector(0.0, 0.0, FocusZ);
	if (bStoryFocusActive && StoryFocusEntity != abyss::kNoEntity)
	{
		if (StoryFocusEntity == abyss::kHeroEntityId)
		{
			CameraRig->UpdateStoryFocusTarget(HeroFocus);
		}
		else if (const UAbyssActorRegistry* Registry = UAbyssActorRegistry::Get(this))
		{
			if (const AActor* Target = Registry->Find(StoryFocusEntity))
			{
				CameraRig->UpdateStoryFocusTarget(Target->GetActorLocation() + FVector(0.0, 0.0, FocusZ));
			}
		}
	}
	// Immersive v0.40: intimate 3D dialogue camera dolly whenever talking to an NPC or reading an NPC quest card.
	bool bDialogueCam = false;
	FVector DialogueNpcFocus = HeroFocus;
	if (!Snap.cinematic && !bStoryFocusActive)
	{
		std::string ActiveNpcId;
		if (Snap.dialogue != nullptr && Snap.dialogue->open && !Snap.dialogue->npcId.empty())
		{
			ActiveNpcId = Snap.dialogue->npcId;
		}
		else if (Snap.questCard != nullptr && Snap.questCard->open && !Snap.questCard->npcId.empty())
		{
			ActiveNpcId = Snap.questCard->npcId;
		}
		if (!ActiveNpcId.empty())
		{
			for (const abyss::NpcView& Npc : Snap.npcs)
			{
				if (Npc.npcId == ActiveNpcId)
				{
					const AAbyssCharacterActor* NpcActor = FindCharacter(Npc.id);
					DialogueNpcFocus = (NpcActor != nullptr ? NpcActor->GetActorLocation() : GroundAt(Npc.pos))
						+ FVector(0.0, 0.0, FocusZ);
					bDialogueCam = true;
					break;
				}
			}
		}
	}
	CameraRig->SetDialogueFocus(bDialogueCam, HeroFocus, DialogueNpcFocus);
	CameraRig->SetBossFramingActive(Snap.bossBar.show || !Snap.arenas.empty());
	CameraRig->UpdateRig(RealDelta, HeroFocus, true);
	// P10 / P14: the sun's CSM distance and the fog start follow the zoom (re-fitted past 2 %); look cvars apply live.
	if (ZoneActor != nullptr)
	{
		ZoneActor->UpdateView(CameraRig->GetCurrentDistance());
	}
}

void UAbyssWorldBuilder::UpdateIndicators(const abyss::Snapshot& Snap, float RealDelta)
{
	using namespace AbyssWorldBuilderPrivate;
	// Target ring under the attack lock / nearest aggro (combat-feel.md 9.5, art-inventory-ch1.md 6.8).
	if (TargetRing != nullptr)
	{
		const AAbyssCharacterActor* Target = Snap.hero.indicator != abyss::kNoEntity ? FindCharacter(Snap.hero.indicator) : nullptr;
		const bool bShow = Target != nullptr && !Target->IsHidden() && !LastFrame.bCinematic
			&& Target->GetEntityKind() == abyss::EntityKind::Monster;
		TargetRing->SetVisibility(bShow);
		if (bShow)
		{
			const float Diameter = FMath::Max(80.f, Target->GetBlobRadiusCm() * 2.6f);
			TargetRing->SetWorldLocation(Target->GetActorLocation() + FVector(0.0, 0.0, 2.5));
			TargetRing->SetWorldScale3D(FVector(Diameter / 100.f, Diameter / 100.f, 1.f));
		}
	}
	UpdateSelectionRims(Snap);
	// Quest guide arrow orbiting the hero (QuestGuide target; turn-ins brighter).
	if (GuideArrow != nullptr)
	{
		const AAbyssCharacterActor* Hero = FindCharacter(abyss::kHeroEntityId);
		const bool bShow = Snap.guide.Valid() && Hero != nullptr && !LastFrame.bCinematic && !LastFrame.bFrozen
			&& Snap.hero.life == abyss::HeroLife::Alive;
		GuideArrow->SetVisibility(bShow);
		if (bShow)
		{
			const FVector HeroLocation = Hero->GetActorLocation();
			const FVector Goal = GroundAt(Snap.guide.pos);
			FVector2D Direction(Goal.X - HeroLocation.X, Goal.Y - HeroLocation.Y);
			const double Distance = Direction.Size();
			GuideArrow->SetVisibility(Distance > 150.0);
			if (Distance > 1.0)
			{
				Direction /= Distance;
				const float Pulse = 3.f * AbyssWorldUtil::VfxPxToCm * (0.5f + 0.5f * FMath::Sin(static_cast<float>(TimeSec) * 5.f));
				const FVector Location = HeroLocation + FVector(Direction.X, Direction.Y, 0.0) * (GuideRadiusCm + Pulse)
					+ FVector(0.0, 0.0, GuideHeightCm);
				const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Direction.Y, Direction.X));
				const float YawOffset = GetAssets() != nullptr ? GetAssets()->GetManifest().GetShading().MeshYawOffsetDeg : -90.f;
				GuideArrow->SetWorldLocationAndRotation(Location, FRotator(0.f, Yaw + YawOffset, 0.f));
				const bool bTurnIn = Snap.guide.reason == abyss::GuideReason::TurnIn;
				const FLinearColor Color = bTurnIn ? FLinearColor::White : AbyssWorldUtil::ColorFromRgb(0xFFF2D0);
				GuideArrow->SetCustomPrimitiveDataVector4(AbyssCpd::TintR, FVector4(Color.R, Color.G, Color.B, 1.0));
				GuideArrow->SetCustomPrimitiveDataFloat(AbyssCpd::TintAmount, bTurnIn ? 0.95f : 0.8f);
			}
		}
	}
}

void UAbyssWorldBuilder::UpdateSelectionRims(const abyss::Snapshot& Snap)
{
	// DECISIONS R16 (contract C1, AAbyssCharacterActor::SetSelectionRim): the hero always (alive, outside cinematics), the
	// attack target / ring indicator, and the hovered monster when it is not the target. Nothing during a cinematic.
	TArray<TPair<uint32, EAbyssSelectionRim>, TInlineAllocator<3>> Wanted;
	if (!LastFrame.bCinematic)
	{
		const AAbyssCharacterActor* Hero = FindCharacter(abyss::kHeroEntityId);
		if (Hero != nullptr && !Hero->IsHidden() && Snap.hero.life == abyss::HeroLife::Alive)
		{
			Wanted.Emplace(abyss::kHeroEntityId, EAbyssSelectionRim::Hero);
		}
		auto IsRimmableMonster = [this](abyss::EntityId Id)
		{
			const AAbyssCharacterActor* Actor = Id != abyss::kNoEntity ? FindCharacter(Id) : nullptr;
			return Actor != nullptr && !Actor->IsHidden() && !Actor->IsDying() && Actor->GetEntityKind() == abyss::EntityKind::Monster;
		};
		const abyss::EntityId TargetId = Snap.hero.indicator;
		if (IsRimmableMonster(TargetId))
		{
			Wanted.Emplace(TargetId, EAbyssSelectionRim::Target);
		}
		const UAbyssInputSubsystem* Input = UAbyssInputSubsystem::Get(this);
		const abyss::EntityId HoverId = Input != nullptr ? Input->GetHoveredEntity() : abyss::kNoEntity;
		if (HoverId != TargetId && IsRimmableMonster(HoverId))
		{
			Wanted.Emplace(HoverId, EAbyssSelectionRim::Hover);
		}
	}
	// Actors that lost their rim go back to None; the wanted ones are (re)applied every frame (the actor ignores a
	// repeat of its current rim, and a re-announced hero gets its rim back after ResetPresentation).
	for (const uint32 Id : RimmedCharacters)
	{
		if (!Wanted.ContainsByPredicate([Id](const TPair<uint32, EAbyssSelectionRim>& Entry) { return Entry.Key == Id; }))
		{
			if (AAbyssCharacterActor* Actor = FindCharacter(Id))
			{
				Actor->SetSelectionRim(EAbyssSelectionRim::None);
			}
		}
	}
	RimmedCharacters.Reset();
	const bool bHeroRimElevated = Snap.hero.inCombat
		|| Snap.hero.target != abyss::kNoEntity
		|| Snap.hero.indicator != abyss::kNoEntity;
	for (const TPair<uint32, EAbyssSelectionRim>& Entry : Wanted)
	{
		if (AAbyssCharacterActor* Actor = FindCharacter(Entry.Key))
		{
			if (Entry.Value == EAbyssSelectionRim::Hero)
			{
				Actor->SetHeroRimElevated(bHeroRimElevated);
			}
			Actor->SetSelectionRim(Entry.Value);
			RimmedCharacters.Add(Entry.Key);
		}
	}
}

void UAbyssWorldBuilder::UpdateLightingCollection(float RealDelta)
{
	LightingRefreshSec -= RealDelta;
	if (LightingRefreshSec > 0.f)
	{
		return;
	}
	LightingRefreshSec = FMath::Max(0.f, Quality.LightingUpdateIntervalMs / 1000.f);
	UAbyssAssetLibrary* Assets = GetAssets();
	UWorld* OwningWorld = GetWorld();
	UMaterialParameterCollection* Collection = Assets != nullptr ? Assets->GetLightingCollection() : nullptr;
	UMaterialParameterCollectionInstance* Instance = Collection != nullptr && OwningWorld != nullptr
		? OwningWorld->GetParameterCollectionInstance(Collection)
		: nullptr;
	if (Instance == nullptr)
	{
		UE_CLOG(!bLightingMissLogged, LogAbyss, Warning,
			TEXT("MPC_AF_Lighting unavailable (%s): materials use the collection defaults"),
			Collection != nullptr ? TEXT("no world instance") : TEXT("collection not found under /Game/Abyssfire/Materials"));
		bLightingMissLogged = true;
		return;
	}
	auto SetVector = [Collection, Instance](const TCHAR* Name, const FLinearColor& Value)
	{
		const FName ParameterName(Name);
		if (Collection->GetVectorParameterByName(ParameterName) != nullptr)
		{
			Instance->SetVectorParameterValue(ParameterName, Value);
		}
	};
	auto SetScalar = [Collection, Instance](const TCHAR* Name, float Value)
	{
		const FName ParameterName(Name);
		if (Collection->GetScalarParameterByName(ParameterName) != nullptr)
		{
			Instance->SetScalarParameterValue(ParameterName, Value);
		}
	};
	FVector DirToLight = Assets->GetManifest().GetShading().DirToLight;
	FLinearColor SunColor = FLinearColor::White;
	FLinearColor Ambient(0.55f, 0.55f, 0.6f);
	FLinearColor Rim = Assets->GetManifest().GetShading().RimColor;
	if (ZoneActor != nullptr)
	{
		DirToLight = ZoneActor->GetDirToLight();
		SunColor = ZoneActor->GetSunColor();
		Ambient = ZoneActor->GetAmbientFill();
		Rim = ZoneActor->GetRimColor();
	}
	const FLinearColor Dir(static_cast<float>(DirToLight.X), static_cast<float>(DirToLight.Y), static_cast<float>(DirToLight.Z), 0.f);
	SetVector(TEXT("SunDir"), Dir);
	SetVector(TEXT("KeyLightDir"), Dir);
	SetVector(TEXT("SunColor"), SunColor);
	SetVector(TEXT("Ambient"), Ambient);
	SetVector(TEXT("RimColor"), Rim);
	SetScalar(TEXT("CameraTanHalfFovY"), CameraRig != nullptr ? CameraRig->GetTanHalfFovY() : 0.1773f);
	SetScalar(TEXT("TimeSec"), static_cast<float>(FMath::Fmod(TimeSec, 3600.0)));
	// DECISIONS P11 / R3 (art pass): the lit ground's sun term (the sun itself is pi lux now) and the screen-space ink
	// width scale. The Light* slots (torches, campfires, spell glows) belong to UAbyssVfxSystem: never written here.
	SetScalar(TEXT("SunScale"), AAbyssZoneActor::GetSunScale());
	SetScalar(TEXT("InkScale"), FMath::Max(0.f, CVarAbyssInkScale.GetValueOnGameThread()));
	UE_CLOG(!bLightingWriteLogged, LogAbyss, Log, TEXT("MPC_AF_Lighting written: sun %s, ambient %s, rim %s, key light %s"),
		*SunColor.ToString(), *Ambient.ToString(), *Rim.ToString(), *DirToLight.ToString());
	bLightingWriteLogged = true;
}

void UAbyssWorldBuilder::SyncFrame(const abyss::Snapshot& Snap, const FAbyssFrameInfo& Frame)
{
	const float RealDelta = static_cast<float>(FMath::Clamp(Frame.RealDeltaMs / 1000.0, 0.0, 0.25));
	const float VisualDelta = RealDelta * FMath::Max(0.f, Frame.VisualTimeDilation);
	const double PrevTimeSec = TimeSec;
	TimeSec += RealDelta;
	LastFrame = Frame;
	CachedHeroWeaponArchetype = Snap.hero.weaponArchetype;
	CachedZoneMapId = Snap.zone.mapId;
	if (HitSlotsFrame != Frame.FrameNumber)
	{
		HitSlots.Reset();
		HitSlotsFrame = Frame.FrameNumber;
	}

	ReconcileMarkers(Snap);
	// 2G stage H: the held NPCs no beat needs any more (the director idle, the beat over, the safety times) go.
	if (StoryNpcHolds.IsValid() && (!StoryNpcHolds->Rules.Empty() || HeldNpcs.Num() > 0))
	{
		StoryNpcHolds->Rules.Update(TimeSec, Snap.storyBusy);
		ReleaseHeldNpcs(/*bAll*/ false);
	}
	UpdateSubDungeon(Snap);   // U6: the cleanse sequence's swaps and recipes, before the mood reads its progress
	UpdateZoneMood(Snap);
	SyncWave2Presentation(Snap, /*bForce*/ false);
	SyncWave3Presentation(Snap, /*bForce*/ false);
	SyncWave4Presentation(Snap, /*bForce*/ false);
	if (ZoneActor != nullptr)
	{
		if (ZoneActor->IsBreachStormActive())
		{
			ZoneActor->UpdateBreachProximity(GroundAt(Snap.hero.pos));
		}
		if (ZoneActor->IsEclipseArenaActive())
		{
			ZoneActor->UpdateEclipseLanternFocus(GroundAt(Snap.hero.pos));
		}
		ZoneActor->TickAtmosphere(RealDelta);
	}
	UpdateGradeCollection(&Snap);
	// U4: a yielding set piece is hidden while a defend target of the same art stands on it.
	if (ZoneActor != nullptr)
	{
		TArray<abyss::Vec2, TInlineAllocator<4>> DefendTargets;
		for (const abyss::WorldMarkerView& Marker : Snap.markers)
		{
			if (Marker.kind == abyss::MarkerKind::DefendTarget)
			{
				DefendTargets.Add(Marker.pos);
			}
		}
		ZoneActor->UpdateSetPieceYields(DefendTargets);
	}
	PresentCharacters(Snap, Frame, VisualDelta, RealDelta);
	PresentProps(Snap, Frame, VisualDelta);
	UpdateLeaving(VisualDelta);
	UpdateEchoes(RealDelta);
	UpdateCamera(Snap, RealDelta);

	// Occlusion fade (R1): the hero (chest, head) and living monsters near it; ground loot near the hero also fades the
	// low dressing it lies in (a drop inside a berry bush is otherwise hidden by the mesh).
	if (ZoneActor != nullptr && CameraRig != nullptr && CameraRig->GetCamera() != nullptr)
	{
		TArray<FVector, TInlineAllocator<16>> Targets;
		TArray<FVector, TInlineAllocator<AbyssWorldBuilderPrivate::MaxLootOcclusionTargets>> LootTargets;
		if (const AAbyssCharacterActor* Hero = FindCharacter(abyss::kHeroEntityId))
		{
			const float ZoomOccScale = FMath::Max(1.f, CameraRig->GetZoomFactor());
			const float LootRange = AbyssWorldBuilderPrivate::NearLootOcclusionTiles * ZoomOccScale * static_cast<float>(AbyssUnits::TileUU);
			for (const TPair<uint32, TObjectPtr<AAbyssPropActor>>& Pair : Props)
			{
				const AAbyssPropActor* Prop = Pair.Value.Get();
				if (Prop == nullptr || Prop->IsHidden() || LootTargets.Num() >= AbyssWorldBuilderPrivate::MaxLootOcclusionTargets
					|| (Prop->GetEntityKind() != abyss::EntityKind::GroundItem && Prop->GetEntityKind() != abyss::EntityKind::PotionDrop))
				{
					continue;
				}
				const FVector PropLocation = Prop->GetActorLocation();
				if (FVector::DistSquared2D(PropLocation, Hero->GetActorLocation()) < LootRange * LootRange)
				{
					LootTargets.Add(PropLocation + FVector(0.0, 0.0, 0.4 * Prop->GetVisualHeightCm()));
				}
			}
			Targets.Add(Hero->GetActorLocation() + FVector(0.0, 0.0, 30.0));
			Targets.Add(Hero->GetAnchorLocation(EAbyssAnchor::Chest));
			Targets.Add(Hero->GetAnchorLocation(EAbyssAnchor::Head));
			const FVector HeroLocation = Hero->GetActorLocation();
			const float Range = AbyssWorldBuilderPrivate::NearMonsterOcclusionTiles * ZoomOccScale * static_cast<float>(AbyssUnits::TileUU);
			for (const TPair<uint32, TObjectPtr<AAbyssCharacterActor>>& Pair : Characters)
			{
				// Living monsters only (world-map-nav.md 15.6): a dying one sinks and fades out by itself, and a prop
				// faded for it would stay see-through until the corpse is gone.
				const AAbyssCharacterActor* Actor = Pair.Value.Get();
				if (Actor != nullptr && Actor->GetEntityKind() == abyss::EntityKind::Monster && !Actor->IsHidden() && !Actor->IsDying()
					&& FVector::DistSquared2D(Actor->GetActorLocation(), HeroLocation) < Range * Range && Targets.Num() < 16)
				{
					Targets.Add(Actor->GetAnchorLocation(EAbyssAnchor::Chest));
				}
			}
		}
		ZoneActor->UpdateOcclusion(Targets, LootTargets, CameraRig->GetCamera()->GetComponentLocation(), VisualDelta);
	}

	UpdateIndicators(Snap, RealDelta);
	UpdateLightingCollection(RealDelta);
	// Dark remake 2G (U3): the corpses (ash husks on the sim clock) and the monster-state loops, after the characters are
	// placed and before the VFX tick so the recipes they start this frame are emitted this frame.
	if (UAbyssCorpseLayer* Corpses = UAbyssCorpseLayer::Get(this))
	{
		Corpses->Tick(Frame, Snap, VisualDelta, RealDelta);
	}
	// Dark remake 2G (U2): the enemy telegraphs on the sim clock (decals, hazards, the arena), before the VFX tick so the
	// contact / hazard / ring recipes they start this frame are emitted this frame.
	if (UAbyssTelegraphSystem* Telegraphs = UAbyssTelegraphSystem::Get(this))
	{
		Telegraphs->Tick(Frame, Snap);
	}
	TickCampMicroLife(Snap, PrevTimeSec, TimeSec);
	if (UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this))
	{
		Vfx->Tick(VisualDelta, Frame, Snap);
	}
	UpdateWorldWidgets();

	// The screen-percentage cap follows the viewport height (window resize / rotation) and abyss.RenderScale: a poll
	// that does nothing unless one of them, or the tier, changed (audit F1).
	if ((Frame.FrameNumber % 60u) == 0u)
	{
		RefreshQuality();
	}

	// Last, once everything this frame loads is loaded: in uncooked runs a material whose shaders are still compiling
	// draws its meshes with the engine's default material (the second Mac playtest's dark lumps were the plains berry
	// bushes and grass tufts on the foliage masters). The first frames of a zone finish that work before they are drawn
	// (abyss.WaitForCompilation, bounded by abyss.WaitForCompilationMaxSec; a no-op in cooked builds). After a timed-out
	// wait the zone's next frames do not wait again: the rest compiles in the background, and the zone actor's shader
	// gate keeps the dressing that is still compiling hidden.
	const double ProbeWaitStart = AbyssPerfProbe::IsActive() ? FPlatformTime::Seconds() : 0.0;
	const EAbyssCompileWait CompileWait = UAbyssAssetLibrary::WaitForPendingCompilation(CompileWaitFrames > 0);
	if (CompileWait != EAbyssCompileWait::None && ProbeWaitStart > 0.0)
	{
		AbyssPerfProbe::AddMs(AbyssPerfProbe::ECounter::CompileWaits, (FPlatformTime::Seconds() - ProbeWaitStart) * 1000.0);
	}
	CompileWaitFrames = CompileWait == EAbyssCompileWait::TimedOut ? 0 : FMath::Max(0, CompileWaitFrames - 1);
}

// =====================================================================================================================
// Events
// =====================================================================================================================

void UAbyssWorldBuilder::HandleCameraShake(const abyss::EvCameraShake& Event)
{
	if (CameraRig != nullptr && bCameraShakeEnabled)
	{
		CameraRig->StartShake(static_cast<float>(Event.durationMs), static_cast<float>(Event.intensity));
	}
}

void UAbyssWorldBuilder::HandleVfxShake(float DurationMs, float Intensity)
{
	// Recipe shakes (skills, level-up): FxEngine's 120 ms throttle ran in UAbyssVfxSystem::RequestShake; the rig adds the
	// no-override rule (combat-feel.md 11.5).
	if (CameraRig != nullptr && bCameraShakeEnabled)
	{
		CameraRig->StartShake(DurationMs, Intensity, EAbyssShakeSource::Direct);
	}
}

void UAbyssWorldBuilder::HandleVfxDirectionalKick(FVector2D GroundDir, float AmplitudeCm, float DurationSec)
{
	if (CameraRig != nullptr && bCameraShakeEnabled)
	{
		CameraRig->AddDirectionalKick(GroundDir, AmplitudeCm, DurationSec);
	}
}

void UAbyssWorldBuilder::HandleCuePlayed(FName CueId)
{
	if (ZoneActor == nullptr || !bZoneBuilt)
	{
		return;
	}
	TArray<FAbyssZoneEffectSpot> Spots;
	ZoneActor->GetSetPieceCueSpots(CueId, Spots);
	UAbyssVfxSystem* Vfx = Spots.Num() > 0 ? UAbyssVfxSystem::Get(this) : nullptr;
	if (Vfx == nullptr)
	{
		return;
	}
	for (const FAbyssZoneEffectSpot& Spot : Spots)
	{
		// The bell frame's ripple (camp.bell_toll: rings off the bell, a ground ring, falling ash) at its bell socket.
		FAbyssVfxContext Context;
		Context.Origin = Context.Target = Context.Point = Spot.Location;
		TArray<FName, TInlineAllocator<4>> Recipes;
		Spot.GetRecipes(Recipes);
		Vfx->PlayFirst(Recipes, Context);
	}
}

void UAbyssWorldBuilder::TickCampMicroLife(const abyss::Snapshot& Snap, double PrevTimeSec, double NowTimeSec)
{
	if (Snap.cinematic || Snap.frozen || ZoneActor == nullptr || !bZoneBuilt || NowTimeSec <= PrevTimeSec)
	{
		return;
	}
	UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this);
	if (Vfx == nullptr)
	{
		return;
	}
	constexpr double MaxRangeSqTiles = 14.0 * 14.0;
	constexpr int32 MaxBurstsPerFrame = 2;
	int32 BurstsEmitted = 0;
	for (const abyss::NpcView& Npc : Snap.npcs)
	{
		if (BurstsEmitted >= MaxBurstsPerFrame)
		{
			break;
		}
		const double Dx = Npc.pos.x - Snap.hero.pos.x;
		const double Dy = Npc.pos.y - Snap.hero.pos.y;
		if ((Dx * Dx + Dy * Dy) > MaxRangeSqTiles)
		{
			continue;
		}
		AAbyssCharacterActor* Actor = FindCharacter(Npc.id);
		if (Actor == nullptr || Actor->IsHidden())
		{
			continue;
		}
		const bool bBlacksmith = AbyssCombatSpectacleRules::IsBlacksmithNpcId(Npc.npcId);
		const AbyssCombatSpectacleRules::FLivingCampPulse Pulse = AbyssCombatSpectacleRules::EvaluateCampMicroLife(
			CachedZoneMapId, bBlacksmith, NowTimeSec, PrevTimeSec, static_cast<int32_t>(Npc.id));
		if (Pulse.bEmitAnvilSparks && !Npc.talking && BurstsEmitted < MaxBurstsPerFrame)
		{
			FAbyssVfxContext Context;
			Context.Origin = Context.Target = Context.Point = Actor->GetActorLocation();
			Context.OriginActor = Actor;
			Vfx->Play(FName(TEXT("npc.FX_HammerStrike")), Context);
			++BurstsEmitted;
		}
		if (Pulse.bEmitColdBreath && BurstsEmitted < MaxBurstsPerFrame)
		{
			const FVector2D Facing2D = Npc.heroNear
				? AbyssWorldBuilderPrivate::DirectionTo(Npc.pos, Snap.hero.pos)
				: AbyssWorldBuilderPrivate::ToFlat(Npc.facing).GetSafeNormal();
			const FVector2D BlowDir = Facing2D.IsNearlyZero() ? FVector2D(1.0, 0.0) : Facing2D;
			const FVector MouthPos = Actor->GetAnchorLocation(EAbyssAnchor::Head)
				+ FVector(BlowDir.X * 16.0, BlowDir.Y * 16.0, -8.0);
			FAbyssVfxContext Context;
			Context.Origin = Context.Target = Context.Point = MouthPos;
			Context.Blow = BlowDir;
			Context.bHasColor = true;
			Context.Color = AbyssWorldUtil::ColorFromRgb(Pulse.BreathColorRgb);
			Vfx->PlayRuntimeRecipe(FName(TEXT("runtime.camp.cold_breath")),
				AbyssCombatSpectacleRules::ColdBreathRecipeJson(), Context);
			++BurstsEmitted;
		}
	}
}

void UAbyssWorldBuilder::HandleCameraFlash(const abyss::EvCameraFlash& Event)
{
	if (CameraRig != nullptr)
	{
		CameraRig->Flash(AbyssWorldUtil::ColorFromRgb(Event.color), static_cast<float>(Event.durationMs), static_cast<float>(Event.alpha));
	}
}

void UAbyssWorldBuilder::HandleZone(const abyss::EvZone& Event)
{
	if (Event.phase != abyss::EvZone::Phase::TransitionBegan)
	{
		return;
	}
	// Fade out (VFXManager.zoneTransition 400 ms) and warm the next zone's character art.
	if (CameraRig != nullptr)
	{
		CameraRig->FadeTo(1.f, FLinearColor::Black, ZoneFadeSec);
	}
	UAbyssAssetLibrary* Assets = GetAssets();
	const abyss::DataStore* Data = GetData();
	const abyss::MapDef* Map = Data != nullptr ? Data->FindMap(Event.mapId) : nullptr;
	if (Assets == nullptr || Map == nullptr)
	{
		return;
	}
	const FName NextTheme = PresentationThemeOf(Event.mapId);
	TArray<FSoftObjectPath> Paths;
	auto AddAsset = [&Paths](const FAbyssArtAsset* Asset)
	{
		if (Asset == nullptr)
		{
			return;
		}
		Paths.AddUnique(Asset->GetObjectPath());
		for (const FAbyssArtClip& Clip : Asset->Clips)
		{
			if (!Clip.bStaticPose)
			{
				Paths.AddUnique(Clip.GetObjectPath());
			}
		}
	};
	// 2G (U3, AbyssMonsterLookRules::PreloadDefIds): every definition the zone can show - spawns with their mixes,
	// leaders and variants, corpse seeds, hunts, the mini-boss, and what they stand up - and the art a corpse rises as.
	for (const std::string& DefId : AbyssMonsterLookRules::PreloadDefIds(*Data, *Map))
	{
		const abyss::MonsterDef* Monster = AbyssMonsterLookRules::FindMonsterDef(*Data, DefId);
		if (Monster == nullptr)
		{
			continue;
		}
		const FAbyssArtAsset* Art = ResolveCharacterArt(abyss::EntityKind::Monster, DefId, Monster->spriteKey, NextTheme);
		AddAsset(Art);
		const std::string_view RaisedAs = Art != nullptr
			? Assets->GetManifest().GetAssetJson(Art->Name).Get("corpse").Get("raisedAs").AsString() : std::string_view();
		if (!RaisedAs.empty())
		{
			const std::string RaisedArt(RaisedAs);
			AddAsset(ResolveCharacterArt(abyss::EntityKind::Monster, RaisedArt, RaisedArt, NextTheme));
		}
	}
	for (const abyss::MapCampDef& Camp : Map->camps)
	{
		for (const std::string& NpcId : Camp.npcs)
		{
			AddAsset(ResolveCharacterArt(abyss::EntityKind::Npc, NpcId, NpcId, NextTheme));
		}
	}
	Assets->PreloadAsync(Paths);
}

void UAbyssWorldBuilder::HandleHeroDied(const abyss::EvHeroDied& Event)
{
	// combat-feel.md 11.8: camera fade to rgb(80, 10, 10) over 220 ms (the white flash comes as EvCameraFlash).
	if (CameraRig != nullptr)
	{
		CameraRig->FadeTo(0.55f, FLinearColor::FromSRGBColor(FColor(80, 10, 10)), 0.22f);
	}
}

void UAbyssWorldBuilder::HandleHeroRespawned(const abyss::EvHeroRespawned& Event)
{
	if (AAbyssCharacterActor* Hero = FindCharacter(abyss::kHeroEntityId))
	{
		Hero->OnHeroRespawned();
		Hero->SnapTo(GroundAt(Event.pos), FVector2D::ZeroVector);
	}
	if (CameraRig != nullptr)
	{
		const UAbyssAssetLibrary* Assets = GetAssets();
		const float FocusZ = Assets != nullptr ? Assets->GetManifest().GetShading().CameraFocusZCm : 50.f;
		CameraRig->SnapToFocus(GroundAt(Event.pos) + FVector(0.0, 0.0, FocusZ));
		CameraRig->FadeTo(0.f, FLinearColor::FromSRGBColor(FColor(80, 10, 10)), 0.3f);
	}
}

void UAbyssWorldBuilder::HandleLevelUp(const abyss::EvLevelUp& Event)
{
	// combat-feel.md 11.8: gold flash 200 ms alpha .5, shake 100 / 0.004 (recipe), zoom pulse to 1.5 / 1.8 over 200 ms,
	// back in 120 ms.
	if (CameraRig != nullptr)
	{
		CameraRig->Flash(AbyssWorldUtil::ColorFromRgb(0xFFD700), 200.f, 0.5f);
		CameraRig->PulseZoom(1.8f / 1.5f, 0.2f, 0.12f);
	}
}

void UAbyssWorldBuilder::HandleLootDropped(const abyss::EvLootDropped& Event)
{
	const UAbyssGameInstance* GameInstance = GetAbyssGameInstance();
	const abyss::Snapshot* Snap = GameInstance != nullptr ? GameInstance->GetSnapshot() : nullptr;
	// The snapshot may not list the drop yet: the event's quality tints the bag. The bag sits at its visual position
	// (pos + visualOffset, as PresentProps places it every frame).
	AAbyssPropActor* Bag = SpawnProp(Event.drop, abyss::EntityKind::GroundItem, Event.baseId, "loot_bag", Event.pos + Event.visualOffset,
		Snap, Event.quality);
	if (Event.cacheDrop)
	{
		// loot 6.1 / 18: a treasure-cache drop falls in from 30 px above with a bounce over fallInMs (400 ms) and has no
		// ITEM_DROPPED feedback (loot 6.5: no legendary / set flash or shake).
		if (Bag != nullptr && Event.fallInMs > 0.0)
		{
			Bag->BeginFallIn(30.f, static_cast<float>(Event.fallInMs / 1000.0));
		}
		return;
	}
	// combat-feel.md 11.8 / loot 6.5 (ITEM_DROPPED): legendary / set drops flash 220 ms alpha .35 in the quality colour and
	// shake 160 / 0.005 through VFXManager's throttle.
	if ((Event.quality == abyss::ItemQuality::Legendary || Event.quality == abyss::ItemQuality::Set) && CameraRig != nullptr)
	{
		CameraRig->Flash(AbyssWorldBuilderPrivate::QualityTint(Event.quality), 220.f, 0.35f);
		if (bCameraShakeEnabled)
		{
			CameraRig->StartShake(160.f, 0.005f, EAbyssShakeSource::Throttled);
		}
	}
}

void UAbyssWorldBuilder::HandlePotionDropped(const abyss::EvPotionDropped& Event)
{
	const UAbyssGameInstance* GameInstance = GetAbyssGameInstance();
	SpawnProp(Event.drop, abyss::EntityKind::PotionDrop, Event.kind == abyss::PotionKind::Mp ? "mp" : "hp",
		Event.kind == abyss::PotionKind::Mp ? "mp" : "hp", Event.pos, GameInstance != nullptr ? GameInstance->GetSnapshot() : nullptr);
}

void UAbyssWorldBuilder::HandleHit(const abyss::EvHit& Event)
{
	HitSlots.Add(Event.target, Event.numberSlot);
	// Immersive v0.40: weapon-archetype kinesthetics (archetype-tuned directional kick, heavy-weapon hit-stop,
	// and biome-matched ground impact shockwave dust/snow/sand/ash).
	if (Event.source != abyss::kHeroEntityId)
	{
		return;
	}
	const bool bHeavy = Event.weight == abyss::HitWeight::Heavy;
	const AbyssCombatSpectacleRules::FWeaponKinesthetics Kin = AbyssCombatSpectacleRules::EvaluateWeaponKinesthetics(
		CachedHeroWeaponArchetype, Event.crit, bHeavy, Event.killed);
	const bool bBigImpact = Event.crit || Event.killed || bHeavy;
	AAbyssCharacterActor* Hero = FindCharacter(abyss::kHeroEntityId);
	AAbyssCharacterActor* Target = FindCharacter(Event.target);
	if (Hero == nullptr || Target == nullptr)
	{
		return;
	}
	const FVector TargetPos = Target->GetActorLocation();
	const FVector HeroPos = Hero->GetActorLocation();
	const FVector2D HitDir(TargetPos.X - HeroPos.X, TargetPos.Y - HeroPos.Y);
	if (CameraRig != nullptr && bCameraShakeEnabled && (bBigImpact || Kin.CameraKickCm >= 34.f) && !HitDir.IsNearlyZero())
	{
		CameraRig->AddDirectionalKick(HitDir, Kin.CameraKickCm, Kin.CameraKickSec);
	}
	if (bBigImpact && Kin.HitStopMs > 0.f)
	{
		Hero->ApplyHitStop(Kin.HitStopMs);
		Target->ApplyHitStop(Kin.HitStopMs);
	}
	if (Kin.GroundDustRadiusCm > 0.f && (bBigImpact || Kin.CameraKickCm >= 34.f))
	{
		if (UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this))
		{
			FAbyssVfxContext Context;
			Context.Origin = HeroPos;
			Context.Target = Context.Point = TargetPos;
			Context.Blow = HitDir.IsNearlyZero() ? FVector2D(1.0, 0.0) : HitDir.GetSafeNormal();
			Context.RadiusCm = Kin.GroundDustRadiusCm;
			Context.bHasColor = true;
			Context.Color = AbyssWorldUtil::ColorFromRgb(
				AbyssCombatSpectacleRules::EvaluateBiomeShockwaveColor(CachedZoneMapId));
			Vfx->PlayRuntimeRecipe(FName(TEXT("runtime.hit.biome_shockwave")),
				AbyssCombatSpectacleRules::BiomeShockwaveRecipeJson(), Context);
		}
	}
}

void UAbyssWorldBuilder::HandleFloatingText(const abyss::EvFloatingText& Event)
{
	IAbyssWorldUi* Ui = GetWorldUi();
	if (Ui == nullptr)
	{
		return;
	}
	const bool bDamageNumber = Event.kind == abyss::FloatingTextKind::MonsterDamage || Event.kind == abyss::FloatingTextKind::HeroDamage
		|| Event.kind == abyss::FloatingTextKind::Miss;
	if (bDamageNumber && !bDamageNumbers)
	{
		return;   // U9 "damage numbers off"
	}
	FAbyssFloatingTextRequest Request;
	Request.Kind = Event.kind;
	Request.Anchor = Event.anchor;
	Request.Value = Event.value;
	Request.bCrit = Event.crit;
	Request.Element = Event.element;
	Request.Text = Event.text;
	if (const abyss::HitNumberSlot* Slot = HitSlots.Find(Event.anchor))
	{
		Request.Slot = *Slot;
	}
	const UAbyssActorRegistry* Registry = UAbyssActorRegistry::Get(this);
	const AActor* Actor = Registry != nullptr && Event.anchor != abyss::kNoEntity ? Registry->Find(Event.anchor) : nullptr;
	if (const AAbyssCharacterActor* Character = Cast<AAbyssCharacterActor>(Actor))
	{
		Request.WorldLocation = Character->GetActorLocation();
		Request.OverheadLocation = Character->GetAnchorLocation(EAbyssAnchor::Overhead);
	}
	else if (const AAbyssPropActor* Prop = Cast<AAbyssPropActor>(Actor))
	{
		Request.WorldLocation = Prop->GetActorLocation();
		Request.OverheadLocation = Prop->GetAnchorLocation(EAbyssAnchor::Overhead);
	}
	else
	{
		Request.WorldLocation = GroundAt(Event.pos);
		Request.OverheadLocation = Request.WorldLocation + FVector(0.0, 0.0, 180.0);
	}
	Ui->ShowFloatingText(Request);
}

void UAbyssWorldBuilder::HandleDodge(const abyss::EvDodgeStarted& Event)
{
	AAbyssCharacterActor* Hero = FindCharacter(abyss::kHeroEntityId);
	if (Hero != nullptr && GhostMaterial != nullptr)
	{
		Hero->SpawnAfterimages(GroundAt(Event.from), GroundAt(Event.to), GhostMaterial);
	}
}

void UAbyssWorldBuilder::HandleStoryStep(const abyss::EvStoryStep& Event)
{
	if (Event.isSlide || CameraRig == nullptr)
	{
		return;
	}
	switch (Event.step.kind)
	{
	case abyss::StoryStepKind::Focus:
	{
		const UAbyssAssetLibrary* Assets = GetAssets();
		const float FocusZ = Assets != nullptr ? Assets->GetManifest().GetShading().CameraFocusZCm : 50.f;
		if (!Event.hasFocus)
		{
			// 2G stage H: the core resolved no target - an NPC it hid while this beat names it (Marl in cs_rf_finale) - and
			// moved on; the kept actor is still drawn, so the camera pans to it over the step's own length.
			const AAbyssCharacterActor* Held = FindHeldNpc(AbyssWorldStateRules::FocusNpc(Event.step));
			if (Held == nullptr)
			{
				return;
			}
			const abyss::DataStore* Data = GetData();
			const double PanMs = Event.timedMs > 0.0 ? Event.timedMs
				: (Event.step.hasMs ? Event.step.ms : (Data != nullptr ? Data->Story().timing.focusDefaultMs : 900.0));
			StoryFocusEntity = abyss::kNoEntity;
			CameraRig->BeginStoryFocus(Held->GetActorLocation() + FVector(0.0, 0.0, FocusZ), static_cast<float>(PanMs / 1000.0));
			bStoryFocusActive = true;
			break;
		}
		FVector Target = GroundAt(Event.focusPos) + FVector(0.0, 0.0, FocusZ);
		StoryFocusEntity = Event.focusEntity;
		if (Event.focusEntity != abyss::kNoEntity)
		{
			if (const UAbyssActorRegistry* Registry = UAbyssActorRegistry::Get(this))
			{
				if (const AActor* Actor = Registry->Find(Event.focusEntity))
				{
					Target = Actor->GetActorLocation() + FVector(0.0, 0.0, FocusZ);
				}
			}
		}
		// quests-story-ch1.md 8.5: pan over the step's ms with Sine in-out, hold until the next focus / the beat end.
		CameraRig->BeginStoryFocus(Target, static_cast<float>(Event.timedMs / 1000.0));
		bStoryFocusActive = true;
		break;
	}
	case abyss::StoryStepKind::Shake:
		if (bCameraShakeEnabled)
		{
			CameraRig->StartShake(static_cast<float>(Event.timedMs),
				static_cast<float>(Event.step.hasIntensity ? Event.step.intensity : 0.01), EAbyssShakeSource::Direct);
		}
		break;
	case abyss::StoryStepKind::Flash:
		CameraRig->Flash(AbyssWorldUtil::ColorFromRgb(Event.step.hasColor ? Event.step.color : 0xFFFFFF),
			static_cast<float>(Event.timedMs), 1.f);
		break;
	default:
		break;
	}
}

void UAbyssWorldBuilder::HandleStoryBeat(const abyss::EvStoryBeat& Event)
{
	// 2G stage H: a beat a quest event queued has begun / ended (its held NPCs go with its end).
	if (StoryNpcHolds.IsValid())
	{
		if (Event.phase == abyss::EvStoryBeat::Phase::Began)
		{
			StoryNpcHolds->Rules.BeatBegan(Event.beatId);
		}
		else if (StoryNpcHolds->Rules.BeatEnded(Event.beatId))
		{
			ReleaseHeldNpcs(/*bAll*/ false);
		}
	}
	if (Event.phase == abyss::EvStoryBeat::Phase::Ended && CameraRig != nullptr)
	{
		CameraRig->EndStoryFocus();
		bStoryFocusActive = false;
		StoryFocusEntity = abyss::kNoEntity;
	}
}

void UAbyssWorldBuilder::HandleQuestUpdate(const abyss::EvQuestUpdate& Event)
{
	const abyss::DataStore* Data = GetData();
	if (Data == nullptr || !StoryNpcHolds.IsValid())
	{
		return;
	}
	if (Event.kind == abyss::EvQuestUpdate::Kind::TurnedIn)
	{
		StoryNpcHolds->Rules.Expect(Data->Story(), abyss::StoryTriggerOn::QuestTurnedIn, Event.questId, TimeSec);
		// Immersive v0.40: turning in a main quest in Knellwatch resonates the keep's bell frame.
		if (const abyss::QuestDef* Quest = Data->FindQuest(Event.questId))
		{
			if (Quest->category == abyss::QuestCategory::Main && CachedZoneMapId == "emerald_plains")
			{
				HandleCuePlayed(FName(TEXT("bell_toll")));
			}
		}
	}
	else if (Event.kind == abyss::EvQuestUpdate::Kind::Accepted)
	{
		StoryNpcHolds->Rules.Expect(Data->Story(), abyss::StoryTriggerOn::QuestAccepted, Event.questId, TimeSec);
	}
}

bool UAbyssWorldBuilder::HoldNpcForStory(abyss::EntityId Id)
{
	if (!StoryNpcHolds.IsValid() || StoryNpcHolds->Rules.Empty())
	{
		return false;
	}
	const TObjectPtr<AAbyssCharacterActor>* Found = Characters.Find(Id);
	AAbyssCharacterActor* Actor = Found != nullptr ? Found->Get() : nullptr;
	if (Actor == nullptr || !Actor->HasArt() || !StoryNpcHolds->Rules.Wants(AbyssText::ToStd(Actor->GetDefId())))
	{
		return false;
	}
	// Out of the live world (no registry entry: not picked or routed; not presented; no nameplate), drawn where it stood.
	if (UAbyssActorRegistry* Registry = UAbyssActorRegistry::Get(this))
	{
		Registry->Unregister(Id);
	}
	RemoveWidget(Id);
	Tracks.Remove(Id);
	RimmedCharacters.Remove(Id);
	Actor->SetSelectionRim(EAbyssSelectionRim::None);
	Characters.Remove(Id);
	HeldNpcs.Add(Id, Actor);
	UE_LOG(LogAbyss, Log, TEXT("Story: NPC %s stays drawn for the beat that names it"), *Actor->GetDefId());
	return true;
}

void UAbyssWorldBuilder::ReleaseHeldNpcs(bool bAll)
{
	if (bAll && StoryNpcHolds.IsValid())
	{
		StoryNpcHolds->Rules.Clear();
	}
	for (auto It = HeldNpcs.CreateIterator(); It; ++It)
	{
		AAbyssCharacterActor* Actor = It.Value().Get();
		const bool bWanted = !bAll && Actor != nullptr && StoryNpcHolds.IsValid()
			&& StoryNpcHolds->Rules.Wants(AbyssText::ToStd(Actor->GetDefId()));
		if (bWanted)
		{
			continue;
		}
		if (Actor != nullptr)
		{
			Actor->Destroy();
		}
		It.RemoveCurrent();
	}
}

AAbyssCharacterActor* UAbyssWorldBuilder::FindHeldNpc(std::string_view NpcId) const
{
	if (NpcId.empty())
	{
		return nullptr;
	}
	for (const TPair<uint32, TObjectPtr<AAbyssCharacterActor>>& Pair : HeldNpcs)
	{
		AAbyssCharacterActor* Actor = Pair.Value.Get();
		if (Actor != nullptr && AbyssText::ToStd(Actor->GetDefId()) == NpcId)
		{
			return Actor;
		}
	}
	return nullptr;
}

void UAbyssWorldBuilder::HandleStoryDecorFocus(const abyss::EvStoryDecorFocus& Event)
{
	FocusedStoryDecor = Event.decorId.empty() ? NAME_None : FName(*AbyssText::ToFString(Event.decorId));
	if (ZoneActor != nullptr)
	{
		ZoneActor->SetStoryFocus(FocusedStoryDecor);
	}
}

void UAbyssWorldBuilder::HandleEquipment(const abyss::EvEquipmentChanged& Event)
{
	if (Event.slot != abyss::EquipSlot::Weapon && Event.slot != abyss::EquipSlot::Offhand)
	{
		return;
	}
	if (const UAbyssGameInstance* GameInstance = GetAbyssGameInstance())
	{
		if (const abyss::Snapshot* Snap = GameInstance->GetSnapshot())
		{
			ApplyHeroEquipment(*Snap);
		}
	}
}

void UAbyssWorldBuilder::HandleParry(const abyss::EvParry& Event)
{
	const FVector Pos = GroundAt(Event.pos) + FVector(0.0, 0.0, 95.0);
	if (UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this))
	{
		Vfx->SpawnNiagaraBurst(FName(TEXT("NS_ParryClash")), Pos, FRotator::ZeroRotator,
			FLinearColor(1.0f, 0.85f, 0.35f, 1.f), Event.reflected ? 1.25f : 1.0f);
		Vfx->SpawnDynamicSpellLight(Pos, FLinearColor(1.0f, 0.84f, 0.35f, 1.f), 85.f, 480.f, 0.02f, 0.06f, 0.28f, true);
	}
	if (CameraRig != nullptr)
	{
		CameraRig->Flash(FLinearColor(1.0f, 0.90f, 0.55f, 1.f), 110.f, 0.16f);
		FVector2D Dir(1.0, 0.0);
		if (const AAbyssCharacterActor* Hero = FindCharacter(abyss::kHeroEntityId))
		{
			if (const AAbyssCharacterActor* Attacker = FindCharacter(Event.attacker))
			{
				const FVector Delta = Attacker->GetActorLocation() - Hero->GetActorLocation();
				Dir = FVector2D(Delta.X, Delta.Y).GetSafeNormal();
			}
		}
		CameraRig->AddDirectionalKick(Dir, 28.f, 0.14f);
	}
}

void UAbyssWorldBuilder::HandlePerfectDodge(const abyss::EvPerfectDodge& Event)
{
	const FVector Pos = GroundAt(Event.pos) + FVector(0.0, 0.0, 85.0);
	if (UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this))
	{
		Vfx->SpawnNiagaraBurst(FName(TEXT("NS_Awakening_Burst")), Pos, FRotator::ZeroRotator,
			FLinearColor(0.95f, 0.82f, 0.45f, 1.f), 0.55f);
		Vfx->SpawnDynamicSpellLight(Pos, FLinearColor(0.95f, 0.84f, 0.45f, 1.f), 60.f, 420.f, 0.02f, 0.08f, 0.24f, false);
	}
	if (CameraRig != nullptr)
	{
		CameraRig->Flash(FLinearColor(0.95f, 0.88f, 0.65f, 1.f), 90.f, 0.12f);
	}
}

void UAbyssWorldBuilder::HandlePoiseBroken(const abyss::EvPoiseBroken& Event)
{
	const FVector Pos = GroundAt(Event.pos) + FVector(0.0, 0.0, 95.0);
	if (UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this))
	{
		// M2: Distinct golden guard-shatter shockwave burst for Poise Break!
		Vfx->SpawnNiagaraBurst(FName(TEXT("NS_ShatterIce")), Pos, FRotator::ZeroRotator,
			FLinearColor(1.0f, 0.78f, 0.22f, 1.f), 1.35f);
		Vfx->SpawnDynamicSpellLight(Pos, FLinearColor(1.0f, 0.76f, 0.20f, 1.f), 105.f, 540.f, 0.02f, 0.12f, 0.36f, true);
	}
	if (CameraRig != nullptr)
	{
		CameraRig->StartShake(155.f, 0.009f, EAbyssShakeSource::Throttled);
	}
}

void UAbyssWorldBuilder::HandleExecution(const abyss::EvExecution& Event)
{
	const FVector Pos = GroundAt(Event.pos) + FVector(0.0, 0.0, 90.0);
	if (UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this))
	{
		// M2: Distinct visceral crimson execution rupture + finisher flash!
		Vfx->SpawnNiagaraBurst(FName(TEXT("NS_DetonateFire")), Pos, FRotator::ZeroRotator,
			FLinearColor(1.0f, 0.18f, 0.12f, 1.f), 1.45f);
		Vfx->SpawnNiagaraBurst(FName(TEXT("NS_Awakening_Burst")), Pos, FRotator::ZeroRotator,
			FLinearColor(1.0f, 0.65f, 0.22f, 1.f), 0.75f);
		Vfx->SpawnDynamicSpellLight(Pos, FLinearColor(1.0f, 0.25f, 0.12f, 1.f), 140.f, 640.f, 0.02f, 0.14f, 0.45f, true);
	}
	if (CameraRig != nullptr)
	{
		CameraRig->TriggerExecutionDolly();
		FVector2D Dir(1.0, 0.0);
		if (const AAbyssCharacterActor* Hero = FindCharacter(abyss::kHeroEntityId))
		{
			const FVector Delta = Pos - Hero->GetActorLocation();
			Dir = FVector2D(Delta.X, Delta.Y).GetSafeNormal();
		}
		CameraRig->AddDirectionalKick(Dir, 42.f, 0.18f);
		CameraRig->StartShake(190.f, 0.012f, EAbyssShakeSource::Throttled);
		CameraRig->Flash(FLinearColor(1.0f, 0.55f, 0.25f, 1.f), 130.f, 0.20f);
	}
}

void UAbyssWorldBuilder::HandleWeaponSetSwapped(const abyss::EvWeaponSetSwapped& Event)
{
	if (const UAbyssGameInstance* GameInstance = GetAbyssGameInstance())
	{
		if (const abyss::Snapshot* Snap = GameInstance->GetSnapshot())
		{
			ApplyHeroEquipment(*Snap);
			if (UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this))
			{
				const FVector Pos = GroundAt(Snap->hero.pos) + FVector(0.0, 0.0, 95.0);
				Vfx->SpawnDynamicSpellLight(Pos, FLinearColor(0.95f, 0.85f, 0.55f, 1.f), 35.f, 280.f, 0.01f, 0.04f, 0.18f, false);
			}
		}
	}
}

void UAbyssWorldBuilder::HandleSpiritUltimate(const abyss::EvSpiritUltimate& Event)
{
	const FVector Pos = GroundAt(Event.pos) + FVector(0.0, 0.0, 90.0);
	FLinearColor Color(1.0f, 0.48f, 0.14f, 1.f);
	if (Event.cls == abyss::ClassId::Mage)
	{
		Color = FLinearColor(0.45f, 0.72f, 1.0f, 1.f);
	}
	else if (Event.cls == abyss::ClassId::Rogue)
	{
		Color = FLinearColor(0.75f, 0.35f, 1.0f, 1.f);
	}
	if (UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this))
	{
		Vfx->SpawnNiagaraBurst(FName(TEXT("NS_Awakening_Burst")), Pos, FRotator::ZeroRotator, Color, 1.45f);
		Vfx->SpawnDynamicSpellLight(Pos, Color, 140.f, 750.f, 0.03f, 0.18f, 0.55f, true);
	}
	if (CameraRig != nullptr)
	{
		CameraRig->PulseZoom(0.92f, 0.08f, 0.36f);
		CameraRig->StartShake(220.f, 0.014f, EAbyssShakeSource::Throttled);
		CameraRig->Flash(Color, 180.f, 0.24f);
	}
}

void UAbyssWorldBuilder::HandleElementalReaction(const abyss::EvElementalReaction& Event)
{
	const FVector Pos = GroundAt(Event.pos) + FVector(0.0, 0.0, 60.0);
	FName SystemName(TEXT("NS_DetonateFire"));
	FLinearColor Color(1.0f, 0.42f, 0.12f, 1.f);
	switch (Event.kind)
	{
	case abyss::ElementalReactionKind::Shatter:
		SystemName = FName(TEXT("NS_ShatterIce"));
		Color = FLinearColor(0.45f, 0.85f, 1.0f, 1.f);
		break;
	case abyss::ElementalReactionKind::Detonate:
		SystemName = FName(TEXT("NS_DetonateFire"));
		Color = FLinearColor(1.0f, 0.42f, 0.10f, 1.f);
		break;
	case abyss::ElementalReactionKind::Overload:
		SystemName = FName(TEXT("NS_OverloadArc"));
		Color = FLinearColor(0.72f, 0.45f, 1.0f, 1.f);
		break;
	}
	if (UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this))
	{
		const float Scale = FMath::Clamp(static_cast<float>(Event.radius / 2.2), 0.8f, 1.8f);
		Vfx->SpawnNiagaraBurst(SystemName, Pos, FRotator::ZeroRotator, Color, Scale);
		Vfx->SpawnDynamicSpellLight(Pos, Color, 110.f, FMath::Max(450.f, static_cast<float>(Event.radius * AbyssUnits::TileUU * 1.4)),
			0.02f, 0.10f, 0.42f, true);
	}
	if (CameraRig != nullptr)
	{
		CameraRig->StartShake(150.f, 0.009f, EAbyssShakeSource::Throttled);
	}
}

void UAbyssWorldBuilder::HandlePropDestroyed(const abyss::EvPropDestroyed& Event)
{
	// Remove the intact prop immediately and burst fractured physics debris chunks!
	RemoveEntity(Event.prop, /*bImmediate*/ true, abyss::DespawnReason::Died);
	const FVector Pos = GroundAt(Event.pos) + FVector(0.0, 0.0, 40.0);
	const FVector HitDir(static_cast<float>(Event.impulseDir.x), static_cast<float>(Event.impulseDir.y), 0.35f);
	FName PropStem(TEXT("crate"));
	switch (Event.kind)
	{
	case abyss::DestructiblePropKind::Barrel: PropStem = FName(TEXT("barrel")); break;
	case abyss::DestructiblePropKind::TarBarrel: PropStem = FName(TEXT("tar_cask")); break;
	case abyss::DestructiblePropKind::Crate: PropStem = FName(TEXT("crate")); break;
	case abyss::DestructiblePropKind::Urn: PropStem = FName(TEXT("ash_urn")); break;
	case abyss::DestructiblePropKind::BoneCairn: PropStem = FName(TEXT("bone_cairn")); break;
	case abyss::DestructiblePropKind::Barricade: PropStem = FName(TEXT("barricade")); break;
	}
	if (UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this))
	{
		Vfx->SpawnFracturedDebris(PropStem, Pos, HitDir, Event.exploded ? 10 : 7);
		if (Event.exploded)
		{
			Vfx->SpawnNiagaraBurst(FName(TEXT("NS_DetonateFire")), Pos, FRotator::ZeroRotator,
				FLinearColor(1.0f, 0.38f, 0.10f, 1.f), 1.35f);
			Vfx->SpawnDynamicSpellLight(Pos, FLinearColor(1.0f, 0.42f, 0.12f, 1.f), 125.f, 650.f, 0.02f, 0.12f, 0.45f, true);
		}
	}
	if (Event.exploded && CameraRig != nullptr)
	{
		CameraRig->StartShake(170.f, 0.011f, EAbyssShakeSource::Throttled);
	}
}

void UAbyssWorldBuilder::HandleWallSlam(const abyss::EvWallSlam& Event)
{
	const FVector Pos = GroundAt(Event.pos) + FVector(0.0, 0.0, 75.0);
	if (UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this))
	{
		// M2: Distinct heavy impact dust/amber shockwave for Wall Slam!
		Vfx->SpawnNiagaraBurst(FName(TEXT("NS_DetonateFire")), Pos, FRotator::ZeroRotator,
			FLinearColor(0.95f, 0.68f, 0.38f, 1.f), 0.75f);
		Vfx->SpawnDynamicSpellLight(Pos, FLinearColor(0.95f, 0.65f, 0.32f, 1.f), 75.f, 400.f, 0.02f, 0.06f, 0.24f, false);
	}
	if (CameraRig != nullptr)
	{
		CameraRig->StartShake(130.f, 0.008f, EAbyssShakeSource::Throttled);
	}
}

void UAbyssWorldBuilder::HandleUniqueProc(const abyss::EvUniqueProc& Event)
{
	IAbyssWorldUi* Ui = GetWorldUi();
	if (Ui == nullptr || Event.procId.empty())
	{
		return;
	}
	FAbyssFloatingTextRequest Request;
	Request.Kind = abyss::FloatingTextKind::Custom;
	Request.Anchor = Event.hero;
	Request.WorldLocation = GroundAt(Event.origin);
	Request.OverheadLocation = Request.WorldLocation + FVector(0.0, 0.0, 215.0);
	Request.bCrit = true;
	Request.Element = abyss::DamageType::Fire;
	Request.Text = abyss::LocText{ "ui.unique.proc." + Event.procId };
	Ui->ShowFloatingText(Request);
}

void UAbyssWorldBuilder::HandleLabyrinthBoonOffered(const abyss::EvLabyrinthBoonOffered& Event)
{
	const UAbyssGameInstance* GI = GetAbyssGameInstance();
	const abyss::Snapshot* Snap = GI ? GI->GetSnapshot() : nullptr;
	if (ZoneActor != nullptr && Snap != nullptr)
	{
		const abyss::Vec2 PedestalTile{
			Snap->zone.cols > 0 ? static_cast<double>(Snap->zone.cols) * 0.5 : Snap->hero.pos.x + 2.0,
			Snap->zone.rows > 0 ? static_cast<double>(Snap->zone.rows) * 0.5 : Snap->hero.pos.y
		};
		ZoneActor->SpawnOrUpdateLabyrinthProp(FName(TEXT("boon_pedestal")), GroundAt(PedestalTile), 0.f);
		bLabyrinthBoonPedestalPlaced = true;
	}
	if (CameraRig != nullptr)
	{
		const FLinearColor FlashCol = Event.cursed ? FLinearColor(0.68f, 0.20f, 0.85f) : FLinearColor(1.0f, 0.72f, 0.26f);
		CameraRig->Flash(FlashCol, 240.f, 0.16f);
	}
}

void UAbyssWorldBuilder::HandleLabyrinthBoonPicked(const abyss::EvLabyrinthBoonPicked& Event)
{
	if (CameraRig != nullptr)
	{
		FLinearColor FlashCol(1.0f, 0.54f, 0.14f);
		if (Event.patron == abyss::LabyrinthPatron::Frost)
		{
			FlashCol = FLinearColor(0.28f, 0.78f, 1.0f);
		}
		else if (Event.patron == abyss::LabyrinthPatron::Breach)
		{
			FlashCol = FLinearColor(0.66f, 0.24f, 0.98f);
		}
		CameraRig->Flash(FlashCol, 280.f, 0.20f);
	}
}

void UAbyssWorldBuilder::HandleLabyrinthFloorCleared(const abyss::EvLabyrinthFloorCleared& Event)
{
	const UAbyssGameInstance* GI = GetAbyssGameInstance();
	const abyss::Snapshot* Snap = GI ? GI->GetSnapshot() : nullptr;
	if (ZoneActor != nullptr && Snap != nullptr && !bLabyrinthBoonPedestalPlaced)
	{
		const abyss::Vec2 CenterTile{
			Snap->zone.cols > 0 ? static_cast<double>(Snap->zone.cols) * 0.5 : Snap->hero.pos.x + 2.0,
			Snap->zone.rows > 0 ? static_cast<double>(Snap->zone.rows) * 0.5 : Snap->hero.pos.y
		};
		ZoneActor->SpawnOrUpdateLabyrinthProp(FName(TEXT("boon_pedestal")), GroundAt(CenterTile), 0.f);
		bLabyrinthBoonPedestalPlaced = true;
	}
	if (CameraRig != nullptr)
	{
		CameraRig->Flash(FLinearColor(1.0f, 0.78f, 0.28f), 320.f, 0.22f);
	}
}

void UAbyssWorldBuilder::HandleLabyrinthRunEnded(const abyss::EvLabyrinthRunEnded& Event)
{
	bLabyrinthBoonPedestalPlaced = false;
	if (CameraRig != nullptr && Event.extracted)
	{
		CameraRig->Flash(FLinearColor(0.95f, 0.72f, 0.28f), 360.f, 0.25f);
	}
}

void UAbyssWorldBuilder::HandleEmberTowerUpdated(const abyss::EvEmberTowerUpdated& Event)
{
	const UAbyssGameInstance* GI = GetAbyssGameInstance();
	const abyss::Snapshot* Snap = GI ? GI->GetSnapshot() : nullptr;
	if (Snap != nullptr)
	{
		SyncWave2Presentation(*Snap, /*bForce*/ true);
	}
	if (CameraRig != nullptr && (Event.action == "upgrade" || Event.action == "buyBlessing"))
	{
		CameraRig->Flash(FLinearColor(1.0f, 0.68f, 0.22f), 260.f, 0.18f);
	}
}

void UAbyssWorldBuilder::SyncWave2Presentation(const abyss::Snapshot& Snap, bool bForce)
{
	// 1. Sync Ember Tower wing visuals + Rift Gate whenever inside Ember Tower (or when wing levels changed).
	if (!Snap.homesteadView.wings.empty())
	{
		TArray<TPair<FName, int32>> NewStages;
		NewStages.Reserve(static_cast<int32>(Snap.homesteadView.wings.size()));
		for (const abyss::HomesteadWingView& Wing : Snap.homesteadView.wings)
		{
			const int32 Stage = Wing.unlocked
				? static_cast<int32>(AbyssLabyrinthPresentationRules::WingStageFromLevel(Wing.level))
				: 0;
			NewStages.Emplace(FName(*AbyssText::ToFString(Wing.id)), Stage);
		}
		bool bWingsChanged = bForce || (NewStages.Num() != CachedEmberTowerWingStages.Num());
		if (!bWingsChanged)
		{
			for (int32 I = 0; I < NewStages.Num(); ++I)
			{
				if (NewStages[I].Key != CachedEmberTowerWingStages[I].Key || NewStages[I].Value != CachedEmberTowerWingStages[I].Value)
				{
					bWingsChanged = true;
					break;
				}
			}
		}
		if (bWingsChanged)
		{
			CachedEmberTowerWingStages = NewStages;
			if (ZoneActor != nullptr && (Snap.homesteadView.inTower || AbyssThemeRules::IsEmberTowerZone(Snap.zone.mapId)))
			{
				ZoneActor->SyncEmberTowerWingVisuals(CachedEmberTowerWingStages);
			}
		}
	}

	// 2. Sync Labyrinth mood, Cursed modifier, Floor number, and 4-stem music context.
	const bool bInLabyrinth = Snap.labyrinth.active || AbyssThemeRules::IsLabyrinthZone(Snap.zone.mapId);
	const bool bCursed = bInLabyrinth && Snap.labyrinth.cursed;
	const bool bWarden = bInLabyrinth && (Snap.labyrinth.wardenFloor || (Snap.labyrinth.floor > 0 && (Snap.labyrinth.floor % 3) == 0));
	const FName ModName = (bCursed && !Snap.labyrinth.curseId.empty())
		? FName(*AbyssText::ToFString(Snap.labyrinth.curseId))
		: NAME_None;
	const int32 FloorNum = FMath::Max(1, Snap.labyrinth.floor);

	if (bForce
		|| bInLabyrinth != bLabyrinthVisualActive
		|| bCursed != bLabyrinthVisualCursed
		|| bWarden != bLabyrinthVisualWarden
		|| ModName != LabyrinthVisualModifier
		|| FloorNum != LabyrinthVisualFloor)
	{
		bLabyrinthVisualActive = bInLabyrinth;
		bLabyrinthVisualCursed = bCursed;
		bLabyrinthVisualWarden = bWarden;
		LabyrinthVisualModifier = ModName;
		LabyrinthVisualFloor = FloorNum;
		if (ZoneActor != nullptr)
		{
			ZoneActor->SetLabyrinthVisualState(bLabyrinthVisualActive, bLabyrinthVisualCursed, LabyrinthVisualModifier, LabyrinthVisualFloor);
		}
		if (UAbyssAudioSystem* Audio = UAbyssAudioSystem::Get(this))
		{
			Audio->SetLabyrinthMusicContext(bLabyrinthVisualActive, bLabyrinthVisualCursed, bLabyrinthVisualWarden);
		}
	}

	// 3. Ensure Boon Pedestal prop is present on cleared / boon-draft Labyrinth floors.
	if (bInLabyrinth && (Snap.labyrinth.floorCleared || Snap.labyrinth.boonDraftOpen) && !bLabyrinthBoonPedestalPlaced && ZoneActor != nullptr)
	{
		const abyss::Vec2 CenterTile{
			Snap.zone.cols > 0 ? static_cast<double>(Snap.zone.cols) * 0.5 : Snap.hero.pos.x + 2.0,
			Snap.zone.rows > 0 ? static_cast<double>(Snap.zone.rows) * 0.5 : Snap.hero.pos.y
		};
		ZoneActor->SpawnOrUpdateLabyrinthProp(FName(TEXT("boon_pedestal")), GroundAt(CenterTile), 0.f);
		bLabyrinthBoonPedestalPlaced = true;
	}
}

void UAbyssWorldBuilder::HandleBreachOpened(const abyss::EvBreachOpened& Event)
{
	const FVector WorldPos = GroundAt(Event.pos);
	const float RadiusCm = static_cast<float>(FMath::Max(1.0, Event.radius) * AbyssUnits::TileUU);
	SetBreachStormState(true, WorldPos, RadiusCm, 1);
	SpawnOrUpdateBreachFissureProp(Event.fissureId, WorldPos, true);
	SyncedBreachFissures.Add(Event.fissureId, true);
	bBreachVisualActive = true;
	BreachVisualFissureId = Event.fissureId;
	BreachVisualInstability = 1;
	BreachVisualWave = 1;
	if (UAbyssAudioSystem* Audio = UAbyssAudioSystem::Get(this))
	{
		Audio->SetBreachMusicOverlay(true, 1);
	}
	if (CameraRig != nullptr)
	{
		CameraRig->Flash(FLinearColor(0.76f, 0.16f, 0.52f), 320.f, 0.24f);
	}
	if (IAbyssWorldUi* Ui = GetWorldUi())
	{
		FAbyssFloatingTextRequest Request;
		Request.Kind = abyss::FloatingTextKind::Custom;
		Request.WorldLocation = WorldPos;
		Request.OverheadLocation = WorldPos + FVector(0.0, 0.0, 235.0);
		Request.bCrit = true;
		Request.Element = abyss::DamageType::Poison;
		Request.Text = abyss::LocText{ "breach.banner.opened" };
		Ui->ShowFloatingText(Request);
	}
}

void UAbyssWorldBuilder::HandleBreachWaveStarted(const abyss::EvBreachWaveStarted& Event)
{
	const FVector WorldPos = GroundAt(Event.pos);
	BreachVisualWave = Event.wave;
	if (UAbyssAudioSystem* Audio = UAbyssAudioSystem::Get(this))
	{
		Audio->SetBreachMusicOverlay(true, Event.wave);
	}
	if (CameraRig != nullptr && Event.championWave)
	{
		CameraRig->Flash(FLinearColor(0.95f, 0.22f, 0.42f), 340.f, 0.24f);
	}
	if (IAbyssWorldUi* Ui = GetWorldUi())
	{
		FAbyssFloatingTextRequest Request;
		Request.Kind = abyss::FloatingTextKind::Custom;
		Request.WorldLocation = WorldPos;
		Request.OverheadLocation = WorldPos + FVector(0.0, 0.0, 240.0);
		Request.bCrit = Event.championWave;
		Request.Element = Event.championWave ? abyss::DamageType::Fire : abyss::DamageType::Lightning;
		if (Event.championWave)
		{
			Request.Text = abyss::LocText{ "breach.banner.champion" };
		}
		else
		{
			Request.Text = abyss::LocText{
				"breach.hud.wave",
				{
					abyss::I18nArg{ "wave", std::to_string(Event.wave), false },
					abyss::I18nArg{ "max", std::to_string(Event.maxWaves), false },
				}
			};
		}
		Ui->ShowFloatingText(Request);
	}
}

void UAbyssWorldBuilder::HandleBreachSealed(const abyss::EvBreachSealed& Event)
{
	const FVector WorldPos = GroundAt(Event.pos);
	SetBreachStormState(false, WorldPos, 0.f, 1);
	SpawnOrUpdateBreachFissureProp(Event.fissureId, WorldPos, false);
	SyncedBreachFissures.Add(Event.fissureId, false);
	bBreachVisualActive = false;
	BreachVisualFissureId = 0;
	BreachVisualInstability = 0;
	BreachVisualWave = 0;
	if (UAbyssAudioSystem* Audio = UAbyssAudioSystem::Get(this))
	{
		Audio->SetBreachMusicOverlay(false, 0);
	}
	if (CameraRig != nullptr)
	{
		CameraRig->Flash(FLinearColor(1.0f, 0.78f, 0.28f), 380.f, 0.26f);
	}
	if (IAbyssWorldUi* Ui = GetWorldUi())
	{
		FAbyssFloatingTextRequest Request;
		Request.Kind = abyss::FloatingTextKind::Custom;
		Request.WorldLocation = WorldPos;
		Request.OverheadLocation = WorldPos + FVector(0.0, 0.0, 245.0);
		Request.bCrit = true;
		Request.Element = abyss::DamageType::Fire;
		Request.Text = abyss::LocText{ "breach.banner.sealed" };
		Ui->ShowFloatingText(Request);
	}
}

void UAbyssWorldBuilder::HandleBreachCollapsed(const abyss::EvBreachCollapsed& Event)
{
	const FVector WorldPos = GroundAt(Event.pos);
	SetBreachStormState(false, WorldPos, 0.f, 1);
	SpawnOrUpdateBreachFissureProp(Event.fissureId, WorldPos, false);
	SyncedBreachFissures.Add(Event.fissureId, false);
	bBreachVisualActive = false;
	BreachVisualFissureId = 0;
	BreachVisualInstability = 0;
	BreachVisualWave = 0;
	if (UAbyssAudioSystem* Audio = UAbyssAudioSystem::Get(this))
	{
		Audio->SetBreachMusicOverlay(false, 0);
	}
	if (CameraRig != nullptr)
	{
		CameraRig->Flash(FLinearColor(0.55f, 0.10f, 0.20f), 280.f, 0.18f);
	}
	if (IAbyssWorldUi* Ui = GetWorldUi())
	{
		FAbyssFloatingTextRequest Request;
		Request.Kind = abyss::FloatingTextKind::Custom;
		Request.WorldLocation = WorldPos;
		Request.OverheadLocation = WorldPos + FVector(0.0, 0.0, 230.0);
		Request.bCrit = false;
		Request.Element = abyss::DamageType::Physical;
		Request.Text = abyss::LocText{ "breach.banner.collapsed" };
		Ui->ShowFloatingText(Request);
	}
}

void UAbyssWorldBuilder::HandleArmorTierChanged(const abyss::EvArmorTierChanged& Event)
{
	SetHeroArmorVisualTier(Event.newTier);
	AppliedHeroArmorTier = Event.newTier;
	if (CameraRig != nullptr && Event.newTier >= 2)
	{
		const FLinearColor FlashCol = Event.newTier >= 3
			? FLinearColor(1.0f, 0.80f, 0.28f)
			: FLinearColor(1.0f, 0.56f, 0.16f);
		CameraRig->Flash(FlashCol, 280.f, 0.20f);
	}
	if (IAbyssWorldUi* Ui = GetWorldUi())
	{
		const AAbyssCharacterActor* Hero = FindCharacter(abyss::kHeroEntityId);
		const FVector HeroPos = Hero != nullptr ? Hero->GetActorLocation() : FVector::ZeroVector;
		FAbyssFloatingTextRequest Request;
		Request.Kind = abyss::FloatingTextKind::Custom;
		Request.Anchor = Event.hero;
		Request.WorldLocation = HeroPos;
		Request.OverheadLocation = HeroPos + FVector(0.0, 0.0, 220.0);
		Request.bCrit = Event.newTier >= 2;
		Request.Element = abyss::DamageType::Fire;
		const char* TierKey = Event.newTier >= 3
			? "armorTier.tier3.name"
			: (Event.newTier == 2 ? "armorTier.tier2.name" : "armorTier.tier1.name");
		Request.Text = abyss::LocText{ TierKey };
		Ui->ShowFloatingText(Request);
	}
}

void UAbyssWorldBuilder::SyncWave3Presentation(const abyss::Snapshot& Snap, bool bForce)
{
	// 1. Sync Hero Visual Armor Tier (handles zone entry, save load, equip changes & cosmetic overrides).
	const int32 DesiredTier = FMath::Clamp(Snap.hero.armorVisualTier, 1, 3);
	if (AAbyssCharacterActor* Hero = FindCharacter(abyss::kHeroEntityId))
	{
		if (bForce || DesiredTier != AppliedHeroArmorTier || Hero->GetArmorVisualTier() != DesiredTier)
		{
			Hero->SetArmorVisualTier(DesiredTier);
			AppliedHeroArmorTier = DesiredTier;
		}
	}

	// 2. Sync Breach Fissure world props (`SM_Prop_BreachFissureRift`) for every fissure marker in the zone.
	if (ZoneActor != nullptr)
	{
		for (const abyss::WorldMarkerView& Marker : Snap.markers)
		{
			if (Marker.kind != abyss::MarkerKind::BreachFissure)
			{
				continue;
			}
			int32 FissureId = FCString::Atoi(*AbyssText::ToFString(Marker.key));
			if (FissureId <= 0)
			{
				FissureId = static_cast<int32>(Marker.id & 0xFFFFu);
			}
			const bool bFissureActive = Snap.breach.active && Snap.breach.fissureId == FissureId;
			const bool* CachedActive = SyncedBreachFissures.Find(FissureId);
			if (bForce || CachedActive == nullptr || *CachedActive != bFissureActive)
			{
				ZoneActor->SpawnOrUpdateBreachFissureProp(FissureId, GroundAt(Marker.pos), bFissureActive);
				SyncedBreachFissures.Add(FissureId, bFissureActive);
			}
		}
	}

	// 3. Sync Breach storm volumetric haze + idempotent 4-stem Breach music overlay.
	const bool bBreachActive = Snap.breach.active;
	const int32 Instability = bBreachActive ? FMath::Clamp(Snap.breach.instabilityTier, 1, 3) : 0;
	const int32 Wave = bBreachActive ? FMath::Max(1, Snap.breach.wave) : 0;
	const int32 FissureId = bBreachActive ? Snap.breach.fissureId : 0;

	if (bForce
		|| bBreachActive != bBreachVisualActive
		|| Instability != BreachVisualInstability
		|| Wave != BreachVisualWave
		|| FissureId != BreachVisualFissureId)
	{
		bBreachVisualActive = bBreachActive;
		BreachVisualFissureId = FissureId;
		BreachVisualInstability = Instability;
		BreachVisualWave = Wave;
		if (ZoneActor != nullptr)
		{
			const float RadiusCm = bBreachActive
				? static_cast<float>(FMath::Max(1.0, Snap.breach.radius) * AbyssUnits::TileUU)
				: 0.f;
			ZoneActor->SetBreachStormState(bBreachActive, GroundAt(Snap.breach.pos), RadiusCm, FMath::Max(1, Instability));
		}
		if (UAbyssAudioSystem* Audio = UAbyssAudioSystem::Get(this))
		{
			Audio->SetBreachMusicOverlay(bBreachActive, Wave);
		}
	}
}

void UAbyssWorldBuilder::HandleMonsterAmbushDrop(const abyss::EvMonsterAmbushDrop& Event)
{
	if (AAbyssCharacterActor* Actor = FindCharacter(Event.entity))
	{
		Actor->TriggerAmbushDrop();
	}
}

void UAbyssWorldBuilder::SyncWave4Presentation(const abyss::Snapshot& Snap, bool bForce)
{
	// 1. Sync Root Barrow Gate prop (`SM_Prop_RootBarrowGate`) for `entrance_hw_barrow` SubDungeonEntrance marker.
	if (ZoneActor != nullptr)
	{
		for (const abyss::WorldMarkerView& Marker : Snap.markers)
		{
			if (Marker.kind == abyss::MarkerKind::SubDungeonEntrance && Marker.key == "entrance_hw_barrow")
			{
				if (bForce || !bRootBarrowGateSynced || bRootBarrowGateSealed != Marker.sealed)
				{
					SpawnOrUpdateRootBarrowGate(GroundAt(Marker.pos), Marker.sealed);
					bRootBarrowGateSynced = true;
					bRootBarrowGateSealed = Marker.sealed;
				}
				break;
			}
		}
	}

	// 2. Sync Volgan Act-3 Eclipse darkening (`Snapshot::eclipse`), Hero lantern focus & 4-stem Eclipse music phase.
	const bool bEclipseActive = Snap.eclipse.active;
	const int32 DesiredPhase = (Snap.eclipse.volganEntity != abyss::kNoEntity || bEclipseActive)
		? FMath::Max(0, Snap.eclipse.volganPhase)
		: 0;
	const FVector CenterWorld = bEclipseActive ? GroundAt(Snap.eclipse.center) : FVector::ZeroVector;
	const float RadiusCm = bEclipseActive
		? static_cast<float>(FMath::Max(1.0, Snap.eclipse.radius) * AbyssUnits::TileUU)
		: 0.f;
	const bool bEnteredEclipse = !bEclipseVisualActive && bEclipseActive;

	const bool bArenaChanged = bForce
		|| (bEclipseActive != bEclipseVisualActive)
		|| (bEclipseActive && (!EclipseVisualCenter.Equals(CenterWorld, 4.0)
			|| !FMath::IsNearlyEqual(EclipseVisualRadiusCm, RadiusCm, 8.f)));

	if (bArenaChanged)
	{
		SetEclipseArenaState(bEclipseActive, CenterWorld, RadiusCm);
		EclipseVisualCenter = CenterWorld;
		EclipseVisualRadiusCm = RadiusCm;
	}

	if (bEnteredEclipse)
	{
		if (UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this))
		{
			Vfx->SpawnChapter2Fx(FName(TEXT("volgan_eclipse")), CenterWorld, FVector::ForwardVector, RadiusCm);
		}
		if (CameraRig != nullptr)
		{
			CameraRig->Flash(FLinearColor(0.38f, 0.22f, 0.72f), 360.f, 0.22f);
		}
	}

	if (bForce || DesiredPhase != EclipseVisualPhase || bEclipseActive != bEclipseVisualActive)
	{
		if (UAbyssAudioSystem* Audio = UAbyssAudioSystem::Get(this))
		{
			Audio->SetEclipseMusicPhase(DesiredPhase);
		}
	}

	bEclipseVisualActive = bEclipseActive;
	EclipseVisualPhase = DesiredPhase;
}

void UAbyssWorldBuilder::HandlePet(const abyss::EvPet& Event)
{
	// Evolution changes the beast's look (beast_<id>_e<stage>): rebuild its actor in place.
	if (Event.kind != abyss::EvPet::Kind::Evolved)
	{
		return;
	}
	const UAbyssGameInstance* GameInstance = GetAbyssGameInstance();
	const abyss::Snapshot* Snap = GameInstance != nullptr ? GameInstance->GetSnapshot() : nullptr;
	if (Snap == nullptr || !Snap->pet.present)
	{
		return;
	}
	RemoveEntity(Snap->pet.id, /*bImmediate*/ true, abyss::DespawnReason::Removed);
	abyss::EvEntitySpawned Spawn;
	Spawn.id = Snap->pet.id;
	Spawn.kind = abyss::EntityKind::Pet;
	Spawn.defId = Snap->pet.petId;
	Spawn.artId = Snap->pet.stage <= 0 ? "beast_" + Snap->pet.petId : "beast_" + Snap->pet.petId + "_e" + std::to_string(Snap->pet.stage);
	Spawn.pos = Snap->pet.pos;
	Spawn.facing = Snap->pet.facing;
	SpawnCharacter(Spawn, *Snap);
}

void UAbyssWorldBuilder::HandleRenamed(const abyss::EvMonsterRenamed& Event)
{
	// Re-send the widget so the UI re-reads the (story) name; the nameplate colour is the event's (kept in the desc so a
	// replay to a new world UI keeps it).
	if (FWidgetEntry* Entry = Widgets.Find(Event.monster))
	{
		Entry->Desc.NameColorRgb = Event.color;
		Entry->Desc.bHasNameColor = true;
		if (IAbyssWorldUi* Ui = GetWorldUi())
		{
			Ui->AddWorldWidget(Entry->Desc);
		}
	}
}

void UAbyssWorldBuilder::HandleEmbersGained(const abyss::EvEmbersGained& Event)
{
	// quests-story-ch1.md 4 / OQ10: the "+N embers" kill float is shown in Chapter 1 too (DECISIONS Q3 hides the tower,
	// its UI and log lines, not this float). Anchored at the corpse like +EXP / +G; the UI offsets it (-18, -52) px.
	if (!Event.fromKill || Event.amount <= 0)
	{
		return;
	}
	IAbyssWorldUi* Ui = GetWorldUi();
	if (Ui == nullptr)
	{
		return;
	}
	FAbyssFloatingTextRequest Request;
	Request.Kind = abyss::FloatingTextKind::Embers;
	Request.Value = static_cast<double>(Event.amount);
	Request.WorldLocation = GroundAt(Event.pos);
	Request.OverheadLocation = Request.WorldLocation + FVector(0.0, 0.0, 180.0);
	Ui->ShowFloatingText(Request);
}

void UAbyssWorldBuilder::HandleSessionEnded()
{
	if (UAbyssTelegraphSystem* Telegraphs = UAbyssTelegraphSystem::Get(this))
	{
		Telegraphs->ClearAll();
	}
	if (UAbyssCorpseLayer* Corpses = UAbyssCorpseLayer::Get(this))
	{
		Corpses->ClearAll();
	}
	if (UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this))
	{
		Vfx->ClearAll();
	}
	ZoneVfxHandles.Reset();
	AmbienceHandle = 0;
	PlayingAmbience = NAME_None;
	bPlayingAmbienceColor = false;
	DestroyEchoes();
	DestroyAllEntities(/*bKeepHero*/ false);
	if (ZoneActor != nullptr)
	{
		ZoneActor->ClearZone();
		ZoneActor->Destroy();
		ZoneActor = nullptr;
	}
	bEclipseVisualActive = false;
	EclipseVisualPhase = 0;
	EclipseVisualCenter = FVector::ZeroVector;
	EclipseVisualRadiusCm = 0.f;
	bRootBarrowGateSynced = false;
	if (UAbyssAudioSystem* Audio = UAbyssAudioSystem::Get(this))
	{
		Audio->SetEclipseMusicPhase(0);
	}
	UpdateGradeCollection(nullptr);   // U6: a graded zone's ambient never outlives the session (the menu draws ungraded)
	EndSubDungeonVisit();
	if (CameraRig != nullptr)
	{
		CameraRig->ClearFades();
		CameraRig->StopShake();
		CameraRig->EndStoryFocus();
	}
	Tracks.Reset();
	bZoneBuilt = false;
	bStoryFocusActive = false;
	bLabyrinthVisualActive = false;
	bLabyrinthVisualCursed = false;
	bLabyrinthVisualWarden = false;
	bLabyrinthBoonPedestalPlaced = false;
	LabyrinthVisualModifier = NAME_None;
	LabyrinthVisualFloor = 1;
	CachedEmberTowerWingStages.Reset();
	bBreachVisualActive = false;
	BreachVisualFissureId = 0;
	BreachVisualInstability = 0;
	BreachVisualWave = 0;
	AppliedHeroArmorTier = 0;
	SyncedBreachFissures.Reset();
	if (UAbyssAudioSystem* Audio = UAbyssAudioSystem::Get(this))
	{
		Audio->SetBreachMusicOverlay(false, 0);
	}
}

void UAbyssWorldBuilder::SetLabyrinthVisualState(bool bInLabyrinth, bool bCursed, FName CursedModifierId, int32 FloorNumber)
{
	const int32 ClampedFloor = FMath::Max(1, FloorNumber);
	bLabyrinthVisualActive = bInLabyrinth;
	bLabyrinthVisualCursed = bInLabyrinth && bCursed;
	LabyrinthVisualModifier = bLabyrinthVisualCursed ? CursedModifierId : NAME_None;
	LabyrinthVisualFloor = ClampedFloor;
	if (ZoneActor != nullptr)
	{
		ZoneActor->SetLabyrinthVisualState(bLabyrinthVisualActive, bLabyrinthVisualCursed, LabyrinthVisualModifier, LabyrinthVisualFloor);
	}
	if (UAbyssAudioSystem* Audio = UAbyssAudioSystem::Get(this))
	{
		const bool bWardenFloor = bLabyrinthVisualActive && (LabyrinthVisualFloor % 3) == 0;
		Audio->SetLabyrinthMusicContext(bLabyrinthVisualActive, bLabyrinthVisualCursed, bWardenFloor);
	}
}

void UAbyssWorldBuilder::SyncEmberTowerWingVisuals(const TArray<TPair<FName, int32>>& WingStages)
{
	CachedEmberTowerWingStages = WingStages;
	if (ZoneActor != nullptr)
	{
		ZoneActor->SyncEmberTowerWingVisuals(WingStages);
	}
}

void UAbyssWorldBuilder::SpawnOrUpdateLabyrinthProp(FName PropId, const FVector& WorldPos, float YawDeg)
{
	if (ZoneActor != nullptr)
	{
		ZoneActor->SpawnOrUpdateLabyrinthProp(PropId, WorldPos, YawDeg);
	}
}

void UAbyssWorldBuilder::SetBreachStormState(bool bActive, const FVector& WorldPos, float RadiusCm, int32 InstabilityTier)
{
	if (ZoneActor != nullptr)
	{
		ZoneActor->SetBreachStormState(bActive, WorldPos, RadiusCm, InstabilityTier);
	}
}

void UAbyssWorldBuilder::SpawnOrUpdateBreachFissureProp(int32 FissureId, const FVector& WorldPos, bool bActive)
{
	if (ZoneActor != nullptr)
	{
		ZoneActor->SpawnOrUpdateBreachFissureProp(FissureId, WorldPos, bActive);
	}
}

void UAbyssWorldBuilder::SetHeroArmorVisualTier(int32 NewTier)
{
	if (TObjectPtr<AAbyssCharacterActor>* HeroPtr = Characters.Find(abyss::kHeroEntityId); HeroPtr != nullptr && *HeroPtr != nullptr)
	{
		(*HeroPtr)->SetArmorVisualTier(NewTier);
	}
}

void UAbyssWorldBuilder::SetEclipseArenaState(bool bActive, const FVector& CenterWorld, float RadiusCm)
{
	if (ZoneActor != nullptr)
	{
		ZoneActor->SetEclipseArenaState(bActive, CenterWorld, RadiusCm);
	}
}

void UAbyssWorldBuilder::SpawnOrUpdateRootBarrowGate(const FVector& WorldPos, bool bSealed)
{
	if (ZoneActor != nullptr)
	{
		ZoneActor->SpawnOrUpdateRootBarrowGate(WorldPos, bSealed);
	}
}

// =====================================================================================================================
// Sub-dungeons (dark remake U6, Wave 3: AbyssSubDungeonRules.h; the zone actor owns the lamps and the sequence)
// =====================================================================================================================

void UAbyssWorldBuilder::HandleAreaCleansed(const abyss::EvAreaCleansed& Event)
{
	++SubDungeonProbe.Cleanses;
	if (ZoneActor == nullptr || !bZoneBuilt)
	{
		return;   // no built zone to play it in: the next build enters lit (no sequence is owed)
	}
	const UAbyssGameInstance* GameInstance = GetAbyssGameInstance();
	const abyss::Snapshot* Snap = GameInstance != nullptr ? GameInstance->GetSnapshot() : nullptr;
	const double NowMs = Snap != nullptr ? Snap->simNowMs : LastFrame.SimNowMs;
	// vfx_recipes.json dark.pit.cleanse: at 0 ms the embers rise round the hero (a camera-volume recipe, 6 s) and the
	// mood starts toward the cleansed one (the zone actor: UpdateMood reads the sequence's progress; its ambience,
	// ambient.pit_embers, starts with it); from 600 ms the lamps light nearest first (UpdateSubDungeon).
	ZoneActor->StartCleanse(Event.pos, NowMs);
	// Wave 3 close-out (3D note 36): what still stands falls in this step (the Death events follow this one); the bodies
	// lie down nearest the hero first, 120 ms apart (AbyssSubDungeonRules::CollapseRanks / CollapseDelayMs). The order
	// is the snapshot's monster list, so the same step gives the same stagger.
	if (Snap != nullptr)
	{
		std::vector<abyss::Vec2> Positions;
		TArray<AAbyssCharacterActor*> Standing;
		for (const abyss::MonsterView& View : Snap->monsters)
		{
			AAbyssCharacterActor* Actor = FindCharacter(View.id);
			if (Actor == nullptr || Actor->IsDying() || Actor->IsHidden())
			{
				continue;   // already falling (the kill that cleansed the place), or never shown
			}
			Positions.push_back(View.pos);
			Standing.Add(Actor);
		}
		const std::vector<int> Ranks = AbyssSubDungeonRules::CollapseRanks(Positions, Event.pos);
		for (int32 Index = 0; Index < Standing.Num(); ++Index)
		{
			Standing[Index]->DeferNextDeath(AbyssSubDungeonRules::CollapseDelayMs(Ranks[static_cast<size_t>(Index)]), NowMs);
		}
	}
	if (ZoneActor->GetSubDungeonStatus().bCleansing)
	{
		// The probe counts a sequence only when one started; a zone rebuilt or left under it counts it as cut.
		++SubDungeonProbe.SequencesStarted;
		bCleanseWasPlaying = true;
		SubDungeonProbe.bCleansing = true;
	}
	if (UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this))
	{
		FAbyssVfxContext Context;
		Context.Origin = Context.Target = Context.Point = GroundAt(Event.pos);
		Context.OriginActor = FindCharacter(abyss::kHeroEntityId);
		Vfx->Play(FName(*AbyssText::ToFString(AbyssSubDungeonRules::EmbersRecipe)), Context);
	}
	UE_LOG(LogAbyss, Log, TEXT("Area cleansed: %s (flag %s, %d still stood)"), *AbyssText::ToFString(Event.zoneId),
		*AbyssText::ToFString(Event.flag), Event.remaining);
}

void UAbyssWorldBuilder::EndSubDungeonVisit()
{
	if (bCleanseWasPlaying)
	{
		++SubDungeonProbe.SequencesCut;
		UE_LOG(LogAbyss, Log, TEXT("Cleanse sequence cut by a zone build / the session's end (the next build enters lit)"));
	}
	bCleanseWasPlaying = false;
	SubDungeonProbe.bCleansing = false;
	DormantShown.Reset();
	bDormantRanksDirty = false;
	VisitDormantSeen = 0;
	VisitDormantWakes = 0;
	VisitDormantFell = 0;
}

void UAbyssWorldBuilder::RankDormant()
{
	bDormantRanksDirty = false;
	// Per pack (a dormant spawn entry is one pack: the Helm Wall's six): the members' ranks along their line.
	TArray<uint32, TInlineAllocator<16>> Ids;
	TArray<uint32, TInlineAllocator<4>> Packs;
	for (const TPair<uint32, FDormantShown>& Pair : DormantShown)
	{
		Packs.AddUnique(Pair.Value.PackId);
	}
	std::vector<abyss::Vec2> Tiles;
	for (const uint32 Pack : Packs)
	{
		Ids.Reset();
		Tiles.clear();
		for (const TPair<uint32, FDormantShown>& Pair : DormantShown)
		{
			if (Pair.Value.PackId == Pack)
			{
				Ids.Add(Pair.Key);
				Tiles.push_back(Pair.Value.Tile);
			}
		}
		const std::vector<int> Ranks = AbyssSubDungeonRules::LineRanks(Tiles);
		for (int32 Index = 0; Index < Ids.Num(); ++Index)
		{
			DormantShown[Ids[Index]].Rank = Ranks[static_cast<size_t>(Index)];
		}
	}
}

void UAbyssWorldBuilder::UpdateSubDungeon(const abyss::Snapshot& Snap)
{
	if (ZoneActor == nullptr || !bZoneBuilt)
	{
		return;
	}
	if (bDormantRanksDirty)
	{
		RankDormant();
	}
	TArray<FAbyssZoneEffectSpot> Bursts;
	TArray<FAbyssZoneEffectSpot> Loops;
	ZoneActor->TickSubDungeon(Snap, Bursts, Loops);
	if (UAbyssVfxSystem* Vfx = Bursts.Num() + Loops.Num() > 0 ? UAbyssVfxSystem::Get(this) : nullptr)
	{
		TArray<FName, TInlineAllocator<4>> Recipes;
		for (const FAbyssZoneEffectSpot& Spot : Bursts)
		{
			FAbyssVfxContext Context;
			Context.Origin = Context.Target = Context.Point = Spot.Location;
			Spot.GetRecipes(Recipes);
			Vfx->PlayFirst(Recipes, Context);
		}
		for (const FAbyssZoneEffectSpot& Spot : Loops)
		{
			// A lit lamp's flame (and, through the recipe's own light at the lamp's `light` socket, its warm pool) burns
			// until the zone is left.
			FAbyssVfxContext Context;
			Context.Origin = Context.Target = Context.Point = Spot.Location;
			AbyssWorldBuilderPrivate::CopyLightSpot(Spot, Context);
			Spot.GetRecipes(Recipes);
			if (const int32 Handle = Vfx->PlayFirst(Recipes, Context))
			{
				ZoneVfxHandles.Add(Handle);
			}
		}
	}
	// The probe, only while a sequence plays (or played last frame): nothing is read on an ordinary frame.
	if (bCleanseWasPlaying)
	{
		const FAbyssSubDungeonStatus Status = ZoneActor->GetSubDungeonStatus();
		SubDungeonProbe.PeakLampsLit = FMath::Max(SubDungeonProbe.PeakLampsLit, Status.LampsLit);
		SubDungeonProbe.bCleansing = Status.bCleansing;
		if (!Status.bCleansing)
		{
			bCleanseWasPlaying = false;
			SubDungeonProbe.SequencesFinished += Status.bSequenceFinished ? 1 : 0;
		}
	}
}

void UAbyssWorldBuilder::UpdateGradeCollection(const abyss::Snapshot* Snap)
{
	// DECISIONS DR17 (4): the Pit's darkness is a grade in the materials - the toon and terrain masters multiply their
	// colour by min(GradeAmbient.rgb + the hero's pool, GradeAmbient.a), emissive exempt (Scripts/abyss_content/hlsl.py
	// `_ZONE_GRADE_CORE`). Written while a graded zone is up whenever the pool or the ambient moved, the neutral values
	// once when it is not. A collection without the parameters (content built before Wave 3) is left alone: logged once.
	// The collection instance and the "has the three parameters" answer are resolved once per zone build.
	FAbyssZoneGrade Grade;
	const bool bGraded = ZoneActor != nullptr && bZoneBuilt && ZoneActor->GetGrade(Grade);
	if (!bGraded && !bGradeWritten)
	{
		return;
	}
	static const FName AmbientName(TEXT("GradeAmbient"));
	static const FName LightPosName(TEXT("GradeLightPosR"));
	static const FName LightColName(TEXT("GradeLightCol"));
	if (!bGradeInstanceKnown)
	{
		bGradeInstanceKnown = true;
		bGradeValuesKnown = false;
		UAbyssAssetLibrary* Assets = GetAssets();
		UWorld* OwningWorld = GetWorld();
		UMaterialParameterCollection* Collection = Assets != nullptr ? Assets->GetLightingCollection() : nullptr;
		GradeInstance = Collection != nullptr && OwningWorld != nullptr ? OwningWorld->GetParameterCollectionInstance(Collection) : nullptr;
		bGradeParamsPresent = GradeInstance.IsValid() && Collection->GetVectorParameterByName(AmbientName) != nullptr
			&& Collection->GetVectorParameterByName(LightPosName) != nullptr && Collection->GetVectorParameterByName(LightColName) != nullptr;
	}
	UMaterialParameterCollectionInstance* Instance = bGradeParamsPresent ? GradeInstance.Get() : nullptr;
	if (Instance == nullptr)
	{
		UE_CLOG(bGraded && !bGradeMissLogged, LogAbyss, Warning, TEXT("MPC_AF_Lighting has no GradeAmbient / GradeLightPosR / ")
			TEXT("GradeLightCol: the zone's light-radius grade is not drawn (rebuild the content: Scripts/build_content.sh)"));
		bGradeMissLogged = bGradeMissLogged || bGraded;
		bGradeWritten = false;
		return;
	}
	FLinearColor PosR(0.f, 0.f, 0.f, 0.f);
	if (bGraded && Snap != nullptr && Grade.HeroRadiusCm > 0.f)
	{
		const abyss::Vec2 HeroTile = AbyssUnits::LerpTile(Snap->hero.prevPos, Snap->hero.pos, LastFrame.Alpha);
		const FVector Hero = GroundAt(HeroTile);
		PosR = FLinearColor(static_cast<float>(Hero.X), static_cast<float>(Hero.Y), static_cast<float>(Hero.Z), Grade.HeroRadiusCm);
	}
	else
	{
		Grade.HeroColorPower = FLinearColor(0.f, 0.f, 0.f, 0.f);
	}
	// A hero that stands still under an ambient that does not move writes nothing (0.5 cm: below a pixel of the pool).
	if (bGradeValuesKnown && bGradeWritten == bGraded && GradeWrittenAmbient.Equals(Grade.AmbientCeil, 1.e-5f)
		&& GradeWrittenCol.Equals(Grade.HeroColorPower, 1.e-5f) && GradeWrittenPosR.Equals(PosR, 0.5f))
	{
		return;
	}
	Instance->SetVectorParameterValue(AmbientName, Grade.AmbientCeil);
	Instance->SetVectorParameterValue(LightPosName, PosR);
	Instance->SetVectorParameterValue(LightColName, Grade.HeroColorPower);
	GradeWrittenAmbient = Grade.AmbientCeil;
	GradeWrittenPosR = PosR;
	GradeWrittenCol = Grade.HeroColorPower;
	bGradeValuesKnown = true;
	UE_CLOG(bGraded && !SubDungeonProbe.bGraded, LogAbyss, Log, TEXT("Zone grade written: ambient %s (ceil in a), hero pool %s radius %.0f cm"),
		*Grade.AmbientCeil.ToString(), *Grade.HeroColorPower.ToString(), Grade.HeroRadiusCm);
	SubDungeonProbe.bGraded = SubDungeonProbe.bGraded || bGraded;
	bGradeWritten = bGraded;
}

// =====================================================================================================================
// Presentation theme and mood (dark remake U1, AbyssThemeRules.h)
// =====================================================================================================================

void UAbyssWorldBuilder::UpdateZoneMood(const abyss::Snapshot& Snap)
{
	const abyss::DataStore* Data = GetData();
	if (ZoneActor == nullptr || Data == nullptr || !bZoneBuilt)
	{
		return;
	}
	// The dawn after the chapter's turn-in and the Breach Rim blend follow the hero; the zone actor re-applies its look
	// only when the blend moved (AbyssThemeRules::LookChanged).
	ZoneActor->UpdateMood(Snap, *Data);
	RefreshAmbience(Snap);
	if (UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this))
	{
		Vfx->SetMoodLightScale(ZoneActor->GetMoodLightScaleOverride());
	}
}

void UAbyssWorldBuilder::RefreshAmbience(const abyss::Snapshot& Snap)
{
	UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this);
	if (ZoneActor == nullptr || Vfx == nullptr)
	{
		return;
	}
	const FName Recipe = ZoneActor->GetAmbienceRecipe();
	const bool bColor = ZoneActor->HasAmbienceColor();
	const FLinearColor Color = ZoneActor->GetAmbienceColor();
	// Started once per recipe / tint (a recipe the library lacks is not retried every frame).
	if (Recipe == PlayingAmbience && bColor == bPlayingAmbienceColor && (!bColor || Color.Equals(PlayingAmbienceColor, 1.e-4f)))
	{
		return;
	}
	if (AmbienceHandle != 0)
	{
		// The old weather's particles live out their life (no pop); the new loop starts beside them.
		Vfx->Stop(AmbienceHandle, /*bKillParticles*/ false);
		ZoneVfxHandles.Remove(AmbienceHandle);
		AmbienceHandle = 0;
	}
	PlayingAmbience = Recipe;
	bPlayingAmbienceColor = bColor;
	PlayingAmbienceColor = Color;
	if (Recipe.IsNone())
	{
		return;
	}
	FAbyssVfxContext Context;
	Context.Origin = Context.Target = Context.Point = GroundAt(Snap.hero.pos);
	// The weather tint (ashfall #CFCAC0, the Breach Rim's violet sparks) only in a zone with a presentation theme: other
	// zones' weather tints exist but never coloured their particles.
	Context.bHasColor = bColor;
	Context.Color = Color;
	AmbienceHandle = Vfx->Play(Recipe, Context);
	if (AmbienceHandle != 0)
	{
		ZoneVfxHandles.Add(AmbienceHandle);
	}
	UE_LOG(LogAbyss, Log, TEXT("Zone ambience %s%s"), *Recipe.ToString(), bColor ? *FString::Printf(TEXT(" tint %s"), *Color.ToString()) : TEXT(""));
}

void UAbyssWorldBuilder::HandleLoreCollected(const abyss::EvLoreCollected& Event)
{
	const abyss::DataStore* Data = GetData();
	const abyss::LoreEntryDef* Lore = Data != nullptr ? Data->Lore().Find(Event.loreId) : nullptr;
	if (Lore != nullptr && AbyssThemeRules::IsEchoSpriteType(Lore->spriteType))
	{
		SpawnEcho(Event.loreId);
	}
}

void UAbyssWorldBuilder::SpawnEcho(const std::string& LoreId)
{
	using namespace AbyssWorldBuilderPrivate;
	UWorld* OwningWorld = GetWorld();
	UAbyssAssetLibrary* Assets = GetAssets();
	const abyss::DataStore* Data = GetData();
	if (OwningWorld == nullptr || Assets == nullptr || Data == nullptr || !bZoneBuilt)
	{
		return;
	}
	const FAbyssArtManifest& Manifest = Assets->GetManifest();
	const AbyssThemeRules::FEchoLook Look = AbyssThemeRules::ParseEchoLook(Manifest.GetMaterialsJson().Get("MI_AF_Echo"));
	const AbyssThemeRules::FEchoEntry* Entry = Look.Find(LoreId);
	if (Entry == nullptr || Entry->Figures.empty())
	{
		UE_LOG(LogAbyss, Warning, TEXT("Echo %s: no MI_AF_Echo figures in the art manifest"), *ToF(LoreId));
		return;
	}
	// The echo's tile: the lore spot (the core's data), else the manifest's tile.
	abyss::Vec2 Tile(static_cast<double>(Entry->TileCol), static_cast<double>(Entry->TileRow));
	if (const abyss::LoreEntryDef* Lore = Data->Lore().Find(LoreId))
	{
		Tile = abyss::Vec2(static_cast<double>(Lore->pos.col), static_cast<double>(Lore->pos.row));
	}
	// U4: figures A10 posed beside a set piece (the art contract's nextTo) stand by that piece, turned with it.
	double AnchorYawDeg = 0.0;
	abyss::Vec2 AnchorTile;
	const bool bAnchored = ZoneActor != nullptr && ZoneActor->GetSetPieceEchoAnchor(LoreId, Tile, AnchorTile, AnchorYawDeg);
	if (bAnchored)
	{
		Tile = AnchorTile;
	}
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* EchoActor = OwningWorld->SpawnActor<AActor>(AActor::StaticClass(), FTransform(GroundAt(Tile)), Params);
	if (EchoActor == nullptr)
	{
		return;
	}
	USceneComponent* Root = NewObject<USceneComponent>(EchoActor, TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	EchoActor->SetRootComponent(Root);
	Root->RegisterComponent();

	FEchoPlayback& Playback = Echoes.AddDefaulted_GetRef();
	Playback.Actor = EchoActor;
	Playback.FadeInMs = Look.Timeline.FadeInMs;
	Playback.HoldMs = Look.Timeline.HoldMs;
	Playback.FadeOutMs = Look.Timeline.FadeOutMs;
	Playback.FlickerAmplitude = Look.Timeline.FlickerAmplitude;
	Playback.FlickerHz = Look.Timeline.FlickerHz;
	const float MeshYawOffset = Manifest.GetShading().MeshYawOffsetDeg;
	UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(this);
	for (const AbyssThemeRules::FEchoFigure& Figure : Entry->Figures)
	{
		const FAbyssArtAsset* Art = Manifest.FindAsset(FName(*ToF(Figure.Asset)));
		const FAbyssArtAsset* ClipOwner = Figure.ClipAsset.empty() ? Art : Manifest.FindAsset(FName(*ToF(Figure.ClipAsset)));
		const FAbyssArtClip* Clip = ClipOwner != nullptr ? ClipOwner->FindClip(FName(*ToF(Figure.Clip))) : nullptr;
		USkeletalMesh* Mesh = Art != nullptr && Art->IsSkeletal() ? Assets->LoadSkeletalMesh(*Art) : nullptr;
		UAnimSequence* Sequence = Clip != nullptr ? Assets->LoadClip(*Clip) : nullptr;
		if (Mesh == nullptr)
		{
			UE_LOG(LogAbyss, Warning, TEXT("Echo %s: figure mesh %s not available"), *ToF(LoreId), *ToF(Figure.Asset));
			continue;
		}
		USkeletalMeshComponent* Body = NewObject<USkeletalMeshComponent>(EchoActor);
		Body->SetMobility(EComponentMobility::Movable);
		Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Body->SetGenerateOverlapEvents(false);
		Body->SetCanEverAffectNavigation(false);
		Body->SetCastShadow(false);
		Body->SetSkeletalMeshAsset(Mesh);
		Body->SetupAttachment(Root);
		// A10's frame: offset (x, -y) metres = tiles around the echo tile, the mesh turned to FacingYawDeg (+ the manifest's
		// mesh yaw offset, as every character); by a set piece, offset and facing turn with the piece (yaw 0 = as authored).
		const AbyssSetPieceRules::FigurePose Pose =
			AbyssSetPieceRules::EchoFigurePose(AnchorYawDeg, Figure.OffsetCol, Figure.OffsetRow, Figure.FacingYawDeg);
		const FVector Offset(Pose.Offset.x * AbyssUnits::TileUU, Pose.Offset.y * AbyssUnits::TileUU, 0.0);
		const FVector FigureGround = GroundAt(Tile + Pose.Offset);
		Body->SetRelativeLocation(FVector(Offset.X, Offset.Y, FigureGround.Z - EchoActor->GetActorLocation().Z));
		Body->SetRelativeRotation(FRotator(0.f, static_cast<float>(Pose.FacingYawDeg) + MeshYawOffset, 0.f));
		Body->SetRelativeScale3D(FVector(FMath::Max(0.01f, Art->Scale)));
		Body->RegisterComponent();
		// Frozen in its last pose (AAbyssPropActor's single-node idiom): the clip at the figure's frame, play rate 0.
		if (Sequence != nullptr)
		{
			Body->SetAnimationMode(EAnimationMode::AnimationSingleNode);
			Body->PlayAnimation(Sequence, /*bLooping*/ false);
			Body->SetPosition(static_cast<float>(AbyssThemeRules::ClipFrameSec(Figure.Frame, Clip->Fps)), /*bFireNotifies*/ false);
			Body->SetPlayRate(0.f);
		}
		// Every slot (toon and ink) draws with the ghost material; colour = the echo tint, Ghost 1, Fade per timeline.
		if (GhostMaterial != nullptr)
		{
			for (int32 Slot = 0; Slot < Body->GetNumMaterials(); ++Slot)
			{
				Body->SetMaterial(Slot, GhostMaterial);
			}
		}
		Body->SetCustomPrimitiveDataVector4(AbyssCpd::TintR,
			FVector4(Look.TintLinear[0], Look.TintLinear[1], Look.TintLinear[2], 1.0));   // Tint RGB, TintAmount 1
		Body->SetCustomPrimitiveDataFloat(AbyssCpd::Fade, 1.f);
		Body->SetCustomPrimitiveDataFloat(AbyssCpd::Ghost, Look.Ghost);
		Playback.Figures.Add(Body);
		if (Vfx != nullptr)
		{
			FAbyssVfxContext Context;
			Context.Origin = Context.Target = Context.Point = FigureGround;
			Vfx->Play(FName(TEXT("prop.echo")), Context);
		}
	}
	const FString AnchorNote = bAnchored ? FString::Printf(TEXT(" by its set piece, turned %.0f deg"), AnchorYawDeg) : FString();
	UE_LOG(LogAbyss, Log, TEXT("Echo %s: %d figures at (%.1f, %.1f)%s for %.0f ms"), *ToF(LoreId), Playback.Figures.Num(), Tile.x,
		Tile.y, *AnchorNote, Look.Timeline.TotalMs());
}

void UAbyssWorldBuilder::UpdateEchoes(float RealDelta)
{
	for (int32 Index = Echoes.Num() - 1; Index >= 0; --Index)
	{
		FEchoPlayback& Playback = Echoes[Index];
		Playback.ElapsedMs += RealDelta * 1000.f;
		AbyssThemeRules::FEchoTimeline Timeline;
		Timeline.FadeInMs = Playback.FadeInMs;
		Timeline.HoldMs = Playback.HoldMs;
		Timeline.FadeOutMs = Playback.FadeOutMs;
		Timeline.FlickerAmplitude = Playback.FlickerAmplitude;
		Timeline.FlickerHz = Playback.FlickerHz;
		AActor* EchoActor = Playback.Actor.Get();
		if (EchoActor == nullptr || Playback.ElapsedMs >= Timeline.TotalMs())
		{
			if (EchoActor != nullptr)
			{
				EchoActor->Destroy();
			}
			Echoes.RemoveAt(Index);
			continue;
		}
		const float Fade = static_cast<float>(AbyssThemeRules::EchoFade(Timeline, Playback.ElapsedMs));
		for (const TWeakObjectPtr<USkeletalMeshComponent>& Figure : Playback.Figures)
		{
			if (USkeletalMeshComponent* Body = Figure.Get())
			{
				Body->SetCustomPrimitiveDataFloat(AbyssCpd::Fade, Fade);
			}
		}
	}
}

void UAbyssWorldBuilder::DestroyEchoes()
{
	for (const FEchoPlayback& Playback : Echoes)
	{
		if (AActor* EchoActor = Playback.Actor.Get())
		{
			EchoActor->Destroy();
		}
	}
	Echoes.Reset();
}

// =====================================================================================================================
// Immersive v0.40: Living 3D Title Screen Diorama & Class-Select Hero Preview
// =====================================================================================================================

void UAbyssWorldBuilder::ExitTitleDiorama()
{
	bTitleDioramaActive = false;
	if (TitlePreviewHero != nullptr)
	{
		TitlePreviewHero->Destroy();
		TitlePreviewHero = nullptr;
	}
	TitleHearthLight = nullptr;
	if (TitleDioramaActor != nullptr)
	{
		TitleDioramaActor->Destroy();
		TitleDioramaActor = nullptr;
	}
}

void UAbyssWorldBuilder::SetTitlePreviewClass(abyss::ClassId Class, bool bShowHero)
{
	const bool bChanged = (TitlePreviewClass != Class) || (bTitleHeroWanted != bShowHero);
	TitlePreviewClass = Class;
	bTitleHeroWanted = bShowHero;
	if (!bChanged && (!bShowHero || TitlePreviewHero != nullptr))
	{
		return;
	}
	if (!bTitleDioramaActive)
	{
		return;
	}
	if (!bShowHero)
	{
		if (TitlePreviewHero != nullptr)
		{
			TitlePreviewHero->SetActorHiddenInGame(true);
		}
		return;
	}
	UWorld* OwningWorld = GetWorld();
	UAbyssAssetLibrary* Assets = GetAssets();
	const abyss::DataStore* Data = GetData();
	if (OwningWorld == nullptr || Assets == nullptr || Data == nullptr)
	{
		return;
	}
	if (TitlePreviewHero != nullptr)
	{
		TitlePreviewHero->Destroy();
		TitlePreviewHero = nullptr;
	}
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	TitlePreviewHero = OwningWorld->SpawnActor<AAbyssCharacterActor>(AAbyssCharacterActor::StaticClass(),
		FVector(-95.0, -45.0, 0.0), FRotator::ZeroRotator, Params);
	if (TitlePreviewHero == nullptr)
	{
		return;
	}
	const std::string ClassName(abyss::EnumName(Class));
	FAbyssCharacterSetup Setup;
	Setup.Id = abyss::kHeroEntityId;
	Setup.Kind = abyss::EntityKind::Hero;
	Setup.DefId = AbyssText::ToFString(ClassName);
	Setup.ArtId = AbyssText::ToFString("hero_" + ClassName);
	Setup.Art = ResolveCharacterArt(abyss::EntityKind::Hero, ClassName, "hero_" + ClassName, NAME_None);
	Setup.VisualScale = 1.12f;
	Setup.AnimTiming = &Data->Combat().anim;
	FillRigSetup(abyss::HeroRig(Class), Setup);
	TitlePreviewHero->InitCharacter(Setup, *Assets);
	TitlePreviewHero->SetShadowMode(/*bBlob*/ true, /*bCastDynamic*/ false);
	TitlePreviewHero->SnapTo(FVector(-95.0, -45.0, 0.0), FVector2D(0.75, 0.66).GetSafeNormal());
	abyss::EvPlayAnim RiseEv;
	RiseEv.entity = abyss::kHeroEntityId;
	RiseEv.action = abyss::AnimAction::Rise;
	RiseEv.durationMs = 900.0;
	TitlePreviewHero->OnPlayAnim(RiseEv, LastFrame);
}

void UAbyssWorldBuilder::TickTitleDiorama(float RealDeltaSec)
{
	UWorld* OwningWorld = GetWorld();
	UAbyssAssetLibrary* Assets = GetAssets();
	if (OwningWorld == nullptr || !OwningWorld->HasBegunPlay() || Assets == nullptr)
	{
		return;
	}
	EnsureCameraRig();
	if (CameraRig == nullptr)
	{
		return;
	}
	if (!bTitleDioramaActive)
	{
		bTitleDioramaActive = true;
		TitleDioramaClockSec = 0.0;

		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transient;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		TitleDioramaActor = OwningWorld->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
		if (TitleDioramaActor != nullptr)
		{
			USceneComponent* Root = NewObject<USceneComponent>(TitleDioramaActor, TEXT("DioramaRoot"));
			Root->SetMobility(EComponentMobility::Movable);
			TitleDioramaActor->SetRootComponent(Root);
			Root->RegisterComponent();

			auto AttachProp = [this, Assets, Root](const TCHAR* CompName, TConstArrayView<FName> Ids,
				const FVector& Loc, float YawDeg, const FVector& Scale)
			{
				const FAbyssArtAsset* Art = Assets->GetManifest().ResolveFirst(Ids, 0u, FName(TEXT("march")));
				UStaticMesh* Mesh = (Art != nullptr && !Art->IsSkeletal()) ? Assets->LoadStaticMesh(*Art) : nullptr;
				if (Mesh == nullptr)
				{
					return;
				}
				UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(TitleDioramaActor, CompName);
				Comp->SetMobility(EComponentMobility::Movable);
				Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Comp->SetCastShadow(false);
				Comp->SetStaticMesh(Mesh);
				Comp->SetRelativeLocation(Loc);
				Comp->SetRelativeRotation(FRotator(0.f, YawDeg, 0.f));
				Comp->SetRelativeScale3D(Scale);
				Comp->SetupAttachment(Root);
				Comp->RegisterComponent();
			};

			// Subtle obsidian ground plane under the hearth
			if (UStaticMesh* FloorMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")))
			{
				UStaticMeshComponent* Ground = NewObject<UStaticMeshComponent>(TitleDioramaActor, TEXT("DioramaGround"));
				Ground->SetMobility(EComponentMobility::Movable);
				Ground->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Ground->SetCastShadow(false);
				Ground->SetStaticMesh(FloorMesh);
				Ground->SetRelativeLocation(FVector(0.0, 0.0, -5.0));
				Ground->SetRelativeScale3D(FVector(18.f, 18.f, 0.1f));
				Ground->SetupAttachment(Root);
				Ground->RegisterComponent();
			}

			// Knellwatch hearth campfire + bell frame silhouette
			const FName FireIds[] = { FName(TEXT("camp_campfire")), FName(TEXT("decor_camp_campfire")), FName(TEXT("campfire")) };
			AttachProp(TEXT("DioramaCampfire"), FireIds, FVector(0.0, 0.0, 0.0), 0.f, FVector(1.15f));

			const FName BellIds[] = { FName(TEXT("setpiece_knellwatch_bell")), FName(TEXT("setpiece_bell_frame")), FName(TEXT("camp_banner")) };
			AttachProp(TEXT("DioramaBellFrame"), BellIds, FVector(185.0, 145.0, 0.0), -130.f, FVector(1.05f));

			// Cool ash-slate dusk key light
			UDirectionalLightComponent* DuskKey = NewObject<UDirectionalLightComponent>(TitleDioramaActor, TEXT("DioramaKeyLight"));
			DuskKey->SetMobility(EComponentMobility::Movable);
			DuskKey->SetCastShadows(false);
			DuskKey->SetRelativeRotation(FRotator(-38.f, 135.f, 0.f));
			DuskKey->SetLightColor(AbyssWorldUtil::ColorFromRgb(0x9EAEC4u), /*bSRGB*/ true);
			DuskKey->SetIntensity(1.35f);
			DuskKey->SetupAttachment(Root);
			DuskKey->RegisterComponent();

			// Warm flickering Knellwatch hearth light (<= 145 cd)
			TitleHearthLight = NewObject<UPointLightComponent>(TitleDioramaActor, TEXT("DioramaHearthLight"));
			TitleHearthLight->SetMobility(EComponentMobility::Movable);
			TitleHearthLight->SetIntensityUnits(ELightUnits::Candelas);
			TitleHearthLight->bUseInverseSquaredFalloff = true;
			TitleHearthLight->SetCastShadows(false);
			TitleHearthLight->SetAttenuationRadius(780.f);
			TitleHearthLight->SetLightColor(AbyssWorldUtil::ColorFromRgb(0xFF7D2Eu), /*bSRGB*/ true);
			TitleHearthLight->SetIntensity(95.f);
			TitleHearthLight->SetRelativeLocation(FVector(0.0, 0.0, 88.0));
			TitleHearthLight->SetupAttachment(Root);
			TitleHearthLight->RegisterComponent();
		}
		if (bTitleHeroWanted)
		{
			SetTitlePreviewClass(TitlePreviewClass, true);
		}
	}

	const float ClampedDt = FMath::Clamp(RealDeltaSec, 0.f, 0.1f);
	TitleDioramaClockSec += static_cast<double>(ClampedDt);

	if (TitleHearthLight != nullptr)
	{
		const float Flicker = AbyssChapter1PresentationRules::EvaluateHearthFlicker(TitleDioramaClockSec, 0.5);
		TitleHearthLight->SetIntensity(FMath::Clamp(95.f * Flicker, 0.f, AbyssChapter1PresentationRules::HardCandelaCeiling));
	}
	if (TitlePreviewHero != nullptr && !TitlePreviewHero->IsHidden())
	{
		FAbyssCharacterFrame HeroFrame;
		HeroFrame.Location = FVector(-95.0, -45.0, 0.0);
		HeroFrame.Facing = FVector2D(0.75, 0.66).GetSafeNormal();
		HeroFrame.CameraYawDeg = CameraRig->GetYawDegrees();
		HeroFrame.bAlive = true;
		TitlePreviewHero->PresentFrame(HeroFrame, LastFrame, ClampedDt, ClampedDt);
	}
	// Slow cinematic orbit around the Knellwatch hearth (or tighter framing during Class Select)
	const float OrbitYaw = 42.f + 9.f * FMath::Sin(static_cast<float>(TitleDioramaClockSec * 0.14));
	const FVector FocusPt = bTitleHeroWanted ? FVector(-40.0, -15.0, 82.0) : FVector(25.0, 20.0, 72.0);
	const float DistCm = bTitleHeroWanted ? 430.f : 560.f;
	const float Pitch = bTitleHeroWanted ? -18.f : -22.f;
	CameraRig->SetTitleDioramaView(FocusPt, OrbitYaw, Pitch, DistCm, 38.f);
}
