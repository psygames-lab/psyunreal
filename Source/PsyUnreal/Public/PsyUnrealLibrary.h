#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "PsyUnrealLibrary.generated.h"

UCLASS()
class PSYUNREAL_API UPsyUnrealLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintPure, Category = "PsyUnreal", meta = (DisplayName = "Get PsySpec Targets"))
    static void GetPsySpecTargets(FString& EventSchema, FString& BridgeProtocol);
};
