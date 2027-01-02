#pragma once
#include "../../Core/PCH.hpp"
#include "../../Input/Input.hpp"

#include <string>
#include <utility>

namespace cc
{
    class FlowchartEditor;

    // One page of the side panel. To add a tab, derive from this and pass it to
    // FlowchartEditor::AddPanelTab(). All coordinates are screen pixels.
    class FlowchartPanelTab
    {
    public:
        explicit FlowchartPanelTab(std::string title) : title_(std::move(title)) {}
        virtual ~FlowchartPanelTab() = default;

        const std::string &GetTitle() const { return title_; }

        // Called every frame while the tab is showing. Returns true while it is using the keyboard.
        virtual bool Update(InputState &inputState, FlowchartEditor &editor, sf::FloatRect area) { return false; }
        virtual void Draw(sf::RenderTarget &target, FlowchartEditor &editor, sf::FloatRect area,
                          sf::Vector2f mousePos) = 0;

    private:
        std::string title_;
    };
}