#include "runtime/dispatch.h"
#include <algorithm>
#include <exception>
#include <stdexcept>
#include <utility>

namespace Strokora::Game::Internal {

SubscriptionToken HookBus::subscribe(
    Core::ModuleId owner,
    HookPoint point,
    HookPhase phase,
    int priority,
    Callback callback) {
    if (!callback || static_cast<std::size_t>(point) >= ConPointCount)
        return {};

    std::lock_guard<std::mutex> lock(_mutex);
    if ((_selectedHooks & hookBit(point)) == 0)
        throw std::logic_error(std::string("hook was not selected for this runtime: ") + hookPointName(point));
    Entry entry;
    entry.id = _nextId++;
    entry.owner = owner;
    entry.point = point;
    entry.priority = priority;
    entry.callback = std::move(callback);
    const std::uint64_t id = entry.id;

    auto& target = phase == HookPhase::Before
        ? _before[static_cast<std::size_t>(point)]
        : _after[static_cast<std::size_t>(point)];
    target.push_back(std::move(entry));
    std::stable_sort(
        target.begin(),
        target.end(),
        [](const Entry& left, const Entry& right) {
            if (left.priority != right.priority)
                return left.priority < right.priority;
            return left.id < right.id;
        });
    return {point, phase, id};
}

SubscriptionToken HookBus::subscribeCore(
    HookPoint point,
    HookPhase phase,
    int priority,
    Callback callback) {
    SubscriptionToken token = subscribe(
        Core::ModuleId{}, point, phase, priority, std::move(callback));
    if (!token)
        return token;

    std::lock_guard<std::mutex> lock(_mutex);
    auto& entries = phase == HookPhase::Before
        ? _before[static_cast<std::size_t>(point)]
        : _after[static_cast<std::size_t>(point)];
    const auto match = std::find_if(
        entries.begin(), entries.end(),
        [token](const Entry& entry) { return entry.id == token.id; });
    if (match != entries.end())
        match->isCore = true;
    return token;
}

bool HookBus::unsubscribe(SubscriptionToken token) {
    if (!token || static_cast<std::size_t>(token.point) >= ConPointCount)
        return false;
    std::lock_guard<std::mutex> lock(_mutex);
    auto& entries = token.phase == HookPhase::Before
        ? _before[static_cast<std::size_t>(token.point)]
        : _after[static_cast<std::size_t>(token.point)];
    const auto oldSize = entries.size();
    entries.erase(
        std::remove_if(
            entries.begin(), entries.end(),
            [token](const Entry& entry) {
                return entry.id == token.id;
            }),
        entries.end());
    return entries.size() != oldSize;
}

void HookBus::clear(Core::ModuleId owner) {
    std::lock_guard<std::mutex> lock(_mutex);
    const auto removeOwner = [owner](auto& entries) {
        entries.erase(
            std::remove_if(
                entries.begin(), entries.end(),
                [owner](const Entry& entry) {
                    return !entry.isCore && entry.owner == owner;
                }),
            entries.end());
    };
    for (auto& entries : _before)
        removeOwner(entries);
    for (auto& entries : _after)
        removeOwner(entries);
}

void HookBus::clear() {
    std::lock_guard<std::mutex> lock(_mutex);
    for (auto& entries : _before)
        entries.clear();
    for (auto& entries : _after)
        entries.clear();
}

HookMask HookBus::requiredHooks() const {
    std::lock_guard<std::mutex> lock(_mutex);
    HookMask mask = 0;
    for (std::size_t i = 0; i < ConPointCount; ++i)
        if (!_before[i].empty() || !_after[i].empty()) mask |= hookBit(static_cast<HookPoint>(i));
    return mask;
}

HookMask HookBus::ownerHooks(Core::ModuleId owner) const {
    std::lock_guard<std::mutex> lock(_mutex);
    HookMask mask = 0;
    const auto collect = [&](const auto& lists) {
        for (const auto& entries : lists)
            for (const auto& entry : entries)
                if (!entry.isCore && entry.owner == owner) mask |= hookBit(entry.point);
    };
    collect(_before);
    collect(_after);
    return mask;
}

void HookBus::sealHookSelection(HookMask selected) {
    std::lock_guard<std::mutex> lock(_mutex);
    _selectedHooks = selected & ConAllHookTargets;
}

void HookBus::setErrorHandler(ErrorHandler handler) {
    std::lock_guard<std::mutex> lock(_mutex);
    _errorHandler = std::move(handler);
}

void HookBus::setEnabledQuery(EnabledQuery query) {
    std::lock_guard<std::mutex> lock(_mutex);
    _enabledQuery = std::move(query);
}

void HookBus::waitForOwner(Core::ModuleId owner) {
    const std::size_t index = static_cast<std::size_t>(owner);
    if (index >= _ownerDispatches.size())
        return;
    std::unique_lock<std::mutex> lock(_mutex);
    _ownerDrained.wait(lock, [this, index] {
        return _ownerDispatches[index] == 0;
    });
}

void HookBus::dispatch(
    HookPoint point,
    HookPhase phase,
    HookInvocation& context) const noexcept {
    std::vector<Entry> callbacks;
    ErrorHandler errorHandler;
    EnabledQuery enabledQuery;
    try {
        std::lock_guard<std::mutex> lock(_mutex);
        if (static_cast<std::size_t>(point) >= ConPointCount)
            return;
        callbacks = phase == HookPhase::Before
            ? _before[static_cast<std::size_t>(point)]
            : _after[static_cast<std::size_t>(point)];
        errorHandler = _errorHandler;
        enabledQuery = _enabledQuery;
    } catch (...) {
        return;
    }

    for (const Entry& entry : callbacks) {
        std::size_t ownerIndex = Core::ConModuleCount;
        if (!entry.isCore) {
            ownerIndex = static_cast<std::size_t>(entry.owner);
            bool isEnabled = false;
            try {
                std::lock_guard<std::mutex> lock(_mutex);
                isEnabled = enabledQuery && enabledQuery(entry.owner);
                if (isEnabled && ownerIndex < _ownerDispatches.size())
                    ++_ownerDispatches[ownerIndex];
            } catch (...) {
                isEnabled = false;
            }
            if (!isEnabled || ownerIndex >= _ownerDispatches.size())
                continue;
        }

        std::string failure;
        try {
            entry.callback(context);
        } catch (const std::exception& error) {
            failure = error.what();
        } catch (...) {
            failure = "unknown hook callback exception";
        }

        if (!entry.isCore) {
            try {
                std::lock_guard<std::mutex> lock(_mutex);
                if (_ownerDispatches[ownerIndex] != 0)
                    --_ownerDispatches[ownerIndex];
                if (_ownerDispatches[ownerIndex] == 0)
                    _ownerDrained.notify_all();
            } catch (...) {}
        }
        if (!failure.empty() && errorHandler) {
            try {
                errorHandler({
                    point,
                    phase,
                    entry.owner,
                    std::move(failure)});
            } catch (...) {
            }
        }
    }
}

SubscriptionToken HookAccess::subscribe(
    HookPoint point,
    HookPhase phase,
    int priority,
    Callback callback) {
    return _bus
        ? _bus->subscribe(
              _owner, point, phase, priority, std::move(callback))
        : SubscriptionToken{};
}


}
