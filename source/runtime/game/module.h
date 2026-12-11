#pragma once

#include "runtime/module.h"
#include "runtime/game/contract/capability.h"
#include <memory>

#if defined(STROKORA_MODULE_FACTORY_SYMBOL) && \
    defined(STROKORA_MODULE_ID_CONSTANT)
#define STROKORA_MODULE_DETAIL_CONCAT_IMPL(LEFT, RIGHT) LEFT##RIGHT
#define STROKORA_MODULE_DETAIL_CONCAT(LEFT, RIGHT) \
    STROKORA_MODULE_DETAIL_CONCAT_IMPL(LEFT, RIGHT)
#define STROKORA_MODULE_ENTRY(                                      \
    ACTIVATION, PERSISTENCE, DEFAULT_ENABLED, ORDER, CAPABILITIES, \
    PAGE, TITLE, DESCRIPTION, WARNING, UI_ORDER, CONTROL,          \
    FACTORY_EXPRESSION)                                            \
    namespace Strokora::Game {                                  \
    Core::ModuleDescriptor STROKORA_MODULE_DETAIL_CONCAT(                  \
        STROKORA_MODULE_FACTORY_SYMBOL, _manifest)() noexcept {    \
        return {                                                   \
            Core::ModuleIds::STROKORA_MODULE_ID_CONSTANT,                 \
            ACTIVATION,                                            \
            PERSISTENCE,                                           \
            static_cast<std::uint64_t>(CAPABILITIES),              \
            DEFAULT_ENABLED,                                       \
            ORDER,                                                 \
            PAGE,                                                  \
            TITLE,                                                 \
            DESCRIPTION,                                           \
            WARNING,                                               \
            UI_ORDER,                                              \
            CONTROL};                                              \
    }                                                              \
    std::unique_ptr<Core::IModule>                                       \
    STROKORA_MODULE_DETAIL_CONCAT(                                 \
        STROKORA_MODULE_FACTORY_SYMBOL, _create)(                  \
        [[maybe_unused]] const Core::ModuleServices& context) {           \
        return (FACTORY_EXPRESSION);                               \
    }                                                              \
    }
#endif
