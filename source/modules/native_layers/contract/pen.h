#pragma once

#include <atomic>

namespace Strokora::Game::LayerPenInput {

inline std::atomic<bool> panelEnabled{true};
inline std::atomic<bool> penPointer{false};
inline bool passesThroughPanel() noexcept {
    return penPointer.load() && !panelEnabled.load();
}

}
