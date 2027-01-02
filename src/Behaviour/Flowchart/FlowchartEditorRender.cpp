#include "FlowchartEditorInternal.hpp"

#include <SFML/Graphics/RectangleShape.hpp>
#include <SFML/Graphics/VertexArray.hpp>
#include <algorithm>
#include <cmath>
#include <vector>

namespace cc
{
    using namespace flowchart_editor_detail;

    namespace
    {
        void DrawSquare(sf::RenderTarget &target, sf::Vector2f center, float side, sf::Color color,
                        float outlineThickness = 0.f, sf::Color outlineColor = sf::Color::Transparent)
        {
            sf::RectangleShape square({side, side});
            square.setOrigin({side * 0.5f, side * 0.5f});
            square.setPosition(center);
            square.setFillColor(color);
            square.setOutlineThickness(outlineThickness);
            square.setOutlineColor(outlineColor);
            target.draw(square);
        }
    }

    // -------------------------------------------------------------------------
    // Drawing
    // -------------------------------------------------------------------------

    void FlowchartEditor::DrawGrid(const ScreenTransform &transform)
    {
        const sf::View view = renderTarget->getView();
        const sf::Vector2f halfSize = view.getSize() * 0.5f;
        const sf::Vector2f center = view.getCenter();

        float step = GRID_SIZE;
        while (step * transform.zoom < 14.f && step < GRID_SIZE * 4096.f)
            step *= 2.f;

        const int x0 = static_cast<int>(std::floor((center.x - halfSize.x) / step));
        const int x1 = static_cast<int>(std::ceil((center.x + halfSize.x) / step));
        const int y0 = static_cast<int>(std::floor((center.y - halfSize.y) / step));
        const int y1 = static_cast<int>(std::ceil((center.y + halfSize.y) / step));

        const sf::Color minorColor(170, 176, 190, 85);
        const sf::Color majorColor(200, 206, 220, 150);

        sf::VertexArray dots(sf::PrimitiveType::Triangles);
        for (int iy = y0; iy <= y1; ++iy)
        {
            for (int ix = x0; ix <= x1; ++ix)
            {
                const bool major = ix % 5 == 0 && iy % 5 == 0;
                const float r = (major ? 2.2f : 1.4f) / transform.zoom;
                const sf::Color color = major ? majorColor : minorColor;
                const float x = ix * step;
                const float y = iy * step;

                const sf::Vertex a{{x - r, y - r}, color, {}}, b{{x + r, y - r}, color, {}};
                const sf::Vertex c{{x + r, y + r}, color, {}}, d{{x - r, y + r}, color, {}};
                for (const sf::Vertex &vertex : {a, b, c, a, c, d})
                    dots.append(vertex);
            }
        }
        renderTarget->draw(dots);
    }

    void FlowchartEditor::DrawRoutedConnection(const RoutedConnection &routed, sf::Color color, float thickness,
                                               bool drawBendHandles) const
    {
        if (routed.waypoints.size() < 2)
            return;

        for (std::size_t i = 0; i + 1 < routed.waypoints.size(); ++i)
        {
            DrawLine(renderTarget,
                     routed.waypoints[i].position,
                     routed.waypoints[i + 1].position,
                     color,
                     thickness);
        }

        // Square off the corners, and mark user-placed bends with a handle.
        for (std::size_t i = 1; i + 1 < routed.waypoints.size(); ++i)
        {
            const Waypoint &wp = routed.waypoints[i];
            if (wp.kind == BendKind::User && drawBendHandles)
                DrawSquare(*renderTarget, wp.position, USER_BEND_SIZE, USER_BEND_COLOR, 1.5f, PIN_OUTLINE_COLOR);
            else
                DrawSquare(*renderTarget, wp.position, thickness, color);
        }
    }

    void FlowchartEditor::DrawHoveredBend() const
    {
        const FlowchartTarget &target = HighlightedTarget();
        if (target.kind != FlowchartTarget::Kind::Bend ||
            target.connectionIndex >= static_cast<int>(workingFlowchart.connections.size()))
            return;

        const auto &bends = workingFlowchart.connections[target.connectionIndex]->bendPoints;
        if (target.bendIndex >= static_cast<int>(bends.size()))
            return;

        DrawSquare(*renderTarget, SnapToGrid(bends[target.bendIndex]), HOVER_BEND_SIZE,
                   USER_BEND_COLOR, 2.5f, HOVER_GLOW_INNER);
    }

    void FlowchartEditor::DrawNodeHalo(const EditorNode &editorNode, float inset) const
    {
        auto ring = [&](float offset, float thickness, sf::Color color)
        {
            sf::RectangleShape shape(editorNode.bounds.size + sf::Vector2f{offset, offset} * 2.f);
            shape.setPosition(editorNode.bounds.position - sf::Vector2f{offset, offset});
            shape.setFillColor(sf::Color::Transparent);
            shape.setOutlineThickness(thickness);
            shape.setOutlineColor(color);
            renderTarget->draw(shape);
        };
        ring(inset, 2.f, HOVER_GLOW_INNER);
        ring(inset + 2.f, 4.f, HOVER_GLOW_OUTER);
    }

    void FlowchartEditor::DrawConnections(sf::Vector2f mouseScreenPos, const Flowchart *live) const
    {
        const std::size_t nodeCount = editorNodes.size();
        const std::size_t count = std::min(workingFlowchart.connections.size(), routedConnections.size());

        auto drawFull = [&](sf::Vector2f startPin, const RoutedConnection &inner, sf::Vector2f endPoint, sf::Color color,
                            float thickness = CONNECTION_THICKNESS, bool drawBendHandles = true,
                            bool endsAtPin = true)
        {
            RoutedConnection full;
            full.waypoints.reserve(inner.waypoints.size() + 2);
            full.waypoints.push_back({startPin, BendKind::Pathfinding, 0});
            full.waypoints.insert(full.waypoints.end(), inner.waypoints.begin(), inner.waypoints.end());
            const std::size_t lastSeg = inner.waypoints.empty() ? 0 : inner.waypoints.back().userSegmentIndex;
            full.waypoints.push_back({endPoint, BendKind::Pathfinding, lastSeg});
            DrawRoutedConnection(full, color, thickness, drawBendHandles);

            // A cap over each pin. It grows with the thickness, so the border pass outlines the fill pass.
            // At normal thickness the border exactly covers the pin. A loose end just gets a small cap.
            const float capSide = thickness + PIN_SIZE - (CONNECTION_THICKNESS + CONNECTION_BORDER * 2.f);
            DrawSquare(*renderTarget, startPin, capSide, color);
            DrawSquare(*renderTarget, endPoint, endsAtPin ? capSide : thickness, color);
        };

        const FlowchartTarget &highlighted = HighlightedTarget();
        const int hovered = highlighted.kind == FlowchartTarget::Kind::Connection ? highlighted.connectionIndex : -1;

        auto isDrawable = [&](std::size_t i)
        {
            const FlowchartConnection *c = workingFlowchart.connections[i].get();
            return c && c->outputIndex >= 0 && c->inputIndex >= 0 &&
                   static_cast<std::size_t>(c->outputIndex) < nodeCount &&
                   static_cast<std::size_t>(c->inputIndex) < nodeCount;
        };
        auto isActive = [&](std::size_t i)
        { return live && live->IsConnectionActive(workingFlowchart.connections[i]->id); };

        auto draw = [&](std::size_t i, sf::Color color, float thickness, bool drawBendHandles)
        {
            const FlowchartConnection &c = *workingFlowchart.connections[i];
            drawFull(editorNodes[c.outputIndex].GetPinPosition(PinSide::Output, c.outputPort),
                     routedConnections[i],
                     editorNodes[c.inputIndex].GetPinPosition(PinSide::Input, c.inputPort),
                     color, thickness, drawBendHandles);
        };

        std::vector<std::size_t> order;
        for (std::size_t i = 0; i < count; ++i)
        {
            if (isDrawable(i) && static_cast<int>(i) != hovered)
                order.push_back(i);
        }

        // Active wires go on top.
        std::stable_partition(order.begin(), order.end(),
                              [&](std::size_t i)
                              { return !isActive(i); });

        // Border then fill, one wire at a time, so each cuts across those beneath it.
        for (std::size_t i : order)
        {
            draw(i, CONNECTION_BORDER_COLOR, CONNECTION_THICKNESS + CONNECTION_BORDER * 2.f, false);
            draw(i, isActive(i) ? ACTIVE_COLOR : CONNECTION_COLOR, CONNECTION_THICKNESS, true);
        }

        // The hovered wire is drawn last so it can be traced where wires cross.
        if (hovered >= 0 && static_cast<std::size_t>(hovered) < count && isDrawable(hovered))
        {
            draw(hovered, HOVER_WIRE_GLOW, HOVER_GLOW_THICKNESS, false);
            draw(hovered, isActive(hovered) ? ACTIVE_COLOR : CONNECTION_COLOR, HOVER_CONNECTION_THICKNESS, true);
        }
        DrawHoveredBend();

        if (pendingConnection && static_cast<std::size_t>(pendingConnection->source.node) < nodeCount)
        {
            const Pin source = pendingConnection->source;
            const EditorNode &sourceNode = editorNodes[source.node];
            if (sourceNode.node)
            {
                const bool hasTarget = hoveredInputPin.has_value();
                const sf::Vector2f endPoint =
                    hasTarget ? editorNodes[hoveredInputPin->node].GetPinPosition(PinSide::Input, hoveredInputPin->port)
                              : SnapToGrid(renderTarget->mapPixelToCoords(sf::Vector2i(mouseScreenPos)));
                const sf::Vector2f startPin = sourceNode.GetPinPosition(PinSide::Output, source.port);
                const RoutedConnection routed = BuildRoutedConnection(
                    startPin,
                    pendingConnection->bendPoints,
                    endPoint,
                    hasTarget);

                drawFull(startPin, routed, endPoint, CONNECTION_BORDER_COLOR,
                         CONNECTION_THICKNESS + CONNECTION_BORDER * 2.f, false, hasTarget);
                drawFull(startPin, routed, endPoint, PREVIEW_CONNECTION_COLOR,
                         CONNECTION_THICKNESS, true, hasTarget);
            }
        }

        // Repeat the hovered pin's highlight, which a wire's cap would otherwise hide.
        if (!pendingConnection && hoveredOutputPin &&
            static_cast<std::size_t>(hoveredOutputPin->node) < nodeCount)
        {
            const float centerSide = PIN_SIZE - (NODE_OUTLINE_THICKNESS + PIN_RING_THICKNESS) * 2.f;
            DrawSquare(*renderTarget,
                       editorNodes[hoveredOutputPin->node].GetPinPosition(PinSide::Output, hoveredOutputPin->port),
                       centerSide, PIN_HIGHLIGHT_COLOR);
        }
    }

    void FlowchartEditor::Render(InputState &inputState)
    {
        if (!renderTarget)
            return;

        const sf::View originalView = renderTarget->getView();
        camera.SetView(renderTarget);
        const ScreenTransform transform = ComputeScreenTransform();
        if (IsValidZoom(transform.zoom))
        {
            LayoutNodes(transform);

            DrawGrid(transform);
            const Human *human = findHuman ? findHuman(targetHumanId) : nullptr;
            const Flowchart *live = human ? &human->flowchart : nullptr;

            for (int i = 0; i < static_cast<int>(editorNodes.size()); ++i)
            {
                auto portOnThisNode = [i](const std::optional<Pin> &pin)
                { return pin && pin->node == i ? pin->port : -1; };

                const int highlightIn = portOnThisNode(hoveredInputPin);
                const int highlightOut = pendingConnection && pendingConnection->source.node == i
                                             ? pendingConnection->source.port
                                             : portOnThisNode(hoveredOutputPin);
                const FlowchartTarget &target = HighlightedTarget();
                const bool hovered = target.kind == FlowchartTarget::Kind::Node && target.nodeIndex == i;
                const bool running = live && live->IsNodeRunning(editorNodes[i].node->id);

                // Both go before the node, which is drawn over their inner parts.
                if (hovered)
                    DrawNodeHalo(editorNodes[i], running ? RUNNING_OUTLINE_THICKNESS : 0.f);
                if (running)
                    editorNodes[i].DrawRunningOutline(*renderTarget);
                editorNodes[i].Render(*this, transform, highlightIn, highlightOut, hovered);
            }

            // Wires go over the nodes and their pins.
            DrawConnections(inputState.mousePosition, live);

            // Screen-space pass: the side panel, then open dropdowns on top of it.
            {
                ScreenSpaceScope screenScope(*renderTarget);
                sidePanel.Draw(*renderTarget, *this, inputState.mousePosition);
                for (const auto &editorNode : editorNodes)
                {
                    for (const auto &slot : editorNode.paramSlots)
                        slot.DrawOverlay(*renderTarget);
                }
            }

            // The node being placed is drawn above the panel, so it can be seen while dragged out.
            if (placingPreview)
            {
                placingPreview->UpdateLayout(*this, transform);
                placingPreview->Render(*this, transform);
            }

            ScreenSpaceScope screenScope(*renderTarget);
            if (draggedSource)
            {
                const std::string text = DescribeSource(draggedSource->source);
                const float width = MeasureTextWidth(text, PANEL_FONT_SIZE) + PILL_PADDING * 4.f;
                const sf::FloatRect ghost{inputState.mousePosition - sf::Vector2f{width, SLOT_SIZE.y} * 0.5f,
                                          {width, SLOT_SIZE.y + PILL_PADDING}};
                DrawRect(*renderTarget, ghost, PILL_FILL_COLOR, -PILL_OUTLINE_THICKNESS, PILL_OUTLINE_COLOR);
                DrawCenteredText(*renderTarget, text, ghost, PILL_TEXT_COLOR);
            }
            contextMenu.Draw(*renderTarget);
            if (popup)
                popup->Draw(*renderTarget); // last, so it sits on top
        }
        renderTarget->setView(originalView);
    }
}