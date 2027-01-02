#include "FlowchartAddVariablePopup.hpp"
#include "FlowchartEditorInternal.hpp"

#include <utility>

namespace cc
{
    using namespace flowchart_editor_detail;

    FlowchartAddVariablePopup::FlowchartAddVariablePopup(Submit submit)
        : submit_(std::move(submit)),
          nameInput_(&defaultFont, PANEL_FONT_SIZE),
          typeDropdown_(defaultFont),
          addButton_(defaultFont, "Add"),
          cancelButton_(defaultFont, "Cancel")
    {
        nameInput_.SetPlaceholder("Variable name");
        nameInput_.SetMaxLength(24);
        nameInput_.Focus();

        ApplyDropdownStyle(typeDropdown_);
        typeDropdown_.SetHeight(POPUP_ROW_HEIGHT);
        for (const FlowchartValueTypeInfo &info : FLOWCHART_VALUE_TYPES)
            typeDropdown_.AddItem(info.label);
        typeDropdown_.SetSelectedIndex(0);

        addButton_.SetOnClick([this]
                              { addRequested_ = true; });
        cancelButton_.SetOnClick([this]
                                 { cancelRequested_ = true; });
    }

    sf::FloatRect FlowchartAddVariablePopup::Layout(sf::Vector2f screenSize)
    {
        // Rows: title, name, type, error, buttons.
        const float height = POPUP_ROW_HEIGHT * 5.f + PANEL_PADDING * 6.f;
        const sf::FloatRect window{{std::round((screenSize.x - POPUP_WIDTH) * 0.5f),
                                    std::round((screenSize.y - height) * 0.5f)},
                                   {POPUP_WIDTH, height}};

        const float x = window.position.x + PANEL_PADDING;
        const float width = window.size.x - PANEL_PADDING * 2.f;
        auto rowY = [&](int row)
        { return window.position.y + PANEL_PADDING + row * (POPUP_ROW_HEIGHT + PANEL_PADDING); };

        nameInput_.SetPosition({x, rowY(1)});
        nameInput_.SetSize({width, POPUP_ROW_HEIGHT});
        typeDropdown_.SetPosition({x, rowY(2)});
        typeDropdown_.SetWidth(width);

        const float buttonWidth = (width - PANEL_PADDING) * 0.5f;
        cancelButton_.SetPosition({x, rowY(4)});
        cancelButton_.SetSize({buttonWidth, POPUP_ROW_HEIGHT});
        addButton_.SetPosition({x + buttonWidth + PANEL_PADDING, rowY(4)});
        addButton_.SetSize({buttonWidth, POPUP_ROW_HEIGHT});
        return window;
    }

    bool FlowchartAddVariablePopup::Update(InputState &inputState, sf::Vector2f screenSize)
    {
        Layout(screenSize);

        // The dropdown's list covers the buttons, so it goes first.
        const bool wasBlocked = inputState.mouseIsBlocked;
        if (typeDropdown_.Update(inputState).mouse)
            inputState.mouseIsBlocked = true;
        nameInput_.Update(inputState);
        addButton_.Update(inputState);
        cancelButton_.Update(inputState);
        inputState.mouseIsBlocked = wasBlocked;

        if (cancelRequested_ || inputState.Pressed(sf::Keyboard::Key::Escape))
            return false;

        const bool submitted = std::exchange(addRequested_, false) || inputState.Pressed(sf::Keyboard::Key::Enter);
        const int selected = typeDropdown_.GetSelectedIndex();
        if (!submitted || selected < 0)
            return true;

        error_ = submit_(nameInput_.GetValue(), FLOWCHART_VALUE_TYPES[selected].type);
        return !error_.empty();
    }

    void FlowchartAddVariablePopup::Draw(sf::RenderTarget &target)
    {
        const sf::Vector2f screenSize(target.getSize());
        const sf::FloatRect window = Layout(screenSize);

        DrawRect(target, {{0.f, 0.f}, screenSize}, POPUP_BACKDROP_COLOR);
        DrawRect(target, window, PANEL_COLOR, -PANEL_EDGE_WIDTH, PANEL_EDGE_COLOR);

        auto row = [&](int index)
        {
            const float y = window.position.y + PANEL_PADDING + index * (POPUP_ROW_HEIGHT + PANEL_PADDING);
            return sf::FloatRect{{window.position.x, y}, {window.size.x, POPUP_ROW_HEIGHT}};
        };
        DrawCenteredText(target, "Add Variable", row(0), PANEL_TEXT_COLOR);
        DrawCenteredText(target, error_, row(3), POPUP_ERROR_COLOR);

        nameInput_.Draw(target);
        addButton_.Draw(target);
        cancelButton_.Draw(target);
        typeDropdown_.Draw(target); // last, so its open list sits on top
    }
}