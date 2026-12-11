file(GLOB_RECURSE STROKORA_ARCHITECTURE_BOUNDARY_SOURCES CONFIGURE_DEPENDS
    LIST_DIRECTORIES false
    "${CMAKE_SOURCE_DIR}/source/*.cpp"
    "${CMAKE_SOURCE_DIR}/source/*.h"
    "${CMAKE_SOURCE_DIR}/source/*.hpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    ${STROKORA_ARCHITECTURE_BOUNDARY_SOURCES})
set(STROKORA_INTERNAL_HEADER_ALLOWED_SOURCES
    source/runtime/runtime.cpp)
set(STROKORA_GAME_ADAPTER_ALLOWED_SOURCES
    source/runtime/internal.h
    source/runtime/game/adapter.cpp
    source/runtime/game/backends.cpp
    source/runtime/game/persistence.cpp
    source/runtime/game/undo.cpp)
set(STROKORA_LAYER_SERVICE_ROUTER_ALLOWED_SOURCES
    source/runtime/game/backends.cpp
    source/runtime/manager.cpp)
set(STROKORA_MONO_API_ALLOWED_SOURCES
    source/runtime/game/bindings/mono.cpp
    source/host/entry.cpp
    source/runtime/game/adapter.cpp
    source/runtime/game/backends.cpp
    source/runtime/mono/bridge.cpp
    source/runtime/mono/api.h)
foreach(STROKORA_BOUNDARY_SOURCE IN LISTS
        STROKORA_ARCHITECTURE_BOUNDARY_SOURCES)
    file(RELATIVE_PATH STROKORA_BOUNDARY_RELATIVE
        "${CMAKE_SOURCE_DIR}"
        "${STROKORA_BOUNDARY_SOURCE}")
    file(TO_CMAKE_PATH
        "${STROKORA_BOUNDARY_RELATIVE}"
        STROKORA_BOUNDARY_RELATIVE)
    file(READ "${STROKORA_BOUNDARY_SOURCE}" STROKORA_BOUNDARY_TEXT)
    string(REGEX REPLACE
        "/\\*([^*]|\\*+[^*/])*\\*+/"
        ""
        STROKORA_BOUNDARY_CODE
        "${STROKORA_BOUNDARY_TEXT}")
    string(REGEX REPLACE
        "//[^\r\n]*"
        ""
        STROKORA_BOUNDARY_CODE
        "${STROKORA_BOUNDARY_CODE}")
    string(TOLOWER
        "${STROKORA_BOUNDARY_CODE}"
        STROKORA_BOUNDARY_TEXT_LOWER)

    if(STROKORA_BOUNDARY_TEXT_LOWER MATCHES "#[ \t]*include[ \t]*[<\"]game/")
        message(FATAL_ERROR "Obsolete internal game include: ${STROKORA_BOUNDARY_RELATIVE}")
    endif()

    if(STROKORA_BOUNDARY_RELATIVE MATCHES "^source/modules/" OR
       STROKORA_BOUNDARY_RELATIVE MATCHES "^source/interface/" OR
       STROKORA_BOUNDARY_RELATIVE STREQUAL "source/host/hooks.cpp")
        string(REGEX MATCHALL "#[ \t]*include[ \t]*[<\"]runtime/[^>\"]+[>\"]"
            STROKORA_CONSUMER_INCLUDES "${STROKORA_BOUNDARY_CODE}")
        foreach(STROKORA_CONSUMER_INCLUDE IN LISTS STROKORA_CONSUMER_INCLUDES)
            if(NOT STROKORA_CONSUMER_INCLUDE MATCHES
               "[<\"]runtime/(contract/|game/contract/|module\\.h[>\"]|(defaults|config)\\.h[>\"]|game/(module|configurable)\\.h[>\"])")
                message(FATAL_ERROR
                    "Consumers must not import runtime implementations: ${STROKORA_BOUNDARY_RELATIVE}: ${STROKORA_CONSUMER_INCLUDE}")
            endif()
        endforeach()
    endif()

    if((STROKORA_BOUNDARY_RELATIVE MATCHES "^source/interface/" OR
        STROKORA_BOUNDARY_RELATIVE STREQUAL "source/host/hooks.cpp") AND
       (STROKORA_BOUNDARY_TEXT_LOWER MATCHES "#[ \t]*include[ \t]*[<\"]runtime/runtime\\.h" OR
        STROKORA_BOUNDARY_TEXT_LOWER MATCHES "moduleruntime[ \t\r\n]*::"))
        message(FATAL_ERROR
            "Consumers must use injected runtime views; composition belongs in host: ${STROKORA_BOUNDARY_RELATIVE}")
    endif()

    if(STROKORA_BOUNDARY_RELATIVE MATCHES "^source/runtime/(contract|game/contract)/")
        string(REGEX MATCHALL "#[ \t]*include[ \t]*[<\"]runtime/[^>\"]+[>\"]"
            STROKORA_CONTRACT_INCLUDES "${STROKORA_BOUNDARY_CODE}")
        foreach(STROKORA_CONTRACT_INCLUDE IN LISTS STROKORA_CONTRACT_INCLUDES)
            if(NOT STROKORA_CONTRACT_INCLUDE MATCHES
               "[<\"]runtime/(contract/|game/contract/|module_id\\.generated\\.h[>\"]|(defaults|config)\\.h[>\"])")
                message(FATAL_ERROR "Contracts must not import runtime implementations: ${STROKORA_BOUNDARY_RELATIVE}")
            endif()
        endforeach()
    endif()

    if(STROKORA_BOUNDARY_RELATIVE MATCHES "^source/runtime/(contract|game/contract)/" AND
       STROKORA_BOUNDARY_TEXT_LOWER MATCHES
       "#[ \t]*include[ \t]*[<\"](runtime/(runtime|internal)\\.h|runtime/mono/|interface/|modules/|host/|windows\\.h|d3d|dxgi)")
        message(FATAL_ERROR
            "Value contracts may not import game, feature, UI or platform implementation: ${STROKORA_BOUNDARY_RELATIVE}")
    endif()

    if(STROKORA_BOUNDARY_RELATIVE MATCHES "^source/modules/[^/]+/(contract\\.h$|contract/)" AND
       STROKORA_BOUNDARY_TEXT_LOWER MATCHES
       "#[ \t]*include[ \t]*[<\"](runtime/(runtime|internal)\\.h|runtime/mono/|runtime/game/adapter\\.h|interface/|host/|modules/[^/]+/internal\\.h|windows\\.h|d3d|dxgi)")
        message(FATAL_ERROR
            "Feature contracts may not import private, UI or platform implementations: ${STROKORA_BOUNDARY_RELATIVE}")
    endif()

    if(STROKORA_BOUNDARY_TEXT_LOWER MATCHES
        "#[ \t]*include[ \t]*[<\"]runtime/internal\\.h[>\"]")
        list(FIND STROKORA_INTERNAL_HEADER_ALLOWED_SOURCES
            "${STROKORA_BOUNDARY_RELATIVE}"
            STROKORA_INTERNAL_HEADER_ALLOWED_INDEX)
        if(STROKORA_INTERNAL_HEADER_ALLOWED_INDEX EQUAL -1)
            message(FATAL_ERROR
                "Only Game implementation files may include "
                "runtime/internal.h: ${STROKORA_BOUNDARY_RELATIVE}")
        endif()
    endif()

    if(STROKORA_BOUNDARY_TEXT_LOWER MATCHES
        "#[ \t]*include[ \t]*[<\"]runtime/game/adapter\\.h[>\"]")
        list(FIND STROKORA_GAME_ADAPTER_ALLOWED_SOURCES
            "${STROKORA_BOUNDARY_RELATIVE}" STROKORA_GAME_ADAPTER_ALLOWED_INDEX)
        if(STROKORA_GAME_ADAPTER_ALLOWED_INDEX EQUAL -1)
            message(FATAL_ERROR
                "Only the runtime assembly and game integration may include runtime/game/adapter.h: ${STROKORA_BOUNDARY_RELATIVE}")
        endif()
    endif()

    if(STROKORA_BOUNDARY_TEXT_LOWER MATCHES
        "#[ \t]*include[ \t]*[<\"]runtime/game/layers\\.h[>\"]")
        list(FIND STROKORA_LAYER_SERVICE_ROUTER_ALLOWED_SOURCES
            "${STROKORA_BOUNDARY_RELATIVE}" STROKORA_LAYER_SERVICE_ROUTER_ALLOWED_INDEX)
        if(STROKORA_LAYER_SERVICE_ROUTER_ALLOWED_INDEX EQUAL -1)
            message(FATAL_ERROR
                "Only composition and its runtime regression may include runtime/game/layers.h: ${STROKORA_BOUNDARY_RELATIVE}")
        endif()
    endif()

    if(STROKORA_BOUNDARY_TEXT_LOWER MATCHES
        "strokora::mono" OR
       STROKORA_BOUNDARY_TEXT_LOWER MATCHES "#[ \t]*include[ \t]*[<\"]runtime/mono/")
        list(FIND STROKORA_MONO_API_ALLOWED_SOURCES
            "${STROKORA_BOUNDARY_RELATIVE}"
            STROKORA_MONO_API_ALLOWED_INDEX)
        if(STROKORA_MONO_API_ALLOWED_INDEX EQUAL -1)
            message(FATAL_ERROR
                "Low-level Mono API is not allowed in: "
                "${STROKORA_BOUNDARY_RELATIVE}")
        endif()
    endif()
endforeach()

set(STROKORA_MONO_RUNTIME_SOURCES
    "${CMAKE_SOURCE_DIR}/source/runtime/mono/bridge.cpp"
    "${CMAKE_SOURCE_DIR}/source/runtime/mono/api.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    ${STROKORA_MONO_RUNTIME_SOURCES})
foreach(STROKORA_MONO_RUNTIME_SOURCE IN LISTS
        STROKORA_MONO_RUNTIME_SOURCES)
    file(READ
        "${STROKORA_MONO_RUNTIME_SOURCE}"
        STROKORA_MONO_RUNTIME_TEXT)
    string(TOLOWER
        "${STROKORA_MONO_RUNTIME_TEXT}"
        STROKORA_MONO_RUNTIME_TEXT_LOWER)

    string(REGEX MATCHALL
        "#[ \t]*include[ \t]*\"[^\"]+\""
        STROKORA_MONO_RUNTIME_PROJECT_INCLUDES
        "${STROKORA_MONO_RUNTIME_TEXT_LOWER}")
    foreach(STROKORA_MONO_RUNTIME_INCLUDE IN LISTS
            STROKORA_MONO_RUNTIME_PROJECT_INCLUDES)
        if(NOT STROKORA_MONO_RUNTIME_INCLUDE MATCHES
            "#[ \t]*include[ \t]*\"runtime/mono/api\\.h\"")
            file(RELATIVE_PATH STROKORA_MONO_RUNTIME_RELATIVE
                "${CMAKE_SOURCE_DIR}"
                "${STROKORA_MONO_RUNTIME_SOURCE}")
            message(FATAL_ERROR
                "The Mono substrate may only include runtime/mono/api.h: "
                "${STROKORA_MONO_RUNTIME_RELATIVE} has "
                "${STROKORA_MONO_RUNTIME_INCLUDE}")
        endif()
    endforeach()
endforeach()

