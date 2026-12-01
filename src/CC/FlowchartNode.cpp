#include "FlowchartNode.hpp"
#include "FlowchartStartNode.hpp"
#include "FlowchartAction.hpp"

namespace cc
{
    FlowchartNode* FlowchartNode::CreateFlowchartNodeFromType(FlowchartNodeType type)
    {
        switch (type)
        {
        case FlowchartNodeType::NONE:
            return new FlowchartNode();
        case FlowchartNodeType::START:
            return new FlowchartStartNode();
        case FlowchartNodeType::ACTION:
            return new FlowchartAction();
        }
        return nullptr;
    }
}