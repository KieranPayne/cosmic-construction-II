#include "FlowchartEditorInternal.hpp"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

namespace cc
{
    using namespace flowchart_editor_detail;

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

    std::optional<FlowchartEditor::OutputPin> FlowchartEditor::FindOutputPinAt(sf::Vector2f worldPos) const
    {
        for (int i = static_cast<int>(editorNodes.size()) - 1; i >= 0; --i)
        {
            if (!editorNodes[i].node)
                continue;

            const int port = editorNodes[i].FindOutputPinAt(worldPos, PIN_HIT_RADIUS);
            if (port >= 0)
                return OutputPin{i, port};
        }
        return std::nullopt;
    }

    void FlowchartEditor::UpdateHoverStates(sf::Vector2f mouseWorldPos)
    {
        hoveredInputNodeIndex.reset();
        hoveredOutputPin.reset();

        if (pendingConnection)
        {
            int targetIdx = FindInputPinNodeAt(mouseWorldPos);
            if (targetIdx < 0)
                targetIdx = FindNodeIndexAt(mouseWorldPos);

            if (targetIdx >= 0 && targetIdx != pendingConnection->outputNodeIndex && editorNodes[targetIdx].hasInput)
                hoveredInputNodeIndex = targetIdx;
            return;
        }

        hoveredOutputPin = FindOutputPinAt(mouseWorldPos);
    }

    // -------------------------------------------------------------------------
    // Mouse Interaction
    // -------------------------------------------------------------------------

    void FlowchartEditor::CommitConnection(int outputNodeIndex, int outputPort, int inputNodeIndex, std::vector<sf::Vector2f> bendPoints)
    {
        if (outputNodeIndex < 0 || inputNodeIndex < 0 || outputNodeIndex == inputNodeIndex)
            return;

        // Replace bends if a connection from this output to this node already exists; otherwise create a new one.
        for (auto &existing : workingFlowchart.connections)
        {
            if (existing && existing->outputIndex == outputNodeIndex &&
                existing->outputPort == outputPort && existing->inputIndex == inputNodeIndex)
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
        connection->outputPort = outputPort;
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
            const int sourcePort = pendingConnection->outputPort;
            const sf::Vector2f startPin = editorNodes[sourceIdx].GetOutputPinPosition(sourcePort);
            if (editorNodes[sourceIdx].FindOutputPinAt(mouseWorldPos, PIN_HIT_RADIUS) != sourcePort)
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
                CommitConnection(sourceIdx, sourcePort, targetIdx, std::move(bends));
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
                    CommitConnection(sourceIdx, sourcePort, targetIdx, std::move(bends));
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

        const std::optional<OutputPin> pin = FindOutputPinAt(mouseWorldPos);
        if (!pin)
            return;

        PendingConnection created;
        created.outputNodeIndex = pin->node;
        created.outputPort = pin->port;
        created.routed = BuildRoutedConnection(
            editorNodes[pin->node].GetOutputPinPosition(pin->port),
            created.bendPoints,
            mouseWorldPos,
            false);

        pendingConnection = std::move(created);
        mouseCaptured = true;
    }

    bool FlowchartEditor::ViolatesNodeSpacing(const FlowchartNode *ignoreNode,
                                              sf::Vector2f candidatePos,
                                              sf::Vector2f boundsOffset,
                                              sf::Vector2f nodeSize) const
    {
        // Leave at least 1 full grid unit of empty space between nodes.
        const float pad = std::max(0.f, GRID_SIZE - (GRID_SIZE * 0.001f));

        const sf::FloatRect paddedRect(
            candidatePos + boundsOffset - sf::Vector2f(pad, pad),
            nodeSize + sf::Vector2f(pad * 2.f, pad * 2.f));

        for (const auto &other : editorNodes)
        {
            if (!other.node || other.node == ignoreNode)
                continue;

            if (paddedRect.findIntersection(other.bounds).has_value())
                return true;
        }
        return false;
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

            const auto draggedIt = std::find_if(editorNodes.begin(), editorNodes.end(),
                                                [this](const auto &en)
                                                { return en.node == draggedNode; });

            if (draggedIt == editorNodes.end())
            {
                draggedNode = nullptr;
                return;
            }

            const sf::Vector2f mouseWorldPos = ScreenToWorld(sf::Vector2i(inputState.mousePosition));
            const sf::Vector2f snappedPos = SnapToGrid(mouseWorldPos + dragOffset);

            if (draggedNode->position != snappedPos)
            {
                const sf::Vector2f boundsOffset = draggedIt->bounds.position - draggedNode->position;
                const sf::Vector2f nodeSize = draggedIt->bounds.size;

                auto violates = [&](sf::Vector2f pos)
                {
                    return ViolatesNodeSpacing(draggedNode, pos, boundsOffset, nodeSize);
                };

                sf::Vector2f resolvedPos = draggedNode->position;

                // Allow dragging free if nodes already violate spacing (e.g. expanded dynamically)
                if (violates(draggedNode->position) || !violates(snappedPos))
                {
                    resolvedPos = snappedPos;
                }
                else if (snappedPos.x != draggedNode->position.x &&
                         !violates({snappedPos.x, draggedNode->position.y}))
                {
                    resolvedPos = {snappedPos.x, draggedNode->position.y};
                }
                else if (snappedPos.y != draggedNode->position.y &&
                         !violates({draggedNode->position.x, snappedPos.y}))
                {
                    resolvedPos = {draggedNode->position.x, snappedPos.y};
                }

                if (draggedNode->position != resolvedPos)
                {
                    draggedNode->position = resolvedPos;
                    flowchartDirty = true;
                    routesDirty = true;
                    SyncNodeLayouts();
                }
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

            if (it->IsInputPinHit(mouseWorldPos, PIN_HIT_RADIUS) ||
                it->FindOutputPinAt(mouseWorldPos, PIN_HIT_RADIUS) >= 0 ||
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
            FindOutputPinAt(mouseWorldPos).has_value() ||
            FindNodeIndexAt(mouseWorldPos) >= 0)
        {
            return;
        }

        const std::optional<ConnectionHit> hit = FindConnectionAt(mouseWorldPos);
        if (!hit)
            return;

        FlowchartConnection *hitConnection = workingFlowchart.connections[hit->connectionIndex].get();
        const sf::Vector2f snappedBend = SnapToGrid(mouseWorldPos);
        const std::size_t insertIdx = std::min(hit->userSegmentIndex, hitConnection->bendPoints.size());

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