#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "PsySession.generated.h"

class FJsonObject;
class FPsyBridgeClient;

UENUM(BlueprintType)
enum class EPsyBridgeState : uint8 { Off, Connecting, Ready, Closing, Closed, Interrupted };

/** One recording per game instance. Call from the game thread. */
UCLASS()
class PSYUNREAL_API UPsySession : public UGameInstanceSubsystem
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintCallable, Category="PsyUnreal")
    bool StartSession(const FString& Game, const FString& Study, const FString& Participant,
        const FString& Build, const FString& Catalog, const FString& CatalogVersion, bool bOfflineMock);

    /** After StartSession, before BeginBlock. Optional OBS capture requires a standalone Windows game. */
    UFUNCTION(BlueprintCallable, Category="PsyUnreal")
    bool OpenBridgeMock(const FString& Executable, bool bRecordVideo = false);

    UFUNCTION(BlueprintPure, Category="PsyUnreal")
    FString GetBridgeError() const;

    UFUNCTION(BlueprintPure, Category="PsyUnreal")
    EPsyBridgeState GetBridgeState() const;

    /** Wait for Closed before calling EndSession. Interrupted sessions are incomplete. */
    UFUNCTION(BlueprintCallable, Category="PsyUnreal")
    bool CloseBridge();

    UFUNCTION(BlueprintCallable, Category="PsyUnreal")
    bool BeginBlock();

    UFUNCTION(BlueprintCallable, Category="PsyUnreal")
    bool EndBlock();

    UFUNCTION(BlueprintCallable, Category="PsyUnreal")
    bool LogEvent(const FString& Type, const FString& Tag, const FString& PayloadJson,
        int32 MockCode = 0, const FString& MarkerLabel = TEXT(""));

    UFUNCTION(BlueprintCallable, Category="PsyUnreal")
    bool EndSession(const FString& Reason);

    UFUNCTION(BlueprintPure, Category="PsyUnreal")
    bool IsRecording() const { return Stream.IsValid(); }

    UFUNCTION(BlueprintPure, Category="PsyUnreal")
    FString GetSessionDirectory() const { return Directory; }

    virtual void Deinitialize() override;

private:
    TSharedPtr<FPsyBridgeClient> Bridge;
    bool SendMarker(int32 Code, const FString& Tag, int64 Time);
    bool FinalizeBridge();
    TUniquePtr<FArchive> Stream;
    TSharedPtr<FJsonObject> Manifest;
    FString Directory, Id;
    int64 Origin = 0;
    int32 Block = 0, Accepted = 0, Written = 0;
    bool bInBlock = false, bMock = false, bFailed = false;
    bool WriteRow(const FString& Type, const FString& Tag, const TSharedPtr<FJsonObject>& Payload, int64 Time);
    bool SaveManifest(bool bClosed, const FString& Reason);
};
