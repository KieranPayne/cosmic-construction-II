#pragma once
#include "../../Core/PCH.hpp"
#include "../../Input/Input.hpp"
#include "FlowchartPanelTab.hpp"

#include <cstddef>
#include <memory>
#include <vector>

namespace cc
{
    // The resizable panel down the left of the screen. It handles the tab bar and resizing;
    // everything below the tab bar belongs to the active tab.
    class FlowchartSidePanel
    {
    public:
        void AddTab(std::unique_ptr<FlowchartPanelTab> tab);

        // Returns true when the panel is using the mouse.
        bool Update(InputState &inputState, FlowchartEditor &editor, sf::Vector2f screenSize,
                    bool &keyboardCaptured);
        void Draw(sf::RenderTarget &target, FlowchartEditor &editor, sf::Vector2f mousePos);

        bool Contains(sf::Vector2f screenPos) const; // includes the resize edge
        bool IsResizing() const { return resizing_; }
        void StopResizing() { resizing_ = false; }

    private:
        std::vector<std::unique_ptr<FlowchartPanelTab>> tabs_;
        std::size_t activeTab_ = 0;
        float width_ = 260.f;
        bool resizing_ = false;
        bool edgeHovered_ = false; // true when a press would start a resize

        bool IsOnEdge(sf::Vector2f screenPos) const;
        sf::FloatRect GetTabBounds(std::size_t index) const;
        sf::FloatRect GetContentArea(float screenHeight) const;
    };
}