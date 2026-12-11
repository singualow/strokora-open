#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

typedef void MonoDomain;
typedef void MonoImage;
typedef void MonoAssembly;
typedef void MonoClass;
typedef void MonoMethod;
typedef void MonoClassField;
typedef void MonoObject;
typedef void MonoThread;
typedef void MonoString;
typedef void MonoArray;
typedef void MonoType;
typedef void MonoMethodSignature;
typedef void MonoGenericContainer;

namespace Strokora::Mono {

typedef MonoDomain*    (*MonoGetRootDomainFunction)();
typedef MonoThread*    (*MonoThreadAttachFunction)(MonoDomain* domain);
typedef MonoImage*     (*MonoImageLoadedFunction)(const char* name);
typedef MonoClass*     (*MonoClassFromNameFunction)(MonoImage* image, const char* namespaceName, const char* name);
typedef MonoMethod*    (*MonoClassGetMethodFromNameFunction)(MonoClass* monoClass, const char* name, int parameterCount);
typedef MonoClassField*(*MonoClassGetFieldFromNameFunction)(MonoClass* monoClass, const char* name);
typedef MonoObject*    (*MonoRuntimeInvokeFunction)(MonoMethod* method, void* object, void** parameters, MonoObject** exception);
typedef const char*    (*MonoMethodGetNameFunction)(MonoMethod* method);
typedef MonoString*    (*MonoObjectToStringFunction)(MonoObject* object, MonoObject** exception);
typedef void           (*MonoFieldGetValueFunction)(MonoObject* object, MonoClassField* field, void* value);
typedef MonoObject*    (*MonoFieldGetValueObjectFunction)(MonoDomain* domain, MonoClassField* field, MonoObject* object);
typedef MonoClass*     (*MonoObjectGetClassFunction)(MonoObject* object);
typedef MonoClass*     (*MonoClassGetParentFunction)(MonoClass* monoClass);
typedef MonoClass*     (*MonoMethodGetClassFunction)(MonoMethod* method);
typedef MonoMethod*    (*MonoObjectGetVirtualMethodFunction)(MonoObject* object, MonoMethod* method);
typedef MonoString*    (*MonoStringNewFunction)(MonoDomain* domain, const char* text);
typedef const wchar_t* (*MonoStringCharsFunction)(MonoString* string);
typedef int            (*MonoStringLengthFunction)(MonoString* string);
typedef char*          (*MonoStringToUtf8Function)(MonoString* string);
typedef void           (*MonoFreeFunction)(void* pointer);
typedef void           (*MonoFieldSetValueFunction)(MonoObject* object, MonoClassField* field, void* value);
typedef void*          (*MonoObjectUnboxFunction)(MonoObject* object);
typedef int            (*MonoArrayLengthFunction)(MonoArray* array);
typedef char*          (*MonoArrayAddrWithSizeFunction)(MonoArray* array, int size, int index);
typedef void*          (*MonoCompileMethodFunction)(MonoMethod* method);
typedef MonoImage*     (*MonoImageOpenFromDataFullFunction)(
    char* data, std::uint32_t dataLength, int needCopy,
    int* status, int refonly);
typedef MonoAssembly*  (*MonoAssemblyLoadFromFullFunction)(
    MonoImage* image, const char* fname, int* status, int refonly);
typedef MonoImage*     (*MonoAssemblyGetImageFunction)(MonoAssembly* assembly);
typedef MonoMethod*    (*MonoClassGetMethodsFunction)(MonoClass* klass, void** iterator);
typedef MonoMethodSignature* (*MonoMethodSignatureFunction)(MonoMethod* method);
typedef MonoType*      (*MonoSignatureGetReturnTypeFunction)(MonoMethodSignature* signature);
typedef std::uint32_t  (*MonoSignatureGetParamCountFunction)(MonoMethodSignature* signature);
typedef MonoType*      (*MonoSignatureGetParamsFunction)(MonoMethodSignature* signature, void** iterator);
typedef std::uint32_t  (*MonoSignatureGetCallConvFunction)(MonoMethodSignature* signature);
typedef std::uint32_t  (*MonoMethodGetFlagsFunction)(MonoMethod* method, std::uint32_t* implementationFlags);
typedef MonoGenericContainer* (*MonoMethodGetGenericContainerFunction)(MonoMethod* method);
typedef char*          (*MonoTypeGetNameFullFunction)(MonoType* type, int format);
typedef MonoType*      (*MonoClassGetTypeFunction)(MonoClass* klass);
typedef MonoImage*     (*MonoClassGetImageFunction)(MonoClass* klass);
typedef const char*    (*MonoImageGetNameFunction)(MonoImage* image);
typedef MonoType*      (*MonoFieldGetTypeFunction)(MonoClassField* field);
typedef std::uint32_t  (*MonoFieldGetFlagsFunction)(MonoClassField* field);
typedef MonoClass*     (*MonoFieldGetParentFunction)(MonoClassField* field);
typedef MonoClass*     (*MonoClassGetNestedTypesFunction)(MonoClass* klass, void** iterator);
typedef const char*    (*MonoClassGetNameFunction)(MonoClass* klass);
typedef int            (*MonoClassIsValueTypeFunction)(MonoClass* klass);
typedef int            (*MonoClassIsEnumFunction)(MonoClass* klass);
typedef MonoType*      (*MonoClassEnumBaseTypeFunction)(MonoClass* klass);
typedef int            (*MonoClassValueSizeFunction)(MonoClass* klass, std::uint32_t* alignment);
typedef std::uint32_t  (*MonoFieldGetOffsetFunction)(MonoClassField* field);

extern MonoGetRootDomainFunction              monoGetRootDomain;
extern MonoThreadAttachFunction                monoThreadAttach;
extern MonoImageLoadedFunction                 monoImageLoaded;
extern MonoClassFromNameFunction               monoClassFromName;
extern MonoClassGetMethodFromNameFunction      monoClassGetMethodFromName;
extern MonoClassGetFieldFromNameFunction       monoClassGetFieldFromName;
extern MonoRuntimeInvokeFunction               monoRuntimeInvoke;
extern MonoMethodGetNameFunction               monoMethodGetName;
extern MonoObjectToStringFunction              monoObjectToString;
extern MonoFieldGetValueFunction               monoFieldGetValue;
extern MonoFieldGetValueObjectFunction         monoFieldGetValueObject;
extern MonoObjectGetClassFunction              monoObjectGetClass;
extern MonoClassGetParentFunction              monoClassGetParent;
extern MonoMethodGetClassFunction              monoMethodGetClass;
extern MonoObjectGetVirtualMethodFunction      monoObjectGetVirtualMethod;
extern MonoStringNewFunction                   monoStringNew;
extern MonoStringCharsFunction                 monoStringChars;
extern MonoStringLengthFunction                monoStringLength;
extern MonoStringToUtf8Function                monoStringToUtf8;
extern MonoFreeFunction                        monoFree;
extern MonoFieldSetValueFunction               monoFieldSetValue;
extern MonoObjectUnboxFunction                 monoObjectUnbox;
extern MonoArrayLengthFunction                 monoArrayLength;
extern MonoArrayAddrWithSizeFunction           monoArrayAddrWithSize;
extern MonoCompileMethodFunction               monoCompileMethod;
extern MonoImageOpenFromDataFullFunction       monoImageOpenFromDataFull;
extern MonoAssemblyLoadFromFullFunction        monoAssemblyLoadFromFull;
extern MonoAssemblyGetImageFunction            monoAssemblyGetImage;
extern MonoClassGetMethodsFunction             monoClassGetMethods;
extern MonoMethodSignatureFunction             monoMethodSignature;
extern MonoSignatureGetReturnTypeFunction      monoSignatureGetReturnType;
extern MonoSignatureGetParamCountFunction      monoSignatureGetParamCount;
extern MonoSignatureGetParamsFunction          monoSignatureGetParams;
extern MonoSignatureGetCallConvFunction        monoSignatureGetCallConv;
extern MonoMethodGetFlagsFunction              monoMethodGetFlags;
extern MonoMethodGetGenericContainerFunction   monoMethodGetGenericContainer;
extern MonoTypeGetNameFullFunction                 monoTypeGetNameFull;
extern MonoClassGetTypeFunction                monoClassGetType;
extern MonoClassGetImageFunction               monoClassGetImage;
extern MonoImageGetNameFunction                monoImageGetName;
extern MonoFieldGetTypeFunction                monoFieldGetType;
extern MonoFieldGetFlagsFunction               monoFieldGetFlags;
extern MonoFieldGetParentFunction              monoFieldGetParent;
extern MonoClassGetNestedTypesFunction         monoClassGetNestedTypes;
extern MonoClassGetNameFunction                monoClassGetName;
extern MonoClassIsValueTypeFunction            monoClassIsValueType;
extern MonoClassIsEnumFunction                 monoClassIsEnum;
extern MonoClassEnumBaseTypeFunction           monoClassEnumBaseType;
extern MonoClassValueSizeFunction              monoClassValueSize;
extern MonoFieldGetOffsetFunction              monoFieldGetOffset;

namespace Bridge {

bool init();
bool isReady() noexcept;
const char* getStatus();
void attachThread();

struct InvokeResult {
    MonoObject* value = nullptr;
    MonoObject* exception = nullptr;
};

InvokeResult invoke(
    MonoMethod* method,
    void* object,
    void** arguments = nullptr) noexcept;

struct AssemblyLoadResult {
    MonoImage* image = nullptr;
    int status = 0;
};

AssemblyLoadResult loadAssemblyFromData(
    const void* bytes,
    std::size_t size,
    const char* fileName) noexcept;
std::string readMonoString(MonoObject* stringObject);
std::string describeException(MonoObject* exception);

}
}
