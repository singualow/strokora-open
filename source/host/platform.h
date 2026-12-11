#pragma once

#include "runtime/failure.h"


namespace Strokora::Platform::Windows {

enum class D3dCaptureAction {
    RetryRenderTarget,
    RebindSwapChain,
    ReinitializeDevice,
    Ignore,
};

constexpr D3dCaptureAction chooseD3dCaptureAction(
    bool isSameSwapChain,
    bool isSameWindow,
    bool isSameDevice,
    bool canReinitializeDevice) noexcept {
    if (isSameSwapChain)
        return D3dCaptureAction::RetryRenderTarget;
    if (!isSameWindow)
        return D3dCaptureAction::Ignore;
    if (isSameDevice)
        return D3dCaptureAction::RebindSwapChain;
    return canReinitializeDevice
        ? D3dCaptureAction::ReinitializeDevice
        : D3dCaptureAction::Ignore;
}

}

#include <atomic>
#include <type_traits>

#include <windows.h>

namespace Strokora::Platform::Windows {

class D3dCallbackGate final {
public:
    class Scope final {
    public:
        explicit Scope(D3dCallbackGate& gate) noexcept
            : _gate(&gate) {
            const DWORD currentThread = GetCurrentThreadId();
            if (_gate->_ownerThread.load(std::memory_order_acquire) ==
                currentThread) {
                _isReentrant = true;
                return;
            }

            AcquireSRWLockExclusive(&_gate->_lock);
            _gate->_ownerThread.store(
                currentThread, std::memory_order_release);
            _isPrimary = true;
        }

        ~Scope() noexcept { release(); }

        void release() noexcept {
            if (!_isPrimary)
                return;
            _gate->_ownerThread.store(0, std::memory_order_release);
            ReleaseSRWLockExclusive(&_gate->_lock);
            _isPrimary = false;
        }

        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;

        bool isPrimary() const noexcept { return _isPrimary; }
        bool isReentrant() const noexcept { return _isReentrant; }

    private:
        D3dCallbackGate* _gate = nullptr;
        bool _isPrimary = false;
        bool _isReentrant = false;
    };

    D3dCallbackGate() noexcept = default;
    D3dCallbackGate(const D3dCallbackGate&) = delete;
    D3dCallbackGate& operator=(const D3dCallbackGate&) = delete;

private:
    friend class Scope;

    SRWLOCK _lock = SRWLOCK_INIT;
    std::atomic<DWORD> _ownerThread{0};
};

static_assert(
    std::is_trivially_destructible_v<D3dCallbackGate>,
    "D3D callback serialization must not run during DLL teardown");

}

#include <utility>

namespace Strokora::Platform::Windows {

template <typename Interface>
class ExplicitComReference final {
public:
    ExplicitComReference() noexcept = default;

    ExplicitComReference(const ExplicitComReference&) = delete;
    ExplicitComReference& operator=(
        const ExplicitComReference&) = delete;

    Interface* get() const noexcept {
        return _value;
    }

    explicit operator bool() const noexcept {
        return _value != nullptr;
    }

    void acquire(Interface* value) noexcept {
        if (_value == value)
            return;
        if (value)
            value->AddRef();
        Interface* previous = std::exchange(_value, value);
        if (previous)
            previous->Release();
    }

    void reset() noexcept {
        Interface* previous = std::exchange(_value, nullptr);
        if (previous)
            previous->Release();
    }

private:
    Interface* _value = nullptr;
};

}

namespace Strokora::Platform::Windows {

template <typename Handle, auto Close>
class UniqueNullableHandle {
public:
    UniqueNullableHandle() noexcept = default;
    explicit UniqueNullableHandle(Handle value) noexcept : _value(value) {}

    ~UniqueNullableHandle() {
        reset();
    }

    UniqueNullableHandle(const UniqueNullableHandle&) = delete;
    UniqueNullableHandle& operator=(const UniqueNullableHandle&) = delete;

    UniqueNullableHandle(UniqueNullableHandle&& other) noexcept
        : _value(other.release()) {}

    UniqueNullableHandle& operator=(
            UniqueNullableHandle&& other) noexcept {
        if (this != &other)
            reset(other.release());
        return *this;
    }

    Handle get() const noexcept {
        return _value;
    }

    explicit operator bool() const noexcept {
        return _value != nullptr;
    }

    Handle release() noexcept {
        Handle value = _value;
        _value = nullptr;
        return value;
    }

    void reset(Handle value = nullptr) noexcept {
        if (_value)
            Close(_value);
        _value = value;
    }

private:
    Handle _value = nullptr;
};

}

#include <windows.h>

namespace Strokora::Platform::Windows {

class UniqueHandle {
public:
    UniqueHandle() noexcept = default;
    explicit UniqueHandle(HANDLE value) noexcept : _value(value) {}

    ~UniqueHandle() {
        reset();
    }

    UniqueHandle(const UniqueHandle&) = delete;
    UniqueHandle& operator=(const UniqueHandle&) = delete;

    UniqueHandle(UniqueHandle&& other) noexcept
        : _value(other.release()) {}

    UniqueHandle& operator=(UniqueHandle&& other) noexcept {
        if (this != &other)
            reset(other.release());
        return *this;
    }

    bool isValid() const noexcept {
        return _value && _value != INVALID_HANDLE_VALUE;
    }

    HANDLE get() const noexcept {
        return _value;
    }

    HANDLE release() noexcept {
        HANDLE value = _value;
        _value = nullptr;
        return value;
    }

    void reset(HANDLE value = nullptr) noexcept {
        if (isValid())
            CloseHandle(_value);
        _value = value;
    }

private:
    HANDLE _value = nullptr;
};

}

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <bcrypt.h>

namespace Strokora::Platform::Windows {

class UniqueBcryptAlgorithmHandle final {
public:
    UniqueBcryptAlgorithmHandle() = default;
    UniqueBcryptAlgorithmHandle(
        const UniqueBcryptAlgorithmHandle&) = delete;
    UniqueBcryptAlgorithmHandle& operator=(
        const UniqueBcryptAlgorithmHandle&) = delete;

    ~UniqueBcryptAlgorithmHandle() {
        if (_value)
            BCryptCloseAlgorithmProvider(_value, 0);
    }

    BCRYPT_ALG_HANDLE get() const noexcept {
        return _value;
    }

    BCRYPT_ALG_HANDLE* put() noexcept {
        return &_value;
    }

private:
    BCRYPT_ALG_HANDLE _value = nullptr;
};

class UniqueBcryptHashHandle final {
public:
    UniqueBcryptHashHandle() = default;
    UniqueBcryptHashHandle(const UniqueBcryptHashHandle&) = delete;
    UniqueBcryptHashHandle& operator=(
        const UniqueBcryptHashHandle&) = delete;

    ~UniqueBcryptHashHandle() {
        if (_value)
            BCryptDestroyHash(_value);
    }

    BCRYPT_HASH_HANDLE get() const noexcept {
        return _value;
    }

    BCRYPT_HASH_HANDLE* put() noexcept {
        return &_value;
    }

private:
    BCRYPT_HASH_HANDLE _value = nullptr;
};

class UniqueBcryptKeyHandle final {
public:
    UniqueBcryptKeyHandle() = default;
    UniqueBcryptKeyHandle(const UniqueBcryptKeyHandle&) = delete;
    UniqueBcryptKeyHandle& operator=(
        const UniqueBcryptKeyHandle&) = delete;

    ~UniqueBcryptKeyHandle() {
        if (_value)
            BCryptDestroyKey(_value);
    }

    BCRYPT_KEY_HANDLE get() const noexcept {
        return _value;
    }

    BCRYPT_KEY_HANDLE* put() noexcept {
        return &_value;
    }

private:
    BCRYPT_KEY_HANDLE _value = nullptr;
};

}

#include <utility>

namespace Strokora::Platform::Windows {

template <typename Interface>
class UniqueComPtr final {
public:
    UniqueComPtr() noexcept = default;
    explicit UniqueComPtr(Interface* value) noexcept
        : _value(value) {}

    ~UniqueComPtr() noexcept {
        reset();
    }

    UniqueComPtr(const UniqueComPtr&) = delete;
    UniqueComPtr& operator=(const UniqueComPtr&) = delete;

    UniqueComPtr(UniqueComPtr&& other) noexcept
        : _value(other.release()) {}

    UniqueComPtr& operator=(UniqueComPtr&& other) noexcept {
        if (this != &other)
            reset(other.release());
        return *this;
    }

    Interface* get() const noexcept {
        return _value;
    }

    Interface** put() noexcept {
        reset();
        return &_value;
    }

    Interface* operator->() const noexcept {
        return _value;
    }

    explicit operator bool() const noexcept {
        return _value != nullptr;
    }

    Interface* release() noexcept {
        return std::exchange(_value, nullptr);
    }

    void reset(Interface* value = nullptr) noexcept {
        if (_value == value)
            return;
        Interface* previous = std::exchange(_value, value);
        if (previous)
            previous->Release();
    }

private:
    Interface* _value = nullptr;
};

}

#include <combaseapi.h>

#include <memory>

namespace Strokora::Platform::Windows {

struct CoTaskMemDeleter {
    template <typename Value>
    void operator()(Value* value) const noexcept {
        CoTaskMemFree(value);
    }
};

template <typename Value>
using UniqueCoTaskMem = std::unique_ptr<Value, CoTaskMemDeleter>;

}

#include <windows.h>

#include <limits>
#include <string>
#include <string_view>

namespace Strokora::Platform::Windows {

inline std::string wideToUtf8(std::wstring_view value) {
    if (value.empty() ||
        value.size() > static_cast<std::size_t>(
            (std::numeric_limits<int>::max)())) {
        return {};
    }

    const int inputLength = static_cast<int>(value.size());
    const int outputLength = WideCharToMultiByte(
        CP_UTF8,
        WC_ERR_INVALID_CHARS,
        value.data(),
        inputLength,
        nullptr,
        0,
        nullptr,
        nullptr);
    if (outputLength <= 0)
        return {};

    std::string output(static_cast<std::size_t>(outputLength), '\0');
    if (WideCharToMultiByte(
            CP_UTF8,
            WC_ERR_INVALID_CHARS,
            value.data(),
            inputLength,
            output.data(),
            outputLength,
            nullptr,
            nullptr) != outputLength) {
        return {};
    }
    return output;
}

inline std::string wideToUtf8(const wchar_t* value) {
    return value ? wideToUtf8(std::wstring_view(value)) : std::string{};
}

inline std::wstring utf8ToWide(std::string_view value) {
    if (value.empty() ||
        value.size() > static_cast<std::size_t>(
            (std::numeric_limits<int>::max)())) {
        return {};
    }

    const int inputLength = static_cast<int>(value.size());
    const int outputLength = MultiByteToWideChar(
        CP_UTF8,
        MB_ERR_INVALID_CHARS,
        value.data(),
        inputLength,
        nullptr,
        0);
    if (outputLength <= 0)
        return {};

    std::wstring output(static_cast<std::size_t>(outputLength), L'\0');
    if (MultiByteToWideChar(
            CP_UTF8,
            MB_ERR_INVALID_CHARS,
            value.data(),
            inputLength,
            output.data(),
            outputLength) != outputLength) {
        return {};
    }
    return output;
}

}

#include <windows.h>

#include <string>

namespace Strokora::Platform::Windows {

inline std::string windowsError(
        const char* operation,
        DWORD error = GetLastError()) {
    return std::string(operation ? operation : "Windows operation") +
        " failed with Win32 error " + std::to_string(error);
}

inline std::wstring windowsErrorMessage(
        DWORD error = GetLastError()) {
    wchar_t* buffer = nullptr;
    const DWORD length = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER |
            FORMAT_MESSAGE_FROM_SYSTEM |
            FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr,
        error,
        0,
        reinterpret_cast<wchar_t*>(&buffer),
        0,
        nullptr);
    std::wstring message =
        length && buffer
            ? std::wstring(buffer, length)
            : L"未知 Windows 错误";
    if (buffer)
        LocalFree(buffer);
    while (!message.empty() &&
           (message.back() == L'\r' ||
            message.back() == L'\n' ||
            message.back() == L' ')) {
        message.pop_back();
    }
    return std::to_wstring(error) + L": " + message;
}

}

#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace Strokora::Platform::Windows {

inline bool writeAll(
    HANDLE handle,
    const void* buffer,
    std::size_t size,
    DWORD* failureError = nullptr) noexcept {
    if (failureError)
        *failureError = ERROR_SUCCESS;
    if (!handle || handle == INVALID_HANDLE_VALUE ||
        (!buffer && size != 0)) {
        if (failureError)
            *failureError = ERROR_INVALID_PARAMETER;
        return false;
    }

    const auto* bytes = static_cast<const std::uint8_t*>(buffer);
    std::size_t offset = 0;
    while (offset < size) {
        const DWORD chunk = static_cast<DWORD>((std::min)(
            size - offset,
            static_cast<std::size_t>(
                (std::numeric_limits<DWORD>::max)())));
        DWORD written = 0;
        if (!WriteFile(
                handle,
                bytes + offset,
                chunk,
                &written,
                nullptr)) {
            if (failureError)
                *failureError = GetLastError();
            return false;
        }
        if (written == 0) {
            if (failureError)
                *failureError = ERROR_WRITE_FAULT;
            return false;
        }
        offset += written;
    }
    return true;
}

}

#include <windows.h>

#include <cerrno>
#include <cstddef>
#include <cwchar>
#include <limits>
#include <string>
#include <string_view>

namespace Strokora::Platform::Windows {

inline bool parseProcessId(
    std::wstring_view text,
    DWORD& processId) noexcept {
    if (text.empty())
        return false;
    const std::wstring owned(text);
    wchar_t* end = nullptr;
    errno = 0;
    const unsigned long value = std::wcstoul(
        owned.c_str(), &end, 10);
    if (errno != 0 || !end || end == owned.c_str() ||
        *end != L'\0' || value == 0 ||
        value > (std::numeric_limits<DWORD>::max)()) {
        return false;
    }
    processId = static_cast<DWORD>(value);
    return true;
}

inline std::wstring quoteCommandArgument(std::wstring_view argument) {
    std::wstring quoted(1, L'"');
    std::size_t backslashes = 0;
    for (const wchar_t character : argument) {
        if (character == L'\\') {
            ++backslashes;
            continue;
        }
        if (character == L'"') {
            quoted.append(backslashes * 2 + 1, L'\\');
            quoted.push_back(L'"');
            backslashes = 0;
            continue;
        }
        quoted.append(backslashes, L'\\');
        backslashes = 0;
        quoted.push_back(character);
    }
    quoted.append(backslashes * 2, L'\\');
    quoted.push_back(L'"');
    return quoted;
}

}

#include <windows.h>

#include <filesystem>
#include <string>
#include <vector>

namespace Strokora::Platform::Windows {

inline bool launchProcess(
    const std::filesystem::path& executable,
    const std::vector<std::wstring>& arguments,
    PROCESS_INFORMATION& process,
    DWORD& error) noexcept {
    process = {};
    error = ERROR_SUCCESS;
    try {
        std::wstring commandLine =
            quoteCommandArgument(executable.wstring());
        for (const std::wstring& argument : arguments) {
            commandLine.push_back(L' ');
            commandLine.append(quoteCommandArgument(argument));
        }
        commandLine.push_back(L'\0');

        const std::filesystem::path workingDirectory =
            executable.parent_path();
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        if (!CreateProcessW(
                executable.c_str(),
                commandLine.data(),
                nullptr,
                nullptr,
                FALSE,
                CREATE_UNICODE_ENVIRONMENT,
                nullptr,
                workingDirectory.c_str(),
                &startup,
                &process)) {
            error = GetLastError();
            return false;
        }
        if (!process.hProcess || !process.hThread) {
            error = ERROR_INVALID_HANDLE;
            if (process.hProcess) {
                TerminateProcess(process.hProcess, error);
                CloseHandle(process.hProcess);
            }
            if (process.hThread)
                CloseHandle(process.hThread);
            process = {};
            return false;
        }
        return true;
    } catch (...) {
        error = ERROR_NOT_ENOUGH_MEMORY;
        return false;
    }
}

}

#include <windows.h>

#include <cstdint>

namespace Strokora::Platform::Windows {

struct EmbeddedResourceView {
    const std::uint8_t* bytes = nullptr;
    DWORD size = 0;

    explicit operator bool() const noexcept {
        return bytes != nullptr && size != 0;
    }
};

inline EmbeddedResourceView loadRcDataResource(
        HMODULE module,
        WORD resourceId) noexcept {
    if (!module)
        return {};
    const HRSRC resource = FindResourceW(
        module,
        MAKEINTRESOURCEW(resourceId),
        RT_RCDATA);
    if (!resource)
        return {};
    const DWORD size = SizeofResource(module, resource);
    const HGLOBAL loaded = LoadResource(module, resource);
    const void* bytes = loaded ? LockResource(loaded) : nullptr;
    return bytes && size
        ? EmbeddedResourceView{
              static_cast<const std::uint8_t*>(bytes), size}
        : EmbeddedResourceView{};
}

}

#include <windows.h>
#include <tlhelp32.h>

#include <chrono>
#include <thread>
#include <utility>

namespace Strokora::Platform::Windows {

inline UniqueHandle createModuleSnapshot(DWORD processId) noexcept {
    using namespace std::chrono_literals;
    for (int attempt = 0; attempt < 5; ++attempt) {
        UniqueHandle snapshot(CreateToolhelp32Snapshot(
            TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32,
            processId));
        if (snapshot.isValid())
            return snapshot;
        if (GetLastError() != ERROR_BAD_LENGTH)
            break;
        std::this_thread::sleep_for(50ms);
    }
    return {};
}

template <typename Visitor>
bool visitProcessModules(
        DWORD processId,
        Visitor&& visitor) {
    UniqueHandle snapshot(createModuleSnapshot(processId));
    if (!snapshot.isValid())
        return false;

    MODULEENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (!Module32FirstW(snapshot.get(), &entry))
        return false;
    bool isVisitorComplete = false;
    do {
        if (!visitor(entry)) {
            isVisitorComplete = true;
            break;
        }
    } while (Module32NextW(snapshot.get(), &entry));
    return isVisitorComplete || GetLastError() == ERROR_NO_MORE_FILES;
}

}

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace Strokora::Platform::Windows {

enum class PeImageKind {
    Executable,
    DynamicLibrary,
};

enum class PeImageError {
    None,
    CannotOpen,
    TooSmall,
    InvalidDosHeader,
    HeadersOutOfRange,
    InvalidNtHeader,
    NotAmd64,
    WrongImageKind,
    NotPe32Plus,
};

inline PeImageError inspectAmd64PeIdentity(
    DWORD signature,
    const IMAGE_FILE_HEADER& fileHeader,
    WORD optionalMagic,
    PeImageKind expectedKind) noexcept {
    if (signature != IMAGE_NT_SIGNATURE)
        return PeImageError::InvalidNtHeader;
    if (fileHeader.Machine != IMAGE_FILE_MACHINE_AMD64)
        return PeImageError::NotAmd64;
    const bool isDll =
        (fileHeader.Characteristics & IMAGE_FILE_DLL) != 0;
    if (isDll != (expectedKind == PeImageKind::DynamicLibrary))
        return PeImageError::WrongImageKind;
    if (optionalMagic != IMAGE_NT_OPTIONAL_HDR64_MAGIC)
        return PeImageError::NotPe32Plus;
    return PeImageError::None;
}

inline PeImageError inspectAmd64PeImage(
    const std::uint8_t* bytes,
    std::size_t size,
    PeImageKind expectedKind) noexcept {
    if (!bytes || size < sizeof(IMAGE_DOS_HEADER))
        return PeImageError::TooSmall;

    IMAGE_DOS_HEADER dosHeader{};
    std::memcpy(&dosHeader, bytes, sizeof(dosHeader));
    if (dosHeader.e_magic != IMAGE_DOS_SIGNATURE ||
        dosHeader.e_lfanew <= 0) {
        return PeImageError::InvalidDosHeader;
    }

    const std::size_t ntOffset =
        static_cast<std::size_t>(dosHeader.e_lfanew);
    constexpr std::size_t ConNtPrefixBytes =
        sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER);
    if (ntOffset > size || size - ntOffset < ConNtPrefixBytes)
        return PeImageError::HeadersOutOfRange;

    DWORD signature = 0;
    IMAGE_FILE_HEADER fileHeader{};
    std::memcpy(&signature, bytes + ntOffset, sizeof(signature));
    std::memcpy(
        &fileHeader,
        bytes + ntOffset + sizeof(signature),
        sizeof(fileHeader));

    const std::size_t optionalOffset = ntOffset + ConNtPrefixBytes;
    if (fileHeader.SizeOfOptionalHeader <
            sizeof(IMAGE_OPTIONAL_HEADER64) ||
        optionalOffset > size ||
        size - optionalOffset < fileHeader.SizeOfOptionalHeader) {
        return PeImageError::HeadersOutOfRange;
    }

    WORD optionalMagic = 0;
    std::memcpy(
        &optionalMagic,
        bytes + optionalOffset,
        sizeof(optionalMagic));
    return inspectAmd64PeIdentity(
        signature, fileHeader, optionalMagic, expectedKind);
}

inline PeImageError inspectAmd64PeFile(
    const std::filesystem::path& path,
    PeImageKind expectedKind) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream)
        return PeImageError::CannotOpen;

    stream.seekg(0, std::ios::end);
    const std::streamoff end = stream.tellg();
    if (end < static_cast<std::streamoff>(sizeof(IMAGE_DOS_HEADER)))
        return PeImageError::TooSmall;
    const std::uint64_t fileSize = static_cast<std::uint64_t>(end);
    stream.seekg(0, std::ios::beg);

    IMAGE_DOS_HEADER dosHeader{};
    stream.read(
        reinterpret_cast<char*>(&dosHeader),
        sizeof(dosHeader));
    if (!stream || dosHeader.e_magic != IMAGE_DOS_SIGNATURE ||
        dosHeader.e_lfanew <= 0) {
        return PeImageError::InvalidDosHeader;
    }

    const std::uint64_t ntOffset =
        static_cast<std::uint64_t>(dosHeader.e_lfanew);
    constexpr std::uint64_t ConNtPrefixBytes =
        sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER);
    if (ntOffset > fileSize ||
        fileSize - ntOffset < ConNtPrefixBytes) {
        return PeImageError::HeadersOutOfRange;
    }

    stream.seekg(
        static_cast<std::streamoff>(ntOffset), std::ios::beg);
    DWORD signature = 0;
    IMAGE_FILE_HEADER fileHeader{};
    stream.read(reinterpret_cast<char*>(&signature), sizeof(signature));
    stream.read(
        reinterpret_cast<char*>(&fileHeader),
        sizeof(fileHeader));
    if (!stream)
        return PeImageError::HeadersOutOfRange;

    const std::uint64_t optionalOffset = ntOffset + ConNtPrefixBytes;
    if (fileHeader.SizeOfOptionalHeader <
            sizeof(IMAGE_OPTIONAL_HEADER64) ||
        optionalOffset > fileSize ||
        fileSize - optionalOffset < fileHeader.SizeOfOptionalHeader) {
        return PeImageError::HeadersOutOfRange;
    }

    WORD optionalMagic = 0;
    stream.read(
        reinterpret_cast<char*>(&optionalMagic),
        sizeof(optionalMagic));
    if (!stream)
        return PeImageError::HeadersOutOfRange;
    return inspectAmd64PeIdentity(
        signature, fileHeader, optionalMagic, expectedKind);
}

}

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace Strokora::Platform::Windows {

using Sha256Digest = std::array<std::uint8_t, 32>;

bool sha256(
    const std::uint8_t* bytes,
    std::size_t size,
    Sha256Digest& digest,
    std::string* error = nullptr);

bool sha256File(
    const std::wstring& path,
    Sha256Digest& digest,
    std::string* error = nullptr);

}

namespace Strokora::Platform::Windows {

constexpr bool isMouseCompatibilityInputMessage(UINT message) noexcept {
    switch (message) {
    case WM_MOUSEMOVE:
    case WM_NCMOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_RBUTTONDBLCLK:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_MBUTTONDBLCLK:
    case WM_XBUTTONDOWN:
    case WM_XBUTTONUP:
    case WM_XBUTTONDBLCLK:
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
        return true;
    default:
        return false;
    }
}

constexpr bool shouldBlockOverlayPointer(
        bool isLayerOverlay,
        bool isLayerDrawingThrough,
        bool isUnderCursor,
        bool isInteraction) noexcept {
    return (!isLayerOverlay || !isLayerDrawingThrough) &&
           (isUnderCursor || isInteraction);
}

enum class WindowCursorOwner {
    Game,
    ImGui,
};

constexpr WindowCursorOwner resolveWindowCursorOwner(
        bool isClickGuiVisible,
        bool isOverlayUnderCursor,
        bool isOverlayInteraction) noexcept {
    return isClickGuiVisible ||
            isOverlayUnderCursor ||
            isOverlayInteraction
        ? WindowCursorOwner::ImGui
        : WindowCursorOwner::Game;
}

constexpr bool shouldForwardMessageToImGui(
        bool isSetCursorMessage,
        WindowCursorOwner cursorOwner) noexcept {
    return !isSetCursorMessage ||
           cursorOwner == WindowCursorOwner::ImGui;
}

}

#include <atomic>
#include <cstdint>

namespace Strokora::Platform::Windows {

enum class WindowShutdownState : std::uint8_t {
    Idle,
    WindowThreadRunning,
    Complete,
};

class WindowShutdownCoordinator final {
public:
    bool tryBeginOnWindowThread() noexcept {
        WindowShutdownState expected = WindowShutdownState::Idle;
        return _state.compare_exchange_strong(
            expected,
            WindowShutdownState::WindowThreadRunning,
            std::memory_order_acq_rel,
            std::memory_order_acquire);
    }

    void completeOnWindowThread() noexcept {
        _state.store(
            WindowShutdownState::Complete,
            std::memory_order_release);
    }

    WindowShutdownState state() const noexcept {
        return _state.load(std::memory_order_acquire);
    }

    bool isComplete() const noexcept {
        return state() == WindowShutdownState::Complete;
    }

private:
    std::atomic<WindowShutdownState> _state{WindowShutdownState::Idle};
};

}

#include <windows.h>

#include <array>
#include <cstddef>
#include <cstdint>

namespace Strokora::Platform::Windows {

struct ImGuiWindowMessage {
    HWND window = nullptr;
    UINT message = 0;
    WPARAM wordParameter = 0;
    LPARAM longParameter = 0;
    std::uint16_t keyState = 0;
};

class ImGuiInputQueue final {
public:
    static constexpr std::size_t ConCapacity = 512;

    struct Batch {
        std::array<ImGuiWindowMessage, ConCapacity> messages{};
        std::size_t size = 0;
        bool didOverflow = false;
    };

    void push(const ImGuiWindowMessage& message) noexcept {
        AcquireSRWLockExclusive(&_lock);
        if (_size != 0 && isMousePosition(message.message) &&
            isMousePosition(_messages[_size - 1].message) &&
            _messages[_size - 1].window == message.window) {
            _messages[_size - 1] = message;
        } else {
            if (_size == ConCapacity) {
                _size = 0;
                _didOverflow = true;
            }
            _messages[_size++] = message;
        }
        ReleaseSRWLockExclusive(&_lock);
    }

    Batch drain() noexcept {
        Batch batch;
        AcquireSRWLockExclusive(&_lock);
        batch.size = _size;
        batch.didOverflow = _didOverflow;
        for (std::size_t index = 0; index < _size; ++index)
            batch.messages[index] = _messages[index];
        _size = 0;
        _didOverflow = false;
        ReleaseSRWLockExclusive(&_lock);
        return batch;
    }

    void reset() noexcept {
        AcquireSRWLockExclusive(&_lock);
        _size = 0;
        _didOverflow = false;
        ReleaseSRWLockExclusive(&_lock);
    }

private:
    static bool isMousePosition(UINT message) noexcept {
        return message == WM_MOUSEMOVE || message == WM_NCMOUSEMOVE;
    }

    SRWLOCK _lock = SRWLOCK_INIT;
    std::array<ImGuiWindowMessage, ConCapacity> _messages{};
    std::size_t _size = 0;
    bool _didOverflow = false;
};

}

#include <Windows.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>

namespace Strokora::Platform::Windows {

struct InputFrame {
    static constexpr std::size_t ConVirtualKeyCount = 256;

    std::array<std::uint8_t, ConVirtualKeyCount> isKeyDown{};
    std::array<std::uint8_t, ConVirtualKeyCount> isPressed{};

    int wheelDelta = 0;
    std::uint64_t sequence = 0;
};

struct FocusedButtonTransition {
    bool isPressed = false;
    bool isReleased = false;
};

class FocusedButtonTracker final {
public:
    [[nodiscard]] FocusedButtonTransition update(
        bool isForeground,
        bool isPhysicallyDown,
        std::uint64_t focusGeneration) noexcept {
        if (!_hasFocusGeneration ||
            _focusGeneration != focusGeneration) {
            clearState();
            _focusGeneration = focusGeneration;
            _hasFocusGeneration = true;
        }

        if (!isForeground) {
            clearState();
            return {};
        }

        if (!_wasForeground) {
            _wasForeground = true;
            _canArm = !isPhysicallyDown;
            return {};
        }

        if (!_canArm) {
            if (!isPhysicallyDown)
                _canArm = true;
            return {};
        }

        FocusedButtonTransition transition;
        transition.isPressed = isPhysicallyDown && !_isDown;
        transition.isReleased = !isPhysicallyDown && _isDown;
        _isDown = isPhysicallyDown;
        return transition;
    }

    void reset() noexcept {
        clearState();
        _focusGeneration = 0;
        _hasFocusGeneration = false;
    }

private:
    void clearState() noexcept {
        _wasForeground = false;
        _canArm = false;
        _isDown = false;
    }

    bool _wasForeground = false;
    bool _canArm = false;
    bool _isDown = false;
    std::uint64_t _focusGeneration = 0;
    bool _hasFocusGeneration = false;
};

class InputRouter final {
public:
    static constexpr std::size_t ConVirtualKeyCount =
        InputFrame::ConVirtualKeyCount;

    InputRouter() = default;
    InputRouter(const InputRouter&) = delete;
    InputRouter& operator=(const InputRouter&) = delete;

    void onWindowMessage(
        UINT message, WPARAM wordParameter, LPARAM longParameter) noexcept;

    void synchronizeFrame(bool isInputFocused) noexcept;

    [[nodiscard]] InputFrame snapshot() const noexcept;
    [[nodiscard]] bool isLiveDown(int virtualKey) const noexcept;
    [[nodiscard]] std::uint64_t frameSequence() const noexcept;

    void clearAllState() noexcept;

    void reset() noexcept;

private:
    static bool isValidVirtualKey(int virtualKey) noexcept;
    static int mouseVirtualKey(UINT message, WPARAM wordParameter) noexcept;

    bool isPhysicalDown(int virtualKey) const noexcept;
    void applyTransitionLocked(int virtualKey, bool isDown) noexcept;
    void clearKeyLocked(int virtualKey) noexcept;
    void clearMouseLocked() noexcept;
    void clearAllLocked(bool samplePhysicalInput = true) noexcept;

    mutable std::mutex _mutex;
    std::array<std::uint8_t, ConVirtualKeyCount> _isLiveDown{};
    std::array<std::uint8_t, ConVirtualKeyCount> _isPendingPressed{};
    std::array<std::uint8_t, ConVirtualKeyCount> _shouldSuppressUntilRelease{};
    int _pendingWheelDelta = 0;
    InputFrame _frame{};
    bool _wasInputFocused = false;
};

}

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace Strokora::Platform::Windows::Detours {

struct Binding {
    void** original = nullptr;
    void* target = nullptr;
    void* detour = nullptr;
    const char* label = nullptr;
};

enum class Phase : std::uint8_t {
    None,
    Validate,
    Begin,
    Attach,
    ThreadSnapshot,
    ThreadOpen,
    ThreadEnlist,
    Commit,
    Abort,
};

inline constexpr std::size_t ConNoFailedBinding =
    static_cast<std::size_t>(-1);

inline constexpr std::uint32_t ConMaximumTransactionAttempts = 3;

struct AttemptFailure {
    std::uint32_t attempt = 0;
    Phase phase = Phase::None;
    long errorCode = 0;
    std::size_t failedBinding = ConNoFailedBinding;
    std::uint32_t threadsEnlisted = 0;
    std::uint32_t threadsEnumerated = 0;
    std::uint32_t threadsSkipped = 0;
    std::uint32_t transientThreadFailures = 0;
    bool isAbortAttempted = false;
    long abortErrorCode = 0;
    bool isRetried = false;
};

struct AttachResult {
    bool isSuccess = false;
    Phase phase = Phase::None;
    long errorCode = 0;
    std::size_t failedBinding = ConNoFailedBinding;
    std::uint32_t attempts = 0;
    std::uint32_t threadsEnlisted = 0;
    std::uint32_t threadsSkipped = 0;

    std::uint32_t threadsEnumerated = 0;
    std::uint32_t transientThreadFailures = 0;

    std::array<
        AttemptFailure,
        ConMaximumTransactionAttempts> failureHistory{};
    std::uint32_t failureCount = 0;
};

AttachResult attachBatch(
    const std::vector<Binding>& bindings) noexcept;

Game::HookFailure summarizeFailure(
    const AttachResult& result,
    Game::HookFailureScope scope) noexcept;


const char* phaseName(Phase phase) noexcept;
std::string describeError(long errorCode);
std::string describeAttemptFailure(
    const AttemptFailure& failure);

}

#include <windows.h>
#include <d3d11.h>

namespace Strokora::Platform::Windows::Hooks {
    struct RuntimeViews;
    bool init(Game::HookFailure& failure, RuntimeViews runtime);
    bool tryGetCapturedDevice(
        HWND& window,
        ID3D11Device*& device) noexcept;
    void beginSetup();
    void endSetup();
    void rollbackStartup() noexcept;
    void beginShutdown() noexcept;
    bool shutdownRuntimeOnWindowThread(DWORD timeoutMs) noexcept;
    void releaseRuntimeResources() noexcept;
    void publishProcessDetach() noexcept;
    bool isShuttingDown();
    bool isGameWindowForeground() noexcept;
    std::uint64_t gameWindowFocusGeneration() noexcept;
    void waitForRuntimeHooksToDrain();
    bool subclassWindow() noexcept;
    void requestMainThreadTick();
}
