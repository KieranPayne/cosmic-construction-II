#include "FlowchartValueSource.hpp"
#include "FlowchartEditorInternal.hpp"

#include <map>
#include <stdexcept>
#include <utility>

namespace cc
{
    namespace
    {
        FlowchartValueSourceKind MakeVariableKind()
        {
            FlowchartValueSourceKind kind;
            kind.id = VARIABLE_SOURCE_KIND;
            kind.evaluate = [](const FlowchartValueSource &source, const FlowchartEvalContext &ctx)
            { return ctx.ResolveRaw(source.name); };
            kind.describe = [](const FlowchartValueSource &source, const Flowchart &flowchart)
            {
                const FlowchartVariable *variable = flowchart.FindVariable(source.name);
                if (!variable)
                    return source.name;
                return source.name + " = " +
                       flowchart_editor_detail::FormatValue(variable->GetValue(), variable->type);
            };
            return kind;
        }

        std::map<std::string, FlowchartValueSourceKind> &Kinds()
        {
            static std::map<std::string, FlowchartValueSourceKind> kinds{{VARIABLE_SOURCE_KIND, MakeVariableKind()}};
            return kinds;
        }
    }

    void FlowchartValueSourceKind::Register(FlowchartValueSourceKind kind)
    {
        if (kind.id.empty() || !kind.evaluate || !kind.describe)
            throw std::invalid_argument("A value source kind needs an id, evaluate and describe.");

        std::string id = kind.id;
        if (!Kinds().emplace(std::move(id), std::move(kind)).second)
            throw std::invalid_argument("A value source kind with this id is already registered.");
    }

    const FlowchartValueSourceKind *FlowchartValueSourceKind::Find(const std::string &id)
    {
        const auto it = Kinds().find(id);
        return it == Kinds().end() ? nullptr : &it->second;
    }

    std::optional<FlowchartVarValue> FlowchartValueSource::Evaluate(const FlowchartEvalContext &ctx) const
    {
        const FlowchartValueSourceKind *definition = IsSet() ? FlowchartValueSourceKind::Find(kind) : nullptr;
        if (!definition)
            return std::nullopt;
        return definition->evaluate(*this, ctx);
    }

    std::optional<FlowchartVarValue> FlowchartValueSource::EvaluateArgument(std::size_t index,
                                                                            const FlowchartEvalContext &ctx) const
    {
        const FlowchartValueSourceKind *definition = FlowchartValueSourceKind::Find(kind);
        if (!definition || index >= arguments.size() || index >= definition->arguments.size())
            return std::nullopt;

        const FlowchartValueSource &argument = arguments[index];
        if (argument.IsSet())
            return argument.Evaluate(ctx);

        switch (definition->arguments[index].type)
        {
        case FlowchartValueType::BOOL:
            return argument.literal.x != 0;
        case FlowchartValueType::COORDINATE:
            return argument.literal;
        default:
            return argument.literal.x;
        }
    }
}