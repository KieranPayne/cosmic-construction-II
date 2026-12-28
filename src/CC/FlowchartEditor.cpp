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
        if (targetHuman && flowchartDirty)
        {
            Serializer writer(Serializer::Mode::WRITE, Serializer::Format::BINARY);
            workingFlowchart.Serialize(writer);

            targetHuman->flowchart.nodes.clear();
            targetHuman->flowchart.connections.clear();

            Serializer reader(Serializer::Mode::READ, Serializer::Format::BINARY, {}, writer.binary());
            targetHuman->flowchart.Serialize(reader);
        }

        targetHuman = nullptr;
        targetHumanId = 0;
        flowchartDirty = false;
        routesDirty = false;
        draggedNode = nullptr;
        dragOffset = {0.f, 0.f};
        pendingConnection.reset();
        hoveredInputNodeIndex.reset();
        hoveredOutputNodeIndex.reset();
    }

    void FlowchartEditor::OpenForHuman(Human *human)
    {
        if (!human)
            return;

        targetHuman = human;
        targetHumanId = human->id;
        flowchartDirty = false;
        routesDirty = true;
        draggedNode = nullptr;
        dragOffset = {0.f, 0.f};
        pendingConnection.reset();
        hoveredInputNodeIndex.reset();
        hoveredOutputNodeIndex.reset();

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