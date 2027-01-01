#pragma once
#include "Action.hpp"
#include "../../Behaviour/Flowchart/FlowchartParam.hpp"

namespace cc
{
    struct ActionWaitParams
    {
        Param<int> ticks = 0;

        std::vector<ParamDescriptor> GetParamDescriptors()
        {
            return {
                ParamDescriptor::Int("Ticks", ParamDescriptor::IntTarget::From(ticks)),
            };
        }

        void Serialize(Serializer& s)
        {
            s.field("ticks", ticks);
        }
    };

    class ActionWait : public Action
    {
    public:
        int ticks = 0;
        int elapsedTicks = 0;

        ActionWait();
        void SetParams(ActionWaitParams params);
        void Tick() override;
        void Serialize(Serializer& s) override;
    };
}