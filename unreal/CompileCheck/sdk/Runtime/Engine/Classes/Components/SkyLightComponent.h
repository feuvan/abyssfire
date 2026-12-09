// Stub SDK. Real header: Engine/Source/Runtime/Engine/Classes/Components/SkyLightComponent.h (UE 5.x source knowledge).
#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Components/LightComponentBase.h"

UENUM()
enum ESkyLightSourceType : int
{
	SLS_CapturedScene,
	SLS_SpecifiedCubemap,
	SLS_MAX,
};

class USkyLightComponent : public ULightComponentBase
{
	UE_STUB_CLASS_BODY(USkyLightComponent, ULightComponentBase)
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Light)
	TEnumAsByte<enum ESkyLightSourceType> SourceType;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Light)
	float SkyDistanceThreshold;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Light)
	bool bLowerHemisphereIsBlack;

	UFUNCTION(BlueprintCallable, Category = "Rendering|Components|SkyLight")
	void SetIntensity(float NewIntensity);
	UFUNCTION(BlueprintCallable, Category = "Rendering|Components|SkyLight")
	void SetLightColor(FLinearColor NewLightColor);
	UFUNCTION(BlueprintCallable, Category = "Rendering|Components|SkyLight")
	void SetLowerHemisphereColor(const FLinearColor& InLowerHemisphereColor);
	UFUNCTION(BlueprintCallable, Category = "Rendering|Components|SkyLight")
	void SetRealTimeCapture(bool bInRealTimeCapture);
	UFUNCTION(BlueprintCallable, Category = "Rendering|Components|SkyLight")
	void RecaptureSky();
};
