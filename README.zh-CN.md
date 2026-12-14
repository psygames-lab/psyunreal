<h1>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/psygames-lab/.github/main/profile/assets/marks/dark/psyunreal.png">
    <img align="absmiddle" src="https://raw.githubusercontent.com/psygames-lab/.github/main/profile/assets/marks/psyunreal.png" width="56" height="56" alt="">
  </picture>
  PsyUnreal
</h1>

[English](README.md) · [官网](https://psygames-lab.github.io/) · [PsyGames Lab](https://github.com/psygames-lab/.github/blob/main/profile/README.zh-CN.md) · [契约速查](https://github.com/psygames-lab/psyspec/blob/main/README.zh-CN.md#契约速查)

**当前为开发骨架。** 现阶段只能在本地查看计划对接的 PsySpec 版本。行为事件采集、会话导出及 [PsyBridge](https://github.com/psygames-lab/psybridge) 通信仍在规划中。

尚未在 Unreal Engine 中编译编辑器目标或验证蓝图节点。

## 试用 Unreal Engine 插件

关闭编辑器。在 C++ 测试项目的 `.uproject` 所在目录执行以下命令，下载源码插件。

```sh
git clone https://github.com/psygames-lab/psyunreal.git Plugins/PsyUnreal
```

重新生成项目文件，编译项目的 Editor 目标，再打开项目。在 **Edit → Plugins** 中确认 **PsyUnreal** 已启用，按提示重启编辑器。

### 蓝图

在关卡蓝图中添加 **Get PsySpec Targets**。将 **Event BeginPlay** 接到 **Print String**，把版本节点的 **Event Schema** 输出接到字符串输入。运行关卡，预期显示 `0.2.0`。换用 **Bridge Protocol** 输出后应显示 `0.1`。

### C++

在宿主模块的 `.Build.cs` 中将 `"PsyUnreal"` 加入 `PrivateDependencyModuleNames`，在游戏代码里调用以下函数。

```cpp
#include "PsyUnrealLibrary.h"

void CheckPsyUnreal()
{
    FString Schema, Protocol;
    UPsyUnrealLibrary::GetPsySpecTargets(Schema, Protocol);
    UE_LOG(LogTemp, Display, TEXT("PsySpec %s / Bridge %s"), *Schema, *Protocol);
}
```

输出日志预期显示 `PsySpec 0.2.0 / Bridge 0.1`。C++ 和蓝图共用同一个[函数库](Source/PsyUnreal/Public/PsyUnrealLibrary.h)。

首个采集目标是记录一局包含三次响应的本地会话，并通过 [PsySpec 核对](https://github.com/psygames-lab/psyspec/blob/main/README.zh-CN.md#第一次使用)。
