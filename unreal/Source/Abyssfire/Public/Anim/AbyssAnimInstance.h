// UAbyssAnimInstance: the animation player of every character (DECISIONS P5, ue58-platform.md 7.2 Option A). No Animation
// Blueprint: a native UAnimInstance whose proxy evaluates a crossfade between two sequences plus one additive layer
// (the HurtAdd "jolt"). Timing belongs to the core: the owning actor starts clips from EvPlayAnim at the play rate and
// start offset that put the authored Contact / Release beat on the core's contact time; this class only advances time
// on the game thread (in the proxy's PreUpdate, before the layers are copied; frozen during the actor's hit-stop or a
// frozen-world hold) and reports the named notifies of the art manifest (Contact, Release, FootL, FootR, FX_*) when the
// playhead crosses them.
#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"

#include "World/AbyssArtManifest.h"

#include "AbyssAnimInstance.generated.h"

class UAnimSequence;

DECLARE_MULTICAST_DELEGATE_OneParam(FOnAbyssAnimNotify, FName /*NotifyName*/);

/** One sampled layer, copied to the proxy every update (worker-thread safe). */
struct FAbyssAnimLayer
{
	const UAnimSequence* Seq = nullptr;
	float TimeSec = 0.f;
	bool bLoop = true;
};

/** Game-thread terrain foot IK inputs copied as pure POD into FAbyssAnimProxy (zero UObject/UWorld access on worker). */
struct FAbyssFootIkParams
{
	float LeftFootOffsetCm = 0.f;
	float RightFootOffsetCm = 0.f;
	float PelvisOffsetCm = 0.f;
	float LeftSlopePitchDeg = 0.f;
	float RightSlopePitchDeg = 0.f;
	float Alpha = 0.f;
};

/** Game-thread procedural secondary bone-spring offsets copied as pure POD into FAbyssAnimProxy (Zero Chaos). */
struct FAbyssSecondaryMotionParams
{
	float PelvisRollDeg = 0.f;
	float SpinePitchDeg = 0.f;
	float SpineRollDeg = 0.f;
	float HeadLagYawDeg = 0.f;
	float HeadPitchDeg = 0.f;
	float Alpha = 0.f;
};

struct FAbyssAnimProxy : public FAnimInstanceProxy
{
	FAbyssAnimProxy() = default;
	explicit FAbyssAnimProxy(UAnimInstance* InAnimInstance)
		: FAnimInstanceProxy(InAnimInstance)
	{
	}

protected:
	/** Game thread: advance the instance's clock (UAbyssAnimInstance::AdvanceClock), then copy the layers. */
	virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override;
	/** Worker thread: sample + blend + spine-split upper body + torso aim twist + two-bone foot IK + additive. */
	virtual bool Evaluate(FPoseContext& Output) override;

private:
	void EnsureBoneCache(const FBoneContainer& BoneContainer);

	FAbyssAnimLayer FromLayer;
	FAbyssAnimLayer ToLayer;
	float ToWeight = 1.f;
	FAbyssAnimLayer UpperLayer;
	float UpperWeight = 0.f;
	float TorsoAimYawDeg = 0.f;
	FAbyssFootIkParams FootIk;
	FAbyssSecondaryMotionParams SecondaryMotion;
	FAbyssAnimLayer AddLayer;
	float AddWeight = 0.f;

	// Worker-thread bone cache, rebuilt automatically whenever BoneContainer serial changes.
	uint16 CachedBoneSerial = 0;
	bool bBoneCacheValid = false;
	FCompactPoseBoneIndex PelvisBone{ INDEX_NONE };
	FCompactPoseBoneIndex Spine01Bone{ INDEX_NONE };
	FCompactPoseBoneIndex Spine02Bone{ INDEX_NONE };
	FCompactPoseBoneIndex Spine03Bone{ INDEX_NONE };
	FCompactPoseBoneIndex HeadBone{ INDEX_NONE };
	FCompactPoseBoneIndex ThighLBone{ INDEX_NONE };
	FCompactPoseBoneIndex CalfLBone{ INDEX_NONE };
	FCompactPoseBoneIndex FootLBone{ INDEX_NONE };
	FCompactPoseBoneIndex ThighRBone{ INDEX_NONE };
	FCompactPoseBoneIndex CalfRBone{ INDEX_NONE };
	FCompactPoseBoneIndex FootRBone{ INDEX_NONE };
	TBitArray<> UpperBodyMask;
};

UCLASS(Transient, NotBlueprintable)
class ABYSSFIRE_API UAbyssAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

	friend struct FAbyssAnimProxy;

public:
	/**
	 * Starts Seq, crossfading from the current clip over BlendSec (blend table: anim_timing.json transitionsMs).
	 * StartTimeSec offsets the playhead (an action that began earlier in sim time). Notifies are those of the manifest
	 * clip (clip time at play rate 1).
	 */
	void Play(UAnimSequence* Seq, bool bLoop, float PlayRate, float BlendSec, float StartTimeSec,
		TConstArrayView<FAbyssArtNotify> Notifies);
	/** Locomotion speed matching: changes the rate of the current clip without restarting it. */
	void SetPlayRate(float PlayRate);
	/**
	 * Spine-split upper-body action layer (blends spine_01 and all upper-body/arm/head descendants over running legs
	 * for 360-degree strafe-shooting and move-while-slashing).
	 */
	void SetUpperBodyAction(UAnimSequence* Seq, bool bLoop, float PlayRate, float BlendInSec, float BlendOutSec,
		float StartTimeSec, TConstArrayView<FAbyssArtNotify> Notifies = {});
	/** Smoothly blends out any active upper-body action layer. */
	void ClearUpperBodyAction(float BlendOutSec = 0.1f);
	bool IsUpperBodyActionActive() const { return UpperSeq != nullptr && UpperWeightCurrent > UE_KINDA_SMALL_NUMBER; }
	float GetUpperBodyTime() const { return UpperTime; }
	/** Smooth procedural spine yaw twist toward the aim direction (degrees, clamped to +-60). */
	void SetTorsoAimYawOffset(float YawDeg);
	/** Game-thread ground-height offsets for two-bone leg IK and pelvis drop on 3D terrain slopes. */
	void SetFootGroundOffsets(float LeftFootOffsetCm, float RightFootOffsetCm, float LeftSlopePitchDeg,
		float RightSlopePitchDeg, float IkAlpha);
	/** Deterministic procedural secondary bone-spring angles (turn bank, accel lean, directional hit recoil). */
	void SetSecondaryMotion(const FAbyssSecondaryMotionParams& InParams);
	/** Additive one-shot on top of the current pose (HurtAdd), weight fading out over the clip's last 30 %. */
	void PlayAdditive(UAnimSequence* Seq, float Weight, float PlayRate = 1.f);
	/** Hit-stop (combat-feel.md 11.2): freezes this actor's animation only. */
	void SetFrozen(bool bInFrozen);
	bool IsFrozen() const { return bFrozen; }

	UAnimSequence* GetCurrentSequence() const { return ToSeq; }
	float GetCurrentTime() const { return ToTime; }
	float GetCurrentLength() const;
	float GetPlayRate() const { return Rate; }
	/** A one-shot clip reached its end (holds the last pose). */
	bool IsCurrentFinished() const;

	/** Named notify crossed by the current clip's playhead (game thread, during the anim update). */
	FOnAbyssAnimNotify OnNotify;

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override;

private:
	/**
	 * Advances the playheads, blend and additive fade and fires the crossed notifies. Called by FAbyssAnimProxy::PreUpdate
	 * (game thread) before the layers are copied for evaluation; not from NativeUpdateAnimation, which UAnimInstance runs
	 * after PreUpdateAnimation (the copy would always sample the previous update's times).
	 */
	void AdvanceClock(float DeltaSeconds);
	void FireNotifies(const TArray<FAbyssArtNotify>& Notifies, float PrevTimeSec, float NewTimeSec, float LengthSec,
		bool bWrapped, bool bReverse = false);

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> FromSeq;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> ToSeq;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> UpperSeq;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> AdditiveSeq;

	TArray<FAbyssArtNotify> CurrentNotifies;
	TArray<FAbyssArtNotify> UpperNotifies;
	float FromTime = 0.f;
	float ToTime = 0.f;
	float FromRate = 1.f;
	float Rate = 1.f;
	float UpperTime = 0.f;
	float UpperRate = 1.f;
	float UpperBlendInSec = 0.08f;
	float UpperBlendOutSec = 0.12f;
	float UpperWeightCurrent = 0.f;
	bool bUpperLoop = false;
	bool bUpperFadingOut = false;
	float TorsoAimYawTarget = 0.f;
	float TorsoAimYawCurrent = 0.f;
	FAbyssFootIkParams FootIkTarget;
	FAbyssFootIkParams FootIkCurrent;
	FAbyssSecondaryMotionParams SecondaryMotionCurrent;
	float AddTime = 0.f;
	float AddWeightTarget = 0.f;
	float AddRate = 1.f;
	float BlendElapsedSec = 0.f;
	float BlendSec = 0.f;
	bool bFromLoop = true;
	bool bToLoop = true;
	bool bFrozen = false;
};
