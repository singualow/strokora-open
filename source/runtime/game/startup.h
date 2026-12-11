#pragma once

#include "runtime/game/bindings/native.h"
#include "runtime/game/bindings/mono.h"

namespace Strokora::Game::Internal {

inline bool isStartupReady(void* gameImage) {
    struct Check {
        Bindings::NativeMethod method;
        bool expected;
    };
    constexpr Check ConChecks[]{
        {Bindings::NativeMethod::StartupMainThread, true},
        {Bindings::NativeMethod::StartupShuttingDown, false},
        {Bindings::NativeMethod::StartupInitialised, true},
    };
    for (const auto& check : ConChecks) {
        const auto& contract = Bindings::ConNativeMethods[
            static_cast<std::size_t>(check.method)];
        const auto resolved = Bindings::resolveMethod(gameImage, contract);
        bool value = false;
        if (!Bindings::readBoxedValue(
                Bindings::invokeBoundGetter(nullptr, resolved.method),
                &value, sizeof(value)) || value != check.expected) {
            return false;
        }
    }
    return true;
}

}
