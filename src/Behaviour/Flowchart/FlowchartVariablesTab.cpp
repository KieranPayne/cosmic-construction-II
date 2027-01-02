#include "FlowchartVariablesTab.hpp"
#include "FlowchartAddVariablePopup.hpp"
#include "FlowchartEditorInternal.hpp"

#include <memory>
#include <utility>
#include <vector>

namespace cc
{
    using namespace flowchart_editor_detail;

    FlowchartVariablesTab::FlowchartVariablesTab()
        : FlowchartPanelTab("Variables"), addButton_(defaultFont, "Add Variable")
    {
        addButton_.SetOnClick([this]
                              { addRequested_ = true; });
    }

    void FlowchartVariablesTab::Layout(FlowchartEditor &editor, sf::FloatRect area)
    {
        addButton_.SetPosition(area.position);
        addButton_.SetSize({area.size.x, PANEL_BUTTON_HEIGHT});

        sf::RenderTarget *target = editor.GetRenderTarget();
        if (!target)
            return;

        // The slots are laid out in screen pixels, at a zoom of 1.
        ScreenSpaceScope screenScope(*target);
        const FlowchartEditor::ScreenTransform transform;

        float y = area.position.y + PANEL_BUTTON_HEIGHT + PANEL_BUTTON_GAP;
        for (auto &variable : editor.GetEditorVariables())
        {
            const sf::Vector2f valueSize = variable.value.MeasureWorldSize(transform);
            const float height = CARD_NAME_HEIGHT + valueSize.y + CARD_PADDING * 2.f;
            variable.card = {{area.position.x, y}, {area.size.x, height}};

            const sf::Vector2f valuePos{std::round(area.position.x + (area.size.x - valueSize.x) * 0.5f),
                                        y + CARD_PADDING + CARD_NAME_HEIGHT};
            variable.value.ArrangeLayout(valuePos, *target, transform);
            y += height + PANEL_BUTTON_GAP;
        }
    }

    bool FlowchartVariablesTab::Update(InputState &inputState, FlowchartEditor &editor, sf::FloatRect area)
    {
        Layout(editor, area);
        auto &variables = editor.GetEditorVariables();
        const bool wasBlocked = inputState.mouseIsBlocked;

        // Open dropdowns cover the cards below them, so they go first.
        FlowchartEditor::WidgetCapture capture;
        std::vector<const FlowchartEditor::ParamSlot *> handled;
        for (auto &variable : variables)
            capture |= variable.value.UpdatePriorityOverlays(inputState, handled);
        for (auto &variable : variables)
            capture |= variable.value.UpdateRemainingWidgets(inputState, handled);

        addButton_.Update(inputState);

        bool changed = false;
        for (auto &variable : variables)
            changed = variable.value.ConsumeDirty() || changed;
        if (changed)
            editor.OnVariableChanged();

        // Pressing a card anywhere but its value starts dragging the variable.
        if (!inputState.mouseIsBlocked && inputState.Pressed(sf::Mouse::Button::Left))
        {
            for (auto &variable : variables)
            {
                if (variable.card.contains(inputState.mousePosition) &&
                    !variable.value.FindSlotAt(inputState.mousePosition))
                {
                    editor.BeginSourceDrag({VARIABLE_SOURCE_KIND, variable.variable->name, {}, {}}, variable.variable->type);
                    break;
                }
            }
        }
        inputState.mouseIsBlocked = wasBlocked;

        if (std::exchange(addRequested_, false))
        {
            addButton_.Blur();
            editor.OpenPopup(std::make_unique<FlowchartAddVariablePopup>(
                [&editor](const std::string &name, FlowchartValueType type)
                { return editor.AddVariable(name, type); }));
        }
        return capture.keyboard;
    }

    void FlowchartVariablesTab::Draw(sf::RenderTarget &target, FlowchartEditor &editor, sf::FloatRect area,
                                     sf::Vector2f)
    {
        Layout(editor, area);
        addButton_.Draw(target);

        for (const auto &variable : editor.GetEditorVariables())
        {
            DrawRect(target, variable.card, PILL_FILL_COLOR, -PILL_OUTLINE_THICKNESS, PILL_OUTLINE_COLOR);
            DrawCenteredText(target, variable.variable->name,
                             {variable.card.position, {variable.card.size.x, CARD_NAME_HEIGHT + CARD_PADDING}},
                             PILL_TEXT_COLOR);
            variable.value.DrawBase(target, PARAM_FONT_SIZE);
        }
        // Open dropdown lists go over every card.
        for (const auto &variable : editor.GetEditorVariables())
            variable.value.DrawOverlay(target);
    }
}