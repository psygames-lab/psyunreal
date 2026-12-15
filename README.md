<h1>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/psygames-lab/.github/main/profile/assets/marks/dark/psyunreal.png">
    <img align="absmiddle" src="https://raw.githubusercontent.com/psygames-lab/.github/main/profile/assets/marks/psyunreal.png" width="56" height="56" alt="">
  </picture>
  PsyUnreal
</h1>

[简体中文](README.zh-CN.md) · [Website](https://psygames-lab.github.io/) · [PsyGames Lab](https://github.com/psygames-lab) · [PsySpec contract](https://github.com/psygames-lab/psyspec#protocol)

**0.3.0 · Recording for Unreal Engine.** Capture PsySpec 0.2.0 events in C++ or Blueprints. Choose local recording, offline markers or managed PsyBridge Mock on Windows with optional OBS video. Physical marker output is disabled.

## Try the Unreal Engine plugin

Close the editor. From a test C++ project's directory, next to its `.uproject`, clone the source plugin.

```sh
git clone https://github.com/psygames-lab/psyunreal.git Plugins/PsyUnreal
```

Regenerate project files, build the project's Editor target and open the project. In **Edit → Plugins**, enable **PsyUnreal** if needed and restart the editor when prompted.

### Blueprint

In the Level Blueprint, add **Get PsySpec Targets**. Connect **Event BeginPlay** to **Print String** and use the node's **Event Schema** output as the string. Play the level and expect `0.2.0`. Repeat with **Bridge Protocol** to see `0.1`.

### C++

Add `"PsyUnreal"` to the host module's `PrivateDependencyModuleNames` in its `.Build.cs`. Call the following helper from your game code.

```cpp
#include "PsyUnrealLibrary.h"

void CheckPsyUnreal()
{
    FString Schema, Protocol;
    UPsyUnrealLibrary::GetPsySpecTargets(Schema, Protocol);
    UE_LOG(LogTemp, Display, TEXT("PsySpec %s / Bridge %s"), *Schema, *Protocol);
}
```

The Output Log should show `PsySpec 0.2.0 / Bridge 0.1`. The [Blueprint library](Source/PsyUnreal/Public/PsyUnrealLibrary.h) exposes the same function to both callers.

## Record a session

Use the [PsySession game instance subsystem](Source/PsyUnreal/Public/PsySession.h) on the game thread. In Blueprints, get the subsystem and call **Start Session → Begin Block → Log Event → End Block → End Session**. Check each return value. End Session closes an open block automatically.

In a C++ actor, include `PsySession.h` and `Engine/GameInstance.h`. Use a pseudonymous participant code after consent.

```cpp
auto* Session = GetGameInstance()->GetSubsystem<UPsySession>();
if (!Session->StartSession(TEXT("example"), TEXT("pilot"), TEXT("QA1"),
    TEXT("1.0.0"), TEXT("pilot.responses"), TEXT("1.0.0"), false)) return;
bool Ok = Session->BeginBlock();
for (int32 Index = 1; Ok && Index <= 3; ++Index)
{
    Ok = Session->LogEvent(TEXT("input"), TEXT("response"),
        FString::Printf(TEXT("{\"index\":%d}"), Index));
}
if (!Session->EndSession(Ok ? TEXT("finished") : TEXT("interrupted")))
{
    UE_LOG(LogTemp, Warning, TEXT("Incomplete session in %s"), *Session->GetSessionDirectory());
}
```

The loop is a smoke test. For experiments call Log Event at each response. Pass a JSON object string. To add linked mock markers, enable Offline Mock and supply a code (1–255) and label from your game's catalog. Zero omits the marker. Game code chooses the codes.

Each session creates a manifest and UTF-8 raw event JSONL under `Saved/PsyUnreal/<session_id>/`. Times are monotonic microseconds on this machine. Shutdown during capture marks the session incomplete. Run [PsySpec verification](https://github.com/psygames-lab/psyspec#check-a-session) on the session folder. The script `unrealgames/games/pacman-unreal/verify.py` in the sibling collection exercises all three modes through the Win64 C++ game. Blueprint graphs have not been tested separately.

## Live Mock on Windows

For optional video, pass `true` as the second argument of `OpenBridgeMock(Executable, true)` after consent. Use a standalone Windows game with a unique window title. The plugin passes the viewport window handle to the updated PsyBridge CLI. It refuses embedded editor capture. Leave OBS idle with WebSocket enabled, studio mode off and global desktop and microphone inputs muted. The temporary scene captures the game window and its application audio.

The default is no video. With video enabled, wait for Ready before starting the trial and for Closed before quitting. Verify the archive named by `bridge.json` in the session directory. If interrupted, read Get Bridge Error before End Session. The host can show sync cues on Ready and Close Bridge. The SDK allows 650 ms for rendering the closing cue. Software timestamps are not physical frame times.

1. Call Start Session with Offline Mock disabled. Immediately call Open Bridge Mock with the absolute path to the trusted PsyBridge CLI executable. Keep its `_internal` folder beside it. A private child process supplies a loopback port and a temporary token over a pipe.
2. Poll Get Bridge State each frame. Wait for Ready before Begin Block. Continue using Log Event with the catalog code and label for marked events. The SDK sends sync pulses 241 and 242 itself.
3. Call Close Bridge. It ends the current block and waits asynchronously for pending replies, a final clock sample and session closure. Keep the game ticking until Closed, then call End Session. On any failure or Interrupted state, call End Session with `interrupted` and start a new session for a retry. Never resend missing markers.

The SDK writes `clock_pairs.jsonl` and `marker_requests.jsonl` alongside the Bridge's `markers.jsonl` and `bridge.json`. Check the session folder with PsySpec and the game's rules. Simulated results document software delivery only.
