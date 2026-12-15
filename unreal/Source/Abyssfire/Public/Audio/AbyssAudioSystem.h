// UAbyssAudioSystem: the game's audio player (ARCHITECTURE 6; audio.md 9.6 / 9.7 / 10; DECISIONS A1-A7).
//
// It never decides game rules: the core's AudioDirector / MusicDirector say WHAT plays (EvMusic, EvSfx); this class
// only knows HOW (assets from FAbyssAudioManifest, crossfades, concurrency, panning, volumes, lifecycle).
//
// * Music (EvMusic): two-voice crossfader on persistent 2D UI-sound components. The old track fades out over
//   fadeOutSec, the new one fades in over fadeInSec (linear, audio.md 5.4). A voice that is still fading out when a third
//   request arrives is stopped at once (never orphaned, FIX Q4). restart = false resumes the track where it was last
//   heard (A2: explore after a fight / boss / victory); one-shots (victory) end by themselves. The title menu track is
//   played here on AppState MainMenu (the core has no session there). The manifest's zoneOverrides swap a track key
//   for the current zone (audio.md 11: the Ember Tower plays the procedural plains score).
// * SFX (EvSfx): per-cue concurrency (max voices, stop oldest, minimum retrigger), random variant without immediate
//   repeat (audio.md 9.5), monster family variants (A7) plus the family death vocal on monster_death. The family comes
//   from data (U7, AbyssVoiceRules): the manifest's voiceFamilies.monsters (the dark remake's Chapter 1 roster: undead,
//   human, gnawer, breach), else the source's animCategory (humanoid / slime and the later chapters, as before); a
//   silent monster has no family cue; voiceFamilies.overrides swap in named cues (Valdras, the Corpseherd) and add
//   them on beats (anim.<action>, miniboss.opened, story.say). World cues (EvSfx::spatial) get the A4 mild panning: the
//   source's lateral offset from the hero on screen, scaled by the 25 % spread, becomes the azimuth of a virtual
//   emitter next to the listener (camera), with no distance attenuation. UI cues are 2D.
// * Dark remake music (U7, AbyssMusicRules; manifest musicDirector): the core's EvMusic is arbitrated per frame against
//   the director's layers in its priority (story > victory > boss > siege > region > zone): silence / track regions with
//   hysteresis and `while`, the siege track bound to its quest, the finale's silence then lute. A zone-overridden request
//   that resolves to the track already sounding is a no-op even with restart (the remake's combat edge keeps the
//   drones). Encounter stingers (hunts, the mini-boss) duck the music like the story stingers.
// * Cue triggers (U7, AbyssCueTriggerRules; manifest cueTriggers): the bells (tolls near / far, self-ring, dawn toll,
//   cracked bell, ambush tell) and beat-bound voices on story steps / beat ends / random events / decoration focus /
//   timers. OnCuePlayed reports each one (the set-piece layer ripples the bell frame).
// * Story (audio.md 10.2): letterbox-in stinger on cutscene / boss intro beats, chapter-card stinger by mood, boss
//   intro title stinger, whisper loop while whisper steps show; music ducks under them.
// * A7: the zone ambience bed (by zone, then by theme: the map's presentation theme when it has one) and hero footsteps
//   from the hero actor's FootL / FootR anim notifies with the surface of the tile under the hero (a distance cadence
//   takes over when a clip has no notifies). AU2 (U7, AbyssAmbienceRules): region beds that crossfade with the bed
//   (the Breach Rim), layers over it while a monster lives (the Gnawed Field's ringing), looping point emitters with
//   linear distance attenuation (Ashwheat's knocking at the set pieces' spots, Knellwatch's hearth).
// * Volumes: master x bus (music / SFX) from FAbyssUserSettings, applied as component volume multipliers (no sound
//   class assets needed). App background (mobile): everything pauses, one-shots stop; resumed on foreground.
// * Title-menu soundtrack (audio.md 8.3, FIX Q10): packaged tracks with real lengths, real pause and seek, auto-advance;
//   closing it returns to the title theme. Music credits for the credits screen come from the manifest.
//
// Lifetime: game instance subsystem (survives the session cycle; components live in the one game world L_Main).
#pragma once

#include "CoreMinimal.h"
#include "Engine/StreamableManager.h"
#include "Math/RandomStream.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"

#include "abyss/data/AudioData.h"
#include "abyss/sim/Events.h"
#include "abyss/sim/Snapshot.h"

#include "Audio/AbyssAudioManifest.h"
#include "Framework/AbyssTypes.h"

#include <string>
#include <string_view>
#include <vector>

#include "AbyssAudioSystem.generated.h"

class AAbyssCharacterActor;
class UAbyssGameInstance;
class APlayerController;
class UAudioComponent;
class USoundAttenuation;
class USoundBase;

/** A cue a remake trigger played (U7 cueTriggers: bell_toll, bell_toll_far, bell_self_ring, bell_dawn_toll, ...). */
DECLARE_MULTICAST_DELEGATE_OneParam(FOnAbyssCuePlayed, FName /*CueId*/);

/** Dark-remake audio state (rule helpers' tables, music arbiter, region trackers, trigger scheduler); AbyssAudioSystem.cpp. */
struct FAbyssAudioRemake;

/** A row of the title-menu soundtrack (audio.md 8.3). */
struct FAbyssJukeboxTrack
{
	FName TrackKey;
	/** i18n key of the title (menu.jukebox.track.*): resolve with UAbyssGameInstance::Localize. */
	FString TitleKey;
	/** Real length of the rendered track, seconds. */
	float LengthSec = 0.f;
};

/** A recorded track's licence credit with the track keys that use it (credits screen). */
struct FAbyssMusicCreditRow
{
	FAbyssMusicCredit Credit;
	TArray<FName> Tracks;
};

UCLASS()
class ABYSSFIRE_API UAbyssAudioSystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	static UAbyssAudioSystem* Get(const UObject* WorldContextObject);

	// ---- USubsystem ----
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// ---- FTickableGameObject ----
	virtual void Tick(float DeltaTime) override;
	virtual ETickableTickType GetTickableTickType() const override;
	virtual bool IsTickable() const override;
	virtual bool IsTickableWhenPaused() const override { return true; }
	virtual bool IsTickableInEditor() const override { return false; }
	virtual TStatId GetStatId() const override;
	virtual UWorld* GetTickableGameObjectWorld() const override;

	// ---- API for the UI (UE-owned panels; audio.md 3.3: one click per toggle, FIX Q2) ----
	/** Plays a cue 2D on the SFX volume (click, panel_open, panel_close, error, equip, ...), with its concurrency rules. */
	void PlayUiCue(abyss::SfxId Cue);
	void PlayClick() { PlayUiCue(abyss::SfxId::Click); }
	void PlayPanelOpen() { PlayUiCue(abyss::SfxId::PanelOpen); }
	void PlayPanelClose() { PlayUiCue(abyss::SfxId::PanelClose); }
	void PlayError() { PlayUiCue(abyss::SfxId::Error); }
	/** Settings panel preview: a short cue at the SFX volume (rate limited). */
	void PreviewSfxVolume();

	// ---- title-menu soundtrack (UI agent; audio.md 8.3, FIX Q10) ----
	/** Rows whose track is packaged (its sound loads), in soundtrack order. Indices below refer to this list. */
	TArray<FAbyssJukeboxTrack> GetJukeboxTracks();
	/** Plays row Index from the start (crossfade from whatever plays); the soundtrack mode starts on the first call. */
	void JukeboxPlay(int32 Index);
	/** Real pause / resume of the current row (not a mute). Resuming a row that ended restarts it. */
	void JukeboxSetPaused(bool bPaused);
	/** Jumps inside the current row (seconds, clamped to its length); keeps the paused state. */
	void JukeboxSeek(float Seconds);
	/** Leaves the soundtrack mode and restarts the title theme (fade-in as on returning to the menu). */
	void JukeboxClose();
	bool IsJukeboxActive() const { return JukeboxIndex != INDEX_NONE; }
	int32 GetJukeboxIndex() const { return JukeboxIndex; }
	bool IsJukeboxPaused() const;
	/** Playback position of the current row and its length, seconds (0 when the soundtrack mode is off). */
	float GetJukeboxPositionSec() const;
	float GetJukeboxLengthSec() const;

	// ---- set pieces (U4, the world layer) ----
	/**
	 * The spots (tile coordinates) of a zone emitter of the manifest's ambience.emitters (e.g. "ashwheat_knock": the
	 * barred doors' knock sockets) for the zone being built; spot i plays the emitter's asset i % n. Cleared on
	 * EvZone{Exited}. Without spots an emitter plays at its manifest placement (camp slot, anchor or area centre).
	 */
	void SetZoneEmitterSpots(FName EmitterId, const TArray<FVector2D>& Tiles);
	/** Broadcast after a cue trigger played a cue (the cue id actually played, e.g. bell_toll_far). */
	FOnAbyssCuePlayed OnCuePlayed;

	/** Credits of the packaged recorded tracks (title, author, licence, url), deduplicated, manifest order. */
	TArray<FAbyssMusicCreditRow> GetMusicCredits() const;
	/** The track key now playing (None = silence). */
	FName GetCurrentTrack() const { return CurrentTrack; }

	// ---- Wave 2: Adaptive Labyrinth 4-stem music & Wave 2 SFX cues ----
	/**
	 * Escalates 4-stem adaptive music (`labyrinth_combat`) weights (`tension`/`percussion`/`choir`) on Cursed and
	 * Warden Boss floors, and triggers the cursed floor gong on transition into a Cursed floor.
	 */
	void SetLabyrinthMusicContext(bool bInLabyrinth, bool bCursed, bool bWardenFloor);
	/** Plays one of the 8 Wave 2 SFX cues (3D or 2D per manifest cue definition) at Tile. */
	void PlayWave2Cue(FName CueId, const FVector2D& Tile);
	/** Plays a 2D Wave 2 UI/sanctuary SFX cue (boon pick, tower upgrade, blessing, rift enter, cursed gong). */
	void PlayWave2UiCue(FName CueId);
	bool IsLabyrinthMusicActive() const { return bLabyrinthMusicActive; }
	bool IsLabyrinthMusicCursed() const { return bLabyrinthMusicCursed; }
	bool IsLabyrinthWardenFloor() const { return bLabyrinthMusicWarden; }

	// ---- Wave 3: Breach Fissure music overlay & Wave 3 SFX cues ----
	/**
	 * Escalates 4-stem adaptive music (`StemMixTarget`) cleanly from `StemMixBase` during an active Breach Fissure
	 * incursion (Wave 1..3). Idempotent across repeated calls and cleanly restores base mix when `bInBreach` is false.
	 */
	void SetBreachMusicOverlay(bool bInBreach, int32 Wave);
	/** Plays one of the 5 Wave 3 SFX cues (`sfx_breach_*`, `sfx_armor_tier_equip`) at Tile. */
	void PlayWave3Cue(FName CueId, const FVector2D& Tile);
	/** Plays a 2D Wave 3 UI/hero SFX cue (`sfx_armor_tier_equip`, etc.). */
	void PlayWave3UiCue(FName CueId);
	bool IsBreachMusicActive() const { return bBreachMusicActive; }
	int32 GetBreachMusicWave() const { return BreachMusicWave; }

	// ---- Wave 4: Adaptive `hangwood_eclipse` 4-stem Volgan Boss music & Wave 4 SFX cues ----
	/**
	 * Escalates 4-stem adaptive music (`StemMixTarget`) cleanly and idempotently from `StemMixBase` across Volgan's
	 * phases: Phase 1 (Chain -> tension), Phase 2 (Chain Breaks -> percussion+tension), Phase 3 (Pack Frenzy),
	 * Phase 4 (Eclipse -> full choir+percussion+tension), `0` -> restores base mix cleanly.
	 */
	void SetEclipseMusicPhase(int32 VolganPhase);
	int32 GetEclipseMusicPhase() const { return EclipseMusicPhase; }
	/** Plays one of the 6 Wave 4 Chapter 2 SFX cues (`sfx_volgan_*`, `sfx_hanged_drop`, `sfx_unique_*`) at Tile. */
	void PlayWave4Cue(FName CueId, const FVector2D& Tile);
	/** Plays a 2D Wave 4 SFX cue at the hero's tile. */
	void PlayWave4UiCue(FName CueId);

	// ---- diagnostics (console abyss.Audio.*) ----
	FString DescribeState() const;
	/** Forces a music request as the core would (debug). */
	void DebugPlayMusic(FName TrackKey, bool bRestart);
	void DebugPlayCue(FName CueId, bool bSpatial);
	const FAbyssAudioManifest& GetManifest() const { return Manifest; }

private:
	// ---- setup ----
	UAbyssGameInstance* GetAbyssGameInstance() const;
	UWorld* GetAudioWorld() const;
	/** Loads the manifest and preloads sounds once the data store exists (deferred from Initialize). */
	void EnsureReady();
	/** Loads every manifest sound once (SFX retain their data; music / beds stream from their headers). */
	void PreloadSounds();
	USoundBase* GetSound(FName AssetName, const TCHAR* FallbackFolder);
	USoundAttenuation* GetSpatialAttenuation();

	// ---- app / session / settings ----
	void HandleAppStateChanged(EAbyssAppState NewState);
	void HandleSessionStarted();
	void HandleSessionEnded();
	void HandleAppWillDeactivate();
	void HandleAppHasReactivated();
	void SetSuspended(bool bSuspend);
	void RefreshVolumes(bool bForce);

	// ---- core events ----
	void HandleMusic(const abyss::EvMusic& Event);
	void HandleSfx(const abyss::EvSfx& Event);
	void HandleEntitySpawned(const abyss::EvEntitySpawned& Event);
	void HandleZone(const abyss::EvZone& Event);
	void HandleStoryBeat(const abyss::EvStoryBeat& Event);
	void HandleStoryStep(const abyss::EvStoryStep& Event);
	void HandleFrame(const abyss::Snapshot& Snap, const FAbyssFrameInfo& Frame);
	void HandlePlayAnim(const abyss::EvPlayAnim& Event);
	void HandleMiniBossDialogue(const abyss::EvMiniBossDialogue& Event);
	void HandleRandomEvent(const abyss::EvRandomEvent& Event);
	void HandleStoryDecorFocus(const abyss::EvStoryDecorFocus& Event);
	/** 2G (U2): a boss phase's stinger (EvMonsterPhase: the event's id, else musicDirector.bosses.<id>.phaseStingers). */
	void HandleMonsterPhase(const abyss::EvMonsterPhase& Event);
	/** 2G (U3): a blocker's clang (EvBlock: sfx_shieldbearer_block once rendered, else the port's block cue). */
	void HandleBlock(const abyss::EvBlock& Event);
	/** 2G (U3): a Living monster's hissed flight when it breaks (EvMonsterFlee start; sfx_deserter_flee, planned). */
	void HandleMonsterFlee(const abyss::EvMonsterFlee& Event);
	// ---- 3A Action-RPG foley cues (Wave 1) ----
	void HandleParry(const abyss::EvParry& Event);
	void HandlePoiseBroken(const abyss::EvPoiseBroken& Event);
	void HandleExecution(const abyss::EvExecution& Event);
	void HandleWeaponSetSwapped(const abyss::EvWeaponSetSwapped& Event);
	void HandleSpiritUltimate(const abyss::EvSpiritUltimate& Event);
	void HandleElementalReaction(const abyss::EvElementalReaction& Event);
	void HandlePropDestroyed(const abyss::EvPropDestroyed& Event);
	void HandleWallSlam(const abyss::EvWallSlam& Event);
	// ---- Wave 2: Abyss Labyrinth 2.0 & Ember Tower SFX ----
	void HandleLabyrinthFloorCleared(const abyss::EvLabyrinthFloorCleared& Event);
	void HandleLabyrinthRunEnded(const abyss::EvLabyrinthRunEnded& Event);
	void HandleEmberTowerUpdated(const abyss::EvEmberTowerUpdated& Event);
	// ---- Wave 4: Chapter 2 Hanging Wood SFX ----
	void HandleMonsterAmbushDrop(const abyss::EvMonsterAmbushDrop& Event);

	// ---- dark remake (U7): tables, music arbitration, ambience layers, cue triggers ----
	/** Parses the manifest's U7 sections into the remake state (once the manifest is loaded). */
	void BuildRemakeTables();
	void ResetRemakeSession();
	/** Per frame: regions, siege, the arbiter's decision, ambience layers and emitters, trigger timers. */
	void TickRemake(const abyss::Snapshot& Snap, float RealDeltaSec);
	void TickRemakeAmbience(const abyss::Snapshot& Snap, float RealDeltaSec);
	void StopRemakeAmbience(float FadeOutSec);
	/** The track key sounding now for the arbiter ("" = silence or nothing sounding). */
	FName SoundingTrack() const;
	/** Plays a manifest cue by id at a tile (spatial when the cue is 3d); false when the cue has no row. */
	bool PlayNamedCue(FName CueId, const FVector2D& Tile);
	/** Plays cue-trigger row Row now (near / far by the hero's position) and reports it on OnCuePlayed. */
	void PlayTriggerRow(size_t Row);
	void StartTriggerRows(const std::vector<size_t>& Rows, std::string_view BoundBeat);
	/** The def id of a monster entity (spawn record, else the snapshot); None when unknown. */
	FName DefNameOfEntity(abyss::EntityId Id) const;
	FVector2D EntityTile(abyss::EntityId Id) const;
	/** Encounter stingers (musicDirector.encounters): engaged once per instance, slain at its death. */
	void PlayEncounterStinger(abyss::EntityId Entity, std::string_view DefId, bool bSlain);
	/**
	 * Plays a director stinger (musicDirector.stingers.<id>: its asset and duck) on the stinger component (one at a
	 * time: a new one cuts the last) with its own duck, released when it ends (TickDuck). Encounter and boss phase
	 * stingers share it. Plain values: this public header cannot name the private AbyssMusicRules types.
	 */
	void PlayStinger(FName Asset, double DuckDb, double DuckFadeInSec, double DuckFadeOutSec);

	// ---- music ----
	struct FMusicVoice
	{
		FName TrackKey;
		float Gain = 1.f;
		double PositionSec = 0.0;
		double DurationSec = 0.0;
		bool bLoop = true;
		bool bActive = false;     // the current track (fading in or playing)
		bool bFadingOut = false;
		bool bPaused = false;     // jukebox pause (the position does not advance)
		bool bFourStem = false;   // synchronized 4-stem playback (Ambient / Tension / Percussion / Choir)
		float StemAssetGains[4] = { 1.f, 1.f, 1.f, 1.f };
		double FadeOutRemainingSec = 0.0;
	};
	/** Crossfade to TrackKey ("" / None = silence). StartAt < 0: resume (A2) or 0 when unknown. */
	void PlayMusic(FName TrackKey, float FadeOutSec, float FadeInSec, bool bRestart, bool bLoopRequested);
	void StopAllMusic();
	void TickMusic(float RealDeltaSec);
	int32 FindFreeMusicSlot() const;
	int32 FindActiveMusicVoice() const;
	bool IsMusicVoiceSounding(int32 Slot) const;
	UAudioComponent* EnsureMusicComponent(int32 Slot, USoundBase* Sound);
	UAudioComponent* EnsureStemComponent(int32 Slot, int32 StemIndex, USoundBase* Sound);
	void UpdateCombatThreat(const abyss::Snapshot& Snap);
	/** Recomputes `StemMixTarget` cleanly from `StemMixBase` + active Labyrinth & Breach overlays (idempotent). */
	void RecomputeStemMixTarget();
	float MusicBusGain() const;
	/** Seconds of one pass through a track: manifest, then the asset's own duration (0 = unknown). */
	double ResolveTrackDuration(const FAbyssMusicTrackDef& Track, USoundBase* Sound) const;
	void RefreshJukeboxRows();
	void JukeboxStart(int32 Index, float FadeOutSec);
	void TickJukebox();
	void EndJukebox();

	// ---- SFX ----
	struct FCueState
	{
		TArray<TWeakObjectPtr<UAudioComponent>> Voices;
		double LastStartSec = -1000.0;
		TMap<FName, int32> LastVariant;   // family (or None) -> last asset index
	};
	/** Returns the spawned component (or nullptr: dropped by concurrency / missing asset). */
	UAudioComponent* PlayCue(const FAbyssAudioCueDef& Cue, FName Family, bool bSpatial, const FVector2D& Tile);
	UAudioComponent* PlayOneShot(USoundBase* Sound, float Volume, bool bSpatial, const FVector2D& Tile);
	FName PickVariant(TArray<FName> const& Candidates, FCueState& State, FName Family);
	/**
	 * A monster def's voice (AbyssVoiceRules::ResolveDefVoice) plus its encounter / mini-boss flags, resolved once per
	 * def (at its first spawn) and kept in DefVoices: the per-event SFX and anim path reads FNames and flags only.
	 */
	struct FDefVoice
	{
		std::string DefId;            // the core id, for the rare paths that need it (stingers, anim cue keys)
		FName Family;                 // None: no family cue (silent, or nothing known)
		bool bSilent = false;
		bool bMiniBoss = false;
		bool bHasEncounter = false;   // musicDirector.encounters lists the def (engaged / slain stingers)
		bool bHasAnimCue = false;     // some anim.<action> named cue (else EvPlayAnim is skipped at once)
		FName AggroCue;               // named cues replacing the family's (None: the family cue)
		FName HurtCue;
		FName DeathVocalCue;
	};
	/** The cached voice of DefId (an empty one for None). Cleared when the remake tables are (re)built. */
	const FDefVoice& VoiceOfDef(FName DefId);
	bool ComputeVirtualEmitter(const FVector2D& Tile, FVector& OutLocation) const;
	APlayerController* GetListenerController() const;
	float SfxBusGain() const;
	void StopAllSfx();

	// ---- story stingers / duck ----
	void StartStinger(FName Asset, const FAbyssDuckDef* Duck, float FadeInSec);
	void StopStinger(float FadeOutSec);
	void StartWhisper();
	void StopWhisper();
	void SetDuck(const FAbyssDuckDef& Duck);
	void ReleaseDuck(const FAbyssDuckDef& Duck);
	void TickDuck(float RealDeltaSec);
	void EndStoryAudio();

	// ---- ambience ----
	void StartAmbience(FName Asset);
	void StopAmbience(float FadeOutSec);
	float AmbienceGain() const;
	/** Immersive v0.40: dynamic low-HP / bullet-time acoustic LPF sculpting + physiological heartbeat loop. */
	void UpdatePhysiologicalAudio(const abyss::Snapshot& Snap, const FAbyssFrameInfo& Frame);
	void StopHeartbeat();

	// ---- footsteps ----
	void BindHero(const abyss::Snapshot& Snap);
	void HandleHeroNotify(AAbyssCharacterActor* Actor, FName Notify);
	void PlayFootstep();
	void TickFootstepFallback(const abyss::Snapshot& Snap, float RealDeltaSec);
	FName SurfaceUnderHero() const;

	// ---- state ----
	FAbyssAudioManifest Manifest;
	bool bReady = false;
	bool bSuspended = false;
	bool bLifecycleBound = false;
	bool bPreloaded = false;
	FRandomStream Random;
	double NowSec = 0.0;  // real seconds since Initialize (timers)

	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<USoundBase>> Sounds;
	TSet<FName> MissingSounds;

	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> SpatialAttenuation;

	// Music: two crossfading voices (each either single-track or 4 synchronized combat stems).
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAudioComponent>> MusicComponents;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAudioComponent>> MusicStemComponents;
	TArray<FMusicVoice> MusicVoices;
	float StemMixCurrent[4] = { 1.f, 0.f, 0.f, 0.f };
	float StemMixBase[4] = { 1.f, 0.f, 0.f, 0.f };
	float StemMixTarget[4] = { 1.f, 0.f, 0.f, 0.f };
	bool bLabyrinthMusicActive = false;
	bool bLabyrinthMusicCursed = false;
	bool bLabyrinthMusicWarden = false;
	bool bBreachMusicActive = false;
	int32 BreachMusicWave = 0;
	int32 EclipseMusicPhase = 0;
	TMap<FName, double> ResumePositions;
	FName CurrentTrack;
	/**
	 * The last track PlayMusic could not voice: its sound is missing, or no component could be made (no audio device
	 * under -nosound, no audio world). SoundingTrack reports it as asked until UnvoicedRetrySec (a missing sound: never
	 * again; no component: one retry a second), so the music arbiter does not request it again every frame.
	 */
	FName UnvoicedTrack;
	double UnvoicedRetrySec = 0.0;
	/** Soundtrack mode: the playing row of JukeboxRows (INDEX_NONE = off). */
	int32 JukeboxIndex = INDEX_NONE;
	/** Manifest jukebox rows whose sound is packaged (built once the manifest is loaded). */
	TArray<int32> JukeboxRows;
	bool bJukeboxRowsBuilt = false;

	// Volumes (linear) as last applied.
	float MasterVolume = 1.f;
	float MusicVolume = 0.6f;
	float SfxVolume = 0.8f;
	float AppliedMusicGain = -1.f;

	TMap<FName, FCueState> CueStates;
	/** Monster entity -> def id, from EvEntitySpawned (deaths can arrive after the snapshot dropped it). */
	TMap<uint32, FName> EntityDefs;
	/** Monster def -> its resolved voice (VoiceOfDef). */
	TMap<FName, FDefVoice> DefVoices;

	// Stingers and duck.
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> StingerComponent;
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> WhisperComponent;
	abyss::StoryBeatKind CurrentBeatKind = abyss::StoryBeatKind::Cutscene;
	bool bBeatActive = false;
	bool bStingerDucking = false;
	bool bWhisperActive = false;
	bool bTitleStinger = false;
	FAbyssDuckDef StingerDuck;
	float DuckTargetDb = 0.f;
	float DuckCurrentDb = 0.f;
	float DuckInSec = 0.5f;
	float DuckOutSec = 0.5f;
	float StingerGain = 1.f;
	float WhisperGain = 1.f;

	// Ambience.
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> AmbienceComponent;
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> HeartbeatComponent;
	float AppliedWorldLpfHz = 20000.f;
	float CurrentHeartbeatGain = 0.f;
	FName CurrentAmbience;
	float AmbienceAssetGain = 1.f;
	float AmbienceDuckDb = 0.f;
	/** 1 - the weight of a region bed that replaces the bed (U7 crossfade). */
	float AmbienceBedScale = 1.f;
	bool bCinematic = false;

	// Dark remake (U7). Components: region beds then layers (table order), emitters (one per spot), encounter stingers.
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAudioComponent>> AreaLoopComponents;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAudioComponent>> EmitterComponents;
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> EncounterStingerComponent;
	bool bEncounterDucking = false;
	FAbyssDuckDef EncounterDuck;
	float EncounterStingerGain = 1.f;
	TSharedPtr<FAbyssAudioRemake> Remake;

	// Footsteps / hero state from the last frame.
	TWeakObjectPtr<AAbyssCharacterActor> BoundHero;
	FDelegateHandle HeroNotifyHandle;
	bool bHeroMoving = false;
	bool bHeroAlive = true;
	FVector2D HeroTile = FVector2D::ZeroVector;
	FVector2D LastFallbackTile = FVector2D::ZeroVector;
	double FallbackDistanceCm = 0.0;
	double LastFootNotifySec = -1000.0;
	double LastFootstepSec = -1000.0;
	FName HeroSurface;
	FName HeroTileName;
	FName CurrentZoneTheme;
	bool bInSubterraneanZone = false;
	float CurrentReverbSendMin = 0.12f;
	float CurrentReverbSendMax = 0.22f;
	float CurrentLpfRadiusMin = 700.f;
	float CurrentLpfRadiusMax = 2400.f;
	float CurrentLpfFreqAtMax = 2800.f;
	float CurrentAmbiencePitch = 1.0f;
	float CurrentAmbienceLpfHz = 18000.f;
	int32 LastFootstepVariant = INDEX_NONE;
	double LastPreviewSec = -1000.0;
	bool bInSession = false;
	FStreamableManager AudioStreamable;
	TSharedPtr<FStreamableHandle> AudioPreloadHandle;
};
