#include "runtime/input.h"
#include "host/platform.h"

namespace Strokora::Game::Internal {

class InputService::Impl final {
public:
    Platform::Windows::InputRouter router;
};

InputService::InputService() : _impl(std::make_unique<Impl>()) {}
InputService::~InputService() = default;

void InputService::onWindowMessage(
    std::uint32_t message,
    std::uintptr_t wordParameter,
    std::intptr_t longParameter) {
    _impl->router.onWindowMessage(
        static_cast<UINT>(message),
        static_cast<WPARAM>(wordParameter),
        static_cast<LPARAM>(longParameter));
}

void InputService::publishFrame(bool isInputFocused) {
    _isMasked.store(false, std::memory_order_release);
    _impl->router.synchronizeFrame(isInputFocused);
}

void InputService::maskModuleInput(bool isMasked) noexcept {
    _isMasked.store(isMasked, std::memory_order_release);
}

void InputService::clearAllState() noexcept {
    _impl->router.clearAllState();
}

void InputService::reset() noexcept {
    _isMasked.store(false, std::memory_order_release);
    _impl->router.reset();
}

Capabilities::InputFrame InputService::snapshot() const noexcept {
    const auto source = _impl->router.snapshot();
    Capabilities::InputFrame result;
    result.isKeyDown = source.isKeyDown;
    result.isPressed = source.isPressed;
    result.wheelDelta = source.wheelDelta;
    result.sequence = source.sequence;
    if (_isMasked.load(std::memory_order_acquire)) {
        result.isKeyDown.fill(0);
        result.isPressed.fill(0);
        result.wheelDelta = 0;
    }
    return result;
}

bool InputService::isLiveDown(int key) const noexcept {
    return !_isMasked.load(std::memory_order_acquire) && _impl->router.isLiveDown(key);
}

std::uint64_t InputService::frameSequence() const noexcept {
    return _impl->router.frameSequence();
}


}
