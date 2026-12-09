// Stub SDK. Real header: Engine/Source/Runtime/Engine/Classes/Components/PointLightComponent.h (UE 5.x source knowledge).
#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Components/LocalLightComponent.h"

class UPointLightComponent : public ULocalLightComponent
{
	UE_STUB_CLASS_BODY(UPointLightComponent, ULocalLightComponent)
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Light)
	uint32 bUseInverseSquaredFalloff : 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Light)
	float SourceRadius;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Light)
	float SoftSourceRadius;

	UFUNCTION(BlueprintCallable, Category = "Rendering|Lighting")
	void SetSourceRadius(float bNewValue);
	UFUNCTION(BlueprintCallable, Category = "Rendering|Lighting")
	void SetSoftSourceRadius(float bNewValue);
};
