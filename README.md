<h1>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/psygames-lab/.github/main/profile/assets/marks/dark/psyunreal.png">
    <img align="absmiddle" src="https://raw.githubusercontent.com/psygames-lab/.github/main/profile/assets/marks/psyunreal.png" width="56" height="56" alt="">
  </picture>
  PsyUnreal
</h1>

[简体中文](README.zh-CN.md) · [Website](https://psygames-lab.github.io/) · [PsyGames Lab](https://github.com/psygames-lab) · [PsySpec contract](https://github.com/psygames-lab/psyspec#protocol)

**Development scaffold.** You can inspect the target PsySpec versions locally. Event capture, session export and [PsyBridge](https://github.com/psygames-lab/psybridge) connections are still planned.

The plugin still needs an Unreal Editor build and a Blueprint smoke test.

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

The first recording milestone is a local three-response session that passes [PsySpec verification](https://github.com/psygames-lab/psyspec#check-a-session).
