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
#include "TextInput.hpp"
#include "../DefaultFont.hpp"
#include "Checkbox.hpp"
namespace cc
{
    class FlowchartEditor
    {
    public:
        enum class ValueType
        {
            INT,
            BOOL,
            DIRECTION
        };
        struct ScreenTransform; // Forward-declare above ParamSlot (or move ScreenTransform above ParamSlot)
        struct ParamSlot
        {
            std::string label;
            ValueType valueType = ValueType::INT;
            sf::FloatRect bounds;
            TextInput input;
            Checkbox checkbox;

            explicit ParamSlot(std::string label = "", ValueType type = ValueType::INT);
            void Render(FlowchartEditor &editor, const ScreenTransform &transform);
        };

        struct EditorNode
        {
            FlowchartNode *node = nullptr;
            std::vector<ParamSlot> paramSlots;

            explicit EditorNode(FlowchartNode *node) : node(node) {}
            void Render(FlowchartEditor &editor, const ScreenTransform &transform);
        };

        struct NodeEditorDefinition
        {
            std::string id;
            std::string paletteLabel;
            sf::Color color{120, 125, 135};

            std::function<bool(const FlowchartNode &)> matches;
            std::function<std::string(const FlowchartNode &)> getDisplayName;
            std::function<std::unique_ptr<FlowchartNode>()> create;
            std::function<std::unique_ptr<FlowchartNode>(const FlowchartNode &)> clone;
            std::function<std::vector<ParamSlot>(const FlowchartNode &)> buildSlots;
        };

        static void RegisterNodeDefinition(NodeEditorDefinition definition);

        struct ScreenTransform
        {
            sf::Vector2f vpPos{0.f, 0.f};
            sf::Vector2f vpSize{0.f, 0.f};
            sf::Vector2f viewCenter{0.f, 0.f};
            float scaleX = 1.f;
            float scaleY = 1.f;
            float zoom = 1.f;
        };

    private:
        bool flowchartDirty = false;
        uint64_t targetHumanId = 0;
        Flowchart workingFlowchart;
        std::vector<EditorNode> editorNodes;

        Camera camera;
        sf::RenderTarget *renderTarget = nullptr;

        static std::vector<NodeEditorDefinition> &GetNodeDefinitions();
        const NodeEditorDefinition *FindNodeDefinition(const FlowchartNode &node) const;
        sf::Color GetNodeColor(const FlowchartNode &node) const;

        ScreenTransform ComputeScreenTransform() const;
        void DrawGrid(const ScreenTransform &transform);

    public:
        explicit FlowchartEditor(sf::RenderTarget *renderTarget);
        ~FlowchartEditor();

        void OpenForHuman(Human *human);
        void Hide();
        // returns a bool saying whether the input has been captured
        bool Update(double dt, InputState &inputState);
        void Render(InputState &inputState);

        bool ConsumeFlowchartDirty();
        FlowchartChange BuildFlowchartChange() const;
    };
}