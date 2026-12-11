#pragma once

#include "runtime/failure.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace Strokora::Diagnostics {

enum class ProductionEvent {
    RuntimeStarting,
    HooksInstalled,
    RuntimeReady,
    FatalError,
    RuntimeStopped,
};

void init();
void shutdown();
template <typename... Arguments>
inline void log(const char*, Arguments&&...) noexcept {
}
void productionEvent(ProductionEvent event) noexcept;
void hookFailure(const Game::HookFailure& failure) noexcept;
const std::filesystem::path& runtimeDirectory() noexcept;

}
