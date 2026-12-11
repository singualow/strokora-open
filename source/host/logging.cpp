#include "host/diagnostics.h"

#include <windows.h>
#include <algorithm>
#include <array>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <string_view>
#include <vector>

namespace Strokora::Diagnostics {

namespace Filesystem = std::filesystem;

namespace {

std::mutex logMutex;
Filesystem::path runtimePath;
FILE* logFile = nullptr;
std::size_t logLines = 0;
constexpr std::size_t ConMaximumLogLines = 10000;

bool environmentPath(const wchar_t* name, Filesystem::path& path) {
    const DWORD required = GetEnvironmentVariableW(name, nullptr, 0);
    if (required <= 1 || required > 32768)
        return false;
    std::vector<wchar_t> buffer(required, L'\0');
    const DWORD length = GetEnvironmentVariableW(
        name, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length == 0 || length >= buffer.size())
        return false;
    path.assign(std::wstring_view(buffer.data(), length));
    return !path.empty();
}

void prepareRuntimeDirectory() {
    Filesystem::path base;
    if (!environmentPath(L"LOCALAPPDATA", base)) {
        std::array<wchar_t, 32768> temporary{};
        const DWORD length = GetTempPathW(
            static_cast<DWORD>(temporary.size()), temporary.data());
        if (length != 0 && length < temporary.size())
            base.assign(std::wstring_view(temporary.data(), length));
    }
    if (base.empty()) {
        std::error_code error;
        base = Filesystem::current_path(error);
        if (error)
            base = L".";
    }
    runtimePath = base / L"咕咕插件" / L"runtime";
    std::error_code error;
    Filesystem::create_directories(runtimePath, error);
}

std::size_t countLinesBounded(const Filesystem::path& path) {
    FILE* file = _wfopen(path.c_str(), L"rb");
    if (!file)
        return 0;
    std::array<unsigned char, 8192> buffer{};
    std::size_t count = 0;
    while (count < ConMaximumLogLines) {
        const std::size_t read = fread(
            buffer.data(), 1, buffer.size(), file);
        if (read == 0)
            break;
        count += static_cast<std::size_t>(std::count(
            buffer.begin(), buffer.begin() + read,
            static_cast<unsigned char>('\n')));
    }
    fclose(file);
    return (std::min)(count, ConMaximumLogLines);
}

void openLogLocked() {
    if (runtimePath.empty())
        prepareRuntimeDirectory();
    const Filesystem::path path = runtimePath / L"log.txt";
    logLines = countLinesBounded(path);
    logFile = _wfopen(path.c_str(), L"ab");
}

void rotateLocked() {
    if (logFile) {
        fclose(logFile);
        logFile = nullptr;
    }
    const Filesystem::path path = runtimePath / L"log.txt";
    const Filesystem::path previous = runtimePath / L"log.previous.txt";
    MoveFileExW(
        path.c_str(), previous.c_str(),
        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    logLines = 0;
    logFile = _wfopen(path.c_str(), L"ab");
}

void writeLine(std::string_view text) noexcept {
    try {
        SYSTEMTIME time{};
        GetLocalTime(&time);
        char line[2304]{};
        const int length = std::snprintf(
            line, sizeof(line),
            "[%02u:%02u:%02u.%03u] [咕咕插件] %.*s\n",
            time.wHour, time.wMinute, time.wSecond,
            time.wMilliseconds,
            static_cast<int>((std::min)(
                text.size(), sizeof(line) - 64u)),
            text.data());
        if (length <= 0)
            return;
        std::lock_guard<std::mutex> lock(logMutex);
        if (!logFile)
            openLogLocked();
        if (logLines >= ConMaximumLogLines)
            rotateLocked();
        if (logFile) {
            fwrite(line, 1, static_cast<std::size_t>(length), logFile);
            fflush(logFile);
            logLines += static_cast<std::size_t>(std::count(
                line, line + length, '\n'));
        }
    } catch (...) {
    }
}

const char* productionEventText(ProductionEvent event) noexcept {
    switch (event) {
    case ProductionEvent::RuntimeStarting:
        return "runtime starting";
    case ProductionEvent::HooksInstalled:
        return "hooks installed";
    case ProductionEvent::RuntimeReady:
        return "runtime ready";
    case ProductionEvent::FatalError:
        return "fatal runtime error";
    case ProductionEvent::RuntimeStopped:
        return "runtime stopped";
    }
    return "runtime event";
}

}

void init() {
    std::lock_guard<std::mutex> lock(logMutex);
    prepareRuntimeDirectory();
    openLogLocked();
}

void shutdown() {
    productionEvent(ProductionEvent::RuntimeStopped);
    std::lock_guard<std::mutex> lock(logMutex);
    if (logFile) {
        fclose(logFile);
        logFile = nullptr;
    }
    logLines = 0;
}


void productionEvent(ProductionEvent event) noexcept {
    writeLine(productionEventText(event));
}

void hookFailure(const Game::HookFailure& failure) noexcept {
    try {
        writeLine(Game::describeHookFailure(failure));
    } catch (...) {
    }
}

const Filesystem::path& runtimeDirectory() noexcept {
    return runtimePath;
}

}
