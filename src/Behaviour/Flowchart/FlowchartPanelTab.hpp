#pragma once
#include "../../Core/PCH.hpp"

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

        // The left button was pressed inside the tab's content area.
        virtual void OnPress(FlowchartEditor &editor, sf::Vector2f mousePos, sf::FloatRect area) {}
        virtual void Draw(sf::RenderTarget &target, sf::FloatRect area, sf::Vector2f mousePos) const = 0;

    private:
        std::string title_;
    };
}