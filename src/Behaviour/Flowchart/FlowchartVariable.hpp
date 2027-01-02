#pragma once
#include "../../Core/PCH.hpp"
#include "../../Serialization/Serializer.hpp"
#include "FlowchartParam.hpp"

#include <string>

namespace cc
{
    // A variable the user has declared on a flowchart. Only the value matching `type` is used.
    // A new value type needs a member here and a case in the two switches.
    struct FlowchartVariable
    {
        std::string name;
        FlowchartValueType type = FlowchartValueType::INT;
        Param<int> number; // INT and DIRECTION
        Param<bool> flag;
        Param<sf::Vector2i> coordinate;

        // Lets a param slot edit the value.
        ParamDescriptor GetValueDescriptor()
        {
            switch (type)
            {
            case FlowchartValueType::BOOL:
                return ParamDescriptor::Bool("", flag);
            case FlowchartValueType::DIRECTION:
                return ParamDescriptor::Direction("", ParamDescriptor::IntTarget::From(number));
            case FlowchartValueType::COORDINATE:
                return ParamDescriptor::Coordinate("", coordinate);
            case FlowchartValueType::INT:
                break;
            }
            return ParamDescriptor::Int("", ParamDescriptor::IntTarget::From(number));
        }

        FlowchartVarValue GetValue() const
        {
            switch (type)
            {
            case FlowchartValueType::BOOL:
                return flag.literal;
            case FlowchartValueType::COORDINATE:
                return coordinate.literal;
            case FlowchartValueType::INT:
            case FlowchartValueType::DIRECTION:
                break;
            }
            return number.literal;
        }

        void Serialize(Serializer &s)
        {
            s.field("name", name);
            s.field("type", type);
            s.field("number", number);
            s.field("flag", flag);
            s.field("coordinate", coordinate);
        }
    };
}