// Stub SDK. Real header: Engine/Plugins/FX/Niagara/Source/Niagara/Public/NiagaraComponent.h (UE 5.x source knowledge).
#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Components/PrimitiveComponent.h"

class UNiagaraSystem;

UENUM()
enum class ENCPoolMethod : uint8
{
	None,
	AutoRelease,
	ManualRelease,
	ManualRelease_OnComplete,
	FreeInPool,
};

class UNiagaraComponent : public UPrimitiveComponent
{
	UE_STUB_CLASS_BODY(UNiagaraComponent, UPrimitiveComponent)
public:
	void SetAsset(UNiagaraSystem* InAsset, bool bResetExistingOverrideParameters = true);
	void Activate(bool bReset = false);
	void Deactivate();
	void DeactivateImmediate();
	void SetVariableLinearColor(FName InVariableName, const FLinearColor& InValue);
	void SetColorParameter(FName InVariableName, FLinearColor InValue);
	void SetVariableFloat(FName InVariableName, float InValue);
	void SetFloatParameter(FName InVariableName, float InValue);
	void SetVariableVec3(FName InVariableName, FVector InValue);
};
