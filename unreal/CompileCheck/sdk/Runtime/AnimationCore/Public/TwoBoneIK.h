// Stub SDK. Real header: Engine/Source/Runtime/AnimationCore/Public/TwoBoneIK.h (UE 5.x source knowledge).
#pragma once

#include "CoreMinimal.h"

namespace AnimationCore
{
	void SolveTwoBoneIK(FTransform& InOutRootTransform, FTransform& InOutJointTransform, FTransform& InOutEndTransform,
		const FVector& JointTarget, const FVector& Effector, bool bAllowStretching, double StartStretchRatio,
		double MaxStretchScale);
}
