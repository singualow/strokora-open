set(STROKORA_MODULE_DIR "${CMAKE_SOURCE_DIR}/source/modules")
file(GLOB STROKORA_MODULE_CHILDREN CONFIGURE_DEPENDS
    LIST_DIRECTORIES true
    "${STROKORA_MODULE_DIR}/*")

set(STROKORA_MODULE_IDS)
set(STROKORA_MODULE_CONSTANT_NAMES)
foreach(STROKORA_MODULE_CHILD IN LISTS STROKORA_MODULE_CHILDREN)
    if(NOT IS_DIRECTORY "${STROKORA_MODULE_CHILD}")
        message(FATAL_ERROR
            "source/modules may contain only module directories: "
            "${STROKORA_MODULE_CHILD}")
    endif()
    get_filename_component(STROKORA_MODULE_ID
        "${STROKORA_MODULE_CHILD}" NAME)
    if(NOT STROKORA_MODULE_ID MATCHES
        "^[a-z]+_[a-z]+$")
        message(FATAL_ERROR "Invalid module id: ${STROKORA_MODULE_ID}")
    endif()
    set(STROKORA_MODULE_ENTRY
        "${STROKORA_MODULE_CHILD}/module.cpp")
    if(NOT EXISTS "${STROKORA_MODULE_ENTRY}")
        message(FATAL_ERROR
            "Module '${STROKORA_MODULE_ID}' has no module.cpp")
    endif()

    string(REPLACE "_" ";" STROKORA_MODULE_WORDS
        "${STROKORA_MODULE_ID}")
    set(STROKORA_MODULE_CONSTANT_NAME "Con")
    foreach(STROKORA_MODULE_WORD IN LISTS STROKORA_MODULE_WORDS)
        string(SUBSTRING "${STROKORA_MODULE_WORD}" 0 1
            STROKORA_MODULE_FIRST)
        string(TOUPPER "${STROKORA_MODULE_FIRST}"
            STROKORA_MODULE_FIRST)
        string(SUBSTRING "${STROKORA_MODULE_WORD}" 1 -1
            STROKORA_MODULE_TAIL)
        string(APPEND STROKORA_MODULE_CONSTANT_NAME
            "${STROKORA_MODULE_FIRST}${STROKORA_MODULE_TAIL}")
    endforeach()

    list(APPEND STROKORA_MODULE_IDS "${STROKORA_MODULE_ID}")
    list(APPEND STROKORA_MODULE_CONSTANT_NAMES "${STROKORA_MODULE_CONSTANT_NAME}")
    set_property(SOURCE "${STROKORA_MODULE_ENTRY}" APPEND PROPERTY
        COMPILE_DEFINITIONS
        STROKORA_MODULE_BUILD=1
        "STROKORA_MODULE_FACTORY_SYMBOL=strokora_module_${STROKORA_MODULE_ID}"
        "STROKORA_MODULE_ID_CONSTANT=${STROKORA_MODULE_CONSTANT_NAME}")
endforeach()

list(LENGTH STROKORA_MODULE_IDS STROKORA_MODULE_COUNT)
if(STROKORA_MODULE_COUNT EQUAL 0)
    message(FATAL_ERROR "No built-in modules were found")
endif()

file(GLOB_RECURSE STROKORA_MODULE_SOURCES CONFIGURE_DEPENDS
    LIST_DIRECTORIES false
    "${STROKORA_MODULE_DIR}/*.cpp")
list(SORT STROKORA_MODULE_SOURCES)

set(STROKORA_MODULE_GENERATED_DIR
    "${CMAKE_BINARY_DIR}/generated/runtime")
file(MAKE_DIRECTORY "${STROKORA_MODULE_GENERATED_DIR}")

set(STROKORA_MODULE_CONSTANTS "")
set(STROKORA_MODULE_ID_INITIALIZERS "")
set(STROKORA_MODULE_INDEX 0)
foreach(STROKORA_MODULE_ID STROKORA_MODULE_CONSTANT_NAME IN ZIP_LISTS
        STROKORA_MODULE_IDS STROKORA_MODULE_CONSTANT_NAMES)
    string(APPEND STROKORA_MODULE_CONSTANTS
        "inline constexpr ModuleId ${STROKORA_MODULE_CONSTANT_NAME}{${STROKORA_MODULE_INDEX}, \"${STROKORA_MODULE_ID}\"};\n")
    string(APPEND STROKORA_MODULE_ID_INITIALIZERS
        "    ModuleIds::${STROKORA_MODULE_CONSTANT_NAME},\n")
    math(EXPR STROKORA_MODULE_INDEX "${STROKORA_MODULE_INDEX} + 1")
endforeach()

set(STROKORA_MODULE_ID_HEADER
    "#pragma once\n\n#include <array>\n#include <cstddef>\n#include <optional>\n#include <string_view>\n\nnamespace Strokora::Core {\n\nclass ModuleId final {\npublic:\n    constexpr ModuleId() noexcept = default;\n    constexpr ModuleId(std::size_t index, std::string_view name) noexcept\n        : _index(index), _name(name) {}\n    constexpr operator std::size_t() const noexcept { return _index; }\n    constexpr std::string_view name() const noexcept { return _name; }\n    friend constexpr bool operator==(ModuleId left, ModuleId right) noexcept { return left._name == right._name; }\n    friend constexpr bool operator!=(ModuleId left, ModuleId right) noexcept { return !(left == right); }\nprivate:\n    std::size_t _index = static_cast<std::size_t>(-1);\n    std::string_view _name{};\n};\n\nnamespace ModuleIds {\n${STROKORA_MODULE_CONSTANTS}}\n\ninline constexpr std::size_t ConModuleCount = ${STROKORA_MODULE_COUNT};\ninline constexpr std::array<ModuleId, ConModuleCount> ConModuleIds{{\n${STROKORA_MODULE_ID_INITIALIZERS}}};\n\nconstexpr std::string_view moduleIdName(ModuleId id) noexcept { return id.name(); }\n\nconstexpr std::optional<ModuleId> moduleIdFromName(std::string_view name) noexcept {\n    for (ModuleId id : ConModuleIds) {\n        if (id.name() == name)\n            return id;\n    }\n    return std::nullopt;\n}\n\n}\n")
file(GENERATE
    OUTPUT "${STROKORA_MODULE_GENERATED_DIR}/module_id.generated.h"
    CONTENT "${STROKORA_MODULE_ID_HEADER}")

set(STROKORA_MODULE_CATALOG_SOURCE
    "#include \"runtime/catalog.h\"\n\nnamespace Strokora::Game {\n")
set(STROKORA_MODULE_CATALOG_ENTRIES "")
foreach(STROKORA_MODULE_ID STROKORA_MODULE_CONSTANT_NAME IN ZIP_LISTS
        STROKORA_MODULE_IDS STROKORA_MODULE_CONSTANT_NAMES)
    string(APPEND STROKORA_MODULE_CATALOG_SOURCE
        "Core::ModuleDescriptor strokora_module_${STROKORA_MODULE_ID}_manifest() noexcept;\nstd::unique_ptr<Core::IModule> strokora_module_${STROKORA_MODULE_ID}_create(const Core::ModuleServices&);\n")
    string(APPEND STROKORA_MODULE_CATALOG_ENTRIES
        "        {Core::ModuleIds::${STROKORA_MODULE_CONSTANT_NAME}, &strokora_module_${STROKORA_MODULE_ID}_manifest, &strokora_module_${STROKORA_MODULE_ID}_create},\n")
endforeach()
string(APPEND STROKORA_MODULE_CATALOG_SOURCE
    "\n}\n\nnamespace Strokora::Game::Internal {\n\nconst std::array<ModuleFactoryEntry, Core::ConModuleCount>& builtinModuleFactories() noexcept {\n    static const std::array<ModuleFactoryEntry, Core::ConModuleCount> entries{{\n${STROKORA_MODULE_CATALOG_ENTRIES}    }};\n    return entries;\n}\n\n}\n")
set(STROKORA_MODULE_CATALOG_CPP
    "${STROKORA_MODULE_GENERATED_DIR}/module_catalog.generated.cpp")
file(GENERATE
    OUTPUT "${STROKORA_MODULE_CATALOG_CPP}"
    CONTENT "${STROKORA_MODULE_CATALOG_SOURCE}")

add_library(GuguModules STATIC EXCLUDE_FROM_ALL
    ${STROKORA_MODULE_SOURCES})
target_include_directories(GuguModules PUBLIC
    "${CMAKE_SOURCE_DIR}/source"
    "${CMAKE_BINARY_DIR}/generated")
target_include_directories(GuguModules PRIVATE
    "${IMGUI_DIR}")
set(STROKORA_MODULE_TARGETS GuguModules)
