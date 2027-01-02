#pragma once
#include "FlowchartParam.hpp"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace cc
{
    class Flowchart;

    // The behaviour of one kind of FlowchartValueSource. Register a new one to add expressions.
    struct FlowchartValueSourceKind
    {
        struct Argument
        {
            std::string label;
            FlowchartValueType type;
        };

        std::string id;
        std::vector<Argument> arguments; // each becomes a slot inside the dragged-in block

        std::function<std::optional<FlowchartVarValue>(const FlowchartValueSource &, const FlowchartEvalContext &)> evaluate;
        std::function<std::string(const FlowchartValueSource &, const Flowchart &)> describe; // text on the block

        static void Register(FlowchartValueSourceKind kind);
        static const FlowchartValueSourceKind *Find(const std::string &id); // or nullptr
    };

    inline const std::string VARIABLE_SOURCE_KIND = "variable";
}