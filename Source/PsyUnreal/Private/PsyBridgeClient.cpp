#include "PsySession.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GenericPlatform/GenericWindow.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "IWebSocket.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "WebSocketsModule.h"
#include "Widgets/SWindow.h"

namespace
{
using FBody = TSharedPtr<FJsonObject>;
using ELink = EPsyBridgeState;

int64 ClockUsec() { return static_cast<int64>(FPlatformTime::Seconds()*1000000.0); }

FString JsonText(const FBody& Body)
{
    FString Text;
    auto Writer=TJsonWriterFactory<TCHAR,TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
    FJsonSerializer::Serialize(Body.ToSharedRef(),Writer);
    return Text;
}

bool AppendLine(const FString& File,const FString& Text)
{
    return FFileHelper::SaveStringToFile(Text+TEXT("\n"),*File,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
        &IFileManager::Get(),FILEWRITE_Append);
}
}

// One private service per recording. The child's stdin is its lifetime handle.
class FPsyBridgeClient : public TSharedFromThis<FPsyBridgeClient>
{
public:
    ELink State=ELink::Connecting;
    FString Folder, Id, Token, Handshake;
    FBody Catalog;
    TWeakObjectPtr<UPsySession> Owner;
    FProcHandle Process;
    void *Read=nullptr, *Write=nullptr;
    TSharedPtr<IWebSocket> Socket;
    int32 Sent=0, Failed=0, Rejected=0, Sequence=0, Pairs=0;
    TMap<FString,bool> Pending;
    TMap<FString,int64> Pings;
    double Deadline=0, NextPing=0;
    double CloseAfter=0;
    UPTRINT WindowHandle=0;
    FString Error;
    bool bCloseSent=false;

    ~FPsyBridgeClient()
    {
        if (Socket) Socket->Close();
        FPlatformProcess::ClosePipe(Read,Write);
        if (Process.IsValid()) FPlatformProcess::CloseProc(Process);
    }

    bool Launch(const FString& Exe)
    {
        void *ChildOut=nullptr, *ChildIn=nullptr;
        if (FPaths::FileExists(Exe) && FPlatformProcess::CreatePipe(Read,ChildOut) &&
            FPlatformProcess::CreatePipe(ChildIn,Write,true))
        {
            FString Args=TEXT("--managed --driver mock --origin http://127.0.0.1 --output \"")+FPaths::GetPath(Folder)+TEXT("\"");
            if (WindowHandle) Args+=TEXT(" --obs");
            Process=FPlatformProcess::CreateProc(*Exe,*Args,false,true,true,nullptr,0,nullptr,ChildOut,ChildIn);
        }
        FPlatformProcess::ClosePipe(ChildIn,ChildOut);
        if (!Process.IsValid()) { Interrupt(TEXT("launch")); return false; }
        Deadline=FPlatformTime::Seconds()+(WindowHandle ? 35 : 15);
        FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(AsShared(),&FPsyBridgeClient::Tick));
        return true;
    }

    void Interrupt(const FString& Reason)
    {
        if (State==ELink::Closed || State==ELink::Interrupted) return;
        State=ELink::Interrupted;
        Error=Reason;
        UE_LOG(LogTemp,Warning,TEXT("PsyBridge interrupted (%s)"),*Reason);
    }

    bool Tick(float)
    {
        if (State==ELink::Closed || State==ELink::Interrupted) return false;
        const double Now=FPlatformTime::Seconds();
        if (Now>Deadline || !FPlatformProcess::IsProcRunning(Process))
        {
            Interrupt(TEXT("timeout or service exit"));
            return false;
        }
        if (!Socket)
        {
            Handshake+=FPlatformProcess::ReadPipe(Read);
            if (!Handshake.Contains(TEXT("\n"))) return true;
            FBody Info;
            int32 Port=0;
            if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Handshake),Info) ||
                !Info->TryGetNumberField(TEXT("port"),Port) || Port<1 || Port>65535 ||
                !Info->TryGetStringField(TEXT("token"),Token) || Token.IsEmpty())
            {
                Interrupt(TEXT("invalid launcher reply"));
                return false;
            }
            Handshake.Reset();
            Socket=FWebSocketsModule::Get().CreateWebSocket(FString::Printf(TEXT("ws://127.0.0.1:%d/v1"),Port));
            Socket->OnConnected().AddSP(AsShared(),&FPsyBridgeClient::Hello);
            Socket->OnMessage().AddSP(AsShared(),&FPsyBridgeClient::Receive);
            Socket->OnConnectionError().AddSP(AsShared(),&FPsyBridgeClient::Interrupt);
            Socket->OnClosed().AddSP(AsShared(),&FPsyBridgeClient::Disconnected);
            Socket->Connect();
        }
        if (State==ELink::Ready && Now>=NextPing) Ping();
        // Let OBS capture the end cue while the game keeps rendering.
        if (State==ELink::Closing && !bCloseSent && Now>=CloseAfter && Pending.IsEmpty() && Pings.IsEmpty() && Pairs>=2)
        {
            bCloseSent=true;
            auto End=MakeShared<FJsonObject>();
            End->SetObjectField(TEXT("counts"),Counts());
            Send(TEXT("session.close"),End);
        }
        return true;
    }

    void Disconnected(int32,const FString&,bool) { Interrupt(TEXT("disconnected")); }

    FString Send(const FString& Kind,const FBody& Body)
    {
        const FString Rid=FString::Printf(TEXT("r%d"),++Sequence);
        auto Packet=MakeShared<FJsonObject>();
        Packet->SetStringField(TEXT("v"),TEXT("0.1"));
        Packet->SetStringField(TEXT("type"),Kind);
        Packet->SetStringField(TEXT("request_id"),Rid);
        Packet->SetStringField(TEXT("session_id"),Id);
        Packet->SetObjectField(TEXT("body"),Body);
        FString Text=JsonText(Packet);
        if (Kind==TEXT("marker.request") && !Audit(Text)) return {};
        Socket->Send(Text);
        return Rid;
    }

    bool Audit(const FString& Text)
    {
        if (AppendLine(Folder/TEXT("marker_requests.jsonl"),Text)) return true;
        Interrupt(TEXT("audit write"));
        return false;
    }

    void Hello()
    {
        auto Body=MakeShared<FJsonObject>();
        Body->SetStringField(TEXT("token"),Token);
        Token.Reset();
        Body->SetStringField(TEXT("sdk"),TEXT("psyunreal"));
        Body->SetStringField(TEXT("sdk_version"),TEXT("0.3.0"));
        if (WindowHandle) Body->SetNumberField(TEXT("window"),static_cast<double>(WindowHandle));
        Body->SetStringField(TEXT("clock_id"),TEXT("ue.platform_time"));
        Send(TEXT("hello"),Body);
    }

    void Ping()
    {
        auto Body=MakeShared<FJsonObject>();
        const int64 T=ClockUsec();
        Body->SetNumberField(TEXT("t0_usec"),T);
        Pings.Add(Send(TEXT("clock.ping"),Body),T);
        NextPing=FPlatformTime::Seconds()+5;
    }

    FBody Counts() const
    {
        auto Body=MakeShared<FJsonObject>();
        Body->SetNumberField(TEXT("sent"),Sent);
        Body->SetNumberField(TEXT("rejected"),Rejected);
        Body->SetNumberField(TEXT("failed"),Failed);
        Body->SetNumberField(TEXT("unknown"),Pending.Num());
        Body->SetNumberField(TEXT("suppressed"),0);
        return Body;
    }

    void Receive(const FString& Text)
    {
        const int64 Arrival=ClockUsec();
        if (State==ELink::Interrupted || State==ELink::Closed) return;
        FBody Packet;
        const FBody* Content=nullptr;
        if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Packet) ||
            Packet->GetStringField(TEXT("session_id"))!=Id || Packet->GetStringField(TEXT("v"))!=TEXT("0.1") ||
            !Packet->TryGetObjectField(TEXT("body"),Content))
        {
            Interrupt(TEXT("invalid packet"));
            return;
        }
        const auto& Body=*Content;
        FString Kind=Packet->GetStringField(TEXT("type")), Rid=Packet->GetStringField(TEXT("request_id"));
        if (Kind==TEXT("error")) Interrupt(Body->GetStringField(TEXT("reason")));
        else if (Kind==TEXT("hello.ok") && State==ELink::Connecting && Body->GetStringField(TEXT("driver"))==TEXT("mock"))
        {
            auto Options=MakeShared<FJsonObject>();
            Options->SetStringField(TEXT("driver"),TEXT("mock"));
            Options->SetBoolField(TEXT("record"),WindowHandle!=0);
            Options->SetObjectField(TEXT("catalog"),Catalog);
            Send(TEXT("session.open"),Options);
        }
        else if (Kind==TEXT("session.ready") && State==ELink::Connecting)
        {
            const FBody* Obs=nullptr;
            if (WindowHandle && (!Body->TryGetObjectField(TEXT("obs"),Obs) ||
                (*Obs)->GetStringField(TEXT("status"))!=TEXT("recording")))
            {
                Interrupt(TEXT("obs_not_recording"));
                return;
            }
            Ping();
        }
        else if (Kind==TEXT("clock.pong"))
        {
            int64 T0=0;
            if (!Pings.RemoveAndCopyValue(Rid,T0) || T0!=Body->GetNumberField(TEXT("t0_usec")))
            {
                Interrupt(TEXT("clock mismatch"));
                return;
            }
            Body->SetNumberField(TEXT("t3_usec"),Arrival);
            Body->SetStringField(TEXT("session_id"),Id);
            Body->SetStringField(TEXT("source_clock"),TEXT("ue.platform_time"));
            if (!AppendLine(Folder/TEXT("clock_pairs.jsonl"),JsonText(Body))) { Interrupt(TEXT("clock write")); return; }
            ++Pairs;
            if (State!=ELink::Closing) Deadline=FPlatformTime::Seconds()+12;
            if (State==ELink::Connecting)
            {
                State=ELink::Ready;
                if (!Owner.IsValid() || !Owner->LogEvent(TEXT("media"),TEXT("sync_pulse"),TEXT("{\"code\":241,\"label\":\"start\"}"),241,TEXT("start")))
                    Interrupt(TEXT("opening pulse"));
            }
        }
        else if (Kind.StartsWith(TEXT("marker.")) && Pending.Contains(Rid))
        {
            if (!Audit(Text)) return;
            if (Kind==TEXT("marker.accepted") && !Pending[Rid]) Pending[Rid]=true;
            else if (Kind==TEXT("marker.result") && Pending[Rid] && Body->GetStringField(TEXT("status"))==TEXT("simulated"))
                Pending.Remove(Rid);
            else
            {
                Pending.Remove(Rid);
                if (Kind==TEXT("marker.rejected")) ++Rejected;
                else ++Failed;
                Interrupt(TEXT("marker failed"));
            }
        }
        else if (Kind==TEXT("session.closed") && bCloseSent)
        {
            if (Body->GetStringField(TEXT("status"))!=TEXT("closed") ||
                Body->GetObjectField(TEXT("counts"))->GetNumberField(TEXT("simulated"))!=Sent)
            {
                FString Reason;
                Interrupt(Body->TryGetStringField(TEXT("reason"),Reason) ? Reason : TEXT("invalid_receipt"));
                return;
            }
            if (WindowHandle)
            {
                const FBody* Obs=nullptr;
                FString Video;
                if (!Body->TryGetObjectField(TEXT("obs"),Obs) || (*Obs)->GetStringField(TEXT("status"))!=TEXT("archived") ||
                    !(*Obs)->TryGetStringField(TEXT("video"),Video) || FPaths::GetBaseFilename(Video)!=Id+TEXT("_gameplay") ||
                    FPaths::GetCleanFilename(Video)!=Video || IFileManager::Get().FileSize(*(Folder/Video))<=0)
                {
                    Interrupt(TEXT("archive_failed"));
                    return;
                }
            }
            State=ELink::Closed;
        }
        else Interrupt(Kind);
    }
};

bool UPsySession::OpenBridgeMock(const FString& Executable, bool bRecordVideo)
{
    if (!Stream || bMock || Bridge || Accepted!=1) return false;
    Bridge=MakeShared<FPsyBridgeClient>();
    if (bRecordVideo)
    {
#if PLATFORM_WINDOWS
        // Never capture an editor workspace or fall back to the active desktop.
        auto* Viewport=GetGameInstance()->GetGameViewportClient();
        if (Viewport && GetWorld() && GetWorld()->WorldType==EWorldType::Game)
        {
            const auto Window=Viewport->GetWindow();
            if (Window && Window->GetNativeWindow())
                Bridge->WindowHandle=reinterpret_cast<UPTRINT>(Window->GetNativeWindow()->GetOSWindowHandle());
        }
#endif
        if (!Bridge->WindowHandle)
        {
            Bridge->Interrupt(TEXT("window_missing"));
            return false;
        }
    }
    Bridge->Folder=Directory;
    Bridge->Id=Id;
    Bridge->Owner=this;
    const auto& Meta=Manifest->GetObjectField(TEXT("metadata"));
    Bridge->Catalog=Meta->GetObjectField(TEXT("event_catalog"));
    auto Equipment=MakeShared<FJsonObject>();
    Equipment->SetStringField(TEXT("driver"),TEXT("mock"));
    Equipment->SetStringField(TEXT("protocol"),TEXT("0.1"));
    Equipment->SetBoolField(TEXT("pulses"),true);
    Equipment->SetBoolField(TEXT("record"),bRecordVideo);
    Meta->SetObjectField(TEXT("equipment"),Equipment);
    return SaveManifest(false,TEXT("")) && Bridge->Launch(Executable);
}

EPsyBridgeState UPsySession::GetBridgeState() const
{
    return Bridge ? Bridge->State : ELink::Off;
}

FString UPsySession::GetBridgeError() const
{
    return Bridge ? Bridge->Error : FString();
}

bool UPsySession::SendMarker(int32 Code,const FString& Tag,int64 Time)
{
    auto Body=MakeShared<FJsonObject>();
    Body->SetStringField(TEXT("event_id"),FString::Printf(TEXT("e%d"),Accepted));
    Body->SetStringField(TEXT("event_tag"),Tag);
    Body->SetStringField(TEXT("clock_id"),TEXT("ue.platform_time"));
    Body->SetNumberField(TEXT("code"),Code);
    Body->SetNumberField(TEXT("source_usec"),Time);
    Body->SetNumberField(TEXT("requested_usec"),ClockUsec());
    const FString Rid=Bridge->Send(TEXT("marker.request"),Body);
    if (Rid.IsEmpty()) return false;
    ++Bridge->Sent;
    Bridge->Pending.Add(Rid,false);
    return true;
}

bool UPsySession::CloseBridge()
{
    if (GetBridgeState()!=ELink::Ready) return false;
    if (bInBlock && !EndBlock()) return false;
    if (!LogEvent(TEXT("media"),TEXT("sync_pulse"),TEXT("{\"code\":242,\"label\":\"end\"}"),242,TEXT("end"))) return false;
    Bridge->State=ELink::Closing;
    Bridge->CloseAfter=FPlatformTime::Seconds()+(Bridge->WindowHandle ? .65 : 0);
    Bridge->Deadline=FPlatformTime::Seconds()+(Bridge->WindowHandle ? 30 : 10);
    Bridge->Ping();
    return true;
}

bool UPsySession::FinalizeBridge()
{
    const bool Clean=Bridge->State==ELink::Closed;
    auto Transport=MakeShared<FJsonObject>();
    Transport->SetStringField(TEXT("driver"),TEXT("mock"));
    Transport->SetStringField(TEXT("status"),Clean ? TEXT("closed") : TEXT("interrupted"));
    if (!Clean && !Bridge->Error.IsEmpty()) Transport->SetStringField(TEXT("reason"),Bridge->Error);
    Transport->SetObjectField(TEXT("counts"),Bridge->Counts());
    TArray<TSharedPtr<FJsonValue>> Pending;
    for (const auto& Pair : Bridge->Pending) Pending.Add(MakeShared<FJsonValueString>(Pair.Key));
    Transport->SetArrayField(TEXT("pending"),Pending);
    Manifest->SetObjectField(TEXT("transport"),Transport);
    Bridge.Reset();
    return Clean;
}
