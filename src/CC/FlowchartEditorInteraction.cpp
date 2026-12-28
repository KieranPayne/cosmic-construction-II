#include "FlowchartEditorInternal.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

namespace cc
{
    using namespace flowchart_editor_detail;

    namespace
    {
        float DistancePointToSegment(sf::Vector2f point, sf::Vector2f a, sf::Vector2f b)
        {
            const sf::Vector2f ab = b - a;
            const float lenSq = ab.x * ab.x + ab.y * ab.y;
            if (lenSq <= 0.0001f)
                return std::sqrt(DistanceSquared(point, a));

            const float t = std::clamp(((point.x - a.x) * ab.x + (point.y - a.y) * ab.y) / lenSq, 0.f, 1.f);
            const sf::Vector2f projection = a + ab * t;
            return std::sqrt(DistanceSquared(point, projection));
        }
    }

    // -------------------------------------------------------------------------
    // Hit Testing & Hover
    // -------------------------------------------------------------------------

    int FlowchartEditor::FindNodeIndexAt(sf::Vector2f worldPos) const
    {
        for (int i = static_cast<int>(editorNodes.size()) - 1; i >= 0; --i)
        {
            if (editorNodes[i].node && editorNodes[i].bounds.contains(worldPos))
                return i;
        }
        return -1;
    }

    int FlowchartEditor::FindInputPinNodeAt(sf::Vector2f worldPos) const
    {
        for (int i = static_cast<int>(editorNodes.size()) - 1; i >= 0; --i)
        {
            if (editorNodes[i].node && editorNodes[i].IsInputPinHit(worldPos, PIN_HIT_RADIUS))
                return i;
        }
        return -1;
    }

    int FlowchartEditor::FindOutputPinNodeAt(sf::Vector2f worldPos) const
    {
        for (int i = static_cast<int>(editorNodes.size()) - 1; i >= 0; --i)
        {
            if (editorNodes[i].node && editorNodes[i].IsOutputPinHit(worldPos, PIN_HIT_RADIUS))
                return i;
        }
        return -1;
    }

    void FlowchartEditor::UpdateHoverStates(sf::Vector2f mouseWorldPos)
    {
        hoveredInputNodeIndex.reset();
        hoveredOutputNodeIndex.reset();

        if (pendingConnection)
        {
            int targetIdx = FindInputPinNodeAt(mouseWorldPos);
            if (targetIdx < 0)
                targetIdx = FindNodeIndexAt(mouseWorldPos);

            if (targetIdx >= 0 && targetIdx != pendingConnection->outputNodeIndex)
                hoveredInputNodeIndex = targetIdx;
            return;
        }

        const int outIdx = FindOutputPinNodeAt(mouseWorldPos);
        if (outIdx >= 0)
            hoveredOutputNodeIndex = outIdx;
    }

    // -------------------------------------------------------------------------
    // Mouse Interaction
    // -------------------------------------------------------------------------

    void FlowchartEditor::CommitConnection(int outputNodeIndex, int inputNodeIndex, std::vector<sf::Vector2f> bendPoints)
    {
        if (outputNodeIndex < 0 || inputNodeIndex < 0 || outputNodeIndex == inputNodeIndex)
            return;

        // Replace bends if a connection between these two nodes already exists; otherwise create a new one.
        for (auto &existing : workingFlowchart.connections)
        {
            if (existing && existing->outputIndex == outputNodeIndex && existing->inputIndex == inputNodeIndex)
            {
                existing->bendPoints = std::move(bendPoints);
                flowchartDirty = true;
                routesDirty = true;
                EnsureRoutesUpdated();
                return;
            }
        }

        auto connection = std::make_unique<FlowchartConnection>();
        connection->outputIndex = outputNodeIndex;
        connection->inputIndex = inputNodeIndex;
        connection->bendPoints = std::move(bendPoints);
        workingFlowchart.connections.push_back(std::move(connection));
        workingFlowchart.EnsureIds();
        flowchartDirty = true;
        routesDirty = true;
        EnsureRoutesUpdated();
    }

    void FlowchartEditor::UpdateConnectionCreation(InputState &inputState, bool &mouseCaptured)
    {
        if (!renderTarget)
            return;

        const sf::Vector2f mouseWorldPos = ScreenToWorld(sf::Vector2i(inputState.mousePosition));

        if (pendingConnection)
        {
            mouseCaptured = true;

            if (inputState.Pressed(sf::Mouse::Button::Right) || inputState.Pressed(sf::Keyboard::Key::Escape))
            {
                pendingConnection.reset();
                hoveredInputNodeIndex.reset();
                return;
            }

            const int sourceIdx = pendingConnection->outputNodeIndex;
            if (sourceIdx < 0 || static_cast<std::size_t>(sourceIdx) >= editorNodes.size() || !editorNodes[sourceIdx].node)
            {
                pendingConnection.reset();
                return;
            }

            const sf::Vector2f startPin = editorNodes[sourceIdx].GetOutputPinPosition();
            if (!editorNodes[sourceIdx].IsOutputPinHit(mouseWorldPos, PIN_HIT_RADIUS))
                pendingConnection->draggedAwayFromPin = true;

            UpdateHoverStates(mouseWorldPos);

            const bool hasValidTarget = hoveredInputNodeIndex.has_value();
            const sf::Vector2f previewEnd = hasValidTarget
                                                ? editorNodes[*hoveredInputNodeIndex].GetInputPinPosition()
                                                : mouseWorldPos;

            pendingConnection->routed = BuildRoutedConnection(
                startPin,
                pendingConnection->bendPoints,
                previewEnd,
                hasValidTarget);

            // Releasing after dragging onto a valid destination node completes the connection immediately.
            if (inputState.Released(sf::Mouse::Button::Left) && pendingConnection->draggedAwayFromPin && hasValidTarget)
            {
                const int targetIdx = *hoveredInputNodeIndex;
                std::vector<sf::Vector2f> bends = std::move(pendingConnection->bendPoints);
                pendingConnection.reset();
                hoveredInputNodeIndex.reset();
                CommitConnection(sourceIdx, targetIdx, std::move(bends));
                return;
            }

            // Clicking either finishes the connection on a destination node or inserts a grid-snapped bend midway.
            if (inputState.Pressed(sf::Mouse::Button::Left))
            {
                if (hasValidTarget)
                {
                    const int targetIdx = *hoveredInputNodeIndex;
                    std::vector<sf::Vector2f> bends = std::move(pendingConnection->bendPoints);
                    pendingConnection.reset();
                    hoveredInputNodeIndex.reset();
                    CommitConnection(sourceIdx, targetIdx, std::move(bends));
                    return;
                }

                const sf::Vector2f snappedBend = SnapToGrid(mouseWorldPos);
                if (pendingConnection->bendPoints.empty() ||
                    DistanceSquared(pendingConnection->bendPoints.back(), snappedBend) > 0.01f)
                {
                    pendingConnection->bendPoints.push_back(snappedBend);
                    pendingConnection->routed = BuildRoutedConnection(
                        startPin,
                        pendingConnection->bendPoints,
                        previewEnd,
                        hasValidTarget);
                }
            }
            return;
        }

        if (mouseCaptured || inputState.mouseIsBlocked || !inputState.Pressed(sf::Mouse::Button::Left))
            return;

        const int outputNodeIdx = FindOutputPinNodeAt(mouseWorldPos);
        if (outputNodeIdx < 0)
            return;

        PendingConnection created;
        created.outputNodeIndex = outputNodeIdx;
        created.routed = BuildRoutedConnection(
            editorNodes[outputNodeIdx].GetOutputPinPosition(),
            created.bendPoints,
            mouseWorldPos,
            false);

        pendingConnection = std::move(created);
        mouseCaptured = true;
    }

    void FlowchartEditor::UpdateNodeDrag(InputState &inputState, bool &mouseCaptured)
    {
        if (!renderTarget)
            return;

        if (draggedNode)
        {
            if (!inputState.Down(sf::Mouse::Button::Left))
            {
                draggedNode = nullptr;
                return;
            }

            mouseCaptured = true;
            const sf::Vector2f mouseWorldPos = ScreenToWorld(sf::Vector2i(inputState.mousePosition));
            const sf::Vector2f snappedPos = SnapToGrid(mouseWorldPos + dragOffset);
            if (draggedNode->position != snappedPos)
            {
                draggedNode->position = snappedPos;
                flowchartDirty = true;
                routesDirty = true;
                SyncNodeLayouts();
            }
            return;
        }

        if (mouseCaptured || inputState.mouseIsBlocked || !inputState.Pressed(sf::Mouse::Button::Left))
            return;

        const sf::Vector2f mouseWorldPos = ScreenToWorld(sf::Vector2i(inputState.mousePosition));
        for (auto it = editorNodes.rbegin(); it != editorNodes.rend(); ++it)
        {
            if (!it->node || !it->bounds.contains(mouseWorldPos))
                continue;

            // Only drag when clicking the node body itself, not a pin or parameter input box.
            if (it->IsInputPinHit(mouseWorldPos, PIN_HIT_RADIUS) ||
                it->IsOutputPinHit(mouseWorldPos, PIN_HIT_RADIUS) ||
                it->FindSlotAt(mouseWorldPos) != nullptr)
            {
                return;
            }

            draggedNode = it->node;
            dragOffset = draggedNode->position - mouseWorldPos;
            mouseCaptured = true;
            return;
        }
    }

    void FlowchartEditor::UpdateConnectionClick(InputState &inputState, bool &mouseCaptured)
    {
        if (!renderTarget || mouseCaptured || inputState.mouseIsBlocked || !inputState.Pressed(sf::Mouse::Button::Left))
            return;

        const sf::Vector2f mouseWorldPos = ScreenToWorld(sf::Vector2i(inputState.mousePosition));

        // Do not intercept clicks on pins or node bodies.
        if (FindInputPinNodeAt(mouseWorldPos) >= 0 ||
            FindOutputPinNodeAt(mouseWorldPos) >= 0 ||
            FindNodeIndexAt(mouseWorldPos) >= 0)
        {
            return;
        }

        EnsureRoutesUpdated();

        float bestDistance = CONNECTION_HIT_DISTANCE;
        int bestConnectionIndex = -1;
        std::size_t bestUserSegmentIndex = 0;

        const std::size_t count = std::min(workingFlowchart.connections.size(), routedConnections.size());
        const std::size_t nodeCount = editorNodes.size();

        for (std::size_t i = 0; i < count; ++i)
        {
            const FlowchartConnection *connection = workingFlowchart.connections[i].get();
            if (!connection || connection->outputIndex < 0 || connection->inputIndex < 0)
                continue;

            const auto fromIdx = static_cast<std::size_t>(connection->outputIndex);
            const auto toIdx = static_cast<std::size_t>(connection->inputIndex);
            if (fromIdx >= nodeCount || toIdx >= nodeCount || !editorNodes[fromIdx].node || !editorNodes[toIdx].node)
                continue;

            const RoutedConnection &routed = routedConnections[i];
            sf::Vector2f prevPoint = editorNodes[fromIdx].GetOutputPinPosition();

            for (const Waypoint &wp : routed.waypoints)
            {
                const float dist = DistancePointToSegment(mouseWorldPos, prevPoint, wp.position);
                if (dist < bestDistance)
                {
                    bestDistance = dist;
                    bestConnectionIndex = static_cast<int>(i);
                    // A segment ending at a user bend belongs before that bend
                    bestUserSegmentIndex = (wp.kind == BendKind::User && wp.userSegmentIndex > 0)
                                            ? wp.userSegmentIndex - 1
                                            : wp.userSegmentIndex;
                }
                prevPoint = wp.position;
            }

            const float lastDist = DistancePointToSegment(
                mouseWorldPos, prevPoint, editorNodes[toIdx].GetInputPinPosition());
            if (lastDist < bestDistance)
            {
                bestDistance = lastDist;
                bestConnectionIndex = static_cast<int>(i);
                bestUserSegmentIndex = connection->bendPoints.size();
            }
        }

        if (bestConnectionIndex < 0)
            return;

        FlowchartConnection *hitConnection = workingFlowchart.connections[bestConnectionIndex].get();
        const sf::Vector2f snappedBend = SnapToGrid(mouseWorldPos);
        const std::size_t insertIdx = std::min(bestUserSegmentIndex, hitConnection->bendPoints.size());

        const bool duplicatesPrev = insertIdx > 0 &&
                                    DistanceSquared(hitConnection->bendPoints[insertIdx - 1], snappedBend) < 0.01f;
        const bool duplicatesNext = insertIdx < hitConnection->bendPoints.size() &&
                                    DistanceSquared(hitConnection->bendPoints[insertIdx], snappedBend) < 0.01f;

        if (!duplicatesPrev && !duplicatesNext)
        {
            hitConnection->bendPoints.insert(
                hitConnection->bendPoints.begin() + static_cast<std::ptrdiff_t>(insertIdx),
                snappedBend);
            flowchartDirty = true;
            routesDirty = true;
            EnsureRoutesUpdated();
        }

        mouseCaptured = true;
    }
}