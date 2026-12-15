#include "Vfx/AbyssVfxSystem.h"

#include "Abyssfire.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Level.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/PackageName.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

#include <string>
#include <string_view>

#include "abyss/base/Enums.h"
#include "abyss/combat/Projectiles.h"
#include "abyss/data/ClassData.h"
#include "abyss/data/DataStore.h"
#include "abyss/data/MapData.h"
#include "abyss/data/SkillData.h"

#include "Actors/AbyssArmorTierRules.h"
#include "Actors/AbyssCharacterActor.h"
#include "Actors/AbyssMonsterLookRules.h"
#include "Actors/AbyssPropActor.h"
#include "Audio/AbyssAudioSystem.h"
#include "Framework/AbyssActorRegistry.h"
#include "Framework/AbyssGameInstance.h"
#include "Framework/AbyssPerfProbe.h"
#include "Framework/AbyssSimDriver.h"
#include "Framework/AbyssText.h"
#include "Framework/AbyssUnits.h"
#include "Framework/AbyssWorldView.h"
#include "Vfx/AbyssCombatSpectacleRules.h"
#include "Vfx/AbyssDynamicLightPool.h"
#include "Vfx/AbyssUniqueVfxRules.h"
#include "Vfx/AbyssVfxBudgetRules.h"
#include "World/AbyssAssetLibrary.h"
#include "World/AbyssBreachPresentationRules.h"

static TAutoConsoleVariable<float> CVarAbyssCharLightGain(
	TEXT("abyss.CharLightGain"),
	3.5f,
	TEXT("Gain of the toon light slots (DECISIONS P11 revised): MPC_AF_Lighting Light<i>Col = linear colour x light alpha x ")
	TEXT("the zone lightScale x this. Torches, campfires and spell glows light the characters through these slots."),
	ECVF_Default);

namespace AbyssVfxSystemPrivate
{
	// The particle caps (DECISIONS R20: 700 desktop, 450 mobile) and the themed zones' loop budget: AbyssVfxBudgetRules.
	// DECISIONS R20 density: at most this many live hit.impact bursts per target; a burst this soon after the previous one
	// on the same target plays at half count. Smoke / dust layers spawn at half count above the live smoke cap.
	constexpr int32 MaxLiveHitBursts = 2;
	constexpr double HitBurstHalfCountSec = 0.12;
	constexpr int32 SmokeDensityCap = 40;
	constexpr float ShakeThrottleSec = 0.12f;    // FxEngine.shake own throttle
	constexpr float MaxEmitterBacklogMs = 250.f; // continuous emitters never burst more than this after a hitch
	constexpr float VfxPxToCm = 100.f / 45.f;
	// Presentation-only projectile ids (FProjectile::bVisualOnly): the top bit, which core entity ids never reach.
	constexpr uint32 VisualProjectileBit = 0x80000000u;
	// EvSkillVfx origin: the caster's actor anchors `origin` layers only while it stands within this of the core's origin
	// (render lag, a hitch's catch-up steps). Farther, the release came from elsewhere - a blink that already moved the
	// actor (teleport, shadow step), a ground effect / trap centre - and the layers stay on the event origin.
	constexpr double CasterOriginToleranceCm = 75.0;

	// Default anchor heights (cm) when the anchor has no actor / socket.
	constexpr float DefaultChestCm = 80.f;
	constexpr float DefaultHeadCm = 140.f;
	constexpr float DefaultOverheadCm = 200.f;
	constexpr float DefaultHandCm = 95.f;

	FName MakeId(const TCHAR* Prefix, std::string_view Id, const TCHAR* Suffix = nullptr)
	{
		FString Text(Prefix);
		Text += AbyssText::ToFString(Id);
		if (Suffix != nullptr)
		{
			Text += Suffix;
		}
		return FName(*Text);
	}

	FName MakeId(const TCHAR* Prefix, FName Id, const TCHAR* Suffix = nullptr)
	{
		FString Text(Prefix);
		Text += Id.ToString();
		if (Suffix != nullptr)
		{
			Text += Suffix;
		}
		return FName(*Text);
	}

	EAbyssAnchor ToAnchor(EAbyssVfxHeight Height)
	{
		switch (Height)
		{
		case EAbyssVfxHeight::Chest: return EAbyssAnchor::Chest;
		case EAbyssVfxHeight::Head: return EAbyssAnchor::Head;
		case EAbyssVfxHeight::Overhead: return EAbyssAnchor::Overhead;
		case EAbyssVfxHeight::Hand: return EAbyssAnchor::HandR;
		default: return EAbyssAnchor::Feet;
		}
	}

	float DefaultHeight(EAbyssVfxHeight Height, float CustomCm)
	{
		switch (Height)
		{
		case EAbyssVfxHeight::Chest: return DefaultChestCm;
		case EAbyssVfxHeight::Head: return DefaultHeadCm;
		case EAbyssVfxHeight::Overhead: return DefaultOverheadCm;
		case EAbyssVfxHeight::Hand: return DefaultHandCm;
		case EAbyssVfxHeight::Custom: return CustomCm;
		case EAbyssVfxHeight::Ground: return 0.f;
		}
		return 0.f;
	}

	FLinearColor QualityColor(abyss::ItemQuality Quality)
	{
		// Canonical loot palette (art-inventory-ch1.md 7, QUIRK A1).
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

	/** Random unit vector inside a cone (full angle ConeDeg) around Axis. */
	FVector ConeDirection(FRandomStream& Random, const FVector& Axis, float ConeDeg)
	{
		if (ConeDeg >= 359.f)
		{
			return Random.GetUnitVector();
		}
		if (ConeDeg <= 0.f)
		{
			return Axis;
		}
		return Random.VRandCone(Axis, FMath::DegreesToRadians(ConeDeg * 0.5f));
	}

	/** Horizontal direction rotated by YawDeg (counter-clockwise seen from above). */
	FVector FlatYaw(const FVector2D& Dir, float YawDeg)
	{
		const float Yaw = FMath::DegreesToRadians(YawDeg);
		const float C = FMath::Cos(Yaw);
		const float S = FMath::Sin(Yaw);
		return FVector(Dir.X * C - Dir.Y * S, Dir.X * S + Dir.Y * C, 0.0);
	}

	/** Horizontal direction rotated by a random yaw within +-ConeDeg / 2. */
	FVector FlatCone(FRandomStream& Random, const FVector2D& Dir, float ConeDeg)
	{
		const float Half = FMath::Min(ConeDeg, 360.f) * 0.5f;
		return FlatYaw(Dir, Random.FRandRange(-Half, Half));
	}

	FTransform AxesTransform(const FVector& Position, const FVector& UnitX, const FVector& UnitY, float ScaleX, float ScaleY)
	{
		const FVector UnitZ = FVector::CrossProduct(UnitX, UnitY);
		const FMatrix Basis(UnitX, UnitY, UnitZ, FVector::ZeroVector);
		return FTransform(FQuat(Basis), Position, FVector(ScaleX, ScaleY, 1.0));
	}

	FTransform HiddenTransform()
	{
		return FTransform(FQuat::Identity, FVector(0.0, 0.0, -100000.0), FVector::ZeroVector);
	}

	void ConsoleVfxStatus(const TArray<FString>& Args, UWorld* InWorld)
	{
		if (const UAbyssVfxSystem* System = UAbyssVfxSystem::Get(InWorld))
		{
			UE_LOG(LogAbyss, Display, TEXT("%s"), *System->DescribeBudget());
		}
	}

	FAutoConsoleCommandWithWorldAndArgs AbyssVfxStatusCommand(TEXT("abyss.Vfx.Status"),
		TEXT("Logs the particle budget: live / peak / cap, the loop ceiling and culling of a themed zone, dropped spawns."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&ConsoleVfxStatus));
}

// =====================================================================================================================
// Lifecycle
// =====================================================================================================================

UAbyssVfxSystem* UAbyssVfxSystem::Get(const UObject* WorldContextObject)
{
	const UWorld* OwningWorld = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	return OwningWorld ? OwningWorld->GetSubsystem<UAbyssVfxSystem>() : nullptr;
}

bool UAbyssVfxSystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UAbyssVfxSystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UAbyssActorRegistry>();
	Random.Initialize(0x5EEDF00Du);
	DynamicLightPool = MakeShared<FAbyssDynamicLightPool>();
	Library.LoadAll();
	RefreshLoopBudget();
	BindEvents();
}

void UAbyssVfxSystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	BindEvents();
}

void UAbyssVfxSystem::Deinitialize()
{
	UnbindEvents();
	ClearAll();
	if (RenderActor != nullptr)
	{
		RenderActor->Destroy();
		RenderActor = nullptr;
	}
	DynamicLightPool.Reset();
	DynamicPointLights.Reset();
	NiagaraCache.Reset();
	MissingNiagaraSystems.Reset();
	DebrisIsmComponents.Reset();
	DebrisPools.Reset();
	DebrisMeshCache.Reset();
	MissingDebrisMeshes.Reset();
	FallbackDebrisCube = nullptr;
	FallbackDebrisMaterial = nullptr;
	if (IsValid(HeroWeaponTrailComp))
	{
		HeroWeaponTrailComp->Deactivate();
		HeroWeaponTrailComp->DestroyComponent();
	}
	HeroWeaponTrailComp = nullptr;
	ActiveHeroWeaponTrailName = NAME_None;
	ActiveDebris.Reset();
	PoolComponents.Reset();
	PoolMaterials.Reset();
	Pools.Reset();
	PoolIndexByKey.Reset();
	Library.Reset();
	Super::Deinitialize();
}

void UAbyssVfxSystem::BindEvents()
{
	if (bEventsBound)
	{
		return;
	}
	const UWorld* OwningWorld = GetWorld();
	UAbyssGameInstance* GameInstance = OwningWorld ? Cast<UAbyssGameInstance>(OwningWorld->GetGameInstance()) : nullptr;
	if (GameInstance == nullptr)
	{
		return;
	}
	FAbyssEventRouter& Router = GameInstance->GetEventRouter();
	Router.On<abyss::EvHit>().AddUObject(this, &UAbyssVfxSystem::HandleHit);
	Router.On<abyss::EvEntityDespawned>().AddUObject(this, &UAbyssVfxSystem::HandleDespawned);
	Router.On<abyss::EvHeroDied>().AddUObject(this, &UAbyssVfxSystem::HandleHeroDied);
	Router.On<abyss::EvHeroRespawned>().AddUObject(this, &UAbyssVfxSystem::HandleHeroRespawned);
	Router.On<abyss::EvLevelUp>().AddUObject(this, &UAbyssVfxSystem::HandleLevelUp);
	Router.On<abyss::EvItemPicked>().AddUObject(this, &UAbyssVfxSystem::HandleItemPicked);
	Router.On<abyss::EvPotionPicked>().AddUObject(this, &UAbyssVfxSystem::HandlePotionPicked);
	Router.On<abyss::EvDodgeStarted>().AddUObject(this, &UAbyssVfxSystem::HandleDodge);
	Router.On<abyss::EvHeroDash>().AddUObject(this, &UAbyssVfxSystem::HandleDash);
	Router.On<abyss::EvEntityTeleported>().AddUObject(this, &UAbyssVfxSystem::HandleTeleported);
	Router.On<abyss::EvTownPortal>().AddUObject(this, &UAbyssVfxSystem::HandleTownPortal);
	Router.On<abyss::EvLootDropped>().AddUObject(this, &UAbyssVfxSystem::HandleLootDropped);
	Router.On<abyss::EvQuestUpdate>().AddUObject(this, &UAbyssVfxSystem::HandleQuestUpdate);
	Router.On<abyss::EvSkillVfx>().AddUObject(this, &UAbyssVfxSystem::HandleSkillVfx);
	Router.On<abyss::EvProjectileLaunched>().AddUObject(this, &UAbyssVfxSystem::HandleProjectileLaunched);
	Router.On<abyss::EvProjectileEnded>().AddUObject(this, &UAbyssVfxSystem::HandleProjectileEnded);
	Router.On<abyss::EvGroundEffectStarted>().AddUObject(this, &UAbyssVfxSystem::HandleGroundStarted);
	Router.On<abyss::EvGroundEffectTriggered>().AddUObject(this, &UAbyssVfxSystem::HandleGroundTriggered);
	Router.On<abyss::EvGroundEffectEnded>().AddUObject(this, &UAbyssVfxSystem::HandleGroundEnded);
	Router.On<abyss::EvResonance>().AddUObject(this, &UAbyssVfxSystem::HandleResonance);
	Router.On<abyss::EvUniqueProc>().AddUObject(this, &UAbyssVfxSystem::HandleUniqueProc);
	Router.On<abyss::EvLabyrinthBoonOffered>().AddUObject(this, &UAbyssVfxSystem::HandleLabyrinthBoonOffered);
	Router.On<abyss::EvLabyrinthBoonPicked>().AddUObject(this, &UAbyssVfxSystem::HandleLabyrinthBoonPicked);
	Router.On<abyss::EvLabyrinthFloorCleared>().AddUObject(this, &UAbyssVfxSystem::HandleLabyrinthFloorCleared);
	Router.On<abyss::EvLabyrinthRunEnded>().AddUObject(this, &UAbyssVfxSystem::HandleLabyrinthRunEnded);
	Router.On<abyss::EvEmberTowerUpdated>().AddUObject(this, &UAbyssVfxSystem::HandleEmberTowerUpdated);
	Router.On<abyss::EvBreachOpened>().AddUObject(this, &UAbyssVfxSystem::HandleBreachOpened);
	Router.On<abyss::EvBreachWaveStarted>().AddUObject(this, &UAbyssVfxSystem::HandleBreachWaveStarted);
	Router.On<abyss::EvBreachSealed>().AddUObject(this, &UAbyssVfxSystem::HandleBreachSealed);
	Router.On<abyss::EvBreachCollapsed>().AddUObject(this, &UAbyssVfxSystem::HandleBreachCollapsed);
	Router.On<abyss::EvArmorTierChanged>().AddUObject(this, &UAbyssVfxSystem::HandleArmorTierChanged);
	Router.On<abyss::EvHazard>().AddUObject(this, &UAbyssVfxSystem::HandleHazard);
	Router.OnSessionEnded.AddUObject(this, &UAbyssVfxSystem::ClearAll);
	bEventsBound = true;
}

void UAbyssVfxSystem::UnbindEvents()
{
	if (!bEventsBound)
	{
		return;
	}
	const UWorld* OwningWorld = GetWorld();
	if (UAbyssGameInstance* GameInstance = OwningWorld ? Cast<UAbyssGameInstance>(OwningWorld->GetGameInstance()) : nullptr)
	{
		GameInstance->GetEventRouter().RemoveAll(this);
	}
	bEventsBound = false;
}

void UAbyssVfxSystem::ApplyQuality(const FAbyssQualityProfile& Profile)
{
	Quality = Profile;
	RefreshLoopBudget();
}

void UAbyssVfxSystem::SetPresentationTheme(bool bThemed)
{
	bThemedZone = bThemed;
	RefreshLoopBudget();
	PeakLiveParticles = 0;
	LoopsCulledLastFrame = 0;
	LoopSpawnsDropped = 0;
	BurstSpawnsDropped = 0;
}

void UAbyssVfxSystem::RefreshLoopBudget()
{
	// Outside a presentation theme exactly as before: the full cap, no culling, the profile's multiplier (>= .25).
	const AbyssVfxBudgetRules::FLoopBudget Budget =
		AbyssVfxBudgetRules::LoopBudgetFor(bThemedZone, Quality.bMobile, static_cast<double>(Quality.ParticleFrequencyMultiplier));
	MaxParticles = Budget.MaxParticles;
	LoopCeiling = Budget.LoopCeiling;
	LoopCullRadiusCm = static_cast<float>(Budget.CullRadiusCm);
	LoopFrequencyMultiplier = static_cast<float>(Budget.FrequencyMultiplier);
}

FAbyssVfxBudgetStats UAbyssVfxSystem::GetBudgetStats() const
{
	FAbyssVfxBudgetStats Stats;
	Stats.LiveParticles = Particles.Num();
	Stats.MaxParticles = MaxParticles;
	Stats.LoopCeiling = LoopCeiling;
	Stats.LoopCullRadiusCm = LoopCullRadiusCm;
	Stats.LoopFrequencyMultiplier = LoopFrequencyMultiplier;
	Stats.bThemedZone = bThemedZone;
	Stats.PeakLiveParticles = PeakLiveParticles;
	for (const FEmitter& Emitter : Emitters)
	{
		Stats.ContinuousEmitters += Emitter.bContinuous && !Emitter.bStopped ? 1 : 0;
	}
	Stats.LoopsCulled = LoopsCulledLastFrame;
	Stats.LoopSpawnsDropped = LoopSpawnsDropped;
	Stats.BurstSpawnsDropped = BurstSpawnsDropped;
	return Stats;
}

FString UAbyssVfxSystem::DescribeBudget() const
{
	const FAbyssVfxBudgetStats Stats = GetBudgetStats();
	return FString::Printf(TEXT("VFX budget: %d live (peak %d) of %d, loop ceiling %d, %s, loop frequency x%.2f, %d loops (%d culled), ")
		TEXT("dropped since the zone build: %d loop spawns, %d burst spawns"),
		Stats.LiveParticles, Stats.PeakLiveParticles, Stats.MaxParticles, Stats.LoopCeiling,
		Stats.LoopCullRadiusCm > 0.f ? *FString::Printf(TEXT("loops culled beyond %.0f cm"), Stats.LoopCullRadiusCm) : TEXT("no culling"),
		Stats.LoopFrequencyMultiplier, Stats.ContinuousEmitters, Stats.LoopsCulled, Stats.LoopSpawnsDropped, Stats.BurstSpawnsDropped);
}

void UAbyssVfxSystem::ClearAll()
{
	Emitters.Reset();
	Particles.Reset();
	Lights.Reset();
	Projectiles.Reset();
	GroundEffects.Reset();
	StatusLoops.Reset();
	Anchors.Reset();
	FreeAnchors.Reset();
	PortalHandle = 0;
	TrailSamples.Reset();
	HeroHaloHandle = 0;
	HeroHaloActor.Reset();
	ResonanceAuraHandle = 0;
	ResonanceAuraActor.Reset();
	HitBursts.Reset();
	LiveSmokeParticles = 0;
	bLightScaleKnown = false;
	MoodLightScale = -1.f;   // the world builder pushes the next zone's mood scale every frame
	// The toon light slots are rewritten (to 0 when no light is left) on the next tick.
	LightSlotRefreshSec = 0.f;
	bLightSlotsClear = false;
	if (DynamicLightPool.IsValid())
	{
		DynamicLightPool->Clear(DynamicPointLights);
	}
	ActiveDebris.Reset();
	for (FDebrisPool& Pool : DebrisPools)
	{
		UInstancedStaticMeshComponent* Comp = DebrisIsmComponents.IsValidIndex(Pool.ComponentIndex)
			? DebrisIsmComponents[Pool.ComponentIndex].Get() : nullptr;
		if (Comp != nullptr && Pool.Capacity > 0)
		{
			Pool.Transforms.Init(AbyssVfxSystemPrivate::HiddenTransform(), Pool.Capacity);
			Comp->BatchUpdateInstancesTransforms(0, Pool.Transforms, /*bWorldSpace*/ false,
				/*bMarkRenderStateDirty*/ false, /*bTeleport*/ true);
			AbyssWorldUtil::MarkInstancesDirty(*Comp);
			Comp->SetVisibility(false);
		}
		Pool.UsedLastFrame = 0;
		Pool.Transforms.Reset();
	}
	if (IsValid(HeroWeaponTrailComp))
	{
		HeroWeaponTrailComp->Deactivate();
		HeroWeaponTrailComp->DestroyComponent();
	}
	HeroWeaponTrailComp = nullptr;
	ActiveHeroWeaponTrailName = NAME_None;
	// Hide every instance right away (the next Render would do it too, but a zone teardown may not render again).
	for (FPool& Pool : Pools)
	{
		UInstancedStaticMeshComponent* Component = PoolComponents.IsValidIndex(Pool.Component) ? PoolComponents[Pool.Component].Get() : nullptr;
		if (Component != nullptr && Pool.Capacity > 0)
		{
			Pool.Transforms.Init(AbyssVfxSystemPrivate::HiddenTransform(), Pool.Capacity);
			// No proxy recreation: the ISM's instance data manager (5.4+) sends the changed instances as an incremental
			// update at the end of the frame (MarkRenderInstancesDirty is the explicit, lightweight request for it).
			Component->BatchUpdateInstancesTransforms(0, Pool.Transforms, /*bWorldSpace*/ false, /*bMarkRenderStateDirty*/ false,
				/*bTeleport*/ true);
			AbyssWorldUtil::MarkInstancesDirty(*Component);
		}
		Pool.UsedLastFrame = 0;
	}
}

// =====================================================================================================================
// Renderer resources
// =====================================================================================================================

bool UAbyssVfxSystem::EnsureRenderer()
{
	if (bRendererResolved)
	{
		return bRendererAvailable;
	}
	UWorld* OwningWorld = GetWorld();
	UAbyssAssetLibrary* Assets = UAbyssAssetLibrary::Get(this);
	if (OwningWorld == nullptr || Assets == nullptr || !OwningWorld->HasBegunPlay())
	{
		return false;   // try again later (assets / world not ready)
	}
	bRendererResolved = true;

	static const TCHAR* const MeshFolders[] = { TEXT("FX"), TEXT("FX/Meshes") };
	QuadMesh = Cast<UStaticMesh>(Assets->LoadFromFolders(MeshFolders, FName(TEXT("SM_FX_Quad")), UStaticMesh::StaticClass()));
	if (QuadMesh == nullptr)
	{
		// Editor / uncooked fallback: the engine plane has the same layout (100 x 100 uu, XY plane, normal +Z).
		QuadMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	}
	AdditiveMaterial = Assets->LoadMaterial(TEXT("M_AF_FX_Additive"));
	TranslucentMaterial = Assets->LoadMaterial(TEXT("M_AF_FX_Translucent"));
	MeshMaterial = Assets->LoadMaterial(TEXT("M_AF_FX_Mesh"));
	FallbackSprite = Assets->LoadFxTexture(FName(TEXT("Glow")));
	if (QuadMesh == nullptr || AdditiveMaterial == nullptr)
	{
		UE_LOG(LogAbyss, Error, TEXT("VFX disabled: SM_FX_Quad / M_AF_FX_Additive missing (run Scripts/build_content.py)"));
		bRendererAvailable = false;
		return false;
	}
	if (TranslucentMaterial == nullptr)
	{
		TranslucentMaterial = AdditiveMaterial;
	}

	FActorSpawnParameters Params;
	Params.Name = MakeUniqueObjectName(OwningWorld->PersistentLevel.Get(), AActor::StaticClass(), FName(TEXT("AbyssVfx")));
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	RenderActor = OwningWorld->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
	if (RenderActor == nullptr)
	{
		bRendererAvailable = false;
		return false;
	}
	USceneComponent* Root = NewObject<USceneComponent>(RenderActor, TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	RenderActor->SetRootComponent(Root);
	Root->RegisterComponent();
	bRendererAvailable = true;
	return true;
}

int32 UAbyssVfxSystem::FindOrCreatePool(const FAbyssVfxLayer& Layer)
{
	UAbyssAssetLibrary* Assets = UAbyssAssetLibrary::Get(this);
	if (!EnsureRenderer() || Assets == nullptr)
	{
		return INDEX_NONE;
	}
	// Autotest: a pool created on the spawn path (a load, a material instance, a registered component: audit M8).
	// Cancelled on a lookup that finds its pool.
	AbyssPerfProbe::FScope ProbeScope(AbyssPerfProbe::ECounter::VfxPoolCreations);

	// Mesh layers: one pool per mesh (its own materials, or M_AF_FX_Mesh when it exists). Missing mesh -> sprite.
	if (!Layer.Mesh.IsNone())
	{
		const FName Key = AbyssVfxSystemPrivate::MakeId(TEXT("M:"), Layer.Mesh);
		if (const int32* Found = PoolIndexByKey.Find(Key))
		{
			ProbeScope.Cancel();
			return *Found;
		}
		if (UStaticMesh* Mesh = Assets->LoadStaticMeshByName(Layer.Mesh))
		{
			UInstancedStaticMeshComponent* Component = NewObject<UInstancedStaticMeshComponent>(RenderActor, NAME_None, RF_Transient);
			Component->SetStaticMesh(Mesh);
			Component->SetMobility(EComponentMobility::Movable);
			Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Component->SetGenerateOverlapEvents(false);
			Component->SetCanEverAffectNavigation(false);
			Component->SetCastShadow(false);
			Component->SetNumCustomDataFloats(AbyssVfxIcd::Count);
			if (MeshMaterial != nullptr)
			{
				for (int32 Slot = 0; Slot < Component->GetNumMaterials(); ++Slot)
				{
					Component->SetMaterial(Slot, MeshMaterial);
				}
			}
			Component->SetupAttachment(RenderActor->GetRootComponent());
			Component->RegisterComponent();
			FPool& Pool = Pools.AddDefaulted_GetRef();
			Pool.Key = Key;
			Pool.bMesh = true;
			Pool.Blend = EAbyssVfxBlend::Translucent;
			Pool.Component = PoolComponents.Add(Component);
			// A recipe's sizeCm scales the mesh's boundsDiameterCm = the diagonal of its bounding box (fxkit.manifest_entry,
			// fx_recipes.MESH_DIAMETER, the previews' MESH_D), not the engine's bounding sphere: that sphere is centred on
			// the box and only reaches the farthest vertex, so for flat meshes (coins, hex plates, rings, novas) it is up
			// to 1.41x smaller and every one of them was drawn up to 1.41x too big (the reward.gold coins at ~31 cm).
			Pool.MeshDiameterCm = FMath::Max(1.f, static_cast<float>(Mesh->GetBounds().BoxExtent.Size() * 2.0));
			const int32 Index = Pools.Num() - 1;
			PoolIndexByKey.Add(Key, Index);
			return Index;
		}
		PoolIndexByKey.Add(Key, INDEX_NONE);   // remember the miss; the caller falls back to the sprite
	}

	const bool bTranslucent = Layer.Blend == EAbyssVfxBlend::Translucent;
	const FName Key = AbyssVfxSystemPrivate::MakeId(bTranslucent ? TEXT("T:") : TEXT("A:"), Layer.Sprite);
	if (const int32* Found = PoolIndexByKey.Find(Key))
	{
		ProbeScope.Cancel();
		return *Found;
	}
	UTexture* Sprite = Assets->LoadFxTexture(Layer.Sprite);
	if (Sprite == nullptr)
	{
		Sprite = FallbackSprite;
	}
	UMaterialInterface* Base = bTranslucent ? TranslucentMaterial.Get() : AdditiveMaterial.Get();
	UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Base, this);
	if (Sprite != nullptr)
	{
		Material->SetTextureParameterValue(FName(TEXT("Sprite")), Sprite);
	}
	Material->SetScalarParameterValue(FName(TEXT("Cells")), static_cast<float>(Library.GetSpriteCells(Layer.Sprite)));
	PoolMaterials.Add(Material);

	UInstancedStaticMeshComponent* Component = NewObject<UInstancedStaticMeshComponent>(RenderActor, NAME_None, RF_Transient);
	Component->SetStaticMesh(QuadMesh);
	Component->SetMobility(EComponentMobility::Movable);
	Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Component->SetGenerateOverlapEvents(false);
	Component->SetCanEverAffectNavigation(false);
	Component->SetCastShadow(false);
	Component->SetNumCustomDataFloats(AbyssVfxIcd::Count);
	Component->SetMaterial(0, Material);
	// Ground layers (decals, rings) under the upright ones; translucent bodies under additive glows.
	Component->SetTranslucentSortPriority(bTranslucent ? 1 : 2);
	Component->SetupAttachment(RenderActor->GetRootComponent());
	Component->RegisterComponent();

	FPool& Pool = Pools.AddDefaulted_GetRef();
	Pool.Key = Key;
	Pool.bMesh = false;
	Pool.Blend = Layer.Blend;
	Pool.bSmoke = Layer.Sprite == FName(TEXT("Smoke")) || Layer.Sprite == FName(TEXT("Dust"));
	Pool.Component = PoolComponents.Add(Component);
	const int32 Index = Pools.Num() - 1;
	PoolIndexByKey.Add(Key, Index);
	return Index;
}

// =====================================================================================================================
// Anchors
// =====================================================================================================================

FVector UAbyssVfxSystem::ResolveActorAnchor(const AActor* Actor, EAbyssVfxHeight Height, float CustomCm)
{
	using namespace AbyssVfxSystemPrivate;
	if (Actor == nullptr)
	{
		return FVector::ZeroVector;
	}
	if (Height == EAbyssVfxHeight::Ground || Height == EAbyssVfxHeight::Custom)
	{
		// Props: their effect origin (ground loot: the pickup mesh's `beam` socket, DECISIONS R17).
		const AAbyssPropActor* Prop = Cast<AAbyssPropActor>(Actor);
		const FVector Ground = Prop != nullptr ? Prop->GetEffectOrigin() : Actor->GetActorLocation();
		return Ground + FVector(0.0, 0.0, Height == EAbyssVfxHeight::Custom ? CustomCm : 0.0);
	}
	if (const AAbyssCharacterActor* Character = Cast<AAbyssCharacterActor>(Actor))
	{
		return Character->GetAnchorLocation(ToAnchor(Height));
	}
	if (const AAbyssPropActor* Prop = Cast<AAbyssPropActor>(Actor))
	{
		return Prop->GetAnchorLocation(ToAnchor(Height));
	}
	return Actor->GetActorLocation() + FVector(0.0, 0.0, DefaultHeight(Height, CustomCm));
}

int32 UAbyssVfxSystem::AddAnchor(AActor* Actor, EAbyssVfxHeight Height, float HeightCm, const FVector& Fixed, uint32 ProjectileId)
{
	int32 Index = INDEX_NONE;
	if (FreeAnchors.Num() > 0)
	{
		Index = FreeAnchors.Pop(EAllowShrinking::No);
	}
	else
	{
		Index = Anchors.AddDefaulted();
	}
	FAnchor& Anchor = Anchors[Index];
	Anchor = FAnchor();
	Anchor.Actor = Actor;
	Anchor.Height = Height;
	Anchor.HeightCm = HeightCm;
	Anchor.Fixed = Fixed;
	Anchor.ProjectileId = ProjectileId;
	Anchor.bInUse = true;
	Anchor.Current = AnchorPosition(Index);
	return Index;
}

FVector UAbyssVfxSystem::AnchorPosition(int32 AnchorIndex) const
{
	using namespace AbyssVfxSystemPrivate;
	if (!Anchors.IsValidIndex(AnchorIndex))
	{
		return FVector::ZeroVector;
	}
	const FAnchor& Anchor = Anchors[AnchorIndex];
	if (const AActor* Actor = Anchor.Actor.Get())
	{
		return ResolveActorAnchor(Actor, Anchor.Height, Anchor.HeightCm);
	}
	if (Anchor.ProjectileId != 0)
	{
		return Anchor.Fixed;   // moved by UpdateProjectiles
	}
	return Anchor.Fixed + FVector(0.0, 0.0, DefaultHeight(Anchor.Height, Anchor.HeightCm));
}

void UAbyssVfxSystem::UpdateAnchors()
{
	for (int32 Index = 0; Index < Anchors.Num(); ++Index)
	{
		FAnchor& Anchor = Anchors[Index];
		if (!Anchor.bInUse)
		{
			continue;
		}
		if (Anchor.Actor.IsValid() || Anchor.ProjectileId != 0)
		{
			Anchor.Current = AnchorPosition(Index);
		}
		else if (!Anchor.Actor.IsExplicitlyNull())
		{
			// The actor is gone: freeze at its last position.
			Anchor.Actor.Reset();
			Anchor.Fixed = Anchor.Current;
			Anchor.Height = EAbyssVfxHeight::Ground;
		}
		else
		{
			Anchor.Current = AnchorPosition(Index);
		}
	}
}

void UAbyssVfxSystem::SweepAnchors()
{
	for (FAnchor& Anchor : Anchors)
	{
		Anchor.bMarked = false;
	}
	auto Mark = [this](int32 Index)
	{
		if (Anchors.IsValidIndex(Index))
		{
			Anchors[Index].bMarked = true;
		}
	};
	for (const FEmitter& Emitter : Emitters)
	{
		Mark(Emitter.SpawnAnchor);
		Mark(Emitter.BeamEndAnchor);
	}
	for (const FParticle& Particle : Particles)
	{
		Mark(Particle.Anchor);
		Mark(Particle.BeamEnd);
	}
	for (const FLight& Light : Lights)
	{
		Mark(Light.Anchor);
	}
	for (const TPair<uint32, FProjectile>& Pair : Projectiles)
	{
		Mark(Pair.Value.Anchor);
	}
	for (int32 Index = 0; Index < Anchors.Num(); ++Index)
	{
		FAnchor& Anchor = Anchors[Index];
		if (Anchor.bInUse && !Anchor.bMarked)
		{
			Anchor.bInUse = false;
			Anchor.Actor.Reset();
			FreeAnchors.Add(Index);
		}
	}
}

// =====================================================================================================================
// Playing
// =====================================================================================================================

FAbyssVfxPalette UAbyssVfxSystem::ResolvePalette(const FAbyssVfxRecipe& Recipe, const FAbyssVfxContext& Context) const
{
	static const FName Event(TEXT("event"));
	static const FName Element(TEXT("element"));
	if (Recipe.Palette == Element)
	{
		if (Context.bHasElement)
		{
			return Library.ElementPalette(Context.Element);
		}
		return Context.bHasColor ? FAbyssVfxPalette::FromColor(Context.Color) : Library.ElementPalette(abyss::DamageType::Physical);
	}
	if (Recipe.Palette != Event)
	{
		if (const FAbyssVfxPalette* Named = Library.FindPalette(Recipe.Palette))
		{
			return *Named;
		}
	}
	if (Context.bHasColor)
	{
		return FAbyssVfxPalette::FromColor(Context.Color);
	}
	return Context.bHasElement ? Library.ElementPalette(Context.Element) : Library.ElementPalette(abyss::DamageType::Physical);
}

int32 UAbyssVfxSystem::Play(FName RecipeId, const FAbyssVfxContext& Context)
{
	const FAbyssVfxRecipe* Recipe = Library.Find(RecipeId);
	return Recipe != nullptr ? PlayRecipe(*Recipe, Context) : 0;
}

int32 UAbyssVfxSystem::PlayRuntimeRecipe(FName Id, std::string_view RecipeJson, const FAbyssVfxContext& Context)
{
	if (Id.IsNone())
	{
		return 0;
	}
	TUniquePtr<FAbyssVfxRecipe>* Found = RuntimeRecipes.Find(Id);
	if (Found == nullptr)
	{
		TUniquePtr<FAbyssVfxRecipe> Parsed = MakeUnique<FAbyssVfxRecipe>();
		FString Error;
		if (!Library.ParseRecipeJson(Id, RecipeJson, *Parsed, Error))
		{
			UE_LOG(LogAbyss, Warning, TEXT("VFX runtime recipe '%s' skipped: %s"), *Id.ToString(), *Error);
			Parsed.Reset();
		}
		Found = &RuntimeRecipes.Add(Id, MoveTemp(Parsed));
	}
	return Found->IsValid() ? PlayRecipe(**Found, Context) : 0;
}

int32 UAbyssVfxSystem::PlayRecipe(const FAbyssVfxRecipe& RecipeRef, const FAbyssVfxContext& Context)
{
	const FAbyssVfxRecipe* Recipe = &RecipeRef;
	if (!EnsureRenderer())
	{
		return 0;
	}
	const int32 Handle = NextHandle++;
	if (NextHandle <= 0)
	{
		NextHandle = 1;
	}
	const FAbyssVfxPalette Palette = ResolvePalette(*Recipe, Context);
	AActor* OriginActor = Context.OriginActor.Get();

	for (int32 LayerIndex = 0; LayerIndex < Recipe->Layers.Num(); ++LayerIndex)
	{
		const FAbyssVfxLayer& Layer = Recipe->Layers[LayerIndex];
		if ((Layer.BigFilter > 0 && !Context.bBig) || (Layer.BigFilter < 0 && Context.bBig))
		{
			continue;
		}
		const int32 PointCount = Layer.At == EAbyssVfxAnchor::Points ? Context.Points.Num() : 1;
		for (int32 PointIndex = 0; PointIndex < PointCount; ++PointIndex)
		{
			FEmitter& Emitter = Emitters.AddDefaulted_GetRef();
			Emitter.Handle = Handle;
			Emitter.Recipe = Recipe;
			Emitter.LayerIndex = LayerIndex;
			Emitter.Context = Context;
			Emitter.Palette = Palette;
			Emitter.PointIndex = PointIndex;
			const float Stagger = Layer.StaggerMs >= 0.f ? Layer.StaggerMs : Context.StaggerMs;
			Emitter.StartDelayMs = Layer.DelayMs + Stagger * static_cast<float>(PointIndex);
			Emitter.bContinuous = Layer.Rate > 0.f;
			Emitter.SpawnAnchor = ResolveSpawnAnchor(Emitter, Layer.At, Layer.Height, Layer.HeightCm, PointIndex);
			if (Layer.Orient == EAbyssVfxOrient::Beam)
			{
				// Points beams go from the previous point (the caster's hand for the first) to this one.
				if (Layer.At == EAbyssVfxAnchor::Points)
				{
					Emitter.BeamEndAnchor = Emitter.SpawnAnchor;
					Emitter.SpawnAnchor = PointIndex == 0
						? AddAnchor(OriginActor, EAbyssVfxHeight::Hand, 0.f, Context.Origin)
						: ResolveSpawnAnchor(Emitter, EAbyssVfxAnchor::Points, Layer.Height, Layer.HeightCm, PointIndex - 1);
				}
				else
				{
					Emitter.BeamEndAnchor = ResolveSpawnAnchor(Emitter, Layer.BeamTo, Layer.BeamToHeight, 0.f, PointIndex);
				}
			}
		}
	}

	if (Recipe->LightRadiusCm > 0.f && Recipe->LightAlpha > 0.f)
	{
		// A context with its own light spot (U6: a lamp's pool under socket `light`) anchors the light there, not on Origin.
		const int32 LightAnchor = Context.bHasLightSpot
			? AddAnchor(nullptr, EAbyssVfxHeight::Ground, 0.f, Context.LightSpot)
			: AddAnchor(OriginActor, EAbyssVfxHeight::Ground, 0.f, Context.Origin);
		StartLight(Handle, *Recipe, LightAnchor, Palette, Context);
	}
	if (Recipe->ShakeMs > 0.f && Recipe->ShakeIntensity > 0.f)
	{
		RequestShake(Recipe->ShakeMs, Recipe->ShakeIntensity);
	}
	return Handle;
}

int32 UAbyssVfxSystem::PlayFirst(TConstArrayView<FName> RecipeIds, const FAbyssVfxContext& Context)
{
	for (const FName Id : RecipeIds)
	{
		if (Library.Find(Id) != nullptr)
		{
			return Play(Id, Context);
		}
	}
	return 0;
}

void UAbyssVfxSystem::Stop(int32 Handle, bool bKillParticles)
{
	if (Handle == 0)
	{
		return;
	}
	for (FEmitter& Emitter : Emitters)
	{
		if (Emitter.Handle == Handle)
		{
			Emitter.bStopped = true;
		}
	}
	Lights.RemoveAllSwap([Handle](const FLight& Light) { return Light.Handle == Handle; });
	if (bKillParticles)
	{
		Particles.RemoveAllSwap([Handle](const FParticle& Particle) { return Particle.Handle == Handle; });
	}
}

bool UAbyssVfxSystem::IsPlaying(int32 Handle) const
{
	if (Handle == 0)
	{
		return false;
	}
	for (const FEmitter& Emitter : Emitters)
	{
		if (Emitter.Handle == Handle && !Emitter.bStopped)
		{
			return true;
		}
	}
	for (const FLight& Light : Lights)
	{
		if (Light.Handle == Handle)
		{
			return true;
		}
	}
	return false;
}

void UAbyssVfxSystem::SetHandleOrigin(int32 Handle, const FVector& Origin)
{
	for (FEmitter& Emitter : Emitters)
	{
		if (Emitter.Handle == Handle && Anchors.IsValidIndex(Emitter.SpawnAnchor) && !Anchors[Emitter.SpawnAnchor].Actor.IsValid())
		{
			Anchors[Emitter.SpawnAnchor].Fixed = Origin;
		}
	}
	for (FLight& Light : Lights)
	{
		if (Light.Handle == Handle && Anchors.IsValidIndex(Light.Anchor) && !Anchors[Light.Anchor].Actor.IsValid())
		{
			Anchors[Light.Anchor].Fixed = Origin;
		}
	}
}

void UAbyssVfxSystem::SetHandleRadius(int32 Handle, float RadiusCm)
{
	if (Handle == 0)
	{
		return;
	}
	for (FEmitter& Emitter : Emitters)
	{
		if (Emitter.Handle == Handle)
		{
			Emitter.Context.RadiusCm = FMath::Max(1.f, RadiusCm);   // read by SpawnFromEmitter at every spawn
		}
	}
}

void UAbyssVfxSystem::SetHandleBlow(int32 Handle, const FVector2D& Blow)
{
	if (Handle == 0 || Blow.IsNearlyZero())
	{
		return;
	}
	const FVector2D Unit = Blow.GetSafeNormal();
	for (FEmitter& Emitter : Emitters)
	{
		if (Emitter.Handle == Handle)
		{
			Emitter.Context.Blow = Unit;   // read by SpawnFromEmitter at every spawn (the anchor frame of new particles)
		}
	}
}

void UAbyssVfxSystem::PlayNotify(AActor* Actor, FName NotifyName)
{
	if (Actor == nullptr || NotifyName.IsNone())
	{
		return;
	}
	const FName Ids[] = {
		AbyssVfxSystemPrivate::MakeId(TEXT("notify."), NotifyName),
		AbyssVfxSystemPrivate::MakeId(TEXT("npc."), NotifyName),
	};
	FAbyssVfxContext Context;
	Context.Origin = Actor->GetActorLocation();
	Context.Target = Context.Origin;
	Context.Point = Context.Origin;
	Context.OriginActor = Actor;
	Context.TargetActor = Actor;
	const FVector Forward = Actor->GetActorForwardVector();
	Context.Blow = FVector2D(Forward.X, Forward.Y).GetSafeNormal();
	PlayFirst(Ids, Context);
}

void UAbyssVfxSystem::StartLight(int32 Handle, const FAbyssVfxRecipe& Recipe, int32 Anchor, const FAbyssVfxPalette& Palette,
	const FAbyssVfxContext& Context)
{
	FLight& Light = Lights.AddDefaulted_GetRef();
	Light.Handle = Handle;
	Light.Anchor = Anchor;
	Light.RadiusCm = Recipe.LightRadiusCm;
	Light.Alpha = Recipe.LightAlpha;
	Light.bFlicker = Recipe.bLightFlicker;
	Light.bPersistent = Recipe.Layers.Num() == 0;
	Light.Seed = Random.FRandRange(0.f, 1000.f);
	Light.Color = Context.bHasColor ? Context.Color : Palette.Mid;
	Light.HeightCm = Recipe.LightHeightCm;
	if (Context.bHasLightSpot)
	{
		Light.HeightCm = FMath::Max(0.f, Context.LightHeightCm);
	}
	if (Context.LightRadiusCm > 0.f)
	{
		Light.RadiusCm = Context.LightRadiusCm;
	}
	if (Context.bHasLightColor)
	{
		Light.Color = Context.LightColor;
	}
}

void UAbyssVfxSystem::RequestShake(float DurationMs, float Intensity)
{
	if (RealClockSec - LastShakeRealSec < AbyssVfxSystemPrivate::ShakeThrottleSec)
	{
		return;
	}
	LastShakeRealSec = RealClockSec;
	OnShake.Broadcast(DurationMs, Intensity);
}

int32 UAbyssVfxSystem::ResolveSpawnAnchor(const FEmitter& Emitter, EAbyssVfxAnchor At, EAbyssVfxHeight Height, float HeightCm,
	int32 PointIndex)
{
	const FAbyssVfxContext& Context = Emitter.Context;
	switch (At)
	{
	case EAbyssVfxAnchor::Origin:
		return AddAnchor(Context.OriginActor.Get(), Height, HeightCm, Context.Origin);
	case EAbyssVfxAnchor::Target:
		return AddAnchor(Context.TargetActor.Get(), Height, HeightCm, Context.Target);
	case EAbyssVfxAnchor::Point:
	{
		// A hit point next to the target actor uses the actor's sockets (chest of the monster that was hit).
		AActor* Near = Context.TargetActor.Get();
		if (Near != nullptr && FVector::DistSquared2D(Near->GetActorLocation(), Context.Point) > 150.0 * 150.0)
		{
			Near = nullptr;
		}
		return AddAnchor(Height == EAbyssVfxHeight::Ground || Height == EAbyssVfxHeight::Custom ? nullptr : Near, Height, HeightCm,
			Context.Point);
	}
	case EAbyssVfxAnchor::Points:
	{
		const FVector P = Context.Points.IsValidIndex(PointIndex) ? Context.Points[PointIndex] : Context.Point;
		// C14: a point on a monster (pointTargets) follows it - the chain link (and its beam end) lands on that body when
		// its stagger comes, wherever it stepped since the release; a ground point stays put.
		AActor* PointActor = Context.PointActors.IsValidIndex(PointIndex) ? Context.PointActors[PointIndex].Get() : nullptr;
		return AddAnchor(PointActor, Height, HeightCm, P);
	}
	case EAbyssVfxAnchor::Path:
		return AddAnchor(nullptr, Height, HeightCm, Context.Origin);   // per-particle lerp origin -> target
	case EAbyssVfxAnchor::Camera:
		return AddAnchor(nullptr, Height, HeightCm, CameraFocus);
	}
	return AddAnchor(nullptr, Height, HeightCm, Context.Origin);
}

// =====================================================================================================================
// Emission
// =====================================================================================================================

void UAbyssVfxSystem::UpdateEmitters(float DeltaMs)
{
	using namespace AbyssVfxSystemPrivate;
	static const FName SmokeSprite(TEXT("Smoke"));
	static const FName DustSprite(TEXT("Dust"));
	// DECISIONS R20: above the live smoke cap new smoke / dust layers spawn at half count (bursts) / half rate (loops).
	const bool bSmokeCrowded = LiveSmokeParticles > SmokeDensityCap;
	LoopsCulledLastFrame = 0;
	for (int32 Index = 0; Index < Emitters.Num();)
	{
		FEmitter& Emitter = Emitters[Index];
		const FAbyssVfxLayer& Layer = Emitter.Recipe->Layers[Emitter.LayerIndex];
		const float SmokeScale = bSmokeCrowded && Layer.Mesh.IsNone() && (Layer.Sprite == SmokeSprite || Layer.Sprite == DustSprite)
			? 0.5f : 1.f;
		Emitter.ElapsedMs += DeltaMs;
		const float Active = Emitter.ElapsedMs - Emitter.StartDelayMs;
		bool bDone = false;
		if (Active >= 0.f)
		{
			if (!Emitter.bContinuous)
			{
				if (!Emitter.bBurstDone && !Emitter.bStopped)
				{
					float Count = Layer.bCountFromContext ? static_cast<float>(Emitter.Context.SparkCount)
														  : Layer.Count.Sample(Random);
					Count *= Emitter.Context.CountScale * SmokeScale;
					if (Layer.bCountByRadius)
					{
						Count *= FMath::Max(1.f, Emitter.Context.RadiusCm / 100.f);
					}
					SpawnFromEmitter(Emitter, FMath::Max(0, FMath::RoundToInt32(Count)));
					Emitter.bBurstDone = true;
				}
				bDone = true;
			}
			else
			{
				const bool bExpired = Layer.DurationMs >= 0.f && Active >= Layer.DurationMs;
				if (Emitter.bStopped || bExpired)
				{
					bDone = true;
				}
				else if (LoopCullRadiusCm > 0.f && Anchors.IsValidIndex(Emitter.SpawnAnchor)
					&& !AbyssVfxBudgetRules::LoopInRange(static_cast<double>(LoopCullRadiusCm),
						FVector::DistSquared2D(Anchors[Emitter.SpawnAnchor].Current, CameraFocus)))
				{
					// 2G review X4: a themed zone's loop out of every view (beyond the cull radius) spawns nothing; no backlog
					// builds up for its return.
					Emitter.SpawnAccumulator = 0.f;
					++LoopsCulledLastFrame;
				}
				else
				{
					// Web: emission interval x quality multiplier -> rate / multiplier (a themed zone's mobile floor: X4).
					const float Multiplier = LoopFrequencyMultiplier;
					const float Rate = Layer.Rate / Multiplier * SmokeScale;
					Emitter.SpawnAccumulator += FMath::Min(DeltaMs, AbyssVfxSystemPrivate::MaxEmitterBacklogMs) * Rate / 1000.f;
					const int32 Count = FMath::FloorToInt32(Emitter.SpawnAccumulator);
					if (Count > 0)
					{
						Emitter.SpawnAccumulator -= static_cast<float>(Count);
						SpawnFromEmitter(Emitter, Count);
					}
				}
			}
		}
		else if (Emitter.bStopped && Emitter.bContinuous)
		{
			bDone = true;
		}
		if (bDone)
		{
			Emitters.RemoveAtSwap(Index, 1, EAllowShrinking::No);
		}
		else
		{
			++Index;
		}
	}
}

void UAbyssVfxSystem::SpawnFromEmitter(FEmitter& Emitter, int32 Count)
{
	const FAbyssVfxLayer& Layer = Emitter.Recipe->Layers[Emitter.LayerIndex];
	float UnitScale = 1.f;
	switch (Layer.Unit)
	{
	case EAbyssVfxUnit::Ring: UnitScale = Emitter.Context.RingRadiusCm; break;
	case EAbyssVfxUnit::Radius: UnitScale = Emitter.Context.RadiusCm; break;
	case EAbyssVfxUnit::Cm: break;
	}
	Emitter.FanCount = Emitter.bContinuous ? 0 : Count;   // `fan` bursts: particle i of N
	// 2G review X4: a themed zone's loops stop at their ceiling, so a burst always finds room (elsewhere both are the cap).
	const int32 Limit = Emitter.bContinuous ? LoopCeiling : MaxParticles;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		if (Particles.Num() >= Limit)
		{
			int32& Dropped = Emitter.bContinuous ? LoopSpawnsDropped : BurstSpawnsDropped;
			Dropped += Count - Index;
			break;
		}
		SpawnParticle(Emitter, Layer, UnitScale);
	}
	PeakLiveParticles = FMath::Max(PeakLiveParticles, Particles.Num());
}

void UAbyssVfxSystem::SpawnParticle(FEmitter& Emitter, const FAbyssVfxLayer& Layer, float UnitScale)
{
	using namespace AbyssVfxSystemPrivate;
	int32 PoolIndex = FindOrCreatePool(Layer);
	bool bMesh = PoolIndex != INDEX_NONE && Pools[PoolIndex].bMesh;
	if (PoolIndex == INDEX_NONE && !Layer.Mesh.IsNone())
	{
		// Missing FX mesh: draw the layer's sprite instead.
		FAbyssVfxLayer SpriteLayer = Layer;
		SpriteLayer.Mesh = NAME_None;
		PoolIndex = FindOrCreatePool(SpriteLayer);
		bMesh = false;
	}
	if (PoolIndex == INDEX_NONE)
	{
		return;
	}
	const FAbyssVfxContext& Context = Emitter.Context;
	const uint32 Serial = Emitter.SpawnCounter++;

	FParticle& P = Particles.AddDefaulted_GetRef();
	P.Pool = PoolIndex;
	P.Handle = Emitter.Handle;
	P.bMesh = bMesh;
	P.MeshDiameterCm = bMesh ? Pools[PoolIndex].MeshDiameterCm : 100.f;
	P.Orient = Layer.Orient;
	P.LifeMs = FMath::Max(1.f, Layer.LifeMs.Sample(Random));
	P.Size0 = FMath::Max(0.1f, Layer.SizeCm.Sample(Random) * UnitScale);
	P.Size1 = P.Size0 * Layer.Grow;
	P.SizePow = Layer.SizePow;
	P.Aspect = Layer.Aspect;
	P.Stretch = Layer.StretchPerSpeed;
	P.Alpha0 = Layer.Alpha0;
	P.Alpha1 = Layer.Alpha1;
	P.FadeIn = Layer.FadeIn;
	P.AlphaPow = Layer.AlphaPow;
	P.Flicker = Layer.Flicker;
	P.Gravity = Layer.GravityCmS2;
	P.Drag = Layer.Drag;
	P.SpinDegS = Layer.SpinDegS.Sample(Random);
	P.RotationDeg = Layer.RotationDeg.Sample(Random);
	P.Variant = Layer.RandomVariants > 1 ? static_cast<float>(Random.RandHelper(Layer.RandomVariants)) : static_cast<float>(Layer.Variant);

	// Colour (+ alternate every Nth), HDR intensity.
	const bool bAlt = Layer.AltEvery > 0 && (Serial % static_cast<uint32>(Layer.AltEvery)) == static_cast<uint32>(Layer.AltEvery - 1);
	const EAbyssVfxColor Source = bAlt ? Layer.AltColorSource : Layer.ColorSource;
	FLinearColor Color = Source == EAbyssVfxColor::Fixed ? (bAlt ? Layer.AltColor : Layer.Color)
														 : Emitter.Palette.Get(Source, Context.Color, Context.bHasColor);
	Color *= Layer.Intensity;
	Color.A = 1.f;
	P.Color = Color;

	// Frame of the anchor: X along the blow, Y right, Z up.
	FVector2D Blow = Context.Blow.IsNearlyZero() ? FVector2D(1.0, 0.0) : Context.Blow.GetSafeNormal();
	const FVector Forward(Blow.X, Blow.Y, 0.0);
	const FVector Right(-Blow.Y, Blow.X, 0.0);
	if (Layer.bAlignToBlow)
	{
		// Texture "up" along the blow: ground quads rotate in the plane, billboards by the screen angle of the blow.
		if (P.Orient == EAbyssVfxOrient::Ground)
		{
			P.RotationDeg += FMath::RadiansToDegrees(FMath::Atan2(-Blow.X, Blow.Y));
		}
		else
		{
			// Screen direction of the blow (s_x, s_y): texture up = (-sin r, cos r) on screen -> r = atan2(-s_x, s_y).
			const float ScreenX = static_cast<float>(FVector::DotProduct(Forward, CameraRight));
			const float ScreenY = static_cast<float>(FVector::DotProduct(Forward, CameraUp));
			P.RotationDeg += FMath::RadiansToDegrees(FMath::Atan2(-ScreenX, ScreenY));
		}
	}

	// Spawn point.
	FVector AnchorPos = AnchorPosition(Emitter.SpawnAnchor);
	if (Layer.At == EAbyssVfxAnchor::Path)
	{
		const FVector Start = Context.OriginActor.IsValid()
			? ResolveActorAnchor(Context.OriginActor.Get(), Layer.Height, Layer.HeightCm)
			: Context.Origin + FVector(0.0, 0.0, DefaultHeight(Layer.Height, Layer.HeightCm));
		const FVector End = Context.TargetActor.IsValid()
			? ResolveActorAnchor(Context.TargetActor.Get(), Layer.Height, Layer.HeightCm)
			: Context.Target + FVector(0.0, 0.0, DefaultHeight(Layer.Height, Layer.HeightCm));
		AnchorPos = FMath::Lerp(Start, End, Random.FRand());
	}
	FVector Offset = Forward * Layer.OffsetCm.X + Right * Layer.OffsetCm.Y + FVector(0.0, 0.0, Layer.OffsetCm.Z);
	FVector Disc = FVector::ZeroVector;
	const float SpawnRadius = Layer.SpawnRadiusCm * UnitScale;
	if (SpawnRadius > 0.f)
	{
		const float Angle = Random.FRandRange(0.f, 2.f * UE_PI);
		const float Radius = Layer.bSpawnOnRing ? SpawnRadius : SpawnRadius * FMath::Sqrt(Random.FRand());
		Disc = FVector(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius, 0.0);
	}
	if (Layer.SpawnHeightJitterCm > 0.f)
	{
		Disc.Z = Random.FRandRange(-Layer.SpawnHeightJitterCm * 0.5f, Layer.SpawnHeightJitterCm * 0.5f);
	}
	Offset += Disc;

	// Velocity.
	FVector Direction = FVector::UpVector;
	switch (Layer.Dir)
	{
	case EAbyssVfxDir::Random: Direction = ConeDirection(Random, FVector::UpVector, Layer.ConeDeg >= 359.f ? 360.f : Layer.ConeDeg); break;
	case EAbyssVfxDir::Up: Direction = ConeDirection(Random, FVector::UpVector, Layer.ConeDeg >= 359.f ? 0.f : Layer.ConeDeg); break;
	case EAbyssVfxDir::Down: Direction = ConeDirection(Random, -FVector::UpVector, Layer.ConeDeg >= 359.f ? 0.f : Layer.ConeDeg); break;
	case EAbyssVfxDir::Blow:
	case EAbyssVfxDir::Back:
	{
		const FVector2D Axis = Layer.Dir == EAbyssVfxDir::Blow ? Blow : -Blow;
		const float ConeDeg = Layer.ConeDeg >= 359.f ? 0.f : Layer.ConeDeg;
		if (Layer.bFan && Emitter.FanCount > 1)
		{
			// An even fan over the event's cone (the core's multishot cone, C14 (4)), else the layer's.
			const float FanDeg = Context.FanConeDeg > 0.f ? FMath::Min(Context.FanConeDeg, 360.f) : ConeDeg;
			const float Slot = static_cast<float>(Serial % static_cast<uint32>(Emitter.FanCount));
			Direction = FlatYaw(Axis, FanDeg * ((Slot + 0.5f) / static_cast<float>(Emitter.FanCount) - 0.5f));
		}
		else
		{
			Direction = FlatCone(Random, Axis, ConeDeg);
		}
		Direction.Z = Random.FRandRange(-0.15f, 0.35f);
		Direction.Normalize();
		break;
	}
	case EAbyssVfxDir::Out:
	case EAbyssVfxDir::In:
	case EAbyssVfxDir::Tangent:
	{
		FVector2D Radial(Disc.X, Disc.Y);
		if (Radial.IsNearlyZero())
		{
			const float Angle = Random.FRandRange(0.f, 2.f * UE_PI);
			Radial = FVector2D(FMath::Cos(Angle), FMath::Sin(Angle));
		}
		Radial.Normalize();
		if (Layer.Dir == EAbyssVfxDir::In)
		{
			Radial = -Radial;
		}
		else if (Layer.Dir == EAbyssVfxDir::Tangent)
		{
			Radial = FVector2D(-Radial.Y, Radial.X);
		}
		Direction = FlatCone(Random, Radial, Layer.ConeDeg >= 359.f ? 0.f : Layer.ConeDeg);
		break;
	}
	case EAbyssVfxDir::Flat:
	{
		const float Angle = Random.FRandRange(0.f, 2.f * UE_PI);
		Direction = FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.0);
		break;
	}
	}
	P.Velocity = Direction * Layer.SpeedCmS.Sample(Random) + FVector(0.0, 0.0, Layer.UpCmS.Sample(Random));
	if (P.Orient == EAbyssVfxOrient::Ground && Layer.Dir == EAbyssVfxDir::Out && !P.Velocity.IsNearlyZero())
	{
		// Ground crescents flying outward (taunt shouts) face their flight.
		P.RotationDeg += FMath::RadiansToDegrees(FMath::Atan2(-P.Velocity.X, P.Velocity.Y));
	}

	// Orbit.
	if (Layer.bOrbit)
	{
		P.bOrbit = true;
		P.OrbitR0 = Layer.OrbitRadius0Cm.Sample(Random) * UnitScale;
		P.OrbitR1 = Layer.OrbitRadius1Cm.Sample(Random) * UnitScale;
		P.OrbitDegS = Layer.OrbitDegS.Sample(Random);
		const float Count = FMath::Max(1.f, Layer.Count.Max);
		P.OrbitAngleDeg = Layer.Rate > 0.f ? Random.FRandRange(0.f, 360.f) : 360.f * static_cast<float>(Serial) / Count;
	}

	// Attached particles store their offset from the anchor; free particles their world position.
	if (Layer.bAttach || P.bOrbit)
	{
		P.Anchor = Emitter.SpawnAnchor;
		P.Position = Offset;
	}
	else
	{
		P.Position = AnchorPos + Offset;
	}
	if (P.Orient == EAbyssVfxOrient::Beam)
	{
		P.Anchor = Emitter.SpawnAnchor;
		P.BeamEnd = Emitter.BeamEndAnchor;
		P.Position = FVector::ZeroVector;
	}
}

// =====================================================================================================================
// Simulation and rendering
// =====================================================================================================================

void UAbyssVfxSystem::UpdateParticles(float DeltaSec)
{
	const float DeltaMs = DeltaSec * 1000.f;
	LiveSmokeParticles = 0;
	for (int32 Index = 0; Index < Particles.Num();)
	{
		FParticle& P = Particles[Index];
		P.AgeMs += DeltaMs;
		if (P.AgeMs >= P.LifeMs)
		{
			Particles.RemoveAtSwap(Index, 1, EAllowShrinking::No);
			continue;
		}
		if (Pools.IsValidIndex(P.Pool) && Pools[P.Pool].bSmoke)
		{
			++LiveSmokeParticles;
		}
		if (P.Drag > 0.f)
		{
			P.Velocity *= FMath::Exp(-P.Drag * DeltaSec);
		}
		P.Velocity.Z -= P.Gravity * DeltaSec;
		P.Position += P.Velocity * DeltaSec;
		P.RotationDeg += P.SpinDegS * DeltaSec;
		if (P.bOrbit)
		{
			P.OrbitAngleDeg += P.OrbitDegS * DeltaSec;
		}
		++Index;
	}
}

void UAbyssVfxSystem::UpdateLights(float DeltaSec)
{
	if (Lights.Num() == 0)
	{
		return;
	}
	// A light lives while its handle still has emitters or particles (light-only recipes: until Stop).
	TSet<int32> LiveHandles;
	for (const FEmitter& Emitter : Emitters)
	{
		LiveHandles.Add(Emitter.Handle);
	}
	for (const FParticle& Particle : Particles)
	{
		LiveHandles.Add(Particle.Handle);
	}
	Lights.RemoveAllSwap([this, &LiveHandles](const FLight& Light)
	{
		if (!Anchors.IsValidIndex(Light.Anchor) || !Anchors[Light.Anchor].bInUse)
		{
			return true;
		}
		return !Light.bPersistent && !LiveHandles.Contains(Light.Handle);
	});
}

void UAbyssVfxSystem::Render()
{
	using namespace AbyssVfxSystemPrivate;
	for (FPool& Pool : Pools)
	{
		Pool.Transforms.Reset();
		Pool.CustomData.Reset();
	}

	auto Emit = [this](int32 PoolIndex, const FTransform& Transform, const FLinearColor& Color, float Alpha, float Variant, float Age)
	{
		FPool& Pool = Pools[PoolIndex];
		Pool.Transforms.Add(Transform);
		Pool.CustomData.Append({ Color.R, Color.G, Color.B, Alpha, Variant, Age });
	};

	for (const FParticle& P : Particles)
	{
		const float T = FMath::Clamp(P.AgeMs / P.LifeMs, 0.f, 1.f);
		const float SizeT = 1.f - FMath::Pow(1.f - T, P.SizePow);
		const float Size = FMath::Lerp(P.Size0, P.Size1, SizeT);
		float Alpha = 0.f;
		if (P.FadeIn > 0.f && T < P.FadeIn)
		{
			Alpha = P.Alpha0 * (T / P.FadeIn);
		}
		else
		{
			const float U = P.FadeIn < 1.f ? (T - P.FadeIn) / (1.f - P.FadeIn) : 1.f;
			Alpha = P.Alpha0 + (P.Alpha1 - P.Alpha0) * FMath::Pow(FMath::Clamp(U, 0.f, 1.f), P.AlphaPow);
		}
		if (P.Flicker > 0.f)
		{
			Alpha *= 1.f - P.Flicker * Random.FRand();
		}
		if (Alpha <= 0.002f || Size <= 0.01f)
		{
			continue;
		}

		FVector Position = P.Position;
		if (P.Anchor != INDEX_NONE && P.Orient != EAbyssVfxOrient::Beam)
		{
			const FVector AnchorPos = Anchors.IsValidIndex(P.Anchor) ? Anchors[P.Anchor].Current : FVector::ZeroVector;
			if (P.bOrbit)
			{
				const float Radius = FMath::Lerp(P.OrbitR0, P.OrbitR1, T);
				const float Angle = FMath::DegreesToRadians(P.OrbitAngleDeg);
				Position = AnchorPos + FVector(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius, 0.0) + P.Position;
			}
			else
			{
				Position = AnchorPos + P.Position;
			}
		}

		const float Rotation = FMath::DegreesToRadians(P.RotationDeg);
		const float Cos = FMath::Cos(Rotation);
		const float Sin = FMath::Sin(Rotation);
		FTransform Transform;
		if (P.bMesh)
		{
			const float Scale = Size / FMath::Max(1.f, P.MeshDiameterCm);
			FQuat Rotator = FQuat::Identity;
			if (P.Orient == EAbyssVfxOrient::Velocity && !P.Velocity.IsNearlyZero())
			{
				Rotator = FRotationMatrix::MakeFromYZ(P.Velocity.GetSafeNormal(), FVector::UpVector).ToQuat();
			}
			else if (P.Orient == EAbyssVfxOrient::Ground || P.Orient == EAbyssVfxOrient::Upright)
			{
				Rotator = FQuat(FVector::UpVector, Rotation);
			}
			else
			{
				Rotator = FRotator(P.RotationDeg * 0.7f, P.RotationDeg, P.RotationDeg * 1.3f).Quaternion();
			}
			Transform = FTransform(Rotator, Position, FVector(Scale));
		}
		else
		{
			const float Height = Size / 100.f;
			const float Width = Size * P.Aspect / 100.f;
			switch (P.Orient)
			{
			case EAbyssVfxOrient::Billboard:
			{
				const FVector X = CameraRight * Cos + CameraUp * Sin;
				const FVector Y = CameraUp * Cos - CameraRight * Sin;
				Transform = AxesTransform(Position, X, Y, Width, Height);
				break;
			}
			case EAbyssVfxOrient::Ground:
			{
				const FVector X(Cos, Sin, 0.0);
				const FVector Y(-Sin, Cos, 0.0);
				Transform = AxesTransform(Position, X, Y, Width, Height);
				break;
			}
			case EAbyssVfxOrient::Upright:
			{
				FVector FlatRight(CameraRight.X, CameraRight.Y, 0.0);
				FlatRight = FlatRight.GetSafeNormal(UE_SMALL_NUMBER, FVector(1.0, 0.0, 0.0));
				const FVector X = FlatRight * Cos + FVector::UpVector * Sin;
				const FVector Y = FVector::UpVector * Cos - FlatRight * Sin;
				// Upright quads stand on their base: shift the centre up by half the height.
				Transform = AxesTransform(Position + Y * (Size * 0.5f), X, Y, Width, Height);
				break;
			}
			case EAbyssVfxOrient::Velocity:
			{
				const float Speed = static_cast<float>(P.Velocity.Size());
				const float ScreenX = static_cast<float>(FVector::DotProduct(P.Velocity, CameraRight));
				const float ScreenY = static_cast<float>(FVector::DotProduct(P.Velocity, CameraUp));
				FVector Y = CameraUp;
				if (FMath::Abs(ScreenX) + FMath::Abs(ScreenY) > UE_KINDA_SMALL_NUMBER)
				{
					Y = (CameraRight * ScreenX + CameraUp * ScreenY).GetSafeNormal();
				}
				const FVector X = FVector::CrossProduct(Y, CameraForward).GetSafeNormal();
				const float Length = (Size + P.Stretch * Speed) / 100.f;
				Transform = AxesTransform(Position, X, Y, Width, Length);
				break;
			}
			case EAbyssVfxOrient::Beam:
			{
				const FVector A = Anchors.IsValidIndex(P.Anchor) ? Anchors[P.Anchor].Current : Position;
				const FVector B = Anchors.IsValidIndex(P.BeamEnd) ? Anchors[P.BeamEnd].Current : A + FVector(0.0, 0.0, 100.0);
				const FVector Span = B - A;
				const float Length = static_cast<float>(Span.Size());
				if (Length < 1.f)
				{
					continue;
				}
				const FVector Y = Span / Length;
				FVector X = FVector::CrossProduct(Y, CameraForward);
				X = X.GetSafeNormal(UE_SMALL_NUMBER, CameraRight);
				Transform = AxesTransform((A + B) * 0.5, X, Y, Size / 100.f, Length / 100.f);
				break;
			}
			}
		}
		Emit(P.Pool, Transform, P.Color, Alpha, P.Variant, T);
	}

	// Hero attachments of the art manifest (visor glow card, weapon trail, cast blade glow).
	RenderHeroFx();

	// Fake light pools (ue58-platform.md 6.2): additive ground glows, nearest to the focus first, capped by the tier.
	if (Lights.Num() > 0)
	{
		FAbyssVfxLayer PoolLayer;
		PoolLayer.Sprite = FName(TEXT("LightPool"));
		const int32 PoolIndex = FindOrCreatePool(PoolLayer);
		if (PoolIndex != INDEX_NONE)
		{
			TArray<int32, TInlineAllocator<64>> Order;
			for (int32 Index = 0; Index < Lights.Num(); ++Index)
			{
				Order.Add(Index);
			}
			const FVector Focus = CameraFocus;
			Order.Sort([this, Focus](int32 A, int32 B)
			{
				return FVector::DistSquared2D(Anchors[Lights[A].Anchor].Current, Focus)
					< FVector::DistSquared2D(Anchors[Lights[B].Anchor].Current, Focus);
			});
			const int32 Limit = FMath::Min(Order.Num(), FMath::Max(1, Quality.MaxDynamicLights));
			for (int32 Rank = 0; Rank < Limit; ++Rank)
			{
				const FLight& Light = Lights[Order[Rank]];
				const float Alpha = LightAlphaNow(Light);
				// 8 cm over the ground like the recipes' ground quads (fx_recipes.ground_lift): the pool sprite draws
				// with M_AF_FX_Additive, whose DepthFade(8 cm) would leave a 2 cm pool at about a third of its strength.
				const FVector Ground = Anchors[Light.Anchor].Current + FVector(0.0, 0.0, 8.0);
				const float Diameter = Light.RadiusCm * 2.f / 100.f;
				// DECISIONS R18: alpha = intensity x the zone's lightScale (the web point-light alpha; plains halo .4 x .12 =
				// .048), no fixed factor - the old x0.5 left the hero's disc ~4x too bright (third playtest).
				Emit(PoolIndex, AxesTransform(Ground, FVector::ForwardVector, FVector::RightVector, Diameter, Diameter),
					Light.Color, FMath::Clamp(Alpha, 0.f, 1.f) * LightScale, 0.f, 0.f);
			}
		}
	}

	// Upload.
	for (FPool& Pool : Pools)
	{
		UInstancedStaticMeshComponent* Component = PoolComponents.IsValidIndex(Pool.Component) ? PoolComponents[Pool.Component].Get() : nullptr;
		if (Component == nullptr)
		{
			continue;
		}
		const int32 Used = Pool.Transforms.Num();
		if (Used == 0 && Pool.UsedLastFrame == 0)
		{
			continue;
		}
		if (Used > Pool.Capacity)
		{
			const int32 Grow = FMath::Max(Used - Pool.Capacity, 16);
			for (int32 Add = 0; Add < Grow; ++Add)
			{
				Component->AddInstance(HiddenTransform(), /*bWorldSpace*/ false);
			}
			Pool.Capacity += Grow;
		}
		const int32 Touched = FMath::Max(Used, Pool.UsedLastFrame);
		Pool.Transforms.Reserve(Touched);
		for (int32 Index = Used; Index < Touched; ++Index)
		{
			Pool.Transforms.Add(HiddenTransform());
			Pool.CustomData.Append({ 0.f, 0.f, 0.f, 0.f, 0.f, 0.f });
		}
		Component->BatchUpdateInstancesTransforms(0, Pool.Transforms, /*bWorldSpace*/ false, /*bMarkRenderStateDirty*/ false,
			/*bTeleport*/ true);
		for (int32 Index = 0; Index < Touched; ++Index)
		{
			Component->SetCustomData(Index, TArrayView<const float>(Pool.CustomData.GetData() + Index * AbyssVfxIcd::Count,
				AbyssVfxIcd::Count), /*bMarkRenderStateDirty*/ false);
		}
		// Incremental instance update (FPrimitiveInstanceDataManager, 5.4+), not MarkRenderStateDirty: that would destroy
		// and re-create the scene proxy of every active pool every frame (full FScene remove / add, instance re-upload,
		// lost velocity / TSR history). MarkInstancesDirty only falls back to it on an engine without the incremental
		// call, and then logs once (AbyssWorldUtil::WarnInstancedFallback).
		AbyssWorldUtil::MarkInstancesDirty(*Component);
		Pool.UsedLastFrame = Used;
	}
}

void UAbyssVfxSystem::Tick(float VisualDeltaSec, const FAbyssFrameInfo& Frame, const abyss::Snapshot& Snap)
{
	RealClockSec += Frame.RealDeltaMs / 1000.0;
	RenderSimMs = Frame.RenderSimMs;
	++FrameCounter;
	if (!bEventsBound)
	{
		BindEvents();
	}
	UpdateLightScale(Snap);

	// Camera basis (billboards).
	if (const UWorld* OwningWorld = GetWorld())
	{
		if (const APlayerController* Controller = OwningWorld->GetFirstPlayerController())
		{
			if (const APlayerCameraManager* CameraManager = Controller->PlayerCameraManager.Get())
			{
				CameraLocation = CameraManager->GetCameraLocation();
				const FRotationMatrix Basis(CameraManager->GetCameraRotation());
				CameraForward = Basis.GetUnitAxis(EAxis::X);
				CameraRight = Basis.GetUnitAxis(EAxis::Y);
				CameraUp = Basis.GetUnitAxis(EAxis::Z);
				// Focus: the camera ray on the ground plane (ambient volumes around it).
				if (CameraForward.Z < -0.05)
				{
					const double T = -CameraLocation.Z / CameraForward.Z;
					CameraFocus = CameraLocation + CameraForward * T;
					CameraFocus.Z = GroundZ(CameraFocus.X, CameraFocus.Y);
				}
			}
		}
	}
	// Camera-anchored emitters follow the focus.
	for (FEmitter& Emitter : Emitters)
	{
		const FAbyssVfxLayer& Layer = Emitter.Recipe->Layers[Emitter.LayerIndex];
		if (Layer.At == EAbyssVfxAnchor::Camera && Anchors.IsValidIndex(Emitter.SpawnAnchor))
		{
			Anchors[Emitter.SpawnAnchor].Fixed = CameraFocus;
		}
	}

	UpdateStatusLoops(Snap);
	UpdateProjectiles(Frame);
	UpdateAnchors();
	const float DeltaSec = FMath::Clamp(VisualDeltaSec, 0.f, 0.25f);
	UpdateEmitters(DeltaSec * 1000.f);
	UpdateParticles(DeltaSec);
	UpdateHeroFx(DeltaSec, Snap);
	if ((FrameCounter & 31u) == 0u)
	{
		SweepAnchors();
	}
	UpdateLights(DeltaSec);
	const float RealDeltaSec = static_cast<float>(Frame.RealDeltaMs / 1000.0);
	UpdateLightSlots(RealDeltaSec);
	UpdateDynamicLightPool(RealDeltaSec, Snap);
	UpdateDebris(DeltaSec);
	if (bRendererAvailable)
	{
		Render();
	}
}

// =====================================================================================================================
// Fake lights: zone light scale and the toon light slots (DECISIONS R18, P11 revised)
// =====================================================================================================================

float UAbyssVfxSystem::LightAlphaNow(const FLight& Light) const
{
	float Alpha = Light.Alpha;
	if (Light.bFlicker)
	{
		// world-map-nav.md 14.1: + sin(t x 0.007 + s) x 0.05 + sin(t x 0.013 + 2.3 s) x 0.03
		const double TimeMs = RealClockSec * 1000.0;
		Alpha += static_cast<float>(FMath::Sin(TimeMs * 0.007 + Light.Seed) * 0.05 + FMath::Sin(TimeMs * 0.013 + 2.3 * Light.Seed) * 0.03);
	}
	return Alpha;
}

void UAbyssVfxSystem::UpdateLightScale(const abyss::Snapshot& Snap)
{
	if (bLightScaleKnown && Snap.zone.mapId == LightScaleMapId)
	{
		return;
	}
	const UAbyssGameInstance* GameInstance = UAbyssGameInstance::Get(this);
	const abyss::DataStore* Data = GameInstance != nullptr ? GameInstance->GetData() : nullptr;
	if (Data == nullptr)
	{
		return;
	}
	// The zone's mood (zone_moods.json themeByZone; an unknown zone id uses its map's theme), as AAbyssZoneActor.
	const abyss::WorldTables& WorldData = Data->World();
	abyss::MapTheme Theme = abyss::MapTheme::Plains;
	if (const abyss::MapDef* Map = WorldData.FindMap(Snap.zone.mapId))
	{
		Theme = Map->theme;
	}
	WorldData.moods.ThemeFor(Snap.zone.mapId, Theme);
	const abyss::ZoneMoodDef& Mood = WorldData.moods.moods[static_cast<size_t>(Theme)];
	// Dark remake: a mood's port.lightScale replaces the formula (march 0.32; its formula value would be 0.134).
	ZoneLightScale = Mood.lightScale > 0.0 ? static_cast<float>(Mood.lightScale)
										   : AbyssVfxLighting::LightScaleFromMood(Mood.ambient, static_cast<float>(Mood.ambientAlpha));
	LightScale = MoodLightScale > 0.f ? MoodLightScale : ZoneLightScale;
	LightScaleMapId = Snap.zone.mapId;
	bLightScaleKnown = true;
	UE_LOG(LogAbyss, Log, TEXT("VFX: zone '%s' light scale %.4f (DECISIONS R18%s)"), *AbyssText::ToFString(Snap.zone.mapId), LightScale,
		Mood.lightScale > 0.0 ? TEXT(", port.lightScale") : TEXT(""));
}

void UAbyssVfxSystem::SetMoodLightScale(float Scale)
{
	MoodLightScale = Scale > 0.f ? Scale : -1.f;
	LightScale = MoodLightScale > 0.f ? MoodLightScale : ZoneLightScale;
}

void UAbyssVfxSystem::UpdateLightSlots(float RealDeltaSec)
{
	using namespace AbyssVfxLighting;
	LightSlotRefreshSec -= RealDeltaSec;
	if (LightSlotRefreshSec > 0.f)
	{
		return;
	}
	LightSlotRefreshSec = FMath::Max(0.f, Quality.LightingUpdateIntervalMs / 1000.f);

	// Candidates: every live light but the hero halo (it never lights characters, DECISIONS R18), by ground distance to
	// the camera focus.
	TArray<int32, TInlineAllocator<32>> Candidates;
	TArray<float, TInlineAllocator<32>> Distances;
	for (int32 Index = 0; Index < Lights.Num(); ++Index)
	{
		const FLight& Light = Lights[Index];
		if (Light.Handle == HeroHaloHandle || Light.RadiusCm <= 0.f || !Anchors.IsValidIndex(Light.Anchor))
		{
			continue;
		}
		Candidates.Add(Index);
		Distances.Add(static_cast<float>(FVector::Dist2D(Anchors[Light.Anchor].Current, CameraFocus)));
	}
	const int32 SlotCount = Quality.bMobile ? MobileLightSlots : MaxLightSlots;
	SelectLightSlots(Distances, SlotCount, SlotCrossFadeCm, SlotPicks);
	if (SlotPicks.Num() == 0 && bLightSlotsClear)
	{
		return;
	}

	UWorld* OwningWorld = GetWorld();
	UAbyssAssetLibrary* Assets = UAbyssAssetLibrary::Get(this);
	UMaterialParameterCollection* Collection = Assets != nullptr ? Assets->GetLightingCollection() : nullptr;
	UMaterialParameterCollectionInstance* Instance = Collection != nullptr && OwningWorld != nullptr
		? OwningWorld->GetParameterCollectionInstance(Collection)
		: nullptr;
	if (Instance == nullptr)
	{
		return;   // the world builder logs the missing collection once
	}
	struct FSlotNames
	{
		FName Pos[MaxLightSlots];
		FName Col[MaxLightSlots];
		FSlotNames()
		{
			for (int32 Slot = 0; Slot < MaxLightSlots; ++Slot)
			{
				Pos[Slot] = FName(*FString::Printf(TEXT("Light%dPosR"), Slot));
				Col[Slot] = FName(*FString::Printf(TEXT("Light%dCol"), Slot));
			}
		}
	};
	static const FSlotNames Names;
	auto SetVector = [Collection, Instance](FName Name, const FLinearColor& Value)
	{
		if (Collection->GetVectorParameterByName(Name) != nullptr)
		{
			Instance->SetVectorParameterValue(Name, Value);
		}
	};
	const float Gain = FMath::Max(0.f, CVarAbyssCharLightGain.GetValueOnGameThread());
	for (int32 Slot = 0; Slot < MaxLightSlots; ++Slot)
	{
		FLinearColor PosR(0.f, 0.f, 0.f, 0.f);
		FLinearColor Col(0.f, 0.f, 0.f, 0.f);
		if (SlotPicks.IsValidIndex(Slot))
		{
			const FLight& Light = Lights[Candidates[SlotPicks[Slot].Candidate]];
			const FVector Flame = Anchors[Light.Anchor].Current + FVector(0.0, 0.0, Light.HeightCm);
			PosR = FLinearColor(static_cast<float>(Flame.X), static_cast<float>(Flame.Y), static_cast<float>(Flame.Z), Light.RadiusCm);
			const float Scale = FMath::Clamp(LightAlphaNow(Light), 0.f, 1.f) * LightScale * Gain * SlotPicks[Slot].Weight;
			if (Scale > 0.f)
			{
				Col = FLinearColor(Light.Color.R * Scale, Light.Color.G * Scale, Light.Color.B * Scale, 1.f);
			}
		}
		SetVector(Names.Pos[Slot], PosR);
		SetVector(Names.Col[Slot], Col);
	}
	bLightSlotsClear = SlotPicks.Num() == 0;
}

bool UAbyssVfxSystem::IsHandleLive(int32 Handle) const
{
	if (Handle == 0)
	{
		return false;
	}
	for (const FEmitter& Emitter : Emitters)
	{
		if (Emitter.Handle == Handle)
		{
			return true;
		}
	}
	for (const FParticle& Particle : Particles)
	{
		if (Particle.Handle == Handle)
		{
			return true;
		}
	}
	return false;
}

// =====================================================================================================================
// World queries
// =====================================================================================================================

AActor* UAbyssVfxSystem::FindActor(abyss::EntityId Id) const
{
	const UAbyssActorRegistry* Registry = UAbyssActorRegistry::Get(this);
	return Registry != nullptr && Id != abyss::kNoEntity ? Registry->Find(Id) : nullptr;
}

double UAbyssVfxSystem::GroundZ(double X, double Y) const
{
	const UAbyssSimDriver* Driver = UAbyssSimDriver::Get(this);
	const IAbyssWorldView* View = Driver != nullptr ? Driver->GetWorldView() : nullptr;
	return View != nullptr ? View->GetGroundHeight(X, Y) : 0.0;
}

FVector UAbyssVfxSystem::TileToGround(const abyss::Vec2& Tile) const
{
	FVector World = AbyssUnits::TileToWorld(Tile);
	World.Z = GroundZ(World.X, World.Y);
	return World;
}

bool UAbyssVfxSystem::EntityGround(abyss::EntityId Id, FVector& Out) const
{
	if (const AActor* Actor = FindActor(Id))
	{
		Out = Actor->GetActorLocation();
		return true;
	}
	const UAbyssSimDriver* Driver = UAbyssSimDriver::Get(this);
	abyss::Vec2 Prev;
	abyss::Vec2 Cur;
	if (Driver != nullptr && Driver->GetSnapshotIndex().FindEntityPosition(Id, Prev, Cur))
	{
		Out = TileToGround(Cur);
		return true;
	}
	if (Id == abyss::kHeroEntityId && Driver != nullptr && Driver->GetSnapshotIndex().GetSnapshot() != nullptr)
	{
		Out = TileToGround(Driver->GetSnapshotIndex().GetSnapshot()->hero.pos);
		return true;
	}
	return false;
}

// =====================================================================================================================
// Projectiles
// =====================================================================================================================

void UAbyssVfxSystem::UpdateProjectiles(const FAbyssFrameInfo& Frame)
{
	TArray<uint32, TInlineAllocator<8>> VisualArrivals;
	for (TPair<uint32, FProjectile>& Pair : Projectiles)
	{
		FProjectile& Projectile = Pair.Value;
		const double T = FMath::Clamp((Frame.RenderSimMs - Projectile.LaunchMs) / FMath::Max(1.0, Projectile.TravelMs), 0.0, 1.0);
		if (const AActor* Target = Projectile.TargetActor.Get())
		{
			// Homing like the core (target-locked); a target actor that goes away leaves the flight on its last seen spot.
			Projectile.To = ResolveActorAnchor(Target, EAbyssVfxHeight::Chest, 0.f);
		}
		FVector Position = FMath::Lerp(Projectile.From, Projectile.To, T);
		Position.Z += Projectile.ArcCm * 4.0 * T * (1.0 - T);
		// The head turns with its flight (homing on a strafing target, the arc): new trail particles take the new blow,
		// the attached flight-aligned ones (the arrow / bolt mesh, comets) the new heading.
		const FVector Step = Position - Projectile.Position;
		if (Projectile.Handle != 0 && Step.SizeSquared() > 1.0)
		{
			const FVector Heading = Step.GetSafeNormal();
			const FVector2D FlatHeading = FVector2D(Heading.X, Heading.Y).GetSafeNormal();
			if (!FlatHeading.IsNearlyZero())
			{
				for (FEmitter& Emitter : Emitters)
				{
					if (Emitter.Handle == Projectile.Handle)
					{
						Emitter.Context.Blow = FlatHeading;
					}
				}
			}
			for (FParticle& Particle : Particles)
			{
				if (Particle.Handle == Projectile.Handle && Particle.Anchor == Projectile.Anchor
					&& Particle.Orient == EAbyssVfxOrient::Velocity)
				{
					Particle.Velocity = Heading * FMath::Max(1.0, Particle.Velocity.Size());
				}
			}
		}
		Projectile.Position = Position;
		if (Anchors.IsValidIndex(Projectile.Anchor))
		{
			Anchors[Projectile.Anchor].Fixed = Position;
		}
		if (Projectile.bVisualOnly && T >= 1.0)
		{
			VisualArrivals.Add(Pair.Key);
		}
	}
	// Presentation-only flights end themselves on arrival (the core's hit lands on the same sim time).
	for (const uint32 Id : VisualArrivals)
	{
		abyss::EvProjectileEnded Ended;
		Ended.projectile = Id;
		Ended.hit = true;
		HandleProjectileEnded(Ended);
	}
}

void UAbyssVfxSystem::HandleProjectileLaunched(const abyss::EvProjectileLaunched& Event)
{
	using namespace AbyssVfxSystemPrivate;
	if (!EnsureRenderer())
	{
		return;
	}
	FProjectile Projectile;
	Projectile.Id = Event.projectile;
	Projectile.Kind = Event.kind;
	Projectile.VfxId = FName(*AbyssText::ToFString(Event.vfxId));
	Projectile.LaunchMs = Event.launchMs;
	Projectile.TravelMs = FMath::Max(1.0, Event.travelMs);
	Projectile.bHasColor = Event.color != 0;
	Projectile.Color = AbyssWorldUtil::ColorFromRgb(Event.color);
	AActor* Source = FindActor(Event.source);
	AActor* Target = FindActor(Event.target);
	Projectile.From = Source != nullptr ? ResolveActorAnchor(Source, EAbyssVfxHeight::Hand, 0.f)
										: TileToGround(Event.from) + FVector(0.0, 0.0, DefaultHandCm);
	Projectile.To = Target != nullptr ? ResolveActorAnchor(Target, EAbyssVfxHeight::Chest, 0.f)
									  : TileToGround(Event.to) + FVector(0.0, 0.0, DefaultChestCm * 0.75f);
	Projectile.TargetActor = Target;
	Projectile.Position = Projectile.From;

	const FName KindId = Event.kind == abyss::ProjectileKind::MonsterBolt
		? FName(TEXT("proj.monster_bolt"))
		: (Event.kind == abyss::ProjectileKind::PetBolt ? FName(TEXT("proj.pet_bolt")) : FName(TEXT("proj.default")));
	const FName Ids[] = { MakeId(TEXT("proj."), Projectile.VfxId), KindId, FName(TEXT("proj.default")) };
	const FAbyssVfxRecipe* Recipe = Library.FindFirst(Ids);
	Projectile.ArcCm = Recipe != nullptr ? Recipe->ArcCm : 0.f;
	Projectile.Anchor = AddAnchor(nullptr, EAbyssVfxHeight::Ground, 0.f, Projectile.From, Projectile.Id);

	FAbyssVfxContext Context;
	Context.Origin = Projectile.From;
	Context.Target = Projectile.To;
	Context.Point = Projectile.To;
	Context.OriginActor = Source;
	Context.TargetActor = Target;
	Context.bHasColor = Projectile.bHasColor;
	Context.Color = Projectile.Color;
	Context.Blow = FVector2D(Projectile.To - Projectile.From).GetSafeNormal();
	if (const UAbyssGameInstance* GameInstance = UAbyssGameInstance::Get(this))
	{
		if (const abyss::DataStore* Data = GameInstance->GetData())
		{
			if (const abyss::SkillDef* Skill = Data->FindSkill(Event.vfxId))
			{
				Context.bHasElement = true;
				Context.Element = Skill->damageType;
			}
		}
	}
	// Launch flash (optional), then the head: every emitter of the head recipe spawns at the projectile anchor.
	Play(MakeId(TEXT("proj."), Projectile.VfxId, TEXT(".launch")), Context);
	if (Recipe != nullptr)
	{
		FAbyssVfxContext HeadContext = Context;
		HeadContext.OriginActor = nullptr;
		Projectile.Handle = Play(Recipe->Id, HeadContext);
		for (FEmitter& Emitter : Emitters)
		{
			if (Emitter.Handle == Projectile.Handle)
			{
				Emitter.SpawnAnchor = Projectile.Anchor;
			}
		}
	}
	Projectiles.Add(Projectile.Id, Projectile);
}

void UAbyssVfxSystem::HandleProjectileEnded(const abyss::EvProjectileEnded& Event)
{
	using namespace AbyssVfxSystemPrivate;
	FProjectile Projectile;
	if (!Projectiles.RemoveAndCopyValue(Event.projectile, Projectile))
	{
		return;
	}
	Stop(Projectile.Handle, false);
	FAbyssVfxContext Context;
	Context.Origin = Projectile.From;
	Context.Point = Event.hit ? (Projectile.TargetActor.IsValid() ? Projectile.TargetActor->GetActorLocation() : Projectile.To)
							  : Projectile.Position;
	Context.Point.Z = GroundZ(Context.Point.X, Context.Point.Y);
	Context.Target = Context.Point;
	Context.TargetActor = Projectile.TargetActor;
	Context.bHasColor = Projectile.bHasColor;
	Context.Color = Projectile.Color;
	Context.Blow = FVector2D(Projectile.To - Projectile.From).GetSafeNormal();
	const TCHAR* Suffix = Event.hit ? TEXT(".hit") : TEXT(".fizzle");
	const FName KindId = Projectile.Kind == abyss::ProjectileKind::MonsterBolt
		? FName(TEXT("proj.monster_bolt"))
		: (Projectile.Kind == abyss::ProjectileKind::PetBolt ? FName(TEXT("proj.pet_bolt")) : FName(TEXT("proj.default")));
	const FName Ids[] = { MakeId(TEXT("proj."), Projectile.VfxId, Suffix), MakeId(TEXT(""), KindId, Suffix),
		FName(*(FString(TEXT("proj.default")) + Suffix)) };
	PlayFirst(Ids, Context);
}

// =====================================================================================================================
// Ground effects
// =====================================================================================================================

void UAbyssVfxSystem::HandleGroundStarted(const abyss::EvGroundEffectStarted& Event)
{
	using namespace AbyssVfxSystemPrivate;
	FGroundEffect Effect;
	Effect.Id = Event.id;
	Effect.VfxId = FName(*AbyssText::ToFString(Event.vfxId.empty() ? Event.skillId : Event.vfxId));
	Effect.Center = TileToGround(Event.center);
	Effect.RadiusCm = static_cast<float>(FMath::Max(0.25, Event.radius) * AbyssUnits::TileUU);
	if (const UAbyssGameInstance* GameInstance = UAbyssGameInstance::Get(this))
	{
		if (const abyss::DataStore* Data = GameInstance->GetData())
		{
			if (const abyss::SkillDef* Skill = Data->FindSkill(Event.skillId))
			{
				Effect.bHasElement = true;
				Effect.Element = Skill->damageType;
			}
		}
	}
	FAbyssVfxContext Context;
	Context.Origin = Effect.Center;
	Context.Target = Effect.Center;
	Context.Point = Effect.Center;
	Context.RadiusCm = Effect.RadiusCm;
	Context.bHasElement = Effect.bHasElement;
	Context.Element = Effect.Element;
	const FName Ids[] = { MakeId(TEXT("ground."), Effect.VfxId), FName(TEXT("ground.default")) };
	Effect.Handle = PlayFirst(Ids, Context);
	GroundEffects.Add(Effect.Id, Effect);
}

void UAbyssVfxSystem::HandleGroundTriggered(const abyss::EvGroundEffectTriggered& Event)
{
	using namespace AbyssVfxSystemPrivate;
	const FGroundEffect* Effect = GroundEffects.Find(Event.id);
	if (Effect == nullptr)
	{
		return;
	}
	Stop(Effect->Handle, false);
	FAbyssVfxContext Context;
	Context.Origin = Effect->Center;
	Context.Target = Effect->Center;
	Context.Point = Effect->Center;
	Context.RadiusCm = Effect->RadiusCm;
	Context.bHasElement = Effect->bHasElement;
	Context.Element = Effect->Element;
	const FName Ids[] = { MakeId(TEXT("ground."), Effect->VfxId, TEXT(".trigger")), FName(TEXT("ground.default.trigger")) };
	PlayFirst(Ids, Context);
}

void UAbyssVfxSystem::HandleGroundEnded(const abyss::EvGroundEffectEnded& Event)
{
	using namespace AbyssVfxSystemPrivate;
	FGroundEffect Effect;
	if (!GroundEffects.RemoveAndCopyValue(Event.id, Effect))
	{
		return;
	}
	Stop(Effect.Handle, false);
	FAbyssVfxContext Context;
	Context.Origin = Effect.Center;
	Context.Target = Effect.Center;
	Context.Point = Effect.Center;
	Context.RadiusCm = Effect.RadiusCm;
	Context.bHasElement = Effect.bHasElement;
	Context.Element = Effect.Element;
	const FName Ids[] = { MakeId(TEXT("ground."), Effect.VfxId, TEXT(".end")), FName(TEXT("ground.default.end")) };
	PlayFirst(Ids, Context);
}

// =====================================================================================================================
// Combat and reward events
// =====================================================================================================================

void UAbyssVfxSystem::HandleHit(const abyss::EvHit& Event)
{
	using namespace AbyssVfxSystemPrivate;
	FAbyssVfxContext Context;
	if (!EntityGround(Event.target, Context.Target))
	{
		return;
	}
	Context.TargetActor = FindActor(Event.target);
	Context.Point = Context.Target;
	if (Event.hasFrom)
	{
		Context.Origin = TileToGround(Event.from);
	}
	else if (!EntityGround(Event.source, Context.Origin))
	{
		Context.Origin = Context.Target;
	}
	Context.OriginActor = FindActor(Event.source);
	const FVector2D Delta(Context.Target - Context.Origin);
	Context.Blow = Delta.IsNearlyZero() ? FVector2D(1.0, 0.0) : Delta.GetSafeNormal();
	Context.bHasColor = Event.impactColor != 0;
	Context.Color = AbyssWorldUtil::ColorFromRgb(Event.impactColor);
	Context.bHasElement = true;
	Context.Element = Event.element;
	Context.RingRadiusCm = static_cast<float>(Event.profile.ringRadius) * VfxPxToCm;
	Context.SparkCount = Event.profile.sparks;
	Context.bBig = Event.crit || Event.killed;

	if (Event.dodged)
	{
		if (Event.iframeAvoided)
		{
			Play(FName(TEXT("hit.evade")), Context);
		}
		return;   // MISS: the floating text says it, no burst (combat-feel.md 11.4)
	}
	if (Event.impactBurst)
	{
		// DECISIONS R20 density: at most two live bursts per target; one within 120 ms of the previous plays at half count.
		// The weight's own burst (hit.impact.<light|normal|heavy|crit|kill>: light hits fainter) when the recipe exists.
		FHitBurstTrack& Track = HitBursts.FindOrAdd(Event.target);
		int32 Free = INDEX_NONE;
		for (int32 Slot = 0; Slot < MaxLiveHitBursts; ++Slot)
		{
			if (!IsHandleLive(Track.Handles[Slot]))
			{
				Track.Handles[Slot] = 0;
				Free = Free == INDEX_NONE ? Slot : Free;
			}
		}
		if (Free != INDEX_NONE)
		{
			FAbyssVfxContext Burst = Context;
			if (RealClockSec - Track.LastRealSec < HitBurstHalfCountSec)
			{
				Burst.CountScale *= 0.5f;
			}
			const FName Ids[] = { MakeId(TEXT("hit.impact."), abyss::EnumName(Event.weight)), FName(TEXT("hit.impact")) };
			Track.Handles[Free] = PlayFirst(Ids, Burst);
			Track.LastRealSec = RealClockSec;
		}
		// Dynamic shadow-casting burst light + optional Niagara accent on crits, heavy strikes, and kills.
		if (Event.crit || Event.killed || Event.weight == abyss::HitWeight::Heavy)
		{
			const FLinearColor FlashCol = Context.bHasColor ? Context.Color : Library.ElementPalette(Event.element).Core;
			const FVector LightPos = Context.Target + FVector(0.0, 0.0, 95.0);
			SpawnDynamicSpellLight(LightPos, FlashCol, Event.killed ? 72.f : 48.f, Event.killed ? 560.f : 440.f,
				0.02f, 0.04f, Event.killed ? 0.34f : 0.22f, true);
			const std::string_view NiagaraKey = Event.killed ? "hit.kill" : "hit.crit";
			const std::string_view AssetName = AbyssCombatSpectacleRules::ResolveNiagaraAssetName(NiagaraKey);
			if (!AssetName.empty())
			{
				SpawnNiagaraBurst(FName(*AbyssText::ToFString(AssetName)), LightPos, FRotator::ZeroRotator, FlashCol,
					Event.killed ? 1.15f : 0.95f);
			}
		}
	}
	const bool bHeroBasic = Event.skillId.empty() && Event.source == abyss::kHeroEntityId && !Event.tick
		&& Event.targetFaction == abyss::Faction::Monster;
	if (bHeroBasic)
	{
		Play(FName(TEXT("hit.basic")), Context);
	}
	if (Event.targetFaction == abyss::Faction::Hero && Event.melee && !Event.tick)
	{
		Play(FName(TEXT("hit.claw")), Context);
	}
	// Single-target elemental skill marks (art-inventory-ch1.md 8.5 NS_Hit_SkillGroundMark).
	if (!Event.skillId.empty() && !Event.tick && Event.element != abyss::DamageType::Physical)
	{
		bool bSingleTarget = true;
		if (const UAbyssGameInstance* GameInstance = UAbyssGameInstance::Get(this))
		{
			if (const abyss::DataStore* Data = GameInstance->GetData())
			{
				if (const abyss::SkillDef* Skill = Data->FindSkill(Event.skillId))
				{
					bSingleTarget = !Skill->aoe;
				}
			}
		}
		if (bSingleTarget)
		{
			const TCHAR* Mark = Event.element == abyss::DamageType::Fire ? TEXT("hit.mark.fire")
				: (Event.element == abyss::DamageType::Ice ? TEXT("hit.mark.ice") : TEXT("hit.mark.other"));
			Play(FName(Mark), Context);
		}
	}
	// Kill: death burst + coins at the victim (combat-feel.md 13.1 step 7). Dark remake 2G (U3,
	// AbyssMonsterLookRules::DeathFxFor): `death.<defId>`, else `death.<family>` (the Wave 2 families: their own palette,
	// played in the victim's frame), else today's `death.burst` (#FF4444 along the blow); no coins for a body that pays
	// nothing (a Raised one). Monsters without a family (chapters 2-5) keep the burst and the coins.
	if (Event.killed && Event.targetFaction == abyss::Faction::Monster)
	{
		std::string DefId;
		std::string Family;
		abyss::MonsterRole Role = abyss::MonsterRole::Regular;
		if (const UAbyssSimDriver* Driver = UAbyssSimDriver::Get(this))
		{
			if (const abyss::MonsterView* Monster = Driver->GetSnapshotIndex().FindMonster(Event.target))
			{
				DefId = Monster->defId;
				Role = Monster->role;
			}
		}
		const UAbyssGameInstance* GameInstance = UAbyssGameInstance::Get(this);
		const abyss::DataStore* Data = GameInstance != nullptr ? GameInstance->GetData() : nullptr;
		if (const abyss::MonsterDef* Def = Data != nullptr ? AbyssMonsterLookRules::FindMonsterDef(*Data, DefId) : nullptr)
		{
			Family = Def->family;
		}
		const AbyssMonsterLookRules::FDeathFx Fx = AbyssMonsterLookRules::DeathFxFor(DefId, Family, Role);
		FAbyssVfxContext Death = Context;
		Death.bHasColor = true;
		Death.Color = AbyssWorldUtil::ColorFromRgb(0xFF4444);
		for (const std::string& Id : Fx.Chain)
		{
			const FName RecipeId(*AbyssText::ToFString(Id));
			if (Library.Find(RecipeId) == nullptr)
			{
				continue;
			}
			FAbyssVfxContext Recipe = Death;
			if (AbyssMonsterLookRules::DeathUsesVictimFacing(Id))
			{
				Recipe.bHasColor = false;   // the recipe's own palette
				if (const AActor* Victim = Context.TargetActor.Get())
				{
					const FVector Forward = Victim->GetActorForwardVector();
					const FVector2D Facing(Forward.X, Forward.Y);
					Recipe.Blow = Facing.IsNearlyZero() ? Recipe.Blow : Facing.GetSafeNormal();
				}
			}
			Play(RecipeId, Recipe);
			break;
		}
		if (Fx.bCoins)
		{
			Death.CountScale = 1.f;   // 6 coins
			Play(FName(TEXT("reward.gold")), Death);
		}
	}
}

void UAbyssVfxSystem::HandleDespawned(const abyss::EvEntityDespawned& Event)
{
	HitBursts.Remove(Event.id);
	// Escort death burst (quests 3.9: #E67E22). Monster kills burst on the killing hit (HandleHit).
	if (Event.reason == abyss::DespawnReason::Died && Event.kind == abyss::EntityKind::Escort)
	{
		FAbyssVfxContext Context;
		if (EntityGround(Event.id, Context.Target))
		{
			Context.TargetActor = FindActor(Event.id);
			Context.Origin = Context.Point = Context.Target;
			Context.bHasColor = true;
			Context.Color = AbyssWorldUtil::ColorFromRgb(0xE67E22);
			Play(FName(TEXT("death.burst")), Context);
		}
	}
	// Status loops of an entity that is gone.
	for (auto It = StatusLoops.CreateIterator(); It; ++It)
	{
		if (static_cast<uint32>(It.Key() >> 8) == Event.id)
		{
			Stop(It.Value(), true);
			It.RemoveCurrent();
		}
	}
}

void UAbyssVfxSystem::HandleHeroDied(const abyss::EvHeroDied& Event)
{
	FAbyssVfxContext Context;
	Context.Target = TileToGround(Event.pos);
	Context.TargetActor = FindActor(abyss::kHeroEntityId);
	if (Context.TargetActor.IsValid())
	{
		Context.Target = Context.TargetActor->GetActorLocation();
	}
	Context.Origin = Context.Point = Context.Target;
	Context.bHasColor = true;
	Context.Color = AbyssWorldUtil::ColorFromRgb(0xCC2222);
	Play(FName(TEXT("death.burst")), Context);
	if (PortalHandle != 0)
	{
		Stop(PortalHandle, true);
		PortalHandle = 0;
	}
	if (ResonanceAuraHandle != 0)
	{
		Stop(ResonanceAuraHandle);
		ResonanceAuraHandle = 0;
		ResonanceAuraActor.Reset();
	}
}

void UAbyssVfxSystem::HandleHeroRespawned(const abyss::EvHeroRespawned& Event)
{
	for (auto It = StatusLoops.CreateIterator(); It; ++It)
	{
		if (static_cast<uint32>(It.Key() >> 8) == abyss::kHeroEntityId)
		{
			Stop(It.Value(), true);
			It.RemoveCurrent();
		}
	}
}

// =====================================================================================================================
// Spirit resonance (combat-feel.md 16: cast-glow ring in the class colour; classes-stats-skills 14.3 / 17: aura burst on
// start, aura on the hero while resonating)
// =====================================================================================================================

FLinearColor UAbyssVfxSystem::HeroSpiritColor(const abyss::Snapshot* Snap) const
{
	const UWorld* OwningWorld = GetWorld();
	const UAbyssGameInstance* GameInstance = OwningWorld ? Cast<UAbyssGameInstance>(OwningWorld->GetGameInstance()) : nullptr;
	const abyss::DataStore* Data = GameInstance != nullptr ? GameInstance->GetData() : nullptr;
	if (Snap == nullptr && GameInstance != nullptr)
	{
		Snap = GameInstance->GetSnapshot();
	}
	if (Data != nullptr && Snap != nullptr)
	{
		const uint32 Rgb = Data->Classes().spirit.For(Snap->hero.cls).visualColor;
		if (Rgb != 0u)
		{
			return AbyssWorldUtil::ColorFromRgb(Rgb);
		}
	}
	return AbyssWorldUtil::ColorFromRgb(0xFFB45C);
}

void UAbyssVfxSystem::StartResonanceAura(AActor* Hero, const FLinearColor& Color)
{
	if (Hero == nullptr)
	{
		return;
	}
	FAbyssVfxContext Context;
	Context.Origin = Context.Target = Context.Point = Hero->GetActorLocation();
	Context.OriginActor = Hero;
	Context.TargetActor = Hero;
	Context.bHasColor = true;
	Context.Color = Color;
	ResonanceAuraHandle = Play(FName(TEXT("hero.resonance.aura")), Context);
	ResonanceAuraActor = Hero;
}

void UAbyssVfxSystem::HandleResonance(const abyss::EvResonance& Event)
{
	if (!Event.started)
	{
		if (ResonanceAuraHandle != 0)
		{
			Stop(ResonanceAuraHandle);
			ResonanceAuraHandle = 0;
			ResonanceAuraActor.Reset();
		}
		return;
	}
	AActor* Hero = FindActor(abyss::kHeroEntityId);
	if (Hero == nullptr)
	{
		return;   // UpdateHeroFx starts the aura once the hero actor exists
	}
	const FLinearColor Color = HeroSpiritColor(nullptr);
	FAbyssVfxContext Context;
	Context.Origin = Context.Target = Context.Point = Hero->GetActorLocation();
	Context.OriginActor = Hero;
	Context.TargetActor = Hero;
	Context.bHasColor = true;
	Context.Color = Color;
	Play(FName(TEXT("hero.resonance")), Context);
	SpawnDynamicSpellLight(Context.Origin + FVector(0.0, 0.0, 120.0), Color, 95.f, 740.f, 0.05f, 0.14f, 0.55f, true);
	if (const std::string_view AwakenNs = AbyssCombatSpectacleRules::ResolveNiagaraAssetName("hero.awaken"); !AwakenNs.empty())
	{
		SpawnNiagaraBurst(FName(*AbyssText::ToFString(AwakenNs)), Context.Origin + FVector(0.0, 0.0, 60.0),
			FRotator::ZeroRotator, Color, 1.f);
	}
	if (ResonanceAuraHandle == 0)
	{
		StartResonanceAura(Hero, Color);
	}
}

// =====================================================================================================================
// Hero attachments (art manifest fx: Art/blender/README.md hero section, art-inventory-ch1.md 3.1)
// =====================================================================================================================

void UAbyssVfxSystem::UpdateHeroFx(float DeltaSec, const abyss::Snapshot& Snap)
{
	HeroFxClockSec += static_cast<double>(DeltaSec);
	AAbyssCharacterActor* Hero = Cast<AAbyssCharacterActor>(FindActor(abyss::kHeroEntityId));
	const bool bHeroAlive = Snap.hero.life == abyss::HeroLife::Alive && Snap.hero.hp > 0.0;

	// ---- resonance aura: kept alive while the snapshot says the hero resonates (stops on end, death, zone exit) ----
	const bool bWantAura = Hero != nullptr && Snap.hero.resonating && bHeroAlive;
	if (ResonanceAuraHandle != 0 && (!bWantAura || ResonanceAuraActor.Get() != Hero || !IsPlaying(ResonanceAuraHandle)))
	{
		Stop(ResonanceAuraHandle);
		ResonanceAuraHandle = 0;
		ResonanceAuraActor.Reset();
	}
	if (bWantAura && ResonanceAuraHandle == 0)
	{
		StartResonanceAura(Hero, HeroSpiritColor(&Snap));
	}

	const bool bHeroVisible = Hero != nullptr && Hero->HasArt() && !Hero->IsHidden();
	const FAbyssArtFx* Fx = Hero != nullptr ? &Hero->GetArtFx() : nullptr;

	// ---- hero halo (world-map-nav.md 14.1: hero light r 80 px -> fx.heroHalo.radiusCm, #FFEEDD, intensity 0.4) ----
	const bool bWantHalo = bHeroVisible && Fx->bHasHeroHalo && !Hero->IsDeathFinished();
	bool bHaloAlive = false;
	if (HeroHaloHandle != 0)
	{
		for (const FLight& Light : Lights)
		{
			if (Light.Handle == HeroHaloHandle)
			{
				bHaloAlive = true;
				break;
			}
		}
	}
	if (HeroHaloHandle != 0 && (!bWantHalo || !bHaloAlive || HeroHaloActor.Get() != Hero))
	{
		Stop(HeroHaloHandle);
		HeroHaloHandle = 0;
		HeroHaloActor.Reset();
	}
	if (bWantHalo && HeroHaloHandle == 0)
	{
		const int32 Anchor = AddAnchor(Hero, EAbyssVfxHeight::Ground, 0.f, Hero->GetActorLocation());
		HeroHaloHandle = NextHandle++;
		if (NextHandle <= 0)
		{
			NextHandle = 1;
		}
		FLight& Light = Lights.AddDefaulted_GetRef();
		Light.Handle = HeroHaloHandle;
		Light.Anchor = Anchor;
		Light.RadiusCm = Fx->HeroHaloRadiusCm;
		Light.Alpha = 0.4f;
		Light.bFlicker = false;
		Light.bPersistent = true;
		Light.Color = Fx->HeroHaloColor;
		HeroHaloActor = Hero;
	}

	// ---- weapon trail history: tip / mid sockets of the main-hand weapon over the last Samples x SampleMs ----
	const FAbyssArtTrail* Trail = nullptr;
	bool bCast = false;
	if (bHeroVisible && !Hero->IsDying())
	{
		const EAbyssCharacterAction Action = Hero->GetCurrentAction();
		bCast = Action == EAbyssCharacterAction::Cast || Action == EAbyssCharacterAction::Signature;
		if (Action == EAbyssCharacterAction::Attack && Fx->AttackTrail.bValid)
		{
			Trail = &Fx->AttackTrail;
		}
		else if (bCast && Fx->CastTrail.bValid)
		{
			Trail = &Fx->CastTrail;
		}
	}
	const UStaticMeshComponent* Weapon = Hero != nullptr ? Hero->GetMainHandMesh() : nullptr;
	if (Trail != nullptr && Weapon != nullptr && Weapon->IsVisible() && Weapon->GetStaticMesh() != nullptr
		&& Weapon->DoesSocketExist(Trail->TipSocket) && Weapon->DoesSocketExist(Trail->MidSocket))
	{
		if (bTrailIsCast != bCast)
		{
			TrailSamples.Reset();
			bTrailIsCast = bCast;
		}
		FTrailSample& Sample = TrailSamples.AddDefaulted_GetRef();
		Sample.Tip = Weapon->GetSocketLocation(Trail->TipSocket);
		Sample.Mid = Weapon->GetSocketLocation(Trail->MidSocket);
		Sample.TimeSec = HeroFxClockSec;
		const double MaxAgeSec = static_cast<double>(Trail->Samples) * static_cast<double>(Trail->SampleMs) / 1000.0;
		const double Now = HeroFxClockSec;
		TrailSamples.RemoveAll([Now, MaxAgeSec](const FTrailSample& Old) { return Now - Old.TimeSec > MaxAgeSec + 1.0e-4; });
		while (TrailSamples.Num() > Trail->Samples + 1)
		{
			TrailSamples.RemoveAt(0);
		}
	}
	else
	{
		TrailSamples.Reset();
	}

	// ---- Niagara weapon trail ribbon attached to hero weapon_r during Attack / Signature swings ----
	const EAbyssCharacterAction HeroAction = (bHeroVisible && !Hero->IsDying()) ? Hero->GetCurrentAction() : EAbyssCharacterAction::None;
	const bool bWantNiagaraTrail = bHeroVisible && !Hero->IsDying()
		&& (HeroAction == EAbyssCharacterAction::Attack || HeroAction == EAbyssCharacterAction::Signature);
	FName WantedTrailName = NAME_None;
	if (bWantNiagaraTrail)
	{
		const std::string_view TrailKey = Snap.hero.cls == abyss::ClassId::Mage ? "trail.frost"
			: (Snap.hero.cls == abyss::ClassId::Rogue ? "trail.shadow" : "trail.ember");
		const std::string_view AssetName = AbyssCombatSpectacleRules::ResolveNiagaraAssetName(TrailKey);
		if (!AssetName.empty())
		{
			WantedTrailName = FName(*AbyssText::ToFString(AssetName));
		}
	}
	if (!bWantNiagaraTrail || WantedTrailName.IsNone() || (IsValid(HeroWeaponTrailComp) && ActiveHeroWeaponTrailName != WantedTrailName))
	{
		if (IsValid(HeroWeaponTrailComp))
		{
			HeroWeaponTrailComp->Deactivate();
			HeroWeaponTrailComp->DestroyComponent();
		}
		HeroWeaponTrailComp = nullptr;
		ActiveHeroWeaponTrailName = NAME_None;
	}
	if (bWantNiagaraTrail && !WantedTrailName.IsNone() && !IsValid(HeroWeaponTrailComp))
	{
		USceneComponent* AttachTarget = nullptr;
		FName AttachSocket = NAME_None;
		if (USkeletalMeshComponent* HeroBody = Hero->GetBody(); HeroBody != nullptr && HeroBody->DoesSocketExist(FName(TEXT("weapon_r"))))
		{
			AttachTarget = HeroBody;
			AttachSocket = FName(TEXT("weapon_r"));
		}
		else if (UStaticMeshComponent* MainWeapon = Hero->GetMainHandMesh())
		{
			AttachTarget = MainWeapon;
		}
		if (AttachTarget != nullptr)
		{
			// Owned persistent attached trail (ENCPoolMethod::None, bAutoDestroy=false) so our DestroyComponent is safe.
			HeroWeaponTrailComp = SpawnNiagaraAttached(WantedTrailName, AttachTarget, AttachSocket, HeroSpiritColor(&Snap), 1.f, /*bPooled*/ false);
			if (HeroWeaponTrailComp != nullptr)
			{
				ActiveHeroWeaponTrailName = WantedTrailName;
			}
		}
	}
}

void UAbyssVfxSystem::EmitInstance(int32 PoolIndex, const FTransform& Transform, const FLinearColor& Color, float Alpha, float Variant,
	float Age)
{
	if (!Pools.IsValidIndex(PoolIndex))
	{
		return;
	}
	FPool& Pool = Pools[PoolIndex];
	Pool.Transforms.Add(Transform);
	Pool.CustomData.Append({ Color.R, Color.G, Color.B, Alpha, Variant, Age });
}

void UAbyssVfxSystem::RenderHeroFx()
{
	using namespace AbyssVfxSystemPrivate;
	const AAbyssCharacterActor* Hero = Cast<AAbyssCharacterActor>(FindActor(abyss::kHeroEntityId));
	if (Hero == nullptr || !Hero->HasArt() || Hero->IsHidden())
	{
		return;
	}
	const FAbyssArtFx& Fx = Hero->GetArtFx();
	if (!Fx.VisorGlow.bValid && !Fx.CastBladeGlow.bValid && TrailSamples.Num() < 2)
	{
		return;
	}
	FAbyssVfxLayer GlowLayer;
	GlowLayer.Sprite = FName(TEXT("Glow"));
	GlowLayer.Blend = EAbyssVfxBlend::Additive;
	const int32 GlowPool = FindOrCreatePool(GlowLayer);
	if (GlowPool == INDEX_NONE)
	{
		return;
	}
	const float Opacity = FMath::Clamp(Hero->GetPresentationOpacity(), 0.f, 1.f);
	const EAbyssCharacterAction Action = Hero->GetCurrentAction();
	const bool bCast = Action == EAbyssCharacterAction::Cast || Action == EAbyssCharacterAction::Signature;
	const bool bAction = bCast || Action == EAbyssCharacterAction::Attack;
	const auto Card = [this, GlowPool](const FVector& Position, float RadiusCm, const FLinearColor& Color, float Alpha)
	{
		if (Alpha <= 0.002f || RadiusCm <= 0.f)
		{
			return;
		}
		// Pulled towards the camera along the view ray (same screen position) so the mesh in front does not clip it.
		const FVector ToCamera = (CameraLocation - Position).GetSafeNormal();
		const float Diameter = RadiusCm * 2.f / 100.f;
		EmitInstance(GlowPool, AxesTransform(Position + ToCamera * RadiusCm, CameraRight, CameraUp, Diameter, Diameter), Color,
			FMath::Min(Alpha, 1.f), 0.f, 0.f);
	};

	// ---- visor glow card: additive, faded by how much the visor faces the camera, off at offAtDeathFraction ----
	const FAbyssArtGlowCard& Visor = Fx.VisorGlow;
	const USkeletalMeshComponent* Body = Hero->GetBody();
	if (Visor.bValid && Body != nullptr && Body->DoesSocketExist(Visor.Socket)
		&& (!Hero->IsDying() || Hero->GetDeathProgress() < Visor.OffAtDeathFraction))
	{
		const FVector VisorPos = Body->GetSocketLocation(Visor.Socket);
		static const FName HeadSocket(TEXT("fx_head"));
		FVector Forward = Body->DoesSocketExist(HeadSocket) ? VisorPos - Body->GetSocketLocation(HeadSocket) : FVector::ZeroVector;
		if (Forward.SizeSquared() < 1.0)
		{
			Forward = Hero->GetActorForwardVector();
		}
		Forward = Forward.GetSafeNormal();
		const FVector ToCamera = (CameraLocation - VisorPos).GetSafeNormal();
		const float Facing = FMath::Clamp(2.f * static_cast<float>(FVector::DotProduct(Forward, ToCamera)) + 0.3f, 0.f, 1.f);
		const float FxAmount = bAction ? 1.f : 0.f;
		Card(VisorPos, Visor.RadiusCm, Visor.Color, FMath::Clamp(Visor.Alpha + Visor.AlphaPerFx * FxAmount, 0.f, 1.f) * Facing * Opacity);
		Card(VisorPos, Visor.CoreRadiusCm, Visor.CoreColor, Visor.CoreAlpha * Facing * Opacity);
	}

	// ---- weapon trail: one soft quad per sample step between the tip / mid lines, newest the most opaque ----
	const FAbyssArtTrail& Trail = bTrailIsCast ? Fx.CastTrail : Fx.AttackTrail;
	if (Trail.bValid && TrailSamples.Num() >= 2)
	{
		const int32 Count = TrailSamples.Num();
		for (int32 Index = 0; Index + 1 < Count; ++Index)
		{
			const FTrailSample& A = TrailSamples[Index];
			const FTrailSample& B = TrailSamples[Index + 1];
			const FVector CenterA = (A.Tip + A.Mid) * 0.5;
			const FVector CenterB = (B.Tip + B.Mid) * 0.5;
			const FVector Blade = ((A.Tip - A.Mid) + (B.Tip - B.Mid)) * 0.5;
			const double BladeLength = Blade.Size();
			if (BladeLength < 1.0)
			{
				continue;
			}
			const FVector BladeDir = Blade / BladeLength;
			FVector Sweep = CenterB - CenterA;
			Sweep -= BladeDir * FVector::DotProduct(Sweep, BladeDir);
			const double SweepLength = Sweep.Size();
			if (SweepLength < 0.5)
			{
				continue;
			}
			const FVector SweepDir = Sweep / SweepLength;
			const float Newness = static_cast<float>(Index + 1) / static_cast<float>(Count - 1);
			EmitInstance(GlowPool, AxesTransform((CenterA + CenterB) * 0.5, SweepDir, BladeDir, static_cast<float>(SweepLength * 1.6 / 100.0),
				static_cast<float>(BladeLength * 1.3 / 100.0)), Trail.Color, Trail.Alpha * Newness * Opacity, 0.f, 0.f);
		}
	}

	// ---- cast blade glow (+ tip glow, embers spiralling up the blade) ----
	const UStaticMeshComponent* Weapon = Hero->GetMainHandMesh();
	const FAbyssArtBladeGlow& BladeGlow = Fx.CastBladeGlow;
	if (bCast && !Hero->IsDying() && BladeGlow.bValid && Weapon != nullptr && Weapon->IsVisible() && Weapon->GetStaticMesh() != nullptr)
	{
		static const FName TipSocket(TEXT("tip"));
		static const FName MidSocket(TEXT("mid"));
		static const FName GuardSocket(TEXT("guard"));
		const FVector Base = Weapon->GetComponentLocation();
		const FVector TipPos = Weapon->DoesSocketExist(TipSocket) ? Weapon->GetSocketLocation(TipSocket) : Base;
		const FVector MidPos = Weapon->DoesSocketExist(MidSocket) ? Weapon->GetSocketLocation(MidSocket) : (Base + TipPos) * 0.5;
		const FVector GuardPos = Weapon->DoesSocketExist(GuardSocket) ? Weapon->GetSocketLocation(GuardSocket) : Base;
		Card(MidPos, BladeGlow.RadiusCm, BladeGlow.Color, BladeGlow.Alpha * Opacity);
		Card(TipPos, BladeGlow.TipRadiusCm, BladeGlow.TipColor, BladeGlow.TipAlpha * Opacity);
		const FVector BladeAxis = TipPos - GuardPos;
		if (BladeGlow.EmberCount > 0 && BladeAxis.SizeSquared() > 1.0)
		{
			const FVector AxisDir = BladeAxis.GetSafeNormal();
			const FVector Side = FVector::CrossProduct(AxisDir, CameraForward).GetSafeNormal(UE_SMALL_NUMBER, CameraRight);
			const FVector Depth = FVector::CrossProduct(AxisDir, Side);
			for (int32 Ember = 0; Ember < BladeGlow.EmberCount; ++Ember)
			{
				const float U = FMath::Frac(static_cast<float>(HeroFxClockSec * 1.4) + static_cast<float>(Ember) / static_cast<float>(BladeGlow.EmberCount));
				const float Angle = U * 4.f * UE_PI + static_cast<float>(Ember) * 2.f * UE_PI / static_cast<float>(BladeGlow.EmberCount);
				const FVector Position = GuardPos + BladeAxis * U + (Side * FMath::Cos(Angle) + Depth * FMath::Sin(Angle)) * 4.0;
				const float Diameter = 5.f / 100.f;
				EmitInstance(GlowPool, AxesTransform(Position, CameraRight, CameraUp, Diameter, Diameter), BladeGlow.EmberColor,
					(1.f - U) * Opacity, 0.f, 0.f);
			}
		}
	}
}

void UAbyssVfxSystem::HandleLevelUp(const abyss::EvLevelUp& Event)
{
	FAbyssVfxContext Context;
	if (!EntityGround(abyss::kHeroEntityId, Context.Target))
	{
		return;
	}
	Context.TargetActor = FindActor(abyss::kHeroEntityId);
	Context.Origin = Context.Point = Context.Target;
	Play(FName(TEXT("hero.levelup")), Context);
	const FLinearColor GoldCol = AbyssWorldUtil::ColorFromRgb(0xFFD75A);
	SpawnDynamicSpellLight(Context.Target + FVector(0.0, 0.0, 140.0), GoldCol, 110.f, 780.f, 0.06f, 0.18f, 0.65f, true);
	if (const std::string_view LvNs = AbyssCombatSpectacleRules::ResolveNiagaraAssetName("hero.levelup"); !LvNs.empty())
	{
		SpawnNiagaraBurst(FName(*AbyssText::ToFString(LvNs)), Context.Target, FRotator::ZeroRotator, GoldCol, 1.f);
	}
}

void UAbyssVfxSystem::HandleItemPicked(const abyss::EvItemPicked& Event)
{
	FAbyssVfxContext Context;
	if (!EntityGround(abyss::kHeroEntityId, Context.Target))
	{
		return;
	}
	Context.TargetActor = FindActor(abyss::kHeroEntityId);
	Context.Origin = Context.Point = Context.Target;
	Context.CountScale = 8.f / 6.f;   // 8 coins on a pickup (VFXManager)
	Context.bHasColor = true;
	Context.Color = AbyssVfxSystemPrivate::QualityColor(Event.quality);
	Play(FName(TEXT("reward.gold")), Context);
}

void UAbyssVfxSystem::HandlePotionPicked(const abyss::EvPotionPicked& Event)
{
	FAbyssVfxContext Context;
	if (!EntityGround(abyss::kHeroEntityId, Context.Target))
	{
		return;
	}
	Context.TargetActor = FindActor(abyss::kHeroEntityId);
	Context.Origin = Context.Point = Context.Target;
	if (Event.kind == abyss::PotionKind::Mp)
	{
		Context.bHasColor = true;
		Context.Color = AbyssWorldUtil::ColorFromRgb(0x4A8AFF);
		const FName Ids[] = { FName(TEXT("reward.mana")), FName(TEXT("reward.heal")) };
		PlayFirst(Ids, Context);
		return;
	}
	Play(FName(TEXT("reward.heal")), Context);
}

void UAbyssVfxSystem::HandleDodge(const abyss::EvDodgeStarted& Event)
{
	FAbyssVfxContext Context;
	Context.Origin = TileToGround(Event.from);
	Context.Target = Context.Point = TileToGround(Event.to);
	Context.Blow = FVector2D(Context.Target - Context.Origin).GetSafeNormal();
	Play(FName(TEXT("hero.dodge")), Context);
}

void UAbyssVfxSystem::HandleDash(const abyss::EvHeroDash& Event)
{
	if (Event.phase != abyss::EvHeroDash::Phase::Started)
	{
		return;
	}
	FAbyssVfxContext Context;
	Context.Origin = TileToGround(Event.from);
	Context.Target = Context.Point = TileToGround(Event.to);
	Context.Blow = FVector2D(Context.Target - Context.Origin).GetSafeNormal();
	Play(FName(TEXT("hero.dash")), Context);
}

void UAbyssVfxSystem::HandleTeleported(const abyss::EvEntityTeleported& Event)
{
	if (Event.reason != abyss::TeleportReason::EliteBlink)
	{
		return;   // skill teleports play skill.teleport (EvSkillVfx); dodge / portal / respawn have their own
	}
	FAbyssVfxContext Context;
	Context.Origin = TileToGround(Event.from);
	Context.Target = Context.Point = TileToGround(Event.to);
	Context.Blow = FVector2D(Context.Target - Context.Origin).GetSafeNormal();
	Play(FName(TEXT("teleport.blink")), Context);
}

void UAbyssVfxSystem::HandleTownPortal(const abyss::EvTownPortal& Event)
{
	switch (Event.phase)
	{
	case abyss::EvTownPortal::Phase::Started:
	{
		FAbyssVfxContext Context;
		if (!EntityGround(abyss::kHeroEntityId, Context.Origin))
		{
			return;
		}
		Context.OriginActor = FindActor(abyss::kHeroEntityId);
		Context.Target = Context.Point = Context.Origin;
		Stop(PortalHandle, false);
		PortalHandle = Play(FName(TEXT("portal.channel")), Context);
		break;
	}
	case abyss::EvTownPortal::Phase::Cancelled:
		Stop(PortalHandle, true);
		PortalHandle = 0;
		break;
	case abyss::EvTownPortal::Phase::Completed:
	{
		Stop(PortalHandle, false);
		PortalHandle = 0;
		FAbyssVfxContext Context;
		Context.Origin = Context.Target = Context.Point = TileToGround(Event.destination);
		Play(FName(TEXT("portal.arrive")), Context);
		break;
	}
	}
}

void UAbyssVfxSystem::HandleLootDropped(const abyss::EvLootDropped& Event)
{
	if (Event.quality == abyss::ItemQuality::Normal)
	{
		return;
	}
	FAbyssVfxContext Context;
	// At the bag's visual position (UAbyssWorldBuilder places the loot actor at pos + visualOffset).
	Context.Origin = Context.Target = Context.Point = TileToGround(Event.pos + Event.visualOffset);
	Context.bHasColor = true;
	Context.Color = AbyssVfxSystemPrivate::QualityColor(Event.quality);
	switch (Event.quality)
	{
	case abyss::ItemQuality::Magic:
		Play(FName(TEXT("loot.drop")), Context);
		break;
	case abyss::ItemQuality::Rare:
	{
		const FName Ids[] = { FName(TEXT("loot.drop.rare")), FName(TEXT("loot.drop")) };
		PlayFirst(Ids, Context);
		if (const std::string_view RareNs = AbyssCombatSpectacleRules::ResolveNiagaraAssetName("loot.rare"); !RareNs.empty())
		{
			SpawnNiagaraBurst(FName(*AbyssText::ToFString(RareNs)), Context.Origin, FRotator::ZeroRotator, Context.Color, 1.f);
		}
		break;
	}
	case abyss::ItemQuality::Legendary:
	case abyss::ItemQuality::Set:
	{
		const FName Ids[] = { Event.quality == abyss::ItemQuality::Set ? FName(TEXT("loot.drop.set")) : FName(TEXT("loot.drop.legendary")),
			FName(TEXT("loot.drop.legendary")), FName(TEXT("loot.drop")) };
		PlayFirst(Ids, Context);
		SpawnDynamicSpellLight(Context.Origin + FVector(0.0, 0.0, 160.0), Context.Color, 105.f, 680.f, 0.05f, 0.25f, 0.85f, true);
		const std::string_view LootNs = AbyssCombatSpectacleRules::ResolveNiagaraAssetName(
			Event.quality == abyss::ItemQuality::Set ? "loot.set" : "loot.legendary");
		if (!LootNs.empty())
		{
			SpawnNiagaraBurst(FName(*AbyssText::ToFString(LootNs)), Context.Origin, FRotator::ZeroRotator, Context.Color, 1.f);
		}
		break;
	}
	case abyss::ItemQuality::Normal:
		break;
	}
}

void UAbyssVfxSystem::HandleQuestUpdate(const abyss::EvQuestUpdate& Event)
{
	if (Event.kind != abyss::EvQuestUpdate::Kind::Progress || !Event.hasFrom)
	{
		return;
	}
	FAbyssVfxContext Context;
	Context.Origin = Context.Target = Context.Point = TileToGround(Event.from);
	Context.TargetActor = FindActor(abyss::kHeroEntityId);
	Play(FName(TEXT("quest.pop")), Context);
}

void UAbyssVfxSystem::HandleSkillVfx(const abyss::EvSkillVfx& Event)
{
	using namespace AbyssVfxSystemPrivate;
	FAbyssVfxContext Context;
	// Origin layers ride the caster only while it stands where the core released from (CasterOriginToleranceCm): a blink
	// already moved the actor (EvEntityTeleported is presented first), a trap / ground tick releases at its centre.
	AActor* Caster = FindActor(Event.caster);
	const FVector EventOrigin = TileToGround(Event.origin);
	const bool bCasterAtOrigin = Caster != nullptr
		&& FVector::DistSquared2D(Caster->GetActorLocation(), EventOrigin) <= FMath::Square(CasterOriginToleranceCm);
	Context.OriginActor = bCasterAtOrigin ? Caster : nullptr;
	Context.Origin = bCasterAtOrigin ? Caster->GetActorLocation() : EventOrigin;
	Context.Point = TileToGround(Event.point);
	Context.TargetActor = FindActor(Event.target);
	Context.Target = Context.TargetActor.IsValid() ? Context.TargetActor->GetActorLocation() : Context.Point;
	for (size_t Index = 0; Index < Event.points.size(); ++Index)
	{
		Context.Points.Add(TileToGround(Event.points[Index]));
		// C14: the monster the core resolved at this point (chain links), so the point follows it.
		AActor* PointActor = Index < Event.pointTargets.size() ? FindActor(Event.pointTargets[Index]) : nullptr;
		Context.PointActors.Add(TWeakObjectPtr<AActor>(PointActor));
	}
	Context.StaggerMs = static_cast<float>(Event.staggerMs);
	Context.RadiusCm = static_cast<float>(Event.radius * AbyssUnits::TileUU);
	// C14 (4): the core's cast direction (cones, lines, projectiles, chains, blinks) - the volley / line / bolt is drawn
	// exactly where the core aimed, not re-derived from actors that lag the sim; else origin -> target / point.
	FVector2D Delta(Event.dir.x, Event.dir.y);
	if (Delta.IsNearlyZero())
	{
		Delta = FVector2D(Context.Target - Context.Origin);
	}
	if (Delta.IsNearlyZero() && Caster != nullptr)
	{
		// A release away from the caster (trap / ground tick centre): from the caster toward it; on the caster: its facing.
		Delta = FVector2D(Context.Target - Caster->GetActorLocation());
		if (Delta.IsNearlyZero())
		{
			const FVector Forward = Caster->GetActorForwardVector();
			Delta = FVector2D(Forward.X, Forward.Y);
		}
	}
	Context.Blow = Delta.IsNearlyZero() ? FVector2D(1.0, 0.0) : Delta.GetSafeNormal();
	const abyss::SkillDef* Skill = nullptr;
	if (const UAbyssGameInstance* GameInstance = UAbyssGameInstance::Get(this))
	{
		if (const abyss::DataStore* Data = GameInstance->GetData())
		{
			Skill = Data->FindSkill(Event.skillId);
			if (Skill != nullptr)
			{
				if (Skill->port.coneDeg > 0.0)
				{
					Context.FanConeDeg = static_cast<float>(Skill->port.coneDeg);   // C4 multishot cone (core geometry)
				}
				Context.bHasElement = true;
				Context.Element = Skill->damageType;
				if (Skill->impactColor != 0)
				{
					Context.bHasColor = true;
					Context.Color = AbyssWorldUtil::ColorFromRgb(Skill->impactColor);
				}
				if (Context.RadiusCm <= 0.f && Skill->aoeRadius > 0.0)
				{
					Context.RadiusCm = static_cast<float>(Skill->aoeRadius * AbyssUnits::TileUU);
				}
			}
		}
	}
	if (Context.RadiusCm <= 0.f)
	{
		Context.RadiusCm = 100.f;
	}
	const FName Ids[] = { MakeId(TEXT("skill."), Event.vfxId), MakeId(TEXT("skill."), Event.skillId), FName(TEXT("skill.default")) };
	PlayFirst(Ids, Context);
	// Dynamic spell blast point light + optional element Niagara system.
	{
		const FLinearColor SpellColor = Context.bHasColor ? Context.Color
			: Library.ElementPalette(Context.bHasElement ? Context.Element : abyss::DamageType::Physical).Core;
		const FVector BlastPos = Context.Point + FVector(0.0, 0.0, 110.0);
		const float BlastRadius = FMath::Clamp(Context.RadiusCm * 2.4f, 420.f, 920.f);
		SpawnDynamicSpellLight(BlastPos, SpellColor, 68.f, BlastRadius, 0.04f, 0.08f, 0.42f, true);
		const FString ElemKey = FString(TEXT("skill.")) + AbyssText::ToFString(abyss::EnumName(Context.Element)).ToLower();
		const std::string ElemStd = AbyssText::ToStd(ElemKey);
		const std::string_view SkillNs = AbyssCombatSpectacleRules::ResolveNiagaraAssetName(ElemStd);
		if (!SkillNs.empty())
		{
			const FRotator BlastRot(0.f, FMath::RadiansToDegrees(FMath::Atan2(Context.Blow.Y, Context.Blow.X)), 0.f);
			SpawnNiagaraBurst(FName(*AbyssText::ToFString(SkillNs)), BlastPos, BlastRot, SpellColor, 1.f);
		}
	}
	if (Skill != nullptr && Skill->hasArrowDelay && Skill->port.coneDeg > 0.0)
	{
		LaunchPerTargetArrows(Event, *Skill);
	}
}

void UAbyssVfxSystem::LaunchPerTargetArrows(const abyss::EvSkillVfx& Event, const abyss::SkillDef& Skill)
{
	using namespace AbyssVfxSystemPrivate;
	// The arrows leave at the core's release time (EvSkillVfx::atMs), so each one reaches its monster on the render frame
	// its core hit lands (release + SkillArrowDelayMs). Not the frame's snapshot time: one host frame dispatches the
	// events of up to maxStepsPerFrame steps, and the release may have run up to three steps before the last one.
	double LaunchMs = Event.atMs;
	if (LaunchMs < 0.0)
	{
		// An unstamped event (not a hero skill): the last simulated step.
		const UAbyssSimDriver* Driver = UAbyssSimDriver::Get(this);
		const abyss::Snapshot* Snap = Driver != nullptr ? Driver->GetSnapshotIndex().GetSnapshot() : nullptr;
		LaunchMs = Snap != nullptr ? Snap->simNowMs : RenderSimMs;
	}
	const size_t Count = FMath::Min(Event.points.size(), Event.pointTargets.size());
	for (size_t Index = 0; Index < Count; ++Index)
	{
		const abyss::EntityId TargetId = Event.pointTargets[Index];
		if (TargetId == abyss::kNoEntity || FindActor(TargetId) == nullptr)
		{
			continue;
		}
		const double TravelMs = abyss::SkillArrowDelayMs(Skill, Event.origin, Event.points[Index]);
		if (!(TravelMs > 0.0))
		{
			continue;
		}
		abyss::EvProjectileLaunched Arrow;
		Arrow.projectile = VisualProjectileBit | (NextVisualProjectile++ & ~VisualProjectileBit);
		Arrow.kind = abyss::ProjectileKind::HeroSkill;
		Arrow.source = Event.caster;
		Arrow.target = TargetId;
		Arrow.from = Event.origin;
		Arrow.to = Event.points[Index];
		Arrow.launchMs = LaunchMs;
		Arrow.travelMs = TravelMs;
		Arrow.vfxId = Event.vfxId.empty() ? Skill.id : Event.vfxId;   // proj.multishot (alias of proj.arrow)
		Arrow.color = Skill.impactColor;
		HandleProjectileLaunched(Arrow);
		if (FProjectile* Launched = Projectiles.Find(Arrow.projectile))
		{
			Launched->bVisualOnly = true;
		}
	}
}

// =====================================================================================================================
// Status loops (R8)
// =====================================================================================================================

FName UAbyssVfxSystem::StatusRecipeId(abyss::StatusType Type) const
{
	return AbyssVfxSystemPrivate::MakeId(TEXT("status."), abyss::EnumName(Type));
}

void UAbyssVfxSystem::UpdateStatusLoops(const abyss::Snapshot& Snap)
{
	TMap<uint64, bool> Wanted;
	auto Want = [&Wanted](abyss::EntityId Id, uint32 Mask)
	{
		for (uint32 Bit = 0; Bit < static_cast<uint32>(abyss::EnumCount<abyss::StatusType>()); ++Bit)
		{
			if ((Mask & (1u << Bit)) != 0u)
			{
				Wanted.Add((static_cast<uint64>(Id) << 8) | Bit, true);
			}
		}
	};
	if (Snap.hero.life == abyss::HeroLife::Alive)
	{
		Want(abyss::kHeroEntityId, Snap.hero.statusMask);
	}
	for (const abyss::MonsterView& Monster : Snap.monsters)
	{
		if (Monster.alive && Monster.statusMask != 0u)
		{
			Want(Monster.id, Monster.statusMask);
		}
	}
	// stop the loops that are no longer wanted
	for (auto It = StatusLoops.CreateIterator(); It; ++It)
	{
		if (!Wanted.Contains(It.Key()))
		{
			Stop(It.Value(), false);
			It.RemoveCurrent();
		}
	}
	// start the new ones
	for (const TPair<uint64, bool>& Pair : Wanted)
	{
		if (StatusLoops.Contains(Pair.Key))
		{
			continue;
		}
		const abyss::EntityId Id = static_cast<abyss::EntityId>(Pair.Key >> 8);
		const abyss::StatusType Type = static_cast<abyss::StatusType>(Pair.Key & 0xFFu);
		AActor* Actor = FindActor(Id);
		if (Actor == nullptr)
		{
			continue;
		}
		FAbyssVfxContext Context;
		Context.Origin = Context.Target = Context.Point = Actor->GetActorLocation();
		Context.OriginActor = Actor;
		Context.TargetActor = Actor;
		const int32 Handle = Play(StatusRecipeId(Type), Context);
		StatusLoops.Add(Pair.Key, Handle);   // 0 when the recipe does not exist: remembered, not retried every frame
	}
}

// =====================================================================================================================
// 3A desktop spectacle: dynamic shadow-casting spell lights, Niagara runtime spawner, and fractured physics debris
// =====================================================================================================================

void UAbyssVfxSystem::SpawnDynamicSpellLight(const FVector& WorldPos, const FLinearColor& Color, float Intensity,
	float RadiusCm, float AttackSec, float HoldSec, float DecaySec, bool bPreferShadows)
{
	if (!DynamicLightPool.IsValid())
	{
		return;
	}
	DynamicLightPool->SpawnBurstLight(WorldPos, Color, Intensity, RadiusCm, AttackSec, HoldSec, DecaySec, bPreferShadows);
}

void UAbyssVfxSystem::UpdateDynamicLightPool(float RealDeltaSec, const abyss::Snapshot& Snap)
{
	if (!DynamicLightPool.IsValid() || !EnsureRenderer() || RenderActor == nullptr)
	{
		return;
	}
	DynamicLightPool->EnsurePool(*RenderActor, DynamicPointLights);

	TArray<FAbyssDynamicLightRequest, TInlineAllocator<32>> FrameLights;

	// 1. Active VFX recipe lights (camp hearths, Pit lamps, burning hazards, resonance aura; skip hero halo).
	for (const FLight& Light : Lights)
	{
		if (Light.Handle == HeroHaloHandle)
		{
			continue;
		}
		const float Alpha = LightAlphaNow(Light);
		if (Alpha <= UE_KINDA_SMALL_NUMBER || Light.RadiusCm <= 1.f)
		{
			continue;
		}
		FAbyssDynamicLightRequest& Req = FrameLights.AddDefaulted_GetRef();
		const FVector BasePos = AnchorPosition(Light.Anchor);
		Req.SourceKey = 0x1000000000000000ull | static_cast<uint64>(static_cast<uint32>(Light.Handle));
		Req.Location = BasePos + FVector(0.0, 0.0, FMath::Max(65.f, Light.HeightCm));
		Req.Color = Light.Color;
		Req.Intensity = FMath::Clamp(Alpha * 68.f, 8.f, 85.f);
		Req.AttenuationRadiusCm = FMath::Clamp(Light.RadiusCm * 2.2f, 320.f, 950.f);
		Req.bBurst = false;
		Req.bPreferShadows = Light.RadiusCm >= 180.f;
	}

	// 2. Flying projectiles illuminate ground, walls, and volumetric fog along their flight path.
	for (const TPair<uint32, FProjectile>& Pair : Projectiles)
	{
		const FProjectile& Proj = Pair.Value;
		FAbyssDynamicLightRequest& Req = FrameLights.AddDefaulted_GetRef();
		Req.SourceKey = 0x2000000000000000ull | static_cast<uint64>(Proj.Id);
		Req.Location = Proj.Position + FVector(0.0, 0.0, 45.0);
		Req.Color = Proj.bHasColor ? Proj.Color : FLinearColor(1.f, 0.55f, 0.22f, 1.f);
		Req.Intensity = 42.f;
		Req.AttenuationRadiusCm = 420.f;
		Req.bBurst = true;
		Req.bPreferShadows = false;
	}

	// 3. Towering Legendary and Set ground loot pillars cast real volumetric light shafts.
	for (const abyss::GroundItemView& Drop : Snap.groundItems)
	{
		if (Drop.quality != abyss::ItemQuality::Legendary && Drop.quality != abyss::ItemQuality::Set)
		{
			continue;
		}
		FAbyssDynamicLightRequest& Req = FrameLights.AddDefaulted_GetRef();
		const FVector DropPos = TileToGround(Drop.pos + Drop.visualOffset);
		Req.SourceKey = 0x3000000000000000ull | static_cast<uint64>(Drop.id);
		Req.Location = DropPos + FVector(0.0, 0.0, 150.0);
		Req.Color = AbyssVfxSystemPrivate::QualityColor(Drop.quality);
		Req.Intensity = 52.f;
		Req.AttenuationRadiusCm = 520.f;
		Req.bBurst = false;
		Req.bPreferShadows = true;
	}

	DynamicLightPool->Update(RealDeltaSec, CameraFocus, FrameLights, DynamicPointLights, Quality.Tier, Quality.bMobile);
}

UNiagaraSystem* UAbyssVfxSystem::LoadNiagaraSystem(FName SystemName)
{
	if (SystemName.IsNone())
	{
		return nullptr;
	}
	if (const TObjectPtr<UNiagaraSystem>* Cached = NiagaraCache.Find(SystemName))
	{
		return Cached->Get();
	}
	if (MissingNiagaraSystems.Contains(SystemName))
	{
		return nullptr;
	}
	const FString PackagePath = FString::Printf(TEXT("/Game/Abyssfire/VFX/Niagara/%s"), *SystemName.ToString());
	if (!FPackageName::DoesPackageExist(PackagePath))
	{
		MissingNiagaraSystems.Add(SystemName);
		return nullptr;
	}
	const FString ObjectPath = FString::Printf(TEXT("%s.%s"), *PackagePath, *SystemName.ToString());
	UNiagaraSystem* Loaded = LoadObject<UNiagaraSystem>(nullptr, *ObjectPath);
	if (Loaded != nullptr)
	{
		NiagaraCache.Add(SystemName, Loaded);
	}
	else
	{
		MissingNiagaraSystems.Add(SystemName);
	}
	return Loaded;
}

UNiagaraComponent* UAbyssVfxSystem::SpawnNiagaraBurst(FName SystemName, const FVector& WorldPos,
	const FRotator& Rotation, const FLinearColor& Color, float Scale)
{
	UWorld* OwningWorld = GetWorld();
	if (OwningWorld == nullptr || !OwningWorld->HasBegunPlay())
	{
		return nullptr;
	}
	UNiagaraSystem* System = LoadNiagaraSystem(SystemName);
	if (System == nullptr)
	{
		return nullptr;
	}
	const float ClampedScale = FMath::Clamp(Scale, 0.1f, 8.f);
	UNiagaraComponent* Comp = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
		OwningWorld, System, WorldPos, Rotation, FVector(ClampedScale), /*bAutoDestroy*/ true, /*bAutoActivate*/ true,
		ENCPoolMethod::AutoRelease, /*bPreCullCheck*/ true);
	if (Comp != nullptr)
	{
		Comp->SetVariableLinearColor(FName(TEXT("User.Color")), Color);
		Comp->SetColorParameter(FName(TEXT("Color")), Color);
	}
	return Comp;
}

UNiagaraComponent* UAbyssVfxSystem::SpawnNiagaraAttached(FName SystemName, USceneComponent* AttachTo,
	FName SocketName, const FLinearColor& Color, float Scale, bool bPooled)
{
	if (AttachTo == nullptr)
	{
		return nullptr;
	}
	UNiagaraSystem* System = LoadNiagaraSystem(SystemName);
	if (System == nullptr)
	{
		return nullptr;
	}
	const float ClampedScale = FMath::Clamp(Scale, 0.1f, 8.f);
	const ENCPoolMethod PoolMethod = bPooled ? ENCPoolMethod::AutoRelease : ENCPoolMethod::None;
	UNiagaraComponent* Comp = UNiagaraFunctionLibrary::SpawnSystemAttached(
		System, AttachTo, SocketName, FVector::ZeroVector, FRotator::ZeroRotator, FVector(ClampedScale),
		EAttachLocation::SnapToTarget, /*bAutoDestroy*/ bPooled, PoolMethod, /*bAutoActivate*/ true,
		/*bPreCullCheck*/ true);
	if (Comp != nullptr)
	{
		Comp->SetVariableLinearColor(FName(TEXT("User.Color")), Color);
		Comp->SetColorParameter(FName(TEXT("Color")), Color);
	}
	return Comp;
}

UStaticMesh* UAbyssVfxSystem::LoadDebrisChunkMesh(FName PropId, int32 VariantIndex)
{
	if (!PropId.IsNone())
	{
		// Match asset-forge's PascalCase + unpadded index naming: SM_Frac_{Barrel,TarCask,Crate,AshUrn,BoneCairn,Barricade}_{0..3}.
		const std::string StemStd = AbyssCombatSpectacleRules::PropIdToDebrisStem(AbyssText::ToStd(PropId.ToString()));
		if (!StemStd.empty())
		{
			const FString Stem = AbyssText::ToFString(StemStd);
			const FName MeshName(*FString::Printf(TEXT("SM_Frac_%s_%d"), *Stem, VariantIndex));
			if (const TObjectPtr<UStaticMesh>* Cached = DebrisMeshCache.Find(MeshName))
			{
				return Cached->Get();
			}
			if (!MissingDebrisMeshes.Contains(MeshName))
			{
				const FString PackagePath = FString::Printf(TEXT("/Game/Abyssfire/Meshes/Destructibles/%s"), *MeshName.ToString());
				if (FPackageName::DoesPackageExist(PackagePath))
				{
					const FString ObjectPath = FString::Printf(TEXT("%s.%s"), *PackagePath, *MeshName.ToString());
					if (UStaticMesh* Loaded = LoadObject<UStaticMesh>(nullptr, *ObjectPath))
					{
						DebrisMeshCache.Add(MeshName, Loaded);
						return Loaded;
					}
				}
				MissingDebrisMeshes.Add(MeshName);
			}
		}
	}
	if (FallbackDebrisCube == nullptr)
	{
		FallbackDebrisCube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	}
	return FallbackDebrisCube.Get();
}

int32 UAbyssVfxSystem::GetActiveDebrisDrawCallCount() const
{
	int32 ActiveBatches = 0;
	for (const FDebrisPool& Pool : DebrisPools)
	{
		if (Pool.UsedLastFrame > 0)
		{
			++ActiveBatches;
		}
	}
	return ActiveBatches;
}

int32 UAbyssVfxSystem::FindOrCreateDebrisPool(UStaticMesh* Mesh, bool bUsingFallback, bool bCastShadow)
{
	if (Mesh == nullptr || !EnsureRenderer() || RenderActor == nullptr || RenderActor->GetRootComponent() == nullptr)
	{
		return INDEX_NONE;
	}
	for (int32 PoolIdx = 0; PoolIdx < DebrisPools.Num(); ++PoolIdx)
	{
		if (DebrisPools[PoolIdx].Mesh.Get() == Mesh)
		{
			if (UInstancedStaticMeshComponent* Existing = DebrisIsmComponents.IsValidIndex(DebrisPools[PoolIdx].ComponentIndex)
				? DebrisIsmComponents[DebrisPools[PoolIdx].ComponentIndex].Get() : nullptr)
			{
				Existing->SetCastShadow(bCastShadow);
			}
			return PoolIdx;
		}
	}

	const int32 CompIdx = DebrisIsmComponents.Num();
	UInstancedStaticMeshComponent* Comp = NewObject<UInstancedStaticMeshComponent>(RenderActor.Get(),
		FName(*FString::Printf(TEXT("AbyssDebrisISM_%02d"), CompIdx)));
	Comp->SetMobility(EComponentMobility::Movable);
	Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Comp->SetGenerateOverlapEvents(false);
	Comp->SetCanEverAffectNavigation(false);
	Comp->SetCastShadow(bCastShadow);
	Comp->SetStaticMesh(Mesh);
	if (bUsingFallback)
	{
		if (FallbackDebrisMaterial == nullptr && MeshMaterial != nullptr)
		{
			FallbackDebrisMaterial = UMaterialInstanceDynamic::Create(MeshMaterial.Get(), this);
			if (FallbackDebrisMaterial != nullptr)
			{
				FallbackDebrisMaterial->SetVectorParameterValue(FName(TEXT("Color")), FLinearColor(0.30f, 0.23f, 0.17f, 1.f));
				FallbackDebrisMaterial->SetVectorParameterValue(FName(TEXT("Tint")), FLinearColor(0.30f, 0.23f, 0.17f, 1.f));
			}
		}
		if (FallbackDebrisMaterial != nullptr)
		{
			Comp->SetMaterial(0, FallbackDebrisMaterial.Get());
			Comp->SetCustomPrimitiveDataVector4(0, FVector4(0.30f, 0.23f, 0.17f, 1.0f));
		}
	}
	Comp->SetVisibility(false);
	Comp->SetupAttachment(RenderActor->GetRootComponent());
	Comp->RegisterComponent();
	DebrisIsmComponents.Add(Comp);

	FDebrisPool& Pool = DebrisPools.AddDefaulted_GetRef();
	Pool.Mesh = Mesh;
	Pool.ComponentIndex = CompIdx;
	return DebrisPools.Num() - 1;
}

void UAbyssVfxSystem::FlushDebrisIsmPools()
{
	using namespace AbyssVfxSystemPrivate;
	for (FDebrisPool& Pool : DebrisPools)
	{
		Pool.Transforms.Reset();
	}
	for (const FDebrisChunk& Chunk : ActiveDebris)
	{
		if (!DebrisPools.IsValidIndex(Chunk.PoolIndex))
		{
			continue;
		}
		const float Fade = AbyssCombatSpectacleRules::ComputeDebrisFade(Chunk.AgeSec, Chunk.LifeSec);
		const FTransform Xf(Chunk.Rotation.Quaternion(), Chunk.Position, Chunk.BaseScale * FMath::Max(0.01f, Fade));
		DebrisPools[Chunk.PoolIndex].Transforms.Add(Xf);
	}
	for (FDebrisPool& Pool : DebrisPools)
	{
		UInstancedStaticMeshComponent* Comp = DebrisIsmComponents.IsValidIndex(Pool.ComponentIndex)
			? DebrisIsmComponents[Pool.ComponentIndex].Get() : nullptr;
		if (Comp == nullptr)
		{
			Pool.UsedLastFrame = 0;
			continue;
		}
		const int32 Used = Pool.Transforms.Num();
		if (Used == 0 && Pool.UsedLastFrame == 0)
		{
			continue;
		}
		if (Used > Pool.Capacity)
		{
			const int32 Grow = FMath::Max(Used - Pool.Capacity, 8);
			for (int32 Add = 0; Add < Grow; ++Add)
			{
				Comp->AddInstance(HiddenTransform(), /*bWorldSpace*/ false);
			}
			Pool.Capacity += Grow;
		}
		const int32 Touched = FMath::Max(Used, Pool.UsedLastFrame);
		Pool.Transforms.Reserve(Touched);
		for (int32 Index = Used; Index < Touched; ++Index)
		{
			Pool.Transforms.Add(HiddenTransform());
		}
		Comp->BatchUpdateInstancesTransforms(0, Pool.Transforms, /*bWorldSpace*/ false,
			/*bMarkRenderStateDirty*/ false, /*bTeleport*/ true);
		AbyssWorldUtil::MarkInstancesDirty(*Comp);
		Comp->SetVisibility(Used > 0);
		Pool.UsedLastFrame = Used;
	}
}

void UAbyssVfxSystem::SpawnFracturedDebris(FName PropId, const FVector& WorldPos, const FVector& HitDir, int32 ChunkCount)
{
	if (!EnsureRenderer() || RenderActor == nullptr)
	{
		return;
	}
	const int32 Count = FMath::Clamp(ChunkCount, 1, Quality.bMobile ? 5 : 14);
	FVector Dir = FVector(HitDir.X, HitDir.Y, 0.0).GetSafeNormal();
	if (Dir.IsNearlyZero())
	{
		Dir = FVector(1.0, 0.0, 0.0);
	}
	const bool bCastShadow = !Quality.bMobile && Quality.Tier >= 2;

	for (int32 i = 0; i < Count; ++i)
	{
		UStaticMesh* ChunkMesh = LoadDebrisChunkMesh(PropId, i % 4);
		if (ChunkMesh == nullptr)
		{
			continue;
		}
		const bool bUsingFallback = (ChunkMesh == FallbackDebrisCube.Get());
		const int32 PoolIdx = FindOrCreateDebrisPool(ChunkMesh, bUsingFallback, bCastShadow);
		if (PoolIdx == INDEX_NONE)
		{
			break;
		}
		// Pool cap: evict the oldest active debris chunk when hitting DebrisMaxChunks.
		if (ActiveDebris.Num() >= AbyssCombatSpectacleRules::DebrisMaxChunks)
		{
			int32 OldestIdx = 0;
			for (int32 Idx = 1; Idx < ActiveDebris.Num(); ++Idx)
			{
				if (ActiveDebris[Idx].AgeSec > ActiveDebris[OldestIdx].AgeSec)
				{
					OldestIdx = Idx;
				}
			}
			ActiveDebris.RemoveAtSwap(OldestIdx, EAllowShrinking::No);
		}

		FDebrisChunk& Chunk = ActiveDebris.AddDefaulted_GetRef();
		Chunk.PoolIndex = PoolIdx;
		Chunk.Position = WorldPos + FVector(Random.FRandRange(-22.f, 22.f), Random.FRandRange(-22.f, 22.f), Random.FRandRange(18.f, 58.f));
		const float AngleRad = FMath::DegreesToRadians(Random.FRandRange(-55.f, 55.f));
		const FVector SpreadDir(
			Dir.X * FMath::Cos(AngleRad) - Dir.Y * FMath::Sin(AngleRad),
			Dir.X * FMath::Sin(AngleRad) + Dir.Y * FMath::Cos(AngleRad),
			0.0);
		const float HorizSpeed = Random.FRandRange(140.f, 420.f);
		const float UpSpeed = Random.FRandRange(220.f, 520.f);
		Chunk.Velocity = SpreadDir * HorizSpeed + FVector(0.0, 0.0, UpSpeed);
		Chunk.Rotation = FRotator(Random.FRandRange(0.f, 360.f), Random.FRandRange(0.f, 360.f), Random.FRandRange(0.f, 360.f));
		Chunk.AngularVelDegS = FVector(
			Random.FRandRange(-520.f, 520.f),
			Random.FRandRange(-520.f, 520.f),
			Random.FRandRange(-520.f, 520.f));
		Chunk.BaseScale = bUsingFallback
			? FVector(Random.FRandRange(0.10f, 0.24f), Random.FRandRange(0.06f, 0.16f), Random.FRandRange(0.05f, 0.14f))
			: FVector(Random.FRandRange(0.85f, 1.15f));
		Chunk.AgeSec = 0.f;
		Chunk.LifeSec = AbyssCombatSpectacleRules::DebrisLifetimeSec;
		Chunk.bSettled = false;
	}
	FlushDebrisIsmPools();
}

void UAbyssVfxSystem::UpdateDebris(float DeltaSec)
{
	if (DeltaSec <= 0.f)
	{
		return;
	}
	if (ActiveDebris.Num() == 0)
	{
		if (GetActiveDebrisDrawCallCount() > 0)
		{
			FlushDebrisIsmPools();
		}
		return;
	}
	for (int32 Idx = ActiveDebris.Num() - 1; Idx >= 0; --Idx)
	{
		FDebrisChunk& Chunk = ActiveDebris[Idx];
		Chunk.AgeSec += DeltaSec;
		if (Chunk.AgeSec >= Chunk.LifeSec || !DebrisPools.IsValidIndex(Chunk.PoolIndex))
		{
			ActiveDebris.RemoveAtSwap(Idx, EAllowShrinking::No);
			continue;
		}
		if (!Chunk.bSettled)
		{
			Chunk.Velocity.Z += AbyssCombatSpectacleRules::DebrisGravityCmS2 * DeltaSec;
			Chunk.Position += Chunk.Velocity * DeltaSec;
			Chunk.Rotation.Pitch += Chunk.AngularVelDegS.X * DeltaSec;
			Chunk.Rotation.Yaw += Chunk.AngularVelDegS.Y * DeltaSec;
			Chunk.Rotation.Roll += Chunk.AngularVelDegS.Z * DeltaSec;

			const double FloorZ = GroundZ(Chunk.Position.X, Chunk.Position.Y) + 5.0;
			if (Chunk.Position.Z <= FloorZ)
			{
				Chunk.Position.Z = FloorZ;
				if (Chunk.Velocity.Z < -35.0)
				{
					Chunk.Velocity.Z = -Chunk.Velocity.Z * AbyssCombatSpectacleRules::DebrisRestitution;
					Chunk.Velocity.X *= AbyssCombatSpectacleRules::DebrisBounceFriction;
					Chunk.Velocity.Y *= AbyssCombatSpectacleRules::DebrisBounceFriction;
					Chunk.AngularVelDegS *= 0.62;
				}
				else
				{
					Chunk.Velocity = FVector::ZeroVector;
					Chunk.AngularVelDegS = FVector::ZeroVector;
					Chunk.bSettled = true;
				}
			}
		}
	}
	FlushDebrisIsmPools();
}

// =====================================================================================================================
// Wave 2: Bespoke Boss Unique active procs, Patron Boon Acquire & Labyrinth Rift Portal VFX
// =====================================================================================================================

void UAbyssVfxSystem::SpawnUniqueProcFx(FName ProcId, const FVector& WorldOrigin, const FVector& Dir, float RadiusCm)
{
	const std::string ProcStd = ProcId.IsNone() ? std::string() : AbyssText::ToStd(ProcId.ToString());
	const AbyssUniqueVfxRules::FUniqueVfxSpec* Spec = AbyssUniqueVfxRules::FindUniqueProcSpec(ProcStd);
	if (Spec == nullptr)
	{
		Spec = &AbyssUniqueVfxRules::UniqueProcSpecs[0];
	}

	const FLinearColor Color(Spec->ColorLinearRgb[0], Spec->ColorLinearRgb[1], Spec->ColorLinearRgb[2], 1.f);
	const FVector2D FlatDir(Dir.X, Dir.Y);
	const FVector2D UnitDir = FlatDir.IsNearlyZero() ? FVector2D(1.0, 0.0) : FlatDir.GetSafeNormal();
	const FRotator BurstRot(0.f, FMath::RadiansToDegrees(FMath::Atan2(UnitDir.Y, UnitDir.X)), 0.f);
	const float EffectiveRadius = RadiusCm > 1.f ? RadiusCm : Spec->DefaultRadiusCm;
	const float NiagaraScale = AbyssUniqueVfxRules::ComputeScaledBurstMultiplier(*Spec, EffectiveRadius);
	const FVector FxPos = WorldOrigin + FVector(0.0, 0.0, 65.0);

	// 1. Cooked Niagara GPU burst, with graceful ISM/particle recipe fallback when uncooked.
	const FName SystemName(*AbyssText::ToFString(Spec->NiagaraAssetName));
	UNiagaraComponent* Spawned = SpawnNiagaraBurst(SystemName, FxPos, BurstRot, Color, NiagaraScale);
	if (Spawned == nullptr)
	{
		FAbyssVfxContext Context;
		Context.Origin = WorldOrigin;
		Context.Point = WorldOrigin;
		Context.Target = WorldOrigin + FVector(UnitDir.X * EffectiveRadius, UnitDir.Y * EffectiveRadius, 0.0);
		Context.Blow = UnitDir;
		Context.RadiusCm = EffectiveRadius;
		Context.bBig = true;
		Context.bHasColor = true;
		Context.Color = Color;
		const FName FallbackIds[] = {
			FName(*AbyssText::ToFString(Spec->FallbackRecipes[0])),
			FName(*AbyssText::ToFString(Spec->FallbackRecipes[1])),
			FName(TEXT("hit.impact.heavy")),
		};
		PlayFirst(FallbackIds, Context);
	}

	// 2. Candela-calibrated dynamic spell light (strictly clamped to 45..135 cd).
	const float CalibratedCd = AbyssUniqueVfxRules::ClampCandela(Spec->LightIntensityCd);
	const float LightRadius = FMath::Max(Spec->LightRadiusCm, EffectiveRadius * 1.45f);
	SpawnDynamicSpellLight(WorldOrigin + FVector(0.0, 0.0, 105.0), Color, CalibratedCd, LightRadius,
		Spec->LightAttackSec, Spec->LightHoldSec, Spec->LightDecaySec, /*bPreferShadows*/ true);

	// 3. Camera shake + directional impulse kick.
	if (Spec->CameraShakeIntensity > 0.f)
	{
		RequestShake(Spec->CameraShakeDurationMs, Spec->CameraShakeIntensity);
	}
	if (Spec->CameraKickCm > 0.f)
	{
		OnDirectionalKick.Broadcast(UnitDir, Spec->CameraKickCm, Spec->CameraKickDurationSec);
	}

	// 4. Associated Wave 2 / Wave 4 SFX cue.
	if (!Spec->SfxCueId.empty())
	{
		if (UAbyssAudioSystem* Audio = UAbyssAudioSystem::Get(this))
		{
			const FVector2D TilePos(WorldOrigin.X / AbyssUnits::TileUU, WorldOrigin.Y / AbyssUnits::TileUU);
			const FName CueName(*AbyssText::ToFString(Spec->SfxCueId));
			if (AbyssUniqueVfxRules::FindWave4SfxCue(Spec->SfxCueId) != nullptr)
			{
				Audio->PlayWave4Cue(CueName, TilePos);
			}
			else
			{
				Audio->PlayWave2Cue(CueName, TilePos);
			}
		}
	}
}

void UAbyssVfxSystem::SpawnBoonAcquireFx(FName PatronId, const FVector& WorldPos)
{
	const std::string PatronStd = PatronId.IsNone() ? std::string() : AbyssText::ToStd(PatronId.ToString());
	const AbyssUniqueVfxRules::FUniqueVfxSpec& Spec = AbyssUniqueVfxRules::ResolveBoonAcquireSpec(PatronStd);

	const FLinearColor Color(Spec.ColorLinearRgb[0], Spec.ColorLinearRgb[1], Spec.ColorLinearRgb[2], 1.f);
	const FVector FxPos = WorldPos + FVector(0.0, 0.0, 45.0);
	const FName SystemName(*AbyssText::ToFString(Spec.NiagaraAssetName));
	UNiagaraComponent* Spawned = SpawnNiagaraBurst(SystemName, FxPos, FRotator::ZeroRotator, Color, Spec.BaseScale);
	if (Spawned == nullptr)
	{
		FAbyssVfxContext Context;
		Context.Origin = Context.Point = Context.Target = WorldPos;
		Context.RadiusCm = Spec.DefaultRadiusCm;
		Context.bBig = true;
		Context.bHasColor = true;
		Context.Color = Color;
		const FName FallbackIds[] = {
			FName(*AbyssText::ToFString(Spec.FallbackRecipes[0])),
			FName(*AbyssText::ToFString(Spec.FallbackRecipes[1])),
			FName(TEXT("hero.levelup")),
		};
		PlayFirst(FallbackIds, Context);
	}

	const float CalibratedCd = AbyssUniqueVfxRules::ClampCandela(Spec.LightIntensityCd);
	SpawnDynamicSpellLight(WorldPos + FVector(0.0, 0.0, 125.0), Color, CalibratedCd, Spec.LightRadiusCm,
		Spec.LightAttackSec, Spec.LightHoldSec, Spec.LightDecaySec, /*bPreferShadows*/ true);

	if (Spec.CameraShakeIntensity > 0.f)
	{
		RequestShake(Spec.CameraShakeDurationMs, Spec.CameraShakeIntensity);
	}
	if (!Spec.SfxCueId.empty())
	{
		if (UAbyssAudioSystem* Audio = UAbyssAudioSystem::Get(this))
		{
			const FVector2D TilePos(WorldPos.X / AbyssUnits::TileUU, WorldPos.Y / AbyssUnits::TileUU);
			Audio->PlayWave2Cue(FName(*AbyssText::ToFString(Spec.SfxCueId)), TilePos);
		}
	}
}

void UAbyssVfxSystem::SpawnLabyrinthRiftFx(const FVector& WorldPos)
{
	const AbyssUniqueVfxRules::FUniqueVfxSpec& Spec = AbyssUniqueVfxRules::LabyrinthRiftPortalSpec;
	const FLinearColor Color(Spec.ColorLinearRgb[0], Spec.ColorLinearRgb[1], Spec.ColorLinearRgb[2], 1.f);
	const FVector FxPos = WorldPos + FVector(0.0, 0.0, 80.0);
	const FName SystemName(*AbyssText::ToFString(Spec.NiagaraAssetName));
	UNiagaraComponent* Spawned = SpawnNiagaraBurst(SystemName, FxPos, FRotator::ZeroRotator, Color, Spec.BaseScale);
	if (Spawned == nullptr)
	{
		FAbyssVfxContext Context;
		Context.Origin = Context.Point = Context.Target = WorldPos;
		Context.RadiusCm = Spec.DefaultRadiusCm;
		Context.bBig = true;
		Context.bHasColor = true;
		Context.Color = Color;
		const FName FallbackIds[] = {
			FName(*AbyssText::ToFString(Spec.FallbackRecipes[0])),
			FName(*AbyssText::ToFString(Spec.FallbackRecipes[1])),
			FName(TEXT("exit.portal")),
		};
		PlayFirst(FallbackIds, Context);
	}

	const float CalibratedCd = AbyssUniqueVfxRules::ClampCandela(Spec.LightIntensityCd);
	SpawnDynamicSpellLight(WorldPos + FVector(0.0, 0.0, 145.0), Color, CalibratedCd, Spec.LightRadiusCm,
		Spec.LightAttackSec, Spec.LightHoldSec, Spec.LightDecaySec, /*bPreferShadows*/ true);

	if (Spec.CameraShakeIntensity > 0.f)
	{
		RequestShake(Spec.CameraShakeDurationMs, Spec.CameraShakeIntensity);
	}
	if (!Spec.SfxCueId.empty())
	{
		if (UAbyssAudioSystem* Audio = UAbyssAudioSystem::Get(this))
		{
			const FVector2D TilePos(WorldPos.X / AbyssUnits::TileUU, WorldPos.Y / AbyssUnits::TileUU);
			Audio->PlayWave2Cue(FName(*AbyssText::ToFString(Spec.SfxCueId)), TilePos);
		}
	}
}

void UAbyssVfxSystem::HandleUniqueProc(const abyss::EvUniqueProc& Event)
{
	const FVector WorldOrigin = TileToGround(Event.origin);
	const FVector Dir(Event.dir.x, Event.dir.y, 0.0);
	const float RadiusCm = Event.radius > 0.0 ? static_cast<float>(Event.radius * AbyssUnits::TileUU) : 0.f;
	const FName ProcName(*AbyssText::ToFString(Event.procId));
	SpawnUniqueProcFx(ProcName, WorldOrigin, Dir, RadiusCm);
}

void UAbyssVfxSystem::HandleLabyrinthBoonOffered(const abyss::EvLabyrinthBoonOffered& Event)
{
	FVector HeroPos = FVector::ZeroVector;
	if (!EntityGround(abyss::kHeroEntityId, HeroPos))
	{
		return;
	}
	const FLinearColor OfferColor = Event.cursed
		? FLinearColor(0.88f, 0.24f, 0.96f, 1.f)
		: FLinearColor(1.0f, 0.68f, 0.22f, 1.f);
	SpawnDynamicSpellLight(HeroPos + FVector(0.0, 0.0, 140.0), OfferColor,
		AbyssUniqueVfxRules::ClampCandela(92.f), 520.f, 0.04f, 0.14f, 0.42f, /*bPreferShadows*/ true);
}

void UAbyssVfxSystem::HandleLabyrinthBoonPicked(const abyss::EvLabyrinthBoonPicked& Event)
{
	FVector HeroPos = FVector::ZeroVector;
	if (!EntityGround(abyss::kHeroEntityId, HeroPos))
	{
		return;
	}
	const FName PatronName(*AbyssText::ToFString(abyss::EnumName(Event.patron)));
	SpawnBoonAcquireFx(PatronName, HeroPos);
}

void UAbyssVfxSystem::HandleLabyrinthFloorCleared(const abyss::EvLabyrinthFloorCleared& Event)
{
	FVector HeroPos = FVector::ZeroVector;
	if (!EntityGround(abyss::kHeroEntityId, HeroPos))
	{
		return;
	}
	SpawnLabyrinthRiftFx(HeroPos + FVector(0.0, 0.0, 10.0));
}

void UAbyssVfxSystem::HandleLabyrinthRunEnded(const abyss::EvLabyrinthRunEnded& Event)
{
	if (!Event.extracted)
	{
		return;
	}
	FVector HeroPos = FVector::ZeroVector;
	if (EntityGround(abyss::kHeroEntityId, HeroPos))
	{
		SpawnLabyrinthRiftFx(HeroPos);
	}
}

void UAbyssVfxSystem::HandleEmberTowerUpdated(const abyss::EvEmberTowerUpdated& Event)
{
	FVector HeroPos = FVector::ZeroVector;
	if (!EntityGround(abyss::kHeroEntityId, HeroPos))
	{
		return;
	}
	if (Event.action == "upgrade" || Event.action == "buyBlessing" || Event.action == "unlock" || Event.action == "unlockTower")
	{
		const FLinearColor EmberGold(1.0f, 0.66f, 0.18f, 1.f);
		SpawnNiagaraBurst(FName(TEXT("NS_AF_BoonAcquire")), HeroPos + FVector(0.0, 0.0, 45.0), FRotator::ZeroRotator, EmberGold, 1.0f);
		SpawnDynamicSpellLight(HeroPos + FVector(0.0, 0.0, 130.0), EmberGold,
			AbyssUniqueVfxRules::ClampCandela(98.f), 560.f, 0.03f, 0.12f, 0.40f, /*bPreferShadows*/ true);
	}
}

// =====================================================================================================================
// Wave 3: Dynamic Breach Fissure & Hero Visual Armor Tier Forge VFX
// =====================================================================================================================

void UAbyssVfxSystem::SpawnBreachFx(FName BreachFxKind, const FVector& WorldPos, float RadiusCm)
{
	const std::string KindStd = BreachFxKind.IsNone() ? std::string() : AbyssText::ToStd(BreachFxKind.ToString());
	const AbyssBreachPresentationRules::FBreachVfxSpec* Spec = AbyssBreachPresentationRules::FindBreachVfxSpec(KindStd);
	if (Spec == nullptr)
	{
		Spec = &AbyssBreachPresentationRules::BreachVfxSpecs[0];
	}

	const FLinearColor Color(Spec->ColorLinearRgb[0], Spec->ColorLinearRgb[1], Spec->ColorLinearRgb[2], 1.f);
	const float EffectiveRadius = RadiusCm > 1.f ? RadiusCm : Spec->DefaultRadiusCm;
	const float NiagaraScale = AbyssBreachPresentationRules::ComputeBreachBurstScale(*Spec, EffectiveRadius);
	const FVector FxPos = WorldPos + FVector(0.0, 0.0, 75.0);

	// 1. Cooked Niagara GPU burst, with graceful ISM/particle recipe fallback when uncooked.
	const FName SystemName(*AbyssText::ToFString(Spec->NiagaraAssetName));
	UNiagaraComponent* Spawned = SpawnNiagaraBurst(SystemName, FxPos, FRotator::ZeroRotator, Color, NiagaraScale);
	if (Spawned == nullptr)
	{
		FAbyssVfxContext Context;
		Context.Origin = Context.Point = Context.Target = WorldPos;
		Context.RadiusCm = EffectiveRadius;
		Context.bBig = true;
		Context.bHasColor = true;
		Context.Color = Color;
		const FName FallbackIds[] = {
			FName(*AbyssText::ToFString(Spec->FallbackRecipes[0])),
			FName(*AbyssText::ToFString(Spec->FallbackRecipes[1])),
			FName(TEXT("exit.portal")),
		};
		PlayFirst(FallbackIds, Context);
	}

	// 2. Candela-calibrated dynamic spell light (strictly clamped 50..135 cd <= 150 cd).
	const float CalibratedCd = AbyssBreachPresentationRules::ClampVfxCandela(Spec->LightIntensityCd);
	const float LightRadius = FMath::Max(Spec->LightRadiusCm, EffectiveRadius * 1.25f);
	SpawnDynamicSpellLight(WorldPos + FVector(0.0, 0.0, 140.0), Color, CalibratedCd, LightRadius,
		Spec->LightAttackSec, Spec->LightHoldSec, Spec->LightDecaySec, /*bPreferShadows*/ true);

	// 3. Camera shake & radial impulse kick.
	if (Spec->CameraShakeIntensity > 0.f)
	{
		RequestShake(Spec->CameraShakeDurationMs, Spec->CameraShakeIntensity);
	}
	if (Spec->CameraKickCm > 0.f)
	{
		FVector2D KickDir(1.0, 0.0);
		FVector HeroPos = FVector::ZeroVector;
		if (EntityGround(abyss::kHeroEntityId, HeroPos))
		{
			const FVector2D Delta(HeroPos.X - WorldPos.X, HeroPos.Y - WorldPos.Y);
			if (!Delta.IsNearlyZero())
			{
				KickDir = Delta.GetSafeNormal();
			}
		}
		OnDirectionalKick.Broadcast(KickDir, Spec->CameraKickCm, Spec->CameraKickDurationSec);
	}

	// 4. Associated Wave 3 SFX cue.
	if (!Spec->SfxCueId.empty())
	{
		if (UAbyssAudioSystem* Audio = UAbyssAudioSystem::Get(this))
		{
			const FVector2D TilePos(WorldPos.X / AbyssUnits::TileUU, WorldPos.Y / AbyssUnits::TileUU);
			Audio->PlayWave3Cue(FName(*AbyssText::ToFString(Spec->SfxCueId)), TilePos);
		}
	}
}

void UAbyssVfxSystem::SpawnArmorTierForgeFx(const FVector& WorldPos, int32 NewTier)
{
	const AbyssArmorTierRules::FArmorTierFlashSpec& Flash = AbyssArmorTierRules::ResolveArmorTierFlash(NewTier);
	const AbyssBreachPresentationRules::FBreachVfxSpec* ForgeSpec =
		AbyssBreachPresentationRules::FindBreachVfxSpec("armor_tier_forge");

	if (Flash.bTriggerForgeFx)
	{
		const FLinearColor Color(Flash.FlashColorLinearRgb[0], Flash.FlashColorLinearRgb[1], Flash.FlashColorLinearRgb[2], 1.f);
		const FVector FxPos = WorldPos + FVector(0.0, 0.0, 55.0);
		const FName SystemName = ForgeSpec != nullptr
			? FName(*AbyssText::ToFString(ForgeSpec->NiagaraAssetName))
			: FName(TEXT("NS_AF_ArmorTierForge"));
		UNiagaraComponent* Spawned = SpawnNiagaraBurst(SystemName, FxPos, FRotator::ZeroRotator, Color, Flash.NiagaraScale);
		if (Spawned == nullptr)
		{
			FAbyssVfxContext Context;
			Context.Origin = Context.Point = Context.Target = WorldPos;
			Context.RadiusCm = ForgeSpec != nullptr ? ForgeSpec->DefaultRadiusCm : 240.f;
			Context.bBig = true;
			Context.bHasColor = true;
			Context.Color = Color;
			const FName FallbackIds[] = {
				FName(TEXT("hero.levelup")),
				FName(TEXT("hero.resonance")),
			};
			PlayFirst(FallbackIds, Context);
		}

		const float CalibratedCd = AbyssArmorTierRules::ClampArmorLightCandela(Flash.LightIntensityCd);
		if (CalibratedCd > 0.f && Flash.LightRadiusCm > 0.f)
		{
			SpawnDynamicSpellLight(WorldPos + FVector(0.0, 0.0, 125.0), Color, CalibratedCd, Flash.LightRadiusCm,
				Flash.LightAttackSec, Flash.LightHoldSec, Flash.LightDecaySec, /*bPreferShadows*/ true);
		}
		if (Flash.CameraShakeIntensity > 0.f)
		{
			RequestShake(Flash.CameraShakeDurationMs, Flash.CameraShakeIntensity);
		}
	}

	if (!Flash.SfxCueId.empty())
	{
		if (UAbyssAudioSystem* Audio = UAbyssAudioSystem::Get(this))
		{
			Audio->PlayWave3UiCue(FName(*AbyssText::ToFString(Flash.SfxCueId)));
		}
	}
}

void UAbyssVfxSystem::HandleBreachOpened(const abyss::EvBreachOpened& Event)
{
	const float RadiusCm = static_cast<float>(FMath::Max(1.0, Event.radius) * AbyssUnits::TileUU);
	SpawnBreachFx(FName(TEXT("breach_open")), TileToGround(Event.pos), RadiusCm);
}

void UAbyssVfxSystem::HandleBreachWaveStarted(const abyss::EvBreachWaveStarted& Event)
{
	SpawnBreachFx(FName(TEXT("breach_wave")), TileToGround(Event.pos), Event.championWave ? 620.f : 480.f);
}

void UAbyssVfxSystem::HandleBreachSealed(const abyss::EvBreachSealed& Event)
{
	SpawnBreachFx(FName(TEXT("breach_seal")), TileToGround(Event.pos), 560.f);
}

void UAbyssVfxSystem::HandleBreachCollapsed(const abyss::EvBreachCollapsed& Event)
{
	SpawnBreachFx(FName(TEXT("breach_collapse")), TileToGround(Event.pos), 460.f);
}

void UAbyssVfxSystem::HandleArmorTierChanged(const abyss::EvArmorTierChanged& Event)
{
	FVector HeroGround = FVector::ZeroVector;
	if (!EntityGround(Event.hero, HeroGround))
	{
		EntityGround(abyss::kHeroEntityId, HeroGround);
	}
	SpawnArmorTierForgeFx(HeroGround, Event.newTier);
}

// =====================================================================================================================
// Wave 4: Chapter 2 Unique Procs & Volgan Eclipse VFX
// =====================================================================================================================

void UAbyssVfxSystem::SpawnChapter2Fx(FName FxId, const FVector& WorldPos, const FVector& Dir, float RadiusCm)
{
	const std::string IdStd = FxId.IsNone() ? std::string() : AbyssText::ToStd(FxId.ToString());
	const AbyssUniqueVfxRules::FUniqueVfxSpec* Spec = AbyssUniqueVfxRules::FindChapter2VfxSpec(IdStd);
	if (Spec == nullptr)
	{
		Spec = &AbyssUniqueVfxRules::Chapter2VfxSpecs[0];
	}

	const FLinearColor Color(Spec->ColorLinearRgb[0], Spec->ColorLinearRgb[1], Spec->ColorLinearRgb[2], 1.f);
	const FVector2D FlatDir(Dir.X, Dir.Y);
	const FVector2D UnitDir = FlatDir.IsNearlyZero() ? FVector2D(1.0, 0.0) : FlatDir.GetSafeNormal();
	const FRotator BurstRot(0.f, FMath::RadiansToDegrees(FMath::Atan2(UnitDir.Y, UnitDir.X)), 0.f);
	const float EffectiveRadius = RadiusCm > 1.f ? RadiusCm : Spec->DefaultRadiusCm;
	const float NiagaraScale = AbyssUniqueVfxRules::ComputeScaledBurstMultiplier(*Spec, EffectiveRadius);
	const FVector FxPos = WorldPos + FVector(0.0, 0.0, 55.0);

	// 1. Cooked Niagara GPU burst, with graceful ISM/particle recipe fallback when uncooked.
	const FName SystemName(*AbyssText::ToFString(Spec->NiagaraAssetName));
	UNiagaraComponent* Spawned = SpawnNiagaraBurst(SystemName, FxPos, BurstRot, Color, NiagaraScale);
	if (Spawned == nullptr)
	{
		FAbyssVfxContext Context;
		Context.Origin = WorldPos;
		Context.Point = WorldPos;
		Context.Target = WorldPos + FVector(UnitDir.X * EffectiveRadius, UnitDir.Y * EffectiveRadius, 0.0);
		Context.Blow = UnitDir;
		Context.RadiusCm = EffectiveRadius;
		Context.bBig = true;
		Context.bHasColor = true;
		Context.Color = Color;
		const FName FallbackIds[] = {
			FName(*AbyssText::ToFString(Spec->FallbackRecipes[0])),
			FName(*AbyssText::ToFString(Spec->FallbackRecipes[1])),
			FName(TEXT("skill.arcane")),
		};
		PlayFirst(FallbackIds, Context);
	}

	// 2. Candela-calibrated dynamic spell light (strictly clamped to 55..135 cd <= 150 cd).
	const float CalibratedCd = AbyssUniqueVfxRules::ClampChapter2Candela(Spec->LightIntensityCd);
	const float LightRadius = FMath::Max(Spec->LightRadiusCm, EffectiveRadius * 1.35f);
	SpawnDynamicSpellLight(WorldPos + FVector(0.0, 0.0, 110.0), Color, CalibratedCd, LightRadius,
		Spec->LightAttackSec, Spec->LightHoldSec, Spec->LightDecaySec, /*bPreferShadows*/ true);

	// 3. Camera shake & directional impulse kick.
	if (Spec->CameraShakeIntensity > 0.f)
	{
		RequestShake(Spec->CameraShakeDurationMs, Spec->CameraShakeIntensity);
	}
	if (Spec->CameraKickCm > 0.f)
	{
		OnDirectionalKick.Broadcast(UnitDir, Spec->CameraKickCm, Spec->CameraKickDurationSec);
	}

	// 4. Associated Wave 4 SFX cue.
	if (!Spec->SfxCueId.empty())
	{
		if (UAbyssAudioSystem* Audio = UAbyssAudioSystem::Get(this))
		{
			const FVector2D TilePos(WorldPos.X / AbyssUnits::TileUU, WorldPos.Y / AbyssUnits::TileUU);
			Audio->PlayWave4Cue(FName(*AbyssText::ToFString(Spec->SfxCueId)), TilePos);
		}
	}
}

void UAbyssVfxSystem::HandleHazard(const abyss::EvHazard& Event)
{
	if (Event.abilityId == "moonbite")
	{
		const float RadiusCm = Event.shape.radius > 0.0
			? static_cast<float>(Event.shape.radius * AbyssUnits::TileUU)
			: 240.f;
		SpawnChapter2Fx(FName(TEXT("moonbite_pool")), TileToGround(Event.origin),
			FVector(Event.dir.x, Event.dir.y, 0.0), RadiusCm);
	}
}
