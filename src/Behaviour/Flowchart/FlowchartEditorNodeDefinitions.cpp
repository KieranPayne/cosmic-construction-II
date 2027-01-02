#include "FlowchartEditorInternal.hpp"

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace cc
{
    using namespace flowchart_editor_detail;

    namespace
    {
        template <typename TNode>
        auto *GetAction(TNode &node, ActionType type)
        {
            using Action = std::conditional_t<std::is_const_v<TNode>, const FlowchartAction, FlowchartAction>;
            if (node.type != FlowchartNodeType::ACTION)
                return static_cast<Action *>(nullptr);

            auto &action = static_cast<Action &>(node);
            return action.actionType == type ? &action : static_cast<Action *>(nullptr);
        }

        std::unique_ptr<FlowchartNode> CloneActionNode(const FlowchartNode &source)
        {
            const auto &sourceAction = static_cast<const FlowchartAction &>(source);
            auto copy = std::make_unique<FlowchartAction>();
            copy->type = source.type;
            copy->actionType = sourceAction.actionType;
            copy->actionParams = sourceAction.actionParams;
            copy->name = source.name;
            copy->parameters = source.parameters;
            copy->position = source.position;
            return copy;
        }

        template <typename TParams>
        Definition MakeActionDefinition(std::string id, std::string displayName, ActionType actionType, sf::Color color,
                                        TParams defaultParams, std::string nodeName = {})
        {
            Definition definition;
            definition.id = std::move(id);
            definition.paletteLabel = displayName;
            definition.color = color;
            definition.matches = [actionType](const FlowchartNode &node)
            { return GetAction(node, actionType) != nullptr; };
            definition.getDisplayName = [displayName](const FlowchartNode &)
            { return displayName; };
            definition.create = [actionType, defaultParams, nodeName]()
            {
                auto node = std::make_unique<FlowchartAction>();
                node->SetAction(actionType, defaultParams);
                if (!nodeName.empty())
                    node->name = nodeName;
                return node;
            };
            definition.clone = CloneActionNode;
            return definition;
        }

        // "Walk to Pos" and "Walk to Tile" are the same action with a different kind of goal.
        Definition MakePathfindDefinition(std::string id, std::string displayName, bool goalIsPosition)
        {
            ActionPathfindParams params;
            params.goalIsPosition = goalIsPosition;

            Definition definition = MakeActionDefinition(std::move(id), displayName, ActionType::PATHFIND,
                                                         sf::Color(66, 133, 214), params, displayName);
            definition.matches = [goalIsPosition](const FlowchartNode &node)
            {
                const auto *action = GetAction(node, ActionType::PATHFIND);
                const auto *pathfind = action ? std::get_if<ActionPathfindParams>(&action->actionParams) : nullptr;
                return pathfind && pathfind->goalIsPosition.literal == goalIsPosition;
            };
            return definition;
        }

        std::vector<Definition> CreateBuiltInNodeDefinitions()
        {
            std::vector<Definition> definitions;

            Definition start;
            start.id = "start";
            start.paletteLabel = "Start";
            start.color = sf::Color(56, 168, 86);
            start.inputs.clear();
            start.matches = [](const FlowchartNode &node)
            { return node.type == FlowchartNodeType::START; };
            start.getDisplayName = [](const FlowchartNode &)
            { return std::string("Start"); };
            start.create = []()
            {
                auto node = std::make_unique<FlowchartStartNode>();
                node->name = "Start";
                return node;
            };
            start.clone = [](const FlowchartNode &source) -> std::unique_ptr<FlowchartNode>
            {
                auto copy = std::make_unique<FlowchartStartNode>();
                copy->type = source.type;
                copy->name = source.name;
                copy->parameters = source.parameters;
                copy->position = source.position;
                return copy;
            };
            definitions.push_back(std::move(start));

            definitions.push_back(MakeActionDefinition<ActionDestroyTileParams>(
                "destroy_tile", "Destroy Tile", ActionType::DESTROY_TILE, sf::Color(214, 78, 68),
                ActionDestroyTileParams{}));

            definitions.push_back(MakePathfindDefinition("walk_to_pos", "Walk to Pos", true));
            definitions.push_back(MakePathfindDefinition("walk_to_tile", "Walk to Tile", false));

            definitions.push_back(MakeActionDefinition<ActionPickUpItemParams>(
                "pick_up_item", "Pick Up Item", ActionType::PICK_UP_ITEM, sf::Color(214, 152, 46),
                ActionPickUpItemParams{}, "Pick Up Item"));

            definitions.push_back(MakeActionDefinition<ActionWaitParams>(
                "wait", "Wait", ActionType::WAIT, sf::Color(142, 92, 206),
                ActionWaitParams{.ticks = 60}));

            return definitions;
        }
    }

    // -------------------------------------------------------------------------
    // Node Definitions
    // -------------------------------------------------------------------------

    const std::vector<FlowchartEditor::NodeEditorDefinition> &FlowchartEditor::GetNodeDefinitions()
    {
        return MutableNodeDefinitions();
    }

    std::vector<FlowchartEditor::NodeEditorDefinition> &FlowchartEditor::MutableNodeDefinitions()
    {
        static std::vector<NodeEditorDefinition> definitions = CreateBuiltInNodeDefinitions();
        return definitions;
    }

    void FlowchartEditor::RegisterNodeDefinition(NodeEditorDefinition definition)
    {
        if (definition.id.empty() || !definition.matches || !definition.create || !definition.clone)
            throw std::invalid_argument("A node editor definition needs an id, matches, create and clone callbacks.");

        auto &definitions = MutableNodeDefinitions();
        const bool duplicate =
            std::any_of(definitions.begin(), definitions.end(),
                        [&definition](const NodeEditorDefinition &existing)
                        { return existing.id == definition.id; });
        if (duplicate)
            throw std::invalid_argument("A node editor definition with this id is already registered.");

        definitions.push_back(std::move(definition));
    }

    const FlowchartEditor::NodeEditorDefinition *FlowchartEditor::FindNodeDefinition(const FlowchartNode &node) const
    {
        const auto &definitions = GetNodeDefinitions();
        const auto it =
            std::find_if(definitions.rbegin(), definitions.rend(),
                         [&node](const NodeEditorDefinition &definition)
                         { return definition.matches(node); });
        return it == definitions.rend() ? nullptr : &*it;
    }

    const std::vector<std::string> &FlowchartEditor::GetPinLabels(const FlowchartNode &node, PinSide side) const
    {
        static const std::vector<std::string> singleUnlabelled{std::string{}};

        const auto *definition = FindNodeDefinition(node);
        if (!definition)
            return singleUnlabelled;
        return side == PinSide::Input ? definition->inputs : definition->outputs;
    }

    sf::Color FlowchartEditor::GetNodeColor(const FlowchartNode &node) const
    {
        const auto *definition = FindNodeDefinition(node);
        return definition ? definition->color : sf::Color(120, 125, 135);
    }
}