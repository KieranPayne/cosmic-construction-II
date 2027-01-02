// Operations that edit the working flowchart, plus placing a new node with the mouse.
#include "FlowchartEditorInternal.hpp"

#include <utility>

namespace cc
{
    using namespace flowchart_editor_detail;

    void FlowchartEditor::MarkEdited()
    {
        routesDirty = true;
        hoverTarget = {}; // its indices may no longer be valid
        SyncNodeLayouts();
    }

    void FlowchartEditor::ResetInteraction()
    {
        contextMenu.Close();
        hoverTarget = {};
        placingPreview.reset();
        placingNode.reset();
        placeOnRelease = false;
        sidePanel.StopResizing();
        popup.reset();
        draggedVariable.reset();
        SetDropStates(std::nullopt, nullptr);
        draggedNode = nullptr;
        dragOffset = {0.f, 0.f};
        draggedBend.reset();
        pendingConnection.reset();
        hoveredInputPin.reset();
        hoveredOutputPin.reset();
    }

    void FlowchartEditor::DeleteNode(int nodeIndex)
    {
        if (nodeIndex < 0 || nodeIndex >= static_cast<int>(workingFlowchart.nodes.size()))
            return;

        // Remove the node's connections, and shift the indices of the ones that remain.
        auto &connections = workingFlowchart.connections;
        std::erase_if(connections, [nodeIndex](const auto &c)
                      { return !c || c->inputIndex == nodeIndex || c->outputIndex == nodeIndex; });
        for (auto &connection : connections)
        {
            if (connection->inputIndex > nodeIndex)
                --connection->inputIndex;
            if (connection->outputIndex > nodeIndex)
                --connection->outputIndex;
        }

        ResetInteraction();
        routedConnections.clear();
        // The EditorNode points into the node, so it goes first.
        editorNodes.erase(editorNodes.begin() + nodeIndex);
        workingFlowchart.nodes.erase(workingFlowchart.nodes.begin() + nodeIndex);
        MarkEdited();
    }

    void FlowchartEditor::DeleteConnection(int connectionIndex)
    {
        auto &connections = workingFlowchart.connections;
        if (connectionIndex < 0 || connectionIndex >= static_cast<int>(connections.size()))
            return;

        connections.erase(connections.begin() + connectionIndex);
        routedConnections.clear();
        MarkEdited();
    }

    void FlowchartEditor::DeleteBend(int connectionIndex, int bendIndex)
    {
        auto &connections = workingFlowchart.connections;
        if (connectionIndex < 0 || connectionIndex >= static_cast<int>(connections.size()) || !connections[connectionIndex])
            return;

        auto &bends = connections[connectionIndex]->bendPoints;
        if (bendIndex < 0 || bendIndex >= static_cast<int>(bends.size()))
            return;

        bends.erase(bends.begin() + bendIndex);
        MarkEdited();
    }

    std::string FlowchartEditor::AddVariable(const std::string &name, ValueType type)
    {
        const std::size_t first = name.find_first_not_of(' ');
        if (first == std::string::npos)
            return "Enter a name.";
        const std::string trimmed = name.substr(first, name.find_last_not_of(' ') - first + 1);

        for (const auto &variable : workingFlowchart.variables)
        {
            if (variable->name == trimmed)
                return "That name is already used.";
        }

        auto variable = std::make_unique<FlowchartVariable>();
        variable->name = trimmed;
        variable->type = type;
        AddEditorVariable(*variable);
        workingFlowchart.variables.push_back(std::move(variable));
        return {};
    }

    void FlowchartEditor::AddEditorVariable(FlowchartVariable &variable)
    {
        editorVariables.push_back({&variable, ParamSlot::FromDescriptor(variable.GetValueDescriptor()), {}});
    }

    void FlowchartEditor::BeginVariableDrag(const std::string &name, ValueType type)
    {
        draggedVariable = VariableDrag{name, type};
        hoverTarget = {};
    }

    void FlowchartEditor::SetDropStates(std::optional<ValueType> type, const ParamSlot *hovered)
    {
        using DropState = ParamSlot::DropState;
        for (auto &editorNode : editorNodes)
        {
            for (auto &slot : editorNode.paramSlots)
            {
                slot.ForEachSlot([&](ParamSlot &each)
                                 { each.SetDropState(!type || each.valueType != *type ? DropState::None
                                                     : &each == hovered               ? DropState::Hovered
                                                                                      : DropState::Compatible); });
            }
        }
    }

    void FlowchartEditor::UpdateVariableDrag(InputState &inputState)
    {
        if (inputState.Pressed(sf::Keyboard::Key::Escape) || inputState.Pressed(sf::Mouse::Button::Right))
        {
            ResetInteraction();
            return;
        }

        ParamSlot *hovered = nullptr;
        if (renderTarget && !sidePanel.Contains(inputState.mousePosition))
            hovered = FindSlotAt(ScreenToWorld(sf::Vector2i(inputState.mousePosition)), draggedVariable->type);
        SetDropStates(draggedVariable->type, hovered);

        if (inputState.Down(sf::Mouse::Button::Left))
            return;

        if (hovered)
        {
            hovered->BindVariable(draggedVariable->name);
            MarkEdited();
        }
        ResetInteraction();
    }

    bool FlowchartEditor::PickUpBoundVariable(InputState &inputState)
    {
        if (!renderTarget || inputState.mouseIsBlocked || !inputState.Pressed(sf::Mouse::Button::Left))
            return false;

        ParamSlot *slot = FindSlotAt(ScreenToWorld(sf::Vector2i(inputState.mousePosition)));
        if (!slot || !slot->HasBoundValue())
            return false;

        BeginVariableDrag(slot->binding.sourceId, slot->valueType);
        slot->ClearBinding();
        MarkEdited();
        return true;
    }

    void FlowchartEditor::RefreshVariableLabels()
    {
        for (auto &editorNode : editorNodes)
        {
            for (auto &slot : editorNode.paramSlots)
            {
                slot.ForEachSlot([this](ParamSlot &each)
                                 {
                                     if (!each.HasBoundValue())
                                         return;
                                     const FlowchartVariable *variable =
                                         workingFlowchart.FindVariable(each.binding.sourceId);
                                     if (variable)
                                         each.binding.displayLabel =
                                             variable->name + " = " + FormatValue(variable->GetValue(), variable->type); });
            }
        }
    }

    void FlowchartEditor::BeginNodeDuplicate(int nodeIndex, sf::Vector2f worldPos)
    {
        if (nodeIndex < 0 || nodeIndex >= static_cast<int>(editorNodes.size()) || !editorNodes[nodeIndex].node)
            return;

        const FlowchartNode &source = *editorNodes[nodeIndex].node;
        const NodeEditorDefinition *definition = FindNodeDefinition(source);
        if (!definition || !definition->clone)
            return;

        std::unique_ptr<FlowchartNode> copy = definition->clone(source);
        copy->id = 0; // assigned when the node is placed
        copy->position = SnapToGrid(worldPos);
        BeginPlacement(std::move(copy));
    }

    // The node is held outside the flowchart until placed, so a half-finished edit is never sent.
    void FlowchartEditor::BeginPlacement(std::unique_ptr<FlowchartNode> node)
    {
        if (!node)
            return;

        ResetInteraction();
        placingNode = std::move(node);
        placingPreview.emplace(placingNode.get());
        placingPreview->RebuildSlots();
    }

    void FlowchartEditor::BeginNodeCreation(const NodeEditorDefinition &definition, sf::Vector2f screenPos)
    {
        if (!renderTarget)
            return;

        std::unique_ptr<FlowchartNode> node = definition.create();
        node->position = SnapToGrid(ScreenToWorld(sf::Vector2i(screenPos)));
        BeginPlacement(std::move(node));
        placeOnRelease = true;
    }

    void FlowchartEditor::UpdatePlacement(double dt, InputState &inputState)
    {
        if (inputState.Pressed(sf::Keyboard::Key::Escape) || inputState.Pressed(sf::Mouse::Button::Right))
        {
            ResetInteraction();
            return;
        }

        placingNode->position = SnapToGrid(ScreenToWorld(sf::Vector2i(inputState.mousePosition)));

        if (placingPreview && renderTarget)
        {
            const sf::View originalView = renderTarget->getView();
            camera.SetView(renderTarget);
            const ScreenTransform transform = ComputeScreenTransform();
            if (IsValidZoom(transform.zoom))
                placingPreview->UpdateLayout(*this, transform);
            renderTarget->setView(originalView);
        }

        const bool dropping = placeOnRelease
                                  ? !inputState.Down(sf::Mouse::Button::Left)
                                  : !inputState.mouseIsBlocked && inputState.Pressed(sf::Mouse::Button::Left);
        if (!dropping)
        {
            // The camera stays still while dragging, so the drag can't also pan it.
            if (!placeOnRelease)
                camera.Update(dt, inputState, renderTarget);
            return;
        }

        const bool hasBounds = placingPreview &&
                               placingPreview->bounds.size.x > 0.f &&
                               placingPreview->bounds.size.y > 0.f;
        const sf::Vector2f boundsOffset = hasBounds ? placingPreview->bounds.position - placingNode->position
                                                    : sf::Vector2f{0.f, 0.f};
        const sf::Vector2f nodeSize = hasBounds ? placingPreview->bounds.size
                                                : sf::Vector2f{GRID_SIZE, GRID_SIZE};

        if (!sidePanel.Contains(inputState.mousePosition) &&
            !ViolatesNodeSpacing(nullptr, placingNode->position, boundsOffset, nodeSize))
            FinishPlacement();
        else if (placeOnRelease)
            ResetInteraction(); // a drag dropped somewhere invalid is cancelled
    }

    void FlowchartEditor::FinishPlacement()
    {
        workingFlowchart.nodes.push_back(std::move(placingNode));
        editorNodes.push_back(std::move(*placingPreview));
        placingPreview.reset();
        workingFlowchart.EnsureIds();
        MarkEdited();
    }
}