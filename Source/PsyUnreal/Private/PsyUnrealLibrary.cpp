#include "PsyUnrealLibrary.h"

void UPsyUnrealLibrary::GetPsySpecTargets(FString& EventSchema, FString& BridgeProtocol)
{
    EventSchema = TEXT("0.2.0");
    BridgeProtocol = TEXT("0.1");
}
