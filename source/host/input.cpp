#include "host/platform.h"

#include <limits>

namespace Strokora::Platform::Windows {
namespace {

constexpr int ConMouseVirtualKeys[] = {
    VK_LBUTTON,
    VK_RBUTTON,
    VK_MBUTTON,
    VK_XBUTTON1,
    VK_XBUTTON2,
};

int saturatingAdd(int left, int right) noexcept {
    if (right > 0 && left > (std::numeric_limits<int>::max)() - right)
        return (std::numeric_limits<int>::max)();
    if (right < 0 && left < (std::numeric_limits<int>::min)() - right)
        return (std::numeric_limits<int>::min)();
    return left + right;
}

bool isKeyDownMessage(UINT message) noexcept {
    switch (message) {
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONDBLCLK:
        case WM_MBUTTONDOWN:
        case WM_MBUTTONDBLCLK:
        case WM_XBUTTONDOWN:
        case WM_XBUTTONDBLCLK:
            return true;
        default:
            return false;
    }
}

bool isKeyUpMessage(UINT message) noexcept {
    switch (message) {
        case WM_KEYUP:
        case WM_SYSKEYUP:
        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
        case WM_MBUTTONUP:
        case WM_XBUTTONUP:
            return true;
        default:
            return false;
    }
}

}

void InputRouter::onWindowMessage(
    UINT message, WPARAM wordParameter, LPARAM) noexcept {
    std::lock_guard<std::mutex> lock(_mutex);

    if (message == WM_MOUSEWHEEL) {
        const int delta =
            static_cast<int>(static_cast<short>(HIWORD(wordParameter)));
        _pendingWheelDelta =
            saturatingAdd(_pendingWheelDelta, delta);
        return;
    }
    if (message == WM_KILLFOCUS || message == WM_SETFOCUS || message == WM_ACTIVATEAPP) {
        clearAllLocked();
        _wasInputFocused = false;
        return;
    }
    if (message == WM_CANCELMODE ||
        message == WM_CAPTURECHANGED) {
        clearMouseLocked();
        return;
    }

    if (!isKeyDownMessage(message) && !isKeyUpMessage(message))
        return;

    const int virtualKey = mouseVirtualKey(message, wordParameter);
    const int resolvedKey =
        virtualKey >= 0 ? virtualKey : static_cast<int>(wordParameter);
    if (!isValidVirtualKey(resolvedKey))
        return;

    const std::size_t index =
        static_cast<std::size_t>(resolvedKey);
    const bool isDown = isKeyDownMessage(message);

    if (_shouldSuppressUntilRelease[index] != 0) {
        if (!isDown) {
            _shouldSuppressUntilRelease[index] = 0;
            applyTransitionLocked(resolvedKey, false);
        }
        return;
    }

    applyTransitionLocked(resolvedKey, isDown);
}

void InputRouter::synchronizeFrame(bool isInputFocused) noexcept {
    std::lock_guard<std::mutex> lock(_mutex);

    if (!isInputFocused) {
        clearAllLocked(_wasInputFocused);
        _wasInputFocused = false;
        ++_frame.sequence;
        return;
    }

    if (!_wasInputFocused) {
        clearAllLocked();
        _wasInputFocused = true;
        ++_frame.sequence;
        return;
    }

    for (int virtualKey = 1;
         virtualKey < static_cast<int>(ConVirtualKeyCount);
         ++virtualKey) {
        const std::size_t index =
            static_cast<std::size_t>(virtualKey);
        const bool isDown = isPhysicalDown(virtualKey);

        if (_shouldSuppressUntilRelease[index] != 0) {
            if (!isDown)
                _shouldSuppressUntilRelease[index] = 0;
            _isLiveDown[index] = 0;
            continue;
        }

        applyTransitionLocked(virtualKey, isDown);
    }

    _frame.isKeyDown = _isLiveDown;
    _frame.isPressed = _isPendingPressed;
    _frame.wheelDelta = _pendingWheelDelta;
    ++_frame.sequence;

    _isPendingPressed.fill(0);
    _pendingWheelDelta = 0;
}

InputFrame InputRouter::snapshot() const noexcept {
    std::lock_guard<std::mutex> lock(_mutex);
    return _frame;
}

bool InputRouter::isLiveDown(int virtualKey) const noexcept {
    if (!isValidVirtualKey(virtualKey))
        return false;
    std::lock_guard<std::mutex> lock(_mutex);
    return _isLiveDown[static_cast<std::size_t>(virtualKey)] != 0;
}

std::uint64_t InputRouter::frameSequence() const noexcept {
    std::lock_guard<std::mutex> lock(_mutex);
    return _frame.sequence;
}

void InputRouter::clearAllState() noexcept {
    std::lock_guard<std::mutex> lock(_mutex);
    clearAllLocked();
}

void InputRouter::reset() noexcept {
    std::lock_guard<std::mutex> lock(_mutex);
    _isLiveDown.fill(0);
    _isPendingPressed.fill(0);
    _shouldSuppressUntilRelease.fill(0);
    _pendingWheelDelta = 0;
    _frame = InputFrame{};
    _wasInputFocused = false;
}

bool InputRouter::isValidVirtualKey(int virtualKey) noexcept {
    return virtualKey >= 0 &&
           virtualKey < static_cast<int>(ConVirtualKeyCount);
}

int InputRouter::mouseVirtualKey(
    UINT message, WPARAM wordParameter) noexcept {
    switch (message) {
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_LBUTTONDBLCLK:
            return VK_LBUTTON;
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
        case WM_RBUTTONDBLCLK:
            return VK_RBUTTON;
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP:
        case WM_MBUTTONDBLCLK:
            return VK_MBUTTON;
        case WM_XBUTTONDOWN:
        case WM_XBUTTONUP:
        case WM_XBUTTONDBLCLK:
            return HIWORD(wordParameter) == XBUTTON1
                ? VK_XBUTTON1
                : VK_XBUTTON2;
        default:
            return -1;
    }
}

bool InputRouter::isPhysicalDown(int virtualKey) const noexcept {
    return (GetAsyncKeyState(virtualKey) & 0x8000) != 0;
}

void InputRouter::applyTransitionLocked(
    int virtualKey, bool isDown) noexcept {
    const std::size_t index =
        static_cast<std::size_t>(virtualKey);
    const bool isPreviouslyDown = _isLiveDown[index] != 0;
    if (isPreviouslyDown == isDown)
        return;

    _isLiveDown[index] = isDown ? 1 : 0;
    if (isDown)
        _isPendingPressed[index] = 1;
}

void InputRouter::clearKeyLocked(int virtualKey) noexcept {
    if (!isValidVirtualKey(virtualKey))
        return;

    const std::size_t index =
        static_cast<std::size_t>(virtualKey);
    const bool isDown = isPhysicalDown(virtualKey);

    _isLiveDown[index] = 0;
    _isPendingPressed[index] = 0;
    _frame.isKeyDown[index] = 0;
    _frame.isPressed[index] = 0;
    _shouldSuppressUntilRelease[index] = isDown ? 1 : 0;
}

void InputRouter::clearAllLocked(bool samplePhysicalInput) noexcept {
    if (samplePhysicalInput) {
        for (int virtualKey = 0;
             virtualKey < static_cast<int>(ConVirtualKeyCount);
             ++virtualKey) {
            clearKeyLocked(virtualKey);
        }
    } else {
        _isLiveDown.fill(0);
        _isPendingPressed.fill(0);
        _frame.isKeyDown.fill(0);
        _frame.isPressed.fill(0);
    }

    _pendingWheelDelta = 0;
    _frame.wheelDelta = 0;
}

void InputRouter::clearMouseLocked() noexcept {
    for (const int virtualKey : ConMouseVirtualKeys)
        clearKeyLocked(virtualKey);

    _pendingWheelDelta = 0;
    _frame.wheelDelta = 0;
}

}
