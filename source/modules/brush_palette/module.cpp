#include "modules/brush_palette/contract.h"
#include "runtime/game/module.h"
#include "runtime/game/contract/drawing.h"
#include "runtime/game/contract/tools.h"
#include "runtime/game/contract/subscriptions.h"
#include "runtime/game/contract/input.h"
#include "runtime/game/contract/ui.h"
#include <algorithm>
#include <string>

namespace Strokora::Game::BrushPalette {
namespace {

class PaletteModule final : public Core::IModule {
public:
    explicit PaletteModule(const Core::ModuleServices& services)
        : _backend(services.service<Backend>()), _overlay(services.service<Overlay>()),
          _settings(services.service<Core::SettingsPort>()), _hooks(services.service<Capabilities::Hooks>()),
          _undo(services.service<Capabilities::Undo>()), _ui(services.service<Capabilities::Ui>()), _input(services.service<Capabilities::Input>()) {
        for (int row = 0; row < ConCount; ++row)
            _profiles[row] = ConPresets[row].defaults();
    }

    std::vector<Core::SettingDefinition> settings() const override {
        std::vector<Core::SettingDefinition> definitions;
        for (int row = 0; row < ConCount; ++row) {
            const auto& preset = ConPresets[row];
            for (int column = 0; column < ConFields; ++column) {
                const auto option = preset.field(column);
                if (!option.key) continue;
                definitions.push_back({Core::ModuleIds::ConBrushPalette, key(row, column).id,
                    std::string("STROKORA_PluginConfig_brush_palette.") + preset.key + "." + option.key,
                    Core::SettingType::Integer, option.initial, option.minimum, option.maximum,
                    std::string(preset.title) + " · " + option.label, {}});
            }
        }
        definitions.push_back({Core::ModuleIds::ConBrushPalette, ConLastBrush.id,
            "STROKORA_PluginConfig_brush_palette.last_brush", Core::SettingType::Integer,
            0, 0, ConCount - 1, "上次使用的笔刷", {}});
        return definitions;
    }

    Core::Result applySetting(Core::SettingId id, const Core::SettingValue& proposed) override {
        const int row = (id.value - 1) / ConFields;
        const int column = (id.value - 1) % ConFields;
        const auto* value = std::get_if<int>(&proposed);
        if (id == ConLastBrush.id) {
            if (!value || *value < 0 || *value >= ConCount)
                return Core::Result::failure("未知笔刷");

            _lastBrush = *value == static_cast<int>(Kind::Push) ? static_cast<int>(Kind::Ordinary) : *value;
            return Core::Result::ok();
        }
        if (!id.value || row >= ConCount || !value)
            return Core::Result::failure("未知笔刷设置");
        const auto option = ConPresets[row].field(column);
        if (!option.key || *value < option.minimum || *value > option.maximum)
            return Core::Result::failure("笔刷参数超出范围");
        _profiles[row][column] = *value;
        if (row == _model.selected) {
            _changed = true;
            if (!column) _restoreSize = true;
        }
        return Core::Result::ok();
    }

    Core::Result initialize() override {
        if (!_backend.ready()) return Core::Result::failure("笔刷工具桥不可用");

        _hooks.before<Events::DrawUpdateContext>(40, [this](auto& event) {
            if (!event.shouldCallOriginal()) return;
            const int tool = _model.anchor.activeTool();
            const bool available = _available && !_ui.isGameMouseBlocked();
            if (tool == ConGradient || tool == ConRegionGradient) {
                auto capture = _undo.begin();
                if (_backend.push(event.drawModule, available)) event.cancelOriginal();
            } else if ((_model.selected == static_cast<int>(Kind::Push) || tool >= ConSelection) &&
                       _backend.push(event.drawModule, available)) {
                event.cancelOriginal();
            }
        });

        _hooks.after<Events::CreateNewLineContext>(305, [this](auto& event) {
            if ((_model.selected || _profiles[0][ConTintColumn] < 100) && event.isOriginalCalled()) _backend.start(event.drawModule);
        });
        return Core::Result::ok();
    }

    void tick(const Core::ModuleTick& event) override {
        _available = event.isUserInputAvailable;
        auto input = _frames.consume(_input);
        auto command = _overlay.consumeBrushCommand();
        auto anchor = _backend.tick(_available, _model.open, command.options);
        if (!anchor.visible() || anchor.session != _model.anchor.session) command = {};
        if (anchor.session != _model.anchor.session) {
            _profiles[0][ConTintColumn] = ConPresets[0].field(ConTintColumn).initial;
            _model = {};
            if (anchor.session) _model.selected = rememberedBrush(anchor);
            _changed = _restoreSize = true;
            _lastSize = 0;
        }
        _model.anchor = anchor;
        if (!anchor.visible() && !anchor.size) {
            _overlay.publishBrushPalette(_model);
            return;
        }
        if (!anchor.brush()) _model.details = false;
        if (anchor.clicked() && !anchor.busy()) {
            _model.open = !_model.open;
            _model.details = false;
        }
        if (_model.selected == static_cast<int>(Kind::Push) && !anchor.canPush() && !anchor.busy()) {
            _model.selected = rememberedBrush(anchor);
            _model.details = false;
            _changed = _restoreSize = true;
        }
        if (anchor.brush() && _restoreSize && _lastSize && _lastSize != anchor.size) {

            _restoreSize = false;
        }
        if (anchor.brush() && !_restoreSize && anchor.size > 0 && _lastSize != anchor.size) {

            if (_lastSize && _profiles[_model.selected][0] != anchor.size)
                request(0, anchor.size);
            _lastSize = anchor.size;
        }
        updateProfile();
        _overlay.publishBrushPalette(_model);
        if (_model.open && input && input->isPressedThisFrame(0x1b) && _available)
            command.action = Command::Action::Back;
        if (anchor.busy() || !_model.open) return;
        switch (command.action) {
        case Command::Action::None:
            return;
        case Command::Action::Pick: {
            const int next = command.value;
            if (next < 0 || next >= ConStripCount || !anchor.shows(next) ||
                (next == static_cast<int>(Kind::Push) && !anchor.canPush())) return;
            if (next >= ConCount) {
                if (_backend.configure(anchor.session, next, {}, true)) {
                    _model.details = false;

                    _model.anchor.selectTool(next);
                }
                break;
            }
            if (_model.selected == next && anchor.brush()) {
                _model.details = !_model.details;
            } else {
                if (anchor.brush() && !_profiles[_model.selected][0]) request(0, anchor.size);
                if (!_backend.configure(anchor.session, next, _profiles[next], true)) return;
                _model.anchor.selectTool(next);
                _model.selected = next;
                _model.details = false;
                _model.values = _profiles[next];
                _lastSize = resolvedSize(_profiles[next][0],anchor);
                _model.anchor.size = _model.values[0] = _lastSize;
                _changed = _restoreSize = false;
            }
            if (next != static_cast<int>(Kind::Push) && next != _lastBrush)
                _settings.submit(ConLastBrush.id, next);
            break;
        }
        case Command::Action::Set:
            if (_model.details && command.column >= 0 && command.column < ConFields)
                request(command.column, command.value);
            break;
        case Command::Action::Reset:
            if (_model.details) {
                const auto& preset = ConPresets[_model.selected];
                for (int i = 0; i < ConFields; ++i)
                    if (preset.field(i).label) request(i, i == 0 && !preset.width ? 10 : preset.field(i).initial);
            }
            break;
        case Command::Action::Back:
            if (_model.details) _model.details = false;
            else _model.open = false;
            break;
        }
        _overlay.publishBrushPalette(_model);
    }

    void shutdown() override { reset(); }
    void suspendAfterFault() noexcept override { try { reset(); } catch (...) {} }

protected:
    Core::Result enable() override {
        _frames.synchronize(_input);
        _changed = _restoreSize = true;
        return Core::Result::ok();
    }
    Core::Result disable() override { reset(); return Core::Result::ok(); }

private:
    int rememberedBrush(const Anchor& anchor) const noexcept {
        return anchor.shows(_lastBrush) ? _lastBrush : static_cast<int>(Kind::Ordinary);
    }
    static int resolvedSize(int size, const Anchor& anchor) noexcept {
        return size == 0 ? anchor.size : std::clamp(size,anchor.extended() ? 1 : 2,anchor.extended() ? 99 : 35);
    }
    void request(int column, int value) {
        const auto option = ConPresets[_model.selected].field(column);
        if (!option.label) return;
        if (!option.key) {
            if (value < option.minimum || value > option.maximum) return;
            _profiles[_model.selected][column] = _model.values[column] = value;
            _changed = true;
            return;
        }

        if (_profiles[_model.selected][column] != value &&
            _settings.submit(key(_model.selected, column).id, value))
            _model.values[column] = column == 0 ? resolvedSize(value, _model.anchor) : value;
    }
    void updateProfile() {
        auto values = _profiles[_model.selected];
        auto& anchor = _model.anchor;
        if (_changed && !anchor.busy() && anchor.brush()) {
            if (!_restoreSize) values[0] = 0;
            if (_backend.configure(anchor.session, _model.selected, values, false)) {

                if (_restoreSize) anchor.size = _lastSize = resolvedSize(values[0],anchor);
                _changed = _restoreSize = false;
            }
        }
        _model.values = _profiles[_model.selected];
        _model.values[0] = anchor.size;
    }
    void reset() {
        _overlay.publishBrushPalette({});
        _model = {};
        _lastSize = 0;
        _available = false;
        _backend.stop();
    }
    Backend& _backend;
    Overlay& _overlay;
    Core::SettingsPort& _settings;
    Capabilities::Hooks& _hooks;
    Capabilities::Undo& _undo;
    Capabilities::Ui& _ui;
    Capabilities::Input& _input;
    Capabilities::InputCursor _frames;
    Model _model;
    std::array<Profile, ConCount> _profiles{};
    int _lastSize = 0;
    int _lastBrush = 0;
    bool _available = false, _changed = true, _restoreSize = true;
};

}
}

STROKORA_MODULE_ENTRY(
    Core::ActivationPolicy::Toggle,
    Core::PersistencePolicy::Persistent,
    true,
    45,
    Capability::Hooks | Capability::Undo | Capability::Ui | Capability::Input,
    "enhancements",
    "多种笔刷工具",
    "选中画笔后，再次点击画笔按钮展开或收起笔刷栏，喷枪仅佳作簿可用",
    "",
    56,
    Core::ModuleControl::Toggle,
    std::make_unique<Strokora::Game::BrushPalette::PaletteModule>(context))
