#include "Anim/AbyssAnimInstance.h"

#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimationPoseData.h"
#include "AnimationRuntime.h"
#include "BonePose.h"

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
				Time = Length + FMath::Fmod(Time, Length);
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
	 * Analytic two-bone IK in component space (worker-thread safe, NaN-proof).
	 * Adjusts Thigh and Calf orientations so Foot reaches TargetFootPos while preserving the existing knee bend plane,
	 * then applies a gentle terrain-slope pitch to the foot bone.
	 */
	void SolveTwoBoneLegIk(FCSPose<FCompactPose>& CSPose, FCompactPoseBoneIndex ThighBone,
		FCompactPoseBoneIndex CalfBone, FCompactPoseBoneIndex FootBone, float FootLiftZCm, float SlopePitchDeg, float Alpha)
	{
		if (!ThighBone.IsValid() || !CalfBone.IsValid() || !FootBone.IsValid() || Alpha <= UE_KINDA_SMALL_NUMBER)
		{
			return;
		}
		const FTransform ThighCS = CSPose.GetComponentSpaceTransform(ThighBone);
		const FTransform CalfCS = CSPose.GetComponentSpaceTransform(CalfBone);
		const FTransform FootCS = CSPose.GetComponentSpaceTransform(FootBone);

		const FVector PThigh = ThighCS.GetLocation();
		const FVector PCalf = CalfCS.GetLocation();
		const FVector PFoot = FootCS.GetLocation();

		const FVector UpperVec = PCalf - PThigh;
		const FVector LowerVec = PFoot - PCalf;
		const double L1 = UpperVec.Size();
		const double L2 = LowerVec.Size();
		if (L1 < 1.0 || L2 < 1.0)
		{
			return;
		}

		const FVector TargetFootPos = PFoot + FVector(0.0, 0.0, static_cast<double>(FootLiftZCm * Alpha));
		const FVector CurrentToFoot = PFoot - PThigh;
		const FVector DesiredToFoot = TargetFootPos - PThigh;
		const double CurrentDist = CurrentToFoot.Size();
		const double RawDesiredDist = DesiredToFoot.Size();
		if (CurrentDist < 1.0 || RawDesiredDist < 1.0)
		{
			return;
		}

		const double MinReach = FMath::Abs(L1 - L2) + 1.0;
		const double MaxReach = (L1 + L2) * 0.995;
		const double DesiredDist = FMath::Clamp(RawDesiredDist, MinReach, MaxReach);

		// Compute knee bend plane normal from the current limb triangle (fallback to character right axis +X).
		FVector BendNormal = FVector::CrossProduct(UpperVec, LowerVec);
		if (!BendNormal.Normalize() || BendNormal.ContainsNaN())
		{
			BendNormal = FVector(1.0, 0.0, 0.0);
		}

		// Desired interior hip angle (between Thigh->Target and Thigh->Calf) and knee angle (between -Upper and Lower).
		const double CosHipCurrent = FMath::Clamp((L1 * L1 + CurrentDist * CurrentDist - L2 * L2) / (2.0 * L1 * CurrentDist), -1.0, 1.0);
		const double CosHipDesired = FMath::Clamp((L1 * L1 + DesiredDist * DesiredDist - L2 * L2) / (2.0 * L1 * DesiredDist), -1.0, 1.0);
		const double HipAngleDelta = FMath::Acos(CosHipDesired) - FMath::Acos(CosHipCurrent);

		// First align the overall hip->foot direction, then open/close the hip angle around the knee bend axis.
		const FVector CurDir = CurrentToFoot / CurrentDist;
		const FVector DesDir = DesiredToFoot / RawDesiredDist;
		const FQuat SwingToTarget = FQuat::FindBetweenNormals(CurDir, DesDir);
		const FVector RotatedBendAxis = SwingToTarget.RotateVector(BendNormal).GetSafeNormal();
		const FQuat HipDelta = FQuat(RotatedBendAxis, -HipAngleDelta) * SwingToTarget;

		FTransform NewThighCS = ThighCS;
		NewThighCS.SetRotation((HipDelta * ThighCS.GetRotation()).GetNormalized());
		CSPose.SetComponentSpaceTransform(ThighBone, NewThighCS);

		// Re-query calf and foot after updating thigh, then bend calf so foot meets TargetFootPos.
		const FTransform UpdatedCalfCS = CSPose.GetComponentSpaceTransform(CalfBone);
		const FTransform UpdatedFootCS = CSPose.GetComponentSpaceTransform(FootBone);
		const FVector CurLowerDir = (UpdatedFootCS.GetLocation() - UpdatedCalfCS.GetLocation()).GetSafeNormal();
		const FVector DesLowerDir = (TargetFootPos - UpdatedCalfCS.GetLocation()).GetSafeNormal();
		if (!CurLowerDir.IsNearlyZero() && !DesLowerDir.IsNearlyZero())
		{
			const FQuat CalfDelta = FQuat::FindBetweenNormals(CurLowerDir, DesLowerDir);
			FTransform NewCalfCS = UpdatedCalfCS;
			NewCalfCS.SetRotation((CalfDelta * UpdatedCalfCS.GetRotation()).GetNormalized());
			CSPose.SetComponentSpaceTransform(CalfBone, NewCalfCS);
		}

		// Conform foot pitch smoothly to the ground slope.
		if (FMath::Abs(SlopePitchDeg) > 0.25f)
		{
			FTransform NewFootCS = CSPose.GetComponentSpaceTransform(FootBone);
			const double PitchRad = FMath::DegreesToRadians(static_cast<double>(FMath::Clamp(SlopePitchDeg, -MaxSlopePitchDeg, MaxSlopePitchDeg) * Alpha));
			// Character meshes face +Y in component space, so lateral pitch axis is +X.
			const FQuat SlopeRot(FVector(1.0, 0.0, 0.0), PitchRad);
			NewFootCS.SetRotation((SlopeRot * NewFootCS.GetRotation()).GetNormalized());
			CSPose.SetComponentSpaceTransform(FootBone, NewFootCS);
		}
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

	if (bHasUpper || bHasTorsoTwist || bHasFootIk)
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

		// ---- component-space torso aim yaw twist + pelvis drop + two-bone foot terrain IK ----
		const bool bRunTwist = bHasTorsoTwist && Spine01Bone.IsValid();
		const bool bRunIk = bHasFootIk && PelvisBone.IsValid() && ThighLBone.IsValid() && ThighRBone.IsValid();
		if (bRunTwist || bRunIk)
		{
			FCSPose<FCompactPose> CSPose;
			CSPose.InitPose(Output.Pose);

			if (bRunIk)
			{
				// Drop pelvis so the downhill foot can reach the ground without hyper-extending the leg.
				const float PelvisDropCm = FMath::Clamp(FootIk.PelvisOffsetCm, -MaxFootOffsetCm, 0.f) * FootIk.Alpha;
				if (FMath::Abs(PelvisDropCm) > 0.1f)
				{
					FTransform PelvisCS = CSPose.GetComponentSpaceTransform(PelvisBone);
					PelvisCS.AddToTranslation(FVector(0.0, 0.0, static_cast<double>(PelvisDropCm)));
					CSPose.SetComponentSpaceTransform(PelvisBone, PelvisCS);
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
					CSPose.SetComponentSpaceTransform(SpineChain[S], SpineCS);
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
	Rate = FMath::Max(0.f, PlayRate);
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
	Rate = FMath::Max(0.f, PlayRate);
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
	float LengthSec, bool bWrapped)
{
	if (Notifies.Num() == 0 || !OnNotify.IsBound())
	{
		return;
	}
	for (const FAbyssArtNotify& Notify : Notifies)
	{
		const float T = Notify.TimeSec;
		const bool bCrossed = bWrapped ? (T > PrevTimeSec && T <= LengthSec) || (T >= 0.f && T <= NewTimeSec)
									   : (T > PrevTimeSec && T <= NewTimeSec);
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
		const bool bWrapped = AdvanceTime(ToTime, DeltaSeconds * Rate, Length, bToLoop);
		if (ToTime != Previous || bWrapped)
		{
			FireNotifies(CurrentNotifies, Previous, ToTime, Length, bWrapped);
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
		const bool bWrapped = AdvanceTime(UpperTime, DeltaSeconds * UpperRate, Length, bUpperLoop);
		if (UpperTime != Previous || bWrapped)
		{
			FireNotifies(UpperNotifies, Previous, UpperTime, Length, bWrapped);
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
