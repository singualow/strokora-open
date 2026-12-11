#include "runtime/game/hooks.h"
#include "runtime/runtime.h"
#include "modules/sketchbook_layers/contract.h"
#include "modules/ending_guard/contract.h"
#include "modules/virtual_layers/contract.h"
#include "host/platform.h"
#include <type_traits>

#include <algorithm>
#include <array>
#include <atomic>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace Strokora::Game::Internal {

using namespace Events;
namespace {

std::atomic<HookRegistry*> activeRegistry{nullptr};
thread_local HookRegistry* shutdownUndoRegistry = nullptr;

class ShutdownUndoScope final {
public:
    explicit ShutdownUndoScope(HookRegistry& registry) noexcept
        : _previous(std::exchange(shutdownUndoRegistry, &registry)) {}
    ~ShutdownUndoScope() { shutdownUndoRegistry = _previous; }
    ShutdownUndoScope(const ShutdownUndoScope&) = delete;
    ShutdownUndoScope& operator=(const ShutdownUndoScope&) = delete;

private:
    HookRegistry* _previous;
};

template <typename TContext, typename TOriginalCall>
void dispatchHook(
    HookBus& bus,
    TContext& context,
    TOriginalCall&& callOriginal) {
    const auto invokeOriginal = [&] {
        if constexpr (std::is_void_v<std::invoke_result_t<TOriginalCall&>>) {
            callOriginal();
            context.recordOriginalCalled();
        } else {
            context.recordOriginalResult(callOriginal());
        }
    };
    {
        bus.dispatchBefore(context);
        if (context.shouldCallOriginal()) {
            invokeOriginal();
        }
        bus.dispatchAfter(context);
    }
}

void dispatchDrawingUpdate(HookBus& bus, DrawUpdateContext& context, void (*original)(void*)) {
    __try {
        bus.dispatchBefore(context);
        if (context.shouldCallOriginal() && original) {
            original(context.drawModule.get());
            context.recordOriginalCalled();
        }
        bus.dispatchAfter(context);
    } __finally {
        context.finish(!AbnormalTermination());
    }
}

}

class HookRegistry::DispatchScope {
public:
    explicit DispatchScope(HookRegistry* registry, bool isUndoAdd = false) noexcept
        : _registry(registry) {
        const bool isShutdownUndo =
            isUndoAdd && registry == shutdownUndoRegistry;
        if (!_registry ||
            (_registry->_isShuttingDown.load(
                std::memory_order_acquire) && !isShutdownUndo)) {
            return;
        }

        _registry->_activeDispatches.fetch_add(
            1, std::memory_order_acq_rel);
        if (_registry->_isShuttingDown.load(
                std::memory_order_acquire) && !isShutdownUndo) {
            HookRegistry::notifyDispatchEnded(*_registry);
            return;
        }
        _isDispatch = true;
    }

    ~DispatchScope() {
        if (_isDispatch && _registry)
            HookRegistry::notifyDispatchEnded(*_registry);
    }

    explicit operator bool() const noexcept {
        return _isDispatch;
    }

private:
    HookRegistry* _registry = nullptr;
    bool _isDispatch = false;
};

HookRegistry::HookRegistry(HookBus& bus) : _bus(bus) {}

bool HookRegistry::install(
    const HookTargetResolver& resolver,
    HookRegistryCallbacks callbacks, HookMask requested) {
    _callbacks = std::move(callbacks);
    if ((requested & ~ConAllHookTargets) != 0) {
        std::lock_guard<std::mutex> lock(_statusMutex);
        _status.isDisabled = true;
        _status.failure.location = HookFailureLocation::Bindings;
        _status.failure.reason = HookFailureReason::InvalidBinding;
        return false;
    }
    requested |= hookBit(HookPoint::AppQuit);
    if (!resolver) {
        std::lock_guard<std::mutex> lock(_statusMutex);
        _status.isDisabled = true;
        _status.failure.location = HookFailureLocation::Registry;
        _status.failure.reason = HookFailureReason::ResolverMissing;
        return false;
    }

    HookRegistry* expected = nullptr;
    if (!activeRegistry.compare_exchange_strong(
            expected, this, std::memory_order_acq_rel) &&
        expected != this) {
        report("Game runtime hook registry already has an owner");
        std::lock_guard<std::mutex> lock(_statusMutex);
        _status.isDisabled = true;
        _status.failure.location = HookFailureLocation::Registry;
        _status.failure.reason = HookFailureReason::RegistryOwned;
        return false;
    }

    constexpr std::size_t ConBusinessHookCount =
        static_cast<std::size_t>(HookPoint::AppQuit);
    _isShuttingDown.store(false, std::memory_order_release);
    _isBusinessDisabled.store(false, std::memory_order_release);
    _isQuitEntered.store(false, std::memory_order_release);
    _activeDispatches.store(0, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(_statusMutex);
        _status = {};
        _status.expectedBusinessHooks = 0;
        for (std::size_t i = 0; i < ConBusinessHookCount; ++i)
            if ((requested & hookBit(static_cast<HookPoint>(i))) != 0) ++_status.expectedBusinessHooks;
    }

    struct BusinessHookSpec {
        HookPoint point;
        void* detour;
        void** original;
        void* target = nullptr;
    };
    std::array<BusinessHookSpec, ConBusinessHookCount> hooks{{
        {HookPoint::MinPlayers,
         reinterpret_cast<void*>(&detourMinPlayers),
         reinterpret_cast<void**>(&_originalMinPlayers)},
        {HookPoint::PersistentIntSet,
         reinterpret_cast<void*>(&detourPersistentIntSet),
         reinterpret_cast<void**>(&_originalPersistentIntSet)},
        {HookPoint::GameShortcutInput,
         reinterpret_cast<void*>(&detourGameShortcutInput),
         reinterpret_cast<void**>(&_originalGameShortcutInput)},
        {HookPoint::TryAddPoint,
         reinterpret_cast<void*>(&detourTryAddPoint),
         reinterpret_cast<void**>(&_originalAddPoint)},
        {HookPoint::CreateNewLine,
         reinterpret_cast<void*>(&detourCreateNewLine),
         reinterpret_cast<void**>(&_originalCreateNewLine)},
        {HookPoint::CreateNewFill,
         reinterpret_cast<void*>(&detourCreateNewFill),
         reinterpret_cast<void**>(&_originalCreateNewFill)},
        {HookPoint::FinishLine,
         reinterpret_cast<void*>(&detourFinishLine),
         reinterpret_cast<void**>(&_originalFinishLine)},
        {HookPoint::FinishDrawable,
         reinterpret_cast<void*>(&detourFinishDrawable),
         reinterpret_cast<void**>(&_originalFinishDrawable)},
        {HookPoint::ExecuteClear,
         reinterpret_cast<void*>(&detourExecuteClear),
         reinterpret_cast<void**>(&_originalExecuteClear)},
        {HookPoint::UndoAdd,
         reinterpret_cast<void*>(&detourUndoAdd),
         reinterpret_cast<void**>(&_originalUndoAdd)},
        {HookPoint::DrawUndo,
         reinterpret_cast<void*>(&detourDrawUndo),
         reinterpret_cast<void**>(&_originalDrawUndo)},
        {HookPoint::DrawRedo,
         reinterpret_cast<void*>(&detourDrawRedo),
         reinterpret_cast<void**>(&_originalDrawRedo)},
        {HookPoint::ScrollBrushUpdate,
         reinterpret_cast<void*>(&detourScrollBrushUpdate),
         reinterpret_cast<void**>(&_originalScrollBrushUpdate)},
        {HookPoint::PaletteUpdate,
         reinterpret_cast<void*>(&detourPaletteUpdate),
         reinterpret_cast<void**>(&_originalPaletteUpdate)},
        {HookPoint::ActivateTool,
         reinterpret_cast<void*>(&detourActivateTool),
         reinterpret_cast<void**>(&_originalActivateTool)},
        {HookPoint::ShapeUpdate,
         reinterpret_cast<void*>(&detourShapeUpdate),
         reinterpret_cast<void**>(&_originalShapeUpdate)},
        {HookPoint::LineIntersectsItself,
         reinterpret_cast<void*>(&detourLineIntersectsItself),
         reinterpret_cast<void**>(&_originalIntersects)},
        {HookPoint::ScissorPointerEnter,
         reinterpret_cast<void*>(&detourScissorPointerEnter),
         reinterpret_cast<void**>(&_originalScissorPointerEnter)},
        {HookPoint::LoadBlockedLines,
         reinterpret_cast<void*>(&detourLoadBlockedLines),
         reinterpret_cast<void**>(&_originalLoadBlockedLines)},
        {HookPoint::GetPrimaryDown,
         reinterpret_cast<void*>(&detourGetPrimaryDown),
         reinterpret_cast<void**>(&_originalGetPrimaryDown)},
        {HookPoint::GetAnyPressure,
         reinterpret_cast<void*>(&detourGetAnyPressure),
         reinterpret_cast<void**>(&_originalGetAnyPressure)},
        {HookPoint::ChainCanDraw,
         reinterpret_cast<void*>(&detourChainCanDraw),
         reinterpret_cast<void**>(&_originalChainCanDraw)},
        {HookPoint::DrawCanDraw,
         reinterpret_cast<void*>(&detourDrawCanDraw),
         reinterpret_cast<void**>(&_originalDrawCanDraw)},
        {HookPoint::LayerPreventDraw,
         reinterpret_cast<void*>(&detourLayerPreventDraw),
         reinterpret_cast<void**>(&_originalLayerPreventDraw)},
        {HookPoint::GetOwnedDrawables,
         reinterpret_cast<void*>(&detourGetOwnedDrawables),
         reinterpret_cast<void**>(&_originalGetOwnedDrawables)},
        {HookPoint::GetLayerOwnedDrawables,
         reinterpret_cast<void*>(&detourGetLayerOwnedDrawables),
         reinterpret_cast<void**>(
             &_originalGetLayerOwnedDrawables)},

        {HookPoint::BuildDrawing,
         reinterpret_cast<void*>(&detourBuildDrawing),
         reinterpret_cast<void**>(&_originalBuildDrawing)},
        {HookPoint::SubmitChainDrawing,
         reinterpret_cast<void*>(&detourSubmitChainDrawing),
         reinterpret_cast<void**>(
             &_originalSubmitChainDrawing)},


        {HookPoint::DrawWorldCoords,
         reinterpret_cast<void*>(&detourDrawWorldCoords),
         reinterpret_cast<void**>(&_originalDrawWorldCoords)},
        {HookPoint::LobbyPlayerNameSet,
         reinterpret_cast<void*>(&detourLobbyPlayerNameSet),
         reinterpret_cast<void**>(
             &_originalLobbyPlayerNameSet)},
        {HookPoint::PlayerListNameSet,
         reinterpret_cast<void*>(&detourPlayerListNameSet),
         reinterpret_cast<void**>(
             &_originalPlayerListNameSet)},
        {HookPoint::PlayerAvatarHeadInit,
         reinterpret_cast<void*>(&detourPlayerAvatarHeadInit),
         reinterpret_cast<void**>(
             &_originalPlayerAvatarHeadInit)},
        {HookPoint::LobbyChatAddText,
         reinterpret_cast<void*>(&detourLobbyChatAddText),
         reinterpret_cast<void**>(
             &_originalLobbyChatAddText)},
        {HookPoint::DrawUpdate,
         reinterpret_cast<void*>(&detourDrawUpdate),
         reinterpret_cast<void**>(&_originalDrawUpdate)},
        {HookPoint::FillSelectedColor,
         reinterpret_cast<void*>(&detourFillSelectedColor),
         reinterpret_cast<void**>(&_originalFillSelectedColor)},
        {HookPoint::SendDrawingMessage,
         reinterpret_cast<void*>(&detourSendDrawingMessage),
         reinterpret_cast<void**>(&_originalSendDrawingMessage)},

        {HookPoint::BuildLobbyDrawing, reinterpret_cast<void*>(&detourBuildLobbyDrawing), reinterpret_cast<void**>(&_originalBuildLobbyDrawing)},
        {HookPoint::GamePaused, reinterpret_cast<void*>(&detourGamePaused), reinterpret_cast<void**>(&_originalGamePaused)},
        {HookPoint::DrawSurfaceHit, reinterpret_cast<void*>(&detourDrawSurfaceHit), reinterpret_cast<void**>(&_originalDrawSurfaceHit)},
        {HookPoint::SaveSketchbook,
         reinterpret_cast<void*>(&detourSaveSketchbook),
         reinterpret_cast<void**>(&_originalSaveSketchbook)},
        {HookPoint::EndingAccolades,
         reinterpret_cast<void*>(&detourEndingAccolades),
         reinterpret_cast<void**>(&_originalEndingAccolades)},
        {HookPoint::SyncCanDraw,
         reinterpret_cast<void*>(&detourSyncCanDraw),
         reinterpret_cast<void**>(&_originalSyncCanDraw)},
        {HookPoint::BuildSyncDrawing,
         reinterpret_cast<void*>(&detourBuildSyncDrawing),
         reinterpret_cast<void**>(&_originalBuildSyncDrawing)},
        {HookPoint::ReceiveSyncLine,
         reinterpret_cast<void*>(&detourReceiveSyncLine),
         reinterpret_cast<void**>(&_originalReceiveSyncLine)},
        {HookPoint::EraseDrawable,
         reinterpret_cast<void*>(&detourEraseDrawable),
         reinterpret_cast<void**>(&_originalEraseDrawable)},
        {HookPoint::BeginVirtualSubmission, reinterpret_cast<void*>(&detourBoardOutput<HookPoint::BeginVirtualSubmission>), reinterpret_cast<void**>(&_originalBoardOutput[0])},
        {HookPoint::SketchSave, reinterpret_cast<void*>(&detourBoardOutput<HookPoint::SketchSave>), reinterpret_cast<void**>(&_originalBoardOutput[1])},
        {HookPoint::SketchDuplicate, reinterpret_cast<void*>(&detourBoardOutput<HookPoint::SketchDuplicate>), reinterpret_cast<void**>(&_originalBoardOutput[2])},
        {HookPoint::SketchSaveExit, reinterpret_cast<void*>(&detourBoardOutput<HookPoint::SketchSaveExit>), reinterpret_cast<void**>(&_originalBoardOutput[3])},
        {HookPoint::BeginComicSubmission, reinterpret_cast<void*>(&detourBoardOutput<HookPoint::BeginComicSubmission>), reinterpret_cast<void**>(&_originalBoardOutput[4])},
        {HookPoint::BuildComicDrawing, reinterpret_cast<void*>(&detourBuildComicDrawing), reinterpret_cast<void**>(&_originalBuildComicDrawing)},
        {HookPoint::SketchFileSaved, reinterpret_cast<void*>(&detourSketchFileSaved), reinterpret_cast<void**>(&_originalSketchFileSaved)},
        {HookPoint::RepairDrawingLines, reinterpret_cast<void*>(&detourRepairDrawingLines), reinterpret_cast<void**>(&_originalRepairDrawingLines)},
        {HookPoint::MultiEraserUpdate, reinterpret_cast<void*>(&detourMultiEraserUpdate),
         reinterpret_cast<void**>(&_originalMultiEraserUpdate)},
        {HookPoint::MultiEraserActivate, reinterpret_cast<void*>(&detourMultiEraserActivate),
         reinterpret_cast<void**>(&_originalMultiEraserActivate)},
        {HookPoint::FillPointerEnter, reinterpret_cast<void*>(&detourFillPointerEnter),
         reinterpret_cast<void**>(&_originalFillPointerEnter)},
        {HookPoint::ComicActivateTool, reinterpret_cast<void*>(&detourComicActivateTool),
         reinterpret_cast<void**>(&_originalComicActivateTool)},
        {HookPoint::FinishShape, reinterpret_cast<void*>(&detourFinishShape),
         reinterpret_cast<void**>(&_originalFinishShape)},
    }};

    bool isAllTargetsReady = true;
    HookFailure missing;
    missing.location = HookFailureLocation::GameHook;
    missing.reason = HookFailureReason::TargetMissing;
    static_assert(static_cast<unsigned>(HookPoint::AppQuit) < 64,
        "Missing-target mask must cover every game entry");
    const auto reject = [&](HookPoint point, HookFailureReason reason) {
        if (!(missing.missingTargetMask | missing.signatureMismatchMask)) missing.point = point;
        const auto bit = std::uint64_t{1} << static_cast<unsigned>(point);
        if (reason == HookFailureReason::SignatureMismatch) {
            missing.signatureMismatchMask |= bit;
            missing.reason = reason;
        } else {
            missing.missingTargetMask |= bit;
        }
    };
    for (BusinessHookSpec& hook : hooks) {
        *hook.original = nullptr;
        if ((requested & hookBit(hook.point)) == 0) continue;
        const auto resolved = resolver(hook.point);
        hook.target = resolved.address;
        if (hook.target)
            continue;

        const char* label = hookPointName(hook.point);
        reject(hook.point, resolved.failure);
        report(
            std::string("Game runtime hook target unavailable: ") +
            (label ? label : "unknown"));
        isAllTargetsReady = false;
    }

    _originalAppQuit = nullptr;
    const auto shutdown = resolver(HookPoint::AppQuit);
    void* shutdownTarget = shutdown.address;
    if (!shutdownTarget) {
        report("Game runtime shutdown hook target unavailable: AppQuit");
        reject(HookPoint::AppQuit, shutdown.failure);
    }

    if (!isAllTargetsReady || !shutdownTarget) {
        {
            std::lock_guard<std::mutex> lock(_statusMutex);
            _status.isDisabled = true;
            _status.failure = missing;
        }
        const auto current = status();
        std::ostringstream summary;
        summary << "Game runtime hook summary: "
                << current.installedBusinessHooks << '/'
                << current.expectedBusinessHooks
                << ", shutdown=unavailable";
        report(summary.str());
        return false;
    }

    namespace DetourBackend = Strokora::Platform::Windows::Detours;
    std::vector<DetourBackend::Binding> bindings;
    std::vector<HookPoint> bindingPoints;
    bindings.reserve(ConBusinessHookCount + 1);
    for (BusinessHookSpec& hook : hooks) {
        if ((requested & hookBit(hook.point)) == 0) continue;
        bindings.push_back({
            hook.original,
            hook.target,
            hook.detour,
            hookPointName(hook.point)});
        bindingPoints.push_back(hook.point);
    }
    bindings.push_back({
        reinterpret_cast<void**>(&_originalAppQuit),
        shutdownTarget,
        reinterpret_cast<void*>(&detourAppQuit),
        "AppQuit"});
    bindingPoints.push_back(HookPoint::AppQuit);

    const DetourBackend::AttachResult activationResult =
        DetourBackend::attachBatch(bindings);
    if (!activationResult.isSuccess) {
        HookFailure failure = DetourBackend::summarizeFailure(
            activationResult, HookFailureScope::Core);
        std::size_t failed = activationResult.failedBinding;
        const auto count = (std::min)(static_cast<std::size_t>(activationResult.failureCount),
            activationResult.failureHistory.size());
        if (failed >= bindings.size() && count)
            failed = activationResult.failureHistory[count - 1].failedBinding;
        if (failed < bindings.size()) {
            failure.location = HookFailureLocation::GameHook;
            failure.point = bindingPoints[failed];
        }
        std::lock_guard<std::mutex> lock(_statusMutex);
        _status.failure = failure;
    }
    try {
        const std::size_t failureCount = (std::min)(
            static_cast<std::size_t>(activationResult.failureCount),
            activationResult.failureHistory.size());
        for (std::size_t failureIndex = 0;
             failureIndex < failureCount;
             ++failureIndex) {
            const DetourBackend::AttemptFailure& attempt =
                activationResult.failureHistory[failureIndex];
            std::ostringstream diagnostic;
            diagnostic << "Game runtime hook attempt failed: "
                       << DetourBackend::describeAttemptFailure(attempt);
            if (attempt.failedBinding < bindings.size()) {
                diagnostic << ", binding="
                           << (bindings[attempt.failedBinding].label
                                   ? bindings[attempt.failedBinding].label
                                   : "unknown");
            }
            report(diagnostic.str());
        }

        if (!activationResult.isSuccess) {
            std::ostringstream failure;
            failure << "Game runtime hook transaction failed: phase="
                    << DetourBackend::phaseName(activationResult.phase)
                    << ", error=" << activationResult.errorCode
                    << " ("
                    << DetourBackend::describeError(activationResult.errorCode)
                    << "), attempt=" << activationResult.attempts
                    << ", threads="
                    << activationResult.threadsEnlisted << '/'
                    << activationResult.threadsEnumerated
                    << ", skipped=" << activationResult.threadsSkipped;
            if (activationResult.failedBinding < bindings.size()) {
                failure << ", binding="
                        << (bindings[activationResult.failedBinding].label
                                ? bindings[activationResult.failedBinding].label
                                : "unknown");
            }
            report(failure.str());
        }
    } catch (...) {
    }

    if (!activationResult.isSuccess) {
        for (BusinessHookSpec& hook : hooks)
            *hook.original = nullptr;
        _originalAppQuit = nullptr;
        {
            std::lock_guard<std::mutex> lock(_statusMutex);
            _status.isDisabled = true;
        }
        try { report("Game runtime hook batch was not committed"); } catch (...) {}
        return false;
    }

    const int installedBusinessHooks =
        static_cast<int>(bindings.size() - 1);
    for (const BusinessHookSpec& hook : hooks) {
        if ((requested & hookBit(hook.point)) == 0) continue;
        std::ostringstream message;
        message << "Game runtime hook active: "
                << hookPointName(hook.point)
                << " target=" << hook.target;
        report(message.str());
    }
    report("Game runtime shutdown hook active: AppQuit");
    {
        std::ostringstream transaction;
        transaction << "Game runtime hook transaction committed: attempt="
                    << activationResult.attempts
                    << ", threads="
                    << activationResult.threadsEnlisted << '/'
                    << activationResult.threadsEnumerated
                    << ", skipped="
                    << activationResult.threadsSkipped;
        report(transaction.str());
    }

    {
        std::lock_guard<std::mutex> lock(_statusMutex);
        _status.installedBusinessHooks = installedBusinessHooks;
        _status.isHooksReady = true;
        _status.isShutdownHookReady = true;
        _status.isComplete =
            installedBusinessHooks == _status.expectedBusinessHooks;
    }

    const auto current = status();
    std::ostringstream summary;
    summary << "Game runtime hook summary: "
            << current.installedBusinessHooks << '/'
            << current.expectedBusinessHooks
            << ", shutdown=ready, complete="
            << (current.isComplete ? "yes" : "no");
    report(summary.str());
    return true;
}

void HookRegistry::disableBusinessHooks() {
    publishShutdown();
    waitForBusinessHooksToDrain();
    if (_isBusinessDisabled.exchange(
            true, std::memory_order_acq_rel)) {
        return;
    }

    {
        ShutdownUndoScope undoScope(*this);
        if (_callbacks.finalizeShutdown)
            _callbacks.finalizeShutdown();
    }

    std::lock_guard<std::mutex> lock(_statusMutex);
    _status.isDisabled = true;
}

void HookRegistry::waitForBusinessHooksToDrain() {
    std::unique_lock<std::mutex> lock(_drainMutex);
    _drainCv.wait(lock, [this] {
        return _activeDispatches.load(
                   std::memory_order_acquire) == 0;
    });
}

void HookRegistry::publishShutdown() noexcept {
    _isShuttingDown.store(true, std::memory_order_release);
}

HookRegistryStatus HookRegistry::status() const noexcept {
    std::lock_guard<std::mutex> lock(_statusMutex);
    return _status;
}

float HookRegistry::sampleRawPressure() const noexcept {
    return _originalGetAnyPressure
        ? _originalGetAnyPressure()
        : 0.0f;
}

void HookRegistry::report(const std::string& message) const {
    if (_callbacks.log) {
        try {
            _callbacks.log(message.c_str());
        } catch (...) {
        }
    }
}

void HookRegistry::onQuitRequested() noexcept {
    if (_isQuitEntered.exchange(
            true, std::memory_order_acq_rel)) {
        return;
    }
    try {
        publishShutdown();
        if (_callbacks.beginShutdown)
            _callbacks.beginShutdown();
        if (_callbacks.waitForRenderHooks)
            _callbacks.waitForRenderHooks();
        disableBusinessHooks();
    } catch (...) {
        try {
            report("Game runtime shutdown callback failed");
        } catch (...) {
        }
    }
}

HookRegistry* HookRegistry::isActive() noexcept {
    return activeRegistry.load(std::memory_order_acquire);
}

void HookRegistry::notifyDispatchEnded(
    HookRegistry& registry) noexcept {
    const auto previous = registry._activeDispatches.fetch_sub(
        1, std::memory_order_acq_rel);
    if (previous == 1)
        registry._drainCv.notify_all();
}

int HookRegistry::detourMinPlayers(std::uint8_t mode) {
    HookRegistry* registry = isActive();
    if (!registry)
        return 1;
    DispatchScope scope(registry);
    if (!scope) {
        return registry->_originalMinPlayers
            ? registry->_originalMinPlayers(mode)
            : 1;
    }

    MinPlayersContext context{mode};
    registry->_bus.dispatchBefore(context);
    if (context.shouldCallOriginal()) {
        const int value = registry->_originalMinPlayers
            ? registry->_originalMinPlayers(context.mode)
            : 1;
        context.recordOriginalResult(value);
    }
    registry->_bus.dispatchAfter(context);
    return context.resultOr(1);
}

void HookRegistry::detourPersistentIntSet(
    void* object, int value) {
    HookRegistry* registry = isActive();
    if (!registry)
        return;
    DispatchScope scope(registry);
    if (!scope) {
        if (registry->_originalPersistentIntSet)
            registry->_originalPersistentIntSet(object, value);
        return;
    }

    PersistentIntSetContext context{
        PersistentIntRef(object), value};
    dispatchHook(
        registry->_bus,
        context,
        [&] {
            if (registry->_originalPersistentIntSet) {
                registry->_originalPersistentIntSet(
                    context.object.get(), context.value);
            }
        });
}

void HookRegistry::detourTryAddPoint(
    void* drawModule, Vector2 point, bool isDistanceCheck) {
    HookRegistry* registry = isActive();
    if (!registry)
        return;
    DispatchScope scope(registry);
    if (!scope) {
        if (registry->_originalAddPoint) {
            registry->_originalAddPoint(
                drawModule, point, isDistanceCheck);
        }
        return;
    }

    TryAddPointContext context{
        DrawModuleRef(drawModule), point, isDistanceCheck};
    dispatchHook(
        registry->_bus,
        context,
        [&] {
            if (registry->_originalAddPoint) {
                registry->_originalAddPoint(
                    context.drawModule.get(),
                    context.point,
                    context.isUseDistanceCheck);
            }
        });
}

void HookRegistry::detourCreateNewLine(void* drawModule) {
    HookRegistry* registry = isActive();
    if (!registry)
        return;
    DispatchScope scope(registry);
    if (!scope) {
        if (registry->_originalCreateNewLine)
            registry->_originalCreateNewLine(drawModule);
        return;
    }

    CreateNewLineContext context{DrawModuleRef(drawModule)};
    dispatchHook(
        registry->_bus,
        context,
        [&] {
            if (registry->_originalCreateNewLine) {
                registry->_originalCreateNewLine(
                    context.drawModule.get());
            }
        });
}

void HookRegistry::detourDrawUpdate(void* drawModule) {
    HookRegistry* registry = isActive();
    if (!registry)
        return;
    DispatchScope scope(registry);
    if (!scope) {
        if (registry->_originalDrawUpdate)
            registry->_originalDrawUpdate(drawModule);
        return;
    }
    DrawUpdateContext context{DrawModuleRef(drawModule)};
    dispatchDrawingUpdate(registry->_bus, context, registry->_originalDrawUpdate);
}

void HookRegistry::detourFillPointerEnter(void* selector, void* pointerEvent) {
    HookRegistry* registry = isActive();
    if (!registry) return;
    DispatchScope scope(registry);
    auto original = [&] {
        if (registry->_originalFillPointerEnter) registry->_originalFillPointerEnter(selector, pointerEvent);
    };
    if (!scope) { original(); return; }
    FillPointerEnterContext context{SelectiveFillableRef(selector)};
    dispatchHook(registry->_bus, context, original);
}

void HookRegistry::detourFillSelectedColor(void* selector) {
    HookRegistry* registry = isActive();
    if (!registry) return;
    DispatchScope scope(registry);
    if (!scope) {
        if (registry->_originalFillSelectedColor) registry->_originalFillSelectedColor(selector);
        return;
    }
    FillSelectedColorContext context{SelectiveFillableRef(selector)};
    dispatchHook(registry->_bus, context, [&] {
        if (registry->_originalFillSelectedColor) registry->_originalFillSelectedColor(selector);
    });
}

void HookRegistry::detourCreateNewFill(
    void* drawModule, Vector2 point) {
    HookRegistry* registry = isActive();
    if (!registry)
        return;
    DispatchScope scope(registry);
    if (!scope) {
        if (registry->_originalCreateNewFill) {
            registry->_originalCreateNewFill(
                drawModule, point);
        }
        return;
    }

    CreateNewFillContext context{
        DrawModuleRef(drawModule), point};
    dispatchHook(
        registry->_bus,
        context,
        [&] {
            if (registry->_originalCreateNewFill) {
                registry->_originalCreateNewFill(
                    context.drawModule.get(),
                    context.point);
            }
        });
}

void HookRegistry::detourFinishLine(
    void* drawModule, bool isAddFinishingPoint) {
    HookRegistry* registry = isActive();
    if (!registry)
        return;
    DispatchScope scope(registry);
    if (!scope) {
        if (registry->_originalFinishLine) {
            registry->_originalFinishLine(
                drawModule, isAddFinishingPoint);
        }
        return;
    }

    FinishLineContext context{
        DrawModuleRef(drawModule), isAddFinishingPoint};
    dispatchHook(
        registry->_bus,
        context,
        [&] {
            if (registry->_originalFinishLine) {
                registry->_originalFinishLine(
                    context.drawModule.get(),
                    context.isAddFinishingPoint);
            }
        });
}

void HookRegistry::detourFinishDrawable(
    void* drawModule, void* drawable) {
    HookRegistry* registry = isActive();
    if (!registry)
        return;
    DispatchScope scope(registry);
    if (!scope) {
        if (registry->_originalFinishDrawable) {
            registry->_originalFinishDrawable(
                drawModule, drawable);
        }
        return;
    }

    FinishDrawableContext context{
        DrawModuleRef(drawModule), DrawableRef(drawable)};
    dispatchHook(
        registry->_bus,
        context,
        [&] {
            if (registry->_originalFinishDrawable) {
                registry->_originalFinishDrawable(
                    context.drawModule.get(),
                    context.drawable.get());
            }
        });
}

void HookRegistry::detourExecuteClear(
    void* drawModule,
    int trigger,
    std::uint8_t sync) {
    HookRegistry* registry = isActive();
    if (!registry)
        return;
    DispatchScope scope(registry);
    if (!scope) {
        if (registry->_originalExecuteClear) {
            registry->_originalExecuteClear(
                drawModule, trigger, sync);
        }
        return;
    }

    ExecuteClearContext context{
        DrawModuleRef(drawModule),
        trigger,
        sync != 0};
    dispatchHook(
        registry->_bus,
        context,
        [&] {
            if (registry->_originalExecuteClear) {
                registry->_originalExecuteClear(
                    context.drawModule.get(),
                    context.trigger,
                    context.isSync ? 1u : 0u);
            }
        });
}

void HookRegistry::detourUndoAdd(
    void* undoSystem, void* undo) {
    HookRegistry* registry = isActive();
    if (!registry)
        return;
    DispatchScope scope(registry, true);
    if (!scope) {
        if (registry->_originalUndoAdd)
            registry->_originalUndoAdd(undoSystem, undo);
        return;
    }

    UndoAddContext context{
        UndoSystemRef(undoSystem), UndoEventRef(undo)};
    dispatchHook(
        registry->_bus,
        context,
        [&] {
            if (registry->_originalUndoAdd) {
                registry->_originalUndoAdd(
                    context.undoSystem.get(),
                    context.undo.get());
            }
        });
}

void HookRegistry::detourDrawUndo(
    void* drawModule, int trigger) {
    HookRegistry* registry = isActive();
    if (!registry)
        return;
    DispatchScope scope(registry);
    if (!scope) {
        if (registry->_originalDrawUndo)
            registry->_originalDrawUndo(drawModule, trigger);
        return;
    }

    DrawUndoContext context{DrawModuleRef(drawModule), trigger};
    dispatchHook(
        registry->_bus,
        context,
        [&] {
            if (registry->_originalDrawUndo) {
                registry->_originalDrawUndo(
                    context.drawModule.get(), context.trigger);
            }
        });
}

void HookRegistry::detourDrawRedo(
    void* drawModule, int trigger) {
    HookRegistry* registry = isActive();
    if (!registry)
        return;
    DispatchScope scope(registry);
    if (!scope) {
        if (registry->_originalDrawRedo)
            registry->_originalDrawRedo(drawModule, trigger);
        return;
    }

    DrawRedoContext context{DrawModuleRef(drawModule), trigger};
    dispatchHook(
        registry->_bus,
        context,
        [&] {
            if (registry->_originalDrawRedo) {
                registry->_originalDrawRedo(
                    context.drawModule.get(), context.trigger);
            }
        });
}

void HookRegistry::detourScrollBrushUpdate(void* object) {
    HookRegistry* registry = isActive();
    if (!registry)
        return;
    DispatchScope scope(registry);
    if (!scope) {
        if (registry->_originalScrollBrushUpdate)
            registry->_originalScrollBrushUpdate(object);
        return;
    }

    ScrollBrushUpdateContext context{ScrollBrushRef(object)};
    dispatchHook(
        registry->_bus,
        context,
        [&] {
            if (registry->_originalScrollBrushUpdate) {
                registry->_originalScrollBrushUpdate(
                    context.object.get());
            }
        });
}

void HookRegistry::detourMultiEraserActivate(void* object) {
    auto* registry = isActive();
    if (!registry) return;
    DispatchScope scope(registry);
    if (!scope) { registry->_originalMultiEraserActivate(object); return; }
    MultiEraserActivateContext context{MultiEraserRef(object)};
    dispatchHook(registry->_bus, context, [&] { registry->_originalMultiEraserActivate(object); });
}

void HookRegistry::detourMultiEraserUpdate(void* object) {
    auto* registry = isActive();
    if (!registry) return;
    DispatchScope scope(registry);
    if (!scope) { registry->_originalMultiEraserUpdate(object); return; }
    MultiEraserUpdateContext context{MultiEraserRef(object)};
    dispatchHook(registry->_bus, context, [&] { registry->_originalMultiEraserUpdate(object); });
}

void HookRegistry::detourPaletteUpdate(void* object) {
    HookRegistry* registry = isActive();
    if (!registry)
        return;
    DispatchScope scope(registry);
    if (!scope) {
        if (registry->_originalPaletteUpdate)
            registry->_originalPaletteUpdate(object);
        return;
    }

    PaletteUpdateContext context{PaletteManagerRef(object)};
    dispatchHook(
        registry->_bus,
        context,
        [&] {
            if (registry->_originalPaletteUpdate) {
                registry->_originalPaletteUpdate(
                    context.object.get());
            }
        });
}

bool HookRegistry::detourGameShortcutInput(
    std::uint8_t action,
    std::uint8_t hold) {
    HookRegistry* registry = isActive();
    if (!registry)
        return false;
    DispatchScope scope(registry);
    if (!scope) {
        return registry->_originalGameShortcutInput
            ? registry->_originalGameShortcutInput(action, hold)
            : false;
    }

    GameShortcutInputContext context{action, hold != 0};
    registry->_bus.dispatchBefore(context);
    if (context.shouldCallOriginal()) {
        const bool value = registry->_originalGameShortcutInput
            ? registry->_originalGameShortcutInput(
                  context.shortcutAction,
                  context.isHold ? 1 : 0)
            : false;
        context.recordOriginalResult(value);
    }
    registry->_bus.dispatchAfter(context);
    return context.resultOr(false);
}

bool HookRegistry::detourActivateTool(void* drawModule, int tool, std::uint8_t force, std::uint8_t allowColorReset) {
    auto* registry = isActive();
    if (!registry || !registry->_originalActivateTool) return false;
    DispatchScope scope(registry);
    if (!scope) return registry->_originalActivateTool(drawModule, tool, force, allowColorReset);
    ActivateToolContext context{DrawModuleRef(drawModule), tool, force != 0, allowColorReset != 0};
    dispatchHook(registry->_bus, context, [&] {
        return registry->_originalActivateTool(
            context.drawModule.get(), context.tool, context.force, context.allowColorReset);
    });
    return context.resultOr(false);
}

bool HookRegistry::detourComicActivateTool(void* drawModule, int tool, std::uint8_t force, std::uint8_t allowColorReset) {
    auto* registry = isActive();
    if (!registry || !registry->_originalComicActivateTool) return false;
    DispatchScope scope(registry);
    if (!scope) return registry->_originalComicActivateTool(drawModule, tool, force, allowColorReset);
    ComicActivateToolContext context{DrawModuleRef(drawModule), tool, force != 0, allowColorReset != 0};
    dispatchHook(registry->_bus, context, [&] {
        return registry->_originalComicActivateTool(
            context.drawModule.get(), context.tool, context.force, context.allowColorReset);
    });
    return context.resultOr(false);
}

void HookRegistry::detourFinishShape(void* object) {
    HookRegistry* registry = isActive();
    if (!registry || !registry->_originalFinishShape) return;
    DispatchScope scope(registry);
    if (!scope) return registry->_originalFinishShape(object);
    FinishShapeContext context{ShapeCreatorRef(object)};
    dispatchHook(registry->_bus, context, [&] { registry->_originalFinishShape(object); });
}

void HookRegistry::detourShapeUpdate(void* object) {
    HookRegistry* registry = isActive();
    if (!registry)
        return;
    DispatchScope scope(registry);
    if (!scope) {
        if (registry->_originalShapeUpdate)
            registry->_originalShapeUpdate(object);
        return;
    }

    ShapeUpdateContext context{ShapeCreatorRef(object)};
    dispatchHook(
        registry->_bus,
        context,
        [&] {
            if (registry->_originalShapeUpdate) {
                registry->_originalShapeUpdate(
                    context.shapeCreator.get());
            }
        });
}

bool HookRegistry::detourLineIntersectsItself(void* points) {
    HookRegistry* registry = isActive();
    if (!registry)
        return false;
    DispatchScope scope(registry);
    if (!scope) {
        return registry->_originalIntersects
            ? registry->_originalIntersects(points)
            : false;
    }

    LineIntersectsItselfContext context{
        PolylinePointsRef(points)};
    registry->_bus.dispatchBefore(context);
    if (context.shouldCallOriginal()) {
        const bool isOriginalValue = registry->_originalIntersects
            ? registry->_originalIntersects(context.points.get())
            : false;
        context.recordOriginalResult(isOriginalValue);
    }
    registry->_bus.dispatchAfter(context);
    return context.resultOr(false);
}

void HookRegistry::detourScissorPointerEnter(
    void* eraser, void* pointerEvent) {
    HookRegistry* registry = isActive();
    if (!registry)
        return;
    DispatchScope scope(registry);
    if (!scope) {
        if (registry->_originalScissorPointerEnter) {
            registry->_originalScissorPointerEnter(
                eraser, pointerEvent);
        }
        return;
    }

    ScissorPointerEnterContext context{
        SelectiveLineEraseRef(eraser),
        PointerEventRef(pointerEvent)};
    dispatchHook(
        registry->_bus,
        context,
        [&] {
            if (registry->_originalScissorPointerEnter) {
                registry->_originalScissorPointerEnter(
                    context.lineEraser.get(),
                    context.pointerEvent.get());
            }
        });
}

void HookRegistry::detourEraseDrawable(void* drawModule, void* drawable) {
    HookRegistry* registry = isActive();
    if (!registry)
        return;
    DispatchScope scope(registry);
    if (!scope) {
        if (registry->_originalEraseDrawable)
            registry->_originalEraseDrawable(drawModule, drawable);
        return;
    }
    EraseDrawableContext context{DrawModuleRef(drawModule), DrawableRef(drawable)};
    dispatchHook(registry->_bus, context, [&] {
        if (registry->_originalEraseDrawable)
            registry->_originalEraseDrawable(context.drawModule.get(), context.drawable.get());
    });
}

void HookRegistry::detourLoadBlockedLines(
    void* matrix, void* existingLines) {
    HookRegistry* registry = isActive();
    if (!registry)
        return;
    DispatchScope scope(registry);
    if (!scope) {
        if (registry->_originalLoadBlockedLines) {
            registry->_originalLoadBlockedLines(
                matrix, existingLines);
        }
        return;
    }

    LoadBlockedLinesContext context{
        CollisionMatrixRef(matrix),
        ExistingLinesRef(existingLines)};
    dispatchHook(
        registry->_bus,
        context,
        [&] {
            if (registry->_originalLoadBlockedLines) {
                registry->_originalLoadBlockedLines(
                    context.collisionMatrix.get(),
                    context.existingLines.get());
            }
        });
}

bool HookRegistry::detourGetPrimaryDown() {
    HookRegistry* registry = isActive();
    if (!registry)
        return false;
    DispatchScope scope(registry);
    if (!scope) {
        return registry->_originalGetPrimaryDown
            ? registry->_originalGetPrimaryDown()
            : false;
    }

    GetPrimaryDownContext context;
    registry->_bus.dispatchBefore(context);
    if (context.shouldCallOriginal()) {
        const bool isOriginalValue = registry->_originalGetPrimaryDown
            ? registry->_originalGetPrimaryDown()
            : false;
        context.recordOriginalResult(isOriginalValue);
    }
    registry->_bus.dispatchAfter(context);
    return context.resultOr(false);
}

float HookRegistry::detourGetAnyPressure() {
    HookRegistry* registry = isActive();
    if (!registry)
        return 0.0f;
    DispatchScope scope(registry);
    if (!scope) {
        return registry->_originalGetAnyPressure
            ? registry->_originalGetAnyPressure()
            : 0.0f;
    }

    GetAnyPressureContext context;
    registry->_bus.dispatchBefore(context);
    if (context.shouldCallOriginal()) {
        const float value = registry->_originalGetAnyPressure
            ? registry->_originalGetAnyPressure()
            : 0.0f;
        context.recordOriginalResult(value);
    }
    registry->_bus.dispatchAfter(context);
    return context.resultOr(0.0f);
}

bool HookRegistry::detourChainCanDraw(void* drawModule) {
    HookRegistry* registry = isActive();
    if (!registry)
        return false;
    DispatchScope scope(registry);
    if (!scope) {
        return registry->_originalChainCanDraw
            ? registry->_originalChainCanDraw(drawModule)
            : false;
    }

    ChainCanDrawContext context{DrawModuleRef(drawModule)};
    registry->_bus.dispatchBefore(context);
    if (context.shouldCallOriginal()) {
        const bool isOriginalValue = registry->_originalChainCanDraw
            ? registry->_originalChainCanDraw(
                  context.drawModule.get())
            : false;
        context.recordOriginalResult(isOriginalValue);
    }
    registry->_bus.dispatchAfter(context);
    return context.resultOr(false);
}

bool HookRegistry::detourGamePaused() {
    HookRegistry* registry = isActive();
    if (!registry)
        return true;
    DispatchScope scope(registry);
    if (!scope)
        return registry->_originalGamePaused ? registry->_originalGamePaused() : true;

    GamePausedContext context;
    registry->_bus.dispatchBefore(context);
    if (context.shouldCallOriginal()) {
        context.recordOriginalResult(
            registry->_originalGamePaused ? registry->_originalGamePaused() : true);
    }
    registry->_bus.dispatchAfter(context);
    return context.resultOr(true);
}

bool HookRegistry::detourDrawSurfaceHit() {
    HookRegistry* registry = isActive();
    if (!registry)
        return false;
    DispatchScope scope(registry);
    if (!scope)
        return registry->_originalDrawSurfaceHit ? registry->_originalDrawSurfaceHit() : false;
    DrawSurfaceHitContext context;
    registry->_bus.dispatchBefore(context);
    if (context.shouldCallOriginal())
        context.recordOriginalResult(
            registry->_originalDrawSurfaceHit ? registry->_originalDrawSurfaceHit() : false);
    registry->_bus.dispatchAfter(context);
    return context.resultOr(false);
}

bool HookRegistry::detourDrawCanDraw(void* drawModule) {
    HookRegistry* registry = isActive();
    if (!registry)
        return false;
    DispatchScope scope(registry);
    if (!scope) {
        return registry->_originalDrawCanDraw
            ? registry->_originalDrawCanDraw(drawModule)
            : false;
    }

    DrawCanDrawContext context{DrawModuleRef(drawModule)};
    registry->_bus.dispatchBefore(context);
    if (context.shouldCallOriginal()) {
        const bool isOriginalValue = registry->_originalDrawCanDraw
            ? registry->_originalDrawCanDraw(
                  context.drawModule.get())
            : false;
        context.recordOriginalResult(isOriginalValue);
    }
    registry->_bus.dispatchAfter(context);
    return context.resultOr(false);
}

bool HookRegistry::detourSyncCanDraw(void* drawModule) {
    auto* registry = isActive();
    if (!registry) return false;
    DispatchScope scope(registry);
    if (!scope)
        return registry->_originalSyncCanDraw ? registry->_originalSyncCanDraw(drawModule) : false;
    SyncCanDrawContext context{DrawModuleRef(drawModule)};
    registry->_bus.dispatchBefore(context);
    if (context.shouldCallOriginal())
        context.recordOriginalResult(registry->_originalSyncCanDraw
            ? registry->_originalSyncCanDraw(context.drawModule.get()) : false);
    registry->_bus.dispatchAfter(context);
    return context.resultOr(false);
}

bool HookRegistry::detourLayerPreventDraw(void* drawModule) {
    HookRegistry* registry = isActive();
    if (!registry)
        return false;
    DispatchScope scope(registry);
    if (!scope) {
        return registry->_originalLayerPreventDraw
            ? registry->_originalLayerPreventDraw(drawModule)
            : false;
    }

    LayerPreventDrawContext context{DrawModuleRef(drawModule)};
    registry->_bus.dispatchBefore(context);
    if (context.shouldCallOriginal()) {
        const bool isOriginalValue = registry->_originalLayerPreventDraw
            ? registry->_originalLayerPreventDraw(
                  context.drawModule.get())
            : false;
        context.recordOriginalResult(isOriginalValue);
    }
    registry->_bus.dispatchAfter(context);
    return context.resultOr(false);
}

void* HookRegistry::detourGetOwnedDrawables(
    void* drawModule) {
    HookRegistry* registry = isActive();
    if (!registry)
        return nullptr;
    DispatchScope scope(registry);
    if (!scope) {
        return registry->_originalGetOwnedDrawables
            ? registry->_originalGetOwnedDrawables(drawModule)
            : nullptr;
    }

    GetOwnedDrawablesContext context{
        DrawModuleRef(drawModule)};
    registry->_bus.dispatchBefore(context);
    if (context.shouldCallOriginal()) {
        void* value = registry->_originalGetOwnedDrawables
            ? registry->_originalGetOwnedDrawables(
                  context.drawModule.get())
            : nullptr;
        context.recordOriginalResult(DrawableListRef(value));
    }
    registry->_bus.dispatchAfter(context);
    return context.resultOr(DrawableListRef{}).get();
}

void* HookRegistry::detourGetLayerOwnedDrawables(
    void* drawModule) {
    HookRegistry* registry = isActive();
    if (!registry)
        return nullptr;
    DispatchScope scope(registry);
    if (!scope) {
        return registry->_originalGetLayerOwnedDrawables
            ? registry->_originalGetLayerOwnedDrawables(
                  drawModule)
            : nullptr;
    }

    GetLayerOwnedDrawablesContext context{
        DrawModuleRef(drawModule)};
    registry->_bus.dispatchBefore(context);
    if (context.shouldCallOriginal()) {
        void* value =
            registry->_originalGetLayerOwnedDrawables
            ? registry->_originalGetLayerOwnedDrawables(
                  context.drawModule.get())
            : nullptr;
        context.recordOriginalResult(DrawableListRef(value));
    }
    registry->_bus.dispatchAfter(context);
    return context.resultOr(DrawableListRef{}).get();
}



void* HookRegistry::detourBuildDrawing(
    void* drawModule,
    std::uint8_t finishActiveLines,
    std::uint8_t normalizeForExport) {
    HookRegistry* registry = isActive();
    if (!registry)
        return nullptr;
    DispatchScope scope(registry);
    if (!scope) {
        return registry->_originalBuildDrawing
            ? registry->_originalBuildDrawing(
                  drawModule,
                  finishActiveLines,
                  normalizeForExport)
            : nullptr;
    }

    BuildDrawingContext context{
        DrawModuleRef(drawModule),
        finishActiveLines != 0,
        normalizeForExport != 0};
    registry->_bus.dispatchBefore(context);
    if (context.shouldCallOriginal()) {
        void* value = registry->_originalBuildDrawing
            ? registry->_originalBuildDrawing(
                  context.drawModule.get(),
                  context.isFinishActiveLines ? 1 : 0,
                  context.isNormalizeForExport ? 1 : 0)
            : nullptr;
        context.recordOriginalResult(DrawingListRef(value));
    }
    registry->_bus.dispatchAfter(context);
    return context.resultOr(DrawingListRef{}).get();
}

void HookRegistry::detourSubmitChainDrawing(
    void* player,
    int drawingId,
    void* lines,
    std::uint8_t isResend) {
    HookRegistry* registry = isActive();
    if (!registry)
        return;
    DispatchScope scope(registry);
    if (!scope) {
        if (registry->_originalSubmitChainDrawing) {
            registry->_originalSubmitChainDrawing(
                player, drawingId, lines, isResend);
        }
        return;
    }

    SubmitChainDrawingContext context{
        ChainPlayerRef(player),
        drawingId,
        DrawingListRef(lines),
        isResend != 0};
    dispatchHook(
        registry->_bus,
        context,
        [registry, &context]() {
            if (registry->_originalSubmitChainDrawing) {
                registry->_originalSubmitChainDrawing(
                    context.player.get(),
                    context.drawingId,
                    context.lines.get(),
                    context.isResend ? 1 : 0);
            }
        });
}



template<HookPoint Point>
void HookRegistry::detourBoardOutput(void* module) {
    auto* registry = isActive();
    if (!registry) return;
    const auto original = registry->_originalBoardOutput[static_cast<int>(Point) - static_cast<int>(HookPoint::BeginVirtualSubmission)];
    DispatchScope scope(registry);
    if (!scope) { if (original) original(module); return; }
    VirtualLayers::OutputContext<Point> event{DrawModuleRef(module)};
    dispatchHook(registry->_bus, event, [&] { if (original) original(module); });
}

void HookRegistry::detourRepairDrawingLines(void* manager, void* missing) {
    auto* registry=isActive();
    if(!registry) return;
    DispatchScope scope(registry);
    if(!scope) {if(registry->_originalRepairDrawingLines) registry->_originalRepairDrawingLines(manager,missing);return;}
    VirtualLayers::RepairContext event{VirtualLayers::RepairListRef(missing)};
    dispatchHook(registry->_bus,event,[&]{if(registry->_originalRepairDrawingLines) registry->_originalRepairDrawingLines(manager,missing);});
}
void HookRegistry::detourSketchFileSaved(void* tab, void* drawing) {
    auto* registry = isActive();
    if (!registry) return;
    DispatchScope scope(registry);
    if (!scope) { if (registry->_originalSketchFileSaved) registry->_originalSketchFileSaved(tab, drawing); return; }
    VirtualLayers::SavedContext event{VirtualLayers::SavedDrawingRef(drawing)};
    dispatchHook(registry->_bus, event, [&] { if (registry->_originalSketchFileSaved) registry->_originalSketchFileSaved(tab, drawing); });
}

void HookRegistry::detourEndingAccolades(void* manager, void* infos) {
    auto* registry = isActive();
    if (!registry)
        return;
    DispatchScope scope(registry);
    if (!scope) {
        if (registry->_originalEndingAccolades)
            registry->_originalEndingAccolades(manager, infos);
        return;
    }
    EndingGuard::SetupContext context{EndingGuard::ManagerRef(manager)};
    dispatchHook(registry->_bus, context, [&] {
        if (registry->_originalEndingAccolades)
            registry->_originalEndingAccolades(manager, infos);
    });
}

void HookRegistry::detourSaveSketchbook(
    void* sketchbook,
    void* lines,
    std::uint8_t isPixelArt,
    int granularity,
    int canvasWidth,
    int canvasHeight,
    std::uint8_t layerOverride) {
    HookRegistry* registry = isActive();
    if (!registry)
        return;
    DispatchScope scope(registry);
    if (!scope) {
        if (registry->_originalSaveSketchbook) {
            registry->_originalSaveSketchbook(
                sketchbook, lines, isPixelArt, granularity,
                canvasWidth, canvasHeight, layerOverride);
        }
        return;
    }

    SketchbookLayers::SaveDuplicateContext context{
        isPixelArt != 0, layerOverride != 0};
    dispatchHook(registry->_bus, context, [&] {
        if (registry->_originalSaveSketchbook) {
            registry->_originalSaveSketchbook(
                sketchbook, lines, isPixelArt, granularity,
                canvasWidth, canvasHeight,
                context.matchDrawingLayerOverride ? 1 : 0);
        }
    });
}

int HookRegistry::detourSendDrawingMessage(void* controller, void* message, std::uint8_t hostOnly, std::uint8_t self) {
    auto* registry = isActive();
    if (!registry || !registry->_originalSendDrawingMessage) return 0;
    DispatchScope scope(registry);
    if (!scope) return registry->_originalSendDrawingMessage(controller, message, hostOnly, self);
    SendDrawingMessageContext context{SyncControllerRef(controller), PartyMessageRef(message), hostOnly != 0, self != 0};
    dispatchHook(registry->_bus, context, [&] {
        return registry->_originalSendDrawingMessage(
            context.controller.get(), context.message.get(), context.onlyHostCanSend, context.includingSelf);
    });
    return context.resultOr(0);
}

void HookRegistry::detourReceiveSyncLine(void* module, void* message) {
    auto* registry = isActive();
    if (!registry) return;
    DispatchScope scope(registry);
    if (!scope) {
        if (registry->_originalReceiveSyncLine) registry->_originalReceiveSyncLine(module, message);
        return;
    }
    ReceiveSyncLineContext context{DrawModuleRef(module), PartyMessageRef(message)};
    registry->_bus.dispatchBefore(context);
    if (context.shouldCallOriginal() && registry->_originalReceiveSyncLine) {
        registry->_originalReceiveSyncLine(context.drawModule.get(), context.message.get());
        context.recordOriginalCalled();
    }
    registry->_bus.dispatchAfter(context);
}

void* HookRegistry::detourBuildSyncDrawing(void* module, std::uint8_t finish, std::uint8_t normalize) {
    auto* registry = isActive();
    if (!registry) return nullptr;
    DispatchScope scope(registry);
    if (!scope) return registry->_originalBuildSyncDrawing ? registry->_originalBuildSyncDrawing(module, finish, normalize) : nullptr;
    BuildSyncDrawingContext context{DrawModuleRef(module), finish != 0, normalize != 0};
    registry->_bus.dispatchBefore(context);
    if (context.shouldCallOriginal()) context.recordOriginalResult(DrawingListRef(registry->_originalBuildSyncDrawing
        ? registry->_originalBuildSyncDrawing(context.drawModule.get(), context.isFinishActiveLines ? 1 : 0, context.isNormalizeForExport ? 1 : 0) : nullptr));
    registry->_bus.dispatchAfter(context);
    return context.resultOr({}).get();
}

void* HookRegistry::detourBuildComicDrawing(void* module, std::uint8_t finish, std::uint8_t normalize) {
    auto* registry = isActive();
    if (!registry) return nullptr;
    DispatchScope scope(registry);
    if (!scope) return registry->_originalBuildComicDrawing ? registry->_originalBuildComicDrawing(module, finish, normalize) : nullptr;
    BuildComicDrawingContext context{DrawModuleRef(module), finish != 0, normalize != 0};
    registry->_bus.dispatchBefore(context);
    if (context.shouldCallOriginal()) context.recordOriginalResult(DrawingListRef(registry->_originalBuildComicDrawing
        ? registry->_originalBuildComicDrawing(context.drawModule.get(), context.isFinishActiveLines ? 1 : 0, context.isNormalizeForExport ? 1 : 0) : nullptr));
    registry->_bus.dispatchAfter(context);
    return context.resultOr({}).get();
}

void* HookRegistry::detourBuildLobbyDrawing(void* module, std::uint8_t finish, std::uint8_t normalize) {
    auto* registry = isActive();
    if (!registry) return nullptr;
    DispatchScope scope(registry);
    if (!scope) return registry->_originalBuildLobbyDrawing ? registry->_originalBuildLobbyDrawing(module, finish, normalize) : nullptr;
    BuildLobbyDrawingContext context{DrawModuleRef(module), finish != 0, normalize != 0};
    registry->_bus.dispatchBefore(context);
    if (context.shouldCallOriginal()) context.recordOriginalResult(DrawingListRef(registry->_originalBuildLobbyDrawing
        ? registry->_originalBuildLobbyDrawing(context.drawModule.get(), context.isFinishActiveLines ? 1 : 0, context.isNormalizeForExport ? 1 : 0) : nullptr));
    registry->_bus.dispatchAfter(context);
    return context.resultOr({}).get();
}





bool HookRegistry::detourDrawWorldCoords(
    void* drawModule,
    Vector2* worldPoint) {
    HookRegistry* registry = isActive();
    if (!registry)
        return false;
    DispatchScope scope(registry);
    if (!scope) {
        return registry->_originalDrawWorldCoords
            ? registry->_originalDrawWorldCoords(drawModule, worldPoint)
            : false;
    }

    DrawWorldCoordsContext context{DrawModuleRef(drawModule)};
    registry->_bus.dispatchBefore(context);
    if (context.shouldCallOriginal()) {
        Vector2 originalPoint{};
        const bool value = registry->_originalDrawWorldCoords
            ? registry->_originalDrawWorldCoords(drawModule, &originalPoint)
            : false;
        context.point = originalPoint;
        context.recordOriginalResult(value);
    }
    registry->_bus.dispatchAfter(context);
    const bool result = context.resultOr(false);
    if (result && worldPoint)
        *worldPoint = context.point;
    return result;
}

void HookRegistry::detourLobbyPlayerNameSet(
    void* playerInfo,
    void* playerName,
    std::uint8_t isSelf,
    std::uint8_t isHost,
    std::uint8_t isMuted,
    void* character,
    std::uint8_t isCharacterLoaded) {
    HookRegistry* registry = isActive();
    if (!registry)
        return;
    DispatchScope scope(registry);
    if (!scope) {
        if (registry->_originalLobbyPlayerNameSet) {
            registry->_originalLobbyPlayerNameSet(
                playerInfo,
                playerName,
                isSelf,
                isHost,
                isMuted,
                character,
                isCharacterLoaded);
        }
        return;
    }

    LobbyPlayerNameSetContext context{
        PlayerNameOwnerRef(playerInfo),
        ManagedStringRef(playerName),
        isSelf != 0};
    dispatchHook(
        registry->_bus,
        context,
        [registry,
         playerInfo,
         playerName,
         isSelf,
         isHost,
         isMuted,
         character,
         isCharacterLoaded]() {
            if (registry->_originalLobbyPlayerNameSet) {
                registry->_originalLobbyPlayerNameSet(
                    playerInfo,
                    playerName,
                    isSelf,
                    isHost,
                    isMuted,
                    character,
                    isCharacterLoaded);
            }
        });
}

void HookRegistry::detourPlayerListNameSet(
    void* playerCard,
    void* playerId,
    std::uint8_t playerIndex,
    void* playerName,
    std::uint8_t isSelf,
    void* platformInfo) {
    HookRegistry* registry = isActive();
    if (!registry)
        return;
    DispatchScope scope(registry);
    if (!scope) {
        if (registry->_originalPlayerListNameSet) {
            registry->_originalPlayerListNameSet(
                playerCard,
                playerId,
                playerIndex,
                playerName,
                isSelf,
                platformInfo);
        }
        return;
    }

    PlayerListNameSetContext context{
        PlayerNameOwnerRef(playerCard),
        ManagedStringRef(playerName),
        isSelf != 0};
    dispatchHook(
        registry->_bus,
        context,
        [registry,
         playerCard,
         playerId,
         playerIndex,
         playerName,
         isSelf,
         platformInfo]() {
            if (registry->_originalPlayerListNameSet) {
                registry->_originalPlayerListNameSet(
                    playerCard,
                    playerId,
                    playerIndex,
                    playerName,
                    isSelf,
                    platformInfo);
            }
        });
}

void HookRegistry::detourPlayerAvatarHeadInit(
    void* avatarHead,
    void* characterHead,
    void* playerName,
    int state,
    std::uint8_t isSelf,
    int streamingService) {
    HookRegistry* registry = isActive();
    if (!registry)
        return;
    DispatchScope scope(registry);
    if (!scope) {
        if (registry->_originalPlayerAvatarHeadInit) {
            registry->_originalPlayerAvatarHeadInit(
                avatarHead,
                characterHead,
                playerName,
                state,
                isSelf,
                streamingService);
        }
        return;
    }

    PlayerAvatarHeadInitContext context{
        PlayerNameOwnerRef(avatarHead),
        ManagedStringRef(playerName),
        isSelf != 0};
    dispatchHook(
        registry->_bus,
        context,
        [registry,
         avatarHead,
         characterHead,
         playerName,
         state,
         isSelf,
         streamingService]() {
            if (registry->_originalPlayerAvatarHeadInit) {
                registry->_originalPlayerAvatarHeadInit(
                    avatarHead,
                    characterHead,
                    playerName,
                    state,
                    isSelf,
                    streamingService);
            }
        });
}

void HookRegistry::detourLobbyChatAddText(
    void* chatLine,
    void* playerName,
    void* message,
    void* formattedText) {
    HookRegistry* registry = isActive();
    if (!registry)
        return;
    DispatchScope scope(registry);
    if (!scope) {
        if (registry->_originalLobbyChatAddText) {
            registry->_originalLobbyChatAddText(
                chatLine,
                playerName,
                message,
                formattedText);
        }
        return;
    }

    LobbyChatAddTextContext context{
        PlayerNameOwnerRef(chatLine),
        ManagedStringRef(playerName)};
    dispatchHook(
        registry->_bus,
        context,
        [registry,
         chatLine,
         playerName,
         message,
         formattedText]() {
            if (registry->_originalLobbyChatAddText) {
                registry->_originalLobbyChatAddText(
                    chatLine,
                    playerName,
                    message,
                    formattedText);
            }
        });
}

bool HookRegistry::detourAppQuit() {
    HookRegistry* registry = isActive();
    if (!registry)
        return true;
    registry->onQuitRequested();
    return registry->_originalAppQuit
        ? registry->_originalAppQuit()
        : true;
}

}
