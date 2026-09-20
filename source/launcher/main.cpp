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
}
}
