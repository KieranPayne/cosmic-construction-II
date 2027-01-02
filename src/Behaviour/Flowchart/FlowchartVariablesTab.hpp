#pragma once
#include "FlowchartEditor.hpp"
#include "../../UI/Widgets/Button.hpp"

namespace cc
{
    // An "Add Variable" button above a card for each variable. A card shows the name and an
    // editable value, and can be dragged onto a param slot of the same type.
    class FlowchartVariablesTab : public FlowchartPanelTab
    {
    public:
        FlowchartVariablesTab();

        bool Update(InputState &inputState, FlowchartEditor &editor, sf::FloatRect area) override;
        void Draw(sf::RenderTarget &target, FlowchartEditor &editor, sf::FloatRect area,
                  sf::Vector2f mousePos) override;

    private:
        Button addButton_;
        bool addRequested_ = false;

        void Layout(FlowchartEditor &editor, sf::FloatRect area);
    };
}