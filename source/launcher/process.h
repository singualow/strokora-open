#pragma once

#include <windows.h>
#include <chrono>
#include <filesystem>
#include <functional>

namespace Strokora::Launcher {

struct GameProcessSearch {
    DWORD pid = 0;
    DWORD error = ERROR_SUCCESS;
    std::filesystem::path executable;
};

GameProcessSearch findLiveGame(const wchar_t* name);
GameProcessSearch findOrLaunchGame(const wchar_t* name, const std::function<bool()>& launch,
    std::chrono::milliseconds timeout);

}
