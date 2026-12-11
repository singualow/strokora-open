#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace Strokora::Game::Bindings {

struct MethodContract {
    std::string_view assembly;
    std::string_view type;
    std::string_view name;
    std::string_view result;
    bool isStatic = false;
    std::array<std::string_view, 12> parameters{};
    std::size_t parameterCount = 0;
};

template <typename... Parameters>
constexpr MethodContract method(std::string_view assembly, std::string_view type,
        std::string_view name, std::string_view result, bool isStatic, Parameters... parameters) noexcept {
    static_assert(sizeof...(Parameters) <= 12, "binding parameter limit exceeded");
    return {assembly, type, name, result, isStatic, {parameters...}, sizeof...(Parameters)};
}

struct MethodShape {
    std::string assembly, type, name, result;
    bool isStatic = false;
    bool isGeneric = false;
    unsigned callingConvention = 0;
    std::vector<std::string> parameters;
};

struct FieldContract {
    std::string_view assembly, type, name, valueType;
    bool isStatic = false;
};

struct FieldShape {
    std::string assembly, type, name, valueType;
    bool isStatic = false;
};

inline std::string canonicalType(std::string_view text) {
    std::string result;
    std::vector<char> brackets;
    bool generic = false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        if (c == '`') {
            generic = true;
            while (i + 1 < text.size() && text[i + 1] >= '0' && text[i + 1] <= '9') ++i;
            continue;
        }
        if (c == '[') {
            brackets.push_back(generic ? '>' : ']');
            result += generic ? '<' : '[';
            generic = false;
        } else if (c == ']') {
            result += brackets.empty() ? ']' : brackets.back();
            if (!brackets.empty()) brackets.pop_back();
        } else {
            if (c == '<') generic = false;
            result += c == '+' ? '/' : c;
        }
    }
    return result;
}

inline std::string canonicalAssembly(std::string_view name) {
    if (name.size() > 4 && name.substr(name.size() - 4) == ".dll") name.remove_suffix(4);
    return std::string(name);
}

inline bool matches(const MethodContract& expected, const MethodShape& actual) {
    if (canonicalAssembly(expected.assembly) != canonicalAssembly(actual.assembly) ||
        canonicalType(expected.type) != canonicalType(actual.type) || expected.name != actual.name ||
        canonicalType(expected.result) != canonicalType(actual.result) || expected.isStatic != actual.isStatic ||
        actual.isGeneric || actual.callingConvention != 0 || expected.parameterCount != actual.parameters.size()) return false;
    for (std::size_t i = 0; i < expected.parameterCount; ++i)
        if (canonicalType(expected.parameters[i]) != canonicalType(actual.parameters[i])) return false;
    return true;
}

inline bool matches(const FieldContract& expected, const FieldShape& actual) {
    return canonicalAssembly(expected.assembly) == canonicalAssembly(actual.assembly) &&
        canonicalType(expected.type) == canonicalType(actual.type) && expected.name == actual.name &&
        canonicalType(expected.valueType) == canonicalType(actual.valueType) && expected.isStatic == actual.isStatic;
}

inline std::string describe(const FieldContract& contract) {
    return std::string(contract.assembly) + ":" + std::string(contract.type) + "." + std::string(contract.name) + ":" +
        std::string(contract.valueType) + (contract.isStatic ? " static" : " instance");
}

inline std::string describe(const MethodContract& contract) {
    std::string text = std::string(contract.assembly) + ":" + std::string(contract.type) + "." + std::string(contract.name) + "(";
    for (std::size_t i = 0; i < contract.parameterCount; ++i) {
        if (i) text += ',';
        text += contract.parameters[i];
    }
    return text + "):" + std::string(contract.result) + (contract.isStatic ? " static" : " instance");
}

}
