#include "FlowchartEditorInternal.hpp"
#include "FlowchartAddNodeTab.hpp"
#include "FlowchartHelloTab.hpp"
#include "FlowchartVariablesTab.hpp"

#include <set>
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

    FlowchartEditor::FlowchartEditor(sf::RenderTarget *renderTarget) : renderTarget(renderTarget)
    {
        AddPanelTab(std::make_unique<FlowchartAddNodeTab>());
        AddPanelTab(std::make_unique<FlowchartVariablesTab>());
        AddPanelTab(std::make_unique<FlowchartHelloTab>());
    }

    FlowchartEditor::~FlowchartEditor() = default;

    void FlowchartEditor::Hide()
    {
        if (targetHumanId == 0)
            return;

        FlowchartChange change = BuildFlowchartChange();
        targetHumanId = 0;
        routesDirty = false;
        ResetInteraction();

        if (onClose)
            onClose(std::move(change));
    }

    void FlowchartEditor::OpenForHuman(Human *human)
    {
        if (!human || human->id == targetHumanId)
            return;

        Hide(); // send the edits made to the previous human

        targetHumanId = human->id;
        routesDirty = true;
        ResetInteraction();
        human->flowchart.EnsureIds();

        editorNodes.clear(); // these point into the flowchart, so they go first
        routedConnections.clear();
        editorVariables.clear();
        workingFlowchart.CopyFrom(human->flowchart);

        for (auto &variable : workingFlowchart.variables)
            AddEditorVariable(*variable);

        for (auto &nodePtr : workingFlowchart.nodes)
        {
            EditorNode editorNode(nodePtr.get());
            editorNode.RebuildSlots();
            editorNodes.push_back(std::move(editorNode));
        }

        // Drop connections to pins that don't exist, and any beyond the first on an output pin.
        std::set<std::pair<int, int>> usedOutputs;
        std::erase_if(workingFlowchart.connections, [&](const auto &connection)
                      {
                          auto hasPin = [this](int node, PinSide side, int port)
                          {
                              return node >= 0 && node < static_cast<int>(workingFlowchart.nodes.size()) &&
                                     port >= 0 &&
                                     port < static_cast<int>(GetPinLabels(*workingFlowchart.nodes[node], side).size());
                          };

                          return !connection ||
                                 !hasPin(connection->outputIndex, PinSide::Output, connection->outputPort) ||
                                 !hasPin(connection->inputIndex, PinSide::Input, connection->inputPort) ||
                                 !usedOutputs.insert({connection->outputIndex, connection->outputPort}).second; });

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

        // A popup is modal. Reporting the input as captured also keeps typing from triggering hotkeys.
        if (popup && renderTarget)
        {
            if (!popup->Update(inputState, sf::Vector2f(renderTarget->getSize())))
                popup.reset();
            hoverTarget = {};
            hoveredInputPin.reset();
            hoveredOutputPin.reset();
            return true;
        }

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
                hoveredInputPin.reset();
                hoveredOutputPin.reset();
                return true;
            }
            keyboardCaptured = menuCapture.keyboard;
        }

        if (draggedVariable)
        {
            UpdateVariableDrag(inputState);
            return true;
        }

        // Placing a node takes over all input until it is placed or cancelled.
        if (placingNode && renderTarget)
        {
            UpdatePlacement(dt, inputState);
            return true;
        }

        if (IsDragging())
            mouseGuard.Block();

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

        // The side panel covers the nodes, but sits under open dropdowns.
        if (renderTarget &&
            sidePanel.Update(inputState, *this, sf::Vector2f(renderTarget->getSize()), keyboardCaptured))
        {
            // Node fields can't see this press, so take their focus here.
            if (inputState.Pressed(sf::Mouse::Button::Left))
            {
                for (auto &editorNode : editorNodes)
                {
                    for (auto &slot : editorNode.paramSlots)
                        slot.Blur();
                }
            }
            mouseCaptured = true;
            mouseGuard.Block();
        }
        if (placingNode || draggedVariable) // something was just dragged out of the panel
            return true;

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
            MarkEdited();
        }

        // Right-click a node, connection or bend for its options.
        if (renderTarget && !IsDragging() && !mouseCaptured &&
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

        if (!mouseCaptured && !IsDragging() && PickUpBoundVariable(inputState))
            return true;

        // 4. Create connections by clicking an outgoing pin and wiring to another node (with optional mid-drag bends).
        UpdateConnectionCreation(inputState, mouseCaptured);

        // 5. Drag nodes when clicked outside of pins and parameter slots, snapping to grid points.
        UpdateNodeDrag(inputState, mouseCaptured);

        // 6. Drag bends. Pressing on a wire inserts a new bend and drags that.
        UpdateBendDrag(inputState, mouseCaptured);

        if (renderTarget)
            UpdateHoverStates(ScreenToWorld(sf::Vector2i(inputState.mousePosition)));

        if (!mouseCaptured)
            camera.Update(dt, inputState, renderTarget);

        // Done last, so it reflects this frame's edits and camera movement.
        const bool canHover = renderTarget && !mouseCaptured && !inputState.mouseIsBlocked &&
                              !IsDragging();
        hoverTarget = draggedBend ? *draggedBend
                      : canHover  ? FindTargetAt(ScreenToWorld(sf::Vector2i(inputState.mousePosition)))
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
            LayoutNodes(transform);
        renderTarget->setView(originalView);
    }

    void FlowchartEditor::LayoutNodes(const ScreenTransform &transform)
    {
        RefreshVariableLabels();
        for (auto &editorNode : editorNodes)
            editorNode.UpdateLayout(*this, transform);
        EnsureRoutesUpdated();
    }

    // -------------------------------------------------------------------------
    // Syncing
    // -------------------------------------------------------------------------

    FlowchartChange FlowchartEditor::BuildFlowchartChange() const
    {
        FlowchartChange change;
        change.humanId = targetHumanId;
        change.flowchart.CopyFrom(workingFlowchart);
        return change;
    }
}