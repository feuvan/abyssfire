#include "Vfx/AbyssDynamicLightPool.h"

#include "Components/PointLightComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/Scene.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"

static TAutoConsoleVariable<float> CVarAbyssDynamicLightScale(
	TEXT("abyss.DynamicLightScale"),
	1.0f,
	TEXT("Intensity multiplier for pooled 3D dynamic spell/hearth point lights (0 = off)."),
	ECVF_Default);

namespace AbyssDynamicLightPoolPrivate
{
	constexpr int32 MaxConcurrentBursts = 24;
	constexpr float DefaultSourceRadiusCm = 18.f;
	constexpr float DefaultSoftSourceRadiusCm = 28.f;
}

void FAbyssDynamicLightPool::EnsurePool(AActor& Owner, TArray<TObjectPtr<UPointLightComponent>>& InOutPool)
{
	USceneComponent* Root = Owner.GetRootComponent();
	if (Root == nullptr)
	{
		return;
	}
	const int32 TargetCount = AbyssCombatSpectacleRules::PoolLightCount;
	while (InOutPool.Num() < TargetCount)
	{
		const int32 SlotIndex = InOutPool.Num();
		const FName CompName(*FString::Printf(TEXT("AbyssSpellLight_%02d"), SlotIndex));
		UPointLightComponent* Light = NewObject<UPointLightComponent>(&Owner, CompName);
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetIntensityUnits(ELightUnits::Candelas);
		Light->bUseInverseSquaredFalloff = true;
		Light->SetSourceRadius(AbyssDynamicLightPoolPrivate::DefaultSourceRadiusCm);
		Light->SetSoftSourceRadius(AbyssDynamicLightPoolPrivate::DefaultSoftSourceRadiusCm);
		Light->SetVolumetricScatteringIntensity(AbyssCombatSpectacleRules::VolumetricScatteringIntensity);
		Light->SetCastShadows(false);
		Light->SetCastVolumetricShadow(false);
		Light->SetVisibility(false);
		Light->SetIntensity(0.f);
		Light->SetupAttachment(Root);
		Light->RegisterComponent();
		InOutPool.Add(Light);
	}
}

void FAbyssDynamicLightPool::SpawnBurstLight(const FVector& WorldPos, const FLinearColor& Color, float Intensity,
	float RadiusCm, float AttackSec, float HoldSec, float DecaySec, bool bPreferShadows)
{
	if (!(Intensity > 0.f) || !(RadiusCm > 1.f))
	{
		return;
	}
	if (BurstLights.Num() >= AbyssDynamicLightPoolPrivate::MaxConcurrentBursts)
	{
		// Replace the oldest transient burst so bursts never stall.
		int32 OldestIdx = 0;
		for (int32 Idx = 1; Idx < BurstLights.Num(); ++Idx)
		{
			if (BurstLights[Idx].AgeSec > BurstLights[OldestIdx].AgeSec)
			{
				OldestIdx = Idx;
			}
		}
		BurstLights.RemoveAtSwap(OldestIdx);
	}
	FBurstLight& Entry = BurstLights.AddDefaulted_GetRef();
	Entry.Location = WorldPos;
	Entry.Color = Color;
	Entry.PeakIntensity = Intensity;
	Entry.RadiusCm = RadiusCm;
	Entry.AgeSec = 0.f;
	Entry.Envelope.AttackSec = FMath::Max(0.f, AttackSec);
	Entry.Envelope.HoldSec = FMath::Max(0.f, HoldSec);
	Entry.Envelope.DecaySec = FMath::Max(0.02f, DecaySec);
	Entry.bPreferShadows = bPreferShadows;
}

void FAbyssDynamicLightPool::Update(float DeltaSec, const FVector& CameraFocus,
	TConstArrayView<FAbyssDynamicLightRequest> FrameLights, TArray<TObjectPtr<UPointLightComponent>>& Pool,
	int32 QualityTier, bool bMobile)
{
	const float GlobalScale = FMath::Max(0.f, CVarAbyssDynamicLightScale.GetValueOnGameThread());
	const int32 ActiveBudget = GlobalScale > 0.f
		? FMath::Min(Pool.Num(), AbyssCombatSpectacleRules::ActiveLightPoolBudget(QualityTier, bMobile))
		: 0;
	const bool bAllowShadows = AbyssCombatSpectacleRules::ShouldCastDynamicLightShadows(QualityTier, bMobile);
	const int32 MaxShadowSlots = bAllowShadows
		? FMath::Min(ActiveBudget, AbyssCombatSpectacleRules::ShadowCastingLightCount)
		: 0;

	// Advance transient burst envelopes and retire finished ones.
	for (int32 Idx = BurstLights.Num() - 1; Idx >= 0; --Idx)
	{
		BurstLights[Idx].AgeSec += FMath::Max(0.f, DeltaSec);
		if (BurstLights[Idx].AgeSec >= BurstLights[Idx].Envelope.TotalSec())
		{
			BurstLights.RemoveAtSwap(Idx, EAllowShrinking::No);
		}
	}

	if (ActiveBudget <= 0)
	{
		for (UPointLightComponent* Light : Pool)
		{
			if (Light != nullptr && Light->IsVisible())
			{
				Light->SetVisibility(false);
				Light->SetCastShadows(false);
			}
		}
		return;
	}

	RankedScratch.Reset();
	RankedScratch.Reserve(FrameLights.Num() + BurstLights.Num());

	auto PushCandidate = [this, &CameraFocus, GlobalScale](const FAbyssDynamicLightRequest& Req)
	{
		if (Req.Intensity <= UE_KINDA_SMALL_NUMBER || Req.AttenuationRadiusCm <= 1.f)
		{
			return;
		}
		const float DistSq = static_cast<float>(FVector::DistSquared2D(Req.Location, CameraFocus));
		if (DistSq > FMath::Square(3200.f))
		{
			return;
		}
		FRankedCandidate& Item = RankedScratch.AddDefaulted_GetRef();
		Item.Request = Req;
		Item.Request.Intensity *= GlobalScale;
		Item.Score = AbyssCombatSpectacleRules::ComputeLightPriority(DistSq, Item.Request.Intensity, Req.bBurst, Req.bPreferShadows);
	};

	for (const FAbyssDynamicLightRequest& Req : FrameLights)
	{
		PushCandidate(Req);
	}
	for (const FBurstLight& Burst : BurstLights)
	{
		const float Gain = AbyssCombatSpectacleRules::EvaluateEnvelope(Burst.AgeSec, Burst.Envelope);
		if (Gain <= UE_KINDA_SMALL_NUMBER)
		{
			continue;
		}
		FAbyssDynamicLightRequest Req;
		Req.Location = Burst.Location;
		Req.Color = Burst.Color;
		Req.Intensity = Burst.PeakIntensity * Gain;
		Req.AttenuationRadiusCm = Burst.RadiusCm;
		Req.bBurst = true;
		Req.bPreferShadows = Burst.bPreferShadows;
		PushCandidate(Req);
	}

	RankedScratch.Sort([](const FRankedCandidate& A, const FRankedCandidate& B)
	{
		return A.Score > B.Score;
	});

	const int32 AssignedCount = FMath::Min(ActiveBudget, RankedScratch.Num());
	const bool bVolumetric = !bMobile && QualityTier >= 3;
	for (int32 Slot = 0; Slot < Pool.Num(); ++Slot)
	{
		UPointLightComponent* Light = Pool[Slot].Get();
		if (Light == nullptr)
		{
			continue;
		}
		if (Slot >= AssignedCount)
		{
			if (Light->IsVisible())
			{
				Light->SetVisibility(false);
				Light->SetCastShadows(false);
			}
			continue;
		}
		const FAbyssDynamicLightRequest& Pick = RankedScratch[Slot].Request;
		const bool bCastShadow = Slot < MaxShadowSlots;
		Light->SetWorldLocation(Pick.Location);
		Light->SetLightColor(Pick.Color, /*bSRGB*/ true);
		Light->SetIntensity(Pick.Intensity);
		Light->SetAttenuationRadius(Pick.AttenuationRadiusCm);
		Light->SetVolumetricScatteringIntensity(bVolumetric ? AbyssCombatSpectacleRules::VolumetricScatteringIntensity : 0.f);
		if (Light->CastShadows != static_cast<uint32>(bCastShadow ? 1 : 0))
		{
			Light->SetCastShadows(bCastShadow);
		}
		if (Light->bCastVolumetricShadow != static_cast<uint32>(bVolumetric && bCastShadow ? 1 : 0))
		{
			Light->SetCastVolumetricShadow(bVolumetric && bCastShadow);
		}
		if (!Light->IsVisible())
		{
			Light->SetVisibility(true);
		}
	}
}

void FAbyssDynamicLightPool::Clear(TArray<TObjectPtr<UPointLightComponent>>& Pool)
{
	BurstLights.Reset();
	RankedScratch.Reset();
	for (UPointLightComponent* Light : Pool)
	{
		if (Light != nullptr)
		{
			Light->SetVisibility(false);
			Light->SetCastShadows(false);
			Light->SetIntensity(0.f);
		}
	}
}
