// Stub SDK. Real header: Engine/Source/Runtime/Engine/Classes/Components/LocalLightComponent.h (UE 5.x source knowledge).
#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Components/LightComponent.h"

UENUM(BlueprintType)
enum class ELightUnits : uint8
{
	Unitless,
	Candelas,
	Lumens,
	EV,
};

class ULocalLightComponent : public ULightComponent
{
	UE_STUB_CLASS_BODY(ULocalLightComponent, ULightComponent)
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Light)
	ELightUnits IntensityUnits;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Light)
	float AttenuationRadius;

	UFUNCTION(BlueprintCallable, Category = "Rendering|Lighting")
	void SetAttenuationRadius(float NewRadius);
	UFUNCTION(BlueprintCallable, Category = "Rendering|Lighting")
	void SetIntensityUnits(ELightUnits NewIntensityUnits);
};
