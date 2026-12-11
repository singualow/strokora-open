#include "runtime/game/adapter.h"
#include "runtime/game/shortcuts.h"
#include "runtime/game/startup.h"
#include "runtime/persistence.h"
#include "runtime/runtime.h"
#include "modules/fill_management/internal.h"
#include "host/platform.h"
#include "resources/resources.h"
#include "runtime/mono/api.h"
#include "runtime/game/bindings/hooks.h"
#include "runtime/game/bindings/bridge.h"
#include "runtime/game/bindings/native.h"
#include "runtime/game/bindings/state.h"
#include "runtime/game/bindings/capabilities.h"
#include "runtime/game/bindings/mono.h"

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>

namespace Strokora::Game::Internal::MonoAccess {

using namespace Strokora::Mono;

inline MonoImage* gameImage() {
    return monoImageLoaded
        ? monoImageLoaded("Assembly-CSharp")
        : nullptr;
}

inline MonoMethod* nativeMethod(const Bindings::BindingCache& bindings, Bindings::NativeMethod id) {
    return static_cast<MonoMethod*>(bindings.nativeMethod(id));
}

template <typename TValue>
bool unboxValue(MonoObject* boxed, TValue& value) {
    return Bindings::readBoxedValue(boxed, &value, sizeof(TValue));
}

inline MonoObject* stateField(const Bindings::BindingCache& bindings, MonoObject* object, Bindings::StateField id) {
    auto* domain = monoGetRootDomain ? monoGetRootDomain() : nullptr;
    return static_cast<MonoObject*>(bindings.stateField(domain, object, id));
}

inline MonoObject* stateProperty(const Bindings::BindingCache& bindings, MonoObject* object, Bindings::StateGetter id) {
    return static_cast<MonoObject*>(bindings.stateProperty(object, id));
}

template <typename TValue>
bool stateFieldValue(const Bindings::BindingCache& bindings, MonoObject* object, Bindings::StateField id, TValue& value) {
    return unboxValue(stateField(bindings, object, id), value);
}

template <typename TValue>
bool statePropertyValue(const Bindings::BindingCache& bindings, MonoObject* object, Bindings::StateGetter id, TValue& value) {
    return unboxValue(stateProperty(bindings, object, id), value);
}
}

namespace Strokora::Game::Internal {

using namespace Events;
using namespace Capabilities;

using namespace Strokora::Mono;

namespace {

bool readRoundPhase(const Bindings::BindingCache& bindings, MonoObject* state, int32_t& phase) {
    return MonoAccess::stateFieldValue(bindings, state, Bindings::StateField::ChainPhase, phase) ||
        MonoAccess::stateFieldValue(bindings, state, Bindings::StateField::SyncPhase, phase) ||
        MonoAccess::stateFieldValue(bindings, state, Bindings::StateField::MlPhase, phase) ||
        MonoAccess::stateFieldValue(bindings, state, Bindings::StateField::ComicPhase, phase);
}



struct Color {
    float r;
    float g;
    float b;
    float a;
};

static_assert(sizeof(Color) == Bindings::ValueLayouts::ConColor.size && alignof(Color) == Bindings::ValueLayouts::ConColor.alignment);
static_assert(sizeof(Vector2) == Bindings::ValueLayouts::ConVector2.size && alignof(Vector2) == Bindings::ValueLayouts::ConVector2.alignment);
static_assert(offsetof(Color, r) == 0 && offsetof(Color, g) == 4 && offsetof(Color, b) == 8 && offsetof(Color, a) == 12);
static_assert(offsetof(Vector2, x) == 0 && offsetof(Vector2, y) == 4);

MonoObject* toMonoObject(void* value) {
    return static_cast<MonoObject*>(value);
}

template <typename Tag>
MonoObject* toMonoObject(ObjectRef<Tag> value) {
    return toMonoObject(value.get());
}

}

class MonoApi::Impl {
public:
    std::atomic<DWORD> gameThreadId{0};
    std::uint32_t stateBindingGroups = 0;
    Bindings::GroupMask bindingGroups = 0;
    Bindings::BindingCache bindings;
    std::array<MonoClassField*, static_cast<std::size_t>(Bindings::NativeField::Count)> nativeFields{};

    MonoMethod* nativeMethod(Bindings::NativeMethod id) const noexcept {
        return MonoAccess::nativeMethod(bindings, id);
    }
    MonoClassField* nativeField(Bindings::NativeField id) const noexcept {
        return nativeFields[static_cast<std::size_t>(id)];
    }
    std::atomic<bool> isReady{false};
    std::atomic<bool> isShuttingDown{false};
    std::atomic<bool> isCanvasTransformActive{false};
    std::atomic<ScenePhase> scenePhase{ScenePhase::Unknown};
    bool isPersistenceBridgeReady = false;
    bool isNativeLayerBridgeReady = false;
    bool isCanvasTransformBridgeReady = false;
    bool isQuickPaletteBridgeReady = false;
    bool isPaletteFillDragBridgeReady = false;
    bool isDropperBridgeReady = false;
    bool isPrivacyBridgeReady = false;
    bool isImmersiveModeBridgeReady = false;
    bool isLevelUnlockBridgeReady = false;
    HMODULE resourceModule = nullptr;
    Logger logger;

    MonoDomain* domain = nullptr;
    MonoImage* gameImage = nullptr;
    MonoClass* persistentIntClass = nullptr;
    MonoClass* persistentBoolClass = nullptr;

    MonoClassField* lineInProgressField = nullptr;
    MonoClassField* shapeInProgressField = nullptr;
    MonoClassField* drawSurfaceField = nullptr;
    MonoClassField* surfaceMinXField = nullptr;
    MonoClassField* surfaceMaxXField = nullptr;
    MonoClassField* surfaceMinYField = nullptr;
    MonoClassField* surfaceMaxYField = nullptr;
    MonoClassField* selectedGameModeField = nullptr;
    MonoMethod* isInMatchSceneMethod = nullptr;

    struct CanvasPointMapping {
        void* module = nullptr;
        bool isValid = false;
        float m00 = 1.0f;
        float m01 = 0.0f;
        float m03 = 0.0f;
        float m10 = 0.0f;
        float m11 = 1.0f;
        float m13 = 0.0f;
    };
    std::mutex canvasPointMappingMutex;
    CanvasPointMapping canvasPointMapping;

    MonoObject* brushSizeObject = nullptr;
    MonoObject* usePenPressureObject = nullptr;
    MonoMethod* setRgbColorMethod = nullptr;
    MonoMethod* persistentIntGetter = nullptr;
    MonoMethod* drawableSetBrushSize = nullptr;
    MonoMethod* persistentBoolGetter = nullptr;
    MonoMethod* gameTextInputFocusedGetter = nullptr;

#define STROKORA_BRIDGE(SLOT, ...) MonoMethod* SLOT = nullptr;
#include "runtime/game/bindings/bridge.inc"
#undef STROKORA_BRIDGE

    int brushValue = 10;
    std::string lastImmersiveAnchorDiagnostics;
    ULONGLONG nextImmersiveDiagnosticsAt = 0;

    RawPressureReader rawPressureReader;
    using ReconnectPauseQuery = int (__cdecl*)();
    ReconnectPauseQuery reconnectPauseQuery = nullptr;

    void log(std::string_view message) const {
        if (logger)
            logger(message);
    }

    template <typename TValue>
    bool readField(
        MonoObject* object,
        MonoClassField* field,
        TValue& value) const {
        if (!object || !field || !monoFieldGetValue || !monoFieldGetParent || !Bindings::acceptsReceiver(object, monoFieldGetParent(field)))
            return false;
        monoFieldGetValue(object, field, &value);
        return true;
    }

    template <typename TValue>
    bool writeField(
        MonoObject* object,
        MonoClassField* field,
        const TValue& value) const {
        if (!object || !field || !monoFieldSetValue || !monoFieldGetParent || !Bindings::acceptsReceiver(object, monoFieldGetParent(field)))
            return false;
        TValue copy = value;
        monoFieldSetValue(object, field, &copy);
        return true;
    }

    MonoObject* invoke(
        MonoMethod* method,
        MonoObject* object,
        void** arguments = nullptr) const {
        if (!method || (object && (!monoMethodGetClass || !Bindings::acceptsReceiver(object, monoMethodGetClass(method)))))
            return nullptr;
        const auto invocation =
            Strokora::Mono::Bridge::invoke(
                method, object, arguments);
        if (!invocation.exception)
            return invocation.value;

        const char* methodName = monoMethodGetName
            ? monoMethodGetName(method)
            : nullptr;
        const std::string exceptionText =
            Strokora::Mono::Bridge::describeException(
                invocation.exception);

        char message[1024]{};
        if (exceptionText.empty()) {
            std::snprintf(
                message,
                sizeof(message),
                "Managed invoke threw: method=%s, method_ptr=%p, exception=%p",
                methodName ? methodName : "<unknown>",
                method,
                invocation.exception);
        } else {
            std::snprintf(
                message,
                sizeof(message),
                "Managed invoke threw: method=%s, method_ptr=%p, exception=%p, detail=%.700s",
                methodName ? methodName : "<unknown>",
                method,
                invocation.exception,
                exceptionText.c_str());
        }
        log(message);
        return nullptr;
    }

    template <typename TValue>
    bool unbox(MonoObject* object, TValue& value) const {
        return Bindings::readBoxedValue(object, &value, sizeof(TValue));
    }




    void clearBridgeMethods() noexcept {
#define STROKORA_BRIDGE(SLOT, ...) SLOT = nullptr;
#include "runtime/game/bindings/bridge.inc"
#undef STROKORA_BRIDGE
    }

    void loadGameBridge() {
        clearBridgeMethods();
        isPersistenceBridgeReady = false;
        isNativeLayerBridgeReady = false;
        isCanvasTransformBridgeReady = false;
        isQuickPaletteBridgeReady = false;
        isPaletteFillDragBridgeReady = false;
        isDropperBridgeReady = false;
        isPrivacyBridgeReady = false;
        isImmersiveModeBridgeReady = false;
        isLevelUnlockBridgeReady = false;
        bindingGroups = 0;
        if (!resourceModule) {
            log("Game runtime game bridge: loader unavailable");
            return;
        }

        const auto resource =
            Strokora::Platform::Windows::loadRcDataResource(
            resourceModule,
            STROKORA_RESOURCE_GAME_BRIDGE_ASSEMBLY);
        if (!resource) {
            log("Game runtime game bridge: resource unavailable");
            return;
        }

        const auto loaded =
            Strokora::Mono::Bridge::loadAssemblyFromData(
                resource.bytes,
                resource.size,
                "Strokora.GameBridge.dll");
        auto* const gameBridgeImage = loaded.image;
        if (!gameBridgeImage || loaded.status != 0)
            return;
        std::array<bool, Bindings::ConBridgeMethodCount> methodReady{};
        std::array<MonoMethod*, Bindings::ConBridgeMethodCount> resolvedMethods{};
        const auto resolveBridge = [this, gameBridgeImage, &methodReady, &resolvedMethods](Bindings::BridgeMethod id) {
            const auto index = static_cast<std::size_t>(id);
            const auto& contract = Bindings::ConBridgeContracts[index].method;
            const auto resolved = Bindings::resolveMethod(gameBridgeImage, contract);
            methodReady[index] = resolved.method != nullptr;
            resolvedMethods[index] = static_cast<MonoMethod*>(resolved.method);
            if (!resolved.method)
                log("Bridge binding rejected: " + Bindings::describe(contract) + "; observed=" + resolved.detail);
            return static_cast<MonoMethod*>(resolved.method);
        };
#define STROKORA_BRIDGE(SLOT, ...) SLOT = resolveBridge(Bindings::BridgeMethod::SLOT);
#include "runtime/game/bindings/bridge.inc"
#undef STROKORA_BRIDGE
        const auto groups = Bindings::validatedGroups(methodReady, [this, &resolvedMethods](std::size_t index) {
            bool supported = false;
            return unbox(invoke(resolvedMethods[index], nullptr), supported) && supported;
        });
        bindingGroups = groups;
        const auto groupReady = [groups](Bindings::BridgeGroup group) {
            return (groups & Bindings::groupBit(group)) != 0;
        };
        for (std::size_t i = 0; i < Bindings::ConBridgeGroupCount; ++i) {
            const auto group = static_cast<Bindings::BridgeGroup>(i);
            if (!groupReady(group)) log(std::string("Bridge binding group unavailable: ") + Bindings::groupName(group));
        }
#define STROKORA_BRIDGE(SLOT, GROUP, ...) if (!groupReady(Bindings::BridgeGroup::GROUP)) SLOT = nullptr;
#include "runtime/game/bindings/bridge.inc"
#undef STROKORA_BRIDGE
        int levelUnlockSupport = 0;
        if (groupReady(Bindings::BridgeGroup::LevelUnlock))
            unbox(invoke(managedLevelUnlockIsSupported, nullptr), levelUnlockSupport);
        isLevelUnlockBridgeReady = levelUnlockSupport != 0;
        const bool isGameBridgeReady = groupReady(Bindings::BridgeGroup::Pressure) && groupReady(Bindings::BridgeGroup::StraightLine) && groupReady(Bindings::BridgeGroup::Brush);

        isPersistenceBridgeReady = groupReady(Bindings::BridgeGroup::Persistence);

        isNativeLayerBridgeReady = groupReady(Bindings::BridgeGroup::NativeLayer);
        int canvasTransformSupportFlag = 0;
        if (managedCanvasTransformIsSupported) {
            unbox(
                invoke(managedCanvasTransformIsSupported, nullptr),
                canvasTransformSupportFlag);
        }
        isCanvasTransformBridgeReady = canvasTransformSupportFlag != 0 && groupReady(Bindings::BridgeGroup::CanvasTransform) && drawSurfaceField && surfaceMinXField && surfaceMaxXField && surfaceMinYField && surfaceMaxYField;
        int quickPaletteSupportFlag = 0;
        if (managedQuickPaletteIsSupported) {
            unbox(
                invoke(managedQuickPaletteIsSupported, nullptr),
                quickPaletteSupportFlag);
        }
        isQuickPaletteBridgeReady = quickPaletteSupportFlag != 0 && groupReady(Bindings::BridgeGroup::QuickPalette);
        int paletteFillDragSupportFlag = 0;
        if (managedPaletteFillDragIsSupported) {
            unbox(
                invoke(
                    managedPaletteFillDragIsSupported,
                    nullptr),
                paletteFillDragSupportFlag);
        }
        isPaletteFillDragBridgeReady = paletteFillDragSupportFlag != 0 && groupReady(Bindings::BridgeGroup::PaletteFillDrag);
        int dropperSupportFlag = 0;
        if (managedDropperIsSupported) {
            unbox(
                invoke(managedDropperIsSupported, nullptr),
                dropperSupportFlag);
        }
        isDropperBridgeReady = dropperSupportFlag != 0 && groupReady(Bindings::BridgeGroup::Dropper);
        int privacySupportFlag = 0;
        if (managedPrivacyIsSupported) {
            unbox(
                invoke(managedPrivacyIsSupported, nullptr),
                privacySupportFlag);
        }
        isPrivacyBridgeReady = privacySupportFlag != 0 && groupReady(Bindings::BridgeGroup::Privacy);
        int immersiveSupportFlag = 0;
        if (managedImmersiveIsSupported) {
            unbox(
                invoke(managedImmersiveIsSupported, nullptr),
                immersiveSupportFlag);
        }
        isImmersiveModeBridgeReady = immersiveSupportFlag != 0 && groupReady(Bindings::BridgeGroup::ChainImmersion);
        const auto applySupport = [this](Bindings::BridgeGroup group, bool supported) {
            if (!supported) bindingGroups &= ~Bindings::groupBit(group);
        };
        applySupport(Bindings::BridgeGroup::CanvasTransform, isCanvasTransformBridgeReady);
        applySupport(Bindings::BridgeGroup::QuickPalette, isQuickPaletteBridgeReady);
        applySupport(Bindings::BridgeGroup::PaletteFillDrag, isPaletteFillDragBridgeReady);
        applySupport(Bindings::BridgeGroup::Dropper, isDropperBridgeReady);
        applySupport(Bindings::BridgeGroup::Privacy, isPrivacyBridgeReady);
        applySupport(Bindings::BridgeGroup::ChainImmersion, isImmersiveModeBridgeReady);
        applySupport(Bindings::BridgeGroup::LevelUnlock, levelUnlockSupport != 0);
#define STROKORA_BRIDGE(SLOT, GROUP, ...) if ((bindingGroups & Bindings::groupBit(Bindings::BridgeGroup::GROUP)) == 0) SLOT = nullptr;
#include "runtime/game/bindings/bridge.inc"
#undef STROKORA_BRIDGE
        if (groupReady(Bindings::BridgeGroup::Pressure))
            invoke(managedResetSession, nullptr);
        if (isNativeLayerBridgeReady)
            invoke(managedLayersRestoreReset, nullptr);
        if (isCanvasTransformBridgeReady)
            invoke(managedCanvasTransformReset, nullptr);
        if (isQuickPaletteBridgeReady)
            invoke(managedQuickPaletteReset, nullptr);
        if (isPrivacyBridgeReady)
            invoke(managedPrivacyResetPresentation, nullptr);
        if (isImmersiveModeBridgeReady)
            invoke(managedImmersiveReset, nullptr);

        char message[512]{};
        std::snprintf(
            message,
            sizeof(message),
            "Game runtime game bridge: %s (%lu bytes), "
            "persistence=%s, brush range=%s, native layers=%s, "
            "canvas transform=%s, quick palette=%s, "
            "palette drag-fill=%s, dropper=%s, privacy=%s, immersion=%s",
            isGameBridgeReady ? "ready" : "incomplete",
            static_cast<unsigned long>(resource.size),
            isPersistenceBridgeReady ? "ready" : "incomplete",
            isGameBridgeReady && brushSizeObject
                ? "lifecycle-ready"
                : "unavailable",
            isNativeLayerBridgeReady ? "ready" : "incomplete",
            isCanvasTransformBridgeReady ? "ready" : "incomplete",
            isQuickPaletteBridgeReady ? "ready" : "incomplete",
            isPaletteFillDragBridgeReady
                ? "ready"
                : "incomplete",
            isDropperBridgeReady ? "ready" : "incomplete",
            isPrivacyBridgeReady ? "ready" : "incomplete",
            isImmersiveModeBridgeReady ? "ready" : "incomplete");
        log(message);
    }

    void clearBindings() {
        reconnectPauseQuery = nullptr;
        bindings.reset();
        nativeFields.fill(nullptr);
        stateBindingGroups = 0;
        bindingGroups = 0;
        domain = nullptr;
        gameImage = nullptr;
        persistentIntClass = nullptr;
        persistentBoolClass = nullptr;
        lineInProgressField = nullptr;
        shapeInProgressField = nullptr;
        drawSurfaceField = nullptr;
        surfaceMinXField = nullptr;
        surfaceMaxXField = nullptr;
        surfaceMinYField = nullptr;
        surfaceMaxYField = nullptr;
        selectedGameModeField = nullptr;
        isInMatchSceneMethod = nullptr;
        {
            std::lock_guard<std::mutex> lock(canvasPointMappingMutex);
            canvasPointMapping = {};
        }
        brushSizeObject = nullptr;
        usePenPressureObject = nullptr;
        setRgbColorMethod = nullptr;
        persistentIntGetter = nullptr;
        drawableSetBrushSize = nullptr;
        persistentBoolGetter = nullptr;
        gameTextInputFocusedGetter = nullptr;
        clearBridgeMethods();
        isPersistenceBridgeReady = false;
        isNativeLayerBridgeReady = false;
        isCanvasTransformBridgeReady = false;
        isQuickPaletteBridgeReady = false;
        isPaletteFillDragBridgeReady = false;
        isDropperBridgeReady = false;
        isPrivacyBridgeReady = false;
        isImmersiveModeBridgeReady = false;
        isLevelUnlockBridgeReady = false;
        lastImmersiveAnchorDiagnostics.clear();
        nextImmersiveDiagnosticsAt = 0;
    }
};

MonoApi::MonoApi()
    : _impl(std::make_unique<Impl>()) {}

MonoApi::~MonoApi() = default;

void MonoApi::reset() {
    _impl->isReady.store(false, std::memory_order_release);
    _impl->isShuttingDown.store(false, std::memory_order_release);
    _impl->isCanvasTransformActive.store(false, std::memory_order_release);
    _impl->scenePhase.store(
        ScenePhase::Unknown, std::memory_order_release);
    _impl->clearBindings();
    _impl->brushValue = 10;
}

bool MonoApi::resolve() {
    _impl->gameThreadId.store(GetCurrentThreadId(), std::memory_order_release);
    if (_impl->isShuttingDown.load(std::memory_order_acquire))
        return false;
    if (isReady())
        return true;
    if (!monoGetRootDomain ||
        !monoThreadAttach ||
        !monoImageLoaded ||
        !monoClassFromName ||
        !monoCompileMethod) {
        return false;
    }

    _impl->domain = monoGetRootDomain();
    if (!_impl->domain)
        return false;
    monoThreadAttach(_impl->domain);

    _impl->gameImage =
        monoImageLoaded("Assembly-CSharp");
    if (!_impl->gameImage)
        return false;

    if (!isStartupReady(_impl->gameImage))
        return false;

    for (const auto& contract : Bindings::ConValueLayoutsList) {
        auto* image = monoImageLoaded(std::string(contract.assembly).c_str());
        std::string detail;
        if (!Bindings::validateValueLayout(image, contract, detail)) {
            _impl->log("Native value layout rejected: " + detail);
            return false;
        }
    }

    const auto* drawModuleClass = monoClassFromName(
        _impl->gameImage, "", "DrawModule");
    const auto* drawableElementClass =
        monoClassFromName(
            _impl->gameImage, "", "DrawableElement");
    _impl->persistentIntClass =
        monoClassFromName(
            _impl->gameImage, "", "PersistentInt");
    _impl->persistentBoolClass =
        monoClassFromName(
            _impl->gameImage, "", "PersistentBool");
    if (!drawModuleClass ||
        !drawableElementClass ||
        !_impl->persistentIntClass) {
        return false;
    }

    const auto method = [this](Bindings::NativeMethod id) {
        const auto& contract = Bindings::ConNativeMethods[static_cast<std::size_t>(id)];
        auto* image = monoImageLoaded(std::string(contract.assembly).c_str());
        const auto resolved = _impl->bindings.resolveNativeMethod(image, id);
        if (!resolved.method) _impl->log("Native binding rejected: " + Bindings::describe(contract) + "; observed=" + resolved.detail);
        return static_cast<MonoMethod*>(resolved.method);
    };
    const auto field = [this](Bindings::NativeField id) {
        const auto& contract = Bindings::ConNativeFields[static_cast<std::size_t>(id)];
        const auto resolved = Bindings::resolveField(_impl->gameImage, contract);
        if (!resolved.field) _impl->log("Native field rejected: " + Bindings::describe(contract) + "; observed=" + resolved.detail);
        _impl->nativeFields[static_cast<std::size_t>(id)] = static_cast<MonoClassField*>(resolved.field);
        return static_cast<MonoClassField*>(resolved.field);
    };
    for (std::size_t i = 0; i < std::size(Bindings::ConNativeMethods); ++i) method(static_cast<Bindings::NativeMethod>(i));
    for (std::size_t i = 0; i < _impl->nativeFields.size(); ++i) field(static_cast<Bindings::NativeField>(i));
    _impl->stateBindingGroups = Bindings::ConAllStateGroups;
    for (std::size_t i = 0; i < std::size(Bindings::ConStateFields); ++i) {
        const auto& entry = Bindings::ConStateFields[i];
        const auto resolved = _impl->bindings.resolveStateField(_impl->gameImage, static_cast<Bindings::StateField>(i));
        if (!resolved.field) {
            _impl->stateBindingGroups &= ~Bindings::stateGroupBit(entry.group);
            _impl->log("State field rejected: " + Bindings::describe(entry.field) + "; observed=" + resolved.detail);
        }
    }
    for (std::size_t i = 0; i < std::size(Bindings::ConStateGetters); ++i) {
        const auto& entry = Bindings::ConStateGetters[i];
        const auto resolved = _impl->bindings.resolveStateGetter(_impl->gameImage, static_cast<Bindings::StateGetter>(i));
        if (!resolved.method) {
            _impl->stateBindingGroups &= ~Bindings::stateGroupBit(entry.group);
            _impl->log("State getter rejected: " + Bindings::describe(entry.method) + "; observed=" + resolved.detail);
        }
    }
    _impl->drawableSetBrushSize = _impl->nativeMethod(Bindings::NativeMethod::SetBrushSize);
    _impl->setRgbColorMethod = _impl->nativeMethod(Bindings::NativeMethod::SetRgbColor);
    _impl->persistentIntGetter = _impl->nativeMethod(Bindings::NativeMethod::GetInt);
    _impl->persistentBoolGetter = _impl->nativeMethod(Bindings::NativeMethod::GetBool);
    _impl->gameTextInputFocusedGetter = _impl->nativeMethod(Bindings::NativeMethod::TextInputFocused);
    _impl->isInMatchSceneMethod = _impl->nativeMethod(Bindings::NativeMethod::InMatchScene);
    _impl->lineInProgressField = _impl->nativeField(Bindings::NativeField::LineInProgress);
    _impl->shapeInProgressField = _impl->nativeField(Bindings::NativeField::ShapeInProgress);
    _impl->drawSurfaceField = _impl->nativeField(Bindings::NativeField::Surface);
    _impl->surfaceMinXField = _impl->nativeField(Bindings::NativeField::SurfaceMinX);
    _impl->surfaceMaxXField = _impl->nativeField(Bindings::NativeField::SurfaceMaxX);
    _impl->surfaceMinYField = _impl->nativeField(Bindings::NativeField::SurfaceMinY);
    _impl->surfaceMaxYField = _impl->nativeField(Bindings::NativeField::SurfaceMaxY);
    _impl->selectedGameModeField = _impl->nativeField(Bindings::NativeField::SelectedMode);
    const auto brushSize = _impl->nativeField(Bindings::NativeField::BrushSize);
    _impl->brushSizeObject = brushSize ? monoFieldGetValueObject(_impl->domain, brushSize, nullptr) : nullptr;
    const auto pressure = _impl->nativeField(Bindings::NativeField::UsePenPressure);
    _impl->usePenPressureObject = pressure ? monoFieldGetValueObject(_impl->domain, pressure, nullptr) : nullptr;
    _impl->log(_impl->gameTextInputFocusedGetter
        ? "Game runtime shortcut text input guard: ready"
        : "Game runtime shortcut text input guard: unavailable");
    _impl->loadGameBridge();

    const bool isResolved =
        _impl->drawableSetBrushSize &&
        _impl->lineInProgressField &&
        _impl->shapeInProgressField &&
        _impl->brushSizeObject &&
        _impl->setRgbColorMethod;
    _impl->isReady.store(isResolved, std::memory_order_release);
    return isResolved;
}

void MonoApi::beginShutdown() noexcept {
    _impl->isShuttingDown.store(true, std::memory_order_release);
    _impl->isReady.store(false, std::memory_order_release);
    _impl->scenePhase.store(
        ScenePhase::Unknown, std::memory_order_release);
}

bool MonoApi::isLegacyBrushReady() const noexcept {
    return _impl->managedLegacyBrushApply != nullptr && !_impl->isShuttingDown.load();
}

Core::Result MonoApi::applyLegacyBrush(bool enabled) {
    if (!isLegacyBrushReady()) return Core::Result::failure("旧版画笔光标不可用");
    std::uint8_t flag = enabled;
    void* args[] = {&flag};
    bool applied = false;
    if (_impl->unbox(_impl->invoke(_impl->managedLegacyBrushApply, nullptr, args), applied) && applied)
        return Core::Result::ok();
    return Core::Result::failure("画笔光标切换失败");
}

void MonoApi::refreshScenePhase() {
    if (!isReady() || !_impl->selectedGameModeField ||
        !_impl->domain || !monoFieldGetValueObject) {
        _impl->scenePhase.store(
            ScenePhase::Unknown, std::memory_order_release);
        return;
    }
    int mode = -1;
    if (!_impl->unbox(
            monoFieldGetValueObject(
                _impl->domain,
                _impl->selectedGameModeField,
                nullptr),
            mode)) {
        _impl->scenePhase.store(
            ScenePhase::Unknown, std::memory_order_release);
        return;
    }

    if (mode == 3) {
        _impl->scenePhase.store(
            ScenePhase::Drawing, std::memory_order_release);
        return;
    }

    MonoObject* lobby =
        MonoAccess::stateField(_impl->bindings, nullptr, Bindings::StateField::LobbyInstance);
    if (lobby && MonoAccess::stateProperty(_impl->bindings, lobby, Bindings::StateGetter::LobbyController)) {
        _impl->scenePhase.store(
            ScenePhase::Room, std::memory_order_release);
        return;
    }

    bool isInMatchScene = false;
    if (!_impl->unbox(
            _impl->invoke(_impl->isInMatchSceneMethod, nullptr),
            isInMatchScene) ||
        !isInMatchScene) {
        _impl->scenePhase.store(
            ScenePhase::Unknown, std::memory_order_release);
        return;
    }

    int32_t roundPhase = -1;
    MonoObject* roundManager =
        MonoAccess::stateProperty(_impl->bindings, nullptr, Bindings::StateGetter::ActiveRoundManager);
    MonoObject* state = MonoAccess::stateProperty(_impl->bindings, roundManager, Bindings::StateGetter::ActiveState);
    if (state)
        readRoundPhase(_impl->bindings, state, roundPhase);

    bool isLocalActivePlayer = false;
    if (mode == 1 && roundPhase == 3) {
        MonoAccess::statePropertyValue(_impl->bindings, MonoAccess::stateProperty(_impl->bindings, nullptr, Bindings::StateGetter::SyncLocalPlayer), Bindings::StateGetter::SyncActivePlayer, isLocalActivePlayer);
    }
    _impl->scenePhase.store(
        scenePhaseFromRoundState(
            mode, roundPhase, isLocalActivePlayer),
        std::memory_order_release);
}

ScenePhase MonoApi::scenePhase() const noexcept {
    return _impl->scenePhase.load(std::memory_order_acquire);
}

bool MonoApi::isNativeLayerBridgeReady() const noexcept {
    return _impl->isNativeLayerBridgeReady;
}

bool MonoApi::isCanvasTransformBridgeReady() const noexcept {
    return _impl->isCanvasTransformBridgeReady;
}

Capabilities::Canvas::TransformSnapshot MonoApi::tickCanvasTransform(
    DrawModuleRef module,
    bool shouldKeepTransform,
    int wheelSteps,
    int navigationLeft,
    int navigationTop,
    int dragDeltaX,
    int dragDeltaY,
    int cursorX,
    int cursorY,
    int clientWidth,
    int clientHeight) {
    Capabilities::Canvas::TransformSnapshot snapshot;
    _impl->isCanvasTransformActive.store(
        false, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(
            _impl->canvasPointMappingMutex);
        _impl->canvasPointMapping = {};
    }
    MonoObject* drawModule = toMonoObject(module);
    if (!_impl->isCanvasTransformBridgeReady ||
        !_impl->managedCanvasTransformTick || !monoStringToUtf8 || !monoFree) {
        return snapshot;
    }
    std::uint8_t keepTransform = shouldKeepTransform ? 1 : 0;
    void* arguments[] = {
        drawModule,
        &keepTransform,
        &wheelSteps,
        &navigationLeft,
        &navigationTop,
        &dragDeltaX,
        &dragDeltaY,
        &cursorX,
        &cursorY,
        &clientWidth,
        &clientHeight};
    MonoObject* result = _impl->invoke(
        _impl->managedCanvasTransformTick,
        nullptr,
        arguments);
    if (!result)
        return snapshot;
    const std::unique_ptr<char, MonoFreeFunction> utf8(
        monoStringToUtf8(reinterpret_cast<MonoString*>(result)), monoFree);
    if (!utf8)
        return snapshot;
    unsigned available = 0;
    unsigned values[13]{};
    float transform[6]{};
    const int parsed = sscanf_s(
        utf8.get(),
        "%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,"
        "%f,%f,%f,%f,%f,%f",
        &available,
        &values[0], &values[1], &values[2], &values[3],
        &values[4], &values[5], &values[6], &values[7],
        &values[8], &values[9], &values[10], &values[11], &values[12],
        &transform[0], &transform[1], &transform[2],
        &transform[3], &transform[4], &transform[5]);
    if (parsed != 20 || available == 0)
        return snapshot;
    const auto coordinate = [](unsigned value) {
        return static_cast<std::uint16_t>(
            std::min(value, 65535u));
    };
    snapshot.isAvailable = true;
    snapshot.normalizedMapLeft = coordinate(values[0]);
    snapshot.normalizedMapTop = coordinate(values[1]);
    snapshot.normalizedMapWidth = coordinate(values[2]);
    snapshot.normalizedMapHeight = coordinate(values[3]);
    snapshot.zoomPercent = static_cast<std::uint16_t>(
        std::clamp(values[4], 100u, 800u));
    snapshot.normalizedCanvasLeft = coordinate(values[5]);
    snapshot.normalizedCanvasTop = coordinate(values[6]);
    snapshot.normalizedCanvasWidth = coordinate(values[7]);
    snapshot.normalizedCanvasHeight = coordinate(values[8]);
    snapshot.normalizedViewLeft = coordinate(values[9]);
    snapshot.normalizedViewTop = coordinate(values[10]);
    snapshot.normalizedViewWidth = coordinate(values[11]);
    snapshot.normalizedViewHeight = coordinate(values[12]);
    if (shouldKeepTransform && drawModule) {
        const bool hasTransform = std::all_of(
            std::begin(transform),
            std::end(transform),
            [](float value) { return std::isfinite(value); });
        if (hasTransform) {
            std::lock_guard<std::mutex> lock(
                _impl->canvasPointMappingMutex);
            auto& mapping = _impl->canvasPointMapping;
            mapping.module = module.get();
            mapping.isValid = true;
            mapping.m00 = transform[0];
            mapping.m01 = transform[1];
            mapping.m03 = transform[2];
            mapping.m10 = transform[3];
            mapping.m11 = transform[4];
            mapping.m13 = transform[5];
        }
    }
    _impl->isCanvasTransformActive.store(
        shouldKeepTransform, std::memory_order_release);
    return snapshot;
}

bool MonoApi::isCanvasTransformActive() const noexcept {
    return _impl->isCanvasTransformActive.load(
        std::memory_order_acquire);
}

void MonoApi::remapCanvasTransformPoint(
    DrawModuleRef module,
    Vector2& point) noexcept {
    if (!_impl->isCanvasTransformActive.load(
            std::memory_order_acquire)) {
        return;
    }
    std::lock_guard<std::mutex> lock(
        _impl->canvasPointMappingMutex);
    const auto& mapping = _impl->canvasPointMapping;
    if (!mapping.isValid || mapping.module != module.get())
        return;
    const float sourceX =
        mapping.m00 * point.x +
        mapping.m01 * point.y +
        mapping.m03;
    const float sourceY =
        mapping.m10 * point.x +
        mapping.m11 * point.y +
        mapping.m13;
    if (!std::isfinite(sourceX) || !std::isfinite(sourceY))
        return;
    point.x = sourceX;
    point.y = sourceY;
}

void MonoApi::resetCanvasTransform() {
    _impl->isCanvasTransformActive.store(
        false, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(
            _impl->canvasPointMappingMutex);
        _impl->canvasPointMapping = {};
    }
    if (_impl->isCanvasTransformBridgeReady &&
        _impl->managedCanvasTransformReset) {
        _impl->invoke(_impl->managedCanvasTransformReset, nullptr);
    }
}

HookTargetResolution MonoApi::resolveHookTarget(HookPoint point) {
    const auto* spec = Bindings::hook(point);
    if (!isReady() || !spec ||
        !monoClassFromName || !monoCompileMethod) {
        return {};
    }
    const auto resolved = Bindings::resolveMethod(_impl->gameImage, *spec);
    if (!resolved.method) {
        _impl->log("Binding rejected: " + Bindings::describe(*spec) + "; observed=" + resolved.detail);
        return {nullptr, resolved.error == Bindings::BindingError::SignatureMismatch || resolved.error == Bindings::BindingError::Ambiguous
            ? HookFailureReason::SignatureMismatch : HookFailureReason::TargetMissing};
    }
    return {monoCompileMethod(static_cast<MonoMethod*>(resolved.method)), HookFailureReason::TargetMissing};
}

Core::Result MonoApi::validateBindings(Capability required) const {
    std::array<bool, static_cast<std::size_t>(Bindings::NativeMethod::Count)> methods{};
    std::array<bool, static_cast<std::size_t>(Bindings::NativeField::Count)> fields{};
    for (std::size_t i = 0; i < methods.size(); ++i) methods[i] = _impl->nativeMethod(static_cast<Bindings::NativeMethod>(i)) != nullptr;
    for (std::size_t i = 0; i < fields.size(); ++i) fields[i] = _impl->nativeFields[i] != nullptr;
    auto available = Bindings::bindingCapabilities(_impl->bindingGroups, methods, fields, _impl->stateBindingGroups);
    if (!_impl->brushSizeObject) available = static_cast<Capability>(static_cast<std::uint64_t>(available) & ~static_cast<std::uint64_t>(Capability::Brush));
    if (!_impl->usePenPressureObject) available = static_cast<Capability>(static_cast<std::uint64_t>(available) & ~static_cast<std::uint64_t>(Capability::Pressure));
    if (containsCapabilities(available, required)) return Core::Result::ok();
    std::string missing;
    for (const auto& [capability, name] : {
            std::pair{Capability::Brush, "Brush"}, {Capability::Layers, "Layers"},
            {Capability::Pressure, "Pressure"}, {Capability::Palette, "Palette"}, {Capability::Scissors, "Scissors"},
            {Capability::Shapes, "Shapes"}, {Capability::Immersive, "Immersive"}, {Capability::Canvas, "Canvas"}, {Capability::Privacy, "Privacy"},
            {Capability::Chain, "Chain"}}) {
        if (containsCapabilities(required, capability) && !containsCapabilities(available, capability)) {
            if (!missing.empty()) missing += ' ';
            missing += name;
        }
    }
    return Core::Result::failure("Game bindings unavailable: " + (missing.empty() ? std::string("unknown capability") : missing));
}

void MonoApi::setRawPressureReader(
    RawPressureReader reader) {
    _impl->rawPressureReader = std::move(reader);
}

void MonoApi::setLogger(Logger logger) {
    _impl->logger = std::move(logger);
}

void MonoApi::setResourceModule(void* module) noexcept {
    _impl->resourceModule = static_cast<HMODULE>(module);
}

void MonoApi::setPersistenceService(
    PersistenceService* persistence) noexcept {
    _persistence = persistence;
}




bool MonoApi::isLevelUnlockBridgeReady() const noexcept {
    return _impl->isLevelUnlockBridgeReady && !_impl->isShuttingDown.load();
}

bool MonoApi::isLassoReady() const noexcept {
    return !_impl->isShuttingDown.load() && (_impl->bindingGroups & Bindings::groupBit(Bindings::BridgeGroup::LassoErase));
}

bool MonoApi::activateLasso(MultiEraserRef eraser) {
    void* args[] = {eraser.get()};
    bool handled = false;
    return _impl->unbox(_impl->invoke(_impl->managedLassoActivate, nullptr, args), handled) && handled;
}

bool MonoApi::eraseLassoBatchItem(DrawModuleRef module, DrawableRef item) {
    void* args[] = {module.get(), item.get()};
    bool handled = false;
    if (!_impl->unbox(_impl->invoke(_impl->managedLassoEraseBatchItem, nullptr, args), handled))
        throw std::runtime_error("套索删除未完整完成");
    return handled;
}

bool MonoApi::updateLasso(MultiEraserRef eraser, bool inputAvailable) {
    std::uint8_t available = inputAvailable;
    void* arguments[] = {eraser.get(), &available};
    bool result = false;
    if (!_impl->unbox(_impl->invoke(_impl->managedLassoUpdate, nullptr, arguments), result))
        throw std::runtime_error("套索删除失败");
    return result;
}

void MonoApi::restoreNativeEraser() { _impl->invoke(_impl->managedLassoRestore, nullptr); }

void MonoApi::resetLasso() { _impl->invoke(_impl->managedLassoReset, nullptr); }

bool MonoApi::isButtonLimitsBridgeReady() const noexcept {
    return !_impl->isShuttingDown.load() &&
        (_impl->bindingGroups & Bindings::groupBit(Bindings::BridgeGroup::ButtonLimits)) != 0;
}

bool MonoApi::isFillManagementReady() const noexcept {
    return !_impl->isShuttingDown.load() &&
        (_impl->bindingGroups & Bindings::groupBit(Bindings::BridgeGroup::FillManagement)) != 0;
}
void MonoApi::resetFillManagement() {
    if (isFillManagementReady()) {
        _impl->invoke(_impl->managedFillReset, nullptr);
    }
}

void MonoApi::stopPendingFill() {
    if (_impl->managedFillStopPending) _impl->invoke(_impl->managedFillStopPending, nullptr);
}

bool MonoApi::suppressPublishedHover(SelectiveFillableRef selector) {
    if (!isFillManagementReady() || !selector) return false;
    void* args[] = {toMonoObject(selector)};
    bool suppress = false;
    return _impl->unbox(_impl->invoke(_impl->managedFillSuppressPublishedHover, nullptr, args), suppress) && suppress;
}

void MonoApi::fillToolTransition(DrawModuleRef module, int tool, bool force) {
    if (!module || !isFillManagementReady()) return;
    std::uint8_t forced = force;
    void* args[] = {module.get(), &tool, &forced};
    _impl->invoke(_impl->managedFillTransition, nullptr, args);
}

void MonoApi::fillToolHistory(DrawModuleRef module, bool after) {
    if (!module || !isFillManagementReady()) return;
    std::uint8_t completed = after;
    void* args[] = {module.get(), &completed};
    _impl->invoke(_impl->managedFillToolHistory, nullptr, args);
}

float MonoApi::tickFill(DrawModuleRef module, int clientWidth, int clientHeight, bool cursorPreview) {
    if (!isFillManagementReady()) return 0;
    std::uint8_t enabled = FillManagement::isOptimizationEnabled() ? 1 : 0;
    std::uint8_t preview = cursorPreview ? 1 : 0;
    void* args[] = {toMonoObject(module), &enabled, &clientWidth, &clientHeight, &preview};
    float pixels = 0;
    _impl->unbox(_impl->invoke(_impl->managedFillTick, nullptr, args), pixels);
    return std::isfinite(pixels) && pixels > 0 ? pixels : 0;
}

void MonoApi::observeFillRecolor(SelectiveFillableRef selector) {
    if (!isFillManagementReady() || !selector) return;
    void* args[] = {toMonoObject(selector)};
    _impl->invoke(_impl->managedFillObserveRecolor, nullptr, args);
}

Core::Result MonoApi::applyLevelUnlock(bool enabled) {
    if (!isLevelUnlockBridgeReady()) return Core::Result::failure("房间等级选择桥已关闭或不可用");
    std::uint8_t value = enabled ? 1 : 0;
    void* arguments[] = {&value};
    int applied = 0;
    return _impl->unbox(_impl->invoke(_impl->managedLevelUnlockApply, nullptr, arguments), applied) && applied
        ? Core::Result::ok() : Core::Result::failure("房间等级选择范围更新失败");
}

Core::Result MonoApi::applyButtonLimits(bool enabled) {
    if (!isButtonLimitsBridgeReady()) return Core::Result::failure("游戏按钮冷却桥已关闭或不可用");
    std::uint8_t value = enabled ? 1 : 0;
    void* arguments[] = {&value};
    int applied = 0;
    return _impl->unbox(_impl->invoke(_impl->managedButtonLimitsApply, nullptr, arguments), applied) && applied
        ? Core::Result::ok() : Core::Result::failure("游戏按钮点击限制更新失败");
}

void MonoApi::resetPressureSession() {
    if (_impl->gameThreadId.load(std::memory_order_acquire) == GetCurrentThreadId())
        _impl->invoke(_impl->managedResetSession, nullptr);
}

bool MonoApi::isImmersiveModeBridgeReady() const noexcept {
    return _impl->isImmersiveModeBridgeReady;
}

bool MonoApi::isReconnectDrawingReady() const noexcept {
    return !_impl->isShuttingDown.load(std::memory_order_acquire) &&
        (_impl->bindingGroups & Bindings::groupBit(Bindings::BridgeGroup::ReconnectDrawing)) != 0;
}

std::optional<std::string> MonoApi::tickReconnectDrawing() {
    if (!isReconnectDrawingReady() ||
        _impl->gameThreadId.load(std::memory_order_acquire) != GetCurrentThreadId())
        return {};
    if (!_impl->reconnectPauseQuery &&
        !_impl->unbox(_impl->invoke(_impl->managedReconnectEnable, nullptr), _impl->reconnectPauseQuery))
        throw std::runtime_error("无法启用重连绘画");
    auto* notice = _impl->invoke(_impl->managedReconnectPollNotice, nullptr);
    if (!notice) return std::nullopt;
    return Bridge::readMonoString(notice);
}

void MonoApi::resetReconnectDrawing() {
    if (_impl->gameThreadId.load(std::memory_order_acquire) == GetCurrentThreadId()) {
        _impl->reconnectPauseQuery = nullptr;
        _impl->invoke(_impl->managedReconnectReset, nullptr);
    }
}

bool MonoApi::shouldIgnoreReconnectPause() {
    if (_impl->gameThreadId.load(std::memory_order_acquire) != GetCurrentThreadId())
        return false;
    return _impl->reconnectPauseQuery && _impl->reconnectPauseQuery() != 0;
}

int MonoApi::beginReconnectDrawing(DrawModuleRef module) {
    if (!module || !isReconnectDrawingReady() ||
        _impl->gameThreadId.load(std::memory_order_acquire) != GetCurrentThreadId())
        return 0;
    int action = 0;
    void* arguments[] = {module.get(), &action};
    _impl->invoke(_impl->managedReconnectBeginDrawing, nullptr, arguments);
    return action;
}

void MonoApi::endReconnectDrawing(bool completed) {
    std::uint8_t normal = completed ? 1 : 0;
    void* arguments[] = {&normal};
    _impl->invoke(_impl->managedReconnectEndDrawing, nullptr, arguments);
}

bool MonoApi::isLobbyFullscreenReady() const noexcept {
    return !_impl->isShuttingDown.load(std::memory_order_acquire) &&
        (_impl->bindingGroups & Bindings::groupBit(Bindings::BridgeGroup::LobbyFullscreen)) != 0;
}

int MonoApi::tickLobbyFullscreen(bool inputAvailable) {
    if (!isLobbyFullscreenReady() ||
        _impl->gameThreadId.load(std::memory_order_acquire) != GetCurrentThreadId())
        return -1;
    int input = inputAvailable ? 1 : 0, result = -1;
    void* arguments[] = {&input};
    _impl->unbox(_impl->invoke(_impl->managedLobbyFullscreenTick, nullptr, arguments), result);
    return result;
}

bool MonoApi::commitLobbyFullscreen() {
    if (!isLobbyFullscreenReady() ||
        _impl->gameThreadId.load(std::memory_order_acquire) != GetCurrentThreadId())
        return false;
    int result = 0;
    return _impl->unbox(_impl->invoke(_impl->managedLobbyFullscreenCommit, nullptr), result) && result == 1;
}

void MonoApi::resetLobbyFullscreen() {
    if (_impl->gameThreadId.load(std::memory_order_acquire) == GetCurrentThreadId())
        _impl->invoke(_impl->managedLobbyFullscreenReset, nullptr);
}

int MonoApi::lobbyFullscreenPoint(DrawModuleRef module, Events::Vector2& point) {
    if (!isLobbyFullscreenReady() ||
        _impl->gameThreadId.load(std::memory_order_acquire) != GetCurrentThreadId())
        return -1;
    void* arguments[] = {module.get(), &point};
    int result = 0;
    _impl->unbox(_impl->invoke(_impl->managedLobbyFullscreenPoint, nullptr, arguments), result);
    return result;
}

bool MonoApi::tryGetGameViewport(std::uint32_t& width, std::uint32_t& height) {
    width = height = 0;
    std::int64_t packed = 0;
    if (!isReady() || _impl->gameThreadId.load(std::memory_order_acquire) != GetCurrentThreadId() ||
        !_impl->managedImmersiveGetViewportSize ||
        !_impl->unbox(_impl->invoke(_impl->managedImmersiveGetViewportSize, nullptr), packed))
        return false;
    const auto bits = static_cast<std::uint64_t>(packed);
    width = static_cast<std::uint32_t>(bits);
    height = static_cast<std::uint32_t>(bits >> 32);
    return width > 0 && height > 0;
}

Capabilities::ImmersiveSnapshot MonoApi::tickImmersiveMode() {
    Capabilities::ImmersiveSnapshot snapshot;
    if (!_impl->isImmersiveModeBridgeReady ||
        !_impl->managedImmersiveTick) {
        return snapshot;
    }

    std::uint8_t collectDiagnostics = 0;
    if (_impl->logger && _impl->managedImmersiveGetAnchorDiagnostics && monoStringToUtf8) {
        const ULONGLONG now = GetTickCount64();
        if (now >= _impl->nextImmersiveDiagnosticsAt) {
            _impl->nextImmersiveDiagnosticsAt = now + 1000;
            collectDiagnostics = 1;
        }
    }
    void* tickArguments[] = {&collectDiagnostics};
    std::int64_t packed = 0;
    if (!_impl->unbox(
            _impl->invoke(
                _impl->managedImmersiveTick,
                nullptr, tickArguments),
            packed)) {
        return snapshot;
    }

    if (!tryGetGameViewport(snapshot.viewportWidth, snapshot.viewportHeight)) {
        return snapshot;
    }

    if (collectDiagnostics) {
        MonoObject* value = _impl->invoke(
            _impl->managedImmersiveGetAnchorDiagnostics,
            nullptr);
        if (value) {
            char* utf8 = monoStringToUtf8(
                reinterpret_cast<MonoString*>(value));
            if (utf8) {
                std::string diagnostics(utf8);
                if (monoFree)
                    monoFree(utf8);
                if (diagnostics !=
                    _impl->lastImmersiveAnchorDiagnostics) {
                    _impl->lastImmersiveAnchorDiagnostics = diagnostics;
                    _impl->log(
                        "Immersive toolbar probe: " +
                        diagnostics.substr(0, 1500));
                }
            }
        }
    }

    const std::uint64_t bits =
        static_cast<std::uint64_t>(packed);
    snapshot.isAvailable = (bits & UINT64_C(1)) != 0;
    snapshot.isHidden = (bits & UINT64_C(2)) != 0;
    snapshot.isAnchorValid = (bits & UINT64_C(4)) != 0;
    snapshot.normalizedAnchorX = static_cast<std::uint16_t>(
        (bits >> 3) & UINT64_C(0xffff));
    snapshot.normalizedToggleTop = static_cast<std::uint16_t>(
        (bits >> 19) & UINT64_C(0xffff));
    const std::uint16_t packedTimer = static_cast<std::uint16_t>(
        (bits >> 35) & UINT64_C(0xffff));
    snapshot.remainingSeconds = static_cast<std::uint16_t>(
        packedTimer & UINT16_C(0x7fff));
    snapshot.hasTimer = (bits & (UINT64_C(1) << 51)) != 0;
    const std::uint64_t compactTimerTop =
        (bits >> 52) & UINT64_C(0x0fff);
    snapshot.normalizedTimerTop = static_cast<std::uint16_t>(
        (compactTimerTop * UINT64_C(0xffff) + UINT64_C(0x07ff)) /
        UINT64_C(0x0fff));
    return snapshot;
}

bool MonoApi::setImmersiveModeHidden(bool isHidden) {
    if (!_impl->isImmersiveModeBridgeReady ||
        !_impl->managedImmersiveSetHidden) {
        return false;
    }

    int hidden = isHidden ? 1 : 0;
    int result = 0;
    void* arguments[] = {&hidden};
    return _impl->unbox(
               _impl->invoke(
                   _impl->managedImmersiveSetHidden,
                   nullptr,
                   arguments),
               result) &&
           result != 0;
}

bool MonoApi::setImmersiveModeOptions(
    bool blockChat,
    bool keepDrawingTools) {
    if (!_impl->isImmersiveModeBridgeReady ||
        !_impl->managedImmersiveSetOptions) {
        return false;
    }

    int block = blockChat ? 1 : 0;
    int keepTools = keepDrawingTools ? 1 : 0;
    int result = 0;
    void* arguments[] = {&block, &keepTools};
    return _impl->unbox(
               _impl->invoke(
                   _impl->managedImmersiveSetOptions,
                   nullptr,
                   arguments),
               result) &&
           result != 0;
}

void MonoApi::resetImmersiveMode() {
    if (!_impl->isImmersiveModeBridgeReady ||
        !_impl->managedImmersiveReset) {
        return;
    }
    _impl->invoke(
        _impl->managedImmersiveReset,
        nullptr);
}

bool MonoApi::applyNativeRoomPrivacy(bool isHidden) {
    if (!_impl->isPrivacyBridgeReady ||
        !_impl->managedPrivacyApplyRoomCode) {
        return false;
    }
    int hidden = isHidden ? 1 : 0;
    void* arguments[] = {&hidden};
    int applied = 0;
    return _impl->unbox(
               _impl->invoke(
                   _impl->managedPrivacyApplyRoomCode,
                   nullptr,
                   arguments),
               applied) &&
        applied != 0;
}

void MonoApi::preparePrivacyPlayerName(
    PlayerNameOwnerRef owner,
    ManagedStringRef playerName,
    bool isSelf) {
    MonoObject* target = toMonoObject(owner);
    MonoObject* name = toMonoObject(playerName);
    if (!_impl->isPrivacyBridgeReady || !target || !name)
        return;

    int selfFlag = isSelf ? 1 : 0;
    void* arguments[] = {target, name, &selfFlag};
    _impl->invoke(
        _impl->managedPrivacyPreparePlayerName,
        nullptr,
        arguments);
}

void MonoApi::tickPrivacy() {
    if (!_impl->isPrivacyBridgeReady)
        return;
    _impl->invoke(_impl->managedPrivacyTick, nullptr);
}


void MonoApi::resetPrivacyPresentation() {
    if (!_impl->isPrivacyBridgeReady)
        return;
    _impl->invoke(
        _impl->managedPrivacyResetPresentation,
        nullptr);
}

Core::Result MonoApi::setGameMouseEnabled(bool isEnabled, bool finishReleasedStroke) {
    if (!monoGetRootDomain || !monoThreadAttach ||
        !monoImageLoaded || !monoClassFromName ||
        !monoClassGetMethodFromName ||
        !monoRuntimeInvoke) {
        return Core::Result::failure(
            "managed mouse input API is unavailable");
    }

    Bridge::attachThread();
    MonoMethod* getCurrentMouse = _impl->nativeMethod(Bindings::NativeMethod::CurrentMouse);
    MonoMethod* enableMouse = _impl->nativeMethod(Bindings::NativeMethod::EnableDevice);
    MonoMethod* disableMouse = _impl->nativeMethod(Bindings::NativeMethod::DisableDevice);
    MonoMethod* resetMouse = _impl->nativeMethod(Bindings::NativeMethod::ResetDevice);
    if (!getCurrentMouse || !enableMouse || !disableMouse || !resetMouse) {
        return Core::Result::failure("Unity InputSystem mouse control API is incomplete");
    }
    MonoObject* exception = nullptr;
    MonoObject* mouse = monoRuntimeInvoke(
        getCurrentMouse, nullptr, nullptr, &exception);
    if (!mouse || exception) {
        return Core::Result::failure(
            "Unity InputSystem current mouse is unavailable");
    }

    if (isEnabled) {
        void* arguments[] = {mouse};
        exception = nullptr;
        monoRuntimeInvoke(
            enableMouse, nullptr, arguments, &exception);
    } else {
        if (finishReleasedStroke) {
            bool completed = false;
            if (!_impl->unbox(_impl->invoke(_impl->managedFinishReleasedMouseStroke, nullptr), completed) || !completed)
                return Core::Result::failure("could not finalize released canvas stroke before mouse capture");
        }
        bool resetAllControls = true;
        void* resetArguments[] = {mouse, &resetAllControls};
        exception = nullptr;
        monoRuntimeInvoke(
            resetMouse, nullptr, resetArguments, &exception);
        if (!exception) {
            bool keepSendingEvents = false;
            void* arguments[] = {mouse, &keepSendingEvents};
            monoRuntimeInvoke(
                disableMouse, nullptr, arguments, &exception);
        }
    }
    if (exception) {
        return Core::Result::failure(
            isEnabled
                ? "failed to enable managed mouse input"
                : "failed to disable managed mouse input");
    }
    _impl->log(isEnabled
        ? "GUI mouse capture: game input enabled"
        : "GUI mouse capture: game input disabled");
    return Core::Result::ok();
}

Core::Result MonoApi::setRoomCodeHidden(bool isHidden) {
    if (!_impl->isPrivacyBridgeReady || !_persistence)
        return Core::Result::failure("隐私桥不可用");
    return _persistence->setRoomPrivacy(isHidden);
}

Core::Result MonoApi::setNameHidden(bool isHidden) {
    if (!_impl->isPrivacyBridgeReady ||
        !_impl->managedPrivacyApplyName) {
        return Core::Result::failure("隐私桥不可用");
    }
    int hidden = isHidden ? 1 : 0;
    void* arguments[] = {&hidden};
    int applied = 0;
    return _impl->unbox(
               _impl->invoke(
                   _impl->managedPrivacyApplyName,
                   nullptr,
                   arguments),
               applied) &&
            applied != 0
        ? Core::Result::ok()
        : Core::Result::failure("游戏名隐私更新失败");
}

bool MonoApi::persistenceHasKey(std::string_view key) {
    if (key.empty() ||
        !_impl->isPersistenceBridgeReady ||
        !_impl->managedPersistenceHasKey ||
        !_impl->domain ||
        !monoStringNew) {
        return false;
    }

    const std::string ownedKey(key);
    MonoString* managedKey =
        monoStringNew(_impl->domain, ownedKey.c_str());
    if (!managedKey)
        return false;

    void* arguments[] = {managedKey};
    int found = 0;
    return _impl->unbox(
        _impl->invoke(
            _impl->managedPersistenceHasKey,
            nullptr,
            arguments),
        found) &&
        found != 0;
}

int MonoApi::persistenceLoadInt(
    std::string_view key,
    int fallback) {
    if (key.empty() ||
        !_impl->isPersistenceBridgeReady ||
        !_impl->managedPersistenceLoadInt ||
        !_impl->domain ||
        !monoStringNew) {
        return fallback;
    }

    const std::string ownedKey(key);
    MonoString* managedKey =
        monoStringNew(_impl->domain, ownedKey.c_str());
    if (!managedKey)
        return fallback;

    int result = fallback;
    void* arguments[] = {managedKey, &fallback};
    _impl->unbox(
        _impl->invoke(
            _impl->managedPersistenceLoadInt,
            nullptr,
            arguments),
        result);
    return result;
}

std::string MonoApi::persistenceLoadString(std::string_view key) {
    if (key.empty() ||
        !_impl->isPersistenceBridgeReady ||
        !_impl->managedPersistenceLoadString ||
        !_impl->domain ||
        !monoStringNew ||
        !monoStringToUtf8 || !monoFree) {
        return {};
    }

    const std::string ownedKey(key);
    MonoString* managedKey =
        monoStringNew(_impl->domain, ownedKey.c_str());
    if (!managedKey)
        return {};

    void* arguments[] = {managedKey};
    MonoObject* result = _impl->invoke(
        _impl->managedPersistenceLoadString,
        nullptr,
        arguments);
    if (!result)
        return {};

    const std::unique_ptr<char, MonoFreeFunction> utf8(
        monoStringToUtf8(reinterpret_cast<MonoString*>(result)), monoFree);
    if (!utf8)
        return {};
    constexpr std::size_t ConMaximumRawSettingBytes = 4096;
    const std::size_t length = strnlen_s(utf8.get(), ConMaximumRawSettingBytes + 1);
    if (length > ConMaximumRawSettingBytes)
        return {};
    return std::string(utf8.get(), length);
}

ShortcutSnapshot MonoApi::gameShortcutBindings() {
    if (!_impl->isPersistenceBridgeReady ||
        !_impl->managedReadGameShortcuts ||
        !monoStringToUtf8 || !monoFree) {
        return {};
    }

    MonoObject* result = _impl->invoke(
        _impl->managedReadGameShortcuts,
        nullptr);
    if (!result)
        return {};

    const std::unique_ptr<char, MonoFreeFunction> utf8(
        monoStringToUtf8(reinterpret_cast<MonoString*>(result)), monoFree);
    if (!utf8)
        return {};
    constexpr std::size_t ConMaximumShortcutSnapshotBytes = 4096;
    const std::size_t length = strnlen_s(utf8.get(), ConMaximumShortcutSnapshotBytes + 1);
    if (length > ConMaximumShortcutSnapshotBytes)
        return {};
    return decodeGameShortcuts(std::string_view(utf8.get(), length));
}

bool MonoApi::persistenceStoreInt(
    std::string_view key,
    int value) {
    if (key.empty() ||
        !_impl->isPersistenceBridgeReady ||
        !_impl->managedPersistenceStoreInt ||
        !_impl->domain ||
        !monoStringNew) {
        return false;
    }

    const std::string ownedKey(key);
    MonoString* managedKey =
        monoStringNew(_impl->domain, ownedKey.c_str());
    if (!managedKey)
        return false;

    void* arguments[] = {managedKey, &value};
    int saved = 0;
    return _impl->unbox(
               _impl->invoke(
                   _impl->managedPersistenceStoreInt,
                   nullptr,
                   arguments),
               saved) &&
        saved != 0;
}

bool MonoApi::persistenceStoreString(
    std::string_view key,
    std::string_view value) {
    constexpr std::size_t ConMaximumRawSettingBytes = 4096;
    if (key.empty() || value.size() > ConMaximumRawSettingBytes ||
        !_impl->isPersistenceBridgeReady ||
        !_impl->managedPersistenceStoreString ||
        !_impl->domain ||
        !monoStringNew) {
        return false;
    }

    const std::string ownedKey(key);
    const std::string ownedValue(value);
    MonoString* managedKey =
        monoStringNew(_impl->domain, ownedKey.c_str());
    MonoString* managedValue =
        monoStringNew(_impl->domain, ownedValue.c_str());
    if (!managedKey || !managedValue)
        return false;

    void* arguments[] = {managedKey, managedValue};
    int saved = 0;
    return _impl->unbox(
               _impl->invoke(
                   _impl->managedPersistenceStoreString,
                   nullptr,
                   arguments),
               saved) &&
        saved != 0;
}

bool MonoApi::persistenceFlush() {
    if (!_impl->isPersistenceBridgeReady ||
        !_impl->managedPersistenceFlush) {
        return false;
    }
    int flushed = 0;
    return _impl->unbox(
               _impl->invoke(
                   _impl->managedPersistenceFlush,
                   nullptr),
               flushed) &&
        flushed != 0;
}

bool MonoApi::isReady() const noexcept {
    return _impl->isReady.load(std::memory_order_acquire) &&
           !_impl->isShuttingDown.load(
               std::memory_order_acquire);
}

DrawModuleRef MonoApi::drawModule() {
    return DrawModuleRef(
        MonoAccess::stateProperty(_impl->bindings, nullptr, Bindings::StateGetter::ActiveDrawModule));
}

bool MonoApi::isBrushSize(
    PersistentIntRef object) const noexcept {
    return toMonoObject(object) == _impl->brushSizeObject;
}

int MonoApi::persistentIntValue(
    PersistentIntRef object) {
    MonoObject* persistentInt = toMonoObject(object);
    int value = 0;
    if (!persistentInt ||
        !_impl->persistentIntGetter ||
        !_impl->unbox(
            _impl->invoke(
                _impl->persistentIntGetter,
                persistentInt),
            value)) {
        return isBrushSize(object)
            ? _impl->brushValue
            : 0;
    }
    return value;
}

void MonoApi::rememberBrushValue(int value) noexcept {
    _impl->brushValue = std::clamp(value, 1, 99);
}

bool MonoApi::setBrushRangeEnabled(bool isEnabled) {
    if (!_impl->managedConfigureBrushRange ||
        !_impl->brushSizeObject) {
        return false;
    }
    std::uint8_t enabledValue = isEnabled ? 1 : 0;
    void* arguments[] = {
        _impl->brushSizeObject,
        nullptr,
        &enabledValue};
    std::uint8_t configured = 0;
    const bool isApplied = _impl->unbox(
        _impl->invoke(
            _impl->managedConfigureBrushRange,
            nullptr,
            arguments),
        configured) &&
        configured != 0;
    if (isApplied) {
        brushSize();
        _impl->log(isEnabled
            ? "Game runtime brush range: 1-99"
            : "Game runtime brush range: native restored");
    }
    return isApplied;
}

int MonoApi::brushSize() {
    if (!_impl->brushSizeObject)
        return _impl->brushValue;
    const int value = persistentIntValue(
        PersistentIntRef(_impl->brushSizeObject));
    rememberBrushValue(value);
    return _impl->brushValue;
}

void MonoApi::setBrushSize(int value) {
    if (!_impl->brushSizeObject ||
        !_impl->persistentIntClass) {
        return;
    }
    value = std::clamp(value, 1, 99);
    MonoMethod* setter = _impl->nativeMethod(Bindings::NativeMethod::SetInt);
    void* arguments[] = {&value};
    _impl->invoke(
        setter, _impl->brushSizeObject, arguments);
}

void MonoApi::configureBrushSlider(
    ScrollBrushRef object) {
    MonoObject* scroll = toMonoObject(object);
    if (!scroll || !monoObjectGetClass)
        return;

    MonoObject* slider = nullptr;
    if (!_impl->readField(
            scroll,
            _impl->nativeField(Bindings::NativeField::BrushSlider),
            slider) ||
        !slider) {
        return;
    }

    std::uint8_t enabledValue = 1;
    void* arguments[] = {
        _impl->brushSizeObject,
        slider,
        &enabledValue};
    _impl->invoke(
        _impl->managedConfigureBrushRange,
        nullptr,
        arguments);
    if (_impl->managedApplyBrushKeyboardShortcuts) {
        void* shortcutArguments[] = {scroll, slider};
        _impl->invoke(
            _impl->managedApplyBrushKeyboardShortcuts,
            nullptr,
            shortcutArguments);
    }
}

void MonoApi::applyBrushToCurrentLine(
    DrawModuleRef module) {
    MonoObject* drawModule = toMonoObject(module);
    MonoObject* line = nullptr;
    if (!drawModule ||
        !_impl->readField(
            drawModule,
            _impl->lineInProgressField,
            line) ||
        !line) {
        return;
    }
    applyBrushToDrawable(DrawableRef(line));
}

void MonoApi::applyBrushToDrawable(
    DrawableRef drawable) {
    MonoObject* object = toMonoObject(drawable);
    if (!object)
        return;
    const std::uint8_t brush =
        static_cast<std::uint8_t>(brushSize());
    void* arguments[] = {
        const_cast<std::uint8_t*>(&brush)};
    _impl->invoke(
        _impl->drawableSetBrushSize,
        object,
        arguments);
}

int MonoApi::loadBrushSlot(
    int slot, int defaultValue) {
    return _persistence
        ? _persistence->loadBrushSlot(slot, defaultValue)
        : std::clamp(defaultValue, 1, 99);
}

void MonoApi::saveBrushSlot(int slot, int value) {
    if (_persistence)
        _persistence->saveBrushSlot(slot, value);
}

bool MonoApi::isStraightLineReady() const noexcept {
    return _impl->managedBeginStraightLine && _impl->managedStraightenLine && _impl->managedResetStraightLine;
}

bool MonoApi::beginStraightLine(
    DrawModuleRef module) {
    MonoObject* drawModule = toMonoObject(module);
    if (!drawModule || !_impl->managedBeginStraightLine)
        return false;
    void* arguments[] = {drawModule};
    bool isPrepared = false;
    return _impl->unbox(
               _impl->invoke(
                   _impl->managedBeginStraightLine,
                   nullptr,
                   arguments),
               isPrepared) &&
           isPrepared;
}

bool MonoApi::straightenCurrentLine(
    DrawModuleRef module) {
    MonoObject* drawModule = toMonoObject(module);
    if (!drawModule || !_impl->managedStraightenLine)
        return false;
    void* arguments[] = {drawModule};
    bool isStraightened = false;
    return _impl->unbox(
               _impl->invoke(
                   _impl->managedStraightenLine,
                   nullptr,
                   arguments),
               isStraightened) &&
           isStraightened;
}

void MonoApi::resetStraightLine() {
    if (_impl->gameThreadId.load(std::memory_order_acquire) == GetCurrentThreadId())
        _impl->invoke(_impl->managedResetStraightLine, nullptr);
}

bool MonoApi::isStrokeSmoothingReady() const noexcept {
    return (_impl->bindingGroups & Bindings::groupBit(Bindings::BridgeGroup::StrokeSmoothing)) != 0;
}

bool MonoApi::beginStrokeSmoothing(DrawModuleRef module, int strengthPercent) {
    if (!module || _impl->gameThreadId.load(std::memory_order_acquire) != GetCurrentThreadId())
        return false;
    std::int32_t strength = strengthPercent;
    void* arguments[] = {toMonoObject(module), &strength};
    bool active = false;
    return _impl->unbox(_impl->invoke(_impl->managedBeginStrokeSmoothing, nullptr, arguments), active) && active;
}

bool MonoApi::observeStrokeSmoothing(DrawModuleRef module, bool observeAppend) {
    if (!module || _impl->gameThreadId.load(std::memory_order_acquire) != GetCurrentThreadId())
        return false;
    std::uint8_t append = observeAppend ? 1 : 0;
    void* arguments[] = {toMonoObject(module), &append};
    bool active = false;
    return _impl->unbox(_impl->invoke(_impl->managedObserveStrokeSmoothing, nullptr, arguments), active) && active;
}

void MonoApi::resetStrokeSmoothing() {
    if (_impl->gameThreadId.load(std::memory_order_acquire) == GetCurrentThreadId())
        _impl->invoke(_impl->managedResetStrokeSmoothing, nullptr);
}

int MonoApi::tickNativeLayers(
    DrawModuleRef module, int defaultLayerId) {
    MonoObject* drawModule = toMonoObject(module);
    if (!_impl->isNativeLayerBridgeReady ||
        !_impl->managedLayersTick) {
        return -1;
    }
    void* arguments[] = {
        drawModule, &defaultLayerId};
    int result = -1;
    _impl->unbox(
        _impl->invoke(
            _impl->managedLayersTick, nullptr, arguments),
        result);
    return result;
}

bool MonoApi::isNativeLayerChainModule(
    DrawModuleRef module) {
    MonoObject* drawModule = toMonoObject(module);
    if (!drawModule ||
        !_impl->isNativeLayerBridgeReady ||
        !_impl->managedLayersIsChainModule) {
        return false;
    }

    void* arguments[] = {drawModule};
    bool result = false;
    _impl->unbox(
        _impl->invoke(
            _impl->managedLayersIsChainModule,
            nullptr,
            arguments),
        result);
    return result;
}

bool MonoApi::isPointerOverNativeLayerDrawSurface(
    DrawModuleRef module) {
    MonoObject* drawModule = toMonoObject(module);
    if (!drawModule ||
        !_impl->isNativeLayerBridgeReady ||
        !_impl->managedLayersIsPointerOverDrawSurface) {
        return false;
    }

    void* arguments[] = {drawModule};
    bool result = false;
    _impl->unbox(
        _impl->invoke(
            _impl->managedLayersIsPointerOverDrawSurface,
            nullptr,
            arguments),
        result);
    return result;
}

bool MonoApi::tryGetNativeLayerExpandHintAnchor(
    Capabilities::LayerHintAnchor& anchor) {
    anchor = {};
    if (!_impl->isNativeLayerBridgeReady ||
        !_impl->managedLayersGetExpandHintAnchor) {
        return false;
    }

    std::int64_t packed = 0;
    std::int32_t viewportWidth = 0, viewportHeight = 0;
    void* arguments[] = {&viewportWidth, &viewportHeight};
    if (!_impl->unbox(
            _impl->invoke(
                _impl->managedLayersGetExpandHintAnchor,
                nullptr, arguments),
            packed) || viewportWidth <= 0 || viewportHeight <= 0) {
        return false;
    }

    const std::uint64_t bits =
        static_cast<std::uint64_t>(packed);
    if ((bits & UINT64_C(1)) == 0)
        return false;
    anchor.centerX = static_cast<std::uint16_t>(
        (bits >> 1) & UINT64_C(0xffff));
    anchor.centerY = static_cast<std::uint16_t>(
        (bits >> 17) & UINT64_C(0xffff));
    anchor.isBadgeCenter = (bits & (UINT64_C(1) << 33)) != 0;
    anchor.viewportWidth = static_cast<std::uint32_t>(viewportWidth);
    anchor.viewportHeight = static_cast<std::uint32_t>(viewportHeight);
    return true;
}

bool MonoApi::readNativeLayerDocument(DrawModuleRef module, Capabilities::LayerDocumentSnapshot& snapshot) {
    if (!module || !_impl->isNativeLayerBridgeReady || !_impl->managedLayersDocumentSnapshot ||
        !monoArrayLength || !monoArrayAddrWithSize) return false;
    void* arguments[] = {toMonoObject(module)};
    auto* values = reinterpret_cast<MonoArray*>(_impl->invoke(_impl->managedLayersDocumentSnapshot, nullptr, arguments));
    if (!values) return false;
    const int count = monoArrayLength(values);
    if (count != 14) return false;
    std::vector<std::int64_t> copied;
    copied.reserve(static_cast<std::size_t>(count));
    for (int index = 0; index < count; ++index) {
        const auto* value = monoArrayAddrWithSize(values, sizeof(std::int64_t), index);
        if (!value) return false;
        std::int64_t item = 0;
        std::memcpy(&item, value, sizeof(item));
        copied.push_back(item);
    }
    return Capabilities::decodeLayerDocumentSnapshot(copied, snapshot);
}

Capabilities::LayerEditResult MonoApi::applyNativeLayerCommand(
    DrawModuleRef module, const Capabilities::LayerCommand& command) {
    using Capabilities::LayerEditResult;
    if (command.type != Capabilities::LayerCommandType::Select && !flushPressureStrokes(true))
        return LayerEditResult::Busy;
    if (!module || !_impl->isNativeLayerBridgeReady || !_impl->managedLayersApplyCommand ||
        command.generation > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) ||
        command.revision > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) return LayerEditResult::Unavailable;
    auto generation = static_cast<std::int64_t>(command.generation);
    auto revision = static_cast<std::int64_t>(command.revision);
    int kind = static_cast<int>(command.type), layerId = command.layerId;
    void* arguments[] = {toMonoObject(module), &generation, &revision, &kind, &layerId};
    int result = static_cast<int>(LayerEditResult::Unavailable);
    if (!_impl->unbox(_impl->invoke(_impl->managedLayersApplyCommand, nullptr, arguments), result) ||
        result < 0 || result > static_cast<int>(LayerEditResult::Failed)) return LayerEditResult::Unavailable;
    return static_cast<LayerEditResult>(result);
}

void MonoApi::stopNativeLayerEditing(DrawModuleRef module) {
    if (!module || !_impl->isNativeLayerBridgeReady || !_impl->managedLayersStopEditing) return;
    void* arguments[] = {toMonoObject(module)};
    _impl->invoke(_impl->managedLayersStopEditing, nullptr, arguments);
}

void MonoApi::trackNativeLayerDrawable(
    DrawModuleRef module,
    DrawableRef drawable) {
    MonoObject* drawModule = toMonoObject(module);
    MonoObject* value = toMonoObject(drawable);
    if (!drawModule || !value ||
        !_impl->isNativeLayerBridgeReady ||
        !_impl->managedLayersTrackDrawable) {
        return;
    }
    void* arguments[] = {
        drawModule, value};
    _impl->invoke(_impl->managedLayersTrackDrawable, nullptr, arguments);
}

void MonoApi::trackNativeLayerActiveDrawables(
    DrawModuleRef module) {
    MonoObject* drawModule = toMonoObject(module);
    if (!drawModule ||
        !_impl->isNativeLayerBridgeReady ||
        !_impl->managedLayersTrackActiveDrawables ||
        !_impl->lineInProgressField ||
        !_impl->shapeInProgressField) {
        return;
    }

    MonoObject* lineInProgress = nullptr;
    MonoObject* shapeInProgress = nullptr;
    if (!_impl->readField(
            drawModule,
            _impl->lineInProgressField,
            lineInProgress) ||
        !_impl->readField(
            drawModule,
            _impl->shapeInProgressField,
            shapeInProgress)) {
        return;
    }
    void* arguments[] = {
        drawModule,
        lineInProgress,
        shapeInProgress};
    _impl->invoke(_impl->managedLayersTrackActiveDrawables, nullptr, arguments);
}

void MonoApi::completeNativeLayerHistoryMutation(
    DrawModuleRef module) {
    MonoObject* drawModule = toMonoObject(module);
    if (!drawModule ||
        !_impl->isNativeLayerBridgeReady ||
        !_impl->managedLayersCompleteHistoryMutation) {
        return;
    }
    void* arguments[] = {drawModule};
    _impl->invoke(_impl->managedLayersCompleteHistoryMutation, nullptr, arguments);
}

DrawableListRef MonoApi::filterNativeLayerDrawables(
    DrawModuleRef module,
    DrawableListRef original) {
    MonoObject* drawModule = toMonoObject(module);
    MonoObject* source = toMonoObject(original);
    if (!drawModule || !source ||
        !_impl->isNativeLayerBridgeReady ||
        !_impl->managedLayersFilterDrawables) {
        return original;
    }
    void* arguments[] = {drawModule, source};
    MonoObject* result = _impl->invoke(
        _impl->managedLayersFilterDrawables,
        nullptr,
        arguments);
    return result ? DrawableListRef(result) : original;
}

bool MonoApi::isDrawableInSelectedNativeLayer(
    DrawModuleRef module,
    DrawableRef drawable) {
    MonoObject* drawModule = toMonoObject(module);
    MonoObject* value = toMonoObject(drawable);
    if (!drawModule || !value ||
        !_impl->isNativeLayerBridgeReady ||
        !_impl->managedLayersIsSelectedDrawable) {
        return false;
    }
    void* arguments[] = {drawModule, value};
    bool isResult = false;
    return _impl->unbox(
               _impl->invoke(
                   _impl->managedLayersIsSelectedDrawable,
                   nullptr,
                   arguments),
               isResult) &&
           isResult;
}

ExistingLinesRef MonoApi::filterNativeFillLines(
    DrawModuleRef module,
    ExistingLinesRef original) {
    MonoObject* drawModule = toMonoObject(module);
    MonoObject* source = toMonoObject(original);
    if (!drawModule || !source ||
        !_impl->isNativeLayerBridgeReady ||
        !_impl->managedLayersFilterFillLines) {
        return original;
    }
    void* arguments[] = {
        drawModule,
        source};
    MonoObject* result = _impl->invoke(
        _impl->managedLayersFilterFillLines,
        nullptr,
        arguments);
    return result ? ExistingLinesRef(result) : original;
}

bool MonoApi::tryCreateOptimizedFill(
    DrawModuleRef module,
    Vector2 point) {
    MonoObject* drawModule = toMonoObject(module);
    if (!drawModule ||
        !_impl->isNativeLayerBridgeReady ||
        !_impl->managedLayersCreateOptimizedFill) {
        return false;
    }
    std::uint8_t fillOptimizationEnabled = FillManagement::isOptimizationEnabled() ? 1 : 0;
    int gapTolerance = FillManagement::gapTolerance();
    void* arguments[] = {drawModule, &point, &fillOptimizationEnabled, &gapTolerance};
    bool isResult = false;
    return _impl->unbox(
               _impl->invoke(
                   _impl->managedLayersCreateOptimizedFill,
                   nullptr,
                   arguments),
               isResult) &&
           isResult;
}

bool MonoApi::tryCreateCentralFill(DrawModuleRef module) {
    if (!_impl->isNativeLayerBridgeReady || !module) return false;
    std::uint8_t enabled = FillManagement::isOptimizationEnabled() ? 1 : 0;
    int gapTolerance = FillManagement::gapTolerance();
    std::uint8_t clickTarget = FillManagement::isClickTargetEnabled() ? 1 : 0;
    void* arguments[] = {toMonoObject(module), &enabled, &gapTolerance, &clickTarget};
    bool result = false;
    return _impl->unbox(_impl->invoke(_impl->managedLayersCentralFill, nullptr, arguments), result) && result;
}

bool MonoApi::shouldSuppressFillRecolor(SelectiveFillableRef selector) {
    if (!_impl->isNativeLayerBridgeReady || !selector) return false;
    std::uint8_t enabled = FillManagement::isOptimizationEnabled() ? 1 : 0;
    std::uint8_t clickTarget = FillManagement::isClickTargetEnabled() ? 1 : 0;
    void* arguments[] = {toMonoObject(selector), &enabled, &clickTarget};
    bool result = false;
    return _impl->unbox(_impl->invoke(_impl->managedLayersSuppressFillRecolor, nullptr, arguments), result) && result;
}

bool MonoApi::finishComicShape(ShapeCreatorRef creator) {
    if (!creator || !_impl->isNativeLayerBridgeReady) return false;
    std::int32_t handled = 0;
    void* arguments[] = {toMonoObject(creator), &handled};
    _impl->invoke(_impl->managedLayersFinishComicShape, nullptr, arguments);
    return handled != 0;
}

bool MonoApi::usesNativeLayerPreciseClear(DrawModuleRef module) {
    if (!module || !_impl->isNativeLayerBridgeReady || !_impl->managedLayersUsesPreciseClear) return false;
    void* arguments[] = {toMonoObject(module)};
    bool result = false;
    return _impl->unbox(_impl->invoke(_impl->managedLayersUsesPreciseClear, nullptr, arguments), result) && result;
}

bool MonoApi::suppressHiddenNativeLayerMessage(SyncControllerRef controller, PartyMessageRef message) {
    if (!controller || !message || !_impl->isNativeLayerBridgeReady || !_impl->managedLayersSuppressHiddenMessage) return false;
    void* arguments[] = {toMonoObject(controller), toMonoObject(message)};
    bool result = false;
    return _impl->unbox(_impl->invoke(_impl->managedLayersSuppressHiddenMessage, nullptr, arguments), result) && result;
}

Capabilities::LayerClearOperation MonoApi::beginNativeLayerClear(
    DrawModuleRef module, bool isSync) {
    MonoObject* drawModule = toMonoObject(module);
    if (!drawModule ||
        !_impl->isNativeLayerBridgeReady ||
        !_impl->managedLayersBeginClear) {
        return {};
    }
    const std::uint8_t synchronize = isSync ? 1 : 0;
    void* arguments[] = {
        drawModule,
        const_cast<std::uint8_t*>(&synchronize)};
    std::int64_t operation = 0;
    return _impl->unbox(
               _impl->invoke(
                   _impl->managedLayersBeginClear,
                   nullptr,
                   arguments),
               operation) ? Capabilities::LayerClearOperation{operation} : Capabilities::LayerClearOperation{};
}

void MonoApi::completeNativeLayerClear(
    DrawModuleRef module, Capabilities::LayerClearOperation operation, bool isOriginalCalled) {
    MonoObject* drawModule = toMonoObject(module);
    if (!drawModule ||
        !_impl->isNativeLayerBridgeReady ||
        !_impl->managedLayersCompleteClear) {
        return;
    }
    const std::uint8_t called =
        isOriginalCalled ? 1 : 0;
    void* arguments[] = {
        drawModule,
        &operation.value,
        const_cast<std::uint8_t*>(&called)};
    _impl->invoke(_impl->managedLayersCompleteClear, nullptr, arguments);
}

std::string MonoApi::nativeLayerStatus() {
    if (!_impl->isNativeLayerBridgeReady ||
        !_impl->managedLayersGetStatus ||
        !monoStringToUtf8) {
        return "图层桥不可用";
    }
    MonoObject* result = _impl->invoke(
        _impl->managedLayersGetStatus, nullptr);
    if (!result)
        return "图层状态不可用";
    char* utf8 = monoStringToUtf8(
        reinterpret_cast<MonoString*>(result));
    if (!utf8)
        return "图层状态不可用";
    std::string value(utf8);
    if (monoFree)
        monoFree(utf8);
    return value;
}

void MonoApi::resetNativeLayers() {
    if (!_impl->isNativeLayerBridgeReady ||
        !_impl->managedLayersRestoreReset) {
        return;
    }
    _impl->invoke(
        _impl->managedLayersRestoreReset, nullptr);
}

bool MonoApi::loadNativeLayerPanelGeometry(std::uint16_t& normalizedX,
    std::uint16_t& normalizedY,
    std::uint16_t& normalizedWidth,
    std::uint16_t& normalizedHeight, bool virtualBoard) {
    return _persistence &&
        _persistence->loadNativeLayerPanelGeometry(normalizedX,
            normalizedY,
            normalizedWidth,
            normalizedHeight, virtualBoard);
}

void MonoApi::saveNativeLayerPanelGeometry(std::uint16_t normalizedX,
    std::uint16_t normalizedY,
    std::uint16_t normalizedWidth,
    std::uint16_t normalizedHeight, bool virtualBoard) {
    if (_persistence) {
        _persistence->saveNativeLayerPanelGeometry(normalizedX,
            normalizedY,
            normalizedWidth,
            normalizedHeight, virtualBoard);
    }
}

bool MonoApi::isGameTextInputFocused() {
    if (!isReady() ||
        !_impl->gameTextInputFocusedGetter) {
        return true;
    }

    std::uint8_t focused = 0;
    if (!_impl->unbox(
            _impl->invoke(
                _impl->gameTextInputFocusedGetter,
                nullptr),
            focused)) {
        return true;
    }
    return focused != 0;
}

bool MonoApi::isQuickPaletteBridgeReady() const noexcept {
    return _impl->isQuickPaletteBridgeReady;
}

bool MonoApi::isDropperBridgeReady() const noexcept {
    return _impl->isDropperBridgeReady;
}

void MonoApi::tickQuickPalette(
    DrawModuleRef module,
    bool shouldToggle) {
    MonoObject* drawModule = toMonoObject(module);
    if (!_impl->isQuickPaletteBridgeReady ||
        !_impl->managedQuickPaletteTick) {
        return;
    }

    int toggleValue = shouldToggle ? 1 : 0;
    void* arguments[] = {drawModule, &toggleValue};
    _impl->invoke(_impl->managedQuickPaletteTick, nullptr, arguments);
}

void MonoApi::resetQuickPalette() {
    if (_impl->isQuickPaletteBridgeReady &&
        _impl->managedQuickPaletteReset) {
        _impl->invoke(
            _impl->managedQuickPaletteReset,
            nullptr);
    }
}

bool MonoApi::isPaletteFillDragReady() const noexcept {
    return _impl->isPaletteFillDragBridgeReady;
}

bool MonoApi::setPaletteFillDragEnabled(bool isEnabled) {
    if (!_impl->isPaletteFillDragBridgeReady ||
        !_impl->managedPaletteFillDragSetEnabled) {
        return false;
    }

    int enabledValue = isEnabled ? 1 : 0;
    void* arguments[] = {&enabledValue};
    int result = 0;
    return _impl->unbox(
               _impl->invoke(
                   _impl->managedPaletteFillDragSetEnabled,
                   nullptr,
                   arguments),
               result) &&
           result != 0;
}

bool MonoApi::shouldSuppressPalettePrimaryDown() {
    if (!_impl->isPaletteFillDragBridgeReady ||
        !_impl->managedPaletteFillDragShouldSuppress) {
        return false;
    }

    int result = 0;
    return _impl->unbox(
               _impl->invoke(
                   _impl->managedPaletteFillDragShouldSuppress,
                   nullptr),
               result) &&
           result != 0;
}

bool MonoApi::tickPaletteFillDrag(
    DrawModuleRef module,
    bool isInputAllowed,
    Capabilities::PaletteFillDragSnapshot& snapshot) {
    snapshot = {};
    MonoObject* drawModule = toMonoObject(module);
    if (!_impl->isPaletteFillDragBridgeReady ||
        !_impl->managedPaletteFillDragTick) {
        return false;
    }

    int inputAllowedValue = isInputAllowed ? 1 : 0;
    void* arguments[] = {drawModule, &inputAllowedValue};
    std::int64_t packed = 0;
    if (!_impl->unbox(
            _impl->invoke(
                _impl->managedPaletteFillDragTick,
                nullptr,
                arguments),
            packed)) {
        return false;
    }

    const std::uint64_t bits =
        static_cast<std::uint64_t>(packed);
    snapshot.isActive = (bits & UINT64_C(1)) != 0;
    if (!snapshot.isActive)
        return true;

    snapshot.packedRgb = static_cast<std::uint32_t>(
        (bits >> 1) & UINT64_C(0x00ffffff));
    snapshot.normalizedX = static_cast<std::uint16_t>(
        (bits >> 25) & UINT64_C(0xffff));
    snapshot.normalizedY = static_cast<std::uint16_t>(
        (bits >> 41) & UINT64_C(0xffff));
    return true;
}

bool MonoApi::tryPickDrawableColor(
    DrawModuleRef module,
    ColorPickFallback emptyFallback,
    std::uint32_t& packedRgb) {
    packedRgb = 0;
    MonoObject* drawModule = toMonoObject(module);
    if (!drawModule ||
        !_impl->isDropperBridgeReady ||
        !_impl->managedDropperTryPickDrawableColor) {
        return false;
    }
    if (!flushPressureStrokes()) return false;

    int emptyFallbackValue = static_cast<int>(emptyFallback);
    void* arguments[] = {drawModule, &emptyFallbackValue};
    int result = -1;
    if (!_impl->unbox(
            _impl->invoke(
                _impl->managedDropperTryPickDrawableColor,
                nullptr,
                arguments),
            result) ||
        result < 0) {
        return false;
    }
    packedRgb = static_cast<std::uint32_t>(result) & 0x00ffffffu;
    return true;
}

std::optional<bool> MonoApi::tryActivateOptimizedDropper(
    DrawModuleRef module,
    int tool,
    bool force,
    bool allowColorReset,
    bool allowComic) {
    MonoObject* drawModule = toMonoObject(module);
    if (!drawModule ||
        !_impl->isDropperBridgeReady ||
        !_impl->managedDropperTryActivateOptimized) {
        return std::nullopt;
    }

    int forceValue = force ? 1 : 0;
    int allowColorResetValue = allowColorReset ? 1 : 0;
    std::uint8_t comic = allowComic;
    void* arguments[] = {
        drawModule,
        &tool,
        &forceValue,
        &allowColorResetValue,
        &comic};
    int result = -1;
    if (!_impl->unbox(_impl->invoke(_impl->managedDropperTryActivateOptimized, nullptr, arguments), result) || result < 0)
        return std::nullopt;
    return result != 0;
}

bool MonoApi::tryApplyNativePick(
    DrawModuleRef module,
    ColorPickFallback emptyFallback,
    bool allowDrawablePick,
    bool allowEmptyFallback) {
    MonoObject* drawModule = toMonoObject(module);
    if (!drawModule ||
        !_impl->isDropperBridgeReady ||
        !_impl->managedDropperTryApplyNativePick) {
        return false;
    }

    int emptyFallbackValue = static_cast<int>(emptyFallback);
    int allowDrawablePickValue = allowDrawablePick ? 1 : 0;
    int allowEmptyFallbackValue = allowEmptyFallback ? 1 : 0;
    void* arguments[] = {
        drawModule,
        &emptyFallbackValue,
        &allowDrawablePickValue,
        &allowEmptyFallbackValue};
    int result = 0;
    return _impl->unbox(
               _impl->invoke(
                   _impl->managedDropperTryApplyNativePick,
                   nullptr,
                   arguments),
               result) &&
           result != 0;
}

bool MonoApi::isPointerOverDrawableSurface(
    DrawModuleRef module) {
    MonoObject* drawModule = toMonoObject(module);
    if (!drawModule ||
        !_impl->isDropperBridgeReady ||
        !_impl->managedDropperIsPointerOverDrawableSurface) {
        return false;
    }

    void* arguments[] = {drawModule};
    int result = 0;
    return _impl->unbox(
               _impl->invoke(
                   _impl->managedDropperIsPointerOverDrawableSurface,
                   nullptr,
                   arguments),
               result) &&
           result != 0;
}

bool MonoApi::isPenPressureEnabled() {
    const auto parent = ModuleRuntime::moduleAdmin().status(Core::ModuleIds::ConPenPressure);
    if (!parent || !parent->isEnabled())
        return false;
    const auto outline = ModuleRuntime::moduleAdmin().status(Core::ModuleIds::ConStrokeOutline);
    if (!outline || !outline->isEnabled())
        return false;
    bool isEnabled = false;
    return _impl->usePenPressureObject &&
           _impl->persistentBoolGetter &&
           _impl->unbox(
               _impl->invoke(
                   _impl->persistentBoolGetter,
                   _impl->usePenPressureObject),
               isEnabled) &&
           isEnabled;
}

void MonoApi::togglePenPressure() {
    if (!_impl->persistentBoolClass ||
        !_impl->usePenPressureObject) {
        return;
    }
    MonoMethod* getter = _impl->nativeMethod(Bindings::NativeMethod::GetBool);
    MonoMethod* setter = _impl->nativeMethod(Bindings::NativeMethod::SetBool);
    bool isCurrent = false;
    if (!_impl->unbox(
            _impl->invoke(
                getter, _impl->usePenPressureObject),
            isCurrent)) {
        return;
    }
    const std::uint8_t next = isCurrent ? 0 : 1;
    void* arguments[] = {
        const_cast<std::uint8_t*>(&next)};
    _impl->invoke(
        setter, _impl->usePenPressureObject, arguments);
    _impl->log(next
        ? "Game runtime pressure input: enabled"
        : "Game runtime pressure input: disabled");
}

float MonoApi::readRawPressure() {
    return _impl->rawPressureReader
        ? _impl->rawPressureReader()
        : 0.0f;
}

void MonoApi::beginPressureStroke(
    DrawModuleRef module,
    Capabilities::Pressure::StrokeOptions options) {
    MonoObject* drawModule = toMonoObject(module);
    if (!drawModule || !_impl->managedBeginStroke)
        return;
    int brush = brushSize();
    std::uint8_t optimizeStart = options.optimizeStart ? 1 : 0;
    std::uint8_t optimizeEnd = options.optimizeEnd ? 1 : 0;
    std::uint8_t fillEndGap = options.fillEndGap ? 1 : 0;
    std::uint8_t ignoreSingleClick = options.ignoreSingleClick ? 1 : 0;
    void* arguments[] = {
        drawModule,
        &brush,
        &optimizeStart,
        &optimizeEnd,
        &fillEndGap,
        &ignoreSingleClick};
    _impl->invoke(_impl->managedBeginStroke, nullptr, arguments);
}

bool MonoApi::isPressureStrokeActive(
    DrawModuleRef module) {
    MonoObject* drawModule = toMonoObject(module);
    if (!drawModule || !_impl->managedIsActive)
        return false;
    void* arguments[] = {drawModule};
    bool isActive = false;
    return _impl->unbox(
               _impl->invoke(
                   _impl->managedIsActive,
                   nullptr,
                   arguments),
               isActive) &&
           isActive;
}

Capabilities::Pressure::FinishResult MonoApi::buildPressureStroke(
    DrawModuleRef module,
    bool addFinishingPoint) {
    using FinishResult = Capabilities::Pressure::FinishResult;
    MonoObject* drawModule = toMonoObject(module);
    if (!drawModule || !_impl->managedBuildStroke)
        return FinishResult::Native;
    std::uint8_t addPoint = addFinishingPoint ? 1 : 0;
    void* arguments[] = {drawModule, &addPoint};
    std::int32_t result = 0;
    if (!_impl->unbox(_impl->invoke(_impl->managedBuildStroke, nullptr, arguments), result))
        return FinishResult::Native;
    switch (result) {
    case static_cast<int>(FinishResult::NativeWithoutPoint):
        return FinishResult::NativeWithoutPoint;
    case static_cast<int>(FinishResult::Completed):
        return FinishResult::Completed;
    default:
        return FinishResult::Native;
    }
}

void MonoApi::commitPressureUndo(
    DrawModuleRef module) {
    MonoObject* drawModule = toMonoObject(module);
    if (!drawModule || !_impl->managedCommitUndo)
        return;
    void* arguments[] = {drawModule};
    _impl->invoke(
        _impl->managedCommitUndo, nullptr, arguments);

}

void MonoApi::cancelPressureStroke() {
    _impl->invoke(_impl->managedCancelStroke, nullptr);
}

void MonoApi::finishEnhancedStroke() {
    if (_impl->gameThreadId.load(std::memory_order_acquire) == GetCurrentThreadId())
        _impl->invoke(_impl->managedFinishEnhancedStroke, nullptr);
}

void MonoApi::tickPressureStrokes() {
    _impl->invoke(_impl->managedPressureTick, nullptr);
}

bool MonoApi::recordSyncDrawingLine(DrawModuleRef module, PartyMessageRef message) {
    if (!module || !message || !_impl->managedRecordSyncLine) return false;
    void* arguments[] = {toMonoObject(module), toMonoObject(message)};
    bool completed = false;
    return _impl->unbox(_impl->invoke(_impl->managedRecordSyncLine, nullptr, arguments), completed) && completed;
}

bool MonoApi::flushPressureStrokes(bool finishActive) {
    if (!_impl->managedPressureFlush) return true;
    std::uint8_t finish = finishActive ? 1 : 0;
    void* arguments[] = {&finish};
    bool completed = false;
    const bool result = _impl->unbox(_impl->invoke(_impl->managedPressureFlush, nullptr, arguments), completed) && completed;
    return result;
}

void MonoApi::stopPressureWork() {
    if (_impl->gameThreadId.load(std::memory_order_acquire) == GetCurrentThreadId())
        _impl->invoke(_impl->managedPressureStop, nullptr);
    else
        _impl->invoke(_impl->managedPressureStopWork, nullptr);
}

bool MonoApi::captureUndo(UndoSystemRef history, UndoEventRef undo, bool scoped) {
    MonoObject* value = toMonoObject(undo);
    if (!value || !_impl->managedCaptureUndo)
        return false;
    std::uint8_t capture = scoped ? 1 : 0;
    void* arguments[] = {toMonoObject(history), value, &capture};
    bool captured = false;
    return _impl->unbox(_impl->invoke(
        _impl->managedCaptureUndo, nullptr, arguments), captured) && captured;
}

float MonoApi::addPressureSample(
    DrawModuleRef module,
    Vector2 point,
    float pressure) {
    MonoObject* drawModule = toMonoObject(module);
    if (!drawModule || !_impl->managedAddSample) {
        return -1.0f;
    }
    int brush = brushSize();
    void* arguments[] = {
        drawModule, &point, &pressure, &brush};
    float factor = -1.0f;
    _impl->unbox(
        _impl->invoke(
            _impl->managedAddSample, nullptr, arguments),
        factor);
    return factor;
}

void MonoApi::setLastPointThickness(
    DrawModuleRef module, float factor) {
    MonoObject* drawModule = toMonoObject(module);
    MonoObject* line = nullptr;
    if (!drawModule ||
        !_impl->readField(
            drawModule,
            _impl->lineInProgressField,
            line) ||
        !line ||
        !monoObjectGetClass) {
        return;
    }
    MonoObject* polyline = nullptr;
    if (!_impl->readField(
            line,
            _impl->nativeField(Bindings::NativeField::Polyline),
            polyline) ||
        !polyline) {
        return;
    }

    MonoMethod* countGetter = _impl->nativeMethod(Bindings::NativeMethod::PolylineCount);
    MonoMethod* setThickness = _impl->nativeMethod(Bindings::NativeMethod::PolylineThickness);

    int count = 0;
    if (!_impl->unbox(
            _impl->invoke(
                countGetter,
                polyline),
            count) ||
        count <= 0 ||
        !setThickness) {
        return;
    }

    int pointIndex = count - 1;
    void* arguments[] = {&pointIndex, &factor};
    _impl->invoke(
        setThickness,
        polyline,
        arguments);
}

Capabilities::Scissors::EraseResult MonoApi::deletePressureGroup(
    DrawModuleRef module,
    DrawableRef drawable) {
    MonoObject* drawModule = toMonoObject(module);
    MonoObject* drawElement = toMonoObject(drawable);
    using EraseResult = Capabilities::Scissors::EraseResult;
    if (!drawModule || !drawElement)
        return EraseResult::NotGrouped;
    if (!_impl->managedDeletePressureGroup)
        return EraseResult::Failed;
    void* arguments[] = {drawModule, drawElement};
    std::int32_t result = 0;
    if (!_impl->unbox(_impl->invoke(_impl->managedDeletePressureGroup, nullptr, arguments), result))
        return EraseResult::Failed;
    switch (result) {
    case static_cast<int>(EraseResult::NotGrouped): return EraseResult::NotGrouped;
    case static_cast<int>(EraseResult::Completed): return EraseResult::Completed;
    default: return EraseResult::Failed;
    }
}

bool MonoApi::commitCapturedUndo(
    DrawModuleRef module) {
    MonoObject* drawModule = toMonoObject(module);
    if (!drawModule || !_impl->managedCommitCapturedUndo)
        return false;
    void* arguments[] = {drawModule};
    bool committed = false;
    return _impl->unbox(_impl->invoke(_impl->managedCommitCapturedUndo, nullptr, arguments), committed) && committed;
}

void MonoApi::setPolygonMinimumDistance(
    ShapeCreatorRef creator, float distance) {
    MonoObject* object = toMonoObject(creator);
    if (!object || !monoObjectGetClass)
        return;
    MonoClassField* field = _impl->nativeField(Bindings::NativeField::PolygonDistance);
    _impl->writeField(object, field, distance);
}

bool MonoApi::readScissorTarget(
    SelectiveLineEraseRef eraser,
    DrawModuleRef& module,
    DrawableRef& drawable) {
    MonoObject* object = toMonoObject(eraser);
    if (!object || !monoObjectGetClass)
        return false;
    bool isHovered = false;
    if (!_impl->readField(
            object,
            _impl->nativeField(Bindings::NativeField::ScissorHovered),
            isHovered) ||
        !isHovered) {
        return false;
    }

    MonoObject* drawModule = nullptr;
    MonoObject* drawElement = nullptr;
    if (!_impl->readField(
            object,
            _impl->nativeField(Bindings::NativeField::ScissorModule),
            drawModule) ||
        !_impl->readField(
            object,
            _impl->nativeField(Bindings::NativeField::ScissorDrawable),
            drawElement) ||
        !drawModule ||
        !drawElement) {
        return false;
    }
    module = DrawModuleRef(drawModule);
    drawable = DrawableRef(drawElement);
    return true;
}

void MonoApi::deleteDrawable(
    DrawModuleRef module,
    DrawableRef drawable) {
    MonoObject* drawModule = toMonoObject(module);
    MonoObject* drawElement = toMonoObject(drawable);
    if (!drawModule || !drawElement ||
        !monoObjectGetClass) {
        return;
    }
    MonoMethod* deletedPrecise = _impl->nativeMethod(Bindings::NativeMethod::DeletePrecise);
    void* arguments[] = {drawElement};
    _impl->invoke(deletedPrecise, drawModule, arguments);
}

void MonoApi::tryHostSkipChainPresentation() {
    if (!_impl->gameImage)
        return;
    auto* active = MonoAccess::stateProperty(_impl->bindings, nullptr, Bindings::StateGetter::ActiveRoundManager);
    if (!active) return;
    if (active == MonoAccess::stateField(_impl->bindings, nullptr, Bindings::StateField::ComicInstance)) {
        if (_impl->managedComicPresentationSkip)
            _impl->invoke(_impl->managedComicPresentationSkip, nullptr);
        return;
    }
    MonoObject* manager = MonoAccess::stateField(_impl->bindings, nullptr, Bindings::StateField::ChainInstance);
    if (manager != active || !monoObjectGetClass)
        return;
    bool isHost = false;
    if (!_impl->unbox(
            _impl->invoke(
                _impl->nativeMethod(Bindings::NativeMethod::IsHost),
                manager),
            isHost) ||
        !isHost) {
        return;
    }
    MonoMethod* nextChain = _impl->nativeMethod(Bindings::NativeMethod::NextChain);
    const std::uint8_t markCurrentDone = 1;
    void* arguments[] = {
        const_cast<std::uint8_t*>(&markCurrentDone)};
    if (nextChain) {
        _impl->invoke(nextChain, manager, arguments);
        _impl->log(
            "Game runtime chain presentation: host skipped");
    }
}

void MonoApi::setRgbColor(
    DrawModuleRef module,
    std::uint32_t packedRgb) {
    MonoObject* drawModule = toMonoObject(module);
    if (!drawModule || !_impl->setRgbColorMethod)
        return;
    Color color{
        static_cast<float>((packedRgb >> 16) & 0xffu) /
            255.0f,
        static_cast<float>((packedRgb >> 8) & 0xffu) /
            255.0f,
        static_cast<float>(packedRgb & 0xffu) /
            255.0f,
        1.0f};
    std::int32_t updatePicker = 1;
    std::int32_t forceChange = 1;
    std::int32_t isTemporary = 0;
    std::int32_t withSound = 0;
    std::int32_t ignoreTip = 1;
    void* arguments[] = {
        &color,
        &updatePicker,
        &forceChange,
        &isTemporary,
        &withSound,
        &ignoreTip};
    _impl->invoke(
        _impl->setRgbColorMethod,
        drawModule,
        arguments);
}

}

