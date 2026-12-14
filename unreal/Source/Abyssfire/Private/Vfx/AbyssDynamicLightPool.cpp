#include "Vfx/AbyssDynamicLightPool.h"

#include "Algo/StableSort.h"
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
	constexpr uint64 BurstKeyMask = 0x4000000000000000ull;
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
	if (SlotStates.Num() < InOutPool.Num())
	{
		SlotStates.SetNum(InOutPool.Num());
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
	Entry.BurstId = NextBurstId++;
	if (NextBurstId == 0)
	{
		NextBurstId = 1;
	}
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
	if (SlotStates.Num() < Pool.Num())
	{
		SlotStates.SetNum(Pool.Num());
	}

	const float ClampedDelta = FMath::Max(0.f, DeltaSec);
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
		BurstLights[Idx].AgeSec += ClampedDelta;
		if (BurstLights[Idx].AgeSec >= BurstLights[Idx].Envelope.TotalSec())
		{
			BurstLights.RemoveAtSwap(Idx, EAllowShrinking::No);
		}
	}

	if (ActiveBudget <= 0)
	{
		for (int32 Slot = 0; Slot < Pool.Num(); ++Slot)
		{
			SlotStates[Slot] = FSlotState();
			if (UPointLightComponent* Light = Pool[Slot].Get(); Light != nullptr && Light->IsVisible())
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
		Req.SourceKey = AbyssDynamicLightPoolPrivate::BurstKeyMask | Burst.BurstId;
		Req.Location = Burst.Location;
		Req.Color = Burst.Color;
		Req.Intensity = Burst.PeakIntensity * Gain;
		Req.AttenuationRadiusCm = Burst.RadiusCm;
		Req.bBurst = true;
		Req.bPreferShadows = Burst.bPreferShadows;
		PushCandidate(Req);
	}

	// Stable sort with deterministic SourceKey tie-breaker so equal-score projectiles never shuffle.
	Algo::StableSort(RankedScratch, [](const FRankedCandidate& A, const FRankedCandidate& B)
	{
		if (!FMath::IsNearlyEqual(A.Score, B.Score, 1e-4f))
		{
			return A.Score > B.Score;
		}
		return A.Request.SourceKey < B.Request.SourceKey;
	});

	const int32 AssignedCount = FMath::Min(ActiveBudget, RankedScratch.Num());

	// Persistent source->slot affinity: keep continuing sources on the exact same slot component.
	TArray<int32, TInlineAllocator<12>> CandidateForSlot;
	CandidateForSlot.Init(INDEX_NONE, Pool.Num());
	TArray<int32, TInlineAllocator<12>> SlotForCandidate;
	SlotForCandidate.Init(INDEX_NONE, AssignedCount);

	// Pass 1: preserve existing slot bindings for top-N candidates.
	for (int32 Rank = 0; Rank < AssignedCount; ++Rank)
	{
		const uint64 Key = RankedScratch[Rank].Request.SourceKey;
		if (Key == 0)
		{
			continue;
		}
		for (int32 Slot = 0; Slot < ActiveBudget; ++Slot)
		{
			if (CandidateForSlot[Slot] == INDEX_NONE && SlotStates[Slot].SourceKey == Key)
			{
				CandidateForSlot[Slot] = Rank;
				SlotForCandidate[Rank] = Slot;
				break;
			}
		}
	}

	// Pass 2: assign remaining newcomers to free/evicted slots (preferring slots without active shadows first).
	for (int32 Rank = 0; Rank < AssignedCount; ++Rank)
	{
		if (SlotForCandidate[Rank] != INDEX_NONE)
		{
			continue;
		}
		int32 ChosenSlot = INDEX_NONE;
		for (int32 Slot = 0; Slot < ActiveBudget; ++Slot)
		{
			if (CandidateForSlot[Slot] == INDEX_NONE)
			{
				if (ChosenSlot == INDEX_NONE || (SlotStates[ChosenSlot].bCastShadow && !SlotStates[Slot].bCastShadow))
				{
					ChosenSlot = Slot;
				}
			}
		}
		if (ChosenSlot != INDEX_NONE)
		{
			CandidateForSlot[ChosenSlot] = Rank;
			SlotForCandidate[Rank] = ChosenSlot;
			SlotStates[ChosenSlot].SourceKey = RankedScratch[Rank].Request.SourceKey;
			SlotStates[ChosenSlot].bCastShadow = false;
			SlotStates[ChosenSlot].ShadowHoldSec = 0.f;
		}
	}

	// Clear evicted slots.
	for (int32 Slot = 0; Slot < Pool.Num(); ++Slot)
	{
		if (CandidateForSlot[Slot] == INDEX_NONE)
		{
			SlotStates[Slot] = FSlotState();
		}
	}

	// Shadow assignment with hysteresis:
	// - Any slot already casting shadows retains shadows while Rank < ShadowHysteresisRank (8) OR hold < 250 ms.
	// - Remaining shadow slots (up to MaxShadowSlots = 6) go to the highest-ranked non-shadowed active candidates.
	TArray<bool, TInlineAllocator<12>> WantShadow;
	WantShadow.Init(false, Pool.Num());
	int32 ShadowCount = 0;

	if (MaxShadowSlots > 0)
	{
		// Step A: retain existing shadow holders within hysteresis window or minimum hold duration.
		for (int32 Slot = 0; Slot < ActiveBudget; ++Slot)
		{
			const int32 Rank = CandidateForSlot[Slot];
			if (Rank == INDEX_NONE || !SlotStates[Slot].bCastShadow)
			{
				continue;
			}
			SlotStates[Slot].ShadowHoldSec += ClampedDelta;
			const bool bWithinHysteresis = (Rank < AbyssCombatSpectacleRules::ShadowHysteresisRank)
				|| (SlotStates[Slot].ShadowHoldSec < AbyssCombatSpectacleRules::ShadowMinHoldSec);
			if (bWithinHysteresis && ShadowCount < MaxShadowSlots)
			{
				WantShadow[Slot] = true;
				++ShadowCount;
			}
		}
		// Step B: fill remaining shadow budget in rank order.
		for (int32 Rank = 0; Rank < AssignedCount && ShadowCount < MaxShadowSlots; ++Rank)
		{
			const int32 Slot = SlotForCandidate[Rank];
			if (Slot != INDEX_NONE && !WantShadow[Slot])
			{
				WantShadow[Slot] = true;
				++ShadowCount;
			}
		}
	}

	const bool bVolumetric = !bMobile && QualityTier >= 3;
	for (int32 Slot = 0; Slot < Pool.Num(); ++Slot)
	{
		UPointLightComponent* Light = Pool[Slot].Get();
		if (Light == nullptr)
		{
			continue;
		}
		const int32 Rank = CandidateForSlot[Slot];
		if (Rank == INDEX_NONE)
		{
			if (Light->IsVisible())
			{
				Light->SetVisibility(false);
				Light->SetCastShadows(false);
				Light->SetCastVolumetricShadow(false);
			}
			continue;
		}

		const FAbyssDynamicLightRequest& Pick = RankedScratch[Rank].Request;
		const bool bCastShadow = WantShadow[Slot];
		FSlotState& State = SlotStates[Slot];
		if (bCastShadow && !State.bCastShadow)
		{
			State.ShadowHoldSec = 0.f;
		}
		State.bCastShadow = bCastShadow;
		State.SourceKey = Pick.SourceKey;

		// Dirty-check every light property so stationary/slow spell lights do not invalidate VSM pages every frame.
		const bool bFirstWrite = !State.bApplied;
		if (bFirstWrite || FVector::DistSquared(State.LastLocation, Pick.Location) > 4.0)   // > 2 cm
		{
			Light->SetWorldLocation(Pick.Location);
			State.LastLocation = Pick.Location;
		}
		if (bFirstWrite
			|| FMath::Abs(State.LastColor.R - Pick.Color.R) > 0.005f
			|| FMath::Abs(State.LastColor.G - Pick.Color.G) > 0.005f
			|| FMath::Abs(State.LastColor.B - Pick.Color.B) > 0.005f)
		{
			Light->SetLightColor(Pick.Color, /*bSRGB*/ true);
			State.LastColor = Pick.Color;
		}
		const float IntensityEps = FMath::Max(0.25f, FMath::Abs(State.LastIntensity) * 0.01f);
		if (bFirstWrite || FMath::Abs(State.LastIntensity - Pick.Intensity) > IntensityEps)
		{
			Light->SetIntensity(Pick.Intensity);
			State.LastIntensity = Pick.Intensity;
		}
		if (bFirstWrite || FMath::Abs(State.LastRadiusCm - Pick.AttenuationRadiusCm) > 5.f)
		{
			Light->SetAttenuationRadius(Pick.AttenuationRadiusCm);
			State.LastRadiusCm = Pick.AttenuationRadiusCm;
		}
		const float WantVolumetric = bVolumetric ? AbyssCombatSpectacleRules::VolumetricScatteringIntensity : 0.f;
		if (bFirstWrite || FMath::Abs(State.LastVolumetricScattering - WantVolumetric) > 0.01f)
		{
			Light->SetVolumetricScatteringIntensity(WantVolumetric);
			State.LastVolumetricScattering = WantVolumetric;
		}
		State.bApplied = true;

		if (Light->CastShadows != static_cast<uint32>(bCastShadow ? 1 : 0))
		{
			Light->SetCastShadows(bCastShadow);
		}
		// Keep volumetric fog scattering glow on point lights, but disable expensive per-light volumetric shadow maps.
		if (Light->bCastVolumetricShadow != 0)
		{
			Light->SetCastVolumetricShadow(false);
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
	for (FSlotState& State : SlotStates)
	{
		State = FSlotState();
	}
	for (UPointLightComponent* Light : Pool)
	{
		if (Light != nullptr)
		{
			Light->SetVisibility(false);
			Light->SetCastShadows(false);
			Light->SetCastVolumetricShadow(false);
			Light->SetIntensity(0.f);
		}
	}
}
