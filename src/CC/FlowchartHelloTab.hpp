#pragma once
#include "FlowchartPanelTab.hpp"

namespace cc
{
    // An empty placeholder tab.
    class FlowchartHelloTab : public FlowchartPanelTab
    {
    public:
        FlowchartHelloTab() : FlowchartPanelTab("hello") {}

        void Draw(sf::RenderTarget &, sf::FloatRect, sf::Vector2f) const override {}
    };
}