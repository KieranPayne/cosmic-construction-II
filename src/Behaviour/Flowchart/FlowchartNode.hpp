#pragma once
#include "../../Core/PCH.hpp"
#include "../../Serialization/Serializer.hpp"
#include "FlowchartParam.hpp"

namespace cc
{
    class Human;

    enum class FlowchartParameterType : uint8_t
    {
        NUMBER,
        COORDINATE,
        STRING
    };

    enum class FlowchartNodeType : uint16_t
    {
        NONE = 0,
        START,
        ACTION
    };

    class FlowchartNode
    {
    public:
        int id = 0;
        static FlowchartNode* CreateFlowchartNodeFromType(FlowchartNodeType type);

        FlowchartNodeType type = FlowchartNodeType::NONE;
        std::vector<FlowchartParameterType> parameters;
        std::string name = "";
        bool finished = false;
        sf::Vector2f position = {0.f,0.f};

        FlowchartNode() = default;
        virtual ~FlowchartNode() = default;

        virtual std::vector<ParamDescriptor> GetParamDescriptors()
        {
            return {};
        }

        virtual void Reset()
        {
            finished = false;
        }

        virtual void Serialize(Serializer& s)
        {
            s.field("type", type);
            s.field("parameters", parameters);
            s.field("name", name);
            s.field("finished", finished);
            s.field("position",position);
            s.field("id",id);
        }

        virtual void Tick(Human* human) {}

        // Asked once the node has finished: should a signal leave through this output?
        // Branching nodes override this, e.g. an If node returns true for only one of its two outputs.
        virtual bool FiresOutput(int port) const { return true; }
    };
}