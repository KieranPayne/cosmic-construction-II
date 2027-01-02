#include "FlowchartParam.hpp"
#include "../../Gameplay/Entities/Human.hpp"

namespace cc
{
    std::optional<FlowchartVarValue> FlowchartEvalContext::ResolveRaw(const std::string &varName) const
    {
        if (varName.empty())
            return std::nullopt;

        if (localVars)
        {
            if (const auto it = localVars->find(varName); it != localVars->end())
                return it->second;
        }

        if (human)
        {
            if (const FlowchartVariable *variable = human->flowchart.FindVariable(varName))
                return variable->GetValue();

            if (const auto it = human->variables.find(varName); it != human->variables.end())
                return it->second;
        }

        return std::nullopt;
    }
}