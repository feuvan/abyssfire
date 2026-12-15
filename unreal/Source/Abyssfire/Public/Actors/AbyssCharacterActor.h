// AAbyssCharacterActor: the presentation of one living core entity - hero, monster, NPC, pet, escort
// (ARCHITECTURE 6, art-inventory-ch1.md 2.4-2.5 / 3-5, combat-feel.md 10-13).
//
// * Skeletal mesh from the art manifest (meshes face +Y: the body is turned by the manifest's yaw offset), weapons on the
//   weapon_r / weapon_l sockets (I6 / R4), blob shadow, elite crown + affix aura.
// * Animation through UAbyssAnimInstance: locomotion (Idle / Walk / Run at ground speed / refSpeed) chosen from the
//   snapshot; actions (attack, cast, dodge, death, signature) started by EvPlayAnim at the rate and offset that put the
//   authored beat on the core's contact time; hurt = full Hurt clip when idle / moving, HurtAdd jolt during actions.
// * Hit feedback from the EvHit profile: white flash (flashMs), hero pain tint, recoil (snap along the blow, squash,
//   tilt, eased back), per-actor hit-stop (ApplyHitStop), monster wind-up telegraph tint, status tints (R8), thrown death
//   + fade (combat-feel.md 13.2). All material feedback goes through custom primitive data (AbyssCpd).
// * Selection rim (DECISIONS R16, WorldContract.md 7): a hull-only follower (leader-pose copy of the body + weapon copies)
//   drawn with MI_AF_SelectRim outside the whole figure's silhouette; the world builder picks the kind every frame.
// * Dark remake 2G (U3, Private/Actors/AbyssCorpseRules.h): held items beyond the two hands (the Unburied's kettle helm)
//   are components of their own (with selection-rim copies like the hands'); a corpse-holding death plays the Death clip
//   at rate 1 and holds its last frame for the corpse layer (no throw, spin, hop or fade; today's fade when no entry
//   adopts it in time; once the held pose has been drawn the body stops ticking its pose); the ash look swaps every
//   toon / ink slot of the body and the held items to the M_AF_Toon_Ash / M_AF_Outline_Ash twins (dynamic instances
//   with the slot's parameters; scalars Grey / Dissolve / HuskTopCm), and a risen body reverses it over its Rise; the
//   elite marker can be the Wave 2 sigil (socket fx_elite, absolute scale, level float + symmetric bob + turn).
// * Dark remake 2G stage H (K6 Ashnumb, Private/World/AbyssWorldStateRules.h): while the hero carries Ashnumb stacks its
//   toon slots move to the M_AF_Toon_Ashnumb twin (dynamic instances with the slot's parameters; scalars BandTop /
//   BandHeightCm): an ash band from the feet up whose top rises with the stacks; where the tier draws no band (mobile
//   low) or the twin is missing, the status tint multiplies #8A8480 at .25 + .05 x stacks instead.
// * The actor does not tick: UAbyssWorldBuilder calls PresentFrame once per rendered frame with the interpolated state.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "abyss/base/Types.h"
#include "abyss/sim/Events.h"

#include "Framework/AbyssPresenter.h"
#include "Framework/AbyssTypes.h"
#include "World/AbyssArtManifest.h"
#include "World/AbyssWorldTypes.h"

#include "AbyssCharacterActor.generated.h"

class UAbyssAnimInstance;
class UAbyssAssetLibrary;
class UAnimSequence;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPoseableMeshComponent;
class UPrimitiveComponent;
class USceneComponent;
class USkeletalMesh;
class USkeletalMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;

namespace abyss
{
	struct AnimTimingTable;
}

/** Everything the world builder resolved for a new character (valid during InitCharacter only). */
struct FAbyssCharacterSetup
{
	abyss::EntityId Id = abyss::kNoEntity;
	abyss::EntityKind Kind = abyss::EntityKind::None;
	FString DefId;
	FString ArtId;
	const FAbyssArtAsset* Art = nullptr;
	float VisualScale = 1.f;
	/** anim_timing.json preset of the entity's rig (combat-feel.md 10.4). */
	float HurtKnockbackPx = 8.f;
	float HurtDurationMs = 200.f;
	float DeathDurationMs = 500.f;
	float DodgeDurationMs = 260.f;
	const abyss::AnimTimingTable* AnimTiming = nullptr;
	/** Hero pain tint (hit_feedback.json painTint). */
	FLinearColor PainTintColor = FLinearColor(1.f, 0.42f, 0.42f);
	float PainTintMs = 100.f;
	bool bFlying = false;
	float HoverCm = 0.f;
	bool bElite = false;
	TArray<FLinearColor> AffixColors;
	bool bCastShadow = true;
	bool bOptimizeAnimation = false;   // URO + tick only when rendered (monsters, ambient NPCs)
	/**
	 * Radial rigs (the slime): the web has one front (se) view and only mirrors it (CharacterAnimator.setFacing without
	 * views), so the face always shows. The actor turns to the camera-facing 3/4 direction on the side of the desired
	 * facing instead of the facing itself (aimed actions stay in the camera-facing half plane).
	 */
	bool bSingleView = false;
	/** The fixed camera yaw (W1, degrees) single-view facings are relative to. */
	float CameraYawDeg = 45.f;
	/** Ghost / afterimage tint (class Spirit colour). */
	FLinearColor SpiritColor = FLinearColor(1.f, 0.7f, 0.36f);
	/**
	 * Dark remake U3 (AbyssCorpseRules::HoldsCorpsePose): the death holds the Death clip's frame CorpseHoldFromMs (rate 1)
	 * for the corpse layer instead of today's thrown fade: the definition leaves a registry entry, its art draws one, the
	 * ash twins exist.
	 */
	bool bCorpseHold = false;
	float CorpseHoldFromMs = 0.f;
	/** The husk's top above the ground (cm, manifest corpse.husk.topCm): the ash dissolve's height fraction. */
	float HuskTopCm = 0.f;
};

/**
 * The elite marker of a marked monster (UAbyssWorldBuilder::UpdateElite): today's crown (fx_overhead, bob / turn of the
 * W1 crown) or, in a zone with a presentation theme, the Wave 2 sigil (AbyssMonsterLookRules::FSigilMotion: socket
 * fx_elite else fx_overhead, absolute scale, a level float with a symmetric bob and a steady turn).
 */
struct FAbyssEliteMarker
{
	bool bSigil = false;
	FName Socket;
	FName FallbackSocket;
	float FloatCm = 6.f;
	float BobCm = 3.f;
	float BobPeriodMs = 1600.f;
	float SpinDegPerSec = 45.f;
	bool bAbsoluteScale = true;
};

/** Interpolated per-frame state handed to the actor by the world builder. */
struct FAbyssCharacterFrame
{
	FVector Location = FVector::ZeroVector;   // feet on the ground
	FVector2D Facing = FVector2D::ZeroVector; // desired facing (UE XY, unit); zero = keep
	/** Actual travel direction (UE XY, unit) for strafe/backpedal split locomotion; zero = fall back to Facing. */
	FVector2D MoveDir = FVector2D::ZeroVector;
	/** Live camera orbit yaw (degrees) so single-view rigs always face the active orbiting camera. */
	float CameraYawDeg = 45.f;
	float SpeedCmS = 0.f;
	bool bMoving = false;
	bool bAlive = true;
	bool bWindingUp = false;
	bool bExhausted = false;
	bool bTalking = false;
	uint32 StatusMask = 0;
	/** Monsters: the world builder's elite / affix state (re-rolled on respawn). */
	bool bElite = false;
	/** Monsters (K1): a pose the core holds (MonsterView::holdAction: Taunt while the mini-boss's dialogue holds it). */
	abyss::AnimAction HoldAction = abyss::AnimAction::Idle;
	/** Monsters: stunned (status Stun): the Stun clip loops while no action plays. */
	bool bStunned = false;
	/** Monsters: the zone mood's wind-up tints (DR5, zone_moods.json port.windupTint); unset = the web port's tints. */
	bool bHasWindupTint = false;
	FLinearColor WindupTint = FLinearColor::White;
	FLinearColor WindupTintElite = FLinearColor::White;
	/** Monsters (K7): it stands dormant (MonsterView::dormant): a still pose - Idle's first frame - until it wakes. */
	bool bDormant = false;
	/** Its rank along its dormant line (0 = the line's first man; UAbyssWorldBuilder::RankDormant): the Rise of rank k
	 *  starts k x 50 ms late (AbyssSubDungeonRules::RiseDelayMs). */
	int32 DormantRank = 0;
	/** Monsters: after the hero (chase / attack / flee): no idle variant (AbyssAnimActionRules::IdleVariantDue). */
	bool bAggro = false;
	/** The hero (K6): its Ashnumb stacks (HeroView::ashnumbStacks; 0 = none). */
	int32 AshnumbStacks = 0;
	/** The tier draws the per-stack Ashnumb band (AbyssWorldStateRules::BandAllowed: every tier but mobile low). */
	bool bAshnumbBand = false;
};

class AAbyssCharacterActor;
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnAbyssCharacterNotify, AAbyssCharacterActor* /*Actor*/, FName /*Notify*/);

/**
 * Selection rim of a character (DECISIONS R16, WorldContract.md 7, contract C1). Colour and width beyond the ink at 720
 * rows: Hero #FFF4DC 2 px (always, while alive), Target #FF5A3C 1.5 px (attack target / ring indicator), Hover #FFB03C
 * 1.5 px (hovered monster that is not the target).
 */
enum class EAbyssSelectionRim : uint8
{
	None,
	Hero,
	Target,
	Hover,
};

enum class EAbyssCharacterAction : uint8
{
	None,
	Attack,
	Cast,
	Hurt,
	Dodge,
	Death,
	Signature,
	Work,
	Talk,
	Emote,   // K1 monster actions without a beat: Roar, Taunt, Stun, Rise (AbyssAnimActionRules)
};

UCLASS(NotBlueprintable)
class ABYSSFIRE_API AAbyssCharacterActor : public AActor, public IAbyssPresenter
{
	GENERATED_BODY()

public:
	AAbyssCharacterActor();

	/** Loads the mesh / clips / weapons and configures the components. Returns false without art (actor stays hidden). */
	bool InitCharacter(const FAbyssCharacterSetup& Setup, UAbyssAssetLibrary& Assets);
	/** Per rendered frame. VisualDeltaSec is dilated by the S6 slow motion; RealDeltaSec is not (hit-stop timers). */
	void PresentFrame(const FAbyssCharacterFrame& Frame, const FAbyssFrameInfo& Info, float VisualDeltaSec, float RealDeltaSec);
	/** Places the actor without blending (spawn / zone entry / respawn). */
	void SnapTo(const FVector& Location, const FVector2D& Facing);

	// ---- IAbyssPresenter ----
	virtual void OnPlayAnim(const abyss::EvPlayAnim& Event, const FAbyssFrameInfo& Frame) override;
	virtual void OnHitTaken(const abyss::EvHit& Event) override;
	virtual void OnHitDealt(const abyss::EvHit& Event) override;
	virtual void ApplyHitStop(float DurationMs) override;
	virtual void OnStatusApplied(const abyss::EvStatusApplied& Event) override;
	virtual void OnStatusExpired(const abyss::EvStatusExpired& Event) override;
	virtual void OnTeleported(const abyss::EvEntityTeleported& Event) override;
	virtual void OnAttackCancelled(const abyss::EvMonsterAttackCancelled& Event) override;
	virtual void OnRenamed(const abyss::EvMonsterRenamed& Event) override;

	// ---- world builder hooks ----
	/** Hero equipment (I6): mesh per hand socket; nullptr = the class default attachment of that socket. */
	void SetWeaponMeshes(UStaticMesh* MainHand, FName MainSocket, UStaticMesh* OffHand, FName OffSocket);
	/**
	 * Wave 3: swaps the hero's body skeletal mesh to Armor Tier 1..3 (`SK_Hero_<Class>{,_T2,_T3}` sharing `SKEL_Human`),
	 * preserving `UAbyssAnimInstance` playback phase and syncing `RimBody`, `BandWarm`, and dodge-ghost copies without
	 * crashing if optional tier assets are missing (safe fallback to Tier 1).
	 */
	void SetArmorVisualTier(int32 NewTier);
	int32 GetArmorVisualTier() const { return ArmorVisualTier; }
	/**
	 * Wave 4: initiates a Hanged overhead ambush drop from `+420 cm` canopy height down to `0 cm` over `320 ms`
	 * (with impact dust & damped bounce settle), ticking smoothly until landed without disturbing walking/nav height.
	 */
	void TriggerAmbushDrop();
	bool IsAmbushDropping() const { return bAmbushDropping; }
	float GetAmbushDropOffsetCm() const { return bAmbushDropping ? AmbushDropLiftCm : 0.f; }
	/** Elite state can change on respawn-in-place (affix re-roll). Marker: the crown (default) or the Wave 2 sigil. */
	void SetElite(bool bInElite, const TArray<FLinearColor>& AffixColors, UStaticMesh* CrownMesh, UStaticMesh* AuraMesh,
		UMaterialInterface* AuraMaterial, const FAbyssEliteMarker& Marker = FAbyssEliteMarker());
	/** Two dodge afterimages along the path (art-inventory-ch1.md 8.7 NS_Hero_DodgeAfterimage). */
	void SpawnAfterimages(const FVector& From, const FVector& To, UMaterialInterface* GhostMaterial);
	/** Hero death / respawn presentation (sink + fade, combat-feel.md 13.3). */
	void OnHeroRespawned();
	/** A hard reset of feedback state (zone change for the reused hero actor). */
	void ResetPresentation();

	// ---- corpse layer hooks (dark remake U3, UAbyssCorpseLayer) ----
	/** Dying with its pose held for the corpse layer (setup bCorpseHold), not yet faded by the fallback. */
	bool HoldsCorpsePose() const { return bCorpseDeath || (bHasPendingDeath && bCorpseHold); }
	/**
	 * Wave 3 close-out (3D note 36; AbyssSubDungeonRules::CollapseDelayMs): the Death the core sends in the cleanse's
	 * step (armed at ArmedSimMs) is shown DelayMs late - the body keeps standing until then. Any other Death plays at
	 * once (AbyssSubDungeonRules::DefersCollapse). No effect on a body that is already dying.
	 */
	void DeferNextDeath(double DelayMs, double ArmedSimMs);
	/** The delay of a deferred Death that has not started yet (0: none): the corpse layer starts its husk that late. */
	double GetPendingDeathDelayMs() const { return bHasPendingDeath ? PendingDeathDelayMs : 0.0; }
	/** Set up to hold its death pose for the corpse layer when it dies (FAbyssCharacterSetup::bCorpseHold). */
	bool WillHoldCorpsePose() const { return bCorpseHold; }
	/**
	 * 2G review X5 (UAbyssCorpseLayer::WarmAshPipelines): hidden, registered copies on Owner (under its root) of this
	 * body's skeletal mesh and of each held item's static mesh not yet in SeenMeshes, every toon / ink slot on its ash
	 * twin, so the twins' pipeline states precache with the zone instead of at the first grey. Appended to Out.
	 */
	void AddAshWarmComponents(AActor& Owner, UMaterialInterface* ToonAsh, UMaterialInterface* InkAsh,
		TSet<const UObject*>& SeenMeshes, TArray<UPrimitiveComponent*>& Out) const;
	/** The hero's Ashnumb band is on its toon slots (diagnostics, the in-game autotest). */
	bool IsAshnumbBandShown() const { return bBandApplied; }
	/** The corpse layer took the body: the pose holds for as long as the layer keeps the actor (no fallback fade). */
	void AdoptAsCorpse();
	/** A husk that did not die here (a map seed, a late view): the Death clip at its hold frame, frozen, no fade. */
	void PoseAsHusk();
	/**
	 * The ash look: every toon / ink slot of the body and the held items on the M_AF_Toon_Ash / M_AF_Outline_Ash twins,
	 * Grey and Dissolve 0..1, TopCm the dissolve's height (<= 0: the setup's husk top, else the visual height). Nothing is
	 * swapped while both are 0. False when the twins are missing (an older content build: logged once).
	 */
	bool SetAshLook(float Grey, float Dissolve, float TopCm = 0.f);
	/** Back to the slots' own materials. */
	void ClearAshLook();
	/** A risen body: the ash it rose with reverses linearly to none over SpanMs of sim time from StartSimMs. */
	void BeginAshRise(float StartGrey, float StartDissolve, double StartSimMs, double SpanMs);
	/** The husk's blob shadow alpha (1 = as alive); it follows the pelvis while the body lies. */
	void SetHuskShadowAlpha(float Alpha);
	/** Forces the body's LOD (USkinnedMeshComponent::SetForcedLOD: 1-based, 0 = automatic); a settled husk draws LOD1. */
	void SetForcedBodyLod(int32 OneBasedLod);
	/** World location of Socket on the held item showing the static mesh ItemAsset (EvBlock: the tower shield's face). */
	bool GetHeldItemSocket(FName ItemAsset, FName Socket, FVector& OutLocation) const;
	/** The art clip ClipName carries FX_* notifies of its own (a buff / call clip that shows its pulse on its beats). */
	bool ClipHasFxNotifies(FName ClipName) const;
	/** The body's drawn scale (the art's scale x the instance's visual scale: a hunt leader's x1.25). */
	float GetBodyScale() const { return BodyScale; }
	/**
	 * Shadow presentation of the render tier (DECISIONS P10 revised): the blob shadow shows whenever bBlob (every tier),
	 * at 0.7 of its alpha where the sun casts a CSM (bCastDynamic: the body and weapons cast the sun shadow and contact
	 * shadows); without CSM the blob is the only ground contact, at full alpha.
	 */
	void SetShadowMode(bool bBlob, bool bCastDynamic);
	/**
	 * Selection rim (DECISIONS R16, contract C1): UAbyssWorldBuilder::UpdateSelectionRims calls it every frame; a repeat of
	 * the current kind is ignored. The first non-None call creates the hull-only follower (a leader-pose copy of the body
	 * showing only its ink-hull sections, weapon copies on the same sockets) drawn with dynamic instances of
	 * MI_AF_SelectRim; None hides it (the components are kept for reuse). The rim dithers with the body's Fade, casts no
	 * shadow and hides while the actor is hidden, dying or ghosted. At most 3 characters hold a rim at a time.
	 */
	void SetSelectionRim(EAbyssSelectionRim Kind);
	EAbyssSelectionRim GetSelectionRim() const { return RimKind; }
	/** Ambient-adaptive hero rim: soft warm outline in calm exploration, crisp high-contrast rim in combat/occlusion. */
	void SetHeroRimElevated(bool bElevated);

	// ---- AActor ----
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// ---- queries ----
	abyss::EntityId GetEntityId() const { return EntityId; }
	abyss::EntityKind GetEntityKind() const { return EntityKind; }
	FVector GetAnchorLocation(EAbyssAnchor Anchor) const;
	float GetVisualHeightCm() const { return VisualHeightCm; }
	float GetBlobRadiusCm() const { return BlobRadiusCm; }
	USkeletalMeshComponent* GetBody() const { return Body; }
	/** Main-hand weapon mesh (trail sockets tip / mid / guard), nullptr when nothing is held. */
	UStaticMeshComponent* GetMainHandMesh() const { return MainHandMesh; }
	/** fx attachments of the art asset (heroes: visor glow, trails, blade glow, halo, bloom; empty otherwise). */
	const FAbyssArtFx& GetArtFx() const { return ArtFx; }
	/** The definition id and the art asset this actor was built from (NAME_None without art). */
	const FString& GetDefId() const { return DefId; }
	FName GetArtName() const { return ArtName; }
	EAbyssCharacterAction GetCurrentAction() const { return ActionState.Action; }
	/** Death clip progress 0..1 (0 while alive). */
	float GetDeathProgress() const { return bDying ? FMath::Clamp(DeathElapsedSec / FMath::Max(0.001f, DeathTotalSec), 0.f, 1.f) : 0.f; }
	bool IsDying() const { return bDying; }
	bool IsDeathFinished() const { return bDeathFinished; }
	float GetPresentationOpacity() const { return 1.f - CpdValues[AbyssCpd::Fade]; }
	bool HasArt() const { return bHasArt; }
	/** Named anim notifies of this actor's clips (FootL / FootR / FX_*), for audio / VFX hooks. */
	FOnAbyssCharacterNotify OnCharacterNotify;

private:
	struct FActionState
	{
		EAbyssCharacterAction Action = EAbyssCharacterAction::None;
		float RemainingSec = 0.f;
		bool bFaceLock = false;
		FVector2D FaceDir = FVector2D::ZeroVector;
		/**
		 * DECISIONS C14 (4), hero only: seconds left to finish turning toward FaceDir, so the hero faces what the core
		 * releases at before the Contact / Release beat (half the beat, at most HeroAimTurnMaxSec). 0 = the M11 turn rate.
		 */
		float AimTurnBudgetSec = 0.f;
		/** A skill blink (teleport, shadow step) moved the actor during the action: the lock follows the core facing. */
		bool bFaceFollowsCore = false;
		float TelegraphRemainingSec = 0.f;
		float TelegraphTotalSec = 0.f;
		/** Active action clip metadata for seamless mid-action promote/demote between full-body and upper-body split. */
		FName ClipName;
		float PlayRate = 1.f;
		bool bForceLoop = false;
		const char* BlendState = "attack";
		bool bCanSplitUpper = false;
		/** Spine-split upper-body action: legs keep running/strafing while upper body swings/aims. */
		bool bUpperBodyOnly = false;
		/** Moving opposite to aim (>110 deg): reverse leg stride (or Strafe clip) so feet never moonwalk. */
		bool bBackpedalLegs = false;
	};

	UAnimSequence* FindClip(FName ClipName) const;
	const FAbyssArtClip* FindArtClip(FName ClipName) const;
	/** Clip for an EvPlayAnim (signature / skill-listed / variant cycling), or nullptr. */
	const FAbyssArtClip* ResolveActionClip(const abyss::EvPlayAnim& Event);
	/** bForceLoop: hold / stun poses loop whatever the clip's own loop flag (AbyssAnimActionRules::ForcesLoop). */
	void PlayClip(const FAbyssArtClip& Clip, float Rate, float StartSec, const char* ToState, bool bForceLoop = false);
	void UpdateLocomotion(const FAbyssCharacterFrame& Frame);
	/** Promotes/demotes hero actions between full-body and spine-split upper-body with move/stop hysteresis. */
	void SyncUpperBodySplit(const FAbyssCharacterFrame& Frame, const FAbyssFrameInfo& Info, float DeltaSec);
	/** Game-thread terrain sampling for two-bone foot IK and upper-body aim yaw twist. */
	void UpdateUpperBodyAndFootIk(const FAbyssCharacterFrame& Frame);
	/** Deterministic procedural secondary bone springs (turn banking, acceleration lean, directional hit recoil). */
	void UpdateSecondaryMotion(const FAbyssCharacterFrame& Frame, float DeltaSec);
	/** Advances CurrentYawDeg; true when it changed (PresentFrame applies it together with the location). */
	bool UpdateFacing(const FAbyssCharacterFrame& Frame, float DeltaSec);
	/** bSingleView: the facing shown for a desired one (se / sw toward the camera; bAimed keeps an aim in front). */
	FVector2D SingleViewFacing(const FVector2D& Desired, bool bAimed);
	void UpdateRecoil(float DeltaSec);
	void UpdateDeath(float DeltaSec);
	void UpdateMaterialFeedback(const FAbyssCharacterFrame& Frame, float DeltaSec);
	void UpdateEliteVisuals(float DeltaSec);
	void UpdateAfterimages(float DeltaSec);
	void UpdateDodgeOffset(float DeltaSec);
	void StartRecoil(const FVector& FromWorld, float Strength);
	void StartJolt(float Strength);
	void BeginDeath(const abyss::EvPlayAnim& Event);
	/** Corpse-holding death (U3): the Death clip at rate 1 to its hold frame, standing in place, no fade. */
	void BeginCorpseDeath();
	/** The twins on every toon / ink slot (once); false without them. */
	bool EnsureAshMaterials(float TopCm);
	/** The ash rise of a risen body, per frame on the sim clock. */
	void UpdateAshRise(double RenderSimMs);
	/** A held pose that has been drawn stops the body's tick (no pose evaluation / bone refresh); anything else resumes it. */
	void UpdateHeldPoseTick();
	/**
	 * Ashnumb (K6, 2G stage H): the body's M_AF_Toon slots on M_AF_Toon_Ashnumb while Stacks > 0 and the tier draws the
	 * band (bAllowed), BandTop following the stacks; back to the slots' own materials otherwise. True while the band shows
	 * (else the status tint carries Ashnumb).
	 */
	bool UpdateAshnumbBand(int32 Stacks, bool bAllowed);
	void ClearAshnumbBand();
	/** 2G review X5: BandWarm for the hero's mesh (created once, re-pointed when the mesh changes). */
	void WarmAshnumbBand(bool bCastShadow);
	/** Held items beyond the two hands (AbyssMonsterLookRules::ClassifyAttachments), each on its own socket. */
	void SetExtraItems(const TArray<TPair<UStaticMesh*, FName>>& Items);
	void SetCpd(int32 Index, float Value);
	void SetCpdColor(int32 Index, const FLinearColor& Color);
	void ApplyCpdTo(UPrimitiveComponent* Component) const;
	float BlendSecFor(const char* FromState, const char* ToState) const;
	void HandleAnimNotify(FName NotifyName);
	UAbyssAnimInstance* GetAnim() const;
	/** Selection rim: creates the follower components on first use (false without art / MI_AF_SelectRim / budget). */
	bool EnsureSelectionRim();
	/** The rim body follows the body's mesh: leader pose, rim on the ink-hull slots, every other section hidden. */
	void SyncRimBody();
	/** The rim weapon copies follow the visible weapon meshes (SetWeaponMeshes). */
	void SyncRimWeapons();
	/** A dynamic MI_AF_SelectRim for one ink-hull slot, its OutlinePx1080 / BakedWidthCm copied from that hull material. */
	UMaterialInstanceDynamic* MakeRimMaterial(UMaterialInterface* SourceHull);
	/** RimColor / RimPx720 of the current kind on every rim instance. */
	void ApplyRimLook();
	/**
	 * Shows the rim while a kind is set and the body can show one (not hidden, dying, finished or ghosted). bForce
	 * re-applies every component's visibility (the weapon copies changed).
	 */
	void UpdateSelectionRimVisibility(bool bForce = false);
	/** Takes / returns a slot of the rim budget (3 rimmed characters). */
	bool AcquireRimBudget();
	void ReleaseRimBudget();

	UPROPERTY(VisibleAnywhere, Category = "Abyss")
	TObjectPtr<USceneComponent> SceneRoot;

	/** Carries recoil / dodge offset / death throw / hover without disturbing the interpolated root. */
	UPROPERTY(VisibleAnywhere, Category = "Abyss")
	TObjectPtr<USceneComponent> VisualRoot;

	UPROPERTY(VisibleAnywhere, Category = "Abyss")
	TObjectPtr<USkeletalMeshComponent> Body;

	UPROPERTY(VisibleAnywhere, Category = "Abyss")
	TObjectPtr<UStaticMeshComponent> MainHandMesh;

	UPROPERTY(VisibleAnywhere, Category = "Abyss")
	TObjectPtr<UStaticMeshComponent> OffHandMesh;

	UPROPERTY(VisibleAnywhere, Category = "Abyss")
	TObjectPtr<UStaticMeshComponent> BlobShadow;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> CrownMesh;

	/** Held items beyond the two hands (U3: the Unburied's kettle helm on `head`), parallel to ExtraItemSockets. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> ExtraItems;

	/** The ash look's dynamic instances (one per converted slot, parallel to AshSlots). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> AshMaterials;

	/** M_AF_Toon_Ashnumb (the hero only; loaded at InitCharacter, nullptr when the content build lacks it). */
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> AshnumbMaster;

	/** The Ashnumb band's dynamic instances (one per converted toon slot, parallel to BandSlots). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> BandMaterials;

	/**
	 * 2G review X5: a hidden, registered, non-ticking copy of the hero's body with M_AF_Toon_Ashnumb on its toon slots, so
	 * the band's pipeline states precache with the hero (as the telegraph quad's) instead of at the first stack.
	 */
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> BandWarm;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> AuraMesh;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UPoseableMeshComponent>> Afterimages;

	/** Selection rim follower (DECISIONS R16): leader-pose copy of Body showing only its ink-hull sections. */
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> RimBody;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> RimMainHand;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> RimOffHand;

	/** Rim copies of the held items beyond the two hands (parallel to ExtraItems; created with the rim, kept for reuse). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> RimExtraItems;

	/** MI_AF_SelectRim (the parent of every rim instance). */
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> RimParent;

	/** BodyMask 1: the slots of the rim copies that draw nothing (every slot but the ink hull). */
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> RimMask;

	/** Rim instances of the body's ink-hull slots. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> RimBodyMaterials;

	/** Rim instances of the held copies' ink-hull slots (0 main hand, 1 off hand, 2 + i extra item i; reused on swaps). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> RimWeaponMaterials;

	/** Clips by manifest clip name (kept alive here; also cached by the asset library). */
	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UAnimSequence>> Clips;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> DefaultMainHand;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> DefaultOffHand;

	/** Wave 3: cached base Tier 1 hero skeletal mesh for instant safe fallback when T2/T3 assets are absent. */
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMesh> BaseTier1Mesh;

	int32 ArmorVisualTier = 1;

	TArray<FAbyssArtClip> ArtClips;
	FAbyssArtFx ArtFx;
	FName ArtName;
	TArray<FName> ExtraItemSockets;
	const abyss::AnimTimingTable* AnimTiming = nullptr;
	abyss::EntityId EntityId = abyss::kNoEntity;
	abyss::EntityKind EntityKind = abyss::EntityKind::None;
	FString DefId;
	FName DefaultMainSocket;
	FName DefaultOffSocket;
	bool bHasArt = false;
	float MeshYawOffsetDeg = -90.f;
	float VisualScale = 1.f;
	float VisualHeightCm = 170.f;
	float BlobRadiusCm = 30.f;
	float HoverCm = 0.f;
	bool bFlying = false;
	float HurtKnockbackPx = 8.f;
	float HurtDurationMs = 200.f;
	float DeathDurationMs = 500.f;
	float DodgeDurationMs = 260.f;
	FLinearColor PainTintColor = FLinearColor(1.f, 0.42f, 0.42f);
	float PainTintMs = 100.f;
	FLinearColor SpiritColor = FLinearColor::White;

	// animation state
	FActionState ActionState;
	FName LocomotionClip;
	/** Monsters (K1): facing toward the hero from the Taunt event while the hold lasts (the dialogue freezes the world). */
	FVector2D HoldFaceDir = FVector2D::ZeroVector;
	// ---- Wave 3 (U6) ----
	/** The body holds the dormant pose (the last frame was dormant, or its staggered Rise has not started yet). */
	bool bDormantPose = false;
	/** A dormant monster's Rise, shown a few frames late along the rank (AbyssSubDungeonRules::StaggerStart). */
	bool bHasPendingRise = false;
	/** The rank along its line the last dormant frame gave (FAbyssCharacterFrame::DormantRank). */
	int32 DormantRank = 0;
	abyss::EvPlayAnim PendingRise;
	/** The cleanse's collapse (DeferNextDeath): the armed delay, and the Death held until its delayed start. */
	double DeferDeathDelayMs = 0.0;
	double DeferDeathArmedMs = 0.0;
	bool bHasPendingDeath = false;
	double PendingDeathDelayMs = 0.0;
	/** The corpse layer adopted the body while its Death was held: the hold counts as adopted once it starts. */
	bool bAdoptPendingDeath = false;
	abyss::EvPlayAnim PendingDeath;
	/** The idle variant (manifest clip Idle_Order): time shown in plain Idle, the wait before the next one, rounds
	 *  played, and the variant's remaining time while it plays (< 0: not playing). */
	float IdleShownSec = 0.f;
	/** -1 not looked up yet, 0 the asset has no (unambiguous) idle variant, 1 IdleVariantName is its clip. */
	int32 IdleVariantState = -1;
	FName IdleVariantName;
	float IdleVariantWaitSec = -1.f;
	int32 IdleVariantRound = 0;
	float IdleVariantRemainingSec = -1.f;
	/** The last frame's visual delta (UpdateLocomotion's clock for the idle variant). */
	float LocomotionDeltaSec = 0.f;
	float SmoothedSpeedCmS = 0.f;
	bool bLastFrameMoving = false;
	FVector2D LastMoveFacing = FVector2D::ZeroVector;
	/** Hysteresis timers for upper-body split promotion (>=120 ms moving) and demotion (>=100 ms stopped). */
	float SustainedMoveSec = 0.f;
	float SustainedStopSec = 0.f;
	const char* CurrentState = "idle";   // anim_timing.json transition state names
	int32 AttackVariant = 0;
	float FreezeRemainingMs = 0.f;
	/**
	 * Frozen-world hold (classes-stats-skills 19.1, D13): sim time of the current action's Contact / Release beat
	 * (EvPlayAnim startMs + contactMs; < 0 = none). While the world is frozen before that beat the clip holds at play
	 * rate 0 and resumes on unfreeze, so the hit still lands on the notify. Separate from the hit-stop timer.
	 */
	double ActionBeatSimMs = -1.0;
	bool bWorldHold = false;
	float CurrentYawDeg = 0.f;
	bool bHasYaw = false;
	bool bSingleView = false;
	bool bSingleViewLeft = false;   // mirrored (sw) side of a single-view rig
	float SingleViewCameraYawDeg = 45.f;

	// feedback
	float FlashRemainingSec = 0.f;
	float FlashTotalSec = 0.f;
	float PainRemainingSec = 0.f;
	float PainTotalSec = 0.f;
	FVector RecoilDir = FVector::ZeroVector;
	float RecoilStrength = 0.f;
	float RecoilElapsedSec = -1.f;
	float RecoilPeakCm = 0.f;
	FVector DodgeOffset = FVector::ZeroVector;
	float DodgeElapsedSec = -1.f;
	float DodgeTotalSec = 0.f;

	// death
	bool bDying = false;
	bool bDeathFinished = false;
	bool bHeroDeath = false;
	float DeathElapsedSec = 0.f;
	float DeathTotalSec = 0.5f;
	FVector DeathThrowDir = FVector::ZeroVector;
	float DeathThrowCm = 0.f;
	float DeathAirSec = 0.f;
	float DeathHopCm = 0.f;
	float DeathSpinDeg = 0.f;
	float DeathFadeDelaySec = 0.f;
	float DeathFadeSec = 0.f;
	/**
	 * Dark remake 2G: the art's death runtime (manifest `fx.fuse.runtime` / the Death clip's `runtime`,
	 * AbyssAnimActionRules::ParseDeathRuntime): the Cinderbloat's fuse plays its Death at that rate for that long,
	 * standing (no throw / hop / spin), and does not fade before FX_Burst. Off for every other asset.
	 */
	bool bDeathRuntime = false;
	float DeathRuntimeMs = 0.f;
	float DeathRuntimeRate = 1.f;
	float DeathFadeNotBeforeSec = 0.f;
	bool bDeathRuntimeThrow = true;
	bool bDeathRuntimeHop = true;
	bool bDeathRuntimeSpin = true;

	// corpse (dark remake U3)
	bool bCorpseHold = false;
	float CorpseHoldFromSec = 0.f;
	float HuskTopCm = 0.f;
	/** This death holds its pose for the corpse layer (until the fallback fade when nobody adopts it). */
	bool bCorpseDeath = false;
	bool bCorpseAdopted = false;
	/** The clip reached its hold frame: the anim clock stays frozen (no further pose updates). */
	bool bPoseHeld = false;
	/** Rendered frames drawn since the pose froze; the body's tick stops after a few (bBodyTickPaused). */
	int32 HeldPoseRenderedFrames = 0;
	bool bBodyTickPaused = false;
	/** The body's drawn scale (AssetScale: the art's scale x VisualScale). */
	float BodyScale = 1.f;
	float HuskShadowAlpha = 1.f;

	// ash look (dark remake U3): the slots on the twins (component, slot, the material it had)
	struct FAshSlot
	{
		TWeakObjectPtr<UPrimitiveComponent> Component;
		int32 Slot = 0;
		TWeakObjectPtr<UMaterialInterface> Original;
	};
	TArray<FAshSlot> AshSlots;
	bool bAshApplied = false;
	bool bAshUnavailable = false;
	float AshGrey = -1.f;
	float AshDissolve = -1.f;
	float AshTopCm = -1.f;
	bool bAshRise = false;
	float RiseStartGrey = 0.f;
	float RiseStartDissolve = 0.f;
	double RiseStartSimMs = 0.0;
	double RiseSpanMs = 0.0;

	// Ashnumb band (K6, 2G stage H): the hero's toon slots on M_AF_Toon_Ashnumb (component, slot, the material it had)
	TArray<FAshSlot> BandSlots;
	bool bBandApplied = false;
	/** No M_AF_Toon slot on the body: the band never shows (the tint carries Ashnumb). */
	bool bBandNoSlots = false;
	float BandTopApplied = -1.f;
	/** The height the band measures (the art's heightCm, object space: the pre-skinned z of the feet is 0). */
	float BandHeightCm = 176.f;

	// elite
	bool bElite = false;
	TArray<FLinearColor> AffixColors;
	float EliteTimeSec = 0.f;
	FAbyssEliteMarker EliteMarker;

	// afterimages
	TArray<float> AfterimageAge;
	TArray<float> AfterimageAlpha;

	// custom primitive data cache (AbyssCpd)
	float CpdValues[AbyssCpd::Count] = {};
	bool bCpdDirty = true;
	bool bBlobWanted = true;
	bool bHasBlobAssets = false;
	/** The sun casts a CSM on this tier (SetShadowMode): the blob draws at 0.7 of its alpha (DECISIONS P10 revised). */
	bool bBlobUnderSunShadow = false;

	// selection rim (DECISIONS R16 + ambient-adaptive hero grounding)
	EAbyssSelectionRim RimKind = EAbyssSelectionRim::None;
	bool bHeroRimElevated = false;
	bool bRimBudgetHeld = false;
	bool bRimShown = false;
	/** MI_AF_SelectRim is missing (older content build): logged once, never retried. */
	bool bRimUnavailable = false;

	// Wave 4: Hanged overhead ambush drop animation (active only while descending; never alters SceneRoot nav height)
	bool bAmbushDropping = false;
	bool bAmbushImpactTriggered = false;
	float AmbushDropElapsedMs = 0.f;
	float AmbushDropLiftCm = 0.f;
	float AmbushDropSquashZ = 1.f;

	// Track 3 (v0.41): Deterministic procedural secondary bone springs (Zero Chaos; copied as POD to anim worker)
	struct FSpringAxis
	{
		float Value = 0.f;
		float Velocity = 0.f;
	};
	FSpringAxis BankRollSpring;
	FSpringAxis AccelPitchSpring;
	FSpringAxis RecoilPitchSpring;
	FSpringAxis RecoilRollSpring;
	FSpringAxis HeadYawSpring;
	float PrevSecondarySpeedCmS = 0.f;
	float PrevSecondaryYawDeg = 0.f;
	bool bHasSecondaryHistory = false;
};
