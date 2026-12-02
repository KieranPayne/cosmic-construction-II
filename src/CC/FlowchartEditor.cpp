#include "FlowchartEditor.hpp"
#include "Utils.hpp"

#include <stdexcept>

namespace cc
{
    namespace
    {
        using Editor = FlowchartEditor;
        using Definition = Editor::NodeEditorDefinition;
        using Layout = Editor::NodeLayout;
        using Widget = Editor::NodeParamWidget;
        using ParamKind = Editor::ParamKind;

        constexpr float NODE_PAD_X = 12.f;
        constexpr float NODE_PAD_TOP = 8.f;
        constexpr float NODE_PAD_BOTTOM = 10.f;
        constexpr float NODE_HEADER_HEIGHT = 22.f;
        constexpr float PARAM_ROW_HEIGHT = 22.f;
        constexpr float PARAM_ROW_GAP = 5.f;
        constexpr float PARAM_BOX_HEIGHT = 18.f;

        sf::Color Lighten(sf::Color color, uint8_t amount)
        {
            color.r = static_cast<uint8_t>(std::min(255, color.r + amount));
            color.g = static_cast<uint8_t>(std::min(255, color.g + amount));
            color.b = static_cast<uint8_t>(std::min(255, color.b + amount));
            return color;
        }

        ImVec4 ToImVec4(sf::Color color)
        {
            constexpr float channelScale = 1.f / 255.f;
            return ImVec4(
                color.r * channelScale,
                color.g * channelScale,
                color.b * channelScale,
                color.a * channelScale);
        }

        Widget MakeRightAlignedWidget(
            int fieldId,
            ParamKind kind,
            std::string label,
            float nodeWidth,
            float rowCenterY,
            float boxWidth,
            bool allowNegative = false)
        {
            const float halfWidth = nodeWidth * 0.5f;

            Widget widget;
            widget.fieldId = fieldId;
            widget.kind = kind;
            widget.label = std::move(label);
            widget.labelLocalPos = {-halfWidth + NODE_PAD_X, rowCenterY};
            widget.localBox = sf::FloatRect(
                {halfWidth - NODE_PAD_X - boxWidth, rowCenterY - PARAM_BOX_HEIGHT * 0.5f},
                {boxWidth, PARAM_BOX_HEIGHT});
            widget.allowNegative = allowNegative;
            return widget;
        }

        float GetParamRowCenterY(float nodeHeight, int rowIndex)
        {
            const float firstRowTop = -nodeHeight * 0.5f + NODE_PAD_TOP + NODE_HEADER_HEIGHT + 4.f;
            return firstRowTop + rowIndex * (PARAM_ROW_HEIGHT + PARAM_ROW_GAP) + PARAM_ROW_HEIGHT * 0.5f;
        }

        Layout MakeSingleRowLayout(
            float nodeWidth,
            int fieldId,
            ParamKind kind,
            const std::string &label,
            float boxWidth)
        {
            Layout layout;
            layout.size = {
                nodeWidth,
                NODE_PAD_TOP + NODE_HEADER_HEIGHT + 4.f + PARAM_ROW_HEIGHT + NODE_PAD_BOTTOM};
            layout.widgets.push_back(MakeRightAlignedWidget(
                fieldId,
                kind,
                label,
                nodeWidth,
                GetParamRowCenterY(layout.size.y, 0),
                boxWidth));
            return layout;
        }

        Layout MakeMultiRowLayout(float nodeWidth, int rowCount)
        {
            Layout layout;
            layout.size = {
                nodeWidth,
                NODE_PAD_TOP + NODE_HEADER_HEIGHT + 4.f +
                    PARAM_ROW_HEIGHT * rowCount + PARAM_ROW_GAP * (rowCount - 1) + NODE_PAD_BOTTOM};
            return layout;
        }

        const FlowchartAction *GetAction(const FlowchartNode &node, ActionType type)
        {
            if (node.type != FlowchartNodeType::ACTION)
                return nullptr;

            const auto &action = static_cast<const FlowchartAction &>(node);
            return action.actionType == type ? &action : nullptr;
        }

        FlowchartAction *GetAction(FlowchartNode &node, ActionType type)
        {
            if (node.type != FlowchartNodeType::ACTION)
                return nullptr;

            auto &action = static_cast<FlowchartAction &>(node);
            return action.actionType == type ? &action : nullptr;
        }

        template <typename TParams>
        const TParams *GetActionParams(const FlowchartNode &node, ActionType type)
        {
            const auto *action = GetAction(node, type);
            return action ? std::get_if<TParams>(&action->actionParams) : nullptr;
        }

        template <typename TParams>
        TParams *GetActionParams(FlowchartNode &node, ActionType type)
        {
            auto *action = GetAction(node, type);
            return action ? std::get_if<TParams>(&action->actionParams) : nullptr;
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
        Definition MakeActionDefinition(
            std::string id,
            std::string displayName,
            ActionType actionType,
            sf::Color color,
            TParams defaultParams,
            std::function<Layout(const FlowchartNode &)> buildLayout,
            std::function<std::string(const TParams &, int)> getParamText,
            std::function<void(TParams &, int, int)> setIntParam = {},
            std::function<void(TParams &, int, bool)> setBoolParam = {},
            std::function<void(TParams &, int, int)> setDirectionParam = {},
            std::function<int(const TParams &, int)> getDirectionParam = {},
            std::string nodeName = {})
        {
            Definition definition;
            definition.id = std::move(id);
            definition.paletteLabel = displayName;
            definition.color = color;
            definition.matches = [actionType](const FlowchartNode &node)
            {
                return GetAction(node, actionType) != nullptr;
            };
            definition.getDisplayName = [displayName](const FlowchartNode &)
            {
                return displayName;
            };
            definition.create = [actionType, defaultParams, nodeName]()
            {
                auto node = std::make_unique<FlowchartAction>();
                node->SetAction(actionType, defaultParams);
                if (!nodeName.empty())
                    node->name = nodeName;
                return node;
            };
            definition.clone = CloneActionNode;
            definition.buildLayout = std::move(buildLayout);

            definition.getParamText = [actionType, getParamText](const FlowchartNode &node, int fieldId)
            {
                const auto *params = GetActionParams<TParams>(node, actionType);
                return params && getParamText ? getParamText(*params, fieldId) : std::string{};
            };

            if (setIntParam)
            {
                definition.setIntParam = [actionType, setIntParam](FlowchartNode &node, int fieldId, int value)
                {
                    if (auto *params = GetActionParams<TParams>(node, actionType))
                        setIntParam(*params, fieldId, value);
                };
            }

            if (setBoolParam)
            {
                definition.setBoolParam = [actionType, setBoolParam](FlowchartNode &node, int fieldId, bool value)
                {
                    if (auto *params = GetActionParams<TParams>(node, actionType))
                        setBoolParam(*params, fieldId, value);
                };
            }

            if (setDirectionParam)
            {
                definition.setDirectionParam = [actionType, setDirectionParam](FlowchartNode &node, int fieldId, int value)
                {
                    if (auto *params = GetActionParams<TParams>(node, actionType))
                        setDirectionParam(*params, fieldId, value);
                };
            }

            if (getDirectionParam)
            {
                definition.getDirectionParam = [actionType, getDirectionParam](const FlowchartNode &node, int fieldId)
                {
                    const auto *params = GetActionParams<TParams>(node, actionType);
                    return params ? getDirectionParam(*params, fieldId) : 0;
                };
            }

            return definition;
        }

        Layout BuildPathfindLayout(const FlowchartNode &node)
        {
            const auto *params = GetActionParams<ActionPathfindParams>(node, ActionType::PATHFIND);
            const bool usePosition = params && params->goalIsPosition;

            Layout layout = MakeMultiRowLayout(178.f, 2);
            const float halfWidth = layout.size.x * 0.5f;
            const float row0Y = GetParamRowCenterY(layout.size.y, 0);
            const float row1Y = GetParamRowCenterY(layout.size.y, 1);

            layout.widgets.push_back(MakeRightAlignedWidget(
                0, ParamKind::BOOL, "Use Pos", layout.size.x, row0Y, 54.f));

            if (usePosition)
            {
                Widget x;
                x.fieldId = 1;
                x.kind = ParamKind::INT;
                x.label = "X";
                x.labelLocalPos = {-halfWidth + NODE_PAD_X, row1Y};
                x.localBox = sf::FloatRect(
                    {-halfWidth + NODE_PAD_X + 16.f, row1Y - PARAM_BOX_HEIGHT * 0.5f},
                    {48.f, PARAM_BOX_HEIGHT});
                x.allowNegative = true;
                layout.widgets.push_back(std::move(x));

                Widget y;
                y.fieldId = 2;
                y.kind = ParamKind::INT;
                y.label = "Y";
                y.labelLocalPos = {6.f, row1Y};
                y.localBox = sf::FloatRect(
                    {halfWidth - NODE_PAD_X - 48.f, row1Y - PARAM_BOX_HEIGHT * 0.5f},
                    {48.f, PARAM_BOX_HEIGHT});
                y.allowNegative = true;
                layout.widgets.push_back(std::move(y));
            }
            else
            {
                layout.widgets.push_back(MakeRightAlignedWidget(
                    3, ParamKind::INT, "Tile ID", layout.size.x, row1Y, 64.f));
            }

            return layout;
        }

        Layout BuildPickUpItemLayout(const FlowchartNode &node)
        {
            const auto *params = GetActionParams<ActionPickUpItemParams>(node, ActionType::PICK_UP_ITEM);
            const bool inFront = params && params->pickUpInFront;
            Layout layout = MakeMultiRowLayout(168.f, inFront ? 3 : 2);

            layout.widgets.push_back(MakeRightAlignedWidget(
                0,
                ParamKind::INT,
                "Item ID",
                layout.size.x,
                GetParamRowCenterY(layout.size.y, 0),
                62.f));

            layout.widgets.push_back(MakeRightAlignedWidget(
                1,
                ParamKind::BOOL,
                "In Front",
                layout.size.x,
                GetParamRowCenterY(layout.size.y, 1),
                54.f));

            if (inFront)
            {
                layout.widgets.push_back(MakeRightAlignedWidget(
                    2,
                    ParamKind::DIRECTION,
                    "Dir",
                    layout.size.x,
                    GetParamRowCenterY(layout.size.y, 2),
                    74.f));
            }

            return layout;
        }

        std::vector<Definition> CreateBuiltInNodeDefinitions()
        {
            std::vector<Definition> definitions;

            Definition start;
            start.id = "start";
            start.paletteLabel = "Start";
            start.color = sf::Color(56, 168, 86);
            start.matches = [](const FlowchartNode &node)
            {
                return node.type == FlowchartNodeType::START;
            };
            start.getDisplayName = [](const FlowchartNode &)
            {
                return std::string("Start");
            };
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
            start.buildLayout = [](const FlowchartNode &)
            {
                return Layout{};
            };
            definitions.push_back(std::move(start));

            definitions.push_back(MakeActionDefinition<ActionDestroyTileParams>(
                "destroy_tile",
                "Destroy Tile",
                ActionType::DESTROY_TILE,
                sf::Color(214, 78, 68),
                ActionDestroyTileParams{},
                [](const FlowchartNode &)
                {
                    return MakeSingleRowLayout(158.f, 0, ParamKind::DIRECTION, "Dir", 74.f);
                },
                [](const ActionDestroyTileParams &params, int fieldId)
                {
                    static const char *labels[] = {"Up (0)", "Right (1)", "Down (2)", "Left (3)"};
                    if (fieldId != 0)
                        return std::string{};
                    return std::string(labels[std::clamp(static_cast<int>(params.direction), 0, 3)]);
                },
                {},
                {},
                [](ActionDestroyTileParams &params, int fieldId, int direction)
                {
                    if (fieldId == 0)
                        params.direction = ((direction % 4) + 4) % 4;
                },
                [](const ActionDestroyTileParams &params, int fieldId)
                {
                    return fieldId == 0 ? static_cast<int>(params.direction) : 0;
                }));

            definitions.push_back(MakeActionDefinition<ActionPathfindParams>(
                "pathfind",
                "Pathfind",
                ActionType::PATHFIND,
                sf::Color(66, 133, 214),
                ActionPathfindParams{},
                BuildPathfindLayout,
                [](const ActionPathfindParams &params, int fieldId)
                {
                    switch (fieldId)
                    {
                    case 0:
                        return params.goalIsPosition ? std::string("Yes") : std::string("No");
                    case 1:
                        return std::to_string(params.goalPos.x);
                    case 2:
                        return std::to_string(params.goalPos.y);
                    case 3:
                        return std::to_string(params.goalType);
                    default:
                        return std::string{};
                    }
                },
                [](ActionPathfindParams &params, int fieldId, int value)
                {
                    if (fieldId == 1)
                        params.goalPos.x = value;
                    else if (fieldId == 2)
                        params.goalPos.y = value;
                    else if (fieldId == 3)
                        params.goalType = static_cast<uint16_t>(std::max(0, value));
                },
                [](ActionPathfindParams &params, int fieldId, bool value)
                {
                    if (fieldId == 0)
                        params.goalIsPosition = value;
                }));

            definitions.push_back(MakeActionDefinition<ActionPickUpItemParams>(
                "pick_up_item",
                "Pick Up Item",
                ActionType::PICK_UP_ITEM,
                sf::Color(214, 152, 46),
                ActionPickUpItemParams{},
                BuildPickUpItemLayout,
                [](const ActionPickUpItemParams &params, int fieldId)
                {
                    static const char *labels[] = {"Up (0)", "Right (1)", "Down (2)", "Left (3)"};
                    switch (fieldId)
                    {
                    case 0:
                        return std::to_string(static_cast<int>(params.type));
                    case 1:
                        return params.pickUpInFront ? std::string("Yes") : std::string("No");
                    case 2:
                        return std::string(labels[std::clamp(static_cast<int>(params.direction), 0, 3)]);
                    default:
                        return std::string{};
                    }
                },
                [](ActionPickUpItemParams &params, int fieldId, int value)
                {
                    if (fieldId == 0)
                        params.type = static_cast<ItemData::ItemType>(std::max(0, value));
                },
                [](ActionPickUpItemParams &params, int fieldId, bool value)
                {
                    if (fieldId == 1)
                        params.pickUpInFront = value;
                },
                [](ActionPickUpItemParams &params, int fieldId, int direction)
                {
                    if (fieldId == 2)
                        params.direction = static_cast<uint8_t>(((direction % 4) + 4) % 4);
                },
                [](const ActionPickUpItemParams &params, int fieldId)
                {
                    return fieldId == 2 ? static_cast<int>(params.direction) : 0;
                },
                "Pick Up Item"));

            definitions.push_back(MakeActionDefinition<ActionWaitParams>(
                "wait",
                "Wait",
                ActionType::WAIT,
                sf::Color(142, 92, 206),
                ActionWaitParams{.ticks = 60},
                [](const FlowchartNode &)
                {
                    return MakeSingleRowLayout(152.f, 0, ParamKind::INT, "Ticks", 64.f);
                },
                [](const ActionWaitParams &params, int fieldId)
                {
                    return fieldId == 0 ? std::to_string(params.ticks) : std::string{};
                },
                [](ActionWaitParams &params, int fieldId, int value)
                {
                    if (fieldId == 0)
                        params.ticks = std::max(0, value);
                }));

            return definitions;
        }
    }

    std::vector<FlowchartEditor::NodeEditorDefinition> &FlowchartEditor::GetNodeDefinitions()
    {
        static std::vector<NodeEditorDefinition> definitions = CreateBuiltInNodeDefinitions();
        return definitions;
    }

    void FlowchartEditor::RegisterNodeDefinition(NodeEditorDefinition definition)
    {
        if (definition.id.empty() || !definition.matches || !definition.create || !definition.clone)
            throw std::invalid_argument("A node editor definition needs an id, matches, create and clone callbacks.");

        auto &definitions = GetNodeDefinitions();
        const auto duplicate = std::find_if(
            definitions.begin(),
            definitions.end(),
            [&definition](const NodeEditorDefinition &existing)
            {
                return existing.id == definition.id;
            });

        if (duplicate != definitions.end())
            throw std::invalid_argument("A node editor definition with this id is already registered.");

        definitions.push_back(std::move(definition));
    }

    const FlowchartEditor::NodeEditorDefinition *FlowchartEditor::FindNodeDefinition(const FlowchartNode &node) const
    {
        const auto &definitions = GetNodeDefinitions();
        for (auto it = definitions.rbegin(); it != definitions.rend(); ++it)
        {
            if (it->matches(node))
                return &*it;
        }
        return nullptr;
    }

    FlowchartEditor::FlowchartEditor(sf::RenderTarget *renderTarget)
        : renderTarget(renderTarget)
    {
        fontLoaded = font.openFromFile("content/resources/fonts/default font.ttf");
    }

    void FlowchartEditor::OpenForHuman(Human *human)
    {
        if (!human)
            return;

        targetHumanId = human->id;
        connectionStartIndex = -1;
        activeBendPoints.clear();
        connectionMovedSincePress = false;
        movingNode = false;
        moveIndex = -1;
        draggingPaletteNode = false;
        pendingNode.reset();
        draggingBend = false;
        draggingBendConnIndex = -1;
        draggingBendPointIndex = -1;
        openContextMenu = false;
        contextNodeIndex = -1;
        contextConnectionIndex = -1;
        contextBendIndex = -1;
        ClearActiveParamEdit();
        flowchartDirty = false;

        // Clone through the serializer so the live lockstep state is never edited directly.
        Serializer writer(Serializer::Mode::WRITE, Serializer::Format::BINARY);
        human->flowchart.Serialize(writer);

        Serializer reader(Serializer::Mode::READ, Serializer::Format::BINARY, {}, writer.binary());
        workingFlowchart.Serialize(reader);
    }

    std::unique_ptr<FlowchartNode> FlowchartEditor::CreatePaletteNode(const NodeEditorDefinition &definition) const
    {
        return definition.create ? definition.create() : nullptr;
    }

    std::unique_ptr<FlowchartNode> FlowchartEditor::CloneNode(const FlowchartNode &source) const
    {
        const auto *definition = FindNodeDefinition(source);
        if (!definition || !definition->clone)
        {
            // Preserve the old base-node fallback for unregistered, non-derived nodes.
            auto copy = std::make_unique<FlowchartNode>();
            copy->type = source.type;
            copy->name = source.name;
            copy->parameters = source.parameters;
            copy->position = source.position + sf::Vector2f{30.f, 30.f};
            return copy;
        }

        auto copy = definition->clone(source);
        if (copy)
            copy->position = source.position + sf::Vector2f{30.f, 30.f};
        return copy;
    }

    std::string FlowchartEditor::GetNodeDisplayName(const FlowchartNode &node) const
    {
        const auto *definition = FindNodeDefinition(node);
        if (definition && definition->getDisplayName)
            return definition->getDisplayName(node);
        return node.name.empty() ? "Node" : node.name;
    }

    sf::Color FlowchartEditor::GetNodeColor(const FlowchartNode &node) const
    {
        const auto *definition = FindNodeDefinition(node);
        return definition ? definition->color : sf::Color(120, 125, 135);
    }

    FlowchartEditor::NodeLayout FlowchartEditor::BuildNodeLayout(const FlowchartNode &node) const
    {
        const auto *definition = FindNodeDefinition(node);
        if (definition && definition->buildLayout)
            return definition->buildLayout(node);
        return NodeLayout{};
    }

    sf::Vector2f FlowchartEditor::GetNodeSize(const FlowchartNode &node) const
    {
        return BuildNodeLayout(node).size;
    }

    sf::FloatRect FlowchartEditor::GetNodeBounds(const FlowchartNode &node) const
    {
        const sf::Vector2f size = GetNodeSize(node);
        return sf::FloatRect(node.position - size * 0.5f, size);
    }

    sf::Vector2f FlowchartEditor::GetTopPinPos(const FlowchartNode &node) const
    {
        const sf::Vector2f size = GetNodeSize(node);
        return {node.position.x, node.position.y - size.y * 0.5f};
    }

    sf::Vector2f FlowchartEditor::GetBottomPinPos(const FlowchartNode &node) const
    {
        const sf::Vector2f size = GetNodeSize(node);
        return {node.position.x, node.position.y + size.y * 0.5f};
    }

    std::vector<sf::Vector2f> FlowchartEditor::GetConnectionPoints(const FlowchartConnection &conn) const
    {
        std::vector<sf::Vector2f> points;
        const int nodeCount = static_cast<int>(workingFlowchart.nodes.size());
        if (conn.inputIndex < 0 || conn.inputIndex >= nodeCount ||
            conn.outputIndex < 0 || conn.outputIndex >= nodeCount)
        {
            return points;
        }

        points.reserve(conn.bendPoints.size() + 2);
        points.push_back(GetBottomPinPos(*workingFlowchart.nodes[conn.inputIndex]));
        points.insert(points.end(), conn.bendPoints.begin(), conn.bendPoints.end());
        points.push_back(GetTopPinPos(*workingFlowchart.nodes[conn.outputIndex]));
        return points;
    }

    sf::Vector2f FlowchartEditor::GetConstrainedPoint(
        sf::Vector2f anchor,
        sf::Vector2f target,
        bool lockStraight) const
    {
        if (!lockStraight)
            return target;

        const sf::Vector2f delta = target - anchor;
        if (std::abs(delta.x) >= std::abs(delta.y))
            return {target.x, anchor.y};
        return {anchor.x, target.y};
    }

    int FlowchartEditor::HoveringTopPinNodeIndex(sf::Vector2f worldPos) const
    {
        for (int i = static_cast<int>(workingFlowchart.nodes.size()) - 1; i >= 0; --i)
        {
            const sf::Vector2f pinPos = GetTopPinPos(*workingFlowchart.nodes[i]);
            if ((pinPos - worldPos).length() <= PIN_HIT_RADIUS)
                return i;
        }
        return -1;
    }

    int FlowchartEditor::HoveringBottomPinNodeIndex(sf::Vector2f worldPos) const
    {
        for (int i = static_cast<int>(workingFlowchart.nodes.size()) - 1; i >= 0; --i)
        {
            const sf::Vector2f pinPos = GetBottomPinPos(*workingFlowchart.nodes[i]);
            if ((pinPos - worldPos).length() <= PIN_HIT_RADIUS)
                return i;
        }
        return -1;
    }

    int FlowchartEditor::HoveringNodeIndex(sf::Vector2f worldPos) const
    {
        for (int i = static_cast<int>(workingFlowchart.nodes.size()) - 1; i >= 0; --i)
        {
            if (GetNodeBounds(*workingFlowchart.nodes[i]).contains(worldPos))
                return i;
        }
        return -1;
    }

    bool FlowchartEditor::HitTestParamWidget(
        sf::Vector2f worldPos,
        int &outNodeIndex,
        NodeParamWidget &outWidget) const
    {
        for (int i = static_cast<int>(workingFlowchart.nodes.size()) - 1; i >= 0; --i)
        {
            const FlowchartNode &node = *workingFlowchart.nodes[i];
            const NodeLayout layout = BuildNodeLayout(node);
            const sf::FloatRect bounds(node.position - layout.size * 0.5f, layout.size);
            if (!bounds.contains(worldPos))
                continue;

            const sf::Vector2f localMouse = worldPos - node.position;
            for (const auto &widget : layout.widgets)
            {
                if (widget.localBox.contains(localMouse))
                {
                    outNodeIndex = i;
                    outWidget = widget;
                    return true;
                }
            }
            return false;
        }
        return false;
    }

    bool FlowchartEditor::HitTestBendPoint(
        sf::Vector2f worldPos,
        int &outConnIndex,
        int &outBendIndex) const
    {
        for (int i = static_cast<int>(workingFlowchart.connections.size()) - 1; i >= 0; --i)
        {
            const auto &connection = workingFlowchart.connections[i];
            for (int bend = static_cast<int>(connection->bendPoints.size()) - 1; bend >= 0; --bend)
            {
                if ((connection->bendPoints[bend] - worldPos).length() <= BEND_HIT_RADIUS)
                {
                    outConnIndex = i;
                    outBendIndex = bend;
                    return true;
                }
            }
        }
        return false;
    }

    int FlowchartEditor::HoveringConnectionIndex(
        sf::Vector2f worldPos,
        int *outSegmentIndex,
        sf::Vector2f *outClosestPoint) const
    {
        for (int i = static_cast<int>(workingFlowchart.connections.size()) - 1; i >= 0; --i)
        {
            const auto points = GetConnectionPoints(*workingFlowchart.connections[i]);
            if (points.size() < 2)
                continue;

            for (int segmentIndex = 0; segmentIndex + 1 < static_cast<int>(points.size()); ++segmentIndex)
            {
                const sf::Vector2f start = points[segmentIndex];
                const sf::Vector2f segment = points[segmentIndex + 1] - start;
                const sf::Vector2f toMouse = worldPos - start;
                const float lengthSquared = segment.lengthSquared();
                if (lengthSquared == 0.f)
                    continue;

                const float t = std::clamp(
                    (toMouse.x * segment.x + toMouse.y * segment.y) / lengthSquared,
                    0.f,
                    1.f);
                const sf::Vector2f closest = start + segment * t;
                if ((worldPos - closest).lengthSquared() > CONNECTION_HIT_RADIUS * CONNECTION_HIT_RADIUS)
                    continue;

                if (outSegmentIndex)
                    *outSegmentIndex = segmentIndex;
                if (outClosestPoint)
                    *outClosestPoint = closest;
                return i;
            }
        }
        return -1;
    }

    std::string FlowchartEditor::GetParamDisplayText(const FlowchartNode &node, int fieldId) const
    {
        const auto *definition = FindNodeDefinition(node);
        return definition && definition->getParamText
                   ? definition->getParamText(node, fieldId)
                   : std::string{};
    }

    void FlowchartEditor::ApplyParamIntValue(FlowchartNode &node, int fieldId, int value) const
    {
        const auto *definition = FindNodeDefinition(node);
        if (definition && definition->setIntParam)
            definition->setIntParam(node, fieldId, value);
    }

    void FlowchartEditor::ApplyParamBoolValue(FlowchartNode &node, int fieldId, bool value) const
    {
        const auto *definition = FindNodeDefinition(node);
        if (definition && definition->setBoolParam)
            definition->setBoolParam(node, fieldId, value);
    }

    void FlowchartEditor::ApplyParamDirectionValue(FlowchartNode &node, int fieldId, int direction) const
    {
        const auto *definition = FindNodeDefinition(node);
        if (definition && definition->setDirectionParam)
            definition->setDirectionParam(node, fieldId, direction);
    }

    int FlowchartEditor::GetParamDirectionValue(const FlowchartNode &node, int fieldId) const
    {
        const auto *definition = FindNodeDefinition(node);
        return definition && definition->getDirectionParam
                   ? definition->getDirectionParam(node, fieldId)
                   : 0;
    }

    void FlowchartEditor::ClearActiveParamEdit()
    {
        activeParamNodeIndex = -1;
        activeParamFieldId = -1;
        activeParamText.clear();
        cursorBlinkTimer = 0.0;
    }

    void FlowchartEditor::BeginParamEdit(int nodeIndex, const NodeParamWidget &widget)
    {
        if (nodeIndex < 0 || nodeIndex >= static_cast<int>(workingFlowchart.nodes.size()))
            return;

        FlowchartNode &node = *workingFlowchart.nodes[nodeIndex];
        if (widget.kind == ParamKind::BOOL)
        {
            const bool currentValue = GetParamDisplayText(node, widget.fieldId) == "Yes";
            ApplyParamBoolValue(node, widget.fieldId, !currentValue);
        }
        else if (widget.kind == ParamKind::DIRECTION)
        {
            const int currentDirection = GetParamDirectionValue(node, widget.fieldId);
            ApplyParamDirectionValue(node, widget.fieldId, (currentDirection + 1) % 4);
        }

        activeParamNodeIndex = nodeIndex;
        activeParamFieldId = widget.fieldId;
        activeParamText = GetParamDisplayText(node, widget.fieldId);
        cursorBlinkTimer = 0.0;
    }

    void FlowchartEditor::HandleActiveParamTyping(double dt)
    {
        if (activeParamNodeIndex < 0 ||
            activeParamNodeIndex >= static_cast<int>(workingFlowchart.nodes.size()))
        {
            ClearActiveParamEdit();
            return;
        }

        cursorBlinkTimer += dt;
        ImGui::SetNextFrameWantCaptureKeyboard(true);

        FlowchartNode &node = *workingFlowchart.nodes[activeParamNodeIndex];
        const NodeLayout layout = BuildNodeLayout(node);
        const auto currentWidget = std::find_if(
            layout.widgets.begin(),
            layout.widgets.end(),
            [this](const NodeParamWidget &widget)
            {
                return widget.fieldId == activeParamFieldId;
            });

        if (currentWidget == layout.widgets.end())
        {
            ClearActiveParamEdit();
            return;
        }

        if (ImGui::IsKeyPressed(ImGuiKey_Escape) ||
            ImGui::IsKeyPressed(ImGuiKey_Enter) ||
            ImGui::IsKeyPressed(ImGuiKey_KeypadEnter))
        {
            ClearActiveParamEdit();
            return;
        }

        if (ImGui::IsKeyPressed(ImGuiKey_Tab) && !layout.widgets.empty())
        {
            const auto nextWidget = std::next(currentWidget) == layout.widgets.end()
                                        ? layout.widgets.begin()
                                        : std::next(currentWidget);
            activeParamFieldId = nextWidget->fieldId;
            activeParamText = GetParamDisplayText(node, nextWidget->fieldId);
            cursorBlinkTimer = 0.0;
            return;
        }

        if (currentWidget->kind == ParamKind::INT)
        {
            bool changed = false;
            ImGuiIO &io = ImGui::GetIO();
            for (int i = 0; i < io.InputQueueCharacters.Size; ++i)
            {
                const ImWchar character = io.InputQueueCharacters[i];
                if (character >= '0' && character <= '9')
                {
                    if (activeParamText == "0")
                        activeParamText.clear();
                    if (activeParamText.size() < 9)
                    {
                        activeParamText.push_back(static_cast<char>(character));
                        changed = true;
                    }
                }
                else if (character == '-' && currentWidget->allowNegative && activeParamText.empty())
                {
                    activeParamText.push_back('-');
                    changed = true;
                }
            }

            if (ImGui::IsKeyPressed(ImGuiKey_Backspace) && !activeParamText.empty())
            {
                activeParamText.pop_back();
                changed = true;
            }
            if (ImGui::IsKeyPressed(ImGuiKey_Delete))
            {
                activeParamText.clear();
                changed = true;
            }

            if (changed)
            {
                cursorBlinkTimer = 0.0;
                int value = 0;
                if (!activeParamText.empty() && activeParamText != "-")
                {
                    try
                    {
                        value = std::stoi(activeParamText);
                    }
                    catch (const std::exception &)
                    {
                        value = 0;
                    }
                }
                ApplyParamIntValue(node, activeParamFieldId, value);
            }
        }
        else if (currentWidget->kind == ParamKind::DIRECTION)
        {
            ImGuiIO &io = ImGui::GetIO();
            for (int i = 0; i < io.InputQueueCharacters.Size; ++i)
            {
                const ImWchar character = io.InputQueueCharacters[i];
                if (character >= '0' && character <= '3')
                    ApplyParamDirectionValue(node, activeParamFieldId, static_cast<int>(character - '0'));
                else if (character == 'u' || character == 'U')
                    ApplyParamDirectionValue(node, activeParamFieldId, 0);
                else if (character == 'r' || character == 'R')
                    ApplyParamDirectionValue(node, activeParamFieldId, 1);
                else if (character == 'd' || character == 'D')
                    ApplyParamDirectionValue(node, activeParamFieldId, 2);
                else if (character == 'l' || character == 'L')
                    ApplyParamDirectionValue(node, activeParamFieldId, 3);
            }

            if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow))
            {
                ApplyParamDirectionValue(
                    node,
                    activeParamFieldId,
                    GetParamDirectionValue(node, activeParamFieldId) - 1);
            }
            else if (ImGui::IsKeyPressed(ImGuiKey_RightArrow))
            {
                ApplyParamDirectionValue(
                    node,
                    activeParamFieldId,
                    GetParamDirectionValue(node, activeParamFieldId) + 1);
            }
            activeParamText = GetParamDisplayText(node, activeParamFieldId);
        }
        else if (currentWidget->kind == ParamKind::BOOL)
        {
            ImGuiIO &io = ImGui::GetIO();
            for (int i = 0; i < io.InputQueueCharacters.Size; ++i)
            {
                const ImWchar character = io.InputQueueCharacters[i];
                if (character == 'y' || character == 'Y' || character == '1')
                    ApplyParamBoolValue(node, activeParamFieldId, true);
                else if (character == 'n' || character == 'N' || character == '0')
                    ApplyParamBoolValue(node, activeParamFieldId, false);
                else if (character == ' ')
                {
                    const bool currentValue = GetParamDisplayText(node, activeParamFieldId) == "Yes";
                    ApplyParamBoolValue(node, activeParamFieldId, !currentValue);
                }
            }
            activeParamText = GetParamDisplayText(node, activeParamFieldId);
        }
    }

    void FlowchartEditor::DrawNodePalettePanel(InputState &inputState)
    {
        ImGui::SetNextWindowPos({0, 0}, ImGuiCond_Once);
        ImGui::SetNextWindowSize({190, 0}, ImGuiCond_Always);
        ImGui::Begin("Nodes", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse);

        ImVec2 windowPosition = ImGui::GetWindowPos();
        ImVec2 windowSize = ImGui::GetWindowSize();
        paletteWindowRect = sf::FloatRect(
            {windowPosition.x, windowPosition.y},
            {windowSize.x, windowSize.y});

        ImGui::TextDisabled("Drag into workspace:");
        ImGui::Spacing();

        for (const auto &definition : GetNodeDefinitions())
        {
            if (definition.paletteLabel.empty())
                continue;

            const sf::Color baseColor = definition.color;
            const sf::Color hoverColor = Lighten(baseColor, 15);
            ImGui::PushID(definition.id.c_str());
            ImGui::PushStyleColor(ImGuiCol_Button, ToImVec4(baseColor));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ToImVec4(hoverColor));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ToImVec4(hoverColor));

            ImGui::Button(definition.paletteLabel.c_str(), ImVec2(-1.f, 30.f));
            if (ImGui::IsItemActive() && !draggingPaletteNode && ImGui::IsMouseDown(ImGuiMouseButton_Left))
            {
                ClearActiveParamEdit();
                CancelConnectionCreation();
                draggingPaletteNode = true;
                pendingNode = CreatePaletteNode(definition);
                if (pendingNode)
                    pendingNode->position = camera.ToWorldPos(inputState.mousePosition, renderTarget);
                else
                    draggingPaletteNode = false;
            }

            ImGui::PopStyleColor(3);
            ImGui::PopID();
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        if (ImGui::Button("Apply to Human", ImVec2(-1.f, 28.f)) && targetHumanId != 0)
        {
            ClearActiveParamEdit();
            flowchartDirty = true;
        }

        // Refresh the bounds after the full panel has been laid out.
        windowPosition = ImGui::GetWindowPos();
        windowSize = ImGui::GetWindowSize();
        paletteWindowRect = sf::FloatRect(
            {windowPosition.x, windowPosition.y},
            {windowSize.x, windowSize.y});

        ImGui::End();
    }

    void FlowchartEditor::DrawContextMenu()
    {
        if (openContextMenu)
        {
            ImGui::OpenPopup("WorkspaceContextMenu");
            openContextMenu = false;
        }

        if (!ImGui::BeginPopup("WorkspaceContextMenu"))
            return;

        if (contextNodeIndex >= 0 && contextNodeIndex < static_cast<int>(workingFlowchart.nodes.size()))
        {
            if (ImGui::MenuItem("Duplicate"))
            {
                DuplicateNodeAt(contextNodeIndex);
                contextNodeIndex = -1;
                ImGui::CloseCurrentPopup();
            }
            if (ImGui::MenuItem("Delete"))
            {
                RemoveNodeAt(contextNodeIndex);
                contextNodeIndex = -1;
                ImGui::CloseCurrentPopup();
            }
        }
        else if (contextConnectionIndex >= 0 &&
                 contextConnectionIndex < static_cast<int>(workingFlowchart.connections.size()))
        {
            auto &connection = workingFlowchart.connections[contextConnectionIndex];
            if (contextBendIndex >= 0 &&
                contextBendIndex < static_cast<int>(connection->bendPoints.size()))
            {
                if (ImGui::MenuItem("Remove Bend"))
                {
                    auto &bends = connection->bendPoints;
                    bends.erase(bends.begin() + contextBendIndex);
                    contextBendIndex = -1;
                    contextConnectionIndex = -1;
                    ImGui::CloseCurrentPopup();
                }
            }
            if (ImGui::MenuItem("Delete"))
            {
                RemoveConnectionAt(contextConnectionIndex);
                contextConnectionIndex = -1;
                contextBendIndex = -1;
                ImGui::CloseCurrentPopup();
            }
        }

        ImGui::EndPopup();
    }

    bool FlowchartEditor::UpdatePaletteDrag(
        sf::Vector2f worldMouse,
        sf::Vector2f screenMouse)
    {
        if (!draggingPaletteNode)
            return false;

        if (pendingNode)
            pendingNode->position = worldMouse;

        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
        {
            if (pendingNode && !paletteWindowRect.contains(screenMouse))
                workingFlowchart.nodes.push_back(std::move(pendingNode));
            else
                pendingNode.reset();

            draggingPaletteNode = false;
        }
        return true;
    }

    bool FlowchartEditor::HandleRightClick(sf::Vector2f worldMouse)
    {
        if (connectionStartIndex != -1)
        {
            CancelConnectionCreation();
            return true;
        }

        ClearActiveParamEdit();
        movingNode = false;
        draggingBend = false;

        const int hoveredNode = HoveringNodeIndex(worldMouse);
        if (hoveredNode != -1)
        {
            contextNodeIndex = hoveredNode;
            contextConnectionIndex = -1;
            contextBendIndex = -1;
            openContextMenu = true;
            return false;
        }

        int bendConnectionIndex = -1;
        int bendPointIndex = -1;
        if (HitTestBendPoint(worldMouse, bendConnectionIndex, bendPointIndex))
        {
            contextNodeIndex = -1;
            contextConnectionIndex = bendConnectionIndex;
            contextBendIndex = bendPointIndex;
            openContextMenu = true;
            return false;
        }

        const int hoveredConnection = HoveringConnectionIndex(worldMouse);
        if (hoveredConnection != -1)
        {
            contextNodeIndex = -1;
            contextConnectionIndex = hoveredConnection;
            contextBendIndex = -1;
            openContextMenu = true;
            return false;
        }

        contextNodeIndex = -1;
        contextConnectionIndex = -1;
        contextBendIndex = -1;
        return false;
    }

    void FlowchartEditor::CancelConnectionCreation()
    {
        connectionStartIndex = -1;
        activeBendPoints.clear();
        connectionMovedSincePress = false;
    }

    void FlowchartEditor::CompleteConnection(
        int targetNodeIndex,
        bool shiftHeld,
        sf::Vector2f currentAnchor)
    {
        if (targetNodeIndex < 0 || targetNodeIndex >= static_cast<int>(workingFlowchart.nodes.size()) ||
            targetNodeIndex == connectionStartIndex)
        {
            CancelConnectionCreation();
            return;
        }

        if (shiftHeld)
        {
            const sf::Vector2f targetPin = GetTopPinPos(*workingFlowchart.nodes[targetNodeIndex]);
            if (std::abs(currentAnchor.x - targetPin.x) > 1.f &&
                std::abs(currentAnchor.y - targetPin.y) > 1.f)
            {
                const sf::Vector2f delta = targetPin - currentAnchor;
                const sf::Vector2f corner = std::abs(delta.x) >= std::abs(delta.y)
                                                ? sf::Vector2f{targetPin.x, currentAnchor.y}
                                                : sf::Vector2f{currentAnchor.x, targetPin.y};
                activeBendPoints.push_back(corner);
            }
        }

        const bool alreadyExists = std::any_of(
            workingFlowchart.connections.begin(),
            workingFlowchart.connections.end(),
            [this, targetNodeIndex](const std::unique_ptr<FlowchartConnection> &connection)
            {
                return connection->inputIndex == connectionStartIndex &&
                       connection->outputIndex == targetNodeIndex;
            });

        if (!alreadyExists)
        {
            auto *connection = new FlowchartConnection();
            connection->inputIndex = connectionStartIndex;
            connection->outputIndex = targetNodeIndex;
            connection->bendPoints = activeBendPoints;
            workingFlowchart.AddConnection(connection);
        }

        CancelConnectionCreation();
    }

    bool FlowchartEditor::UpdateConnectionCreation(
        InputState &inputState,
        sf::Vector2f worldMouse,
        bool shiftHeld)
    {
        if (connectionStartIndex == -1)
            return false;

        if (connectionStartIndex < 0 || connectionStartIndex >= static_cast<int>(workingFlowchart.nodes.size()))
        {
            CancelConnectionCreation();
            return true;
        }

        if (ImGui::IsKeyPressed(ImGuiKey_Escape))
        {
            CancelConnectionCreation();
            return true;
        }

        const sf::Vector2f currentAnchor = activeBendPoints.empty()
                                               ? GetBottomPinPos(*workingFlowchart.nodes[connectionStartIndex])
                                               : activeBendPoints.back();
        const sf::Vector2f constrainedCursor = GetConstrainedPoint(currentAnchor, worldMouse, shiftHeld);

        if (ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
            (worldMouse - connectionPressWorldPos).length() > 4.f)
        {
            connectionMovedSincePress = true;
        }

        if (inputState.Released(sf::Mouse::Button::Left) && !ImGui::GetIO().WantCaptureMouse)
        {
            const int targetNode = HoveringTopPinNodeIndex(worldMouse);
            if (targetNode != -1 && targetNode != connectionStartIndex)
            {
                CompleteConnection(targetNode, shiftHeld, currentAnchor);
                return true;
            }

            if (connectionMovedSincePress &&
                HoveringNodeIndex(worldMouse) == -1 &&
                HoveringBottomPinNodeIndex(worldMouse) == -1)
            {
                activeBendPoints.push_back(constrainedCursor);
                connectionMovedSincePress = false;
                return true;
            }
        }

        if (inputState.Pressed(sf::Mouse::Button::Left) && !ImGui::GetIO().WantCaptureMouse)
        {
            const int targetNode = HoveringTopPinNodeIndex(worldMouse);
            if (targetNode != -1 && targetNode != connectionStartIndex)
            {
                CompleteConnection(targetNode, shiftHeld, currentAnchor);
            }
            else if (HoveringBottomPinNodeIndex(worldMouse) == connectionStartIndex)
            {
                CancelConnectionCreation();
            }
            else
            {
                activeBendPoints.push_back(constrainedCursor);
                connectionPressWorldPos = worldMouse;
                connectionMovedSincePress = false;
            }
        }

        return true;
    }

    bool FlowchartEditor::UpdateNodeDragging(InputState &inputState, sf::Vector2f worldMouse)
    {
        if (!movingNode)
            return false;

        if (moveIndex >= 0 && moveIndex < static_cast<int>(workingFlowchart.nodes.size()))
        {
            workingFlowchart.nodes[moveIndex]->position =
                moveNodeStartPos + (worldMouse - moveMouseStartPos);
        }

        if (inputState.Released(sf::Mouse::Button::Left))
        {
            movingNode = false;
            moveIndex = -1;
        }
        return true;
    }

    bool FlowchartEditor::UpdateBendDragging(
        InputState &inputState,
        sf::Vector2f worldMouse,
        bool shiftHeld)
    {
        if (!draggingBend)
            return false;

        if (draggingBendConnIndex >= 0 &&
            draggingBendConnIndex < static_cast<int>(workingFlowchart.connections.size()))
        {
            auto &connection = *workingFlowchart.connections[draggingBendConnIndex];
            if (draggingBendPointIndex >= 0 &&
                draggingBendPointIndex < static_cast<int>(connection.bendPoints.size()) &&
                connection.inputIndex >= 0 &&
                connection.inputIndex < static_cast<int>(workingFlowchart.nodes.size()))
            {
                const sf::Vector2f previousAnchor = draggingBendPointIndex == 0
                                                        ? GetBottomPinPos(*workingFlowchart.nodes[connection.inputIndex])
                                                        : connection.bendPoints[draggingBendPointIndex - 1];
                connection.bendPoints[draggingBendPointIndex] =
                    GetConstrainedPoint(previousAnchor, worldMouse, shiftHeld);
            }
        }

        if (inputState.Released(sf::Mouse::Button::Left))
        {
            draggingBend = false;
            draggingBendConnIndex = -1;
            draggingBendPointIndex = -1;
        }
        return true;
    }

    void FlowchartEditor::HandleWorkspaceLeftClick(sf::Vector2f worldMouse)
    {
        // Pins take priority so a pin click never starts moving its node.
        const int bottomPinNode = HoveringBottomPinNodeIndex(worldMouse);
        if (bottomPinNode != -1)
        {
            ClearActiveParamEdit();
            connectionStartIndex = bottomPinNode;
            activeBendPoints.clear();
            connectionPressWorldPos = worldMouse;
            connectionMovedSincePress = false;
            return;
        }

        int parameterNodeIndex = -1;
        NodeParamWidget parameterWidget;
        if (HitTestParamWidget(worldMouse, parameterNodeIndex, parameterWidget))
        {
            BeginParamEdit(parameterNodeIndex, parameterWidget);
            return;
        }

        const int hoveredNode = HoveringNodeIndex(worldMouse);
        if (hoveredNode != -1)
        {
            ClearActiveParamEdit();
            movingNode = true;
            moveIndex = hoveredNode;
            moveMouseStartPos = worldMouse;
            moveNodeStartPos = workingFlowchart.nodes[hoveredNode]->position;
            return;
        }

        int bendConnectionIndex = -1;
        int bendPointIndex = -1;
        if (HitTestBendPoint(worldMouse, bendConnectionIndex, bendPointIndex))
        {
            ClearActiveParamEdit();
            draggingBend = true;
            draggingBendConnIndex = bendConnectionIndex;
            draggingBendPointIndex = bendPointIndex;
            return;
        }

        int segmentIndex = -1;
        sf::Vector2f closestPoint;
        const int hoveredConnection = HoveringConnectionIndex(worldMouse, &segmentIndex, &closestPoint);
        if (hoveredConnection != -1 && segmentIndex >= 0)
        {
            ClearActiveParamEdit();
            auto &bends = workingFlowchart.connections[hoveredConnection]->bendPoints;
            const int insertIndex = std::clamp(segmentIndex, 0, static_cast<int>(bends.size()));
            bends.insert(bends.begin() + insertIndex, closestPoint);

            draggingBend = true;
            draggingBendConnIndex = hoveredConnection;
            draggingBendPointIndex = insertIndex;
            return;
        }

        ClearActiveParamEdit();
    }

    void FlowchartEditor::Update(double dt, InputState &inputState)
    {
        DrawNodePalettePanel(inputState);
        DrawContextMenu();

        if (activeParamNodeIndex != -1)
            HandleActiveParamTyping(dt);

        const bool contextPopupOpen = ImGui::IsPopupOpen("WorkspaceContextMenu");
        const bool blockCamera = draggingPaletteNode || movingNode || connectionStartIndex != -1 ||
                                 draggingBend || ImGui::GetIO().WantCaptureMouse || contextPopupOpen;
        if (!blockCamera)
            camera.Update(dt, inputState, renderTarget);

        const sf::Vector2f worldMouse = camera.ToWorldPos(inputState.mousePosition, renderTarget);
        const sf::Vector2f screenMouse(
            static_cast<float>(inputState.mousePosition.x),
            static_cast<float>(inputState.mousePosition.y));
        const bool shiftHeld = sf::Keyboard::isKeyPressed(sf::Keyboard::Key::LShift) ||
                               sf::Keyboard::isKeyPressed(sf::Keyboard::Key::RShift);

        if (UpdatePaletteDrag(worldMouse, screenMouse))
            return;

        if (inputState.Pressed(sf::Mouse::Button::Right) && !ImGui::GetIO().WantCaptureMouse)
        {
            if (HandleRightClick(worldMouse))
                return;
        }

        if (UpdateConnectionCreation(inputState, worldMouse, shiftHeld))
            return;
        if (UpdateNodeDragging(inputState, worldMouse))
            return;
        if (UpdateBendDragging(inputState, worldMouse, shiftHeld))
            return;

        if (inputState.Pressed(sf::Mouse::Button::Left) &&
            !camera.GetPanning() &&
            !ImGui::GetIO().WantCaptureMouse &&
            !contextPopupOpen)
        {
            HandleWorkspaceLeftClick(worldMouse);
        }
    }

    void FlowchartEditor::DrawWorldText(
        const std::string &str,
        sf::Vector2f worldPos,
        float worldTextSize,
        sf::Color color,
        bool centerX,
        bool centerY)
    {
        if (!fontLoaded || str.empty())
            return;

        const float zoom = static_cast<float>(renderTarget->getSize().x) /
                           renderTarget->getView().getSize().x;
        int pixelSize = static_cast<int>(std::lround(worldTextSize * zoom / 4.f)) * 4;
        pixelSize = std::clamp(pixelSize, 8, 256);

        sf::Text text(font, str, pixelSize);
        const float scale = worldTextSize / static_cast<float>(pixelSize);
        text.setScale({scale, scale});
        text.setFillColor(color);

        const sf::FloatRect bounds = text.getLocalBounds();
        const float originX = centerX ? bounds.position.x + bounds.size.x * 0.5f : bounds.position.x;
        const float originY = centerY ? bounds.position.y + bounds.size.y * 0.5f : bounds.position.y;
        text.setOrigin({originX, originY});
        text.setPosition(worldPos);

        renderTarget->draw(text);
    }

    void FlowchartEditor::DrawThickSegment(sf::Vector2f a, sf::Vector2f b, sf::Color color, float thickness)
    {
        const sf::Vector2f delta = b - a;
        const float length = delta.length();
        if (length <= 0.001f)
            return;

        sf::RectangleShape line({length, thickness});
        line.setOrigin({0.f, thickness * 0.5f});
        line.setPosition(a);
        line.setRotation(sf::radians(std::atan2(delta.y, delta.x)));
        line.setFillColor(color);
        renderTarget->draw(line);
    }

    void FlowchartEditor::DrawNode(
        const FlowchartNode &node,
        int nodeIndex,
        bool hovered,
        int hoveredTopPinNode,
        int hoveredBottomPinNode)
    {
        const NodeLayout layout = BuildNodeLayout(node);
        const sf::Vector2f size = layout.size;
        const sf::Color baseColor = GetNodeColor(node);
        const sf::Color outlineColor = hovered ? sf::Color::White : Lighten(baseColor, 35);

        sf::RectangleShape shadow(size);
        shadow.setOrigin(size * 0.5f);
        shadow.setPosition(node.position + sf::Vector2f{3.f, 4.f});
        shadow.setFillColor(sf::Color(0, 0, 0, 85));
        renderTarget->draw(shadow);

        sf::RectangleShape rectangle(size);
        rectangle.setOrigin(size * 0.5f);
        rectangle.setPosition(node.position);
        rectangle.setFillColor(baseColor);
        rectangle.setOutlineColor(outlineColor);
        rectangle.setOutlineThickness(hovered ? 2.5f : 1.5f);
        renderTarget->draw(rectangle);

        const std::string title = GetNodeDisplayName(node);
        if (layout.widgets.empty())
        {
            DrawWorldText(title, node.position, 14.f, sf::Color::White, true, true);
        }
        else
        {
            const float headerBottomY = node.position.y - size.y * 0.5f + 26.f;
            sf::RectangleShape divider({size.x - 12.f, 1.f});
            divider.setOrigin({(size.x - 12.f) * 0.5f, 0.5f});
            divider.setPosition({node.position.x, headerBottomY});
            divider.setFillColor(sf::Color(255, 255, 255, 55));
            renderTarget->draw(divider);

            const sf::Vector2f titlePosition = {
                node.position.x,
                node.position.y - size.y * 0.5f + 13.f};
            DrawWorldText(title, titlePosition, 13.f, sf::Color::White, true, true);
        }

        for (const auto &widget : layout.widgets)
        {
            DrawWorldText(
                widget.label,
                node.position + widget.labelLocalPos,
                11.f,
                sf::Color(245, 245, 245),
                false,
                true);

            const bool isFocused = nodeIndex == activeParamNodeIndex && widget.fieldId == activeParamFieldId;
            sf::RectangleShape box(widget.localBox.size);
            box.setPosition(node.position + widget.localBox.position);
            box.setFillColor(sf::Color(248, 249, 252));
            box.setOutlineColor(isFocused ? sf::Color(255, 215, 64) : sf::Color(35, 40, 50, 180));
            box.setOutlineThickness(isFocused ? 2.f : 1.f);
            renderTarget->draw(box);

            std::string valueText = isFocused
                                        ? activeParamText
                                        : GetParamDisplayText(node, widget.fieldId);
            if (isFocused && widget.kind == ParamKind::INT && std::fmod(cursorBlinkTimer, 1.0) < 0.5)
                valueText.push_back('|');

            const sf::Vector2f boxCenter =
                node.position + widget.localBox.position + widget.localBox.size * 0.5f;
            DrawWorldText(valueText, boxCenter, 11.f, sf::Color(25, 28, 34), true, true);
        }

        const sf::Vector2f topPinPosition = GetTopPinPos(node);
        const sf::Vector2f bottomPinPosition = GetBottomPinPos(node);
        const bool topHighlighted = nodeIndex != -1 &&
                                    nodeIndex == hoveredTopPinNode &&
                                    connectionStartIndex != -1 &&
                                    nodeIndex != connectionStartIndex;
        const bool bottomHighlighted = nodeIndex != -1 &&
                                       (nodeIndex == hoveredBottomPinNode || nodeIndex == connectionStartIndex);

        sf::CircleShape topPin(topHighlighted ? PIN_RADIUS + 1.5f : PIN_RADIUS);
        topPin.setOrigin({topPin.getRadius(), topPin.getRadius()});
        topPin.setPosition(topPinPosition);
        topPin.setFillColor(topHighlighted ? sf::Color(255, 225, 80) : sf::Color(40, 44, 52));
        topPin.setOutlineColor(sf::Color::White);
        topPin.setOutlineThickness(1.5f);
        renderTarget->draw(topPin);

        sf::CircleShape bottomPin(bottomHighlighted ? PIN_RADIUS + 1.5f : PIN_RADIUS);
        bottomPin.setOrigin({bottomPin.getRadius(), bottomPin.getRadius()});
        bottomPin.setPosition(bottomPinPosition);
        bottomPin.setFillColor(bottomHighlighted ? sf::Color(255, 225, 80) : sf::Color(40, 44, 52));
        bottomPin.setOutlineColor(sf::Color::White);
        bottomPin.setOutlineThickness(1.5f);
        renderTarget->draw(bottomPin);
    }

    void FlowchartEditor::DrawConnection(
        const FlowchartConnection &connection,
        int connectionIndex,
        bool hovered,
        int hoveredBendIndex)
    {
        const auto points = GetConnectionPoints(connection);
        if (points.size() < 2)
            return;

        const sf::Color lineColor = hovered ? sf::Color(255, 225, 80) : sf::Color(235, 238, 245);
        for (size_t i = 0; i + 2 < points.size(); ++i)
        {
            DrawThickSegment(points[i], points[i + 1], lineColor, CONNECTION_THICKNESS);

            sf::CircleShape joint(CONNECTION_THICKNESS * 0.5f);
            joint.setOrigin({joint.getRadius(), joint.getRadius()});
            joint.setPosition(points[i + 1]);
            joint.setFillColor(lineColor);
            renderTarget->draw(joint);
        }

        constexpr float arrowHeadScale = 10.f / 3.f;
        DrawArrow(
            renderTarget,
            points[points.size() - 2],
            points.back(),
            lineColor,
            CONNECTION_THICKNESS,
            CONNECTION_THICKNESS * arrowHeadScale,
            CONNECTION_THICKNESS * arrowHeadScale);

        const bool showHandles = hovered || (draggingBend && draggingBendConnIndex == connectionIndex);
        if (!showHandles)
            return;

        for (int bend = 0; bend < static_cast<int>(connection.bendPoints.size()); ++bend)
        {
            const bool active = bend == hoveredBendIndex ||
                                (draggingBend && draggingBendConnIndex == connectionIndex &&
                                 draggingBendPointIndex == bend);
            const float radius = active ? BEND_HANDLE_RADIUS + 1.5f : BEND_HANDLE_RADIUS;
            sf::CircleShape handle(radius);
            handle.setOrigin({radius, radius});
            handle.setPosition(connection.bendPoints[bend]);
            handle.setFillColor(active ? sf::Color(255, 225, 80) : sf::Color(60, 65, 75));
            handle.setOutlineColor(sf::Color::White);
            handle.setOutlineThickness(1.5f);
            renderTarget->draw(handle);
        }
    }

    void FlowchartEditor::Render(InputState &inputState)
    {
        const sf::View originalView = renderTarget->getView();
        renderTarget->setView(renderTarget->getDefaultView());

        sf::RectangleShape background(sf::Vector2f(renderTarget->getSize()));
        background.setFillColor(sf::Color(45, 45, 48));
        renderTarget->draw(background);

        camera.SetView(renderTarget);

        const sf::Vector2f worldMouse = camera.ToWorldPos(inputState.mousePosition, renderTarget);
        const sf::Vector2f screenMouse(
            static_cast<float>(inputState.mousePosition.x),
            static_cast<float>(inputState.mousePosition.y));
        const bool shiftHeld = sf::Keyboard::isKeyPressed(sf::Keyboard::Key::LShift) ||
                               sf::Keyboard::isKeyPressed(sf::Keyboard::Key::RShift);

        const int hoveredNode = HoveringNodeIndex(worldMouse);
        const int hoveredTopPin = HoveringTopPinNodeIndex(worldMouse);
        const int hoveredBottomPin = HoveringBottomPinNodeIndex(worldMouse);

        int hoveredBendConnection = -1;
        int hoveredBendIndex = -1;
        HitTestBendPoint(worldMouse, hoveredBendConnection, hoveredBendIndex);
        const int hoveredConnection = hoveredBendConnection != -1
                                          ? hoveredBendConnection
                                          : HoveringConnectionIndex(worldMouse);

        for (int i = 0; i < static_cast<int>(workingFlowchart.connections.size()); ++i)
        {
            DrawConnection(
                *workingFlowchart.connections[i],
                i,
                i == hoveredConnection,
                i == hoveredBendConnection ? hoveredBendIndex : -1);
        }

        if (connectionStartIndex >= 0 && connectionStartIndex < static_cast<int>(workingFlowchart.nodes.size()))
        {
            std::vector<sf::Vector2f> previewPoints;
            previewPoints.reserve(activeBendPoints.size() + 2);
            previewPoints.push_back(GetBottomPinPos(*workingFlowchart.nodes[connectionStartIndex]));
            previewPoints.insert(previewPoints.end(), activeBendPoints.begin(), activeBendPoints.end());

            const sf::Vector2f endPoint = hoveredTopPin != -1 && hoveredTopPin != connectionStartIndex
                                              ? GetTopPinPos(*workingFlowchart.nodes[hoveredTopPin])
                                              : GetConstrainedPoint(previewPoints.back(), worldMouse, shiftHeld);
            previewPoints.push_back(endPoint);

            const sf::Color previewColor(255, 235, 130);
            for (size_t i = 0; i + 2 < previewPoints.size(); ++i)
            {
                DrawThickSegment(previewPoints[i], previewPoints[i + 1], previewColor, CONNECTION_THICKNESS);
                sf::CircleShape joint(CONNECTION_THICKNESS * 0.5f);
                joint.setOrigin({joint.getRadius(), joint.getRadius()});
                joint.setPosition(previewPoints[i + 1]);
                joint.setFillColor(previewColor);
                renderTarget->draw(joint);
            }

            constexpr float arrowHeadScale = 10.f / 3.f;
            DrawArrow(
                renderTarget,
                previewPoints[previewPoints.size() - 2],
                previewPoints.back(),
                previewColor,
                CONNECTION_THICKNESS,
                CONNECTION_THICKNESS * arrowHeadScale,
                CONNECTION_THICKNESS * arrowHeadScale);

            for (const auto &bendPoint : activeBendPoints)
            {
                sf::CircleShape handle(BEND_HANDLE_RADIUS);
                handle.setOrigin({BEND_HANDLE_RADIUS, BEND_HANDLE_RADIUS});
                handle.setPosition(bendPoint);
                handle.setFillColor(previewColor);
                handle.setOutlineColor(sf::Color::White);
                handle.setOutlineThickness(1.5f);
                renderTarget->draw(handle);
            }
        }

        for (int i = 0; i < static_cast<int>(workingFlowchart.nodes.size()); ++i)
        {
            DrawNode(
                *workingFlowchart.nodes[i],
                i,
                i == hoveredNode,
                hoveredTopPin,
                hoveredBottomPin);
        }

        if (draggingPaletteNode && pendingNode && !paletteWindowRect.contains(screenMouse))
            DrawNode(*pendingNode, -1, true, -1, -1);

        renderTarget->setView(originalView);
    }

    void FlowchartEditor::DuplicateNodeAt(int index)
    {
        if (index < 0 || index >= static_cast<int>(workingFlowchart.nodes.size()))
            return;

        ClearActiveParamEdit();
        auto copy = CloneNode(*workingFlowchart.nodes[index]);
        if (copy)
            workingFlowchart.nodes.push_back(std::move(copy));
    }

    void FlowchartEditor::RemoveConnectionAt(int index)
    {
        if (index < 0 || index >= static_cast<int>(workingFlowchart.connections.size()))
            return;

        workingFlowchart.connections.erase(workingFlowchart.connections.begin() + index);
    }

    void FlowchartEditor::RemoveNodeAt(int index)
    {
        if (index < 0 || index >= static_cast<int>(workingFlowchart.nodes.size()))
            return;

        ClearActiveParamEdit();
        CancelConnectionCreation();
        movingNode = false;
        moveIndex = -1;
        draggingBend = false;
        draggingBendConnIndex = -1;
        draggingBendPointIndex = -1;

        auto &connections = workingFlowchart.connections;
        connections.erase(
            std::remove_if(
                connections.begin(),
                connections.end(),
                [index](const std::unique_ptr<FlowchartConnection> &connection)
                {
                    return connection->inputIndex == index || connection->outputIndex == index;
                }),
            connections.end());

        for (auto &connection : connections)
        {
            if (connection->inputIndex > index)
                --connection->inputIndex;
            if (connection->outputIndex > index)
                --connection->outputIndex;
        }

        workingFlowchart.nodes.erase(workingFlowchart.nodes.begin() + index);
    }

    bool FlowchartEditor::ConsumeFlowchartDirty()
    {
        const bool wasDirty = flowchartDirty;
        flowchartDirty = false;
        return wasDirty;
    }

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
