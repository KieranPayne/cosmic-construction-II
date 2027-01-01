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

    std::optional<FlowchartEditor::Pin> FlowchartEditor::FindPinAt(PinSide side, sf::Vector2f worldPos) const
    {
        for (int i = static_cast<int>(editorNodes.size()) - 1; i >= 0; --i)
        {
            if (!editorNodes[i].node)
                continue;

            const int port = editorNodes[i].FindPinAt(side, worldPos, PIN_HIT_RADIUS);
            if (port >= 0)
                return Pin{i, port};
        }
        return std::nullopt;
    }

    void FlowchartEditor::UpdateHoverStates(sf::Vector2f mouseWorldPos)
    {
        hoveredInputPin.reset();
        hoveredOutputPin.reset();

        if (!pendingConnection)
        {
            hoveredOutputPin = FindPinAt(PinSide::Output, mouseWorldPos);
            return;
        }

        // A wire can be dropped on an input pin, or anywhere on a node to use its closest input.
        std::optional<Pin> target = FindPinAt(PinSide::Input, mouseWorldPos);
        if (!target)
        {
            if (const int node = FindNodeIndexAt(mouseWorldPos); node >= 0)
            {
                const int port = editorNodes[node].FindNearestPin(PinSide::Input, mouseWorldPos);
                if (port >= 0)
                    target = Pin{node, port};
            }
        }

        if (target && target->node != pendingConnection->source.node)
            hoveredInputPin = target;
    }

    // -------------------------------------------------------------------------
    // Mouse Interaction
    // -------------------------------------------------------------------------

    void FlowchartEditor::CommitConnection(Pin source, Pin destination, std::vector<sf::Vector2f> bendPoints)
    {
        // An output pin holds one connection, so the new one replaces any already there.
        std::erase_if(workingFlowchart.connections, [source](const auto &existing)
                      { return existing->outputIndex == source.node && existing->outputPort == source.port; });

        auto connection = std::make_unique<FlowchartConnection>();
        connection->outputIndex = source.node;
        connection->outputPort = source.port;
        connection->inputIndex = destination.node;
        connection->inputPort = destination.port;
        connection->bendPoints = std::move(bendPoints);
        workingFlowchart.connections.push_back(std::move(connection));
        workingFlowchart.EnsureIds();
        MarkEdited();
    }

    void FlowchartEditor::UpdateConnectionCreation(InputState &inputState, bool &mouseCaptured)
    {
        if (!renderTarget)
            return;

        const sf::Vector2f mouseWorldPos = ScreenToWorld(sf::Vector2i(inputState.mousePosition));

        if (!pendingConnection)
        {
            if (mouseCaptured || inputState.mouseIsBlocked || !inputState.Pressed(sf::Mouse::Button::Left))
                return;

            if (const std::optional<Pin> pin = FindPinAt(PinSide::Output, mouseWorldPos))
            {
                pendingConnection = PendingConnection{*pin};
                mouseCaptured = true;
            }
            return;
        }

        mouseCaptured = true;

        const Pin source = pendingConnection->source;
        const bool sourceExists = source.node >= 0 && source.node < static_cast<int>(editorNodes.size()) &&
                                  editorNodes[source.node].node;
        if (!sourceExists || inputState.Pressed(sf::Mouse::Button::Right) ||
            inputState.Pressed(sf::Keyboard::Key::Escape))
        {
            pendingConnection.reset();
            hoveredInputPin.reset();
            return;
        }

        if (editorNodes[source.node].FindPinAt(PinSide::Output, mouseWorldPos, PIN_HIT_RADIUS) != source.port)
            pendingConnection->draggedAwayFromPin = true;

        // The panel hides whatever is under it, so nothing there can be clicked.
        if (sidePanel.Contains(inputState.mousePosition))
        {
            hoveredInputPin.reset();
            return;
        }

        UpdateHoverStates(mouseWorldPos);

        // Finish by releasing a drag over a destination, or by clicking one.
        const bool pressed = inputState.Pressed(sf::Mouse::Button::Left);
        const bool dropped = inputState.Released(sf::Mouse::Button::Left) && pendingConnection->draggedAwayFromPin;
        if (hoveredInputPin && (pressed || dropped))
        {
            const Pin destination = *hoveredInputPin;
            std::vector<sf::Vector2f> bends = std::move(pendingConnection->bendPoints);
            pendingConnection.reset();
            hoveredInputPin.reset();
            CommitConnection(source, destination, std::move(bends));
            return;
        }

        // Clicking anywhere else adds a grid-snapped bend midway.
        if (pressed)
        {
            const sf::Vector2f snappedBend = SnapToGrid(mouseWorldPos);
            auto &bends = pendingConnection->bendPoints;
            if (bends.empty() || bends.back() != snappedBend)
                bends.push_back(snappedBend);
        }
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
                    MarkEdited();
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

            if (it->FindPinAt(PinSide::Input, mouseWorldPos, PIN_HIT_RADIUS) >= 0 ||
                it->FindPinAt(PinSide::Output, mouseWorldPos, PIN_HIT_RADIUS) >= 0 ||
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

    void FlowchartEditor::UpdateBendDrag(InputState &inputState, bool &mouseCaptured)
    {
        if (!renderTarget)
            return;

        const sf::Vector2f mouseWorldPos = ScreenToWorld(sf::Vector2i(inputState.mousePosition));

        if (draggedBend)
        {
            if (!inputState.Down(sf::Mouse::Button::Left))
            {
                FinishBendDrag();
                return;
            }

            mouseCaptured = true;

            auto &bend = workingFlowchart.connections[draggedBend->connectionIndex]->bendPoints[draggedBend->bendIndex];
            const sf::Vector2f snapped = SnapToGrid(mouseWorldPos);

            // Bends stay off nodes, where they couldn't be picked up again.
            if (bend != snapped && FindNodeIndexAt(snapped) < 0)
            {
                bend = snapped;
                MarkEdited();
            }
            return;
        }

        if (mouseCaptured || inputState.mouseIsBlocked || !inputState.Pressed(sf::Mouse::Button::Left))
            return;

        FlowchartTarget target = FindTargetAt(mouseWorldPos);
        if (target.kind == FlowchartTarget::Kind::Connection)
        {
            // Insert a bend where the wire was pressed, then drag it like any other.
            const std::optional<ConnectionHit> hit = FindConnectionAt(mouseWorldPos);
            if (!hit)
                return;

            auto &bends = workingFlowchart.connections[hit->connectionIndex]->bendPoints;
            const std::size_t index = std::min(hit->userSegmentIndex, bends.size());
            bends.insert(bends.begin() + static_cast<std::ptrdiff_t>(index), SnapToGrid(mouseWorldPos));

            target.kind = FlowchartTarget::Kind::Bend;
            target.bendIndex = static_cast<int>(index);
            MarkEdited();
        }

        if (target.kind == FlowchartTarget::Kind::Bend)
        {
            draggedBend = target;
            mouseCaptured = true;
        }
    }

    void FlowchartEditor::FinishBendDrag()
    {
        auto &bends = workingFlowchart.connections[draggedBend->connectionIndex]->bendPoints;
        draggedBend.reset();

        // Merge bends that were dropped on top of each other.
        const auto duplicates = std::unique(bends.begin(), bends.end());
        if (duplicates != bends.end())
        {
            bends.erase(duplicates, bends.end());
            MarkEdited();
        }
    }
}