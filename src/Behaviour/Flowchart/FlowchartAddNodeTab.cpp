#include "FlowchartAddNodeTab.hpp"
#include "FlowchartEditorInternal.hpp"

namespace cc
{
    using namespace flowchart_editor_detail;

    sf::FloatRect FlowchartAddNodeTab::GetButtonBounds(std::size_t index, sf::FloatRect area)
    {
        const float y = area.position.y + index * (PANEL_BUTTON_HEIGHT + PANEL_BUTTON_GAP);
        return {{area.position.x, y}, {area.size.x, PANEL_BUTTON_HEIGHT}};
    }

    bool FlowchartAddNodeTab::Update(InputState &inputState, FlowchartEditor &editor, sf::FloatRect area)
    {
        if (inputState.mouseIsBlocked || !inputState.Pressed(sf::Mouse::Button::Left))
            return false;

        const sf::Vector2f mousePos = inputState.mousePosition;
        const auto &definitions = FlowchartEditor::GetNodeDefinitions();
        for (std::size_t i = 0; i < definitions.size(); ++i)
        {
            if (GetButtonBounds(i, area).contains(mousePos))
            {
                editor.BeginNodeCreation(definitions[i], mousePos);
                break;
            }
        }
        return false;
    }

    void FlowchartAddNodeTab::Draw(sf::RenderTarget &target, FlowchartEditor &, sf::FloatRect area,
                                   sf::Vector2f mousePos)
    {
        const auto &definitions = FlowchartEditor::GetNodeDefinitions();
        for (std::size_t i = 0; i < definitions.size(); ++i)
        {
            const sf::FloatRect bounds = GetButtonBounds(i, area);
            const float outline = bounds.contains(mousePos) ? -2.f : 0.f; // negative draws inwards
            DrawRect(target, bounds, definitions[i].color, outline, HOVER_GLOW_INNER);
            DrawCenteredText(target, definitions[i].paletteLabel, bounds, NODE_TEXT_COLOR);
        }
    }
}