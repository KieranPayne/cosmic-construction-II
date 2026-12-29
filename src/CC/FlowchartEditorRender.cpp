#include "FlowchartEditorInternal.hpp"

#include <SFML/Graphics/CircleShape.hpp>
#include <SFML/Graphics/VertexArray.hpp>
#include <algorithm>
#include <cmath>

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

        auto drawFull = [&](sf::Vector2f startPin, const RoutedConnection &inner, sf::Vector2f endPoint, sf::Color color,
                            float thickness = CONNECTION_THICKNESS, bool drawBendHandles = true)
        {
            RoutedConnection full;
            full.waypoints.reserve(inner.waypoints.size() + 2);
            full.waypoints.push_back({startPin, BendKind::Pathfinding, 0});
            full.waypoints.insert(full.waypoints.end(), inner.waypoints.begin(), inner.waypoints.end());
            const std::size_t lastSeg = inner.waypoints.empty() ? 0 : inner.waypoints.back().userSegmentIndex;
            full.waypoints.push_back({endPoint, BendKind::Pathfinding, lastSeg});
            DrawRoutedConnection(full, color, thickness, drawBendHandles);
        };

        const FlowchartTarget &highlighted = HighlightedTarget();
        const int hovered = highlighted.kind == FlowchartTarget::Kind::Connection ? highlighted.connectionIndex : -1;

        auto drawConnection = [&](std::size_t i, bool isHovered)
        {
            const FlowchartConnection *connection = workingFlowchart.connections[i].get();
            if (!connection || connection->outputIndex < 0 || connection->inputIndex < 0)
                return;

            const auto fromIdx = static_cast<std::size_t>(connection->outputIndex);
            const auto toIdx = static_cast<std::size_t>(connection->inputIndex);
            if (fromIdx >= nodeCount || toIdx >= nodeCount || !editorNodes[fromIdx].node || !editorNodes[toIdx].node)
                return;

            const sf::Vector2f start = editorNodes[fromIdx].GetOutputPinPosition();
            const sf::Vector2f end = editorNodes[toIdx].GetInputPinPosition();
            const sf::Color color = live && live->IsConnectionActive(connection->id) ? ACTIVE_COLOR : CONNECTION_COLOR;

            if (isHovered)
                drawFull(start, routedConnections[i], end, HOVER_WIRE_GLOW, HOVER_GLOW_THICKNESS, false);
            drawFull(start, routedConnections[i], end, color,
                     isHovered ? HOVER_CONNECTION_THICKNESS : CONNECTION_THICKNESS);
        };

        for (std::size_t i = 0; i < count; ++i)
        {
            if (static_cast<int>(i) != hovered)
                drawConnection(i, false);
        }
        // Drawn after the others so it can be traced where wires cross.
        if (hovered >= 0 && static_cast<std::size_t>(hovered) < count)
            drawConnection(static_cast<std::size_t>(hovered), true);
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
                const RoutedConnection routed = BuildRoutedConnection(
                    sourceNode.GetOutputPinPosition(),
                    pendingConnection->bendPoints,
                    endPoint,
                    hasTarget);

                drawFull(sourceNode.GetOutputPinPosition(), routed, endPoint, PREVIEW_CONNECTION_COLOR);
            }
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
            DrawConnections(inputState.mousePosition, live);

            for (int i = 0; i < static_cast<int>(editorNodes.size()); ++i)
            {
                const bool highlightIn = hoveredInputNodeIndex.has_value() && *hoveredInputNodeIndex == i;
                const bool highlightOut = (hoveredOutputNodeIndex.has_value() && *hoveredOutputNodeIndex == i) ||
                                          (pendingConnection && pendingConnection->outputNodeIndex == i);
                const FlowchartTarget &target = HighlightedTarget();
                const bool hovered = target.kind == FlowchartTarget::Kind::Node && target.nodeIndex == i;
                const bool running = live && live->IsNodeRunning(editorNodes[i].node->id);

                // Before the node so pins stay on top; outside the running outline so both show.
                if (hovered)
                    DrawNodeHalo(editorNodes[i], running ? 3.f : 0.f);
                editorNodes[i].Render(*this, transform, highlightIn, highlightOut, hovered);
                if (running)
                {
                    sf::RectangleShape outline(editorNodes[i].bounds.size);
                    outline.setPosition(editorNodes[i].bounds.position);
                    outline.setFillColor(sf::Color::Transparent);
                    outline.setOutlineThickness(3.f);
                    outline.setOutlineColor(ACTIVE_COLOR);
                    renderTarget->draw(outline);
                }
            }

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