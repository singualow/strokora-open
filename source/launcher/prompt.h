#pragma once

#include "host/prompt.h"
#include <string_view>

namespace Strokora::Launcher {

inline void showLauncherPrompt(const wchar_t* message) {
    Strokora::Platform::Windows::showErrorPrompt(message, L"咕咕插件");
}


}
