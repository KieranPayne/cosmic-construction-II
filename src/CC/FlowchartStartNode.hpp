#pragma once
#include "FlowchartNode.hpp"

namespace cc
{
    class FlowchartStartNode : public FlowchartNode
    {
        public:
        FlowchartStartNode()
        {
            type = FlowchartNodeType::START;
            name = "Start";
        }
        void Tick(Human* human) override
        {
            finished = true;
        }
    };
}