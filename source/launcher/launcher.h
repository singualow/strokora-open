#pragma once

namespace Strokora::Launcher {
enum class LauncherHomeAction {
    Failed,
    Interrupted,
    Exit,
    Launch,
};

LauncherHomeAction showLauncherHome();
}
