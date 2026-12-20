# 咕咕插件

咕咕插件是一款面向 Windows x64 平台 Steam 游戏《Draw & Guess》的本地绘画增强工具。启动器内置插件本体与游戏桥接程序集，直接读取本地 Steam 安装的游戏程序集，并依托游戏原生机制完成画作同步与结果提交。本插件已获游戏官方授权并保留相关知识产权，请二次创作者注意使用边界，谨防误解与侵权。

## 功能概览

- **增强**支持原生三层、压感、画笔快捷键、油漆桶、取色、画布缩放、沉浸绘画及对局辅助。
- **多种笔刷工具**默认开启。选中画笔后，再点一次画笔按钮展开或收起笔刷栏。可切换普通画笔、锋笔、铅笔、勾线笔、马克笔、毛笔、平头笔、喷枪和液化。喷枪仅佳作簿可用。再次点击当前笔刷可调整参数或恢复默认值，普通画笔的透色比例仅在当前画板会话内生效。
- **渐变上色和选区渐变**位于笔刷栏的液化下方。点击两个色块可设置起始色和终点色，也可以把色块拖到画布上取色。渐变上色在封闭区域内按住并拖动，选区渐变先圈选，松开后再从选区内拖动。右键取消。像素和重力模式不提供渐变。
- 渐变拖动时实时预览，松开后按 48 级颜色生成原生图形，支持整组撤销。放大后可能看到色带边界。完成后如需重新调整方向或颜色，请撤销后重画。
- **矩形选区和套索选区**位于笔刷栏内。普通绘画模式下可选择当前层或全部可编辑的可见层，框选或圈选后可移动、缩放、旋转、复制和删除图元。选区按整笔或整个图形操作，支持分组撤销。
- **设置**：集中管理快捷键、本地隐私及界面显示选项。
- **关于**：展示当前版本号、运行状态与许可信息。

## 构建与启动

### 环境准备

- Windows x64 版《Draw & Guess》，游戏的 Managed 目录需包含调色器程序集 `AdvancedColorPicker.dll`
- Visual Studio 2022 或更高版本的 C++ 桌面开发工具（包含 Windows SDK、CMake 3.20+ 及 Ninja）
- 支持编译 `netstandard2.1` 的 .NET SDK

### 编译构建

从开始菜单打开 Visual Studio 的 **x64 Native Tools Command Prompt**，切换至仓库根目录，运行以下 `cmd` 命令即可完成 Release 构建：

```cmd
chcp 65001 >nul
set "VSLANG=1033"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build --target GuguLauncher
```

CMake 默认会自动查找 Steam 游戏库。如需手动指定与当前游戏版本匹配的 `Managed` 目录，请在配置命令末尾（`&&` 之前）添加以下参数并替换为实际路径：

```cmd
"-DGUGU_GAME_MANAGED_DIR=D:\SteamLibrary\steamapps\common\Draw & Guess\beta\Draw&Guess_Data\Managed"
```

构建 `GuguLauncher` 时会自动编译并嵌入核心 DLL 与托管桥。构建完成后，可直接运行 `build\bin\Strokora-Launcher.exe` 启动，或先执行下文的[离线验证](#%E7%A6%BB%E7%BA%BF%E9%AA%8C%E8%AF%81)。

### 产物与运行说明

- `build/bin/Strokora-Launcher.exe` 为可独立运行的启动器。
- `build/bin/Strokora.dll` 与 `build/game_bridge/Strokora.GameBridge.dll` 为构建中间产物，已逐层嵌入启动器中。
- 启动器运行时会将内嵌插件释放至当前用户的 `%LOCALAPPDATA%\Strokora-Open` 缓存目录。
- 启动后可在“咕咕插件”确认框中查看 MIT 许可提醒；点击“确定”进入游戏，松开 **右 Shift** 即可呼出菜单。
- 运行新构建前，请先退出已加载插件的游戏进程。

## 离线验证

在仓库根目录的 PowerShell 中执行以下命令，可校验嵌入的 DLL、x64 文件格式及初始化导出（此模式仅释放并检查本地载荷）：

```powershell
$result = Start-Process .\build\bin\Strokora-Launcher.exe -ArgumentList '--verify' -PassThru -Wait
if ($result.ExitCode -ne 0) { throw "启动器验证失败，退出码 $($result.ExitCode)" }
```

### 游戏内验收

建议依次验证以下项目：快速切换画笔粗细与画布缩放、两种渐变的取色与撤销、笔刷栏开关、重启后笔刷与参数恢复、佳作簿喷枪和液化、单层与全层选区变换、复制和删除后的撤销与重做，以及在原生联网对局中的图层提交与同步表现。

> **注意**：游戏更新后，可能需要重新适配内部类型与方法。

## 许可

- 项目自有代码采用 [MIT 许可证](LICENSE)。
- 第三方组件保留各自许可与署名，详见 [Dear ImGui](reliance/imgui/LICENSE.txt)、[Microsoft Detours](reliance/detours/LICENSE.md)、[Clipper2](reliance/clipper2/LICENSE.txt) 与 [Cutear](reliance/cutear/LICENSE.txt)。
- 游戏本体及其程序集归各自权利人所有。
