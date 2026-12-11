#include "launcher/process.h"
#include "host/platform.h"
#include <thread>
#include <vector>

namespace Strokora::Launcher {
using Platform::Windows::UniqueHandle;

GameProcessSearch findLiveGame(const wchar_t* name) {
    UniqueHandle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (!snapshot.isValid()) return {0, GetLastError(), {}};
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    GameProcessSearch unresolved;
    for (BOOL found = Process32FirstW(snapshot.get(), &entry); found;
         found = Process32NextW(snapshot.get(), &entry)) {
        if (_wcsicmp(entry.szExeFile, name) != 0) continue;
        const DWORD pid = entry.th32ProcessID;
        UniqueHandle process(OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
        if (!process.isValid()) {
            const DWORD error = GetLastError();
            if (error != ERROR_INVALID_PARAMETER) unresolved = {pid, error, {}};
            continue;
        }
        std::vector<wchar_t> buffer(32768);
        DWORD size = static_cast<DWORD>(buffer.size());
        const DWORD pathError = QueryFullProcessImageNameW(process.get(), 0, buffer.data(), &size)
            ? ERROR_SUCCESS : GetLastError();
        const DWORD wait = WaitForSingleObject(process.get(), 0);
        if (wait == WAIT_OBJECT_0) continue;
        if (wait != WAIT_TIMEOUT || pathError != ERROR_SUCCESS) {
            unresolved = {pid, wait == WAIT_FAILED ? GetLastError() : pathError, {}};
            continue;
        }
        std::filesystem::path path(std::wstring(buffer.data(), size));
        if (_wcsicmp(path.filename().c_str(), name) == 0)
            return {pid, ERROR_SUCCESS, std::move(path)};
    }
    const DWORD error = GetLastError();
    if (error != ERROR_NO_MORE_FILES) return {0, error, {}};
    return unresolved;
}

GameProcessSearch findOrLaunchGame(const wchar_t* name, const std::function<bool()>& launch,
    std::chrono::milliseconds timeout) {
    auto result = findLiveGame(name);
    if (result.pid || result.error) return result;
    if (!launch()) return {0, GetLastError(), {}};
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    do {
        result = findLiveGame(name);
        if (result.pid || result.error) return result;
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    } while (std::chrono::steady_clock::now() < deadline);
    return {0, ERROR_TIMEOUT, {}};
}
}
