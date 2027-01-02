#pragma once
#include "FlowchartPanelTab.hpp"

namespace cc
{
    // An empty placeholder tab.
    class FlowchartHelloTab : public FlowchartPanelTab
    {
    public:
        FlowchartHelloTab() : FlowchartPanelTab("hello") {}

        void Draw(sf::RenderTarget &, FlowchartEditor &, sf::FloatRect, sf::Vector2f) override {}
    };
}