#pragma once

#include "runtime/game/bindings/contract.h"
#include "runtime/game/bindings/abi.h"
#include "runtime/game/bindings/native.h"
#include "runtime/game/bindings/state.h"

namespace Strokora::Game::Bindings {

enum class BindingError { None, ApiUnavailable, TypeMissing, MemberMissing, SignatureMismatch, Ambiguous };
struct ResolvedMethod {
    void* method = nullptr;
    BindingError error = BindingError::MemberMissing;
    std::string detail;
};

ResolvedMethod resolveMethod(void* image, const MethodContract& contract);
ResolvedMethod resolveMethodOnClass(void* klass, const MethodContract& contract);
ResolvedMethod resolveReceiverMethod(void* image, std::string_view receiver, const MethodContract& contract);

struct ResolvedField {
    void* field = nullptr;
    BindingError error = BindingError::MemberMissing;
    std::string detail;
};
ResolvedField resolveField(void* image, const FieldContract& contract);
bool validateValueLayout(void* image, const ValueLayoutContract& contract, std::string& detail);
bool acceptsReceiver(void* object, void* declaringClass);
bool acceptsReceiver(void* object, std::string_view declaringType, std::string_view assembly);
void* invokeBoundGetter(void* object, void* method);
bool readBoxedValue(void* object, void* value, std::size_t size);

class BindingCache final {
public:
    ResolvedMethod resolveNativeMethod(void* image, NativeMethod id);
    ResolvedField resolveStateField(void* image, StateField id);
    ResolvedMethod resolveStateGetter(void* image, StateGetter id);
    void reset() noexcept;

    void* nativeMethod(NativeMethod id) const noexcept;
    void* stateField(void* domain, void* object, StateField id) const;
    void* stateProperty(void* object, StateGetter id) const;

private:
    struct FieldSlot { void* field = nullptr; void* receiver = nullptr; };
    struct GetterSlot { void* method = nullptr; void* receiver = nullptr; };
    std::array<void*, std::size(ConNativeMethods)> _nativeMethods{};
    std::array<FieldSlot, std::size(ConStateFields)> _stateFields{};
    std::array<GetterSlot, std::size(ConStateGetters)> _stateGetters{};
};

}
