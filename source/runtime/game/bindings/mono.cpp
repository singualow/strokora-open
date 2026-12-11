#include "runtime/game/bindings/mono.h"
#include "runtime/mono/api.h"

#include <cstring>
#include <memory>

namespace Strokora::Game::Bindings {
namespace {

using namespace Strokora::Mono;

std::string typeName(MonoType* type) {
    constexpr int ConReflectionFormat = 1;
    char* raw = type ? monoTypeGetNameFull(type, ConReflectionFormat) : nullptr;
    if (!raw) return {};
    const std::unique_ptr<char, MonoFreeFunction> owned(raw, monoFree);
    return std::string(owned.get());
}

MonoClass* findClass(MonoImage* image, std::string_view type) {
    const auto slash = type.find('/');
    const auto outer = type.substr(0, slash);
    const auto separator = outer.rfind('.');
    const std::string nameSpace = separator == std::string_view::npos ? "" : std::string(outer.substr(0, separator));
    const std::string name(outer.substr(separator == std::string_view::npos ? 0 : separator + 1));
    auto* klass = monoClassFromName(image, nameSpace.c_str(), name.c_str());
    std::size_t start = slash;
    while (klass && start != std::string_view::npos) {
        if (!monoClassGetNestedTypes || !monoClassGetName) return nullptr;
        const auto end = type.find('/', start + 1);
        const auto nested = type.substr(start + 1, end == std::string_view::npos ? end : end - start - 1);
        void* iterator = nullptr;
        MonoClass* match = nullptr;
        while (auto* candidate = monoClassGetNestedTypes(klass, &iterator)) {
            const char* candidateName = monoClassGetName(candidate);
            if (candidateName && nested == candidateName) { match = candidate; break; }
        }
        klass = match;
        start = end;
    }
    return klass;
}

}

bool readBoxedValue(void* object, void* value, std::size_t size) {
    if (!object || !value || size == 0 || !monoObjectGetClass || !monoClassIsValueType ||
        !monoClassValueSize || !monoObjectUnbox) return false;
    auto* boxed = static_cast<MonoObject*>(object);
    auto* klass = monoObjectGetClass(boxed);
    if (!klass || !monoClassIsValueType(klass)) return false;
    std::uint32_t alignment = 0;
    const int actualSize = monoClassValueSize(klass, &alignment);
    if (actualSize <= 0 || static_cast<std::size_t>(actualSize) != size) return false;
    const void* raw = monoObjectUnbox(boxed);
    if (!raw) return false;
    std::memcpy(value, raw, size);
    return true;
}

ResolvedMethod resolveMethod(void* image, const MethodContract& contract) {
    if (!image || !monoClassFromName) return {nullptr, BindingError::ApiUnavailable};
    return resolveMethodOnClass(findClass(static_cast<MonoImage*>(image), contract.type), contract);
}

ResolvedMethod resolveMethodOnClass(void* klassValue, const MethodContract& contract) {
    if (!monoClassGetMethods || !monoMethodSignature || !monoSignatureGetReturnType ||
        !monoSignatureGetParamCount || !monoSignatureGetParams || !monoSignatureGetCallConv || !monoMethodGetFlags ||
        !monoMethodGetGenericContainer || !monoTypeGetNameFull || !monoClassGetType || !monoClassGetImage || !monoImageGetName ||
        !monoMethodGetName || !monoFree) return {nullptr, BindingError::ApiUnavailable};
    auto* klass = static_cast<MonoClass*>(klassValue);
    if (!klass) return {nullptr, BindingError::TypeMissing};
    auto* ownerImage = monoClassGetImage(klass);
    const char* assemblyName = ownerImage ? monoImageGetName(ownerImage) : nullptr;
    if (!assemblyName || canonicalAssembly(assemblyName) != canonicalAssembly(contract.assembly))
        return {nullptr, BindingError::TypeMissing};

    ResolvedMethod found;
    const std::string declaringType = typeName(monoClassGetType(klass));
    if (canonicalType(declaringType) != canonicalType(contract.type)) return {nullptr, BindingError::TypeMissing};
    void* iterator = nullptr;
    while (auto* candidate = monoClassGetMethods(klass, &iterator)) {
        const char* memberName = monoMethodGetName(candidate);
        if (!memberName || contract.name != memberName) continue;
        auto* signature = monoMethodSignature(candidate);
        found.error = BindingError::SignatureMismatch;
        if (!signature) continue;
        std::uint32_t implementationFlags = 0;
        const auto count = monoSignatureGetParamCount(signature);
        if (count != contract.parameterCount) continue;
        MethodShape shape{assemblyName, declaringType, memberName, typeName(monoSignatureGetReturnType(signature)),
            (monoMethodGetFlags(candidate, &implementationFlags) & 0x10u) != 0,
            monoMethodGetGenericContainer(candidate) != nullptr, monoSignatureGetCallConv(signature)};
        void* parameterIterator = nullptr;
        for (std::uint32_t index = 0; index < count; ++index)
            shape.parameters.push_back(typeName(monoSignatureGetParams(signature, &parameterIterator)));
        if (!matches(contract, shape)) {
            found.detail = shape.type + "." + shape.name + "(";
            for (const auto& parameter : shape.parameters) found.detail += parameter + ";";
            found.detail += "):" + shape.result + (shape.isStatic ? " static" : " instance") +
                " generic=" + std::to_string(shape.isGeneric) + " convention=" + std::to_string(shape.callingConvention);
            continue;
        }
        if (found.method) return {nullptr, BindingError::Ambiguous};
        found.method = candidate;
    }
    if (found.method) found.error = BindingError::None;
    return found;
}

ResolvedMethod resolveReceiverMethod(void* image, std::string_view receiver, const MethodContract& contract) {
    if (!image || !monoClassFromName || !monoClassGetParent || !monoClassGetType || !monoTypeGetNameFull || !monoFree)
        return {nullptr, BindingError::ApiUnavailable};
    for (auto* klass = findClass(static_cast<MonoImage*>(image), receiver); klass; klass = monoClassGetParent(klass))
        if (canonicalType(typeName(monoClassGetType(klass))) == canonicalType(contract.type))
            return resolveMethodOnClass(klass, contract);
    return {nullptr, BindingError::TypeMissing};
}

bool acceptsReceiver(void* object, void* declaringClass) {
    if (!object || !declaringClass || !monoObjectGetClass || !monoClassGetParent) return false;
    for (auto* klass = monoObjectGetClass(static_cast<MonoObject*>(object)); klass; klass = monoClassGetParent(klass))
        if (klass == declaringClass) return true;
    return false;
}

bool acceptsReceiver(void* object, std::string_view declaringType, std::string_view assembly) {
    if (!object || !monoObjectGetClass || !monoClassGetParent || !monoClassGetType || !monoTypeGetNameFull ||
        !monoClassGetImage || !monoImageGetName || !monoFree) return false;
    for (auto* klass = monoObjectGetClass(static_cast<MonoObject*>(object)); klass; klass = monoClassGetParent(klass)) {
        const char* imageName = monoImageGetName(monoClassGetImage(klass));
        if (imageName && canonicalAssembly(imageName) == canonicalAssembly(assembly) &&
            canonicalType(typeName(monoClassGetType(klass))) == canonicalType(declaringType)) return true;
    }
    return false;
}

void* invokeBoundGetter(void* object, void* methodValue) {
    if (!methodValue || !monoMethodGetFlags || !monoMethodSignature || !monoSignatureGetParamCount ||
        !monoMethodGetClass || !monoRuntimeInvoke || !monoClassGetParent || !monoObjectGetClass) return nullptr;
    auto* method = static_cast<MonoMethod*>(methodValue);
    auto* signature = monoMethodSignature(method);
    if (!signature || monoSignatureGetParamCount(signature) != 0) return nullptr;
    std::uint32_t implementation = 0;
    const auto flags = monoMethodGetFlags(method, &implementation);
    if ((flags & 0x10u) == 0) {
        if (!object) return nullptr;
        if (!acceptsReceiver(object, monoMethodGetClass(method))) return nullptr;
        if ((flags & 0x40u) != 0) {
            if (!monoObjectGetVirtualMethod) return nullptr;
            method = monoObjectGetVirtualMethod(static_cast<MonoObject*>(object), method);
            if (!method) return nullptr;
        }
    } else if (object) return nullptr;
    MonoObject* exception = nullptr;
    auto* value = monoRuntimeInvoke(method, object, nullptr, &exception);
    return exception ? nullptr : value;
}

ResolvedField resolveField(void* image, const FieldContract& contract) {
    if (!image || !monoClassFromName || !monoClassGetFieldFromName || !monoFieldGetType || !monoFieldGetFlags ||
        !monoFieldGetParent || !monoClassGetImage || !monoImageGetName || !monoClassGetType || !monoTypeGetNameFull || !monoFree)
        return {nullptr, BindingError::ApiUnavailable};
    auto* klass = findClass(static_cast<MonoImage*>(image), contract.type);
    if (!klass) return {nullptr, BindingError::TypeMissing};
    auto* field = monoClassGetFieldFromName(klass, std::string(contract.name).c_str());
    if (!field) return {};
    auto* parent = monoFieldGetParent(field);
    auto* ownerImage = parent ? monoClassGetImage(parent) : nullptr;
    const char* assembly = ownerImage ? monoImageGetName(ownerImage) : nullptr;
    if (!assembly || !parent) return {nullptr, BindingError::TypeMissing};
    FieldShape shape{assembly, typeName(monoClassGetType(parent)), std::string(contract.name),
        typeName(monoFieldGetType(field)), (monoFieldGetFlags(field) & 0x10u) != 0};
    if (!matches(contract, shape))
        return {nullptr, BindingError::SignatureMismatch, shape.type + "." + shape.name + ":" + shape.valueType +
            (shape.isStatic ? " static" : " instance")};
    return {field, BindingError::None};
}

ResolvedMethod BindingCache::resolveNativeMethod(void* image, NativeMethod id) {
    const auto index = static_cast<std::size_t>(id);
    auto resolved = resolveMethod(image, ConNativeMethods[index]);
    _nativeMethods[index] = resolved.method;
    return resolved;
}

ResolvedField BindingCache::resolveStateField(void* image, StateField id) {
    const auto index = static_cast<std::size_t>(id);
    auto resolved = resolveField(image, ConStateFields[index].field);
    _stateFields[index] = {resolved.field,
        resolved.field ? monoFieldGetParent(static_cast<MonoClassField*>(resolved.field)) : nullptr};
    return resolved;
}

ResolvedMethod BindingCache::resolveStateGetter(void* image, StateGetter id) {
    const auto index = static_cast<std::size_t>(id);
    const auto& contract = ConStateGetters[index];
    auto resolved = resolveReceiverMethod(image, contract.receiver, contract.method);
    _stateGetters[index] = {resolved.method,
        resolved.method ? findClass(static_cast<MonoImage*>(image), contract.receiver) : nullptr};
    return resolved;
}

void BindingCache::reset() noexcept {
    _nativeMethods.fill(nullptr);
    _stateFields.fill({});
    _stateGetters.fill({});
}

void* BindingCache::nativeMethod(NativeMethod id) const noexcept {
    return _nativeMethods[static_cast<std::size_t>(id)];
}

void* BindingCache::stateField(void* domain, void* object, StateField id) const {
    const auto index = static_cast<std::size_t>(id);
    const auto& slot = _stateFields[index];
    if (!slot.field || !domain || !monoFieldGetValueObject ||
        (!ConStateFields[index].field.isStatic && !acceptsReceiver(object, slot.receiver))) return nullptr;
    return monoFieldGetValueObject(static_cast<MonoDomain*>(domain), static_cast<MonoClassField*>(slot.field), object);
}

void* BindingCache::stateProperty(void* object, StateGetter id) const {
    const auto index = static_cast<std::size_t>(id);
    const auto& slot = _stateGetters[index];
    if (!slot.method ||
        (!ConStateGetters[index].method.isStatic && !acceptsReceiver(object, slot.receiver))) return nullptr;
    return invokeBoundGetter(object, slot.method);
}

bool validateValueLayout(void* image, const ValueLayoutContract& contract, std::string& detail) {
    detail = std::string(contract.assembly) + ":" + std::string(contract.type);
    if (!image || !monoClassFromName || !monoClassIsValueType || !monoClassIsEnum || !monoClassEnumBaseType ||
        !monoClassValueSize || !monoFieldGetOffset || !monoFieldGetType || !monoFieldGetFlags || !monoClassGetType ||
        !monoClassGetFieldFromName || !monoClassGetImage || !monoImageGetName || !monoTypeGetNameFull || !monoFree) return false;
    auto* klass = findClass(static_cast<MonoImage*>(image), contract.type);
    if (!klass || !monoClassIsValueType(klass)) return false;
    const char* assembly = monoImageGetName(monoClassGetImage(klass));
    if (!assembly || canonicalAssembly(assembly) != canonicalAssembly(contract.assembly) ||
        canonicalType(typeName(monoClassGetType(klass))) != contract.type) return false;
    std::uint32_t alignment = 0;
    const int size = monoClassValueSize(klass, &alignment);
    detail += " size=" + std::to_string(size) + " alignment=" + std::to_string(alignment);
    if (size != contract.size || alignment != contract.alignment) return false;
    if (monoClassIsEnum(klass)) {
        const auto underlying = canonicalType(typeName(monoClassEnumBaseType(klass)));
        detail += " enum=" + underlying;
        if (underlying != contract.enumBase) return false;
    } else if (!contract.enumBase.empty()) return false;
    for (const auto& field : ConValueFields) {
        if (field.owner != contract.type) continue;
        auto* actual = monoClassGetFieldFromName(klass, std::string(field.name).c_str());
        if (!actual || (monoFieldGetFlags(actual) & 0x10u) != 0 ||
            canonicalType(typeName(monoFieldGetType(actual))) != field.type) return false;
        const auto offset = monoFieldGetOffset(actual);
        detail += " " + std::string(field.name) + "@" + std::to_string(offset);
        if (offset != sizeof(void*) * 2 + field.offset) return false;
    }
    detail.clear();
    return true;
}

}
