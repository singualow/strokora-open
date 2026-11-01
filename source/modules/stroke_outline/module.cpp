#include "modules/pen_pressure/contract.h"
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
          _undoCapture(services.service<Capabilities::Undo>()),
          _hooks(services.service<Capabilities::Hooks>()) {}

    Core::Result initialize() override {
        _hooks.before<Events::FinishLineContext>(100, [this](auto& context) {
            if (!context.shouldCallOriginal() || !_game.isPressureStrokeActive(context.drawModule))
                return;
            using FinishResult = Capabilities::Pressure::FinishResult;
            FinishResult result;
            {
                auto capture = _undoCapture.begin();
                result = _game.buildPressureStroke(context.drawModule, context.isAddFinishingPoint);
            }
            switch (result) {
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

        _hooks.after<Events::ReceiveSyncLineContext>(5, [this](auto& context) {
            if (context.isOriginalCalled() && !_game.recordSyncDrawingLine(context.drawModule, context.message))
                throw std::runtime_error("late guessing line could not update its saved round");
        });
        return Core::Result::ok();
    }

    void tick(const Core::ModuleTick&) override {
        _game.tickSyncRecord();
    }
    void prepareShutdown() noexcept override {
        try { _game.stopSyncRecords(); } catch (...) {}
    }
    void suspendAfterFault() noexcept override { prepareShutdown(); }

    Core::Result disable() override {
        _game.resetPressureSession();
        return Core::Result::ok();
    }

private:
    Capabilities::Pressure& _game;
    Capabilities::Undo& _undoCapture;
    Capabilities::Hooks& _hooks;
};

}
}

STROKORA_MODULE_ENTRY(
    Core::ActivationPolicy::Automatic,
    Core::PersistencePolicy::None,
    true,
    19,
    Capability::Pressure | Capability::Undo | Capability::Hooks,
    "",
    "笔画轮廓",
    "",
    "",
    0,
    Core::ModuleControl::None,
    std::make_unique<Strokora::Game::StrokeOutlineModule>(context))
