#include "runtime/mono/api.h"

#include <Windows.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>

namespace Strokora::Mono {

MonoGetRootDomainFunction monoGetRootDomain = nullptr;
MonoThreadAttachFunction monoThreadAttach = nullptr;
MonoImageLoadedFunction monoImageLoaded = nullptr;
MonoClassFromNameFunction monoClassFromName = nullptr;
MonoClassGetMethodFromNameFunction monoClassGetMethodFromName = nullptr;
MonoClassGetFieldFromNameFunction monoClassGetFieldFromName = nullptr;
MonoRuntimeInvokeFunction monoRuntimeInvoke = nullptr;
MonoMethodGetNameFunction monoMethodGetName = nullptr;
MonoObjectToStringFunction monoObjectToString = nullptr;
MonoFieldGetValueFunction monoFieldGetValue = nullptr;
MonoFieldGetValueObjectFunction monoFieldGetValueObject = nullptr;
MonoObjectGetClassFunction monoObjectGetClass = nullptr;
MonoClassGetParentFunction monoClassGetParent = nullptr;
MonoMethodGetClassFunction monoMethodGetClass = nullptr;
MonoObjectGetVirtualMethodFunction monoObjectGetVirtualMethod = nullptr;
MonoStringNewFunction monoStringNew = nullptr;
MonoStringCharsFunction monoStringChars = nullptr;
MonoStringLengthFunction monoStringLength = nullptr;
MonoStringToUtf8Function monoStringToUtf8 = nullptr;
MonoFreeFunction monoFree = nullptr;
MonoFieldSetValueFunction monoFieldSetValue = nullptr;
MonoObjectUnboxFunction monoObjectUnbox = nullptr;
MonoArrayLengthFunction monoArrayLength = nullptr;
MonoArrayAddrWithSizeFunction monoArrayAddrWithSize = nullptr;
MonoCompileMethodFunction monoCompileMethod = nullptr;
MonoImageOpenFromDataFullFunction monoImageOpenFromDataFull = nullptr;
MonoAssemblyLoadFromFullFunction monoAssemblyLoadFromFull = nullptr;
MonoAssemblyGetImageFunction monoAssemblyGetImage = nullptr;
MonoClassGetMethodsFunction monoClassGetMethods = nullptr;
MonoMethodSignatureFunction monoMethodSignature = nullptr;
MonoSignatureGetReturnTypeFunction monoSignatureGetReturnType = nullptr;
MonoSignatureGetParamCountFunction monoSignatureGetParamCount = nullptr;
MonoSignatureGetParamsFunction monoSignatureGetParams = nullptr;
MonoSignatureGetCallConvFunction monoSignatureGetCallConv = nullptr;
MonoMethodGetFlagsFunction monoMethodGetFlags = nullptr;
MonoMethodGetGenericContainerFunction monoMethodGetGenericContainer = nullptr;
MonoTypeGetNameFullFunction monoTypeGetNameFull = nullptr;
MonoClassGetTypeFunction monoClassGetType = nullptr;
MonoClassGetImageFunction monoClassGetImage = nullptr;
MonoImageGetNameFunction monoImageGetName = nullptr;
MonoFieldGetTypeFunction monoFieldGetType = nullptr;
MonoFieldGetFlagsFunction monoFieldGetFlags = nullptr;
MonoFieldGetParentFunction monoFieldGetParent = nullptr;
MonoClassGetNestedTypesFunction monoClassGetNestedTypes = nullptr;
MonoClassGetNameFunction monoClassGetName = nullptr;
MonoClassIsValueTypeFunction monoClassIsValueType = nullptr;
MonoClassIsEnumFunction monoClassIsEnum = nullptr;
MonoClassEnumBaseTypeFunction monoClassEnumBaseType = nullptr;
MonoClassValueSizeFunction monoClassValueSize = nullptr;
MonoFieldGetOffsetFunction monoFieldGetOffset = nullptr;

namespace {

std::atomic<bool> bridgeReady{false};
std::mutex statusMutex;
char statusText[256] = "Mono 运行时尚未初始化";

void setStatus(const char* value) noexcept {
    std::lock_guard<std::mutex> lock(statusMutex);
    std::strncpy(statusText, value ? value : "", sizeof(statusText) - 1);
    statusText[sizeof(statusText) - 1] = '\0';
}

int monoFaultFilter(DWORD exceptionCode) noexcept {
    switch (exceptionCode) {
        case EXCEPTION_ACCESS_VIOLATION:
        case EXCEPTION_IN_PAGE_ERROR:
        case EXCEPTION_DATATYPE_MISALIGNMENT:
            return EXCEPTION_EXECUTE_HANDLER;
        default:
            return EXCEPTION_CONTINUE_SEARCH;
    }
}

char* stringToUtf8Safely(MonoString* value) noexcept {
    if (!value || !monoStringToUtf8)
        return nullptr;
    __try {
        return monoStringToUtf8(value);
    } __except(monoFaultFilter(GetExceptionCode())) {
        return nullptr;
    }
}

MonoString* objectToStringSafely(
        MonoObject* value,
        MonoObject** exception) noexcept {
    if (!value || !monoObjectToString)
        return nullptr;
    __try {
        return monoObjectToString(value, exception);
    } __except(monoFaultFilter(GetExceptionCode())) {
        if (exception)
            *exception = nullptr;
        return nullptr;
    }
}

template <typename Function>
void resolve(HMODULE module, const char* name, Function& function) noexcept {
    function = reinterpret_cast<Function>(GetProcAddress(module, name));
}

bool hasRequiredApi() noexcept {
    return monoGetRootDomain &&
        monoThreadAttach &&
        monoImageLoaded &&
        monoClassFromName &&
        monoClassGetMethodFromName &&
        monoClassGetFieldFromName &&
        monoRuntimeInvoke &&
        monoMethodGetName &&
        monoObjectToString &&
        monoFieldGetValue &&
        monoFieldGetValueObject &&
        monoObjectGetClass &&
        monoClassGetParent &&
        monoMethodGetClass &&
        monoObjectGetVirtualMethod &&
        monoStringNew &&
        monoStringToUtf8 &&
        monoFree &&
        monoFieldSetValue &&
        monoObjectUnbox &&
        monoArrayLength &&
        monoArrayAddrWithSize &&
        monoCompileMethod &&
        monoImageOpenFromDataFull &&
        monoAssemblyLoadFromFull &&
        monoAssemblyGetImage && monoClassGetMethods && monoMethodSignature && monoSignatureGetReturnType &&
        monoSignatureGetParamCount && monoSignatureGetParams && monoSignatureGetCallConv && monoMethodGetFlags &&
        monoMethodGetGenericContainer && monoTypeGetNameFull && monoClassGetType && monoClassGetImage && monoImageGetName &&
        monoFieldGetType && monoFieldGetFlags && monoFieldGetParent && monoClassGetNestedTypes && monoClassGetName &&
        monoClassIsValueType && monoClassIsEnum && monoClassEnumBaseType && monoClassValueSize && monoFieldGetOffset;
}

}

bool Bridge::init() {
    HMODULE module = GetModuleHandleA("mono-2.0-bdwgc.dll");
    if (!module) {
        bridgeReady.store(false, std::memory_order_release);
        setStatus("Error: Mono 运行时模块不可用");
        return false;
    }

    resolve(module, "mono_get_root_domain", monoGetRootDomain);
    resolve(module, "mono_thread_attach", monoThreadAttach);
    resolve(module, "mono_image_loaded", monoImageLoaded);
    resolve(module, "mono_class_from_name", monoClassFromName);
    resolve(
        module,
        "mono_class_get_method_from_name",
        monoClassGetMethodFromName);
    resolve(
        module,
        "mono_class_get_field_from_name",
        monoClassGetFieldFromName);
    resolve(module, "mono_runtime_invoke", monoRuntimeInvoke);
    resolve(module, "mono_method_get_name", monoMethodGetName);
    resolve(module, "mono_object_to_string", monoObjectToString);
    resolve(module, "mono_field_get_value", monoFieldGetValue);
    resolve(
        module,
        "mono_field_get_value_object",
        monoFieldGetValueObject);
    resolve(module, "mono_object_get_class", monoObjectGetClass);
    resolve(module, "mono_class_get_parent", monoClassGetParent);
    resolve(module, "mono_method_get_class", monoMethodGetClass);
    resolve(module, "mono_object_get_virtual_method", monoObjectGetVirtualMethod);
    resolve(module, "mono_string_new", monoStringNew);
    resolve(module, "mono_string_chars", monoStringChars);
    resolve(module, "mono_string_length", monoStringLength);
    resolve(module, "mono_string_to_utf8", monoStringToUtf8);
    resolve(module, "mono_free", monoFree);
    resolve(module, "mono_field_set_value", monoFieldSetValue);
    resolve(module, "mono_object_unbox", monoObjectUnbox);
    resolve(module, "mono_array_length", monoArrayLength);
    resolve(
        module,
        "mono_array_addr_with_size",
        monoArrayAddrWithSize);
    resolve(module, "mono_compile_method", monoCompileMethod);
    resolve(
        module,
        "mono_image_open_from_data_full",
        monoImageOpenFromDataFull);
    resolve(
        module,
        "mono_assembly_load_from_full",
        monoAssemblyLoadFromFull);
    resolve(module, "mono_assembly_get_image", monoAssemblyGetImage);
    resolve(module, "mono_class_get_methods", monoClassGetMethods);
    resolve(module, "mono_method_signature", monoMethodSignature);
    resolve(module, "mono_signature_get_return_type", monoSignatureGetReturnType);
    resolve(module, "mono_signature_get_param_count", monoSignatureGetParamCount);
    resolve(module, "mono_signature_get_params", monoSignatureGetParams);
    resolve(module, "mono_signature_get_call_conv", monoSignatureGetCallConv);
    resolve(module, "mono_method_get_flags", monoMethodGetFlags);
    resolve(module, "mono_method_get_generic_container", monoMethodGetGenericContainer);
    resolve(module, "mono_type_get_name_full", monoTypeGetNameFull);
    resolve(module, "mono_class_get_type", monoClassGetType);
    resolve(module, "mono_class_get_image", monoClassGetImage);
    resolve(module, "mono_image_get_name", monoImageGetName);
    resolve(module, "mono_field_get_type", monoFieldGetType);
    resolve(module, "mono_field_get_flags", monoFieldGetFlags);
    resolve(module, "mono_field_get_parent", monoFieldGetParent);
    resolve(module, "mono_class_get_nested_types", monoClassGetNestedTypes);
    resolve(module, "mono_class_get_name", monoClassGetName);
    resolve(module, "mono_class_is_valuetype", monoClassIsValueType);
    resolve(module, "mono_class_is_enum", monoClassIsEnum);
    resolve(module, "mono_class_enum_basetype", monoClassEnumBaseType);
    resolve(module, "mono_class_value_size", monoClassValueSize);
    resolve(module, "mono_field_get_offset", monoFieldGetOffset);

    const bool ready = hasRequiredApi();
    bridgeReady.store(ready, std::memory_order_release);
    setStatus(ready
        ? "Mono 运行时已连接"
        : "Error: Mono 运行时接口加载失败");
    return ready;
}

bool Bridge::isReady() noexcept {
    return bridgeReady.load(std::memory_order_acquire);
}

const char* Bridge::getStatus() {
    thread_local char snapshot[sizeof(statusText)]{};
    std::lock_guard<std::mutex> lock(statusMutex);
    std::strncpy(snapshot, statusText, sizeof(snapshot) - 1);
    snapshot[sizeof(snapshot) - 1] = '\0';
    return snapshot;
}

void Bridge::attachThread() {
    if (!monoGetRootDomain || !monoThreadAttach)
        return;
    MonoDomain* domain = monoGetRootDomain();
    if (domain)
        monoThreadAttach(domain);
}

Bridge::InvokeResult Bridge::invoke(
    MonoMethod* method,
    void* object,
    void** arguments) noexcept {
    InvokeResult result;
    if (!method || !monoRuntimeInvoke)
        return result;
    __try {
        result.value = monoRuntimeInvoke(
            method,
            object,
            arguments,
            &result.exception);
    } __except(monoFaultFilter(GetExceptionCode())) {
        result = {};
    }
    return result;
}

Bridge::AssemblyLoadResult Bridge::loadAssemblyFromData(
    const void* bytes,
    std::size_t size,
    const char* fileName) noexcept {
    AssemblyLoadResult result;
    if (!bytes || size == 0 || !fileName ||
        size > std::numeric_limits<std::uint32_t>::max() ||
        !monoImageOpenFromDataFull ||
        !monoAssemblyLoadFromFull ||
        !monoAssemblyGetImage) {
        result.status = -1;
        return result;
    }

    __try {
        MonoImage* image = monoImageOpenFromDataFull(
            reinterpret_cast<char*>(const_cast<void*>(bytes)),
            static_cast<std::uint32_t>(size),
            1,
            &result.status,
            0);
        if (!image || result.status != 0)
            return result;
        result.status = 0;
        MonoAssembly* assembly = monoAssemblyLoadFromFull(
            image,
            fileName,
            &result.status,
            0);
        if (assembly && result.status == 0)
            result.image = monoAssemblyGetImage(assembly);
    } __except(monoFaultFilter(GetExceptionCode())) {
        result.image = nullptr;
        result.status = -1;
    }
    return result;
}

std::string Bridge::readMonoString(MonoObject* stringObject) {
    if (!stringObject || !monoStringToUtf8 || !monoFree)
        return {};
    const std::unique_ptr<char, MonoFreeFunction> utf8(
        stringToUtf8Safely(reinterpret_cast<MonoString*>(stringObject)), monoFree);
    if (!utf8)
        return {};
    return std::string(utf8.get());
}

std::string Bridge::describeException(MonoObject* exception) {
    if (!exception || !monoObjectToString)
        return {};
    MonoObject* conversionException = nullptr;
    MonoString* text = objectToStringSafely(
        exception, &conversionException);
    return conversionException
        ? std::string{}
        : readMonoString(text);
}

}
