// FAbyssDynamicLightPool: pooled movable shadow-casting UPointLightComponents with stable source->slot affinity and
// shadow hysteresis (keeps shadows until rank > 8 and hold >= 250 ms so VSM / render state never flickers).
// GC safety: the UPointLightComponent pointers live in a UPROPERTY(Transient) TArray owned by UAbyssVfxSystem; this
// helper operates on that array and attaches components to UAbyssVfxSystem's RenderActor.
#pragma once

#include "CoreMinimal.h"

#include "Vfx/AbyssCombatSpectacleRules.h"

class AActor;
class UPointLightComponent;

struct FAbyssDynamicLightRequest
{
	/** Stable identifier for source->slot affinity across frames (0 = unkeyed fallback). */
	uint64 SourceKey = 0;
	FVector Location = FVector::ZeroVector;
	FLinearColor Color = FLinearColor::White;
	float Intensity = 35.f;
	float AttenuationRadiusCm = 480.f;
	bool bBurst = false;
	bool bPreferShadows = false;
};

class FAbyssDynamicLightPool
{
public:
	/** Ensures up to PoolLightCount movable UPointLightComponents exist on Owner (stored in GC-tracked OutPool). */
	void EnsurePool(AActor& Owner, TArray<TObjectPtr<UPointLightComponent>>& InOutPool);

	/** Spawns a transient spell/parry/awakening/hit flash light with smooth attack/hold/decay envelope. */
	void SpawnBurstLight(const FVector& WorldPos, const FLinearColor& Color, float Intensity, float RadiusCm,
		float AttackSec, float HoldSec, float DecaySec, bool bPreferShadows);

	/** Updates transient envelopes, ranks candidates stably with slot affinity & shadow hysteresis, writes components. */
	void Update(float DeltaSec, const FVector& CameraFocus, TConstArrayView<FAbyssDynamicLightRequest> FrameLights,
		TArray<TObjectPtr<UPointLightComponent>>& Pool, int32 QualityTier, bool bMobile);

	/** Clears transient bursts, resets slot affinity, and hides every pooled point light immediately. */
	void Clear(TArray<TObjectPtr<UPointLightComponent>>& Pool);

private:
	struct FBurstLight
	{
		uint64 BurstId = 0;
		FVector Location = FVector::ZeroVector;
		FLinearColor Color = FLinearColor::White;
		float PeakIntensity = 40.f;
		float RadiusCm = 520.f;
		float AgeSec = 0.f;
		AbyssCombatSpectacleRules::FLightEnvelope Envelope;
		bool bPreferShadows = true;
	};

	struct FRankedCandidate
	{
		FAbyssDynamicLightRequest Request;
		float Score = 0.f;
	};

	struct FSlotState
	{
		uint64 SourceKey = 0;
		bool bCastShadow = false;
		float ShadowHoldSec = 0.f;
		bool bApplied = false;
		FVector LastLocation = FVector::ZeroVector;
		FLinearColor LastColor = FLinearColor::Black;
		float LastIntensity = -1.f;
		float LastRadiusCm = -1.f;
		float LastVolumetricScattering = -1.f;
	};

	uint64 NextBurstId = 1;
	TArray<FBurstLight> BurstLights;
	TArray<FRankedCandidate> RankedScratch;
	TArray<FSlotState> SlotStates;
};
