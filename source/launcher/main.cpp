#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

#include "launcher/launcher.h"
#include "launcher/prompt.h"
#include "launcher/process.h"
#include "host/platform.h"
#include "resources/resources.h"

#include <fcntl.h>
#include <io.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cwctype>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace Strokora::Launcher {

namespace {


namespace Filesystem = std::filesystem;
using namespace std::chrono_literals;

constexpr wchar_t ConGameExecutable[] = L"Draw&Guess.exe";
constexpr wchar_t ConMonoModule[] = L"mono-2.0-bdwgc.dll";
constexpr wchar_t ConSteamUri[] = L"steam://rungameid/1483870";
constexpr char ConInitializeExport[] = "STROKORA_Initialize";
constexpr wchar_t ConLauncherMutex[] =
    L"Local\\Strokora.Launcher";

using UniqueHandle = Strokora::Platform::Windows::UniqueHandle;
using Strokora::Platform::Windows::UniqueCoTaskMem;
using Strokora::Platform::Windows::loadRcDataResource;
using Strokora::Platform::Windows::visitProcessModules;
using Strokora::Platform::Windows::inspectAmd64PeFile;
using Strokora::Platform::Windows::inspectAmd64PeImage;
using Strokora::Platform::Windows::PeImageError;
using Strokora::Platform::Windows::PeImageKind;
using Strokora::Platform::Windows::windowsErrorMessage;

class MutexLock {
public:
    explicit MutexLock(const wchar_t* name) {
        _handle.reset(CreateMutexW(nullptr, FALSE, name));
        if (!_handle.isValid())
            return;
        const DWORD result =
            WaitForSingleObject(_handle.get(), 0);
        _isOwned =
            result == WAIT_OBJECT_0 ||
            result == WAIT_ABANDONED;
    }

    ~MutexLock() {
        if (_isOwned)
            ReleaseMutex(_handle.get());
    }

    MutexLock(const MutexLock&) = delete;
    MutexLock& operator=(const MutexLock&) = delete;

    bool hasOwnership() const noexcept {
        return _isOwned;
    }

private:
    UniqueHandle _handle;
    bool _isOwned = false;
};

class RemoteMemory {
public:
    RemoteMemory(HANDLE process, void* address) noexcept
        : _process(process), _address(address) {}

    ~RemoteMemory() {
        if (_process && _address)
            VirtualFreeEx(_process, _address, 0, MEM_RELEASE);
    }

    RemoteMemory(const RemoteMemory&) = delete;
    RemoteMemory& operator=(const RemoteMemory&) = delete;

    void* get() const noexcept {
        return _address;
    }

    void abandon() noexcept {
        _address = nullptr;
    }

private:
    HANDLE _process = nullptr;
    void* _address = nullptr;
};

std::wstring lowercase(std::wstring value) {
    std::transform(
        value.begin(), value.end(), value.begin(),
        [](wchar_t character) {
            return static_cast<wchar_t>(towlower(character));
        });
    return value;
}

bool isEqualInsensitive(
    const std::wstring& left,
    const std::wstring& right) {
    return _wcsicmp(left.c_str(), right.c_str()) == 0;
}

Filesystem::path normalizePath(const Filesystem::path& path) {
    std::error_code error;
    Filesystem::path absolute = Filesystem::absolute(path, error);
    if (error)
        absolute = path;
    Filesystem::path canonical = Filesystem::weakly_canonical(absolute, error);
    return error ? absolute.lexically_normal() : canonical;
}

using Sha256Digest =
    Strokora::Platform::Windows::Sha256Digest;

struct EmbeddedDll {
    const std::uint8_t* bytes = nullptr;
    std::size_t size = 0;
    Sha256Digest digest{};
};

bool isAmd64Dll(
    const Filesystem::path& path,
    std::wstring& reason);

bool setAmd64DllReason(
    PeImageError error,
    std::wstring& reason) {
    switch (error) {
    case PeImageError::None:
        return true;
    case PeImageError::CannotOpen:
        reason = L"无法打开文件";
        break;
    case PeImageError::TooSmall:
        reason = L"文件过小";
        break;
    case PeImageError::InvalidDosHeader:
        reason = L"DOS 文件头无效";
        break;
    case PeImageError::HeadersOutOfRange:
        reason = L"PE 文件头超出文件范围";
        break;
    case PeImageError::InvalidNtHeader:
        reason = L"PE 文件头无效";
        break;
    case PeImageError::NotAmd64:
        reason = L"DLL 不是 x64 架构";
        break;
    case PeImageError::WrongImageKind:
        reason = L"选中的 PE 文件不是 DLL";
        break;
    case PeImageError::NotPe32Plus:
        reason = L"DLL 不是 PE32+ 格式";
        break;
    }
    return false;
}

bool sha256(
    const std::uint8_t* bytes,
    std::size_t size,
    Sha256Digest& digest,
    std::wstring& reason) {
    std::string detail;
    if (!Strokora::Platform::Windows::sha256(
            bytes, size, digest, &detail)) {
        reason = L"SHA-256 计算失败（" +
            std::wstring(detail.begin(), detail.end()) + L"）";
        return false;
    }
    return true;
}

std::wstring digestHex(const Sha256Digest& digest) {
    static constexpr wchar_t ConHex[] = L"0123456789abcdef";
    std::wstring value;
    value.reserve(digest.size() * 2);
    for (const std::uint8_t byte : digest) {
        value.push_back(ConHex[(byte >> 4) & 0x0f]);
        value.push_back(ConHex[byte & 0x0f]);
    }
    return value;
}

bool isAmd64DllImage(
    const std::uint8_t* bytes,
    std::size_t size,
    std::wstring& reason) {
    return setAmd64DllReason(
        inspectAmd64PeImage(
            bytes, size, PeImageKind::DynamicLibrary),
        reason);
}

std::optional<EmbeddedDll> loadEmbeddedDll(
    std::wstring& reason) {
    const auto resource = loadRcDataResource(
        GetModuleHandleW(nullptr),
        STROKORA_RESOURCE_DLL);
    if (!resource) {
        reason = L"无法读取内嵌 DLL 资源：" +
            windowsErrorMessage();
        return std::nullopt;
    }

    EmbeddedDll payload;
    payload.bytes = resource.bytes;
    payload.size = resource.size;
    if (!isAmd64DllImage(payload.bytes, payload.size, reason))
        return std::nullopt;
    if (!sha256(
            payload.bytes,
            payload.size,
            payload.digest,
            reason)) {
        return std::nullopt;
    }
    return payload;
}

Filesystem::path payloadDirectory() {
    PWSTR rawLocalAppData = nullptr;
    const HRESULT result = SHGetKnownFolderPath(
        FOLDERID_LocalAppData,
        KF_FLAG_CREATE,
        nullptr,
        &rawLocalAppData);
    UniqueCoTaskMem<wchar_t> localAppData(rawLocalAppData);
    Filesystem::path base;
    if (SUCCEEDED(result) &&
        localAppData) {
        base = localAppData.get();
    } else {
        std::error_code error;
        base = Filesystem::temp_directory_path(error);
        if (error)
            base = Filesystem::current_path();
    }
    return base / L"Strokora-Open";
}

bool isFileMatchingPayload(
    const Filesystem::path& path,
    const EmbeddedDll& payload) {
    std::error_code error;
    const std::uintmax_t fileSize =
        Filesystem::file_size(path, error);
    if (error || fileSize != payload.size)
        return false;

    Sha256Digest digest{};
    return Strokora::Platform::Windows::sha256File(path.wstring(), digest) &&
        digest == payload.digest;
}

struct PayloadCleanupResult {
    std::size_t removed = 0;
    std::size_t failed = 0;
};

PayloadCleanupResult cleanupOtherPayloadDlls(
    const Filesystem::path& directory,
    const Filesystem::path& retainedPath) {
    PayloadCleanupResult result;
    std::error_code iterationError;
    Filesystem::directory_iterator iterator(directory, iterationError);
    const Filesystem::directory_iterator end;
    if (iterationError) {
        result.failed = 1;
        std::wcerr
            << L"警告：无法枚举 DLL 缓存目录，"
               L"旧版本将在下次启动时重试清理（错误 "
            << iterationError.value() << L"）。\n";
        return result;
    }

    const std::wstring retainedName =
        retainedPath.filename().wstring();
    while (iterator != end) {
        const Filesystem::directory_entry entry = *iterator;
        iterator.increment(iterationError);

        const Filesystem::path candidate = entry.path();
        if (!isEqualInsensitive(
                candidate.extension().wstring(), L".dll") ||
            isEqualInsensitive(
                candidate.filename().wstring(), retainedName)) {
            if (iterationError)
                break;
            continue;
        }

        std::error_code statusError;
        const Filesystem::file_status status =
            entry.symlink_status(statusError);
        if (statusError) {
            ++result.failed;
            std::wcerr
                << L"警告：无法检查旧 DLL 缓存："
                << candidate.wstring() << L"（错误 "
                << statusError.value() << L"）。\n";
        } else if (Filesystem::is_regular_file(status) ||
                   Filesystem::is_symlink(status)) {
            std::error_code removeError;
            if (Filesystem::remove(candidate, removeError)) {
                ++result.removed;
            } else if (removeError) {
                ++result.failed;
                std::wcerr
                    << L"警告：无法删除旧 DLL 缓存："
                    << candidate.wstring() << L"（错误 "
                    << removeError.value()
                    << L"），如果游戏仍在使用它，"
                       L"退出游戏后再次启动即可重试。\n";
            }
        }

        if (iterationError)
            break;
    }

    if (iterationError) {
        ++result.failed;
        std::wcerr
            << L"警告：枚举 DLL 缓存时中断，"
               L"剩余旧版本将在下次启动时重试清理（错误 "
            << iterationError.value() << L"）。\n";
    }
    return result;
}

bool writePayloadFile(
    const Filesystem::path& path,
    const EmbeddedDll& payload,
    DWORD& failureError,
    std::wstring& reason) {
    failureError = ERROR_SUCCESS;
    UniqueHandle file(CreateFileW(
        path.c_str(),
        GENERIC_WRITE,
        0,
        nullptr,
        CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH,
        nullptr));
    if (!file.isValid()) {
        failureError = GetLastError();
        reason = L"无法创建临时 DLL：" +
            windowsErrorMessage(failureError);
        return false;
    }

    if (!Strokora::Platform::Windows::writeAll(
            file.get(),
            payload.bytes,
            payload.size,
            &failureError)) {
        reason = L"写入内嵌 DLL 失败：" +
            windowsErrorMessage(failureError);
        file.reset();
        DeleteFileW(path.c_str());
        return false;
    }
    if (!FlushFileBuffers(file.get())) {
        failureError = GetLastError();
        reason = L"刷新内嵌 DLL 失败：" +
            windowsErrorMessage(failureError);
        file.reset();
        DeleteFileW(path.c_str());
        return false;
    }
    file.reset();
    return true;
}

std::optional<Filesystem::path> extractEmbeddedDll(
    std::wstring& reason) {
    const auto payload = loadEmbeddedDll(reason);
    if (!payload)
        return std::nullopt;

    const Filesystem::path directory = payloadDirectory();
    std::error_code error;
    Filesystem::create_directories(directory, error);
    if (error) {
        reason = L"无法创建 DLL 缓存目录：" +
            directory.wstring() + L"（" +
            std::to_wstring(error.value()) + L"）";
        return std::nullopt;
    }

    const std::wstring digest = digestHex(payload->digest);
    const Filesystem::path finalPath =
        directory / (digest + L".dll");
    if (isFileMatchingPayload(finalPath, *payload))
        return normalizePath(finalPath);

    Filesystem::path temporaryPath;
    bool isCreated = false;
    DWORD writeError = ERROR_SUCCESS;
    for (unsigned int attempt = 0; attempt < 8; ++attempt) {
        temporaryPath = directory /
            (digest + L".tmp." +
             std::to_wstring(GetCurrentProcessId()) + L"." +
             std::to_wstring(GetTickCount64()) + L"." +
             std::to_wstring(attempt));
        if (writePayloadFile(
                temporaryPath,
                *payload,
                writeError,
                reason)) {
            isCreated = true;
            break;
        }
        if (writeError != ERROR_FILE_EXISTS &&
            writeError != ERROR_ALREADY_EXISTS) {
            break;
        }
    }
    if (!isCreated)
        return std::nullopt;

    std::wstring validationError;
    const bool isImageValid =
        isAmd64Dll(temporaryPath, validationError);
    const bool isHashValid =
        isFileMatchingPayload(temporaryPath, *payload);
    if (!isImageValid || !isHashValid) {
        DeleteFileW(temporaryPath.c_str());
        reason = isImageValid
            ? L"释放后的 DLL SHA-256 校验失败"
            : L"释放后的 DLL 校验失败：" +
                  validationError;
        return std::nullopt;
    }

    if (!MoveFileExW(
            temporaryPath.c_str(),
            finalPath.c_str(),
            MOVEFILE_REPLACE_EXISTING |
                MOVEFILE_WRITE_THROUGH)) {
        const DWORD moveError = GetLastError();
        if (isFileMatchingPayload(finalPath, *payload)) {
            DeleteFileW(temporaryPath.c_str());
            return normalizePath(finalPath);
        }
        DeleteFileW(temporaryPath.c_str());
        reason = L"无法发布内嵌 DLL：" +
            windowsErrorMessage(moveError);
        return std::nullopt;
    }
    return normalizePath(finalPath);
}

bool isAmd64Dll(const Filesystem::path& path, std::wstring& reason) {
    return setAmd64DllReason(
        inspectAmd64PeFile(
            path, PeImageKind::DynamicLibrary),
        reason);
}

std::optional<std::uintptr_t> resolveInitializeExportRva(
    const Filesystem::path& path,
    std::wstring& reason) {
    HMODULE mapped = LoadLibraryExW(
        path.c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES);
    if (!mapped) {
        reason = L"无法映射 DLL 导出表：" +
            windowsErrorMessage();
        return std::nullopt;
    }

    FARPROC initialize = GetProcAddress(mapped, ConInitializeExport);
    if (!initialize) {
        reason = L"插件 DLL 缺少初始化入口";
        FreeLibrary(mapped);
        return std::nullopt;
    }

    const auto base = reinterpret_cast<std::uintptr_t>(mapped);
    const auto address = reinterpret_cast<std::uintptr_t>(initialize);
    if (address <= base) {
        FreeLibrary(mapped);
        reason = L"插件初始化入口地址无效";
        return std::nullopt;
    }
    const std::uintptr_t rva = address - base;
    FreeLibrary(mapped);
    return rva;
}

std::optional<std::uintptr_t> findRemoteModuleBase(
    DWORD processId,
    const std::wstring& moduleName) {
    std::optional<std::uintptr_t> base;
    visitProcessModules(processId, [&](const MODULEENTRY32W& entry) {
        if (isEqualInsensitive(entry.szModule, moduleName)) {
            base = reinterpret_cast<std::uintptr_t>(
                entry.modBaseAddr);
            return false;
        }
        return true;
    });
    return base;
}

std::optional<std::uintptr_t> waitForRemoteModuleBase(
    DWORD processId,
    const std::wstring& moduleName,
    std::chrono::seconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        if (const auto base =
                findRemoteModuleBase(processId, moduleName)) {
            return base;
        }
        std::this_thread::sleep_for(50ms);
    }
    return std::nullopt;
}

bool isModuleLoaded(
    DWORD processId,
    const std::wstring& moduleName,
    bool* isQuerySucceeded = nullptr) {
    bool isFound = false;
    const bool isQueried = visitProcessModules(
        processId,
        [&](const MODULEENTRY32W& entry) {
            isFound = isEqualInsensitive(
                entry.szModule, moduleName);
            return !isFound;
        });
    if (isQuerySucceeded)
        *isQuerySucceeded = isQueried;
    return isQueried && isFound;
}

bool isHelperAlreadyLoaded(
    DWORD processId,
    const Filesystem::path& selectedDll) {
    const std::wstring selectedName =
        lowercase(selectedDll.filename().wstring());
    bool isFound = false;
    visitProcessModules(processId, [&](const MODULEENTRY32W& entry) {
        const std::wstring module = lowercase(entry.szModule);
        const bool isSelected = module == selectedName;
        const bool isHelperFamily =
            module.rfind(L"strokora", 0) == 0 &&
            Filesystem::path(module).extension() == L".dll";
        isFound = isSelected || isHelperFamily;
        return !isFound;
    });
    return isFound;
}

bool isProcessRunning(DWORD processId) {
    UniqueHandle process(
        OpenProcess(SYNCHRONIZE, FALSE, processId));
    if (!process.isValid())
        return findLiveGame(ConGameExecutable).pid == processId;
    return WaitForSingleObject(process.get(), 0) == WAIT_TIMEOUT;
}

enum class ModuleWaitResult {
    Found,
    TimedOut,
    ProcessExited,
    QueryUnavailable
};

ModuleWaitResult waitForModule(
    DWORD processId,
    const std::wstring& moduleName,
    std::chrono::seconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    int consecutiveQueryFailures = 0;
    while (std::chrono::steady_clock::now() < deadline) {
        bool isQueried = false;
        if (isModuleLoaded(processId, moduleName, &isQueried))
            return ModuleWaitResult::Found;
        if (!isProcessRunning(processId))
            return ModuleWaitResult::ProcessExited;
        if (!isQueried) {
            if (++consecutiveQueryFailures >= 8)
                return ModuleWaitResult::QueryUnavailable;
        } else {
            consecutiveQueryFailures = 0;
        }
        std::this_thread::sleep_for(250ms);
    }
    return ModuleWaitResult::TimedOut;
}

bool launchGame() {
    std::wcout << L"正在通过 Steam 启动 Draw & Guess...\n";
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOASYNC | SEE_MASK_NOCLOSEPROCESS;
    info.lpVerb = L"open";
    info.lpFile = ConSteamUri;
    info.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&info))
        return false;
    if (info.hProcess)
        CloseHandle(info.hProcess);
    return true;
}

bool injectDll(DWORD processId, const Filesystem::path& dllPath) {
    std::wstring exportError;
    const auto initializeRva =
        resolveInitializeExportRva(dllPath, exportError);
    if (!initializeRva) {
        std::wcerr << L"错误：" << exportError << L'\n';
        return false;
    }

    constexpr DWORD ConAccess =
        PROCESS_CREATE_THREAD |
        PROCESS_QUERY_INFORMATION |
        PROCESS_VM_OPERATION |
        PROCESS_VM_WRITE |
        PROCESS_VM_READ;
    UniqueHandle process(OpenProcess(ConAccess, FALSE, processId));
    if (!process.isValid()) {
        std::wcerr << L"错误：无法打开游戏进程："
                   << windowsErrorMessage() << L'\n';
        return false;
    }

    const std::wstring path = dllPath.wstring();
    const SIZE_T byteCount =
        (path.size() + 1) * sizeof(wchar_t);
    void* remoteAddress = VirtualAllocEx(
        process.get(),
        nullptr,
        byteCount,
        MEM_COMMIT | MEM_RESERVE,
        PAGE_READWRITE);
    if (!remoteAddress) {
        std::wcerr << L"错误：无法在游戏进程中分配内存："
                   << windowsErrorMessage() << L'\n';
        return false;
    }
    RemoteMemory remoteMemory(process.get(), remoteAddress);

    SIZE_T bytesWritten = 0;
    if (!WriteProcessMemory(
            process.get(),
            remoteMemory.get(),
            path.c_str(),
            byteCount,
            &bytesWritten) ||
        bytesWritten != byteCount) {
        std::wcerr << L"错误：写入游戏进程内存失败："
                   << windowsErrorMessage() << L'\n';
        return false;
    }

    HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
    FARPROC loadLibrary =
        kernel32 ? GetProcAddress(kernel32, "LoadLibraryW") : nullptr;
    if (!loadLibrary) {
        std::wcerr << L"错误：无法获取 LoadLibraryW："
                   << windowsErrorMessage() << L'\n';
        return false;
    }

    DWORD threadId = 0;
    UniqueHandle loadThread(CreateRemoteThread(
        process.get(),
        nullptr,
        0,
        reinterpret_cast<LPTHREAD_START_ROUTINE>(loadLibrary),
        remoteMemory.get(),
        0,
        &threadId));
    if (!loadThread.isValid()) {
        std::wcerr << L"错误：创建远程线程失败："
                   << windowsErrorMessage() << L'\n';
        return false;
    }

    std::wcout << L"已创建远程线程（TID "
               << threadId << L"）。\n";
    const DWORD waitResult =
        WaitForSingleObject(loadThread.get(), 15000);
    if (waitResult != WAIT_OBJECT_0) {
        remoteMemory.abandon();
        if (waitResult == WAIT_TIMEOUT) {
            std::wcerr
                << L"错误：LoadLibraryW 在 15 秒内未完成。\n";
        } else {
            std::wcerr << L"错误：等待远程线程失败："
                       << windowsErrorMessage() << L'\n';
        }
        return false;
    }

    DWORD loadResult = 0;
    if (!GetExitCodeThread(loadThread.get(), &loadResult)) {
        std::wcerr << L"错误：无法读取远程线程退出码："
                   << windowsErrorMessage() << L'\n';
        return false;
    }
    if (!loadResult) {
        std::wcerr
            << L"错误：游戏进程中的 LoadLibraryW 调用失败。\n";
        return false;
    }

    const auto remoteBase = waitForRemoteModuleBase(
        processId, dllPath.filename().wstring(), 5s);
    if (!remoteBase ||
        *initializeRva >
            (std::numeric_limits<std::uintptr_t>::max)() -
                *remoteBase) {
        std::wcerr
            << L"错误：无法定位游戏进程中的 DLL 基址。\n";
        return false;
    }

    const std::uintptr_t initializeAddress =
        *remoteBase + *initializeRva;
    DWORD initializeThreadId = 0;
    UniqueHandle initializeThread(CreateRemoteThread(
        process.get(),
        nullptr,
        0,
        reinterpret_cast<LPTHREAD_START_ROUTINE>(
            initializeAddress),
        nullptr,
        0,
        &initializeThreadId));
    if (!initializeThread.isValid()) {
        std::wcerr << L"错误：创建 DLL 初始化线程失败："
                   << windowsErrorMessage() << L'\n';
        return false;
    }

    const DWORD initializeWait =
        WaitForSingleObject(initializeThread.get(), 15000);
    if (initializeWait != WAIT_OBJECT_0) {
        if (initializeWait == WAIT_TIMEOUT) {
            std::wcerr
                << L"错误：插件初始化在 15 秒内未返回。\n";
        } else {
            std::wcerr << L"错误：等待 DLL 初始化线程失败："
                       << windowsErrorMessage() << L'\n';
        }
        return false;
    }

    DWORD initializeResult = 0;
    if (!GetExitCodeThread(
            initializeThread.get(), &initializeResult)) {
        std::wcerr << L"错误：无法读取 DLL 初始化结果："
                   << windowsErrorMessage() << L'\n';
        return false;
    }
    if (!initializeResult) {
        std::wcerr << L"错误：DLL 显式初始化失败。\n";
        return false;
    }

    std::wcout << L"DLL 加载成功，已启动后台初始化（TID "
               << initializeThreadId << L"）。\n";
    return true;
}


void printUsage(const wchar_t* executable) {
    std::wcout
        << L"咕咕插件启动器\n\n"
        << L"用法：\n"
        << L"  " << executable << L" --run\n"
        << L"  " << executable << L" --run --verify\n"
        << L"\n"
        << L"直接运行时会静默使用启动器中内嵌的咕咕插件 DLL，"
        <<
           L"--run 显示控制台，"
           L"--verify 只验证并释放内嵌资源，不启动游戏，"
           L"所有版本都只使用当前 EXE 内嵌的 DLL。\n";
}

bool initializeConsole() {
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) {
        if (GetConsoleCP() == 0 && !AllocConsole())
            return false;
    }

    const auto prepareStream = [](
            FILE* stream,
            const wchar_t* device,
            const wchar_t* mode) {
        FILE* reopened = nullptr;
        return _wfreopen_s(&reopened, device, mode, stream) == 0 &&
            reopened != nullptr;
    };
    if (!prepareStream(stdout, L"CONOUT$", L"w") ||
        !prepareStream(stderr, L"CONOUT$", L"w") ||
        !prepareStream(stdin, L"CONIN$", L"r")) {
        return false;
    }
    std::wcout.clear();
    std::wcerr.clear();
    std::wcin.clear();

    if (!SetConsoleOutputCP(CP_UTF8) ||
        !SetConsoleCP(CP_UTF8) ||
        _setmode(_fileno(stdout), _O_U8TEXT) == -1 ||
        _setmode(_fileno(stderr), _O_U8TEXT) == -1) {
        return false;
    }
    SetConsoleTitleW(L"咕咕插件启动器");
    return true;
}


int reportLaunchFailure(const wchar_t* message, int exitCode,
        const std::wstring& detail = {}) {
    std::wcerr << L"错误：" << (detail.empty() ? message : detail) << L'\n';
    showLauncherPrompt(message);
    return exitCode;
}


}

int runLauncher(
    int argc,
    wchar_t* argv[]) {
    static_assert(
        sizeof(void*) == 8,
        "咕咕插件启动器必须构建为 x64");


    if (argc >= 2 &&
        (isEqualInsensitive(argv[1], L"--help") ||
         isEqualInsensitive(argv[1], L"-h") ||
         isEqualInsensitive(argv[1], L"/?"))) {
        printUsage(argv[0]);
        return 0;
    }
    const bool isVerifyOnly =
        argc == 2 &&
        isEqualInsensitive(argv[1], L"--verify");
    if (argc != 1 && !isVerifyOnly) {
        printUsage(argv[0]);
        return 2;
    }

    MutexLock launcherLock(ConLauncherMutex);
    if (!launcherLock.hasOwnership()) {
        std::wcerr
            << L"错误：另一个启动器实例正在运行，"
               L"或无法获取启动互斥锁。\n";
        return 2;
    }


    std::wstring extractionError;
    std::optional<Filesystem::path> selected =
        extractEmbeddedDll(extractionError);
    if (!selected) {
        return reportLaunchFailure(L"无法提取插件，请检查权限和磁盘空间。", 3,
            L"无法释放内嵌咕咕插件 DLL：" + extractionError);
    }

    std::error_code error;
    if (!Filesystem::is_regular_file(*selected, error)) {
        return reportLaunchFailure(L"插件文件缺失，请重新构建启动器。", 3,
            L"找不到 DLL：" + selected->wstring());
    }

    std::wstring validationError;
    if (!isAmd64Dll(*selected, validationError)) {
        DeleteFileW(selected->c_str());
        return reportLaunchFailure(L"插件文件无效，请重新构建启动器。", 3,
            L"注入目标无效：" + validationError);
    }
    if (!resolveInitializeExportRva(*selected, validationError)) {
        DeleteFileW(selected->c_str());
        return reportLaunchFailure(L"插件初始化入口无效，请重新构建启动器。", 3,
            L"注入目标缺少初始化入口：" + validationError);
    }

    const PayloadCleanupResult cleanup =
        cleanupOtherPayloadDlls(
            selected->parent_path(), *selected);
    if (cleanup.removed > 0) {
        std::wcout
            << L"已清理旧 DLL 缓存："
            << cleanup.removed << L" 个。\n";
    }
    if (cleanup.failed > 0) {
        std::wcerr
            << L"警告：仍有 " << cleanup.failed
            << L" 个旧 DLL 缓存或目录项未能清理。\n";
    }

    std::wcout
        << L"=== 咕咕插件启动器 ===\n"
        << L"DLL（内嵌缓存）："
        << selected->wstring() << L'\n';



    if (isVerifyOnly) {
        std::wcout
            << L"内嵌 DLL 资源、本地 SHA-256、x64 PE 与初始化导出校验通过。\n";
        return 0;
    }

    for (;;) {
        const Strokora::Launcher::LauncherHomeAction homeAction =
            Strokora::Launcher::showLauncherHome();
        if (homeAction ==
            Strokora::Launcher::LauncherHomeAction::Exit) {
            return 0;
        }
        if (homeAction ==
            Strokora::Launcher::LauncherHomeAction::Interrupted) {
            std::wcerr
                << L"错误：Launcher 主页被外部关闭。\n";
            return 3;
        }
        if (homeAction !=
            Strokora::Launcher::LauncherHomeAction::Launch) {
            std::wcerr << L"错误：Launcher 主页初始化失败。\n";
            return 3;
        }
        break;
    }

    const auto game = findOrLaunchGame(ConGameExecutable, launchGame, 120s);
    if (game.error == ERROR_TIMEOUT)
        return reportLaunchFailure(L"游戏启动超时，请通过 Steam 启动。", 5,
            L"120 秒内未发现运行中的 Draw&Guess.exe。");
    if (game.error)
        return reportLaunchFailure(L"无法确认或启动游戏，请检查进程权限和 Steam 状态。", 4,
            L"游戏进程查询或启动失败，PID " + std::to_wstring(game.pid) + L"：" + windowsErrorMessage(game.error));
    const DWORD processId = game.pid;
    std::wcout << L"游戏进程：PID " << processId << L'\n';
    if (isHelperAlreadyLoaded(processId, *selected)) {
        std::wcout
            << L"当前游戏进程已经加载咕咕插件。\n";
        return 0;
    }

    std::wcout << L"正在注入 PID " << processId << L"...\n";
    if (!injectDll(processId, *selected))
        return reportLaunchFailure(L"插件加载失败，请退出游戏，确认游戏版本与构建时一致后重试", 7);


    return 0;
}

int runWinMain() {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(
        GetCommandLineW(), &argc);
    if (!argv || argc <= 0)
        return 2;

    std::vector<wchar_t*> filteredArguments;
    filteredArguments.reserve(static_cast<std::size_t>(argc));
    filteredArguments.push_back(argv[0]);

    bool isShowConsole = false;
    for (int index = 1; index < argc; ++index) {
        if (isEqualInsensitive(argv[index], L"--run")) {
            isShowConsole = true;
            continue;
        }
        filteredArguments.push_back(argv[index]);
    }

    if (isShowConsole && !initializeConsole()) {
        LocalFree(argv);
        showLauncherPrompt(L"控制台初始化失败，请重新启动。");
        return 2;
    }

    const int result = runLauncher(
        static_cast<int>(filteredArguments.size()),
        filteredArguments.data());
    LocalFree(argv);
    return result;
}

}

int WINAPI wWinMain(
    _In_ HINSTANCE,
    _In_opt_ HINSTANCE,
    _In_ PWSTR,
    _In_ int) {
    SetProcessDpiAwarenessContext(
        DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    try {
        return Strokora::Launcher::runWinMain();
    } catch (const std::exception& error) {
        (void)error;
    } catch (...) {
    }
    Strokora::Launcher::showLauncherPrompt(L"启动器发生异常，已安全停止。");
    return 11;
}
