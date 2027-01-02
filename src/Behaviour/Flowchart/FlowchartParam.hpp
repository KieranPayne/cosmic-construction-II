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
    };

    // Converts between value types where that makes sense, e.g. bool to int.
    template <typename T>
    std::optional<T> ConvertFlowchartValue(const FlowchartVarValue &value)
    {
        if constexpr (std::is_same_v<T, sf::Vector2i>)
        {
            if (const auto *point = std::get_if<sf::Vector2i>(&value))
                return *point;
        }
        else
        {
            if (const auto *number = std::get_if<int>(&value))
            {
                if constexpr (std::is_same_v<T, bool>)
                    return *number != 0;
                else
                    return static_cast<T>(*number);
            }
            if constexpr (std::is_integral_v<T>)
            {
                if (const auto *flag = std::get_if<bool>(&value))
                    return static_cast<T>(*flag);
            }
        }
        return std::nullopt;
    }

    // Something that can be dragged into a param slot in place of a typed value: a variable,
    // an expression, and so on. What each kind does is registered in FlowchartValueSource.hpp.
    struct FlowchartValueSource
    {
        std::string kind;                            // empty means "use the typed value"
        std::string name;                            // what it refers to, e.g. a variable name
        sf::Vector2i literal{0, 0};                  // typed value, when used as an argument (bool and int use x)
        std::vector<FlowchartValueSource> arguments; // inputs, e.g. both sides of x + y

        bool IsSet() const { return !kind.empty(); }
        std::optional<FlowchartVarValue> Evaluate(const FlowchartEvalContext &ctx) const;
        // For use by a kind's evaluate: the value of one argument, typed or dragged in.
        std::optional<FlowchartVarValue> EvaluateArgument(std::size_t index, const FlowchartEvalContext &ctx) const;

        void Serialize(Serializer &s)
        {
            s.field("kind", kind);
            s.field("name", name);
            s.field("literal", literal);

            int count = static_cast<int>(arguments.size());
            s.field("argumentCount", count);
            if (s.mode == Serializer::Mode::READ)
                arguments.resize(count > 0 ? count : 0);
            for (std::size_t i = 0; i < arguments.size(); ++i)
                s.field(("argument" + std::to_string(i)).c_str(), arguments[i]);
        }
    };

    template <typename T>
    struct Param
    {
        T literal{};
        FlowchartValueSource source; // used instead of the literal when set

        Param() = default;
        Param(T defaultValue) : literal(std::move(defaultValue)) {}

        operator const T &() const { return literal; }

        T Evaluate(const FlowchartEvalContext &ctx) const
        {
            if (const auto raw = source.Evaluate(ctx))
            {
                if (const auto value = ConvertFlowchartValue<T>(*raw))
                    return *value;
            }
            return literal;
        }

        void Serialize(Serializer &s)
        {
            s.field("literal", literal);
            s.field("source", source);
        }
    };

    template <>
    struct Param<sf::Vector2i>
    {
        sf::Vector2i literal{0, 0};
        FlowchartValueSource source;  // replaces the whole coordinate
        FlowchartValueSource xSource; // or one axis at a time
        FlowchartValueSource ySource;

        Param() = default;
        Param(sf::Vector2i defaultValue) : literal(defaultValue) {}

        operator const sf::Vector2i &() const { return literal; }

        sf::Vector2i Evaluate(const FlowchartEvalContext &ctx) const
        {
            if (const auto raw = source.Evaluate(ctx))
            {
                if (const auto value = ConvertFlowchartValue<sf::Vector2i>(*raw))
                    return *value;
            }

            auto axis = [&ctx](const FlowchartValueSource &axisSource, int fallback)
            {
                const auto raw = axisSource.Evaluate(ctx);
                return raw ? ConvertFlowchartValue<int>(*raw).value_or(fallback) : fallback;
            };
            return {axis(xSource, literal.x), axis(ySource, literal.y)};
        }

        void Serialize(Serializer &s)
        {
            s.field("literal", literal);
            s.field("source", source);
            s.field("xSource", xSource);
            s.field("ySource", ySource);
        }
    };

    struct ParamDescriptor
    {
        // Where a slot reads and writes. Bools are stored as 0 or 1.
        struct Target
        {
            std::function<int()> getLiteral;
            std::function<void(int)> setLiteral;
            FlowchartValueSource *source = nullptr; // null if nothing can be dropped here
            std::vector<Target> parts;              // a coordinate's x and y

            template <typename T>
            static Target From(Param<T> &param)
            {
                return Target{
                    [&param]() -> int { return static_cast<int>(param.literal); },
                    [&param](int value) { param.literal = static_cast<T>(value); },
                    &param.source,
                    {}};
            }

            static Target Integer(int &value, FlowchartValueSource *source)
            {
                return Target{[&value] { return value; }, [&value](int v) { value = v; }, source, {}};
            }

            static Target Coordinate(sf::Vector2i &value, FlowchartValueSource *source,
                                     FlowchartValueSource *xSource, FlowchartValueSource *ySource)
            {
                return Target{{}, {}, source, {Integer(value.x, xSource), Integer(value.y, ySource)}};
            }
        };
        using IntTarget = Target;

        std::string label;
        FlowchartValueType type = FlowchartValueType::INT;
        Target target;

        static ParamDescriptor Int(std::string label, Target target)
        {
            return {std::move(label), FlowchartValueType::INT, std::move(target)};
        }

        static ParamDescriptor Direction(std::string label, Target target)
        {
            return {std::move(label), FlowchartValueType::DIRECTION, std::move(target)};
        }

        static ParamDescriptor Bool(std::string label, Param<bool> &param)
        {
            return {std::move(label), FlowchartValueType::BOOL, Target::From(param)};
        }

        static ParamDescriptor Coordinate(std::string label, Param<sf::Vector2i> &param)
        {
            return {std::move(label), FlowchartValueType::COORDINATE,
                    Target::Coordinate(param.literal, &param.source, &param.xSource, &param.ySource)};
        }
    };
}