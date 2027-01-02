#pragma once
#include "FlowchartPanelTab.hpp"

#include <cstddef>

namespace cc
{
    // A button for every registered node type. Dragging one places a new node.
    class FlowchartAddNodeTab : public FlowchartPanelTab
    {
    public:
        FlowchartAddNodeTab() : FlowchartPanelTab("Add Node") {}

        bool Update(InputState &inputState, FlowchartEditor &editor, sf::FloatRect area) override;
        void Draw(sf::RenderTarget &target, FlowchartEditor &editor, sf::FloatRect area,
                  sf::Vector2f mousePos) override;

    private:
        static sf::FloatRect GetButtonBounds(std::size_t index, sf::FloatRect area);
    };
}