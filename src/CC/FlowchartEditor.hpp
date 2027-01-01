#pragma once

#include "../PCH.hpp"
#include "Camera.hpp"
#include "../Input/Input.hpp"
#include "Serializer.hpp"
#include "Flowchart.hpp"
#include "FlowchartStartNode.hpp"
#include "FlowchartAction.hpp"
#include "Human.hpp"
#include "InputBundle.hpp"

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <variant>
#include <vector>
#include "TextInput.hpp"
#include "../DefaultFont.hpp"
#include "Checkbox.hpp"
#include "Dropdown.hpp"
#include "ContextMenu.hpp"
#include "FlowchartTarget.hpp"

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

            void SetDropHighlighted(bool highlighted) { dropHighlighted_ = highlighted; }
            bool IsDropHighlighted() const { return dropHighlighted_; }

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
            bool dropHighlighted_ = false;

            std::string *GetBoundVarNamePtr() const;
            void SyncFromTarget();
            void WriteIntToTarget(int value);
            void WriteBoolToTarget(bool value);
        };

        struct EditorNode
        {
            FlowchartNode *node = nullptr;
            sf::FloatRect bounds;
            std::vector<ParamSlot> paramSlots;

            // Pins, copied from the node's definition by UpdateLayout.
            bool hasInput = true;
            std::vector<std::string> outputLabels{std::string{}}; // one entry per output
            float outputSpacing = 0.f;
            float outputLabelHeight = 0.f;

            explicit EditorNode(FlowchartNode *node) : node(node) {}

            sf::Vector2f GetInputPinPosition() const;
            sf::Vector2f GetOutputPinPosition(int port) const;
            int GetOutputCount() const { return static_cast<int>(outputLabels.size()); }
            bool IsInputPinHit(sf::Vector2f worldPos, float radius) const;
            int FindOutputPinAt(sf::Vector2f worldPos, float radius) const; // port, or -1

            ParamSlot *FindSlotAt(sf::Vector2f worldPos, std::optional<ValueType> requiredType = std::nullopt);
            const ParamSlot *FindSlotAt(sf::Vector2f worldPos, std::optional<ValueType> requiredType = std::nullopt) const;

            void RebuildSlots();
            bool SyncWithNode();
            void UpdateLayout(const FlowchartEditor &editor, const ScreenTransform &transform);
            void Render(const FlowchartEditor &editor, const ScreenTransform &transform,
                        bool highlightInputPin = false, int highlightOutputPort = -1,
                        bool hovered = false) const;
            // Call before Render, which covers everything but the outer edge.
            void DrawRunningOutline(sf::RenderTarget &target) const;
        };

        struct NodeEditorDefinition
        {
            std::string id;
            std::string paletteLabel;
            sf::Color color{120, 125, 135};
            bool hasInput = true;
            // One label per output, left to right. "" draws no label; an empty list means no outputs.
            std::vector<std::string> outputs{std::string{}};

            std::function<bool(const FlowchartNode &)> matches;
            std::function<std::string(const FlowchartNode &)> getDisplayName;
            std::function<std::unique_ptr<FlowchartNode>()> create;
            std::function<std::unique_ptr<FlowchartNode>(const FlowchartNode &)> clone;
        };

        static void RegisterNodeDefinition(NodeEditorDefinition definition);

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

    private:
        struct OutputPin
        {
            int node = -1;
            int port = 0;
        };

        struct PendingConnection
        {
            int outputNodeIndex = -1;
            int outputPort = 0;
            std::vector<sf::Vector2f> bendPoints;
            RoutedConnection routed;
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

        static std::vector<ContextAction> &GetContextActions();
        void OpenContextMenu(const FlowchartTarget &target, sf::Vector2f screenPos);
        FlowchartTarget FindTargetAt(sf::Vector2f worldPos);
        std::optional<ConnectionHit> FindConnectionAt(sf::Vector2f worldPos);
        void UpdatePlacement(double dt, InputState &inputState);
        void FinishPlacement();
        void ResetInteraction();
        void MarkEdited();

        bool flowchartDirty = false;
        bool routesDirty = false;
        uint64_t targetHumanId = 0;
        Flowchart workingFlowchart;
        std::vector<EditorNode> editorNodes;
        std::vector<RoutedConnection> routedConnections;

        FlowchartNode *draggedNode = nullptr;
        sf::Vector2f dragOffset{0.f, 0.f};

        std::optional<PendingConnection> pendingConnection;
        std::optional<int> hoveredInputNodeIndex;
        std::optional<OutputPin> hoveredOutputPin;

        Camera camera;
        sf::RenderTarget *renderTarget = nullptr;

        static std::vector<NodeEditorDefinition> &GetNodeDefinitions();
        const NodeEditorDefinition *FindNodeDefinition(const FlowchartNode &node) const;
        sf::Color GetNodeColor(const FlowchartNode &node) const;

        ScreenTransform ComputeScreenTransform() const;
        sf::Vector2f ScreenToWorld(sf::Vector2i screenPos);
        void SyncNodeLayouts();
        void EnsureRoutesUpdated();
        void SeparateOverlappingRoutes();

        int FindNodeIndexAt(sf::Vector2f worldPos) const;
        int FindInputPinNodeAt(sf::Vector2f worldPos) const;
        std::optional<OutputPin> FindOutputPinAt(sf::Vector2f worldPos) const;
        void UpdateHoverStates(sf::Vector2f mouseWorldPos);

        RoutedConnection BuildRoutedConnection(sf::Vector2f startPin,
                                               const std::vector<sf::Vector2f> &userBends,
                                               sf::Vector2f endPoint,
                                               bool endIsInputPin) const;
        void CommitConnection(int outputNodeIndex, int outputPort, int inputNodeIndex, std::vector<sf::Vector2f> bendPoints);

        void UpdateConnectionCreation(InputState &inputState, bool &mouseCaptured);
        void UpdateNodeDrag(InputState &inputState, bool &mouseCaptured);
        void UpdateConnectionClick(InputState &inputState, bool &mouseCaptured);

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
        void Hide();
        // Returns true when the editor captured keyboard or mouse input.
        bool Update(double dt, InputState &inputState);
        void Render(InputState &inputState);

        ParamSlot *FindSlotAt(sf::Vector2f worldPos, std::optional<ValueType> requiredType = std::nullopt);
        const ParamSlot *FindSlotAt(sf::Vector2f worldPos, std::optional<ValueType> requiredType = std::nullopt) const;

        bool ConsumeFlowchartDirty();
        FlowchartChange BuildFlowchartChange() const;
    };
}