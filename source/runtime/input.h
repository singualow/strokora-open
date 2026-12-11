#pragma once

#include "runtime/game/contract/input.h"
#include <atomic>
#include <cstdint>
#include <memory>

namespace Strokora::Game::Internal {

class InputService final : public Capabilities::Input {
public:
    InputService();
    ~InputService() override;
    void onWindowMessage(
        std::uint32_t message,
        std::uintptr_t wordParameter,
        std::intptr_t longParameter);
    void publishFrame(bool isInputFocused);
    void clearAllState() noexcept;
    void reset() noexcept;
    void maskModuleInput(bool isMasked) noexcept;

    Capabilities::InputFrame snapshot() const noexcept override;
    bool isLiveDown(int key) const noexcept override;
    std::uint64_t frameSequence() const noexcept override;

private:
    class Impl;
    std::unique_ptr<Impl> _impl;
    std::atomic<bool> _isMasked{false};
};

}
