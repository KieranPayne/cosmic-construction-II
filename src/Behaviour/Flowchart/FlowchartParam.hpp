#pragma once
#include "../../Core/PCH.hpp"
#include "../../Serialization/Serializer.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace cc
{
    class Human;

    enum class FlowchartValueType : uint8_t
    {
        INT,
        BOOL,
        DIRECTION,
        COORDINATE
    };

    struct FlowchartValueTypeInfo
    {
        FlowchartValueType type;
        const char *label;
    };

    // Every type a user can pick. Add new value types here as well as to the enum.
    inline constexpr std::array FLOWCHART_VALUE_TYPES{
        FlowchartValueTypeInfo{FlowchartValueType::INT, "Integer"},
        FlowchartValueTypeInfo{FlowchartValueType::BOOL, "Boolean"},
        FlowchartValueTypeInfo{FlowchartValueType::DIRECTION, "Direction"},
        FlowchartValueTypeInfo{FlowchartValueType::COORDINATE, "Coordinate"},
    };

    using FlowchartVarValue = std::variant<int, bool, sf::Vector2i>;

    struct FlowchartEvalContext
    {
        const Human *human = nullptr;
        const std::unordered_map<std::string, FlowchartVarValue> *localVars = nullptr;

        std::optional<FlowchartVarValue> ResolveRaw(const std::string &varName) const;

        template <typename T>
        std::optional<T> Resolve(const std::string &varName) const
        {
            const auto raw = ResolveRaw(varName);
            if (!raw)
                return std::nullopt;

            if constexpr (std::is_same_v<T, int> || std::is_same_v<T, bool> || std::is_same_v<T, sf::Vector2i>)
            {
                if (const auto *exact = std::get_if<T>(&*raw))
                    return *exact;
            }

            if constexpr (std::is_enum_v<T>)
            {
                if (const auto *asInt = std::get_if<int>(&*raw))
                    return static_cast<T>(*asInt);
            }
            else if constexpr (std::is_integral_v<T> && !std::is_same_v<T, bool>)
            {
                if (const auto *asInt = std::get_if<int>(&*raw))
                    return static_cast<T>(*asInt);
                if (const auto *asBool = std::get_if<bool>(&*raw))
                    return static_cast<T>(*asBool ? 1 : 0);
            }
            else if constexpr (std::is_same_v<T, bool>)
            {
                if (const auto *asBool = std::get_if<bool>(&*raw))
                    return *asBool;
                if (const auto *asInt = std::get_if<int>(&*raw))
                    return *asInt != 0;
            }

            return std::nullopt;
        }
    };

    template <typename T>
    struct Param
    {
        T literal{};
        std::string varName; // Empty = use literal value

        Param() = default;
        Param(T defaultValue) : literal(std::move(defaultValue)) {}

        operator const T &() const { return literal; }

        bool IsBound() const { return !varName.empty(); }

        T Evaluate(const FlowchartEvalContext &ctx) const
        {
            if (IsBound())
            {
                if (auto resolved = ctx.Resolve<T>(varName))
                    return *resolved;
            }
            return literal;
        }

        void Serialize(Serializer &s)
        {
            s.field("literal", literal);
            s.field("varName", varName);
        }
    };

    template <>
    struct Param<sf::Vector2i>
    {
        sf::Vector2i literal{0, 0};
        std::string varName;  // Whole-coordinate variable binding
        std::string xVarName; // Per-axis X int variable binding
        std::string yVarName; // Per-axis Y int variable binding

        Param() = default;
        Param(sf::Vector2i defaultValue) : literal(defaultValue) {}

        operator const sf::Vector2i &() const { return literal; }

        bool IsBound() const { return !varName.empty(); }
        bool IsXBound() const { return !xVarName.empty(); }
        bool IsYBound() const { return !yVarName.empty(); }

        sf::Vector2i Evaluate(const FlowchartEvalContext &ctx) const
        {
            if (IsBound())
            {
                if (auto resolved = ctx.Resolve<sf::Vector2i>(varName))
                    return *resolved;
            }

            sf::Vector2i result = literal;
            if (IsXBound())
            {
                if (auto xVal = ctx.Resolve<int>(xVarName))
                    result.x = *xVal;
            }
            if (IsYBound())
            {
                if (auto yVal = ctx.Resolve<int>(yVarName))
                    result.y = *yVal;
            }
            return result;
        }

        void Serialize(Serializer &s)
        {
            s.field("literal", literal);
            s.field("varName", varName);
            s.field("xVarName", xVarName);
            s.field("yVarName", yVarName);
        }
    };

    struct ParamDescriptor
    {
        struct IntTarget
        {
            std::function<int()> getLiteral;
            std::function<void(int)> setLiteral;
            std::string *varName = nullptr;

            template <typename T>
            static IntTarget From(Param<T> &param)
            {
                return IntTarget{
                    [&param]() -> int { return static_cast<int>(param.literal); },
                    [&param](int value) { param.literal = static_cast<T>(value); },
                    &param.varName};
            }
        };

        struct BoolTarget
        {
            Param<bool> *param = nullptr;
        };

        struct CoordinateTarget
        {
            Param<sf::Vector2i> *param = nullptr;
        };

        using Target = std::variant<std::monostate, IntTarget, BoolTarget, CoordinateTarget>;

        std::string label;
        FlowchartValueType type = FlowchartValueType::INT;
        Target target;

        static ParamDescriptor Int(std::string label, IntTarget target)
        {
            return {std::move(label), FlowchartValueType::INT, std::move(target)};
        }

        static ParamDescriptor Direction(std::string label, IntTarget target)
        {
            return {std::move(label), FlowchartValueType::DIRECTION, std::move(target)};
        }

        static ParamDescriptor Bool(std::string label, Param<bool> &param)
        {
            return {std::move(label), FlowchartValueType::BOOL, BoolTarget{&param}};
        }

        static ParamDescriptor Coordinate(std::string label, Param<sf::Vector2i> &param)
        {
            return {std::move(label), FlowchartValueType::COORDINATE, CoordinateTarget{&param}};
        }
    };
}