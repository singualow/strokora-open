#include "runtime/game/module.h"
#include "runtime/defaults.h"
#include "runtime/game/configurable.h"
#include "runtime/game/contract/subscriptions.h"
#include "runtime/game/contract/input.h"
#include "runtime/game/contract/tools.h"
#include "modules/drag_scissors/contract.h"
#include "modules/native_layers/contract/session.h"
#include "modules/native_layers/contract/editing.h"
#include "modules/native_layers/contract/presentation.h"
#include "modules/native_layers/contract/overlay.h"
#include "modules/native_layers/contract/settings.h"
#include "modules/native_layers/contract/pen.h"
#include "runtime/game/contract/drawing.h"
#include "modules/virtual_layers/contract.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace Strokora::Game {

using namespace Events;
using namespace Capabilities;

namespace {

constexpr int ConFreshNativeLayerDocument = 1;
constexpr int ConNativeLayerPanelHidden = 2;
constexpr int ConFaultedNativeLayerDocument = 3;
constexpr std::array<int, 9> ConLayerShortcutKeys{
    '1', '2', '3', '4', '5', '6', '7', '8', '9'};

constexpr std::size_t layerIndexForShortcut(
    std::size_t shortcutIndex,
    std::size_t layerCount,
    bool isReversed) noexcept {
    if (shortcutIndex >= layerCount ||
        shortcutIndex >= ConLayerShortcutKeys.size()) {
        return layerCount;
    }
    return isReversed
        ? layerCount - shortcutIndex - 1
        : shortcutIndex;
}

constexpr char shortcutForLayer(
    std::size_t layerIndex,
    std::size_t layerCount,
    bool isReversed) noexcept {
    if (layerIndex >= layerCount)
        return '\0';

    const std::size_t shortcutIndex = isReversed
        ? layerCount - layerIndex - 1
        : layerIndex;
    if (shortcutIndex >= ConLayerShortcutKeys.size())
        return '\0';
    return static_cast<char>(ConLayerShortcutKeys[shortcutIndex]);
}

static_assert(layerIndexForShortcut(0, 3, false) == 0);
static_assert(layerIndexForShortcut(1, 3, false) == 1);
static_assert(layerIndexForShortcut(2, 3, false) == 2);
static_assert(layerIndexForShortcut(0, 3, true) == 2);
static_assert(layerIndexForShortcut(1, 3, true) == 1);
static_assert(layerIndexForShortcut(2, 3, true) == 0);
static_assert(shortcutForLayer(0, 3, false) == '1');
static_assert(shortcutForLayer(1, 3, false) == '2');
static_assert(shortcutForLayer(2, 3, false) == '3');
static_assert(shortcutForLayer(0, 3, true) == '3');
static_assert(shortcutForLayer(1, 3, true) == '2');
static_assert(shortcutForLayer(2, 3, true) == '1');
static_assert(shortcutForLayer(8, 16, false) == '9');
static_assert(shortcutForLayer(9, 16, false) == '\0');
static_assert(shortcutForLayer(7, 16, true) == '9');
static_assert(shortcutForLayer(6, 16, true) == '\0');
static_assert(layerIndexForShortcut(0, 16, false) == 0);
static_assert(layerIndexForShortcut(0, 16, true) == 15);
static_assert(layerIndexForShortcut(8, 16, true) == 7);
static_assert(layerIndexForShortcut(9, 16, true) == 16);

class NativeLayersPlugin final : public GameModule {
public:
    explicit NativeLayersPlugin(const Core::ModuleServices& context)
        : _session(context.service<Capabilities::LayerSession>()),
          _editing(context.service<Capabilities::LayerEditing>()),
          _panel(context.service<Capabilities::LayerPresentation>()),
          _scissors(context.service<Capabilities::Scissors>()),
          _hooks(context.service<Capabilities::Hooks>()),
          _input(context.service<Capabilities::Input>()),
          _overlay(context.service<Capabilities::LayerOverlay>()),
          _shortcuts(context.service<Capabilities::Shortcuts>()),
          _settings(context.service<Core::SettingsPort>()) {
        resetDocument();
    }

    std::vector<Core::SettingDefinition> settings() const override { return NativeLayerSettings::definitions(); }

    Core::Result applySetting(Core::SettingId id, const Core::SettingValue& value) override {
        const auto definitions = settings();
        const auto found = std::find_if(definitions.begin(), definitions.end(),
            [id](const auto& definition) { return definition.id == id; });
        if (found == definitions.end() || !found->accepts(value))
            return Core::Result::failure("无效的原生图层设置");
        if (id == NativeLayerSettings::ConPenPanel.id) {
            LayerPenInput::panelEnabled.store(std::get<bool>(value));
            return Core::Result::ok();
        }
        if (id == NativeLayerSettings::ConDefaultLayer.id || id == NativeLayerSettings::ConEnabled.id) {
            const int layerId = id == NativeLayerSettings::ConDefaultLayer.id ? std::get<int>(value) : _defaultLayerId;
            const bool enabled = id == NativeLayerSettings::ConEnabled.id ? std::get<bool>(value) : _controlsEnabled.load();
            if (_session.tickNativeLayers({}, enabled ? layerId : NativeLayerSettings::ConDefaultLayerId) != 0)
                return Core::Result::failure("无法同步默认图层设置");
            if (id == NativeLayerSettings::ConDefaultLayer.id) {
                _defaultLayerId = layerId;
                return Core::Result::ok();
            }
        }
        persistPendingPanelGeometry();
        if (id == NativeLayerSettings::ConEnabled.id) {
            try {
                VirtualLayers::applyMaster(std::get<bool>(value));
            } catch (...) {
                _session.tickNativeLayers({}, _controlsEnabled.load() ? _defaultLayerId : NativeLayerSettings::ConDefaultLayerId);
                throw;
            }
            _controlsEnabled.store(std::get<bool>(value));
        }
        else if (id == NativeLayerSettings::ConPanelEnabled.id) _panelEnabled.store(std::get<bool>(value));
        else _isVisible.store(!std::get<bool>(value));
        _overlay.resetLayerSelector();
        _inputFrames.synchronize(_input);
        std::lock_guard<std::mutex> lock(_commandMutex);
        _pendingCommands.clear();
        return Core::Result::ok();
    }

    Core::Result initialize() override {
        if (!_session.isNativeLayerBridgeReady()) {
            return Core::Result::failure(
                "native layer bridge is unavailable");
        }

        _hooks.after<CreateNewLineContext>(
            220,
            [this](CreateNewLineContext& context) {
                if (!hasModuleOwnership(context.drawModule))
                    return;
                _editing.trackNativeLayerActiveDrawables(
                    context.drawModule);
            });

        _hooks.after<ActivateToolContext>(
            220,
            [this](ActivateToolContext& context) {
                if (hasModuleOwnership(context.drawModule)) {
                    _editing.trackNativeLayerActiveDrawables(
                        context.drawModule);
                }
            });

        _hooks.before<FinishShapeContext>(20, [this](FinishShapeContext& context) {
            if (context.shouldCallOriginal() && _editing.finishComicShape(context.shapeCreator))
                context.cancelOriginal();
        });

        _hooks.after<ShapeUpdateContext>(
            220,
            [this](ShapeUpdateContext&) {
                const DrawModuleRef module = _session.drawModule();
                if (!hasModuleOwnership(module))
                    return;
                _editing.trackNativeLayerActiveDrawables(
                    module);
            });

        _hooks.before<FinishDrawableContext>(
            220,
            [this](FinishDrawableContext& context) {
                if (!hasModuleOwnership(context.drawModule))
                    return;
                _editing.trackNativeLayerDrawable(
                    context.drawModule,
                    context.drawable);
            });

        _hooks.after<DrawUndoContext>(
            220,
            [this](DrawUndoContext& context) {
                if (!context.isOriginalCalled() || !hasModuleOwnership(context.drawModule))
                    return;
                _editing.completeNativeLayerHistoryMutation(
                    context.drawModule);
            });

        _hooks.before<ExecuteClearContext>(
            20,
            [this](ExecuteClearContext& context) {
                if (
                    !context.shouldCallOriginal() ||
                    !hasModuleOwnership(context.drawModule)) {
                    return;
                }
                if (!_editing.usesNativeLayerPreciseClear(context.drawModule)) return;
                if (_clearPairCount == _clearPairs.size()) {
                    context.cancelOriginal();
                    failDocument("图层清空回调配对已满，已停止当前会话编辑");
                    return;
                }
                const auto operation = _editing.beginNativeLayerClear(
                    context.drawModule, context.isSync);
                if (operation) {
                    _clearPairs[_clearPairCount++] = {&context, operation};
                    context.isSync = false;
                } else {
                    context.cancelOriginal();
                }
            });

        _hooks.after<ExecuteClearContext>(
            220,
            [this](ExecuteClearContext& context) {
                for (std::size_t index = _clearPairCount; index != 0; --index) {
                    if (_clearPairs[index - 1].invocation != &context) continue;
                    const auto operation = _clearPairs[index - 1].operation;
                    for (std::size_t next = index; next < _clearPairCount; ++next)
                        _clearPairs[next - 1] = _clearPairs[next];
                    --_clearPairCount;
                    _editing.completeNativeLayerClear(
                        context.drawModule, operation, context.isOriginalCalled());
                    break;
                }
            });

        _hooks.after<ChainCanDrawContext>(
            220,
            [this](ChainCanDrawContext& context) {
                if (
                    !hasModuleOwnership(context.drawModule) ||
                    (_isSelectedLayerVisible.load(
                        std::memory_order_acquire))) {
                    return;
                }
                context.overrideReturn(false);
            });

        _hooks.after<SyncCanDrawContext>(220, [this](SyncCanDrawContext& context) {
            if (hasModuleOwnership(context.drawModule) &&
                !_isSelectedLayerVisible.load(std::memory_order_acquire))
                context.overrideReturn(false);
        });
        _hooks.before<SendDrawingMessageContext>(200, [this](SendDrawingMessageContext& context) {
            if (context.shouldCallOriginal() &&
                _editing.suppressHiddenNativeLayerMessage(context.controller, context.message))
                context.cancelOriginal();
        });

        _hooks.after<DrawCanDrawContext>(
            220,
            [this](DrawCanDrawContext& context) {
                if (
                    !hasModuleOwnership(context.drawModule) ||
                    (_isSelectedLayerVisible.load(
                        std::memory_order_acquire))) {
                    return;
                }
                context.overrideReturn(false);
            });

        _hooks.after<LayerPreventDrawContext>(
            220,
            [this](LayerPreventDrawContext& context) {
                if (
                    !hasModuleOwnership(context.drawModule) ||
                    (_isSelectedLayerVisible.load(
                        std::memory_order_acquire))) {
                    return;
                }
                context.overrideReturn(true);
            });

        _hooks.before<ScissorPointerEnterContext>(
            20,
            [this](ScissorPointerEnterContext& context) {
                DrawModuleRef module;
                DrawableRef drawable;
                if (!_scissors.readScissorTarget(
                        context.lineEraser,
                        module,
                        drawable) ||
                    !hasModuleOwnership(module)) {
                    return;
                }
                if (!_editing.isDrawableInSelectedNativeLayer(
                        module, drawable)) {
                    context.cancelOriginal();
                }
            });

        _hooks.after<GetOwnedDrawablesContext>(
            220,
            [this](GetOwnedDrawablesContext& context) {
                if (
                    !hasModuleOwnership(context.drawModule) ||
                    !context.hasReturnValue()) {
                    return;
                }
                const DrawableListRef filtered =
                    _editing.filterNativeLayerDrawables(
                        context.drawModule,
                        *context.returnValue());
                if (filtered)
                    context.overrideReturn(filtered);
            });

        _hooks.after<GetLayerOwnedDrawablesContext>(
            220,
            [this](GetLayerOwnedDrawablesContext& context) {
                if (
                    !hasModuleOwnership(context.drawModule) ||
                    !context.hasReturnValue()) {
                    return;
                }
                const DrawableListRef filtered =
                    _editing.filterNativeLayerDrawables(
                        context.drawModule,
                        *context.returnValue());
                if (filtered)
                    context.overrideReturn(filtered);
            });

        _hooks.before<PaletteUpdateContext>(
            20,
            [this](PaletteUpdateContext& context) {
                if (_controlsEnabled.load(std::memory_order_acquire) && _numberShortcutsEnabled.load(
                        std::memory_order_acquire) &&
                    _isDrawingAvailable.load(
                        std::memory_order_acquire)) {
                    context.cancelOriginal();
                }
            });
        _hooks.after<DrawRedoContext>(220, [this](DrawRedoContext& context) {
            if (context.isOriginalCalled() && hasModuleOwnership(context.drawModule))
                _editing.completeNativeLayerHistoryMutation(context.drawModule);
        });
        _hooks.before<DrawUpdateContext>(20, [this](DrawUpdateContext& context) {
            if (hasModuleOwnership(context.drawModule) &&
                !_isSelectedLayerVisible.load(std::memory_order_acquire))
                context.cancelOriginal();
        });
        return Core::Result::ok();
    }

    Core::Result configChanged(
        ConfigKey key,
        bool value) override {
        if (key == ConfigKey::VirtualLayerNumberShortcuts) {
            _numberShortcutsEnabled.store(
                value, std::memory_order_release);
            return Core::Result::ok();
        }
        if (key == ConfigKey::VirtualLayerReverseNumberShortcuts) {
            _reverseNumberShortcuts.store(
                value, std::memory_order_release);
            return Core::Result::ok();
        }
        return Core::Result::failure(
            "unknown native-layer boolean config");
    }

    Core::Result enable() override {
        _activeModule.store(nullptr, std::memory_order_release);
        _session.resetNativeLayers();
        _isDrawingAvailable.store(false, std::memory_order_release);
        restorePanelSettings();
        _inputFrames.synchronize(_input);
        resetDocument();
        return Core::Result::ok();
    }

    Core::Result disable() override {
        _overlay.resetLayerSelector();
        _activeModule.store(nullptr, std::memory_order_release);
        _session.resetNativeLayers();
        _isDrawingAvailable.store(false, std::memory_order_release);
        _isChainModule.store(false, std::memory_order_release);
        resetHintAnchor();
        resetDocument();
        return Core::Result::ok();
    }

    void prepareShutdown() noexcept override {
        _overlay.resetLayerSelector();
    }

    void suspendAfterFault() noexcept override {
        _overlay.resetLayerSelector();
    }

    void tick(const Core::ModuleTick& event) override {
        persistPendingPanelGeometry();
        if (VirtualLayers::editing()) {
            _activeModule.store(nullptr);
            _isDrawingAvailable.store(false);
            return;
        }
        tickDrawing(event);
        publishPresentation();
    }

    void tickDrawing(const Core::ModuleTick& event) {
        const int defaultLayerId = _controlsEnabled.load() ? _defaultLayerId : NativeLayerSettings::ConDefaultLayerId;
        const DrawModuleRef drawModule = _session.drawModule();
        if (!drawModule) {
            _session.tickNativeLayers(
                {}, defaultLayerId);
            _activeModule.store(
                nullptr, std::memory_order_release);
            _isDrawingAvailable.store(
                false, std::memory_order_release);
            _isChainModule.store(
                false, std::memory_order_release);
            resetHintAnchor();
            _isHiddenDrawWarningRequested.store(
                false, std::memory_order_release);
            return;
        }

        const int tickResult = _session.tickNativeLayers(
            drawModule, defaultLayerId);
        const bool isSupported = tickResult >= 0;
        const bool isChainModule =
            isSupported &&
            _session.isNativeLayerChainModule(drawModule);
        _isChainModule.store(
            isChainModule, std::memory_order_release);
        const bool supportsMinimizedHint = isChainModule ||
            (isSupported && _editing.usesNativeLayerPreciseClear(drawModule));
        Capabilities::LayerHintAnchor hintAnchor;
        const bool isExpandHintAnchorValid =
            supportsMinimizedHint && tickResult != ConNativeLayerPanelHidden &&
            !_isVisible.load(std::memory_order_relaxed) &&
            _panel.tryGetNativeLayerExpandHintAnchor(hintAnchor);
        if (isExpandHintAnchorValid) hintAnchor.isBadgeTopLeft = !isChainModule && !hintAnchor.isBadgeCenter;
        {
            std::lock_guard<std::mutex> lock(_modelMutex);
            _hintAnchor = isExpandHintAnchorValid ? hintAnchor : Capabilities::LayerHintAnchor{};
        }
        const bool isPanelAvailable =
            isSupported &&
            tickResult != ConNativeLayerPanelHidden;
        _isDrawingAvailable.store(
            isPanelAvailable, std::memory_order_release);
        _activeModule.store(
            isPanelAvailable ? drawModule.get() : nullptr,
            std::memory_order_release);
        if (!isSupported) {
            _isHiddenDrawWarningRequested.store(
                false, std::memory_order_release);
            return;
        }

        if (tickResult == ConFreshNativeLayerDocument)
            resetDocument();
        if (tickResult == ConFaultedNativeLayerDocument) {
            if (!_hasDocumentFault.load(std::memory_order_acquire))
                failDocument("图层文档发布失败，当前会话已停止编辑");
            receiveNativeStatus();
            return;
        }
        if (!isPanelAvailable) {
            _isHiddenDrawWarningRequested.store(
                false, std::memory_order_release);
            std::lock_guard<std::mutex> lock(_commandMutex);
            _pendingCommands.clear();
            return;
        }

        if (!refreshDocument(drawModule)) {
            failDocument("图层文档快照读取失败，当前会话已停止编辑");
            return;
        }
        if (!publishPresentation()) return;
        if (_controlsEnabled.load() && _panelEnabled.load() && _isVisible.load())
            applyPendingCommands(drawModule);
        const auto inputFrame = _inputFrames.consume(_input);
        if (event.isUserInputAvailable && !_session.isGameTextInputFocused() && inputFrame) {
            const Capabilities::InputFrame& input = *inputFrame;
            if (!_isSelectedLayerVisible.load(
                    std::memory_order_acquire) &&
                input.isPressedThisFrame(InputKeys::ConMouseLeft) &&
                !_overlay.isGameMouseBlocked() &&
                _session.isPointerOverNativeLayerDrawSurface(
                    drawModule)) {
                _isHiddenDrawWarningRequested.store(
                    true,
                    std::memory_order_release);
            }
            const bool togglePressed = _controlsEnabled.load() && _panelEnabled.load() && isShortcutPressed(
                input, _shortcuts.binding(ShortcutId::ToggleLayerPanel));
            std::size_t requested = ConLayerShortcutKeys.size();
            if (_controlsEnabled.load() && _numberShortcutsEnabled.load(std::memory_order_acquire)) {
                for (std::size_t index = 0; index < ConLayerShortcutKeys.size(); ++index)
                    if (input.isPressedThisFrame(ConLayerShortcutKeys[index])) requested = index;
            }
            if (togglePressed || requested < ConLayerShortcutKeys.size()) {
                if (togglePressed) {
                    _settings.submit(NativeLayerSettings::ConCollapsed.id,
                        _isVisible.load(std::memory_order_relaxed));
                }
                if (requested < ConLayerShortcutKeys.size()) {
                    LayerCommand command;
                    {
                        std::lock_guard<std::mutex> lock(_modelMutex);
                        const auto index = layerIndexForShortcut(requested, _document.layers.size(),
                            _reverseNumberShortcuts.load(std::memory_order_acquire));
                        if (index < _document.layers.size()) {
                            command.type = LayerCommandType::Select;
                            command.layerId = _document.layers[index].id;
                            command.generation = _document.generation;
                            command.revision = _document.revision;
                        }
                    }
                    if (command) submitCommand(drawModule, command);
                }
            }
        }

        receiveNativeStatus();
    }

    void receiveNativeStatus() {
        std::string status = _session.nativeLayerStatus();
        if (status.empty()) return;
        std::lock_guard<std::mutex> lock(_modelMutex);
        _status = std::move(status);
        _statusIsError = _hasDocumentFault.load(std::memory_order_acquire);
    }

    bool publishPresentation() try {
        Capabilities::LayerSelectorModel model;
        model.isVisible =
            _controlsEnabled.load() && _panelEnabled.load() && _isVisible.load(std::memory_order_relaxed);
        model.isDrawingAvailable =
            _isDrawingAvailable.load(std::memory_order_acquire);
        if (_isHiddenDrawWarningRequested.exchange(false, std::memory_order_acq_rel))
            ++_hiddenWarningSequence;
        model.hiddenDrawWarningSequence = _hiddenWarningSequence;
        model.isNumberShortcutsEnabled = _controlsEnabled.load() && _numberShortcutsEnabled.load(std::memory_order_acquire);
        model.toggleShortcut = shortcutBindingText(_shortcuts.binding(ShortcutId::ToggleLayerPanel));
        model.isShowExpandHint =
            _controlsEnabled.load() && _panelEnabled.load() && !model.isVisible &&
            model.isDrawingAvailable;
        const bool areNumberShortcutsReversed =
            _reverseNumberShortcuts.load(std::memory_order_acquire);
        {
            std::lock_guard<std::mutex> lock(_modelMutex);
            model.expandHintAnchor = _hintAnchor;
            model.isExpandHintAnchorValid = _hintAnchor.viewportWidth > 0 && _hintAnchor.viewportHeight > 0;
            model.isShowExpandHint = model.isShowExpandHint && model.isExpandHintAnchorValid;
            model.isExpandHintTopLeft = !_isChainModule.load(std::memory_order_acquire) && !model.isExpandHintAnchorValid;
            model.generation = _document.generation;
            model.revision = _document.revision;
            model.selectedLayerId = _document.selectedLayerId;
            const auto selected = std::find_if(_document.layers.begin(), _document.layers.end(),
                [this](const LayerEntry& layer) { return layer.id == _document.selectedLayerId; });
            model.isSelectedLayerVisible = selected != _document.layers.end() && selected->isVisible;
            if (!_status.empty()) model.status = _status;
            else {
                std::uint64_t selectedCount = 0, totalCount = 0;
                for (const auto& layer : _document.layers) {
                    totalCount += layer.drawableCount;
                    if (layer.id == _document.selectedLayerId) selectedCount = layer.drawableCount;
                }
                model.status = "图元：本层 " + std::to_string(selectedCount) + " / 全部 " + std::to_string(totalCount);
            }
            model.hasStatusError = _statusIsError || _hasDocumentFault.load(std::memory_order_acquire);
            model.layers.reserve(_document.layers.size());
            for (std::size_t layerIndex = 0;
                 layerIndex < _document.layers.size();
                 ++layerIndex) {
                const LayerEntry& layer = _document.layers[layerIndex];
                model.layers.push_back(
                    {layer.id,
                     areNumberShortcutsReversed
                         ? "图层 " + std::to_string(_document.layers.size() - layerIndex)
                         : layer.name,
                     layer.isVisible,
                     model.isNumberShortcutsEnabled
                         ? shortcutForLayer(layerIndex, _document.layers.size(), areNumberShortcutsReversed)
                         : '\0'});
            }
        }

        _overlay.publishLayerSelector(model);
        return true;
    } catch (...) {
        _overlay.resetLayerSelector();
        if (!_hasDocumentFault.load(std::memory_order_acquire))
            failDocument("图层界面发布失败，当前会话已停止编辑");
        return false;
    }

    void overlay() override {
        if (VirtualLayers::editing()) return;
        Capabilities::LayerCommand command = _overlay.renderLayerSelector();
        if (command) {
            std::lock_guard<std::mutex> lock(_commandMutex);
            if (_pendingCommands.size() < ConMaximumPendingCommands)
                _pendingCommands.push_back(std::move(command));
            else
                _commandQueueFull.store(true, std::memory_order_release);
        }
    }

    void shutdown() override {
        persistPendingPanelGeometry();
        _overlay.resetLayerSelector();
        _session.resetNativeLayers();
        _activeModule.store(nullptr, std::memory_order_release);
        _isDrawingAvailable.store(false, std::memory_order_release);
        _isChainModule.store(false, std::memory_order_release);
        resetHintAnchor();
        _isHiddenDrawWarningRequested.store(
            false, std::memory_order_release);
        {
            std::lock_guard<std::mutex> lock(_commandMutex);
            _pendingCommands.clear();
        }
    }

private:
    void restorePanelSettings() {
        _overlay.resetLayerSelectorGeometry();
        for (bool virtualBoard : {false, true}) {
            std::uint16_t x = 0, y = 0, width = 0, height = 0;
            if (_panel.loadNativeLayerPanelGeometry(x, y, width, height, virtualBoard))
                _overlay.restoreLayerSelectorGeometry(x, y, width, height, virtualBoard);
        }
    }

    void persistPendingPanelGeometry() {
        std::uint16_t x = 0, y = 0, width = 0, height = 0;
        for (bool virtualBoard : {false, true}) {
            if (_overlay.consumeLayerSelectorGeometry(x, y, width, height, virtualBoard))
                _panel.saveNativeLayerPanelGeometry(x, y, width, height, virtualBoard);
        }
    }

    bool hasModuleOwnership(DrawModuleRef module) const noexcept {
        return module && !VirtualLayers::clearing() && !VirtualLayers::owns(module) &&
               _activeModule.load(std::memory_order_acquire) ==
                   module.get();
    }

    void resetHintAnchor() {
        std::lock_guard<std::mutex> lock(_modelMutex);
        _hintAnchor = {};
    }

    void resetDocument() {
        _clearPairCount = 0;
        _isHiddenDrawWarningRequested.store(false, std::memory_order_release);
        _hasDocumentFault.store(false, std::memory_order_release);
        _commandQueueFull.store(false, std::memory_order_release);
        std::scoped_lock lock(_modelMutex, _commandMutex);
        _document = {};
        _status.clear();
        _statusIsError = false;
        _pendingCommands.clear();
        publishSelectionLocked();
    }

    void failDocument(std::string message) {
        _hasDocumentFault.store(true, std::memory_order_release);
        _isSelectedLayerVisible.store(false, std::memory_order_release);
        _session.stopNativeLayerEditing(_session.drawModule());
        std::lock_guard<std::mutex> lock(_modelMutex);
        _status = std::move(message);
        _statusIsError = true;
    }

    bool refreshDocument(DrawModuleRef module) {
        LayerDocumentSnapshot snapshot;
        if (!_session.readNativeLayerDocument(module, snapshot)) return false;
        for (auto& layer : snapshot.layers) layer.name = "图层 " + std::to_string(layer.id);
        std::lock_guard<std::mutex> lock(_modelMutex);
        if ((snapshot.generation != _document.generation || snapshot.drawableRevision != _document.drawableRevision) &&
            !_hasDocumentFault.load(std::memory_order_acquire)) {
            _status.clear();
            _statusIsError = false;
        }
        const auto selected = std::find_if(snapshot.layers.begin(), snapshot.layers.end(),
            [&snapshot](const LayerEntry& layer) { return layer.id == snapshot.selectedLayerId; });
        if (selected != snapshot.layers.end() && !selected->isVisible &&
            (snapshot.selectedLayerId != _document.selectedLayerId ||
             snapshot.generation != _document.generation || isSelectedVisibleLocked()) &&
            !_hasDocumentFault.load(std::memory_order_acquire)) {
            _status = ConHiddenLayerMessage;
            _statusIsError = false;
        } else if (selected != snapshot.layers.end() && selected->isVisible &&
            _status == ConHiddenLayerMessage && !_hasDocumentFault.load(std::memory_order_acquire)) {
            _status.clear();
            _statusIsError = false;
        }
        _document = std::move(snapshot);
        publishSelectionLocked();
        return true;
    }

    void applyPendingCommands(DrawModuleRef module) {
        std::vector<LayerCommand> commands;
        {
            std::lock_guard<std::mutex> lock(_commandMutex);
            commands.swap(_pendingCommands);
        }
        const bool overflow = _commandQueueFull.exchange(false, std::memory_order_acq_rel);
        for (const auto& command : commands) {
            if (_hasDocumentFault.load(std::memory_order_acquire)) break;
            if (_overlay.isLayerSelectorRequestCurrent(command)) submitCommand(module, command);
            else {
                std::lock_guard<std::mutex> lock(_modelMutex);
                _status = "图层布局已更新，请重试";
                _statusIsError = true;
            }
        }
        if (overflow && !_hasDocumentFault.load(std::memory_order_acquire)) {
            std::lock_guard<std::mutex> lock(_modelMutex);
            _status = "图层请求队列已满，请重试";
            _statusIsError = true;
        }
    }

    void submitCommand(DrawModuleRef module, const LayerCommand& command) {
        if (_hasDocumentFault.load(std::memory_order_acquire)) return;
        const auto result = _session.applyNativeLayerCommand(module, command);
        if (result == LayerEditResult::PublishedFault) {
            failDocument("图层变更发布后失败，已保留变更并停止当前会话编辑");
            return;
        }
        if (!refreshDocument(module)) {
            failDocument("图层文档快照读取失败，当前会话已停止编辑");
            return;
        }
        if (result != LayerEditResult::Applied && result != LayerEditResult::Unchanged) {
            std::lock_guard<std::mutex> lock(_modelMutex);
            _status = "图层命令未应用，请重试（" + std::to_string(static_cast<int>(result)) + "）";
            _statusIsError = true;
        }
    }

    bool isSelectedVisibleLocked() const {
        const auto layer = std::find_if(_document.layers.begin(), _document.layers.end(),
            [this](const LayerEntry& entry) { return entry.id == _document.selectedLayerId; });
        return layer != _document.layers.end() && layer->isVisible && !_hasDocumentFault.load(std::memory_order_acquire);
    }

    void publishSelectionLocked() {
        _isSelectedLayerVisible.store(isSelectedVisibleLocked(), std::memory_order_release);
    }

    Capabilities::LayerSession& _session;
    Capabilities::LayerEditing& _editing;
    Capabilities::LayerPresentation& _panel;
    Capabilities::Scissors& _scissors;
    Capabilities::Hooks& _hooks;
    Capabilities::Input& _input;
    Capabilities::InputCursor _inputFrames;
    Capabilities::LayerOverlay& _overlay;
    Capabilities::Shortcuts& _shortcuts;
    Core::SettingsPort& _settings;

    struct ClearPair {
        const ExecuteClearContext* invocation = nullptr;
        LayerClearOperation operation;
    };
    std::array<ClearPair, 32> _clearPairs{};
    std::size_t _clearPairCount = 0;

    std::atomic<bool> _isVisible{true};
    std::atomic<bool> _controlsEnabled{true}, _panelEnabled{true};
    int _defaultLayerId = NativeLayerSettings::ConDefaultLayerId;
    std::atomic<bool> _isDrawingAvailable{false};
    std::atomic<bool> _isChainModule{false};
    std::atomic<bool> _isSelectedLayerVisible{true};
    std::atomic<bool> _isHiddenDrawWarningRequested{false};
    std::uint64_t _hiddenWarningSequence = 0;
    std::atomic<bool> _numberShortcutsEnabled{
        Strokora::SwitchDefaults::VirtualLayerNumberShortcuts};
    std::atomic<bool> _reverseNumberShortcuts{
        Strokora::SwitchDefaults::VirtualLayerReverseNumberShortcuts};
    std::atomic<bool> _hasDocumentFault{false};
    std::atomic<bool> _commandQueueFull{false};
    std::atomic<void*> _activeModule{nullptr};

    mutable std::mutex _modelMutex;
    Capabilities::LayerHintAnchor _hintAnchor;
    LayerDocumentSnapshot _document;
    bool _statusIsError = false;
    std::string _status;

    static constexpr std::size_t ConMaximumPendingCommands = 32;
    std::mutex _commandMutex;
    std::vector<Capabilities::LayerCommand> _pendingCommands;
};

}

}

STROKORA_MODULE_ENTRY(
    Core::ActivationPolicy::Automatic,
    Core::PersistencePolicy::Persistent,
    true,
    10,
    Capability::Layers | Capability::Scissors |
        Capability::Hooks | Capability::Input |
        Capability::Ui | Capability::Shortcuts,
    "enhancements",
    "分层图层控制",
    "管理原生三层和虚拟图层的绘画与切换",
    "",
    10,
    Strokora::Core::ModuleControl::None,
    std::make_unique<Strokora::Game::NativeLayersPlugin>(context))
