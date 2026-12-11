#pragma once

#include "runtime/contract/lifecycle.h"
#include "runtime/failure.h"
#include "runtime/game/contract/hooks.h"

#include <array>
#include <functional>

namespace Strokora::Game::Internal {

struct HookTargetResolution {
    void* address = nullptr;
    HookFailureReason failure = HookFailureReason::TargetMissing;
};
using HookTargetResolver = std::function<HookTargetResolution(Events::HookPoint)>;

class HookTargetPlan final {
public:
    explicit HookTargetPlan(HookTargetResolver resolver) : _resolver(std::move(resolver)) {}

    HookTargetResolution resolve(Events::HookPoint point) {
        const auto index = static_cast<std::size_t>(point);
        if (index >= ConHookTargetCount) return {};
        if ((_resolved & hookBit(point)) == 0) {
            _targets[index] = _resolver ? _resolver(point) : HookTargetResolution{};
            _resolved |= hookBit(point);
        }
        return _targets[index];
    }

    Core::Result require(HookMask requested) {
        if ((requested & ~ConAllHookTargets) != 0) return Core::Result::failure("unknown hook requirement");
        std::string missing;
        for (std::size_t i = 0; i < ConHookTargetCount; ++i) {
            const auto point = static_cast<Events::HookPoint>(i);
            if ((requested & hookBit(point)) == 0) continue;
            const auto target = resolve(point);
            if (target.address) continue;
            if (!missing.empty()) missing += ", ";
            missing += Events::hookPointName(point);
            missing += target.failure == HookFailureReason::SignatureMismatch ? " (signature mismatch)" : " (missing)";
        }
        return missing.empty() ? Core::Result::ok() : Core::Result::failure("Hook requirements unavailable: " + missing);
    }

private:
    HookTargetResolver _resolver;
    std::array<HookTargetResolution, ConHookTargetCount> _targets{};
    HookMask _resolved = 0;
};

}
