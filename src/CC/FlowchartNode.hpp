#pragma once
#include "../PCH.hpp"
#include "Serializer.hpp"
namespace cc
{
    enum class FlowchartParameterType : uint8_t
    {
        NUMBER,
        COORDINATE,
        STRING
    };
    enum class FlowchartNodeType : uint16_t
    {
        NONE,
        START
    };

    class FlowchartNode
    {
        public:
        static FlowchartNode* CreateFlowchartNodeFromType(FlowchartNodeType type);
        FlowchartNodeType type = FlowchartNodeType::NONE;
        std::vector<FlowchartParameterType> parameters;
        std::string name = "";
        bool finished = false;
        FlowchartNode()
        {
        }
        virtual void Serialize(Serializer& s)
        {
            s.field("type",type);
            s.field("parameters",parameters);
            s.field("name",name);
            s.field("finished",finished);
        }
        virtual void Tick()
        {
            
        }
        virtual ~FlowchartNode() = default;
    };

}