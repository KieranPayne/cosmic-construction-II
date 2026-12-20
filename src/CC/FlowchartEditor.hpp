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
#include <optional>
#include <string>
#include <variant>
#include <vector>
#include "TextInput.hpp"
#include "../DefaultFont.hpp"
#include "Checkbox.hpp"
#include "Dropdown.hpp"

namespace cc
{
    class FlowchartEditor
    {
    public:
        enum class ValueType
        {
            INT,
            BOOL,
            DIRECTION,
            COORDINATE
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
            // Foundation for Scratch-style variable/reporter pills docked into a slot.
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
            static ParamSlot Coordinate(std::string label = "", sf::Vector2i initial = {0, 0});

            bool IsComposite() const { return !subSlots.empty(); }
            bool HasBoundValue() const { return binding.kind != Binding::Kind::Literal; }
            void ClearBinding()
            {
                binding = Binding{};
                MarkDirty();
            }

            void MarkDirty() { dirty_ = true; }
            bool ConsumeDirty();

            void SetDropHighlighted(bool highlighted) { dropHighlighted_ = highlighted; }
            bool IsDropHighlighted() const { return dropHighlighted_; }

            // Typed value accessors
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

            sf::Vector2f screenPos_{0.f, 0.f};
            sf::Vector2f labelScreenPos_{0.f, 0.f};
            bool dirty_ = false;
            bool dropHighlighted_ = false;
        };

        struct EditorNode
        {
            FlowchartNode *node = nullptr;
            sf::FloatRect bounds;
            std::vector<ParamSlot> paramSlots;

            explicit EditorNode(FlowchartNode *node) : node(node) {}

            ParamSlot *FindSlotAt(sf::Vector2f worldPos, std::optional<ValueType> requiredType = std::nullopt);
            const ParamSlot *FindSlotAt(sf::Vector2f worldPos, std::optional<ValueType> requiredType = std::nullopt) const;

            bool SyncWithNode(const FlowchartEditor &editor);
            void UpdateLayout(const FlowchartEditor &editor, const ScreenTransform &transform);
            void Render(const FlowchartEditor &editor, const ScreenTransform &transform) const;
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
            std::function<void(FlowchartNode &, const std::vector<ParamSlot> &)> applySlots;
        };

        static void RegisterNodeDefinition(NodeEditorDefinition definition);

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
        void SyncNodeLayouts();
        void DrawGrid(const ScreenTransform &transform);

    public:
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