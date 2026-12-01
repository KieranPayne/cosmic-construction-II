#pragma once
#include "../PCH.hpp"
#include "Serializer.hpp"
namespace cc
{
    class FlowchartConnection
    {
        public:
        int inputIndex;
        int outputIndex;
        FlowchartConnection(){};
        void Serialize(Serializer& s)
        {
            s.field("inputIndex",inputIndex);
            s.field("outputIndex",outputIndex);
        }
    };
}