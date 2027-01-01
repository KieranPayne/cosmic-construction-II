#include "FlowchartEditorInternal.hpp"

#include <SFML/Graphics/CircleShape.hpp>
#include <SFML/Graphics/VertexArray.hpp>
#include <algorithm>
#include <cmath>
#include <vector>

namespace cc
{
    using namespace flowchart_editor_detail;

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

        // Fill corner joints smoothly and highlight user-placed bends distinctly from pathfinding bends.
        const float autoJointRadius = thickness * 0.5f;
        sf::CircleShape joint(autoJointRadius, 16);
        joint.setOrigin({autoJointRadius, autoJointRadius});
        joint.setFillColor(color);

        sf::CircleShape userHandle(USER_BEND_RADIUS, 16);
        userHandle.setOrigin({USER_BEND_RADIUS, USER_BEND_RADIUS});
        userHandle.setFillColor(USER_BEND_COLOR);
        userHandle.setOutlineThickness(1.2f);
        userHandle.setOutlineColor(PIN_OUTLINE_COLOR);

        for (std::size_t i = 1; i + 1 < routed.waypoints.size(); ++i)
        {
            const Waypoint &wp = routed.waypoints[i];
            if (wp.kind == BendKind::User && drawBendHandles)
            {
                userHandle.setPosition(wp.position);
                renderTarget->draw(userHandle);
            }
            else
            {
                joint.setPosition(wp.position);
                renderTarget->draw(joint);
            }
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

        sf::CircleShape handle(HOVER_BEND_RADIUS, 20);
        handle.setOrigin({HOVER_BEND_RADIUS, HOVER_BEND_RADIUS});
        handle.setPosition(SnapToGrid(bends[target.bendIndex]));
        handle.setFillColor(USER_BEND_COLOR);
        handle.setOutlineThickness(2.5f);
        handle.setOutlineColor(HOVER_GLOW_INNER);
        renderTarget->draw(handle);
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

        auto drawSquare = [&](sf::Vector2f center, float side, sf::Color color)
        {
            sf::RectangleShape square({side, side});
            square.setOrigin({side * 0.5f, side * 0.5f});
            square.setPosition(center);
            square.setFillColor(color);
            renderTarget->draw(square);
        };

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
            drawSquare(startPin, capSide, color);
            drawSquare(endPoint, endsAtPin ? capSide : thickness, color);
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
            drawFull(editorNodes[c.outputIndex].GetOutputPinPosition(c.outputPort),
                     routedConnections[i],
                     editorNodes[c.inputIndex].GetInputPinPosition(),
                     color, thickness, drawBendHandles);
        };

        // Wires that share a source or destination are drawn as one group, so borders don't cut their junctions.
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

        if (pendingConnection && pendingConnection->outputNodeIndex >= 0 &&
            static_cast<std::size_t>(pendingConnection->outputNodeIndex) < nodeCount)
        {
            const EditorNode &sourceNode = editorNodes[pendingConnection->outputNodeIndex];
            if (sourceNode.node)
            {
                const bool hasTarget = hoveredInputNodeIndex.has_value();
                const sf::Vector2f endPoint = hasTarget
                                                  ? editorNodes[*hoveredInputNodeIndex].GetInputPinPosition()
                                                  : SnapToGrid(renderTarget->mapPixelToCoords(sf::Vector2i(mouseScreenPos)));
                const sf::Vector2f startPin = sourceNode.GetOutputPinPosition(pendingConnection->outputPort);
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
            drawSquare(editorNodes[hoveredOutputPin->node].GetOutputPinPosition(hoveredOutputPin->port),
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
            for (auto &editorNode : editorNodes)
                editorNode.UpdateLayout(*this, transform);
            EnsureRoutesUpdated();

            DrawGrid(transform);
            const Human *human = findHuman ? findHuman(targetHumanId) : nullptr;
            const Flowchart *live = human ? &human->flowchart : nullptr;

            for (int i = 0; i < static_cast<int>(editorNodes.size()); ++i)
            {
                const bool highlightIn = hoveredInputNodeIndex.has_value() && *hoveredInputNodeIndex == i;
                int highlightOut = -1;
                if (pendingConnection && pendingConnection->outputNodeIndex == i)
                    highlightOut = pendingConnection->outputPort;
                else if (hoveredOutputPin && hoveredOutputPin->node == i)
                    highlightOut = hoveredOutputPin->port;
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

            // The node being placed is drawn above the others.
            if (placingPreview)
            {
                placingPreview->UpdateLayout(*this, transform);
                placingPreview->Render(*this, transform);
            }

            // Overlay pass: render open dropdown menus on top of all nodes and slots.
            ScreenSpaceScope screenScope(*renderTarget);
            for (const auto &editorNode : editorNodes)
            {
                for (const auto &slot : editorNode.paramSlots)
                    slot.DrawOverlay(*renderTarget);
            }

            contextMenu.Draw(*renderTarget); // last, so it sits on top
        }
        renderTarget->setView(originalView);
    }
}