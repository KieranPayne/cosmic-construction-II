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

namespace cc
{
    class FlowchartEditor
    {
    private:
        enum class EditMode : int
        {
            ADD = 0,
            REMOVE,
            MOVE,
            EDIT
        };

        static constexpr float NODE_RADIUS = 20.f;
        static constexpr float CONNECTION_THICKNESS = 3.f;

        EditMode editMode = EditMode::ADD;
        bool moving = false;
        bool flowchartDirty = false;
        sf::Vector2f moveMouseStartPos;
        sf::Vector2f moveNodeStartPos;
        int moveIndex = -1;
        int connectionStartIndex = -1;

        int selectedNodeIndex = -1;
        int selectedConnectionIndex = -1;
        bool selectionChanged = false;

        bool placingNode = false;
        bool newNodeJustOpened = false;
        std::unique_ptr<FlowchartNode> pendingNode;

        sf::Font font;
        bool fontLoaded = false;

        uint64_t targetHumanId = 0;
        Flowchart workingFlowchart;

        Camera camera;
        sf::RenderTarget *renderTarget = nullptr;

        int HoveringNodeIndex(InputState &inputState);
        int HoveringConnectionIndex(InputState &inputState);
        bool HasReverseConnection(int index) const;
        sf::Vector2f ConnectionOffsetVector(const FlowchartNode &startNode, const FlowchartNode &endNode) const;

        void DrawSelectionEditor();
        void DrawNewNodeEditor();
        void DrawNodeFields(FlowchartNode *node);
        void DrawNodeLabel(const FlowchartNode &node);
        void DrawNodeCircle(const FlowchartNode &node);
        void DrawConnectionArrow(const FlowchartConnection &conn, bool offsetLine, bool highlight);

        std::string GetNodeDisplayName(const FlowchartNode &node) const;
        sf::Color GetNodeColor(const FlowchartNode &node) const;

        void RemoveNodeAt(int index);
        void RemoveConnectionAt(int index);

    public:
        FlowchartEditor(sf::RenderTarget *renderTarget);

        void OpenForHuman(Human *human);
        void Update(double dt, InputState &inputState);
        void Render(InputState &inputState);

        bool ConsumeFlowchartDirty();
        FlowchartChange BuildFlowchartChange() const;
    };
}