#include "modules/virtual_layers/contract.h"
#include "modules/native_layers/contract/overlay.h"
#include "modules/drag_scissors/contract.h"
#include "runtime/game/module.h"
#include "runtime/game/contract/subscriptions.h"
#include "runtime/game/contract/input.h"
#include <algorithm>
#include <atomic>
#include <array>
#include <mutex>
#include <system_error>

namespace Strokora::Game::VirtualLayers {
namespace {
std::mutex gate;
State published;
class Module;
Module* active = nullptr;
struct SwitchRequestData {
    SwitchSetting setting;
    bool value;
    std::int64_t ticket;
};
std::optional<SwitchRequestData> confirmed;
std::atomic<void*> owner{};
std::atomic<bool> changing{};
using Capabilities::LayerCommand;
using Capabilities::LayerCommandType;

class Module final : public Core::IModule {
  public:
    explicit Module(const Core::ModuleServices& context)
        : backend(context.service<Backend>()), scissors(context.service<Capabilities::Scissors>()),
          hooks(context.service<Capabilities::Hooks>()), settingsPortRef(context.service<Core::SettingsPort>()),
          overlayPort(context.service<Capabilities::LayerOverlay>()), input(context.service<Capabilities::Input>()),
          shortcuts(context.service<Capabilities::Shortcuts>()) {
    }
    std::vector<Core::SettingDefinition> settings() const override {
        return {{Core::ModuleIds::ConVirtualLayers, ConEnabled.id, "STROKORA_PluginConfig_virtual_layers.enabled",
                 Core::SettingType::Boolean, false, 0, 1, "使用虚拟图层", "在接龙、漫画分镜及佳作簿使用最多十六个图层"}};
    }
    Core::Result initialize() override {
        if (!backend.ready())
            return Core::Result::failure("虚拟画板桥不可用");
        subscribeOutput<HookPoint::BeginVirtualSubmission>(Output::Submit);
        subscribeOutput<HookPoint::BeginComicSubmission>(Output::Submit);
        subscribeOutput<HookPoint::SketchSave>(Output::Save);
        subscribeOutput<HookPoint::SketchDuplicate>(Output::Duplicate);
        subscribeOutput<HookPoint::SketchSaveExit>(Output::Exit);
        hooks.after<RepairContext>(210, [this](auto& e) {
            if (e.isOriginalCalled())
                backend.repair(e.missing);
        });
        hooks.after<CreateNewLineContext>(310, [this](auto& e) {
            if (e.isOriginalCalled() && owns(e.drawModule))
                backend.started(e.drawModule);
        });
        hooks.after<SavedContext>(210, [this](auto& e) {
            if (e.isOriginalCalled() && editing())
                backend.saved(e.drawing);
        });
        hooks.after<FinishDrawableContext>(210, [this](auto& e) {
            if (e.isOriginalCalled() && owns(e.drawModule))
                backend.finished(e.drawModule, e.drawable);
        });
        const auto history = [this](auto& e) {
            if (e.isOriginalCalled() && owns(e.drawModule))
                backend.history(e.drawModule);
        };
        hooks.after<DrawUndoContext>(221, history);
        hooks.after<DrawRedoContext>(221, history);
        hooks.after<EraseDrawableContext>(221, history);
        hooks.after<ExecuteClearContext>(221, history);
        hooks.after<FillSelectedColorContext>(221, [this](auto& e) {
            if (e.isOriginalCalled() && editing())
                backend.history(backend.current());
        });
        hooks.before<EraseDrawableContext>(1, [this](auto& e) {
            if (owns(e.drawModule) && !backend.contains(e.drawModule, e.drawable))
                e.cancelOriginal();
        });
        hooks.before<ScissorPointerEnterContext>(1, [this](auto& e) {
            if (!editing())
                return;
            DrawModuleRef m;
            DrawableRef d;
            if (scissors.readScissorTarget(e.lineEraser, m, d) && owns(m) && !backend.contains(m, d))
                e.cancelOriginal();
        });
        const auto filter = [this](auto& e) {
            if (owns(e.drawModule) && !clearing() && e.hasReturnValue())
                e.overrideReturn(backend.filter(e.drawModule, e.resultOr({})));
        };
        hooks.after<GetOwnedDrawablesContext>(210, filter);
        hooks.after<GetLayerOwnedDrawablesContext>(210, filter);
        hooks.before<ExecuteClearContext>(2, [this](auto& e) {
            if (!clearing() && owns(e.drawModule))
                e.isSync = false;
        });
        hooks.before<DrawUpdateContext>(1, [this](auto& e) {
            if (owns(e.drawModule) && backend.blocked())
                e.cancelOriginal();
        });
        hooks.before<DrawUpdateContext>(100, [this](auto& e) {
            if (e.shouldCallOriginal() && owns(e.drawModule) && overlayPort.isGameMouseBlocked())
                e.cancelOriginal();
        });
        hooks.before<BuildDrawingContext>(1, [this](auto& e) {
            if (!owns(e.drawModule) || clearing())
                return;
            if (auto image = backend.output(e.drawModule, e.isNormalizeForExport))
                e.overrideReturn(image);
        });
        hooks.before<BuildComicDrawingContext>(10, [this](auto& e) {
            if (e.shouldCallOriginal() && !clearing()) {
                auto result = backend.comicOutput(e.drawModule, e.isFinishActiveLines, e.isNormalizeForExport);
                if (result) e.overrideReturn(result);
            }
        });
        hooks.before<SendDrawingMessageContext>(1, [this](auto& e) {
            if (editing() && backend.suppress(e.controller, e.message))
                e.cancelOriginal();
        });
        hooks.before<SubmitChainDrawingContext>(1, [this](auto& e) {
            if (!backend.matchesSubmission(e.player, e.drawingId))
                return;
            auto image = backend.output(backend.current(), true);
            if (image)
                e.lines = image;
            else
                e.cancelOriginal();
        });
        hooks.before<PaletteUpdateContext>(15, [this](auto& e) {
            if (editing() && numbersEnabled)
                e.cancelOriginal();
        });
        return Core::Result::ok();
    }
    Core::Result enable() override {
        started = true;
        std::lock_guard lock(gate);
        active = this;
        return Core::Result::ok();
    }
    Core::Result applySetting(Core::SettingId id, const Core::SettingValue& setting) override {
        if (id != ConEnabled.id || !std::holds_alternative<bool>(setting))
            return Core::Result::failure("虚拟画板设置无效");
        const bool value = std::get<bool>(setting);
        if (!started) {
            masterEnabled = backend.layerControlsEnabled();
            if (!backend.configure(masterEnabled && value, -1))
                return Core::Result::failure("无法恢复虚拟图层设置");
            std::lock_guard lock(gate);
            published.preferred = value;
            return Core::Result::ok();
        }
        applySwitch(SwitchSetting::Virtual, value);
        return Core::Result::ok();
    }
    bool queueSwitch(SwitchSetting setting, bool value) {
        if (setting == SwitchSetting::Master) return backend.submitMaster(value);
        return masterEnabled && static_cast<bool>(settingsPortRef.submit(ConEnabled.id, value));
    }
    void applySwitch(SwitchSetting setting, bool value) {
        bool effective;
        std::int64_t ticket = 0;
        {
            std::lock_guard lock(gate);
            if (confirmed && confirmed->setting == setting && confirmed->value == value) {
                ticket = confirmed->ticket;
                confirmed.reset();
            } else if (setting == SwitchSetting::Virtual || confirmed) {
                throw std::system_error(std::make_error_code(std::errc::operation_canceled), "请重新确认画板切换");
            }
            if (setting == SwitchSetting::Virtual && !masterEnabled) {
                published.pending = false;
                throw std::system_error(std::make_error_code(std::errc::operation_canceled), "请先开启分层图层控制");
            }
            effective = setting == SwitchSetting::Virtual ? value : value && published.preferred;
            if (effective == (masterEnabled && published.preferred)) {
                if (setting == SwitchSetting::Master) masterEnabled = value;
                published.pending = false;
                settingError.clear();
                return;
            }
            published.pending = true;
        }
        struct Transition {
            Transition() {
                changing = true;
            }
            ~Transition() {
                changing = false;
                std::lock_guard lock(gate);
                published.pending = false;
            }
        } transition;
        if (!backend.configure(effective, ticket)) {
            std::lock_guard lock(gate);
            settingError = "画布已变化或正在处理操作，请重新确认切换";
            throw std::system_error(std::make_error_code(std::errc::operation_canceled), settingError);
        }
        std::lock_guard lock(gate);
        if (setting == SwitchSetting::Master) masterEnabled = value;
        else published.preferred = value;
        settingError.clear();
    }
    void tick(const Core::ModuleTick& event) override {
        backend.tick();
        auto m = backend.current();
        State next = readPanel();
        auto frame = keys.consume(input);
        owner.store(next.generation ? m.get() : nullptr);
        std::optional<LayerCommand> cmd;
        {
            std::lock_guard lock(gate);
            cmd.swap(command);
        }
        if (!next.generation) {
            if (hadPanel)
                overlayPort.resetLayerSelector();
            hadPanel = false;
            panelGeneration = 0;
            publishBoardState(next);
            return;
        }
        hadPanel = true;
        if (panelGeneration != next.generation) {
            panelGeneration = next.generation;
            layerNumbers.fill(0);
            opacityEditor = 0;
            hiddenWarningSequence = 0;
        }
        const auto hasLayer = [&](int id) {
            return std::any_of(next.layers.begin(), next.layers.end(), [id](const auto& layer) { return layer.id == id; });
        };
        if (cmd && overlayPort.isLayerSelectorRequestCurrent(*cmd) &&
            cmd->generation == static_cast<std::uint64_t>(next.generation) &&
            (cmd->type == LayerCommandType::Lock || cmd->revision == static_cast<std::uint64_t>(next.revision)) &&
            hasLayer(cmd->layerId)) {
            if (cmd->type == LayerCommandType::ToggleOpacityEditor)
                opacityEditor = opacityEditor == cmd->layerId ? 0 : cmd->layerId;
            else if (backend.edit(cmd->generation, next.revision, static_cast<int>(cmd->type), cmd->layerId, cmd->value))
                next = readPanel();
            else if (cmd->type == LayerCommandType::Reorder)
                overlayPort.resetLayerSelector();
        }
        for (auto& id : layerNumbers)
            if (id && !hasLayer(id)) id = 0;
        if (!hasLayer(opacityEditor)) opacityEditor = 0;
        const auto [enabled, reversed] = backend.numberKeys();
        numbersEnabled = enabled;
        const auto [panelEnabled, collapsed] = backend.panelVisibility();
        const bool acceptsInput = frame && event.isUserInputAvailable && !backend.textFocused();
        if (acceptsInput) {
            if (panelEnabled && Capabilities::isShortcutPressed(*frame, shortcuts.binding(ShortcutId::ToggleLayerPanel)))
                backend.setCollapsed(!collapsed);
            for (std::size_t i = 0; enabled && i < next.layers.size() && i < 9; ++i)
                if (frame->isPressedThisFrame('1' + static_cast<int>(i)) &&
                    backend.edit(next.generation, next.revision, 1, next.layers[reversed ? next.layers.size() - 1 - i : i].id, 0)) {
                    next = readPanel();
                    break;
                }
        }
        publishBoardState(next);
        Capabilities::LayerSelectorModel model;
        model.virtualBoard = true;
        model.opacityEditorLayerId = opacityEditor;
        model.isVisible = panelEnabled && !collapsed;
        if (panelEnabled && collapsed) {
            model.isExpandHintAnchorValid = backend.hintAnchor(model.expandHintAnchor);
            model.isShowExpandHint = model.isExpandHintAnchorValid;
        }
        model.isNumberShortcutsEnabled = enabled;
        model.toggleShortcut = shortcutBindingText(shortcuts.binding(ShortcutId::ToggleLayerPanel));
        model.isDrawingAvailable = true;
        model.generation = next.generation;
        model.revision = next.revision;
        model.selectedLayerId = next.selected;
        model.hasStatusError = next.hasError;
        std::uint64_t selectedCount = 0, totalCount = 0;
        for (const auto& l : next.layers) {
            auto index = reversed ? next.layers.size() - model.layers.size() : model.layers.size() + 1;
            auto slot = std::find(layerNumbers.begin(), layerNumbers.end(), l.id);
            if (slot == layerNumbers.end()) {
                slot = std::find(layerNumbers.begin(), layerNumbers.end(), 0);
                if (slot == layerNumbers.end()) throw std::logic_error("虚拟图层没有可分配的显示编号");
                *slot = l.id;
            }
            const auto number = std::distance(layerNumbers.begin(), slot) + 1;
            model.layers.push_back({l.id, "图层 " + std::to_string(number), l.visible,
                                    enabled && index <= 9 ? static_cast<char>('0' + index) : '\0', l.drawableCount, l.opacity, l.locked});
            totalCount += l.drawableCount;
            if (l.id == next.selected) { model.isSelectedLayerVisible = l.visible; selectedCount = l.drawableCount; }
        }
        if (!model.isSelectedLayerVisible) {
            model.status = Capabilities::ConHiddenLayerMessage;
            if (acceptsInput && frame->isPressedThisFrame(Capabilities::InputKeys::ConMouseLeft) &&
                !overlayPort.isGameMouseBlocked() && backend.pointerOverSurface(m))
                ++hiddenWarningSequence;
        } else {
            model.status = "图元：本层 " + std::to_string(selectedCount) + " / 全部 " + std::to_string(totalCount);
        }
        model.hiddenDrawWarningSequence = hiddenWarningSequence;
        if (!next.status.empty()) model.status += "\n" + next.status;
        overlayPort.publishLayerSelector(model);
    }
    void overlay() override {
        if (!editing()) return;
        auto cmd = overlayPort.renderLayerSelector();
        if (cmd) {
            std::lock_guard lock(gate);
            command = cmd;
        }
    }
    void shutdown() override {
        {
            std::lock_guard lock(gate);
            active = nullptr;
            published = {};
            confirmed.reset();
            command.reset();
        }
        owner.store(nullptr);
        if (hadPanel)
            overlayPort.resetLayerSelector();
        if (started)
            backend.stop();
        started = false;
    }
    void suspendAfterFault() noexcept override {
        try {
            shutdown();
        } catch (...) {
        }
    }

  private:
    State readPanel() const {
        State next;
        next.ticket = backend.ticket();
        next.status = backend.status();
        const auto data = backend.panel();
        if (data.empty())
            return next;
        if (data.size() < 5 || data[3] < 1 || data[3] > 16 || data.size() != 5 + 5 * static_cast<std::size_t>(data[3]) ||
            (data[4] != 0 && data[4] != 1))
            throw std::runtime_error("虚拟图层文档无效");
        next.generation = data[0];
        next.revision = data[1];
        next.selected = static_cast<int>(data[2]);
        next.hasError = data[4] != 0;
        for (std::size_t i = 5; i < data.size(); i += 5) {
            if (data[i + 4] < 0) throw std::runtime_error("虚拟图层图元数量无效");
            next.layers.push_back(
                {static_cast<int>(data[i]), data[i + 1] != 0, static_cast<int>(data[i + 2]), data[i + 3] != 0,
                 static_cast<std::uint64_t>(data[i + 4])});
        }
        return next;
    }
    void publishBoardState(State& next) {
        std::lock_guard lock(gate);
        next.preferred = published.preferred;
        next.pending = published.pending;
        if (next.status.empty() && !settingError.empty()) { next.status = settingError; next.hasError = true; }
        published = next;
    }
    template <HookPoint Point> void subscribeOutput(Output op) {
        hooks.before<OutputContext<Point>>(1, [this, op](auto& e) {
            if (!owns(e.module)) return;
            try {
                if (!backend.begin(e.module, op))
                    e.cancelOriginal();
            } catch (...) {
                e.cancelOriginal();
                throw;
            }
        });
    }
    Backend& backend;
    Capabilities::Scissors& scissors;
    Capabilities::Hooks& hooks;
    Core::SettingsPort& settingsPortRef;
    Capabilities::LayerOverlay& overlayPort;
    Capabilities::Input& input;
    Capabilities::InputCursor keys;
    Capabilities::Shortcuts& shortcuts;
    bool numbersEnabled = true;
    std::int64_t panelGeneration = 0;
    std::uint64_t hiddenWarningSequence = 0;
    std::array<int, 16> layerNumbers{};
    int opacityEditor = 0;
    bool masterEnabled = false, started = false, hadPanel = false;
    std::string settingError;
    std::optional<LayerCommand> command;
};
}
State state() {
    std::lock_guard lock(gate);
    return published;
}
bool request(SwitchSetting setting, bool enabled, std::int64_t ticket) {
    std::lock_guard lock(gate);
    if (!active || published.ticket != ticket || published.pending)
        return false;
    confirmed = SwitchRequestData{setting, enabled, ticket};
    if (!active->queueSwitch(setting, enabled)) {
        confirmed.reset();
        return false;
    }
    published.pending = true;
    return true;
}
void applyMaster(bool enabled) {
    if (active) active->applySwitch(SwitchSetting::Master, enabled);
}
bool owns(DrawModuleRef m) noexcept {
    return m && owner.load() == m.get();
}
bool editing() noexcept {
    return owner.load() != nullptr;
}
bool clearing() noexcept {
    return changing.load();
}
}

STROKORA_MODULE_ENTRY(Strokora::Core::ActivationPolicy::Automatic, Strokora::Core::PersistencePolicy::Persistent, true, 11,
                      Strokora::Game::Capability::Ui | Strokora::Game::Capability::Hooks |
                          Strokora::Game::Capability::Input | Strokora::Game::Capability::Scissors |
                          Strokora::Game::Capability::Shortcuts,
                      "", "使用虚拟图层", "在接龙、漫画分镜和佳作簿使用独立的虚拟画板", "", 11,
                      Strokora::Core::ModuleControl::None, std::make_unique<Strokora::Game::VirtualLayers::Module>(context))
