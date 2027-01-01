#pragma once
#include "../../Core/PCH.hpp"

namespace cc
{
    // Something in the editor that the mouse can point at.
    struct FlowchartTarget
    {
        enum class Kind
        {
            None,
            Node,
            Connection,
            Bend
        };

        Kind kind = Kind::None;
        int nodeIndex = -1;       // Node
        int connectionIndex = -1; // Connection, Bend
        int bendIndex = -1;       // Bend
        sf::Vector2f worldPosition{0.f, 0.f};
    };
}