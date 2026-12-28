#pragma once
#include "../PCH.hpp"
#include "Serializer.hpp"

namespace cc
{
    class FlowchartConnection
    {
    public:
        int id = 0;
        int inputIndex = -1;
        int outputIndex = -1;
        std::vector<sf::Vector2f> bendPoints;

        FlowchartConnection() = default;

        void Serialize(Serializer& s)
        {
            s.field("inputIndex", inputIndex);
            s.field("outputIndex", outputIndex);
            s.field("bendPoints", bendPoints);
            s.field("id",id);   
        }
    };
}