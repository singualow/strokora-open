#include "modules/pen_pressure/contract.h"
#include "modules/drag_scissors/contract.h"
#include "modules/virtual_layers/contract.h"
#include "runtime/game/contract/drawing.h"
#include "runtime/game/contract/tools.h"
#include "runtime/game/contract/subscriptions.h"
#include "runtime/game/module.h"
#include <stdexcept>

namespace Strokora::Game {
namespace {

class StrokeOutlineModule final : public Core::IModule {
public:
    explicit StrokeOutlineModule(const Core::ModuleServices& services)
        : _game(services.service<Capabilities::Pressure>()),
          _scissors(services.service<Capabilities::Scissors>()),
          _undoCapture(services.service<Capabilities::Undo>()),
          _hooks(services.service<Capabilities::Hooks>()) {}

    Core::Result initialize() override {
        _hooks.before<Events::FinishLineContext>(100, [this](auto& context) {
            if (!context.shouldCallOriginal())
                return;
            using FinishResult = Capabilities::Pressure::FinishResult;
            switch (_game.buildPressureStroke(context.drawModule, context.isAddFinishingPoint)) {
            case FinishResult::Native:
                break;
            case FinishResult::NativeWithoutPoint:
                context.isAddFinishingPoint = false;
                break;
            case FinishResult::Completed:
                context.cancelOriginal();
                _game.commitPressureUndo(context.drawModule);
                break;
            }
        });

        const auto finishPending = [this](auto& context) {
            if (context.shouldCallOriginal() && !_game.flushPressureStrokes(true))
                context.cancelOriginal();
        };
        _hooks.before<Events::DrawUndoContext>(5, finishPending);
        _hooks.before<Events::DrawRedoContext>(5, finishPending);
        _hooks.before<Events::ExecuteClearContext>(5, finishPending);
        _hooks.before<Events::CreateNewFillContext>(5, finishPending);
        _hooks.before<Events::FillSelectedColorContext>(5, finishPending);
        _hooks.before<Events::ScissorPointerEnterContext>(5, finishPending);
        _hooks.before<Events::ActivateToolContext>(5, finishPending);
        _hooks.before<Events::SubmitChainDrawingContext>(5, finishPending);
        _hooks.before<VirtualLayers::OutputContext<Events::HookPoint::BeginComicSubmission>>(0, finishPending);
        const auto exportPending = [this](auto& context) {
            if (context.shouldCallOriginal() && !_game.flushPressureStrokes(context.isFinishActiveLines))
                context.cancelOriginal();
        };
        _hooks.before<Events::BuildDrawingContext>(5, exportPending);
        _hooks.before<Events::BuildComicDrawingContext>(5, exportPending);
        _hooks.before<Events::BuildLobbyDrawingContext>(5, exportPending);
        _hooks.before<Events::BuildSyncDrawingContext>(5, [this](auto& context) {
            if (context.shouldCallOriginal() && !_game.flushPressureStrokes(context.isFinishActiveLines))
                throw std::runtime_error("guessing pressure finalization failed before native export");
        });
        _hooks.after<Events::ReceiveSyncLineContext>(5, [this](auto& context) {
            if (context.isOriginalCalled() && !_game.recordSyncDrawingLine(context.drawModule, context.message))
                throw std::runtime_error("late guessing line could not update its saved round");
        });
        _hooks.before<Events::EraseDrawableContext>(100, [this](auto& context) {
            if (!context.shouldCallOriginal() || _isErasingGroup)
                return;
            using EraseResult = Capabilities::Scissors::EraseResult;
            EraseResult result = EraseResult::Failed;
            try {
                _isErasingGroup = true;
                struct ResetErase {
                    bool& active;
                    ~ResetErase() { active = false; }
                } reset{_isErasingGroup};
                auto capture = _undoCapture.begin();
                result = _scissors.deletePressureGroup(context.drawModule, context.drawable);
            } catch (...) {
                context.cancelOriginal();
                _scissors.commitCapturedUndo(context.drawModule);
                throw;
            }
            if (result != EraseResult::NotGrouped) {
                context.cancelOriginal();
                const bool committed = _scissors.commitCapturedUndo(context.drawModule);
                if (result == EraseResult::Failed || !committed)
                    throw std::runtime_error("分组擦除未完整完成，已保留发生操作的撤销记录");
            }
        });
        return Core::Result::ok();
    }

    void tick(const Core::ModuleTick&) override {
        _game.tickPressureStrokes();
    }
    void prepareShutdown() noexcept override {
        try { _game.stopPressureWork(); } catch (...) {}
    }
    void suspendAfterFault() noexcept override { prepareShutdown(); }

    Core::Result disable() override {
        _game.resetPressureSession();
        return Core::Result::ok();
    }

private:
    Capabilities::Pressure& _game;
    Capabilities::Scissors& _scissors;
    Capabilities::Undo& _undoCapture;
    Capabilities::Hooks& _hooks;
    bool _isErasingGroup = false;
};

}
}

STROKORA_MODULE_ENTRY(
    Core::ActivationPolicy::Automatic,
    Core::PersistencePolicy::None,
    true,
    19,
    Capability::Pressure | Capability::Scissors | Capability::Undo | Capability::Hooks,
    "",
    "笔画轮廓",
    "",
    "",
    0,
    Core::ModuleControl::None,
    std::make_unique<Strokora::Game::StrokeOutlineModule>(context))
