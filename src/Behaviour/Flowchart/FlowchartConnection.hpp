#pragma once
#include "../../Core/PCH.hpp"
#include "../../Serialization/Serializer.hpp"

namespace cc
{
    class FlowchartConnection
    {
    public:
        int id = 0;
        int inputIndex = -1;
        int outputIndex = -1;
        std::vector<sf::Vector2f> bendPoints;
        int outputPort = 0; // which output of the source node this leaves from
        int inputPort = 0;  // which input of the destination node this arrives at

        FlowchartConnection() = default;

        void Serialize(Serializer& s)
        {
            s.field("inputIndex", inputIndex);
            s.field("outputIndex", outputIndex);
            s.field("bendPoints", bendPoints);
            s.field("id", id);
            s.field("outputPort", outputPort);
            s.field("inputPort", inputPort);
        }
    };
}