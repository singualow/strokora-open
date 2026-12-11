#include "launcher/launcher.h"
#include <windows.h>

namespace Strokora::Launcher {
LauncherHomeAction showLauncherHome() {
    const int choice = MessageBoxW(
        nullptr,
        L"启动 Draw & Guess 并加载咕咕插件？\n\n"
        L"请遵循 MIT 许可证。分发本插件或其重要部分时，请保留版权声明和许可声明。",
        L"咕咕插件",
        MB_OKCANCEL | MB_ICONINFORMATION);
    if (choice == 0) return LauncherHomeAction::Failed;
    return choice == IDOK ? LauncherHomeAction::Launch : LauncherHomeAction::Exit;
}
}
