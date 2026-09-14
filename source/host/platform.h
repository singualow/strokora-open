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
