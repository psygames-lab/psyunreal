<h1>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/psygames-lab/.github/main/profile/assets/marks/dark/psyunreal.png">
    <img align="absmiddle" src="https://raw.githubusercontent.com/psygames-lab/.github/main/profile/assets/marks/psyunreal.png" width="56" height="56" alt="">
  </picture>
  PsyUnreal
</h1>

[English](README.md) · [官网](https://psygames-lab.github.io/) · [PsyGames Lab](https://github.com/psygames-lab/.github/blob/main/profile/README.zh-CN.md) · [契约速查](https://github.com/psygames-lab/psyspec/blob/main/README.zh-CN.md#契约速查)

**0.3.0 · Unreal Engine 记录插件。** 通过 C++ 或蓝图采集 PsySpec 0.2.0 事件，支持纯行为记录、离线模拟标记、Windows 上的 PsyBridge 实时 Mock 和可选的 OBS 录像。当前未启用真实设备打标。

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

## 记录一局

在游戏线程获取 [PsySession 游戏实例子系统](Source/PsyUnreal/Public/PsySession.h)。蓝图依次调用 **Start Session → Begin Block → Log Event → End Block → End Session**，并检查返回值。结束会话时会自动关闭尚未结束的区块。[英文版](README.md#record-a-session)附有三次响应的 C++ 最小示例，正式使用时应在每次响应发生时调用 Log Event。

- 获得知情同意后，给 Start Session 传入参与者代号。请避免使用真实姓名。
- 将事件类型、标签和 JSON 对象字符串传给 Log Event。启用 Offline Mock 时，游戏可额外指定事件表中的标记码（1–255）和标签。传 0 则跳过标记。
- 每局在 `Saved/PsyUnreal/<session_id>/` 写入会话清单和 UTF-8 原始事件 JSONL。时间戳取自本机单调时钟，单位为微秒。记录中途关闭程序会标为未完成。
- 对会话目录运行 [PsySpec 核对](https://github.com/psygames-lab/psyspec/blob/main/README.zh-CN.md#第一次使用)。同级合集中的 `unrealgames/games/pacman-unreal/verify.py` 通过 Win64 游戏的 C++ 接口检查三种记录模式。蓝图节点尚未单独连线测试。

## Windows 实时 Mock

录像默认关闭。征得同意后，传入 `OpenBridgeMock(Executable, true)` 开启录像。请用独立的 Windows 游戏窗口，确保标题唯一，并使用支持 PsyUnreal 的新版 PsyBridge 命令行程序。SDK 从游戏视口获取窗口句柄，拒绝录制编辑器内嵌视口。OBS 须空闲，开启 WebSocket，关闭工作室模式，将全局桌面音频和麦克风静音。临时场景采集游戏窗口及其应用音频。

录像模式下等到 Ready 再开始试次，等到 Closed 再退出。视频位于会话目录，文件名见 `bridge.json`。中断时在 End Session 前读取 Get Bridge Error。游戏可在 Ready 和 Close Bridge 时显示同步提示，SDK 为结束提示预留 650 毫秒。软件时钟不能直接代表屏幕实际出帧时间。

1. 调用 Start Session，关闭 Offline Mock。紧接着调用 Open Bridge Mock，传入可信的 PsyBridge 命令行程序绝对路径，保留旁边的 `_internal` 目录。游戏自动启动私有子进程，通过管道获取本机临时端口和配对码。
2. 逐帧查询 Get Bridge State，等到 Ready 再调用 Begin Block。需要打标时继续向 Log Event 传入事件表中的代码和标签。SDK 自动发送首尾同步标记 241 和 242。
3. 调用 Close Bridge，自动结束当前区块。保持游戏运行，等到所有回执和末次对时完成，状态变为 Closed 后调用 End Session。出现失败或 Interrupted 时，以 `interrupted` 结束会话。重试时开新会话，不重发旧标记。

同一会话目录下，SDK 保存 `clock_pairs.jsonl` 与 `marker_requests.jsonl`，Bridge 保存 `markers.jsonl` 与 `bridge.json`。用 PsySpec 和游戏事件表交叉核对两端记录。模拟回执只能证明软件链路通畅。
