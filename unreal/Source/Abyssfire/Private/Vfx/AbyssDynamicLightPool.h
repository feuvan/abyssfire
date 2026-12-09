// FAbyssDynamicLightPool: pooled movable shadow-casting UPointLightComponents for projectiles, skill blasts, parry
// clashes, hero awakenings, camp hearths, Pit lamps, and Legendary/Set loot pillars.
// GC safety: the UPointLightComponent pointers live in a UPROPERTY(Transient) TArray owned by UAbyssVfxSystem; this
// helper operates on that array and attaches components to UAbyssVfxSystem's RenderActor.
#pragma once

#include "CoreMinimal.h"

#include "Vfx/AbyssCombatSpectacleRules.h"

class AActor;
class UPointLightComponent;

struct FAbyssDynamicLightRequest
{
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

	/** Updates transient envelopes, ranks all candidates around CameraFocus, and writes the pooled components. */
	void Update(float DeltaSec, const FVector& CameraFocus, TConstArrayView<FAbyssDynamicLightRequest> FrameLights,
		TArray<TObjectPtr<UPointLightComponent>>& Pool, int32 QualityTier, bool bMobile);

	/** Clears transient bursts and hides every pooled point light immediately (zone teardown / session end). */
	void Clear(TArray<TObjectPtr<UPointLightComponent>>& Pool);

private:
	struct FBurstLight
	{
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

	TArray<FBurstLight> BurstLights;
	TArray<FRankedCandidate> RankedScratch;
};
