#include "FlowchartEditorInternal.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace cc
{
    using namespace flowchart_editor_detail;

    void FlowchartSidePanel::AddTab(std::unique_ptr<FlowchartPanelTab> tab)
    {
        if (tab)
            tabs_.push_back(std::move(tab));
    }

    bool FlowchartSidePanel::Contains(sf::Vector2f screenPos) const
    {
        return screenPos.x <= width_ + PANEL_EDGE_GRAB;
    }

    bool FlowchartSidePanel::IsOnEdge(sf::Vector2f screenPos) const
    {
        return std::abs(screenPos.x - width_) <= PANEL_EDGE_GRAB;
    }

    sf::FloatRect FlowchartSidePanel::GetTabBounds(std::size_t index) const
    {
        const float tabWidth = width_ / static_cast<float>(tabs_.size());
        return {{index * tabWidth, 0.f}, {tabWidth, PANEL_TAB_HEIGHT}};
    }

    sf::FloatRect FlowchartSidePanel::GetContentArea(float screenHeight) const
    {
        return {{PANEL_PADDING, PANEL_TAB_HEIGHT + PANEL_PADDING},
                {width_ - PANEL_PADDING * 2.f, screenHeight - PANEL_TAB_HEIGHT - PANEL_PADDING * 2.f}};
    }

    bool FlowchartSidePanel::Update(InputState &inputState, FlowchartEditor &editor, sf::Vector2f screenSize)
    {
        const sf::Vector2f mousePos = inputState.mousePosition;

        edgeHovered_ = !inputState.mouseIsBlocked && IsOnEdge(mousePos);

        if (resizing_)
        {
            resizing_ = inputState.Down(sf::Mouse::Button::Left);
            const float maxWidth = std::max(PANEL_MIN_WIDTH, screenSize.x * 0.5f);
            width_ = std::clamp(mousePos.x, PANEL_MIN_WIDTH, maxWidth);
            return true;
        }

        if (inputState.mouseIsBlocked || !Contains(mousePos))
            return false;

        if (!inputState.Pressed(sf::Mouse::Button::Left))
            return true;

        if (edgeHovered_)
        {
            resizing_ = true;
            return true;
        }

        for (std::size_t i = 0; i < tabs_.size(); ++i)
        {
            if (GetTabBounds(i).contains(mousePos))
            {
                activeTab_ = i;
                return true;
            }
        }

        const sf::FloatRect area = GetContentArea(screenSize.y);
        if (activeTab_ < tabs_.size() && area.contains(mousePos))
            tabs_[activeTab_]->OnPress(editor, mousePos, area);
        return true;
    }

    void FlowchartSidePanel::Draw(sf::RenderTarget &target, sf::Vector2f mousePos) const
    {
        const float height = static_cast<float>(target.getSize().y);
        DrawRect(target, {{0.f, 0.f}, {width_, height}}, PANEL_COLOR);

        for (std::size_t i = 0; i < tabs_.size(); ++i)
        {
            const sf::FloatRect bounds = GetTabBounds(i);
            DrawRect(target, bounds, i == activeTab_ ? PANEL_COLOR : PANEL_INACTIVE_TAB_COLOR);
            DrawCenteredText(target, tabs_[i]->GetTitle(), bounds, PANEL_TEXT_COLOR);
        }

        if (activeTab_ < tabs_.size())
            tabs_[activeTab_]->Draw(target, GetContentArea(height), mousePos);

        const bool edgeActive = resizing_ || edgeHovered_;
        DrawRect(target, {{width_ - PANEL_EDGE_WIDTH, 0.f}, {PANEL_EDGE_WIDTH, height}},
                 edgeActive ? PANEL_EDGE_ACTIVE_COLOR : PANEL_EDGE_COLOR);
    }
}