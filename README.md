# 咕咕插件

咕咕插件为 Windows x64 上的 Steam 游戏 Draw & Guess 提供本地绘画增强。启动器内嵌插件和游戏桥接程序集。游戏程序集由本机 Steam 安装提供，插件使用游戏原生机制同步画作和提交结果。

## 功能

- **增强**提供原生三层、适用模式下最多 16 层的虚拟画板、压感、画笔快捷键、油漆桶、取色、画布缩放、沉浸绘画和对局辅助。
- **设置**管理快捷键、本地隐私和界面选项。**关于**显示当前版本、运行状态和许可。

## 构建与启动

安装 Windows x64 版 Draw & Guess、Visual Studio 2022 或更新版的 C++ 桌面构建工具（含 Windows SDK、CMake 3.20 或以上及 Ninja），以及能编译 `netstandard2.1` 的 .NET SDK。

从开始菜单打开 Visual Studio 的 **x64 Native Tools Command Prompt**，切换到仓库根目录。以下命令使用该终端的 `cmd` 语法，可直接完成 Release 构建：

```bat
chcp 65001 >nul
set "VSLANG=1033"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build --target GuguLauncher
```

CMake 会自动查找 Steam 游戏库。如果需要手动指定与当前游戏版本匹配的 Managed 目录，在配置命令末尾（`&&` 前）添加 `"-DGUGU_GAME_MANAGED_DIR=D:\SteamLibrary\steamapps\common\Draw & Guess\beta\Draw&Guess_Data\Managed"`，并换成实际路径。`GuguLauncher` 会一并构建并嵌入核心 DLL 和托管桥。构建成功后，运行 `build\bin\Strokora-Launcher.exe` 启动，或先运行下文的[离线验证](#离线验证)。

`build/bin/Strokora-Launcher.exe` 是可独立运行的启动器。`build/bin/Strokora.dll` 和 `build/game_bridge/Strokora.GameBridge.dll` 是构建中间产物，已逐层嵌入启动器。启动器会将内嵌插件释放到当前用户的 `%LOCALAPPDATA%\Strokora-Open` 缓存目录。在“咕咕插件”确认框中可查看 MIT 许可提醒。点击“确定”后进入游戏，松开 **右 Shift** 打开菜单。已加载插件的游戏进程请在使用新构建前退出。

## 离线验证

在仓库根目录的 PowerShell 中运行下列命令，可检查嵌入的 DLL、x64 文件格式及初始化导出。此模式仅释放并检查本地载荷。

```powershell
$result = Start-Process .\build\bin\Strokora-Launcher.exe -ArgumentList '--verify' -PassThru -Wait
if ($result.ExitCode -ne 0) { throw "启动器验证失败，退出码 $($result.ExitCode)" }
```

游戏内验收包括开关菜单、重启后恢复设置、绘画及撤销，以及在原生联网对局中观察图层提交与同步。游戏更新后可能需要适配内部类型和方法。

## 许可

项目自有代码采用 [MIT 许可证](LICENSE)。第三方组件保留各自许可和署名，见 [Dear ImGui](reliance/imgui/LICENSE.txt)、[Microsoft Detours](reliance/detours/LICENSE.md)、[Clipper2](reliance/clipper2/LICENSE.txt) 和 [Cutear](reliance/cutear/LICENSE.txt)。游戏及其程序集由各自权利人所有。
