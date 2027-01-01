#include "FlowchartEditorInternal.hpp"

#include <utility>

namespace cc
{
    using namespace flowchart_editor_detail;

    namespace
    {
        // RAII guard that preserves InputState::mouseIsBlocked across priority widget passes.
        class ScopedMouseBlock
        {
        public:
            explicit ScopedMouseBlock(InputState &input)
                : input_(input), previous_(input.mouseIsBlocked) {}

            ~ScopedMouseBlock() { input_.mouseIsBlocked = previous_; }

            void Block() { input_.mouseIsBlocked = true; }

            ScopedMouseBlock(const ScopedMouseBlock &) = delete;
            ScopedMouseBlock &operator=(const ScopedMouseBlock &) = delete;

        private:
            InputState &input_;
            bool previous_;
        };
    }

    // -------------------------------------------------------------------------
    // Lifecycle
    // -------------------------------------------------------------------------

    FlowchartEditor::FlowchartEditor(sf::RenderTarget *renderTarget) : renderTarget(renderTarget) {}

    FlowchartEditor::~FlowchartEditor() = default;

    void FlowchartEditor::Hide()
    {
        targetHumanId = 0;
        flowchartDirty = false;
        routesDirty = false;
        ResetInteraction();
    }

    void FlowchartEditor::OpenForHuman(Human *human)
    {
        if (!human)
            return;

        targetHumanId = human->id;
        flowchartDirty = false;
        routesDirty = true;
        ResetInteraction();
        human->flowchart.EnsureIds();
        Serializer writer(Serializer::Mode::WRITE, Serializer::Format::BINARY);
        human->flowchart.Serialize(writer);

        workingFlowchart.nodes.clear();
        workingFlowchart.connections.clear();
        editorNodes.clear();
        routedConnections.clear();

        Serializer reader(Serializer::Mode::READ, Serializer::Format::BINARY, {}, writer.binary());
        workingFlowchart.Serialize(reader);

        for (auto &nodePtr : workingFlowchart.nodes)
        {
            EditorNode editorNode(nodePtr.get());
            editorNode.RebuildSlots();
            editorNodes.push_back(std::move(editorNode));
        }

        // Drop connections to pins that the node types don't have.
        std::erase_if(workingFlowchart.connections, [this](const auto &connection)
                      {
                          const int count = static_cast<int>(workingFlowchart.nodes.size());
                          if (!connection || connection->outputIndex < 0 || connection->outputIndex >= count ||
                              connection->inputIndex < 0 || connection->inputIndex >= count)
                              return false;

                          const auto *source = FindNodeDefinition(*workingFlowchart.nodes[connection->outputIndex]);
                          const auto *target = FindNodeDefinition(*workingFlowchart.nodes[connection->inputIndex]);
                          const int outputCount = source ? static_cast<int>(source->outputs.size()) : 1;
                          return (target && !target->hasInput) ||
                                 connection->outputPort < 0 || connection->outputPort >= outputCount; });

        SyncNodeLayouts();
    }

    // -------------------------------------------------------------------------
    // Update
    // -------------------------------------------------------------------------

    bool FlowchartEditor::Update(double dt, InputState &inputState)
    {
        SyncNodeLayouts();

        bool keyboardCaptured = false;
        bool mouseCaptured = false;
        ScopedMouseBlock mouseGuard(inputState);

        // An open menu gets input first, so clicks on it don't reach anything underneath.
        if (contextMenu.IsOpen())
        {
            if (inputState.Pressed(sf::Keyboard::Key::Escape))
            {
                contextMenu.Close();
                return true;
            }

            const ContextMenu::Capture menuCapture = contextMenu.Update(inputState);
            if (menuCapture.mouse)
            {
                hoveredInputNodeIndex.reset();
                hoveredOutputPin.reset();
                return true;
            }
            keyboardCaptured = menuCapture.keyboard;
        }

        // Placing a node takes over all input until it is placed or cancelled.
        if (placingNode && renderTarget)
        {
            UpdatePlacement(dt, inputState);
            return true;
        }

        if (draggedNode || pendingConnection)
            mouseGuard.Block();

        if (renderTarget)
            UpdateHoverStates(ScreenToWorld(sf::Vector2i(inputState.mousePosition)));

        auto accumulate = [&](const WidgetCapture &cap)
        {
            keyboardCaptured = keyboardCaptured || cap.keyboard;
            mouseCaptured = mouseCaptured || cap.mouse;
            if (cap.mouse)
                mouseGuard.Block();
        };

        // 1. Update open dropdown overlays first so expanded lists capture clicks before controls underneath.
        std::vector<const ParamSlot *> handledSlots;
        for (auto &editorNode : editorNodes)
        {
            for (auto &slot : editorNode.paramSlots)
                accumulate(slot.UpdatePriorityOverlays(inputState, handledSlots));
        }

        // 2. Update all remaining parameter controls recursively.
        for (auto &editorNode : editorNodes)
        {
            for (auto &slot : editorNode.paramSlots)
                accumulate(slot.UpdateRemainingWidgets(inputState, handledSlots));
        }

        // 3. Rebuild dynamic slots if any toggle changed a node's required parameter list.
        bool anyNodeChanged = false;
        for (auto &editorNode : editorNodes)
        {
            if (editorNode.SyncWithNode())
                anyNodeChanged = true;
        }
        if (anyNodeChanged)
        {
            flowchartDirty = true;
            routesDirty = true;
            SyncNodeLayouts();
        }

        // Right-click a node, connection or bend for its options.
        if (renderTarget && !draggedNode && !pendingConnection && !mouseCaptured &&
            !inputState.mouseIsBlocked && inputState.Pressed(sf::Mouse::Button::Right))
        {
            const sf::Vector2f worldPos = ScreenToWorld(sf::Vector2i(inputState.mousePosition));
            const FlowchartTarget target = FindTargetAt(worldPos);
            if (target.kind != FlowchartTarget::Kind::None)
            {
                OpenContextMenu(target, inputState.mousePosition);
                return true;
            }
        }

        // 4. Create connections by clicking an outgoing pin and wiring to another node (with optional mid-drag bends).
        UpdateConnectionCreation(inputState, mouseCaptured);
        if (mouseCaptured)
            mouseGuard.Block();

        // 5. Drag nodes when clicked outside of pins and parameter slots, snapping to grid points.
        UpdateNodeDrag(inputState, mouseCaptured);
        if (mouseCaptured)
            mouseGuard.Block();

        // 6. Click an existing connection segment to insert a grid-snapped user bend.
        UpdateConnectionClick(inputState, mouseCaptured);
        if (mouseCaptured)
            mouseGuard.Block();

        if (renderTarget)
            UpdateHoverStates(ScreenToWorld(sf::Vector2i(inputState.mousePosition)));

        if (!mouseCaptured)
            camera.Update(dt, inputState, renderTarget);

        // Done last, so it reflects this frame's edits and camera movement.
        const bool canHover = renderTarget && !mouseCaptured && !inputState.mouseIsBlocked &&
                              !draggedNode && !pendingConnection;
        hoverTarget = canHover ? FindTargetAt(ScreenToWorld(sf::Vector2i(inputState.mousePosition)))
                               : FlowchartTarget{};

        return keyboardCaptured || mouseCaptured;
    }

    FlowchartEditor::ParamSlot *FlowchartEditor::FindSlotAt(sf::Vector2f worldPos,
                                                            std::optional<ValueType> requiredType)
    {
        for (auto it = editorNodes.rbegin(); it != editorNodes.rend(); ++it)
        {
            if (ParamSlot *hit = it->FindSlotAt(worldPos, requiredType))
                return hit;
        }
        return nullptr;
    }

    const FlowchartEditor::ParamSlot *FlowchartEditor::FindSlotAt(sf::Vector2f worldPos,
                                                                  std::optional<ValueType> requiredType) const
    {
        for (auto it = editorNodes.rbegin(); it != editorNodes.rend(); ++it)
        {
            if (const ParamSlot *hit = it->FindSlotAt(worldPos, requiredType))
                return hit;
        }
        return nullptr;
    }

    // -------------------------------------------------------------------------
    // View & Layout
    // -------------------------------------------------------------------------

    FlowchartEditor::ScreenTransform FlowchartEditor::ComputeScreenTransform() const
    {
        ScreenTransform transform;
        const sf::View worldView = renderTarget->getView();
        const sf::FloatRect viewport = worldView.getViewport();
        const sf::Vector2f targetSize(renderTarget->getSize());
        const sf::Vector2f viewSize = worldView.getSize();

        transform.vpPos = {viewport.position.x * targetSize.x, viewport.position.y * targetSize.y};
        transform.vpSize = {viewport.size.x * targetSize.x, viewport.size.y * targetSize.y};
        transform.viewCenter = worldView.getCenter();
        transform.scaleX = viewSize.x > 0.f ? transform.vpSize.x / viewSize.x : 1.f;
        transform.scaleY = viewSize.y > 0.f ? transform.vpSize.y / viewSize.y : 1.f;
        transform.zoom = transform.scaleX;
        return transform;
    }

    sf::Vector2f FlowchartEditor::ScreenToWorld(sf::Vector2i screenPos)
    {
        const sf::View originalView = renderTarget->getView();
        camera.SetView(renderTarget);
        const sf::Vector2f worldPos = renderTarget->mapPixelToCoords(screenPos);
        renderTarget->setView(originalView);
        return worldPos;
    }

    void FlowchartEditor::SyncNodeLayouts()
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
        }
        renderTarget->setView(originalView);
    }

    // -------------------------------------------------------------------------
    // Change Tracking
    // -------------------------------------------------------------------------

    bool FlowchartEditor::ConsumeFlowchartDirty() { return std::exchange(flowchartDirty, false); }

    FlowchartChange FlowchartEditor::BuildFlowchartChange() const
    {
        FlowchartChange change;
        change.humanId = targetHumanId;

        Serializer writer(Serializer::Mode::WRITE, Serializer::Format::BINARY);
        const_cast<Flowchart &>(workingFlowchart).Serialize(writer);

        Serializer reader(Serializer::Mode::READ, Serializer::Format::BINARY, {}, writer.binary());
        change.flowchart.Serialize(reader);
        return change;
    }
}