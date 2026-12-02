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

#include <functional>
#include <string>
#include <vector>

namespace cc
{
    class FlowchartEditor
    {
    public:
        // A node's editor definition describes everything the editor needs to know
        // about that node. Registering a definition is the extension point for new
        // node types; the workspace interaction and rendering code stays generic.
        enum class ParamKind
        {
            INT,
            BOOL,
            DIRECTION
        };

        struct NodeParamWidget
        {
            int fieldId = 0;
            ParamKind kind = ParamKind::INT;
            std::string label;
            sf::FloatRect localBox;
            sf::Vector2f labelLocalPos;
            bool allowNegative = false;
        };

        struct NodeLayout
        {
            sf::Vector2f size{120.f, 38.f};
            std::vector<NodeParamWidget> widgets;
        };

        struct NodeEditorDefinition
        {
            // id must be unique. An empty paletteLabel hides the node from the palette.
            std::string id;
            std::string paletteLabel;
            sf::Color color{120, 125, 135};

            std::function<bool(const FlowchartNode &)> matches;
            std::function<std::string(const FlowchartNode &)> getDisplayName;
            std::function<std::unique_ptr<FlowchartNode>()> create;
            std::function<std::unique_ptr<FlowchartNode>(const FlowchartNode &)> clone;
            std::function<NodeLayout(const FlowchartNode &)> buildLayout;

            std::function<std::string(const FlowchartNode &, int)> getParamText;
            std::function<void(FlowchartNode &, int, int)> setIntParam;
            std::function<void(FlowchartNode &, int, bool)> setBoolParam;
            std::function<void(FlowchartNode &, int, int)> setDirectionParam;
            std::function<int(const FlowchartNode &, int)> getDirectionParam;
        };

        // Register before creating/using editors. Every definition must provide a
        // unique id, match predicate, factory and clone function. Parameter and
        // layout callbacks are optional for nodes without editable parameters.
        static void RegisterNodeDefinition(NodeEditorDefinition definition);

    private:
        static constexpr float CONNECTION_THICKNESS = 3.f;
        static constexpr float PIN_RADIUS = 6.f;
        static constexpr float PIN_HIT_RADIUS = 10.f;
        static constexpr float BEND_HANDLE_RADIUS = 5.f;
        static constexpr float BEND_HIT_RADIUS = 9.f;
        static constexpr float CONNECTION_HIT_RADIUS = 7.f;

        bool flowchartDirty = false;

        // Node dragging in workspace
        bool movingNode = false;
        int moveIndex = -1;
        sf::Vector2f moveMouseStartPos;
        sf::Vector2f moveNodeStartPos;

        // Palette drag-and-drop
        bool draggingPaletteNode = false;
        std::unique_ptr<FlowchartNode> pendingNode;
        sf::FloatRect paletteWindowRect;

        // Connection creation & bend editing
        int connectionStartIndex = -1;
        std::vector<sf::Vector2f> activeBendPoints;
        sf::Vector2f connectionPressWorldPos;
        bool connectionMovedSincePress = false;

        bool draggingBend = false;
        int draggingBendConnIndex = -1;
        int draggingBendPointIndex = -1;

        // Inline parameter editing
        int activeParamNodeIndex = -1;
        int activeParamFieldId = -1;
        std::string activeParamText;
        double cursorBlinkTimer = 0.0;

        // Right-click context menu
        bool openContextMenu = false;
        int contextNodeIndex = -1;
        int contextConnectionIndex = -1;
        int contextBendIndex = -1;

        sf::Font font;
        bool fontLoaded = false;

        uint64_t targetHumanId = 0;
        Flowchart workingFlowchart;

        Camera camera;
        sf::RenderTarget *renderTarget = nullptr;

        static std::vector<NodeEditorDefinition> &GetNodeDefinitions();
        const NodeEditorDefinition *FindNodeDefinition(const FlowchartNode &node) const;
        std::unique_ptr<FlowchartNode> CreatePaletteNode(const NodeEditorDefinition &definition) const;
        std::unique_ptr<FlowchartNode> CloneNode(const FlowchartNode &source) const;

        // Node layout and geometry
        NodeLayout BuildNodeLayout(const FlowchartNode &node) const;
        sf::Vector2f GetNodeSize(const FlowchartNode &node) const;
        sf::FloatRect GetNodeBounds(const FlowchartNode &node) const;
        sf::Vector2f GetTopPinPos(const FlowchartNode &node) const;
        sf::Vector2f GetBottomPinPos(const FlowchartNode &node) const;
        std::vector<sf::Vector2f> GetConnectionPoints(const FlowchartConnection &conn) const;
        sf::Vector2f GetConstrainedPoint(sf::Vector2f anchor, sf::Vector2f target, bool lockStraight) const;

        // Hit-testing
        int HoveringTopPinNodeIndex(sf::Vector2f worldPos) const;
        int HoveringBottomPinNodeIndex(sf::Vector2f worldPos) const;
        int HoveringNodeIndex(sf::Vector2f worldPos) const;
        bool HitTestParamWidget(sf::Vector2f worldPos, int &outNodeIndex, NodeParamWidget &outWidget) const;
        bool HitTestBendPoint(sf::Vector2f worldPos, int &outConnIndex, int &outBendIndex) const;
        int HoveringConnectionIndex(
            sf::Vector2f worldPos,
            int *outSegmentIndex = nullptr,
            sf::Vector2f *outClosestPoint = nullptr) const;

        // Generic parameter access through the matched node definition
        std::string GetParamDisplayText(const FlowchartNode &node, int fieldId) const;
        void ApplyParamIntValue(FlowchartNode &node, int fieldId, int value) const;
        void ApplyParamBoolValue(FlowchartNode &node, int fieldId, bool value) const;
        void ApplyParamDirectionValue(FlowchartNode &node, int fieldId, int direction) const;
        int GetParamDirectionValue(const FlowchartNode &node, int fieldId) const;
        void BeginParamEdit(int nodeIndex, const NodeParamWidget &widget);
        void HandleActiveParamTyping(double dt);
        void ClearActiveParamEdit();

        // Workspace interaction phases
        bool UpdatePaletteDrag(sf::Vector2f worldMouse, sf::Vector2f screenMouse);
        bool HandleRightClick(sf::Vector2f worldMouse);
        bool UpdateConnectionCreation(InputState &inputState, sf::Vector2f worldMouse, bool shiftHeld);
        bool UpdateNodeDragging(InputState &inputState, sf::Vector2f worldMouse);
        bool UpdateBendDragging(InputState &inputState, sf::Vector2f worldMouse, bool shiftHeld);
        void HandleWorkspaceLeftClick(sf::Vector2f worldMouse);
        void CompleteConnection(int targetNodeIndex, bool shiftHeld, sf::Vector2f currentAnchor);
        void CancelConnectionCreation();

        // UI and rendering
        void DrawNodePalettePanel(InputState &inputState);
        void DrawContextMenu();
        void DrawWorldText(
            const std::string &str,
            sf::Vector2f worldPos,
            float worldTextSize,
            sf::Color color,
            bool centerX,
            bool centerY);
        void DrawThickSegment(sf::Vector2f a, sf::Vector2f b, sf::Color color, float thickness);
        void DrawNode(const FlowchartNode &node, int nodeIndex, bool hovered, int hoveredTopPinNode, int hoveredBottomPinNode);
        void DrawConnection(const FlowchartConnection &conn, int connIndex, bool hovered, int hoveredBendIndex);

        std::string GetNodeDisplayName(const FlowchartNode &node) const;
        sf::Color GetNodeColor(const FlowchartNode &node) const;

        void DuplicateNodeAt(int index);
        void RemoveNodeAt(int index);
        void RemoveConnectionAt(int index);

    public:
        explicit FlowchartEditor(sf::RenderTarget *renderTarget);

        void OpenForHuman(Human *human);
        void Update(double dt, InputState &inputState);
        void Render(InputState &inputState);

        bool ConsumeFlowchartDirty();
        FlowchartChange BuildFlowchartChange() const;
    };
}
