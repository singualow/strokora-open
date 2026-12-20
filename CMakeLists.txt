cmake_minimum_required(VERSION 3.20)

if(POLICY CMP0091)
    cmake_policy(SET CMP0091 NEW)
endif()

if(CMAKE_GENERATOR MATCHES "^Ninja")
    set(CMAKE_NINJA_CMCLDEPS_RC 0)
endif()

project(GuguPlugin LANGUAGES C CXX RC)

if(NOT MSVC)
    message(FATAL_ERROR "GuguPlugin requires the MSVC toolchain")
endif()

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Use an x64 MSVC developer environment.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded)
add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:/utf-8>)
add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
set(GUGU_GAME_MANAGED_DIR "$ENV{GUGU_GAME_MANAGED_DIR}" CACHE PATH "Draw & Guess Managed directory")
if(NOT GUGU_GAME_MANAGED_DIR)
    get_filename_component(steam "[HKEY_CURRENT_USER\\Software\\Valve\\Steam;SteamPath]" ABSOLUTE)
    set(roots "${steam}" "C:/Program Files (x86)/Steam")
    if(EXISTS "${steam}/steamapps/libraryfolders.vdf")
        file(STRINGS "${steam}/steamapps/libraryfolders.vdf" entries REGEX "\"path\"")
        foreach(entry IN LISTS entries)
            string(REGEX MATCH "\"path\"[ \t]+\"([^\"]+)\"" match "${entry}")
            file(TO_CMAKE_PATH "${CMAKE_MATCH_1}" root)
            list(APPEND roots "${root}")
        endforeach()
    endif()
    foreach(root IN LISTS roots)
        set(candidate "${root}/steamapps/common/Draw & Guess/beta/Draw&Guess_Data/Managed")
        if(EXISTS "${candidate}/Assembly-CSharp.dll")
            set(GUGU_GAME_MANAGED_DIR "${candidate}")
            break()
        endif()
    endforeach()
endif()
set(STROKORA_GAME_BRIDGE_OUTPUT_DIR "${CMAKE_BINARY_DIR}/game_bridge")
set(STROKORA_GAME_BRIDGE_DLL
    "${STROKORA_GAME_BRIDGE_OUTPUT_DIR}/Strokora.GameBridge.dll")
set(STROKORA_GAME_BRIDGE_MANAGED_DEPENDENCIES
    "${GUGU_GAME_MANAGED_DIR}/protobuf-net.dll"
    "${GUGU_GAME_MANAGED_DIR}/Newtonsoft.Json.dll"
    "${GUGU_GAME_MANAGED_DIR}/Assembly-CSharp.dll"
    "${GUGU_GAME_MANAGED_DIR}/AcureExtensions.dll"
    "${GUGU_GAME_MANAGED_DIR}/DGHazelCommon.dll"
    "${GUGU_GAME_MANAGED_DIR}/ShapesRuntime.dll"
    "${GUGU_GAME_MANAGED_DIR}/Unity.RenderPipelines.Core.Runtime.dll"
    "${GUGU_GAME_MANAGED_DIR}/Unity.RenderPipelines.Universal.Runtime.dll"
    "${GUGU_GAME_MANAGED_DIR}/Unity.TextMeshPro.dll"
    "${GUGU_GAME_MANAGED_DIR}/Unity.InputSystem.dll"
    "${GUGU_GAME_MANAGED_DIR}/UnityEngine.CoreModule.dll"
    "${GUGU_GAME_MANAGED_DIR}/UnityEngine.AnimationModule.dll"
    "${GUGU_GAME_MANAGED_DIR}/UnityEngine.ImageConversionModule.dll"
    "${GUGU_GAME_MANAGED_DIR}/AdvancedColorPicker.dll"
    "${GUGU_GAME_MANAGED_DIR}/UnityUIExtensions.dll"
    "${GUGU_GAME_MANAGED_DIR}/UnityEngine.TextCoreFontEngineModule.dll"
    "${GUGU_GAME_MANAGED_DIR}/UnityEngine.Physics2DModule.dll"
    "${GUGU_GAME_MANAGED_DIR}/UnityEngine.UI.dll"
    "${GUGU_GAME_MANAGED_DIR}/UnityEngine.UIModule.dll")
foreach(assembly IN LISTS STROKORA_GAME_BRIDGE_MANAGED_DEPENDENCIES)
    if(NOT EXISTS "${assembly}")
        message(FATAL_ERROR "Missing ${assembly}. Set GUGU_GAME_MANAGED_DIR to the game Managed directory.")
    endif()
endforeach()
set(STROKORA_GAME_BRIDGE_SOURCE_DIR
    "${CMAKE_SOURCE_DIR}/source/runtime/game/managed")
file(GLOB_RECURSE
    STROKORA_GAME_BRIDGE_SOURCES
    CONFIGURE_DEPENDS
    LIST_DIRECTORIES false
    "${STROKORA_GAME_BRIDGE_SOURCE_DIR}/*.cs"
    "${CMAKE_SOURCE_DIR}/source/modules/*/managed/*.cs")
file(GLOB_RECURSE
    STROKORA_GAME_BRIDGE_RELIANCE_SOURCES
    CONFIGURE_DEPENDS
    LIST_DIRECTORIES false
    "${CMAKE_SOURCE_DIR}/reliance/clipper2/*.cs"
    "${CMAKE_SOURCE_DIR}/reliance/cutear/*.cs")
list(APPEND
    STROKORA_GAME_BRIDGE_SOURCES
    ${STROKORA_GAME_BRIDGE_RELIANCE_SOURCES})
list(FILTER
    STROKORA_GAME_BRIDGE_SOURCES
    EXCLUDE REGEX "/(bin|obj|build|build-[^/]+)(/|$)")
list(SORT STROKORA_GAME_BRIDGE_SOURCES)
set(STROKORA_GAME_BRIDGE_SOURCE_MANIFEST
    "${CMAKE_BINARY_DIR}/game_bridge_sources.txt")
string(JOIN "\n"
    STROKORA_GAME_BRIDGE_SOURCE_MANIFEST_CONTENT
    ${STROKORA_GAME_BRIDGE_SOURCES})
file(GENERATE
    OUTPUT "${STROKORA_GAME_BRIDGE_SOURCE_MANIFEST}"
    CONTENT "${STROKORA_GAME_BRIDGE_SOURCE_MANIFEST_CONTENT}\n")
set(STROKORA_LAUNCHER_ICON
    "${CMAKE_SOURCE_DIR}/source/resources/launcher.ico")
set(STROKORA_ICON_RC "${CMAKE_BINARY_DIR}/icon.rc")
file(TO_CMAKE_PATH "${STROKORA_LAUNCHER_ICON}" STROKORA_ICON_RESOURCE_PATH)
file(GENERATE
    OUTPUT "${STROKORA_ICON_RC}"
    CONTENT "#pragma code_page(65001)\n#include \"resources/resources.h\"\n\nSTROKORA_RESOURCE_LAUNCHER_ICON ICON \"${STROKORA_ICON_RESOURCE_PATH}\"\n")
set_source_files_properties("${STROKORA_ICON_RC}" PROPERTIES
    OBJECT_DEPENDS "${STROKORA_LAUNCHER_ICON};${CMAKE_SOURCE_DIR}/source/resources/resources.h")
add_custom_command(
    OUTPUT "${STROKORA_GAME_BRIDGE_DLL}"
    COMMAND ${CMAKE_COMMAND} -E make_directory
        "${STROKORA_GAME_BRIDGE_OUTPUT_DIR}"
    COMMAND ${CMAKE_COMMAND} -E env
        "DOTNET_CLI_UI_LANGUAGE=en-US"
        "VSLANG=1033"
        dotnet build
        "${CMAKE_SOURCE_DIR}/source/runtime/game/managed/bridge.csproj"
        --configuration Release
        --output "${STROKORA_GAME_BRIDGE_OUTPUT_DIR}"
        "-p:StrokoraGameManagedDir=${GUGU_GAME_MANAGED_DIR}"
        "-p:BaseIntermediateOutputPath=${STROKORA_GAME_BRIDGE_OUTPUT_DIR}/obj/"
        "-p:MSBuildProjectExtensionsPath=${STROKORA_GAME_BRIDGE_OUTPUT_DIR}/obj/"
    DEPENDS
        "${CMAKE_SOURCE_DIR}/source/runtime/game/managed/bridge.csproj"
        "${STROKORA_LAUNCHER_ICON}"
        "${STROKORA_GAME_BRIDGE_SOURCE_MANIFEST}"
        ${STROKORA_GAME_BRIDGE_SOURCES}
        ${STROKORA_GAME_BRIDGE_MANAGED_DEPENDENCIES}
    VERBATIM
    COMMENT "Building embedded Strokora.GameBridge"
)
add_custom_target(
    GuguGameBridge
    DEPENDS "${STROKORA_GAME_BRIDGE_DLL}")

file(
    TO_CMAKE_PATH
    "${STROKORA_GAME_BRIDGE_DLL}"
    STROKORA_GAME_BRIDGE_DLL_RESOURCE_PATH)
file(GENERATE
    OUTPUT "${CMAKE_BINARY_DIR}/game_bridge.rc"
    CONTENT "#pragma code_page(65001)\n#include \"resources/resources.h\"\n\nSTROKORA_RESOURCE_GAME_BRIDGE_ASSEMBLY RCDATA \"${STROKORA_GAME_BRIDGE_DLL_RESOURCE_PATH}\"\n")
set(IMGUI_DIR ${CMAKE_SOURCE_DIR}/reliance/imgui)

set(IMGUI_SOURCES
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_dx11.cpp
    ${IMGUI_DIR}/backends/imgui_impl_win32.cpp
)

set(DETOURS_DIR ${CMAKE_SOURCE_DIR}/reliance/detours)
add_library(GuguDetours STATIC EXCLUDE_FROM_ALL
    ${DETOURS_DIR}/src/detours.cpp
    ${DETOURS_DIR}/src/disasm.cpp
    ${DETOURS_DIR}/src/modules.cpp
)
target_include_directories(GuguDetours PUBLIC
    ${DETOURS_DIR}/src
)
target_compile_definitions(GuguDetours PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    DETOUR_DEBUG=0
)

file(GLOB_RECURSE PROJECT_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/source/*.cpp")

include(source/runtime/modules.cmake)

include(source/runtime/boundaries.cmake)

set(STROKORA_GAME_SOURCES
    "${CMAKE_SOURCE_DIR}/source/runtime/game/shortcuts.cpp"
    "${CMAKE_SOURCE_DIR}/source/runtime/game/backends.cpp"
    "${CMAKE_SOURCE_DIR}/source/runtime/game/persistence.cpp"
    "${CMAKE_SOURCE_DIR}/source/runtime/game/bindings/mono.cpp"
    "${CMAKE_SOURCE_DIR}/source/runtime/game/undo.cpp"
    "${CMAKE_SOURCE_DIR}/source/runtime/failure.cpp"
    "${CMAKE_SOURCE_DIR}/source/runtime/runtime.cpp"
    "${CMAKE_SOURCE_DIR}/source/runtime/manager.cpp"
    "${CMAKE_SOURCE_DIR}/source/runtime/services.cpp"
    "${CMAKE_SOURCE_DIR}/source/runtime/dispatch.cpp"
    "${CMAKE_SOURCE_DIR}/source/runtime/input.cpp"
    "${CMAKE_SOURCE_DIR}/source/runtime/ui.cpp"
    "${CMAKE_SOURCE_DIR}/source/runtime/shortcuts.cpp"
    "${CMAKE_SOURCE_DIR}/source/runtime/persistence.cpp")
list(REMOVE_ITEM PROJECT_SOURCES
    ${STROKORA_MODULE_SOURCES}
    ${STROKORA_GAME_SOURCES})

add_library(GuguGame STATIC EXCLUDE_FROM_ALL
    ${STROKORA_GAME_SOURCES})
target_include_directories(GuguGame PUBLIC
    "${CMAKE_SOURCE_DIR}/source"
    "${CMAKE_BINARY_DIR}/generated")
target_include_directories(GuguGame PRIVATE
    "${IMGUI_DIR}")
target_compile_definitions(GuguGame PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    UNICODE
    _UNICODE)
foreach(STROKORA_MODULE_TARGET IN LISTS STROKORA_MODULE_TARGETS)
    target_compile_definitions(${STROKORA_MODULE_TARGET} PRIVATE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        UNICODE
        _UNICODE)
endforeach()

list(FILTER PROJECT_SOURCES EXCLUDE REGEX "/launcher/")
set_source_files_properties("source/resources/brushes.rc" PROPERTIES OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/source/resources/brushes.png;${CMAKE_SOURCE_DIR}/source/resources/resources.h")
add_library(GuguPluginDll MODULE source/resources/brushes.rc ${PROJECT_SOURCES} ${STROKORA_MODULE_CATALOG_CPP} ${IMGUI_SOURCES} "${CMAKE_BINARY_DIR}/game_bridge.rc" ${STROKORA_ICON_RC})
add_dependencies(GuguPluginDll GuguGameBridge)
set_source_files_properties("${CMAKE_BINARY_DIR}/game_bridge.rc" PROPERTIES OBJECT_DEPENDS "${STROKORA_GAME_BRIDGE_DLL}")
set_target_properties(GuguPluginDll PROPERTIES OUTPUT_NAME "Strokora")
target_include_directories(GuguPluginDll PRIVATE source ${CMAKE_BINARY_DIR}/generated ${IMGUI_DIR} ${IMGUI_DIR}/backends)
target_link_libraries(GuguPluginDll PRIVATE GuguGame ${STROKORA_MODULE_TARGETS} GuguDetours d3d11 d3dcompiler windowscodecs user32 gdi32 shell32 ole32 uuid bcrypt)
set(STROKORA_LAUNCHER_PAYLOAD_RC
    "${CMAKE_BINARY_DIR}/launcher_payload.rc")
add_custom_command(
    OUTPUT "${STROKORA_LAUNCHER_PAYLOAD_RC}"
    COMMAND ${CMAKE_COMMAND}
        "-DINPUT_DLL=$<TARGET_FILE:GuguPluginDll>"
        "-DOUTPUT_RC=${STROKORA_LAUNCHER_PAYLOAD_RC}"
        "-DICON_FILE=${STROKORA_LAUNCHER_ICON}"
        -P "${CMAKE_SOURCE_DIR}/source/launcher/payload.cmake"
    DEPENDS
        GuguPluginDll
        "${CMAKE_SOURCE_DIR}/source/launcher/payload.cmake"
        "${CMAKE_SOURCE_DIR}/source/resources/resources.h"
        "${STROKORA_LAUNCHER_ICON}"
    VERBATIM
    COMMENT "Embedding plugin DLL into launcher"
)
add_executable(GuguLauncher WIN32 source/launcher/main.cpp source/launcher/home.cpp source/launcher/process.cpp source/host/hash.cpp ${STROKORA_LAUNCHER_PAYLOAD_RC})
set_target_properties(GuguLauncher PROPERTIES OUTPUT_NAME "Strokora-Launcher")
target_include_directories(GuguLauncher PRIVATE source)
target_link_libraries(GuguLauncher PRIVATE shell32 ole32 user32 bcrypt)
