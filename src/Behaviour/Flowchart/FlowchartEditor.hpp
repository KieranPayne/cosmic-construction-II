#pragma once

#include "../../Core/PCH.hpp"
#include "../../UI/Graphics/Camera.hpp"
#include "../../Input/Input.hpp"
#include "../../Serialization/Serializer.hpp"
#include "Flowchart.hpp"
#include "FlowchartStartNode.hpp"
#include "FlowchartAction.hpp"
#include "../../Gameplay/Entities/Human.hpp"
#include "../../Input/InputBundle.hpp"

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <variant>
#include <vector>
#include "../../UI/Widgets/TextInput.hpp"
#include "../../Core/DefaultFont.hpp"
#include "../../UI/Widgets/Checkbox.hpp"
#include "../../UI/Widgets/Dropdown.hpp"
#include "../../UI/Widgets/ContextMenu.hpp"
#include "FlowchartTarget.hpp"
#include "FlowchartSidePanel.hpp"
#include "FlowchartPopup.hpp"

namespace cc
{
    class FlowchartEditor
    {
    public:
        using ValueType = FlowchartValueType;

        enum class ConnectionBendKind
        {
            User,
            Pathfinding
        };

        enum class PinSide
        {
            Input, // top edge of a node
            Output // bottom edge of a node
        };

        struct ConnectionWaypoint
        {
            sf::Vector2f position{0.f, 0.f};
            ConnectionBendKind kind = ConnectionBendKind::Pathfinding;
            std::size_t userSegmentIndex = 0;
        };

        struct RoutedConnection
        {
            std::vector<ConnectionWaypoint> waypoints;
        };

        struct ScreenTransform
        {
            sf::Vector2f vpPos{0.f, 0.f};
            sf::Vector2f vpSize{0.f, 0.f};
            sf::Vector2f viewCenter{0.f, 0.f};
            float scaleX = 1.f;
            float scaleY = 1.f;
            float zoom = 1.f;
        };

        struct WidgetCapture
        {
            bool keyboard = false;
            bool mouse = false;

            WidgetCapture &operator|=(WidgetCapture other)
            {
                keyboard = keyboard || other.keyboard;
                mouse = mouse || other.mouse;
                return *this;
            }
        };

        struct ParamSlot
        {
            struct Binding
            {
                enum class Kind
                {
                    Literal,
                    Variable,
                    Reporter
                };

                Kind kind = Kind::Literal;
                std::string sourceId;
                std::string displayLabel;
                std::vector<ParamSlot> argumentSlots;
            };

            std::string label;
            ValueType valueType = ValueType::INT;
            sf::FloatRect bounds;
            std::vector<ParamSlot> subSlots;
            Binding binding;

            explicit ParamSlot(std::string label = "", ValueType type = ValueType::INT);
            static ParamSlot FromDescriptor(const ParamDescriptor &descriptor);
            static ParamSlot Coordinate(std::string label = "", sf::Vector2i initial = {0, 0});

            void RebindTarget(const ParamDescriptor::Target &target);

            bool IsComposite() const { return !subSlots.empty(); }
            bool HasBoundValue() const { return binding.kind != Binding::Kind::Literal; }
            void BindVariable(const std::string &varName, std::string displayLabel = {});
            void ClearBinding();

            void MarkDirty() { dirty_ = true; }
            bool ConsumeDirty();

            // How the slot is marked while a variable is being dragged.
            enum class DropState
            {
                None,
                Compatible,
                Hovered
            };
            void SetDropState(DropState state) { dropState_ = state; }

            // The slots shown inside this one: a binding's arguments, or else the components.
            std::vector<ParamSlot> &VisibleChildren() { return HasBoundValue() ? binding.argumentSlots : subSlots; }
            const std::vector<ParamSlot> &VisibleChildren() const
            {
                return HasBoundValue() ? binding.argumentSlots : subSlots;
            }
            // Calls `visit` on this slot and every slot shown inside it.
            void ForEachSlot(const std::function<void(ParamSlot &)> &visit);
            void Blur(); // takes focus away from this slot and its children

            // Typed value accessors (sync both UI widget and underlying node Param<T>)
            void SetInt(int value);
            int GetInt() const;
            void SetBool(bool value);
            bool GetBool() const;
            void SetDirection(int directionIndex);
            int GetDirection() const;
            void SetCoordinate(sf::Vector2i value);
            sf::Vector2i GetCoordinate() const;

            // Recursive layout, hit-testing, update & rendering
            float GetLabelWorldWidth() const;
            void SetLabelScreenPosition(sf::Vector2f screenPos) { labelScreenPos_ = screenPos; }

            sf::Vector2f MeasureWorldSize(const ScreenTransform &transform);
            void ArrangeLayout(sf::Vector2f topLeft, const sf::RenderTarget &target, const ScreenTransform &transform);

            ParamSlot *FindSlotAt(sf::Vector2f worldPos, std::optional<ValueType> requiredType = std::nullopt);
            const ParamSlot *FindSlotAt(sf::Vector2f worldPos, std::optional<ValueType> requiredType = std::nullopt) const;

            WidgetCapture UpdatePriorityOverlays(InputState &inputState, std::vector<const ParamSlot *> &handled);
            WidgetCapture UpdateRemainingWidgets(InputState &inputState, const std::vector<const ParamSlot *> &handled);

            void DrawBase(sf::RenderTarget &target, unsigned int scaledCharSize) const;
            void DrawOverlay(sf::RenderTarget &target) const;

        private:
            using LiteralWidget = std::variant<std::monostate, TextInput, Checkbox, Dropdown>;
            LiteralWidget widget_;
            ParamDescriptor::Target target_;
            sf::Vector2f screenSize_{0.f, 0.f};
            sf::Vector2f screenPos_{0.f, 0.f};
            sf::Vector2f labelScreenPos_{0.f, 0.f};
            bool dirty_ = false;
            DropState dropState_ = DropState::None;

            std::string *GetBoundVarNamePtr() const;
            void SyncFromTarget();
            void WriteIntToTarget(int value);
            void WriteBoolToTarget(bool value);
            WidgetCapture UpdateDropdown(Dropdown &dropdown, InputState &inputState);
        };

        struct EditorNode
        {
            FlowchartNode *node = nullptr;
            sf::FloatRect bounds;
            std::vector<ParamSlot> paramSlots;

            explicit EditorNode(FlowchartNode *node) : node(node) {}

            int GetPinCount(PinSide side) const { return static_cast<int>(Row(side).labels.size()); }
            sf::Vector2f GetPinPosition(PinSide side, int port) const;
            int FindPinAt(PinSide side, sf::Vector2f worldPos, float radius) const; // port, or -1
            int FindNearestPin(PinSide side, sf::Vector2f worldPos) const;          // port, or -1

            ParamSlot *FindSlotAt(sf::Vector2f worldPos, std::optional<ValueType> requiredType = std::nullopt);
            const ParamSlot *FindSlotAt(sf::Vector2f worldPos, std::optional<ValueType> requiredType = std::nullopt) const;

            void RebuildSlots();
            bool SyncWithNode();
            void UpdateLayout(const FlowchartEditor &editor, const ScreenTransform &transform);
            void Render(const FlowchartEditor &editor, const ScreenTransform &transform,
                        int highlightedInput = -1, int highlightedOutput = -1,
                        bool hovered = false) const;
            // Call before Render, which covers everything but the outer edge.
            void DrawRunningOutline(sf::RenderTarget &target) const;

        private:
            // The pins along one edge, copied from the node's definition by UpdateLayout.
            struct PinRow
            {
                std::vector<std::string> labels{std::string{}}; // one entry per pin
                float spacing = 0.f;
            };

            PinRow inputs_;
            PinRow outputs_;
            float outputLabelHeight_ = 0.f;

            const PinRow &Row(PinSide side) const { return side == PinSide::Input ? inputs_ : outputs_; }
            std::string GetTitle(const FlowchartEditor &editor) const;
        };

        struct NodeEditorDefinition
        {
            std::string id;
            std::string paletteLabel;
            sf::Color color{120, 125, 135};
            // One label per pin, left to right. An empty list means no pins on that side.
            // Output labels are drawn unless "". Input labels aren't used yet.
            std::vector<std::string> inputs{std::string{}};
            std::vector<std::string> outputs{std::string{}};

            std::function<bool(const FlowchartNode &)> matches;
            std::function<std::string(const FlowchartNode &)> getDisplayName;
            std::function<std::unique_ptr<FlowchartNode>()> create;
            std::function<std::unique_ptr<FlowchartNode>(const FlowchartNode &)> clone;
        };

        // A declared variable, with the slot that edits its value in the side panel.
        struct EditorVariable
        {
            FlowchartVariable *variable = nullptr;
            ParamSlot value;
            sf::FloatRect card; // screen pixels
        };

        static void RegisterNodeDefinition(NodeEditorDefinition definition);
        static const std::vector<NodeEditorDefinition> &GetNodeDefinitions();

        void AddPanelTab(std::unique_ptr<FlowchartPanelTab> tab) { sidePanel.AddTab(std::move(tab)); }
        void OpenPopup(std::unique_ptr<FlowchartPopup> newPopup) { popup = std::move(newPopup); }

        std::vector<EditorVariable> &GetEditorVariables() { return editorVariables; }
        void OnVariableChanged() { routesDirty = true; } // pills show values, so nodes may resize
        // Starts dragging a variable; dropping it on a slot of the same type binds it.
        void BeginVariableDrag(const std::string &name, ValueType type);
        sf::RenderTarget *GetRenderTarget() const { return renderTarget; }
        // Returns why the variable was rejected, or "" once it has been added.
        std::string AddVariable(const std::string &name, ValueType type);

        // Starts dragging a new node; it is placed where the mouse button is released.
        void BeginNodeCreation(const NodeEditorDefinition &definition, sf::Vector2f screenPos);

        // One entry in the right-click menu.
        struct ContextAction
        {
            FlowchartTarget::Kind appliesTo = FlowchartTarget::Kind::None;
            std::string label;
            std::function<void(FlowchartEditor &, const FlowchartTarget &)> run;
        };

        static void RegisterContextAction(ContextAction action);

        // Editing operations, usable from context actions.
        void DeleteNode(int nodeIndex);
        void DeleteConnection(int connectionIndex);
        void DeleteBend(int connectionIndex, int bendIndex);
        void BeginNodeDuplicate(int nodeIndex, sf::Vector2f worldPos);
        // The node follows the mouse until left-clicked (right-click or Escape cancels).
        void BeginPlacement(std::unique_ptr<FlowchartNode> node);

        std::function<Human *(uint64_t)> findHuman;
        // Called once each time the editor closes. This is the only time edits are sent out.
        std::function<void(FlowchartChange)> onClose;

    private:
        struct Pin
        {
            int node = -1;
            int port = 0;
        };

        struct PendingConnection
        {
            Pin source; // an output pin
            std::vector<sf::Vector2f> bendPoints;
            bool draggedAwayFromPin = false;
        };

        struct ConnectionHit
        {
            int connectionIndex = -1;
            std::size_t userSegmentIndex = 0; // where a new bend would be inserted
        };

        ContextMenu contextMenu{defaultFont};
        FlowchartTarget hoverTarget; // what a right-click would hit
        FlowchartTarget menuTarget;  // what the open menu acts on
        const FlowchartTarget &HighlightedTarget() const { return contextMenu.IsOpen() ? menuTarget : hoverTarget; }
        std::unique_ptr<FlowchartNode> placingNode;
        std::optional<EditorNode> placingPreview;
        bool placeOnRelease = false; // dragged from the panel, rather than placed with a click
        FlowchartSidePanel sidePanel;

        struct VariableDrag
        {
            std::string name;
            ValueType type;
        };
        std::optional<VariableDrag> draggedVariable;
        std::vector<EditorVariable> editorVariables;

        void AddEditorVariable(FlowchartVariable &variable);
        void UpdateVariableDrag(InputState &inputState);
        bool PickUpBoundVariable(InputState &inputState); // drags a variable out of a node's slot
        void SetDropStates(std::optional<ValueType> type, const ParamSlot *hovered);
        void RefreshVariableLabels();
        std::unique_ptr<FlowchartPopup> popup;

        static std::vector<ContextAction> &GetContextActions();
        void OpenContextMenu(const FlowchartTarget &target, sf::Vector2f screenPos);
        FlowchartTarget FindTargetAt(sf::Vector2f worldPos);
        std::optional<ConnectionHit> FindConnectionAt(sf::Vector2f worldPos);
        void UpdatePlacement(double dt, InputState &inputState);
        void FinishPlacement();
        void ResetInteraction();
        void MarkEdited();
        FlowchartChange BuildFlowchartChange() const;
        bool IsDragging() const { return draggedNode || draggedBend || pendingConnection || sidePanel.IsResizing(); }

        bool routesDirty = false;
        uint64_t targetHumanId = 0;
        Flowchart workingFlowchart;
        std::vector<EditorNode> editorNodes;
        std::vector<RoutedConnection> routedConnections;

        FlowchartNode *draggedNode = nullptr;
        sf::Vector2f dragOffset{0.f, 0.f};

        std::optional<FlowchartTarget> draggedBend; // always of kind Bend
        std::optional<PendingConnection> pendingConnection;
        std::optional<Pin> hoveredInputPin;
        std::optional<Pin> hoveredOutputPin;

        Camera camera;
        sf::RenderTarget *renderTarget = nullptr;

        static std::vector<NodeEditorDefinition> &MutableNodeDefinitions();
        const NodeEditorDefinition *FindNodeDefinition(const FlowchartNode &node) const;
        const std::vector<std::string> &GetPinLabels(const FlowchartNode &node, PinSide side) const;
        sf::Color GetNodeColor(const FlowchartNode &node) const;

        ScreenTransform ComputeScreenTransform() const;
        sf::Vector2f ScreenToWorld(sf::Vector2i screenPos);
        void SyncNodeLayouts();
        void LayoutNodes(const ScreenTransform &transform);
        void EnsureRoutesUpdated();
        void SeparateOverlappingRoutes();

        int FindNodeIndexAt(sf::Vector2f worldPos) const;
        std::optional<Pin> FindPinAt(PinSide side, sf::Vector2f worldPos) const;
        void UpdateHoverStates(sf::Vector2f mouseWorldPos);

        RoutedConnection BuildRoutedConnection(sf::Vector2f startPin,
                                               const std::vector<sf::Vector2f> &userBends,
                                               sf::Vector2f endPoint,
                                               bool endIsInputPin) const;
        void CommitConnection(Pin source, Pin destination, std::vector<sf::Vector2f> bendPoints);

        void UpdateConnectionCreation(InputState &inputState, bool &mouseCaptured);
        void UpdateNodeDrag(InputState &inputState, bool &mouseCaptured);
        void UpdateBendDrag(InputState &inputState, bool &mouseCaptured);
        void FinishBendDrag();

        void DrawGrid(const ScreenTransform &transform);
        void DrawRoutedConnection(const RoutedConnection &routed, sf::Color color, float thickness,
                                  bool drawBendHandles = true) const;
        void DrawHoveredBend() const;
        void DrawNodeHalo(const EditorNode &editorNode, float inset) const;
        void DrawConnections(sf::Vector2f mouseScreenPos, const Flowchart *live) const;

    public:
        bool ViolatesNodeSpacing(const FlowchartNode *ignoreNode,
                                 sf::Vector2f candidatePos,
                                 sf::Vector2f boundsOffset,
                                 sf::Vector2f nodeSize) const;
        explicit FlowchartEditor(sf::RenderTarget *renderTarget);
        ~FlowchartEditor();

        void OpenForHuman(Human *human);
        void Hide(); // closes the editor, calling onClose if it was open
        // Returns true when the editor captured keyboard or mouse input.
        bool Update(double dt, InputState &inputState);
        void Render(InputState &inputState);

        ParamSlot *FindSlotAt(sf::Vector2f worldPos, std::optional<ValueType> requiredType = std::nullopt);
        const ParamSlot *FindSlotAt(sf::Vector2f worldPos, std::optional<ValueType> requiredType = std::nullopt) const;
    };
}