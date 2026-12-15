// UAbyssWorldBuilder: the game world's IAbyssWorldView (ARCHITECTURE 6, README "Implementing the interfaces").
//
// * Zone: spawns an AAbyssZoneActor per zone from the snapshot (terrain, water, outcrops, palisades, decor, camps,
//   exits / sealed gate, story props, sun, post-process), starts the zone's looping VFX (campfires, torches, exits,
//   ambience) and the asset-library zone retention (web sheetKeepZones: 2 desktop, 1 touch).
// * Entities: one AAbyssCharacterActor per hero / monster / NPC / pet / escort (blob shadow on every tier, sun CSM cast
//   where the tier has one, P10), one AAbyssPropActor per ground item (its loot_<baseId> pickup mesh or the tinted bag;
//   magic and better loop loot.beam.<quality>, R17), potion, quest marker, lore pickup, hidden reward, event prop, soul
//   echo, defend target; all registered in UAbyssActorRegistry (the driver routes IAbyssPresenter events, the input
//   agent picks through it). Markers that the core never announced with EvEntitySpawned are reconciled from the
//   snapshot every frame.
// * Per frame (SyncFrame, before the UI root): interpolated transforms (Lerp(prevPos, pos, alpha), S1), facing, speed,
//   statuses; camera follow / shake / fades / story focus (AAbyssCameraRig) and the zone's view fit (CSM distance, fog
//   start); occlusion fade (R1); the target ring, selection rims (R16) and quest guide arrow; MPC_AF_Lighting (incl.
//   SunScale, InkScale); the VFX system tick; world widget placements for the UI (IAbyssWorldUi).
// * Camera / feel events: EvCameraShake (honours the camera-shake setting), EvCameraFlash, zone transition fades, hero
//   death / respawn fades, level-up flash + shake + zoom pulse, legendary drop flash, story focus / shake / flash steps,
//   dodge afterimages, equipment weapon meshes (I6).
// * Ground picking for the input agent: RaycastGround / PickGround (ray vs the terrain height field, no collision,
//   ue58-platform.md 8.4).
// * Presentation theme (dark remake U1, Private/World/AbyssThemeRules.h): characters, props and the elite crown of a zone
//   with a presentation theme resolve `<gameId>@<theme>` first (the theme comes from the map id of the snapshot / event
//   at hand, never from the zone build: the next zone's spawns arrive before it); zone loops play `<recipe>@<theme>`
//   when it exists; every frame the zone actor's mood state (dawn, Breach Rim blend) is updated, the ambience loop is
//   swapped when its recipe or tint changes and the mood's light scale reaches the VFX system; monsters get the mood's
//   wind-up tint; echo lore (spriteType echo) shows no mesh and, when read, a ghost figure frozen in its pose for 3 s
//   (manifest materials.MI_AF_Echo); the brightness setting biases the zone exposure.
// * Dark remake 2G (U3, Private/Actors/AbyssMonsterLookRules.h): a monster whose death leaves a husk holds its Death pose
//   (setup from UAbyssCorpseLayer::CorpseHoldFor) and is handed to the corpse layer on EvCorpseAdded (ReleaseCorpseActor);
//   map seeds and late views are spawned for it as posed husks (SpawnHuskActor). A fleeing monster walks / runs and a
//   blocker faces its heading even while it attacks; in a themed zone the elite marker is the Wave 2 sigil (absolute
//   scale on fx_elite, else fx_overhead); the zone's art warm-up covers every definition it can stand up.
// * Set pieces (dark remake U4, AAbyssZoneActor::BuildSetPieces): after a zone build the pieces' audio emitter spots go to
//   UAbyssAudioSystem::SetZoneEmitterSpots (Ashwheat's knocking doors); a bell cue the audio system plays
//   (OnCuePlayed) ripples the bell frame / the Boneyard Gate's bell; an echo a piece poses stands by that piece, turned
//   with it; a defend target standing on a yielding piece (the Boneyard Gate) hides it and takes its facing.
// * Dark remake 2G stage H (Private/World/AbyssWorldStateRules.h): the hero carries its Ashnumb stacks to its actor (the
//   band, mobile low the tint); an NPC the core hides while a story beat that names it is queued or playing (Marl, hidden
//   by M5's turn-in while cs_rf_finale focuses her) keeps its actor drawn, out of the live world, until that beat ends
//   (the director idle, a zone change, or a safety time), and a focus step on it focuses the kept actor.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/WeakInterfacePtr.h"

#include <string>
#include <string_view>

#include "abyss/sim/Events.h"
#include "abyss/sim/Snapshot.h"

#include "Framework/AbyssTypes.h"
#include "Framework/AbyssWorldView.h"
#include "World/AbyssWorldTypes.h"
#include "World/AbyssWorldUi.h"

#include "AbyssWorldBuilder.generated.h"

class AActor;
class AAbyssCameraRig;
/** The NPCs a story beat still needs (Private/World/AbyssWorldBuilder.cpp over AbyssWorldStateRules::FStoryNpcHolds). */
struct FAbyssStoryNpcHolds;
/** What the last quality refresh applied (Private/World/AbyssWorldBuilder.cpp over AbyssQualityRules::FRefreshState). */
struct FAbyssQualityRefresh;
class AAbyssCharacterActor;
class AAbyssPropActor;
class AAbyssZoneActor;
class APlayerController;
class UAbyssAssetLibrary;
class UAbyssAudioSystem;
class UAbyssGameInstance;
class UAbyssVfxSystem;
class UMaterialInterface;
class UMaterialParameterCollectionInstance;
class UPointLightComponent;
class USkeletalMeshComponent;
class UStaticMeshComponent;
struct FAbyssArtAsset;
struct FAbyssCharacterSetup;
struct FAbyssUserSettings;

namespace abyss
{
	class DataStore;
}

UCLASS()
class ABYSSFIRE_API UAbyssWorldBuilder : public UWorldSubsystem, public IAbyssWorldView
{
	GENERATED_BODY()

public:
	static UAbyssWorldBuilder* Get(const UObject* WorldContextObject);

	// ---- USubsystem ----
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	// ---- IAbyssWorldView ----
	virtual void BuildZone(const abyss::Snapshot& Snap) override;
	virtual void ClearZone() override;
	virtual void SpawnEntity(const abyss::EvEntitySpawned& Event, const abyss::Snapshot& Snap) override;
	virtual void DespawnEntity(const abyss::EvEntityDespawned& Event) override;
	virtual void SyncFrame(const abyss::Snapshot& Snap, const FAbyssFrameInfo& Frame) override;
	virtual double GetGroundHeight(double WorldX, double WorldY) const override;

	// ---- ground picking (input agent, ue58-platform.md 8.4) ----
	/** Ray vs the terrain height field (Z = 0 plane before a zone exists). Direction need not be normalised. */
	bool RaycastGround(const FVector& Origin, const FVector& Direction, FVector& OutHit) const;
	/** Viewport pixel -> ground point and fractional tile (world-map-nav.md 1.4). False above the horizon / off screen. */
	bool PickGround(const APlayerController& Controller, const FVector2D& ScreenPosition, FVector& OutWorld,
		abyss::Vec2& OutTile) const;

	// ---- world UI (UI agent) ----
	/**
	 * The UI agent's world-anchored widget layer (nameplates, HP bars, labels, floating combat text). Replays the
	 * current widgets. When the UI root object also implements IAbyssWorldUi it is found automatically.
	 */
	void SetWorldUi(IAbyssWorldUi* Ui);
	IAbyssWorldUi* GetWorldUi() const;

	// ---- queries ----
	AAbyssCameraRig* GetCameraRig() const { return CameraRig; }
	AAbyssZoneActor* GetZoneActor() const { return ZoneActor; }
	/** U6: what the sub-dungeon layer showed since this world began (the in-game autotest's probe). */
	const FAbyssSubDungeonProbe& GetSubDungeonProbe() const { return SubDungeonProbe; }
	/** U6: the zone's cleanse sequence plays this frame (the autotest's scene label). */
	bool IsCleanseSequencePlaying() const { return SubDungeonProbe.bCleansing; }
	AAbyssCharacterActor* FindCharacter(abyss::EntityId Id) const;
	AAbyssPropActor* FindProp(abyss::EntityId Id) const;
	const FAbyssQualityProfile& GetQualityProfile() const { return Quality; }

	// ---- corpse layer (dark remake U3, UAbyssCorpseLayer) ----
	/**
	 * Hands the dying actor of monster Id over to the corpse layer when it holds its Death pose for it (removed from the
	 * entity maps and the selection rims; its registry entry and nameplate go with the core's despawn). nullptr when it
	 * does not (its death fades as today).
	 */
	AAbyssCharacterActor* ReleaseCorpseActor(abyss::EntityId Id);
	/**
	 * A husk that did not die here (a map seed, a late view): an unregistered monster actor of DefId / ArtId at tile Pos
	 * facing YawDeg, set up to hold its Death pose (the caller poses it). nullptr when its art draws no husk.
	 */
	AAbyssCharacterActor* SpawnHuskActor(const std::string& DefId, const std::string& ArtId, const abyss::Vec2& Pos, float YawDeg);

	// ---- Wave 2: Ember Tower Sanctuary & Abyss Labyrinth 2.0 presentation hooks ----
	/** Updates Labyrinth mood, Cursed Blood-Moon fog/rim pulse, and adaptive 4-stem Labyrinth music context. */
	void SetLabyrinthVisualState(bool bInLabyrinth, bool bCursed, FName CursedModifierId, int32 FloorNumber);
	/** Updates Ember Tower 6-wing pedestals, Candela-calibrated lights (30..120 cd), and stage prop accents. */
	void SyncEmberTowerWingVisuals(const TArray<TPair<FName, int32>>& WingStages);
	/** Places or updates a Labyrinth Rift Gate or Boon Pedestal prop with safe fallback meshes. */
	void SpawnOrUpdateLabyrinthProp(FName PropId, const FVector& WorldPos, float YawDeg = 0.f);

	// ---- Wave 3: Dynamic Breach Fissure atmosphere/props & Hero Visual Armor Tier forwarding hooks ----
	/** Forwards Breach storm atmosphere state (crimson-violet volumetric haze & rim tint) to the active zone actor. */
	void SetBreachStormState(bool bActive, const FVector& WorldPos, float RadiusCm, int32 InstabilityTier);
	/** Forwards Breach Fissure prop placement/state (`SM_Prop_BreachFissureRift`) to the active zone actor. */
	void SpawnOrUpdateBreachFissureProp(int32 FissureId, const FVector& WorldPos, bool bActive);
	/** Forwards Hero Visual Armor Tier (1..3) skeletal mesh swap to the live hero character actor. */
	void SetHeroArmorVisualTier(int32 NewTier);

	// ---- Wave 4: Chapter 2 Volgan Act-3 Eclipse darkening & Root Barrow Gate forwarding hooks ----
	/** Forwards Volgan Act-3 Eclipse darkening state (`85 cd` lantern, pitch-indigo arena shroud) to the active zone actor. */
	void SetEclipseArenaState(bool bActive, const FVector& CenterWorld, float RadiusCm);
	/** Forwards Root Barrow Gate prop placement/seal state (`SM_Prop_RootBarrowGate`) to the active zone actor. */
	void SpawnOrUpdateRootBarrowGate(const FVector& WorldPos, bool bSealed);

	// ---- Immersive v0.40: Living 3D Title Screen Diorama & Class-Select Hero Preview ----
	/** Advances the lightweight Knellwatch hearth & bell-frame 3D diorama while in EAbyssAppState::MainMenu. */
	void TickTitleDiorama(float RealDeltaSec);
	/** Shows or swaps the live 3D hero class preview in the title diorama (Warrior / Mage / Rogue). */
	void SetTitlePreviewClass(abyss::ClassId Class, bool bShowHero);
	/** Destroys all transient title diorama actors before a game session builds its zone. */
	void ExitTitleDiorama();

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	struct FTrack
	{
		FVector2D Prev = FVector2D::ZeroVector;
		FVector2D Last = FVector2D::ZeroVector;
		bool bValid = false;
	};

	struct FLeaving
	{
		TWeakObjectPtr<AActor> Actor;
		FVector Start = FVector::ZeroVector;
		float ElapsedSec = 0.f;
		float FlySec = 0.f;   // > 0: the prop flies to the hero's chest (loot pickup, quest items)
	};

	struct FWidgetEntry
	{
		FAbyssWorldWidgetDesc Desc;
		TWeakObjectPtr<AActor> Actor;
	};

	/** A playing echo (MI_AF_Echo): its figure components and the timeline it fades along. */
	struct FEchoPlayback
	{
		TWeakObjectPtr<AActor> Actor;
		TArray<TWeakObjectPtr<USkeletalMeshComponent>> Figures;
		float ElapsedMs = 0.f;
		double FadeInMs = 450.0;
		double HoldMs = 2100.0;
		double FadeOutMs = 450.0;
		double FlickerAmplitude = 0.08;
		double FlickerHz = 4.0;
	};

	// ---- setup ----
	UAbyssGameInstance* GetAbyssGameInstance() const;
	const abyss::DataStore* GetData() const;
	UAbyssAssetLibrary* GetAssets() const;
	void BindEvents();
	void UnbindEvents();
	/** U4: OnCuePlayed of the audio system (a game-instance subsystem), bound once it exists. */
	void BindAudioCues();
	void ApplySettings(const FAbyssUserSettings& Settings);
	/** Applies the tier's profile on change only (audit F1): the systems / actors when the profile changed or `bForce`
	 *  (world begin, zone build), the console variables when what we want changed (AbyssConsoleVars). */
	void RefreshQuality(bool bForce = false);
	void EnsureCameraRig();
	void EnsureHelpers();

	// ---- entities ----
	AAbyssCharacterActor* SpawnCharacter(const abyss::EvEntitySpawned& Event, const abyss::Snapshot& Snap);
	/** Quality: ground items the snapshot does not list yet (EvLootDropped arrives before the next snapshot). */
	AAbyssPropActor* SpawnProp(abyss::EntityId Id, abyss::EntityKind Kind, const std::string& DefId, const std::string& ArtId,
		const abyss::Vec2& Pos, const abyss::Snapshot* Snap, abyss::ItemQuality Quality = abyss::ItemQuality::Normal);
	/** Theme: the presentation theme of the zone the entity is in (PresentationThemeOf), NAME_None = today's chain. */
	const FAbyssArtAsset* ResolveCharacterArt(abyss::EntityKind Kind, const std::string& DefId, const std::string& ArtId,
		FName Theme = NAME_None) const;
	/** The map's presentation theme (`@theme` suffix of its art ids), NAME_None for maps without one or unknown ids. */
	FName PresentationThemeOf(const std::string& MapId) const;
	void ApplyHeroEquipment(const abyss::Snapshot& Snap);
	void UpdateElite(AAbyssCharacterActor& Actor, const abyss::MonsterView& Monster, FName Theme);
	/** The rig-driven part of a character setup (view, anim preset durations, flight, spirit colour, shadow casting). */
	void FillRigSetup(abyss::AnimRig Rig, FAbyssCharacterSetup& Setup) const;
	/** 2G (U3): bCorpseHold / CorpseHoldFromMs / HuskTopCm of a monster setup (UAbyssCorpseLayer::CorpseHoldFor). */
	void ApplyCorpseHold(const std::string& DefId, FAbyssCharacterSetup& Setup);
	void RemoveEntity(abyss::EntityId Id, bool bImmediate, abyss::DespawnReason Reason);
	void DestroyAllEntities(bool bKeepHero);
	void ReconcileMarkers(const abyss::Snapshot& Snap);
	void AddWidget(abyss::EntityId Id, EAbyssWorldWidgetKind Kind, abyss::EntityKind EntityKind, const FString& DefId, AActor* Actor);
	void RemoveWidget(abyss::EntityId Id);
	void HandleCharacterNotify(AAbyssCharacterActor* Actor, FName Notify);

	// ---- per frame ----
	FVector GroundAt(const abyss::Vec2& Tile) const;
	FVector2D TrackedTile(abyss::EntityId Id, const abyss::Vec2& Current, double Alpha, float& OutSpeedTilesPerSec);
	void PresentCharacters(const abyss::Snapshot& Snap, const FAbyssFrameInfo& Frame, float VisualDelta, float RealDelta);
	void PresentProps(const abyss::Snapshot& Snap, const FAbyssFrameInfo& Frame, float VisualDelta);
	void UpdateLeaving(float VisualDelta);
	void UpdateCamera(const abyss::Snapshot& Snap, float RealDelta);
	void UpdateIndicators(const abyss::Snapshot& Snap, float RealDelta);
	/** Selection rims (DECISIONS R16): hero, attack target, hovered monster; the rest None. */
	void UpdateSelectionRims(const abyss::Snapshot& Snap);
	void UpdateLightingCollection(float RealDelta);
	/** The zone's mood at the hero (zone actor), the ambience loop swap and the mood light scale for the VFX system. */
	void UpdateZoneMood(const abyss::Snapshot& Snap);
	/** (Re)starts the ambience loop when the zone actor's recipe or tint differs from the one playing. */
	void RefreshAmbience(const abyss::Snapshot& Snap);
	/**
	 * Echo lore (U1): the figures of MI_AF_Echo.figures[LoreId] at the echo's tile, ghosted, frozen in their pose; when a
	 * set piece poses the echo (U4) they stand by that piece, turned with it.
	 */
	void SpawnEcho(const std::string& LoreId);
	/** Echo figures' fade timeline (real time: the lore text panel may freeze the world); removes finished echoes. */
	void UpdateEchoes(float RealDelta);
	void DestroyEchoes();
	void UpdateWorldWidgets();

	// ---- events ----
	void HandleCameraShake(const abyss::EvCameraShake& Event);
	void HandleCameraFlash(const abyss::EvCameraFlash& Event);
	void HandleZone(const abyss::EvZone& Event);
	void HandleHeroDied(const abyss::EvHeroDied& Event);
	void HandleHeroRespawned(const abyss::EvHeroRespawned& Event);
	void HandleLevelUp(const abyss::EvLevelUp& Event);
	void HandleLootDropped(const abyss::EvLootDropped& Event);
	void HandlePotionDropped(const abyss::EvPotionDropped& Event);
	void HandleFloatingText(const abyss::EvFloatingText& Event);
	void HandleHit(const abyss::EvHit& Event);
	void HandleDodge(const abyss::EvDodgeStarted& Event);
	void HandleStoryStep(const abyss::EvStoryStep& Event);
	void HandleStoryBeat(const abyss::EvStoryBeat& Event);
	void HandleStoryDecorFocus(const abyss::EvStoryDecorFocus& Event);
	void HandleEquipment(const abyss::EvEquipmentChanged& Event);
	// ---- 3A Action-RPG events (Wave 1) ----
	void HandleParry(const abyss::EvParry& Event);
	void HandlePerfectDodge(const abyss::EvPerfectDodge& Event);
	void HandlePoiseBroken(const abyss::EvPoiseBroken& Event);
	void HandleExecution(const abyss::EvExecution& Event);
	void HandleWeaponSetSwapped(const abyss::EvWeaponSetSwapped& Event);
	void HandleSpiritUltimate(const abyss::EvSpiritUltimate& Event);
	void HandleElementalReaction(const abyss::EvElementalReaction& Event);
	void HandlePropDestroyed(const abyss::EvPropDestroyed& Event);
	void HandleWallSlam(const abyss::EvWallSlam& Event);
	// ---- Wave 2: Abyss Labyrinth 2.0, Ember Tower & Boss Unique Procs ----
	void HandleUniqueProc(const abyss::EvUniqueProc& Event);
	void HandleLabyrinthBoonOffered(const abyss::EvLabyrinthBoonOffered& Event);
	void HandleLabyrinthBoonPicked(const abyss::EvLabyrinthBoonPicked& Event);
	void HandleLabyrinthFloorCleared(const abyss::EvLabyrinthFloorCleared& Event);
	void HandleLabyrinthRunEnded(const abyss::EvLabyrinthRunEnded& Event);
	void HandleEmberTowerUpdated(const abyss::EvEmberTowerUpdated& Event);
	/** Per frame / zone build: syncs Snapshot::labyrinth & Snapshot::homesteadView into zone actor & audio. */
	void SyncWave2Presentation(const abyss::Snapshot& Snap, bool bForce = false);
	// ---- Wave 3: Dynamic Breach Fissure Incursions & Visual Armor Tiers ----
	void HandleBreachOpened(const abyss::EvBreachOpened& Event);
	void HandleBreachWaveStarted(const abyss::EvBreachWaveStarted& Event);
	void HandleBreachSealed(const abyss::EvBreachSealed& Event);
	void HandleBreachCollapsed(const abyss::EvBreachCollapsed& Event);
	void HandleArmorTierChanged(const abyss::EvArmorTierChanged& Event);
	/** Per frame / zone build: syncs Snapshot::breach, MarkerKind::BreachFissure props, Breach music & Hero armor tier. */
	void SyncWave3Presentation(const abyss::Snapshot& Snap, bool bForce = false);
	// ---- Wave 4: Chapter 2 Hanging Wood, Volgan Act-3 Eclipse, Hanged Ambush Drop & Root Barrow Gate ----
	void HandleMonsterAmbushDrop(const abyss::EvMonsterAmbushDrop& Event);
	/** Per frame / zone build: syncs Snapshot::eclipse, Root Barrow Gate prop (`entrance_hw_barrow`) & Eclipse 4-stem music. */
	void SyncWave4Presentation(const abyss::Snapshot& Snap, bool bForce = false);
	void HandlePet(const abyss::EvPet& Event);
	void HandleRenamed(const abyss::EvMonsterRenamed& Event);
	void HandleEmbersGained(const abyss::EvEmbersGained& Event);
	void HandleLoreCollected(const abyss::EvLoreCollected& Event);
	/** 2G stage H: a turn-in / an accept expects the cutscenes its story triggers queue (their NPCs are held). */
	void HandleQuestUpdate(const abyss::EvQuestUpdate& Event);
	/** U6 (Wave 3): a sub-dungeon was cleansed - the embers rise and the zone actor's cleanse sequence starts. */
	void HandleAreaCleansed(const abyss::EvAreaCleansed& Event);
	/** U6: per frame - the cleanse sequence's recipes (lamps, niche, marks) and the dormant-monster tally. */
	void UpdateSubDungeon(const abyss::Snapshot& Snap);
	/** U6: per frame - the zone's light-radius grade (ambient, the hero's pool) to MPC_AF_Lighting; the neutral values
	 *  once when no graded zone is up (Snap null: no hero, at the session's end). */
	void UpdateGradeCollection(const abyss::Snapshot* Snap);
	/** U6: hands the art manifest the presentation themes' parents once the data is there (before a themed lookup). */
	void EnsureThemeParents() const;
	void HandleSessionEnded();

	// ---- NPCs a story beat still needs (2G stage H) ----
	/** EvEntityDespawned{Npc, Removed} of an NPC a pending / playing beat names: keep its actor drawn. */
	bool HoldNpcForStory(abyss::EntityId Id);
	/** Releases (destroys) the held NPCs no beat needs any more; bAll: every one (zone change, session end). */
	void ReleaseHeldNpcs(bool bAll);
	/** The held actor of an NPC id, else nullptr. */
	AAbyssCharacterActor* FindHeldNpc(std::string_view NpcId) const;
	void HandleVfxShake(float DurationMs, float Intensity);
	void HandleVfxDirectionalKick(FVector2D GroundDir, float AmplitudeCm, float DurationSec);
	/** U4: a played audio cue ripples the set-piece sockets that listen for it (the bells). */
	void HandleCuePlayed(FName CueId);
	/** Immersive v0.40: subtle camp micro-life pulses (blacksmith anvil sparks & cold-biome NPC breath mist). */
	void TickCampMicroLife(const abyss::Snapshot& Snap, double PrevTimeSec, double NowTimeSec);

	UPROPERTY(Transient)
	TObjectPtr<AAbyssZoneActor> ZoneActor;

	UPROPERTY(Transient)
	TObjectPtr<AAbyssCameraRig> CameraRig;

	UPROPERTY(Transient)
	TMap<uint32, TObjectPtr<AAbyssCharacterActor>> Characters;

	UPROPERTY(Transient)
	TMap<uint32, TObjectPtr<AAbyssPropActor>> Props;

	/** 2G stage H: NPC actors the core hid while a story beat names them (out of Characters and the registry). */
	UPROPERTY(Transient)
	TMap<uint32, TObjectPtr<AAbyssCharacterActor>> HeldNpcs;

	/** Owner of the target ring and the guide arrow. */
	UPROPERTY(Transient)
	TObjectPtr<AActor> HelperActor;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> TargetRing;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> GuideArrow;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> GhostMaterial;

	/** Immersive v0.40: transient living 3D Title Screen diorama actors (destroyed on zone entry). */
	UPROPERTY(Transient)
	TObjectPtr<AActor> TitleDioramaActor;

	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> TitleHearthLight;

	UPROPERTY(Transient)
	TObjectPtr<AAbyssCharacterActor> TitlePreviewHero;

	TArray<FLeaving> Leaving;
	TMap<uint32, FTrack> Tracks;
	TMap<uint32, FWidgetEntry> Widgets;
	/** Ids of props created by ReconcileMarkers (no spawn event): removed when they leave the snapshot. */
	TSet<uint32> ReconciledProps;
	/** Characters given a selection rim last frame (UpdateSelectionRims resets the ones that lose it). */
	TSet<uint32> RimmedCharacters;
	/** Number placement slot of the last hit on an entity this frame (EvHit before EvFloatingText). */
	TMap<uint32, abyss::HitNumberSlot> HitSlots;
	uint64 HitSlotsFrame = 0;
	TArray<int32> ZoneVfxHandles;
	/** The ambience loop playing (U1: swapped when the mood's ambience recipe or tint changes). */
	int32 AmbienceHandle = 0;
	FName PlayingAmbience;
	bool bPlayingAmbienceColor = false;
	FLinearColor PlayingAmbienceColor = FLinearColor::White;
	TArray<FEchoPlayback> Echoes;
	/** 2G stage H: the beats a quest event queued and the NPCs they name (AbyssWorldStateRules::FStoryNpcHolds). */
	TSharedPtr<FAbyssStoryNpcHolds> StoryNpcHolds;
	TSharedPtr<FAbyssQualityRefresh> QualityRefresh;
	/** Brightness setting as an exposure bias (EV), pushed to every zone actor. */
	float BrightnessEv = 0.f;
	TWeakInterfacePtr<IAbyssWorldUi> WorldUi;
	FAbyssQualityProfile Quality;
	FName FocusedStoryDecor;
	FDelegateHandle SettingsHandle;
	FDelegateHandle VfxShakeHandle;
	FDelegateHandle VfxKickHandle;
	FDelegateHandle CueHandle;
	TWeakObjectPtr<UAbyssAudioSystem> CueAudio;
	FAbyssFrameInfo LastFrame;
	double TimeSec = 0.0;
	float LightingRefreshSec = 0.f;
	float ZoneFadeSec = 0.4f;
	/** Frames left after a zone build whose end waits for pending shader / asset compilation (uncooked runs). */
	int32 CompileWaitFrames = 0;
	bool bZoneBuilt = false;
	bool bEventsBound = false;
	bool bRegistered = false;
	bool bCameraShakeEnabled = true;
	bool bDamageNumbers = true;
	bool bStoryFocusActive = false;
	/** MPC_AF_Lighting diagnostics: the first successful write and the first miss are logged once. */
	bool bLightingWriteLogged = false;
	bool bLightingMissLogged = false;
	// ---- U6 (Wave 3): sub-dungeons ----
	mutable bool bThemeParentsSet = false;
	/** The grade was written last frame (a zone without one writes the neutral values once, then nothing). */
	bool bGradeWritten = false;
	bool bGradeMissLogged = false;
	/** The collection instance and whether it has the three Grade* vectors, resolved once per zone build; the values
	 *  last written (a write is skipped while nothing moved). */
	TWeakObjectPtr<UMaterialParameterCollectionInstance> GradeInstance;
	bool bGradeInstanceKnown = false;
	bool bGradeParamsPresent = false;
	bool bGradeValuesKnown = false;
	FLinearColor GradeWrittenAmbient = FLinearColor::White;
	FLinearColor GradeWrittenPosR = FLinearColor::Black;
	FLinearColor GradeWrittenCol = FLinearColor::Black;
	/** A dormant monster shown in its still pose: its pack and tile, and its rank along its line (the Rise ripple). */
	struct FDormantShown
	{
		uint32 PackId = 0;
		abyss::Vec2 Tile;
		int32 Rank = 0;
	};
	/** The sub-dungeon probe (the in-game autotest): dormant monsters shown still, wakes seen, cleanses, the grade. */
	TMap<uint32, FDormantShown> DormantShown;
	bool bDormantRanksDirty = false;
	int32 VisitDormantSeen = 0;
	int32 VisitDormantWakes = 0;
	int32 VisitDormantFell = 0;
	/** A cleanse sequence played last frame (a zone build or the session's end under it counts it as cut). */
	bool bCleanseWasPlaying = false;
	FAbyssSubDungeonProbe SubDungeonProbe;
	/** U6: ranks the dormant monsters shown along their lines (AbyssSubDungeonRules::LineRanks, per pack). */
	void RankDormant();
	/** U6: a zone build or the session's end - a sequence still playing is counted as cut; the visit's tallies restart. */
	void EndSubDungeonVisit();
	abyss::EntityId StoryFocusEntity = abyss::kNoEntity;

	// ---- Wave 2: cached Ember Tower / Labyrinth presentation state ----
	bool bLabyrinthVisualActive = false;
	bool bLabyrinthVisualCursed = false;
	bool bLabyrinthVisualWarden = false;
	bool bLabyrinthBoonPedestalPlaced = false;
	FName LabyrinthVisualModifier;
	int32 LabyrinthVisualFloor = 1;
	TArray<TPair<FName, int32>> CachedEmberTowerWingStages;

	// ---- Wave 3: cached Breach Fissure & Hero Armor Tier presentation state ----
	bool bBreachVisualActive = false;
	int32 BreachVisualFissureId = 0;
	int32 BreachVisualInstability = 0;
	int32 BreachVisualWave = 0;
	int32 AppliedHeroArmorTier = 0;
	TMap<int32, bool> SyncedBreachFissures;

	// ---- Wave 4: cached Chapter 2 Volgan Eclipse & Root Barrow Gate presentation state ----
	bool bEclipseVisualActive = false;
	int32 EclipseVisualPhase = 0;
	FVector EclipseVisualCenter = FVector::ZeroVector;
	float EclipseVisualRadiusCm = 0.f;
	bool bRootBarrowGateSynced = false;
	bool bRootBarrowGateSealed = true;

	// ---- Immersive v0.40: Title Diorama & Weapon Kinesthetics / Living Camp runtime state ----
	bool bTitleDioramaActive = false;
	bool bTitleHeroWanted = false;
	abyss::ClassId TitlePreviewClass = abyss::ClassId::Warrior;
	double TitleDioramaClockSec = 0.0;
	abyss::WeaponArchetypeId CachedHeroWeaponArchetype = abyss::WeaponArchetypeId::Unarmed;
	std::string CachedZoneMapId;
};
