// Stub SDK. Real header: Engine/Plugins/FX/Niagara/Source/Niagara/Public/NiagaraFunctionLibrary.h (UE 5.x source knowledge).
#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Engine/EngineTypes.h"
#include "NiagaraComponent.h"

class UNiagaraSystem;
class USceneComponent;

class UNiagaraFunctionLibrary : public UBlueprintFunctionLibrary
{
	UE_STUB_CLASS_BODY(UNiagaraFunctionLibrary, UBlueprintFunctionLibrary)
public:
	static UNiagaraComponent* SpawnSystemAtLocation(const UObject* WorldContextObject, UNiagaraSystem* SystemTemplate,
		FVector Location, FRotator Rotation = FRotator::ZeroRotator, FVector Scale = FVector(1.f),
		bool bAutoDestroy = true, bool bAutoActivate = true, ENCPoolMethod PoolingMethod = ENCPoolMethod::None,
		bool bPreCullCheck = true);

	static UNiagaraComponent* SpawnSystemAttached(UNiagaraSystem* SystemTemplate, USceneComponent* AttachToComponent,
		FName AttachPointName, FVector Location, FRotator Rotation, EAttachLocation::Type LocationType,
		bool bAutoDestroy, bool bAutoActivate = true, ENCPoolMethod PoolingMethod = ENCPoolMethod::None,
		bool bPreCullCheck = true);

	static UNiagaraComponent* SpawnSystemAttached(UNiagaraSystem* SystemTemplate, USceneComponent* AttachToComponent,
		FName AttachPointName, FVector Location, FRotator Rotation, FVector Scale,
		EAttachLocation::Type LocationType, bool bAutoDestroy, ENCPoolMethod PoolingMethod,
		bool bAutoActivate = true, bool bPreCullCheck = true);
};
