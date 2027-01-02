#pragma once

// Private to the FlowchartEditor*.cpp files. Don't include this elsewhere.

#include "FlowchartEditor.hpp"
#include "../../Core/Main.hpp"
#include "../../Utilities/Utils.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace cc::flowchart_editor_detail
{
        using Editor = FlowchartEditor;
        using BendKind = Editor::ConnectionBendKind;
        using Definition = Editor::NodeEditorDefinition;
        using ParamSlot = Editor::ParamSlot;
        using PinSide = Editor::PinSide;
        using RoutedConnection = Editor::RoutedConnection;
        using ValueType = Editor::ValueType;
        using Waypoint = Editor::ConnectionWaypoint;

        inline constexpr float GRID_SIZE = 20.f;
        inline constexpr float NODE_MARGIN = 12.f; // Margin around all contents inside a node
        inline constexpr float COMPACT_MARGIN = 8.f; // Top and bottom margin of a node without parameters
        inline constexpr float TITLE_GAP = 8.f;    // Vertical gap below the node title
        inline constexpr float SLOT_GAP = 6.f;     // Vertical gap between parameter rows
        inline constexpr float SUB_SLOT_GAP = 8.f; // Horizontal gap between inline sub-slots (e.g. x and y)
        inline constexpr float LABEL_GAP = 6.f;    // Horizontal gap between "Label:" and the input box

        // Outlines are drawn inwards, so they don't change a node's bounds.
        inline constexpr float NODE_OUTLINE_THICKNESS = 2.f; // also the outer edge of a pin
        inline constexpr float NODE_OUTLINE_SHADE = 0.7f;    // fraction of the node colour's brightness
        inline constexpr float PIN_SIZE = 14.f;              // full width of the square pin
        inline constexpr float PIN_RING_THICKNESS = 2.f;     // node-coloured band inside the outline
        inline constexpr float RUNNING_OUTLINE_THICKNESS = 3.f;
        inline constexpr float PIN_HIT_RADIUS = 10.f;
        inline constexpr float PIN_PORT_CLEARANCE = 14.f;
        inline constexpr float NODE_OBSTACLE_PADDING = 12.f; // > GRID_SIZE * 0.5f so no grid step can cross a padded node

        inline constexpr float CONNECTION_THICKNESS = 4.f;
        inline constexpr float CONNECTION_HIT_DISTANCE = 9.f;
        inline constexpr float USER_BEND_SIZE = 10.f; // side of a square bend handle

        inline constexpr sf::Color CONNECTION_COLOR(220, 226, 238);
        inline constexpr sf::Color PREVIEW_CONNECTION_COLOR(255, 222, 110);
        inline constexpr sf::Color USER_BEND_COLOR(255, 200, 70);
        inline constexpr sf::Color PIN_HIGHLIGHT_COLOR(255, 222, 95);
        inline constexpr sf::Color PIN_OUTLINE_COLOR(32, 36, 44);

        inline constexpr unsigned int PARAM_FONT_SIZE = 14;
        inline constexpr unsigned int TITLE_FONT_SIZE = 17;
        inline constexpr sf::Vector2f SLOT_SIZE{28.f, 20.f};

        // RAII guard that switches to a 1:1 screen-pixel view and restores the previous view on exit.
        class ScreenSpaceScope
        {
        public:
            explicit ScreenSpaceScope(sf::RenderTarget &target)
                : target_(target), previousView_(target.getView())
            {
                const sf::Vector2f targetSize(target_.getSize());
                target_.setView(sf::View(sf::FloatRect({0.f, 0.f}, targetSize)));
            }

            ~ScreenSpaceScope() { target_.setView(previousView_); }

            const sf::View &PreviousView() const { return previousView_; }

            ScreenSpaceScope(const ScreenSpaceScope &) = delete;
            ScreenSpaceScope &operator=(const ScreenSpaceScope &) = delete;

        private:
            sf::RenderTarget &target_;
            sf::View previousView_;
        };

        struct DirectionOption
        {
            const char *label;
            const char *value;
        };

        constexpr std::array<DirectionOption, 5> DIRECTION_OPTIONS{{
            {"Up", "0"},
            {"Right", "1"},
            {"Down", "2"},
            {"Left", "3"},
            {"Current Direction", "4"},
        }};

        inline bool IsValidZoom(float zoom)
        {
            return zoom > 0.0001f && std::isfinite(zoom);
        }

        inline sf::Vector2f SnapToGrid(sf::Vector2f position)
        {
            return {
                std::round(position.x / GRID_SIZE) * GRID_SIZE,
                std::round(position.y / GRID_SIZE) * GRID_SIZE};
        }

        inline float DistanceSquared(sf::Vector2f a, sf::Vector2f b)
        {
            const sf::Vector2f d = b - a;
            return d.x * d.x + d.y * d.y;
        }

        inline unsigned int ComputeScaledCharSize(unsigned int baseSize, float zoom)
        {
            return std::max(1u, static_cast<unsigned int>(std::round(baseSize * zoom)));
        }

        inline float MeasureTextWidth(const std::string &text, unsigned int charSize)
        {
            sf::Text measured(defaultFont, text, charSize);
            const sf::FloatRect bounds = measured.getLocalBounds();
            return bounds.position.x + bounds.size.x;
        }
        inline constexpr sf::Color ACTIVE_COLOR(80, 255, 120);

        // Hover highlighting
        inline constexpr sf::Color HOVER_GLOW_INNER(255, 255, 255, 170);
        inline constexpr sf::Color HOVER_GLOW_OUTER(255, 255, 255, 60);
        inline constexpr sf::Color HOVER_WIRE_GLOW(125, 135, 160); // opaque, so overlapping segments don't show
        inline constexpr float HOVER_CONNECTION_THICKNESS = 6.f;
        inline constexpr float HOVER_GLOW_THICKNESS = 12.f;
        inline constexpr float HOVER_BEND_SIZE = USER_BEND_SIZE * 1.5f;
        inline constexpr float HOVER_NODE_LIGHTEN = 0.12f;

        // Wire borders and lanes
        inline constexpr float CONNECTION_BORDER = 2.f; // on each side of a wire
        inline constexpr sf::Color CONNECTION_BORDER_COLOR(20, 22, 28); // best matched to the background
        inline constexpr float LANE_SPACING = CONNECTION_THICKNESS + CONNECTION_BORDER * 2.f;

        // Side panel, in screen pixels
        inline constexpr sf::Color PANEL_COLOR(44, 48, 58);
        inline constexpr sf::Color PANEL_INACTIVE_TAB_COLOR(30, 33, 40);
        inline constexpr sf::Color PANEL_TEXT_COLOR(230, 233, 240);
        inline constexpr sf::Color PANEL_EDGE_COLOR(20, 22, 28);
        inline constexpr sf::Color PANEL_EDGE_ACTIVE_COLOR(255, 222, 95);
        inline constexpr float PANEL_MIN_WIDTH = 240.f; // fits the tab titles
        inline constexpr float PANEL_EDGE_WIDTH = 3.f;
        inline constexpr float PANEL_EDGE_GRAB = 5.f; // how close to the edge starts a resize
        inline constexpr float PANEL_TAB_HEIGHT = 32.f;
        inline constexpr float PANEL_PADDING = 10.f;
        inline constexpr float PANEL_BUTTON_HEIGHT = 34.f;
        inline constexpr float PANEL_BUTTON_GAP = 8.f;
        inline constexpr unsigned int PANEL_FONT_SIZE = 15;

        inline constexpr float CARD_NAME_HEIGHT = 22.f;
        inline constexpr float CARD_PADDING = 6.f;

        // A composite slot (e.g. a coordinate) is drawn as one box around its parts.
        inline constexpr float GROUP_PADDING = 4.f;
        inline constexpr sf::Color GROUP_FILL_COLOR(232, 234, 240);
        inline constexpr sf::Color DROP_HOVER_FILL_COLOR(255, 230, 80, 110);

        inline std::string FormatValue(const FlowchartVarValue &value, ValueType type)
        {
            if (const auto *flag = std::get_if<bool>(&value))
                return *flag ? "true" : "false";
            if (const auto *point = std::get_if<sf::Vector2i>(&value))
                return "(" + std::to_string(point->x) + ", " + std::to_string(point->y) + ")";

            const int number = std::get<int>(value);
            if (type == ValueType::DIRECTION && number >= 0 && number < static_cast<int>(DIRECTION_OPTIONS.size()))
                return DIRECTION_OPTIONS[number].label;
            return std::to_string(number);
        }

        inline constexpr float POPUP_WIDTH = 280.f;
        inline constexpr float POPUP_ROW_HEIGHT = 30.f;
        inline constexpr sf::Color POPUP_BACKDROP_COLOR(0, 0, 0, 130);
        inline constexpr sf::Color POPUP_ERROR_COLOR(255, 120, 110);

        inline void DrawRect(sf::RenderTarget &target, sf::FloatRect rect, sf::Color color,
                             float outlineThickness = 0.f, sf::Color outlineColor = sf::Color::Transparent)
        {
            sf::RectangleShape shape(rect.size);
            shape.setPosition(rect.position);
            shape.setFillColor(color);
            shape.setOutlineThickness(outlineThickness);
            shape.setOutlineColor(outlineColor);
            target.draw(shape);
        }

        inline void DrawCenteredText(sf::RenderTarget &target, const std::string &string, sf::FloatRect rect,
                                     sf::Color color)
        {
            sf::Text text(defaultFont, string, PANEL_FONT_SIZE);
            text.setFillColor(color);
            const sf::FloatRect bounds = text.getLocalBounds();
            const sf::Vector2f offset = rect.position + rect.size * 0.5f - bounds.position - bounds.size * 0.5f;
            text.setPosition({std::round(offset.x), std::round(offset.y)}); // whole pixels stay sharp
            target.draw(text);
        }

        // -------------------------------------------------------------------------
        // Theme: shared by the parameter widgets and the context menu
        // -------------------------------------------------------------------------
        inline constexpr sf::Color UI_BACKGROUND_COLOR(255, 255, 255);
        inline constexpr sf::Color UI_TEXT_COLOR(0, 0, 0);
        inline constexpr sf::Color UI_PLACEHOLDER_COLOR(110, 110, 110);
        inline constexpr sf::Color UI_HIGHLIGHT_COLOR(210, 228, 255);
        inline constexpr sf::Color UI_BORDER_COLOR(90, 90, 95);

        inline constexpr float MENU_WIDTH = 180.f;
        inline constexpr float MENU_ROW_HEIGHT = 26.f;
        inline constexpr unsigned int MENU_FONT_SIZE = 15;

        inline constexpr sf::Color NODE_TEXT_COLOR(0, 0, 0); // node titles and parameter labels

        inline constexpr sf::Color PILL_FILL_COLOR(255, 140, 26); // bound variable
        inline constexpr sf::Color PILL_OUTLINE_COLOR(160, 75, 0);
        inline constexpr sf::Color PILL_TEXT_COLOR(255, 255, 255);
        inline constexpr float PILL_OUTLINE_THICKNESS = 1.5f;
        inline constexpr float PILL_PADDING = 6.f;

        inline constexpr sf::Color DROP_RING_COLOR(255, 230, 80);
        inline constexpr float DROP_RING_THICKNESS = 2.f;

        inline void ApplyDropdownStyle(Dropdown &dropdown)
        {
            dropdown.SetHeight(SLOT_SIZE.y);
            dropdown.SetCharacterSize(PARAM_FONT_SIZE);
            dropdown.SetBackgroundColor(UI_BACKGROUND_COLOR);
            dropdown.SetListColor(UI_BACKGROUND_COLOR);
            dropdown.SetTextColor(UI_TEXT_COLOR);
            dropdown.SetPlaceholderColor(UI_PLACEHOLDER_COLOR);
            dropdown.SetHighlightColor(UI_HIGHLIGHT_COLOR);
            dropdown.SetBorderColor(UI_BORDER_COLOR);
        }

        inline void ApplyMenuStyle(ContextMenu &menu)
        {
            menu.SetWidth(MENU_WIDTH);
            menu.SetHeight(MENU_ROW_HEIGHT);
            menu.SetCharacterSize(MENU_FONT_SIZE);
            menu.SetListColor(UI_BACKGROUND_COLOR);
            menu.SetTextColor(UI_TEXT_COLOR);
            menu.SetHighlightColor(UI_HIGHLIGHT_COLOR);
            menu.SetBorderColor(UI_BORDER_COLOR);
        }
}