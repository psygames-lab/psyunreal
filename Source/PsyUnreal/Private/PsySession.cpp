#include "PsySession.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
    int64 Micros()
    {
        return static_cast<int64>(FPlatformTime::Seconds() * 1000000.0);
    }

    FString Encode(const TSharedPtr<FJsonObject>& Object)
    {
        FString Text;
        auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
        FJsonSerializer::Serialize(Object.ToSharedRef(), Writer);
        return Text;
    }
}

bool UPsySession::StartSession(const FString& Game, const FString& Study, const FString& Participant,
    const FString& Build, const FString& Catalog, const FString& CatalogVersion, bool bOfflineMock)
{
    if (IsRecording() || Game.IsEmpty() || Study.IsEmpty() || Participant.TrimStartAndEnd().IsEmpty() ||
        Build.IsEmpty() || Catalog.IsEmpty() || CatalogVersion.IsEmpty()) return false;

    const FDateTime Now = FDateTime::UtcNow();
    Id = TEXT("ue_") + Now.ToString(TEXT("%Y%m%d-%H%M%S_")) + FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(12);
    Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("PsyUnreal") / Id);
    if (!IFileManager::Get().MakeDirectory(*Directory, true)) return false;
    Stream.Reset(IFileManager::Get().CreateFileWriter(*(Directory / (Id + TEXT("_raw_events.jsonl"))), FILEWRITE_NoReplaceExisting));
    if (!Stream) return false;

    Accepted = Written = Block = 0;
    bFailed = bInBlock = false;
    bMock = bOfflineMock;
    Origin = Micros();
    Manifest = MakeShared<FJsonObject>();
    Manifest->SetStringField(TEXT("session_id"), Id);
    Manifest->SetStringField(TEXT("game_name"), Game);
    Manifest->SetStringField(TEXT("study_id"), Study);
    Manifest->SetStringField(TEXT("participant_label"), Participant);
    Manifest->SetStringField(TEXT("build_version"), Build);
    Manifest->SetStringField(TEXT("platform"), FPlatformProperties::PlatformName());
    Manifest->SetNumberField(TEXT("time_origin_usec"), Origin);
    Manifest->SetStringField(TEXT("wall_time_iso"), Now.ToIso8601());
    Manifest->SetStringField(TEXT("schema_version"), TEXT("0.2.0"));
    auto Meta = MakeShared<FJsonObject>();
    Meta->SetStringField(TEXT("sdk"), TEXT("psyunreal"));
    Meta->SetStringField(TEXT("sdk_version"), TEXT("0.3.0"));
    Meta->SetStringField(TEXT("clock_id"), TEXT("ue.platform_time"));
    Meta->SetBoolField(TEXT("offline_mock"), bMock);
    auto Rules = MakeShared<FJsonObject>();
    Rules->SetStringField(TEXT("id"), Catalog);
    Rules->SetStringField(TEXT("version"), CatalogVersion);
    Meta->SetObjectField(TEXT("event_catalog"), Rules);
    Manifest->SetObjectField(TEXT("metadata"), Meta);
    if (!SaveManifest(false, TEXT("")) || !WriteRow(TEXT("session"), TEXT("session_start"), MakeShared<FJsonObject>(), Origin))
    {
        Stream.Reset();
        return false;
    }
    return true;
}

bool UPsySession::WriteRow(const FString& Type, const FString& Tag, const TSharedPtr<FJsonObject>& Payload, int64 Time)
{
    if (!Stream || bFailed) return false;
    auto Row = MakeShared<FJsonObject>();
    Row->SetStringField(TEXT("event_type"), Type);
    Row->SetStringField(TEXT("event_tag"), Tag);
    Row->SetStringField(TEXT("event_id"), FString::Printf(TEXT("e%d"), ++Accepted));
    Row->SetNumberField(TEXT("timestamp_usec"), Time);
    Row->SetNumberField(TEXT("session_elapsed_usec"), Time - Origin);
    if (bInBlock) Row->SetNumberField(TEXT("block_index"), Block);
    Row->SetObjectField(TEXT("payload"), Payload);
    const FString Line = Encode(Row) + TEXT("\n");
    FTCHARToUTF8 Bytes(*Line);
    Stream->Serialize(const_cast<ANSICHAR*>(Bytes.Get()), Bytes.Length());
    bFailed = Stream->IsError();
    if (!bFailed) ++Written;
    return !bFailed;
}

bool UPsySession::BeginBlock()
{
    if (!Stream || bFailed || bInBlock || (Bridge && GetBridgeState()!=EPsyBridgeState::Ready)) return false;
    bInBlock = true;
    ++Block;
    return WriteRow(TEXT("block"), TEXT("block_start"), MakeShared<FJsonObject>(), Micros());
}

bool UPsySession::EndBlock()
{
    if (!bInBlock) return false;
    const bool bOK = WriteRow(TEXT("block"), TEXT("block_end"), MakeShared<FJsonObject>(), Micros());
    bInBlock = false;
    return bOK;
}

bool UPsySession::LogEvent(const FString& Type, const FString& Tag, const FString& PayloadJson,
    int32 MockCode, const FString& MarkerLabel)
{
    if (!Stream || bFailed || (Bridge && GetBridgeState()!=EPsyBridgeState::Ready) ||
        Type.IsEmpty() || Tag.IsEmpty() || Type == TEXT("session") ||
        Type == TEXT("block") || Type == TEXT("marker") || Type == TEXT("episode") || Type == TEXT("probe") ||
        MockCode < 0 || MockCode > 255 || (MockCode && MarkerLabel.IsEmpty())) return false;
    const int64 Time = Micros();
    TSharedPtr<FJsonObject> Payload;
    if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(PayloadJson), Payload) || !Payload) return false;
    if (!WriteRow(Type, Tag, Payload, Time)) return false;
    if (Bridge && MockCode) return SendMarker(MockCode, Tag, Time);
    if (!bMock || !MockCode) return true;
    auto Marker = MakeShared<FJsonObject>();
    Marker->SetStringField(TEXT("driver"), TEXT("mock"));
    Marker->SetStringField(TEXT("label"), MarkerLabel);
    Marker->SetNumberField(TEXT("code"), MockCode);
    Marker->SetStringField(TEXT("linked_event_id"), FString::Printf(TEXT("e%d"), Accepted));
    auto Wrapper = MakeShared<FJsonObject>();
    Wrapper->SetObjectField(TEXT("marker"), Marker);
    return WriteRow(TEXT("marker"), TEXT("marker_sent"), Wrapper, Time);
}

bool UPsySession::SaveManifest(bool bClosed, const FString& Reason)
{
    auto Stats = MakeShared<FJsonObject>();
    Stats->SetStringField(TEXT("status"), bClosed ? TEXT("closed") : TEXT("recording"));
    const bool bComplete = bClosed && !bFailed && Reason != TEXT("shutdown") && Reason != TEXT("interrupted")
        && Reason != TEXT("aborted") && Reason != TEXT("cancelled") && Reason != TEXT("open_failed");
    Stats->SetBoolField(TEXT("complete"), bComplete);
    Stats->SetStringField(TEXT("end_reason"), Reason);
    Stats->SetNumberField(TEXT("accepted_events"), Accepted);
    Stats->SetNumberField(TEXT("written_events"), Written);
    Stats->SetNumberField(TEXT("dropped_events"), Accepted - Written);
    Stats->SetNumberField(TEXT("dropped_samples"), 0);
    Stats->SetNumberField(TEXT("write_error"), bFailed ? 1 : 0);
    Manifest->SetObjectField(TEXT("recording"), Stats);
    const FString File = Directory / (Id + TEXT("_session_manifest.json"));
    return FFileHelper::SaveStringToFile(Encode(Manifest), *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)
        && (!bClosed || bComplete);
}

bool UPsySession::EndSession(const FString& Reason)
{
    if (!Stream) return false;
    const FString Outcome = Bridge && !FinalizeBridge() ? TEXT("interrupted") : Reason;
    if (bInBlock) EndBlock();
    auto Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("reason"), Outcome);
    WriteRow(TEXT("session"), TEXT("session_end"), Data, Micros());
    const bool bClosed = Stream->Close();
    bFailed |= !bClosed || Stream->IsError();
    Stream.Reset();
    return SaveManifest(true, Outcome);
}

void UPsySession::Deinitialize()
{
    if (IsRecording()) EndSession(TEXT("shutdown"));
    Super::Deinitialize();
}
