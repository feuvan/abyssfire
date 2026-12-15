#include "Anim/AbyssAnimInstance.h"

#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimationPoseData.h"
#include "AnimationRuntime.h"
#include "Anim/AbyssFootIkRules.h"
#include "BonePose.h"
#include "TwoBoneIK.h"

namespace AbyssAnimPrivate
{
	constexpr float MaxTorsoYawDeg = 60.f;
	constexpr float MaxFootOffsetCm = 28.f;
	constexpr float MaxSlopePitchDeg = 22.f;

	float SequenceLength(const UAnimSequence* Seq)
	{
		return Seq != nullptr ? static_cast<float>(Seq->GetPlayLength()) : 0.f;
	}

	/** Advances a playhead; loops wrap, one-shots clamp at the end. Returns true when a loop wrapped. */
	bool AdvanceTime(float& Time, float Delta, float Length, bool bLoop)
	{
		if (Length <= UE_KINDA_SMALL_NUMBER)
		{
			Time = 0.f;
			return false;
		}
		Time += Delta;
		if (bLoop)
		{
			if (Time >= Length)
			{
				Time = FMath::Fmod(Time, Length);
				return true;
			}
			if (Time < 0.f)
			{
				Time = FMath::Fmod(Time, Length);
				if (Time < 0.f)
				{
					Time += Length;
				}
				return true;
			}
			return false;
		}
		Time = FMath::Clamp(Time, 0.f, Length);
		return false;
	}

	void SampleLayer(const FAbyssAnimLayer& Layer, FPoseContext& Context)
	{
		FAnimationPoseData PoseData(Context);
		const FAnimExtractContext Extract(static_cast<double>(Layer.TimeSec), /*bExtractRootMotion*/ false,
			FDeltaTimeRecord(), Layer.bLoop);
		Layer.Seq->GetAnimationPose(PoseData, Extract);
	}

	FCompactPoseBoneIndex FindCompactBone(const FBoneContainer& BoneContainer, const FName BoneName)
	{
		const int32 PoseIndex = BoneContainer.GetPoseBoneIndexForBoneName(BoneName);
		return PoseIndex != INDEX_NONE
			? BoneContainer.MakeCompactPoseIndex(FMeshPoseBoneIndex(PoseIndex))
			: FCompactPoseBoneIndex(INDEX_NONE);
	}

	/**
	 * Exact two-bone leg IK in component space using AnimationCore::SolveTwoBoneIK + FCSPose::LocalBlendCSBoneTransforms.
	 * Preserves upper/lower bone lengths with zero stretching, places FootCS on its exact terrain target Z, applies
	 * terrain slope pitch, and writes all three bones sorted by bone index so child transforms stay consistent.
	 */
	void SolveTwoBoneLegIk(FCSPose<FCompactPose>& CSPose, FCompactPoseBoneIndex ThighBone,
		FCompactPoseBoneIndex CalfBone, FCompactPoseBoneIndex FootBone, float FootLiftZCm, float SlopePitchDeg, float Alpha)
	{
		if (!ThighBone.IsValid() || !CalfBone.IsValid() || !FootBone.IsValid() || Alpha <= UE_KINDA_SMALL_NUMBER)
		{
			return;
		}
		FTransform ThighCS = CSPose.GetComponentSpaceTransform(ThighBone);
		FTransform CalfCS = CSPose.GetComponentSpaceTransform(CalfBone);
		FTransform FootCS = CSPose.GetComponentSpaceTransform(FootBone);

		const FVector PThigh = ThighCS.GetLocation();
		const FVector PCalf = CalfCS.GetLocation();
		const FVector PFoot = FootCS.GetLocation();

		const double L1 = (PCalf - PThigh).Size();
		const double L2 = (PFoot - PCalf).Size();
		if (L1 < 1.0 || L2 < 1.0)
		{
			return;
		}

		// Compute anatomical knee pole target via pure rules (component-space +Y forward fallback).
		const AbyssFootIkRules::FVec3 PoleV = AbyssFootIkRules::ComputeKneeJointTarget(
			{ PThigh.X, PThigh.Y, PThigh.Z },
			{ PCalf.X, PCalf.Y, PCalf.Z },
			{ PFoot.X, PFoot.Y, PFoot.Z });
		const FVector JointTarget(PoleV.X, PoleV.Y, PoleV.Z);
		const FVector Effector = PFoot + FVector(0.0, 0.0, static_cast<double>(FootLiftZCm));

		AnimationCore::SolveTwoBoneIK(ThighCS, CalfCS, FootCS, JointTarget, Effector,
			/*bAllowStretching*/ false, /*StartStretchRatio*/ 1.0, /*MaxStretchScale*/ 1.0);

		// Conform foot pitch smoothly to the ground slope (meshes face +Y, lateral pitch axis is +X).
		if (FMath::Abs(SlopePitchDeg) > 0.25f)
		{
			const double PitchRad = FMath::DegreesToRadians(
				static_cast<double>(FMath::Clamp(SlopePitchDeg, -MaxSlopePitchDeg, MaxSlopePitchDeg)));
			const FQuat SlopeRot(FVector(1.0, 0.0, 0.0), PitchRad);
			FootCS.SetRotation((SlopeRot * FootCS.GetRotation()).GetNormalized());
		}

		TArray<FBoneTransform, TInlineAllocator<3>> LegTransforms;
		LegTransforms.Emplace(ThighBone, ThighCS);
		LegTransforms.Emplace(CalfBone, CalfCS);
		LegTransforms.Emplace(FootBone, FootCS);
		LegTransforms.Sort(FCompareBoneTransformIndex());
		CSPose.LocalBlendCSBoneTransforms(LegTransforms, FMath::Clamp(Alpha, 0.f, 1.f));
	}
}

// =====================================================================================================================
// Proxy (worker thread evaluation)
// =====================================================================================================================

void FAbyssAnimProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
	UAbyssAnimInstance* Instance = CastChecked<UAbyssAnimInstance>(InAnimInstance);
	// UAnimInstance::UpdateAnimation runs PreUpdateAnimation (this copy) BEFORE NativeUpdateAnimation, so the clock is
	// advanced here, on the game thread, before the layers are copied: the pose evaluated on the worker thread then uses
	// the same playhead that just fired the Contact / Release / Foot / FX_* notifies (combat-feel contact beat), and a
	// Play() / hit-stop freeze reaches the pose on the next update instead of one update later.
	Instance->AdvanceClock(DeltaSeconds);
	FromLayer = FAbyssAnimLayer{ Instance->FromSeq.Get(), Instance->FromTime, Instance->bFromLoop };
	ToLayer = FAbyssAnimLayer{ Instance->ToSeq.Get(), Instance->ToTime, Instance->bToLoop };
	ToWeight = Instance->BlendSec <= 0.f ? 1.f : FMath::Clamp(Instance->BlendElapsedSec / Instance->BlendSec, 0.f, 1.f);
	UpperLayer = FAbyssAnimLayer{ Instance->UpperSeq.Get(), Instance->UpperTime, Instance->bUpperLoop };
	UpperWeight = Instance->UpperSeq != nullptr ? FMath::Clamp(Instance->UpperWeightCurrent, 0.f, 1.f) : 0.f;
	TorsoAimYawDeg = Instance->TorsoAimYawCurrent;
	FootIk = Instance->FootIkCurrent;
	SecondaryMotion = Instance->SecondaryMotionCurrent;
	AddLayer = FAbyssAnimLayer{ Instance->AdditiveSeq.Get(), Instance->AddTime, false };
	AddWeight = 0.f;
	if (AddLayer.Seq != nullptr)
	{
		// Full weight, fading out over the last 30 % of the clip so the jolt never pops.
		const float Length = AbyssAnimPrivate::SequenceLength(AddLayer.Seq);
		const float FadeStart = Length * 0.7f;
		const float Fade = Length > FadeStart ? FMath::Clamp((AddLayer.TimeSec - FadeStart) / (Length - FadeStart), 0.f, 1.f) : 0.f;
		AddWeight = Instance->AddWeightTarget * (1.f - Fade * Fade * (3.f - 2.f * Fade));
	}
}

void FAbyssAnimProxy::EnsureBoneCache(const FBoneContainer& BoneContainer)
{
	using namespace AbyssAnimPrivate;
	const uint16 Serial = BoneContainer.GetSerialNumber();
	if (bBoneCacheValid && CachedBoneSerial == Serial)
	{
		return;
	}
	CachedBoneSerial = Serial;
	bBoneCacheValid = true;

	PelvisBone = FindCompactBone(BoneContainer, FName(TEXT("pelvis")));
	Spine01Bone = FindCompactBone(BoneContainer, FName(TEXT("spine_01")));
	Spine02Bone = FindCompactBone(BoneContainer, FName(TEXT("spine_02")));
	Spine03Bone = FindCompactBone(BoneContainer, FName(TEXT("spine_03")));
	HeadBone = FindCompactBone(BoneContainer, FName(TEXT("head")));
	ThighLBone = FindCompactBone(BoneContainer, FName(TEXT("thigh_l")));
	CalfLBone = FindCompactBone(BoneContainer, FName(TEXT("calf_l")));
	FootLBone = FindCompactBone(BoneContainer, FName(TEXT("foot_l")));
	ThighRBone = FindCompactBone(BoneContainer, FName(TEXT("thigh_r")));
	CalfRBone = FindCompactBone(BoneContainer, FName(TEXT("calf_r")));
	FootRBone = FindCompactBone(BoneContainer, FName(TEXT("foot_r")));

	const int32 NumBones = BoneContainer.GetCompactPoseNumBones();
	UpperBodyMask.Init(false, NumBones);
	if (Spine01Bone.IsValid())
	{
		for (int32 BoneIdx = 0; BoneIdx < NumBones; ++BoneIdx)
		{
			FCompactPoseBoneIndex Walk(BoneIdx);
			while (Walk.IsValid())
			{
				if (Walk == Spine01Bone)
				{
					UpperBodyMask[BoneIdx] = true;
					break;
				}
				Walk = BoneContainer.GetParentBoneIndex(Walk);
			}
		}
	}
}

bool FAbyssAnimProxy::Evaluate(FPoseContext& Output)
{
	using namespace AbyssAnimPrivate;
	if (ToLayer.Seq == nullptr)
	{
		Output.ResetToRefPose();
		return true;
	}
	if (FromLayer.Seq == nullptr || ToWeight >= 1.f)
	{
		SampleLayer(ToLayer, Output);
	}
	else
	{
		FPoseContext PoseA(Output);
		FPoseContext PoseB(Output);
		SampleLayer(FromLayer, PoseA);
		SampleLayer(ToLayer, PoseB);
		const FAnimationPoseData DataA(PoseA);
		const FAnimationPoseData DataB(PoseB);
		FAnimationPoseData OutData(Output);
		FAnimationRuntime::BlendTwoPosesTogether(DataA, DataB, /*WeightOfPoseOne*/ 1.f - ToWeight, OutData);
	}

	const bool bHasUpper = UpperLayer.Seq != nullptr && UpperWeight > UE_KINDA_SMALL_NUMBER;
	const bool bHasTorsoTwist = FMath::Abs(TorsoAimYawDeg) > 0.25f;
	const bool bHasFootIk = FootIk.Alpha > 0.01f
		&& (FMath::Abs(FootIk.LeftFootOffsetCm) > 0.35f || FMath::Abs(FootIk.RightFootOffsetCm) > 0.35f
			|| FMath::Abs(FootIk.PelvisOffsetCm) > 0.35f || FMath::Abs(FootIk.LeftSlopePitchDeg) > 0.5f
			|| FMath::Abs(FootIk.RightSlopePitchDeg) > 0.5f);
	const bool bHasSecondaryMotion = SecondaryMotion.Alpha > 0.01f
		&& (FMath::Abs(SecondaryMotion.PelvisRollDeg) > 0.08f
			|| FMath::Abs(SecondaryMotion.SpinePitchDeg) > 0.08f
			|| FMath::Abs(SecondaryMotion.SpineRollDeg) > 0.08f
			|| FMath::Abs(SecondaryMotion.HeadLagYawDeg) > 0.08f
			|| FMath::Abs(SecondaryMotion.HeadPitchDeg) > 0.08f);

	if (bHasUpper || bHasTorsoTwist || bHasFootIk || bHasSecondaryMotion)
	{
		const FBoneContainer& BoneContainer = Output.Pose.GetBoneContainer();
		EnsureBoneCache(BoneContainer);

		// ---- spine-split upper-body action layer ----
		if (bHasUpper && Spine01Bone.IsValid())
		{
			FPoseContext UpperPose(Output);
			SampleLayer(UpperLayer, UpperPose);
			const int32 NumBones = Output.Pose.GetNumBones();
			const int32 MaskLen = FMath::Min(NumBones, UpperBodyMask.Num());
			for (int32 BoneIdx = 0; BoneIdx < MaskLen; ++BoneIdx)
			{
				if (!UpperBodyMask[BoneIdx])
				{
					continue;
				}
				const FCompactPoseBoneIndex CompactIdx(BoneIdx);
				const float BoneWeight = (CompactIdx == Spine01Bone) ? (UpperWeight * 0.65f) : UpperWeight;
				FTransform Blended;
				Blended.Blend(Output.Pose[CompactIdx], UpperPose.Pose[CompactIdx], BoneWeight);
				Blended.NormalizeRotation();
				Output.Pose[CompactIdx] = Blended;
			}
		}

		// ---- component-space torso aim yaw twist + pelvis drop + two-bone foot terrain IK + secondary bone springs ----
		const bool bRunTwist = bHasTorsoTwist && Spine01Bone.IsValid();
		const bool bRunIk = bHasFootIk && PelvisBone.IsValid() && ThighLBone.IsValid() && ThighRBone.IsValid();
		const bool bRunSecondary = bHasSecondaryMotion && (PelvisBone.IsValid() || Spine01Bone.IsValid() || HeadBone.IsValid());
		if (bRunTwist || bRunIk || bRunSecondary)
		{
			FCSPose<FCompactPose> CSPose;
			CSPose.InitPose(Output.Pose);

			if (bRunIk)
			{
				// Drop pelvis first via SafeSetCSBoneTransforms so children (thigh/calf/foot) automatically re-evaluate
				// at the lowered pelvis position when queried below.
				const float PelvisDropCm = FMath::Clamp(FootIk.PelvisOffsetCm, -MaxFootOffsetCm, 0.f) * FootIk.Alpha;
				if (FMath::Abs(PelvisDropCm) > 0.1f)
				{
					FTransform PelvisCS = CSPose.GetComponentSpaceTransform(PelvisBone);
					PelvisCS.AddToTranslation(FVector(0.0, 0.0, static_cast<double>(PelvisDropCm)));
					const FBoneTransform PelvisUpdate(PelvisBone, PelvisCS);
					CSPose.SafeSetCSBoneTransforms(MakeArrayView(&PelvisUpdate, 1));
				}

				const float LeftLiftCm = FMath::Clamp(FootIk.LeftFootOffsetCm - FootIk.PelvisOffsetCm, -MaxFootOffsetCm, MaxFootOffsetCm);
				const float RightLiftCm = FMath::Clamp(FootIk.RightFootOffsetCm - FootIk.PelvisOffsetCm, -MaxFootOffsetCm, MaxFootOffsetCm);
				SolveTwoBoneLegIk(CSPose, ThighLBone, CalfLBone, FootLBone, LeftLiftCm, FootIk.LeftSlopePitchDeg, FootIk.Alpha);
				SolveTwoBoneLegIk(CSPose, ThighRBone, CalfRBone, FootRBone, RightLiftCm, FootIk.RightSlopePitchDeg, FootIk.Alpha);
			}

			if (bRunTwist)
			{
				const float ClampedYaw = FMath::Clamp(TorsoAimYawDeg, -MaxTorsoYawDeg, MaxTorsoYawDeg);
				const FCompactPoseBoneIndex SpineChain[3] = { Spine01Bone, Spine02Bone, Spine03Bone };
				const float SpineShare[3] = { 0.30f, 0.40f, 0.30f };
				for (int32 S = 0; S < 3; ++S)
				{
					if (!SpineChain[S].IsValid())
					{
						continue;
					}
					FTransform SpineCS = CSPose.GetComponentSpaceTransform(SpineChain[S]);
					const FQuat YawRot(FVector::UpVector, FMath::DegreesToRadians(static_cast<double>(ClampedYaw * SpineShare[S])));
					SpineCS.SetRotation((YawRot * SpineCS.GetRotation()).GetNormalized());
					const FBoneTransform SpineUpdate(SpineChain[S], SpineCS);
					CSPose.SafeSetCSBoneTransforms(MakeArrayView(&SpineUpdate, 1));
				}
			}

			if (bRunSecondary)
			{
				// Character component space: +Y forward (roll axis), +X right (pitch axis), +Z up (yaw axis).
				const float W = FMath::Clamp(SecondaryMotion.Alpha, 0.f, 1.f);
				if (PelvisBone.IsValid() && FMath::Abs(SecondaryMotion.PelvisRollDeg) > 0.08f)
				{
					FTransform PelvisCS = CSPose.GetComponentSpaceTransform(PelvisBone);
					const FQuat BankRot(FVector(0.0, 1.0, 0.0),
						FMath::DegreesToRadians(static_cast<double>(SecondaryMotion.PelvisRollDeg * 0.45f * W)));
					PelvisCS.SetRotation((BankRot * PelvisCS.GetRotation()).GetNormalized());
					const FBoneTransform PelvisUpdate(PelvisBone, PelvisCS);
					CSPose.SafeSetCSBoneTransforms(MakeArrayView(&PelvisUpdate, 1));
				}

				if (FMath::Abs(SecondaryMotion.SpinePitchDeg) > 0.08f || FMath::Abs(SecondaryMotion.SpineRollDeg) > 0.08f)
				{
					const FCompactPoseBoneIndex SpineChain[3] = { Spine01Bone, Spine02Bone, Spine03Bone };
					const float SpineShare[3] = { 0.28f, 0.38f, 0.34f };
					for (int32 S = 0; S < 3; ++S)
					{
						if (!SpineChain[S].IsValid())
						{
							continue;
						}
						FTransform SpineCS = CSPose.GetComponentSpaceTransform(SpineChain[S]);
						const FQuat PitchRot(FVector(1.0, 0.0, 0.0),
							FMath::DegreesToRadians(static_cast<double>(SecondaryMotion.SpinePitchDeg * SpineShare[S] * W)));
						const FQuat RollRot(FVector(0.0, 1.0, 0.0),
							FMath::DegreesToRadians(static_cast<double>(SecondaryMotion.SpineRollDeg * SpineShare[S] * W)));
						SpineCS.SetRotation((RollRot * PitchRot * SpineCS.GetRotation()).GetNormalized());
						const FBoneTransform SpineUpdate(SpineChain[S], SpineCS);
						CSPose.SafeSetCSBoneTransforms(MakeArrayView(&SpineUpdate, 1));
					}
				}

				if (HeadBone.IsValid()
					&& (FMath::Abs(SecondaryMotion.HeadLagYawDeg) > 0.08f || FMath::Abs(SecondaryMotion.HeadPitchDeg) > 0.08f))
				{
					FTransform HeadCS = CSPose.GetComponentSpaceTransform(HeadBone);
					const FQuat YawRot(FVector::UpVector,
						FMath::DegreesToRadians(static_cast<double>(SecondaryMotion.HeadLagYawDeg * W)));
					const FQuat PitchRot(FVector(1.0, 0.0, 0.0),
						FMath::DegreesToRadians(static_cast<double>(SecondaryMotion.HeadPitchDeg * W)));
					HeadCS.SetRotation((YawRot * PitchRot * HeadCS.GetRotation()).GetNormalized());
					const FBoneTransform HeadUpdate(HeadBone, HeadCS);
					CSPose.SafeSetCSBoneTransforms(MakeArrayView(&HeadUpdate, 1));
				}
			}

			FCSPose<FCompactPose>::ConvertComponentPosesToLocalPosesSafe(CSPose, Output.Pose);
		}
	}

	if (AddLayer.Seq != nullptr && AddWeight > UE_KINDA_SMALL_NUMBER)
	{
		FPoseContext AdditivePose(Output, /*bOverrideExpectsAdditivePose*/ true);
		SampleLayer(AddLayer, AdditivePose);
		FAnimationPoseData BaseData(Output);
		const FAnimationPoseData AdditiveData(AdditivePose);
		FAnimationRuntime::AccumulateAdditivePose(BaseData, AdditiveData, AddWeight, AAT_LocalSpaceBase);
		Output.Pose.NormalizeRotations();
	}
	return true;
}

// =====================================================================================================================
// Instance (game thread)
// =====================================================================================================================

FAnimInstanceProxy* UAbyssAnimInstance::CreateAnimInstanceProxy()
{
	return new FAbyssAnimProxy(this);
}

void UAbyssAnimInstance::DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy)
{
	delete static_cast<FAbyssAnimProxy*>(InProxy);
}

void UAbyssAnimInstance::Play(UAnimSequence* Seq, bool bLoop, float PlayRate, float InBlendSec, float StartTimeSec,
	TConstArrayView<FAbyssArtNotify> Notifies)
{
	using namespace AbyssAnimPrivate;
	if (Seq == nullptr)
	{
		return;
	}
	if (ToSeq != nullptr && InBlendSec > 0.f)
	{
		FromSeq = ToSeq;
		FromTime = ToTime;
		FromRate = bFrozen ? 0.f : Rate;
		bFromLoop = bToLoop;
		BlendSec = InBlendSec;
		BlendElapsedSec = 0.f;
	}
	else
	{
		FromSeq = nullptr;
		BlendSec = 0.f;
		BlendElapsedSec = 0.f;
	}
	ToSeq = Seq;
	bToLoop = bLoop;
	Rate = bLoop ? PlayRate : FMath::Max(0.f, PlayRate);
	const float Length = SequenceLength(Seq);
	ToTime = 0.f;
	AdvanceTime(ToTime, FMath::Max(0.f, StartTimeSec), Length, bLoop);
	CurrentNotifies.Reset();
	CurrentNotifies.Append(Notifies.GetData(), Notifies.Num());
	// Notifies at or before the start offset of a late-started action are not replayed; a notify exactly at the start
	// (FootL at 0 ms) fires on the first update.
	FireNotifies(CurrentNotifies, FMath::Max(0.f, ToTime - UE_KINDA_SMALL_NUMBER), ToTime, Length, false);
}

void UAbyssAnimInstance::SetPlayRate(float PlayRate)
{
	Rate = bToLoop ? PlayRate : FMath::Max(0.f, PlayRate);
}

void UAbyssAnimInstance::SetUpperBodyAction(UAnimSequence* Seq, bool bLoop, float PlayRate, float InBlendInSec,
	float InBlendOutSec, float StartTimeSec, TConstArrayView<FAbyssArtNotify> Notifies)
{
	using namespace AbyssAnimPrivate;
	if (Seq == nullptr)
	{
		ClearUpperBodyAction(InBlendOutSec);
		return;
	}
	UpperSeq = Seq;
	bUpperLoop = bLoop;
	bUpperFadingOut = false;
	UpperRate = FMath::Max(0.f, PlayRate);
	UpperBlendInSec = FMath::Max(0.01f, InBlendInSec);
	UpperBlendOutSec = FMath::Max(0.02f, InBlendOutSec);
	if (InBlendInSec <= 0.f)
	{
		UpperWeightCurrent = 1.f;
	}
	const float Length = SequenceLength(Seq);
	UpperTime = 0.f;
	AdvanceTime(UpperTime, FMath::Max(0.f, StartTimeSec), Length, bLoop);
	UpperNotifies.Reset();
	UpperNotifies.Append(Notifies.GetData(), Notifies.Num());
	FireNotifies(UpperNotifies, FMath::Max(0.f, UpperTime - UE_KINDA_SMALL_NUMBER), UpperTime, Length, false);
}

void UAbyssAnimInstance::ClearUpperBodyAction(float InBlendOutSec)
{
	if (UpperSeq == nullptr)
	{
		return;
	}
	if (InBlendOutSec <= 0.f)
	{
		UpperSeq = nullptr;
		UpperWeightCurrent = 0.f;
		bUpperFadingOut = false;
		UpperNotifies.Reset();
		return;
	}
	UpperBlendOutSec = FMath::Max(0.02f, InBlendOutSec);
	bUpperFadingOut = true;
}

void UAbyssAnimInstance::SetTorsoAimYawOffset(float YawDeg)
{
	TorsoAimYawTarget = FMath::Clamp(YawDeg, -AbyssAnimPrivate::MaxTorsoYawDeg, AbyssAnimPrivate::MaxTorsoYawDeg);
}

void UAbyssAnimInstance::SetFootGroundOffsets(float LeftFootOffsetCm, float RightFootOffsetCm, float LeftSlopePitchDeg,
	float RightSlopePitchDeg, float IkAlpha)
{
	using namespace AbyssAnimPrivate;
	FootIkTarget.LeftFootOffsetCm = FMath::Clamp(LeftFootOffsetCm, -MaxFootOffsetCm, MaxFootOffsetCm);
	FootIkTarget.RightFootOffsetCm = FMath::Clamp(RightFootOffsetCm, -MaxFootOffsetCm, MaxFootOffsetCm);
	FootIkTarget.PelvisOffsetCm = FMath::Clamp(FMath::Min(0.f, FMath::Min(FootIkTarget.LeftFootOffsetCm, FootIkTarget.RightFootOffsetCm)),
		-MaxFootOffsetCm, 0.f);
	FootIkTarget.LeftSlopePitchDeg = FMath::Clamp(LeftSlopePitchDeg, -MaxSlopePitchDeg, MaxSlopePitchDeg);
	FootIkTarget.RightSlopePitchDeg = FMath::Clamp(RightSlopePitchDeg, -MaxSlopePitchDeg, MaxSlopePitchDeg);
	FootIkTarget.Alpha = FMath::Clamp(IkAlpha, 0.f, 1.f);
}

void UAbyssAnimInstance::SetSecondaryMotion(const FAbyssSecondaryMotionParams& InParams)
{
	SecondaryMotionCurrent.PelvisRollDeg = FMath::Clamp(InParams.PelvisRollDeg, -12.f, 12.f);
	SecondaryMotionCurrent.SpinePitchDeg = FMath::Clamp(InParams.SpinePitchDeg, -22.f, 22.f);
	SecondaryMotionCurrent.SpineRollDeg = FMath::Clamp(InParams.SpineRollDeg, -18.f, 18.f);
	SecondaryMotionCurrent.HeadLagYawDeg = FMath::Clamp(InParams.HeadLagYawDeg, -25.f, 25.f);
	SecondaryMotionCurrent.HeadPitchDeg = FMath::Clamp(InParams.HeadPitchDeg, -18.f, 18.f);
	SecondaryMotionCurrent.Alpha = FMath::Clamp(InParams.Alpha, 0.f, 1.f);
}

void UAbyssAnimInstance::PlayAdditive(UAnimSequence* Seq, float Weight, float PlayRate)
{
	AdditiveSeq = Seq;
	AddTime = 0.f;
	AddWeightTarget = FMath::Clamp(Weight, 0.f, 1.f);
	AddRate = FMath::Max(0.01f, PlayRate);
}

void UAbyssAnimInstance::SetFrozen(bool bInFrozen)
{
	bFrozen = bInFrozen;
}

float UAbyssAnimInstance::GetCurrentLength() const
{
	return AbyssAnimPrivate::SequenceLength(ToSeq);
}

bool UAbyssAnimInstance::IsCurrentFinished() const
{
	if (ToSeq == nullptr || bToLoop)
	{
		return false;
	}
	return ToTime >= GetCurrentLength() - UE_KINDA_SMALL_NUMBER;
}

void UAbyssAnimInstance::FireNotifies(const TArray<FAbyssArtNotify>& Notifies, float PrevTimeSec, float NewTimeSec,
	float LengthSec, bool bWrapped, bool bReverse)
{
	if (Notifies.Num() == 0 || !OnNotify.IsBound())
	{
		return;
	}
	for (const FAbyssArtNotify& Notify : Notifies)
	{
		const float T = Notify.TimeSec;
		bool bCrossed = false;
		if (bReverse)
		{
			bCrossed = bWrapped ? ((T < PrevTimeSec && T >= 0.f) || (T <= LengthSec && T >= NewTimeSec))
								: (T < PrevTimeSec && T >= NewTimeSec);
		}
		else
		{
			bCrossed = bWrapped ? ((T > PrevTimeSec && T <= LengthSec) || (T >= 0.f && T <= NewTimeSec))
								: (T > PrevTimeSec && T <= NewTimeSec);
		}
		if (bCrossed)
		{
			OnNotify.Broadcast(Notify.Name);
		}
	}
}

void UAbyssAnimInstance::AdvanceClock(float DeltaSeconds)
{
	using namespace AbyssAnimPrivate;
	if (DeltaSeconds <= 0.f)
	{
		return;
	}

	// Smooth procedural torso twist & foot IK continuously on the game thread.
	const float IkSmooth = 1.f - FMath::Exp(-16.f * DeltaSeconds);
	TorsoAimYawCurrent = FMath::Lerp(TorsoAimYawCurrent, TorsoAimYawTarget, IkSmooth);
	FootIkCurrent.LeftFootOffsetCm = FMath::Lerp(FootIkCurrent.LeftFootOffsetCm, FootIkTarget.LeftFootOffsetCm, IkSmooth);
	FootIkCurrent.RightFootOffsetCm = FMath::Lerp(FootIkCurrent.RightFootOffsetCm, FootIkTarget.RightFootOffsetCm, IkSmooth);
	FootIkCurrent.PelvisOffsetCm = FMath::Lerp(FootIkCurrent.PelvisOffsetCm, FootIkTarget.PelvisOffsetCm, IkSmooth);
	FootIkCurrent.LeftSlopePitchDeg = FMath::Lerp(FootIkCurrent.LeftSlopePitchDeg, FootIkTarget.LeftSlopePitchDeg, IkSmooth);
	FootIkCurrent.RightSlopePitchDeg = FMath::Lerp(FootIkCurrent.RightSlopePitchDeg, FootIkTarget.RightSlopePitchDeg, IkSmooth);
	FootIkCurrent.Alpha = FMath::Lerp(FootIkCurrent.Alpha, FootIkTarget.Alpha, IkSmooth);

	if (bFrozen)
	{
		return;
	}
	if (ToSeq != nullptr)
	{
		const float Length = SequenceLength(ToSeq);
		const float Previous = ToTime;
		const float Step = DeltaSeconds * Rate;
		const bool bWrapped = AdvanceTime(ToTime, Step, Length, bToLoop);
		if (ToTime != Previous || bWrapped)
		{
			FireNotifies(CurrentNotifies, Previous, ToTime, Length, bWrapped, Step < 0.f);
		}
	}
	if (FromSeq != nullptr)
	{
		AdvanceTime(FromTime, DeltaSeconds * FromRate, SequenceLength(FromSeq), bFromLoop);
		BlendElapsedSec += DeltaSeconds;
		if (BlendElapsedSec >= BlendSec)
		{
			FromSeq = nullptr;
			BlendSec = 0.f;
			BlendElapsedSec = 0.f;
		}
	}
	if (UpperSeq != nullptr)
	{
		const float Length = SequenceLength(UpperSeq);
		const float Previous = UpperTime;
		const float Step = DeltaSeconds * UpperRate;
		const bool bWrapped = AdvanceTime(UpperTime, Step, Length, bUpperLoop);
		if (UpperTime != Previous || bWrapped)
		{
			FireNotifies(UpperNotifies, Previous, UpperTime, Length, bWrapped, Step < 0.f);
		}
		if (bUpperFadingOut)
		{
			UpperWeightCurrent = FMath::Max(0.f, UpperWeightCurrent - DeltaSeconds / FMath::Max(0.02f, UpperBlendOutSec));
			if (UpperWeightCurrent <= UE_KINDA_SMALL_NUMBER)
			{
				UpperSeq = nullptr;
				UpperWeightCurrent = 0.f;
				bUpperFadingOut = false;
				UpperNotifies.Reset();
			}
		}
		else if (!bUpperLoop && Length > UE_KINDA_SMALL_NUMBER)
		{
			const float RemainingRealSec = UpperRate > UE_KINDA_SMALL_NUMBER ? (Length - UpperTime) / UpperRate : 0.f;
			if (RemainingRealSec <= UpperBlendOutSec)
			{
				UpperWeightCurrent = FMath::Clamp(RemainingRealSec / FMath::Max(0.02f, UpperBlendOutSec), 0.f, 1.f);
				if (UpperTime >= Length - UE_KINDA_SMALL_NUMBER)
				{
					UpperSeq = nullptr;
					UpperWeightCurrent = 0.f;
					UpperNotifies.Reset();
				}
			}
			else
			{
				UpperWeightCurrent = FMath::Min(1.f, UpperWeightCurrent + DeltaSeconds / FMath::Max(0.01f, UpperBlendInSec));
			}
		}
		else
		{
			UpperWeightCurrent = FMath::Min(1.f, UpperWeightCurrent + DeltaSeconds / FMath::Max(0.01f, UpperBlendInSec));
		}
	}
	if (AdditiveSeq != nullptr)
	{
		AddTime += DeltaSeconds * AddRate;
		if (AddTime >= SequenceLength(AdditiveSeq))
		{
			AdditiveSeq = nullptr;
			AddTime = 0.f;
		}
	}
}
