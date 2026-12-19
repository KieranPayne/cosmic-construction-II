#include "FlowchartEditor.hpp"
#include "../Main.hpp"
#include "Utils.hpp"

#include <SFML/Graphics/VertexArray.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <type_traits>

namespace cc
{
    namespace
    {
        using Editor = FlowchartEditor;
        using Definition = Editor::NodeEditorDefinition;
        using ParamSlot = Editor::ParamSlot;
        using ValueType = Editor::ValueType;

        constexpr float GRID_SIZE = 20.f;
        constexpr float NODE_MARGIN = 12.f; // Margin around all contents inside a node
        constexpr float TITLE_GAP = 8.f;    // Vertical gap below the node title
        constexpr float SLOT_GAP = 6.f;     // Vertical gap between parameter rows
        constexpr float LABEL_GAP = 6.f;    // Horizontal gap between "Label:" and the input box
        constexpr unsigned int PARAM_FONT_SIZE = 14;
        constexpr unsigned int TITLE_FONT_SIZE = 17;
        constexpr sf::Vector2f SLOT_SIZE{28.f, 20.f};

        template <typename TNode>
        auto *GetAction(TNode &node, ActionType type)
        {
            using Action = std::conditional_t<std::is_const_v<TNode>, const FlowchartAction, FlowchartAction>;
            if (node.type != FlowchartNodeType::ACTION)
                return static_cast<Action *>(nullptr);

            auto &action = static_cast<Action &>(node);
            return action.actionType == type ? &action : static_cast<Action *>(nullptr);
        }

        template <typename TParams, typename TNode>
        auto *GetActionParams(TNode &node, ActionType type)
        {
            using Result = std::conditional_t<std::is_const_v<TNode>, const TParams, TParams>;
            auto *action = GetAction(node, type);
            return action ? std::get_if<TParams>(&action->actionParams) : static_cast<Result *>(nullptr);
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
                                        TParams defaultParams,
                                        std::function<std::vector<ParamSlot>(const TParams &)> buildSlots,
                                        std::string nodeName = {})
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
            definition.buildSlots = [actionType, buildSlots](const FlowchartNode &node)
            {
                const auto *params = GetActionParams<TParams>(node, actionType);
                return params && buildSlots ? buildSlots(*params) : std::vector<ParamSlot>{};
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
                ActionDestroyTileParams{},
                [](const ActionDestroyTileParams &)
                { return std::vector<ParamSlot>{ParamSlot("Dir", ValueType::DIRECTION)}; }));

            definitions.push_back(MakeActionDefinition<ActionPathfindParams>(
                "pathfind", "Pathfind", ActionType::PATHFIND, sf::Color(66, 133, 214), ActionPathfindParams{},
                [](const ActionPathfindParams &params)
                {
                    if (params.goalIsPosition)
                        return std::vector<ParamSlot>{ParamSlot("Use Pos", ValueType::BOOL),
                                                      ParamSlot("X", ValueType::INT),
                                                      ParamSlot("Y", ValueType::INT)};
                    return std::vector<ParamSlot>{ParamSlot("Use Pos", ValueType::BOOL),
                                                  ParamSlot("Tile ID", ValueType::INT)};
                }));

            definitions.push_back(MakeActionDefinition<ActionPickUpItemParams>(
                "pick_up_item", "Pick Up Item", ActionType::PICK_UP_ITEM, sf::Color(214, 152, 46),
                ActionPickUpItemParams{},
                [](const ActionPickUpItemParams &params)
                {
                    if (params.pickUpInFront)
                        return std::vector<ParamSlot>{ParamSlot("Item ID", ValueType::INT),
                                                      ParamSlot("In Front", ValueType::BOOL),
                                                      ParamSlot("Dir", ValueType::DIRECTION)};
                    return std::vector<ParamSlot>{ParamSlot("Item ID", ValueType::INT),
                                                  ParamSlot("In Front", ValueType::BOOL)};
                },
                "Pick Up Item"));

            definitions.push_back(MakeActionDefinition<ActionWaitParams>(
                "wait", "Wait", ActionType::WAIT, sf::Color(142, 92, 206), ActionWaitParams{.ticks = 60},
                [](const ActionWaitParams &)
                { return std::vector<ParamSlot>{ParamSlot("Ticks", ValueType::INT)}; }));

            return definitions;
        }

        std::vector<sf::Vertex> MakeRectPoly(sf::FloatRect rect, sf::Color color)
        {
            const sf::Vector2f p = rect.position;
            const sf::Vector2f s = rect.size;
            return {
                sf::Vertex{{p.x, p.y}, color, {}},
                sf::Vertex{{p.x + s.x, p.y}, color, {}},
                sf::Vertex{{p.x + s.x, p.y + s.y}, color, {}},
                sf::Vertex{{p.x, p.y + s.y}, color, {}},
            };
        }

        sf::VertexArray FormArr(const std::vector<std::vector<sf::Vertex>> &polys)
        {
            std::size_t totalVerts = 0;
            for (const auto &poly : polys)
                totalVerts += 3 * poly.size();

            sf::VertexArray arr(sf::PrimitiveType::Triangles, totalVerts);
            std::size_t out = 0;
            for (const auto &poly : polys)
            {
                if (poly.empty())
                    continue;

                sf::Vector2f posSum(0.f, 0.f);
                int rSum = 0, gSum = 0, bSum = 0;
                for (const auto &v : poly)
                {
                    posSum += v.position;
                    rSum += v.color.r;
                    gSum += v.color.g;
                    bSum += v.color.b;
                }

                const float count = static_cast<float>(poly.size());
                const sf::Vector2f avgPos = posSum / count;
                const sf::Color avgColor(static_cast<uint8_t>(rSum / poly.size()),
                                         static_cast<uint8_t>(gSum / poly.size()),
                                         static_cast<uint8_t>(bSum / poly.size()));

                for (std::size_t k = 0; k < poly.size(); ++k)
                {
                    const sf::Vertex &curr = poly[k];
                    const sf::Vertex &next = poly[(k + 1) % poly.size()];
                    arr[out++] = sf::Vertex{avgPos, avgColor, {}};
                    arr[out++] = curr;
                    arr[out++] = next;
                }
            }
            return arr;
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

    sf::Color FlowchartEditor::GetNodeColor(const FlowchartNode &node) const
    {
        const auto *definition = FindNodeDefinition(node);
        return definition ? definition->color : sf::Color(120, 125, 135);
    }

    FlowchartEditor::FlowchartEditor(sf::RenderTarget *renderTarget) : renderTarget(renderTarget) {}

    FlowchartEditor::~FlowchartEditor() = default;

    void FlowchartEditor::Hide() {}

    void FlowchartEditor::OpenForHuman(Human *human)
    {
        if (!human)
            return;

        targetHumanId = human->id;
        flowchartDirty = false;

        Serializer writer(Serializer::Mode::WRITE, Serializer::Format::BINARY);
        human->flowchart.Serialize(writer);

        workingFlowchart.nodes.clear();
        workingFlowchart.connections.clear();
        editorNodes.clear();

        Serializer reader(Serializer::Mode::READ, Serializer::Format::BINARY, {}, writer.binary());
        workingFlowchart.Serialize(reader);

        for (auto &nodePtr : workingFlowchart.nodes)
        {
            EditorNode editorNode(nodePtr.get());
            if (const auto *definition = FindNodeDefinition(*nodePtr); definition && definition->buildSlots)
                editorNode.paramSlots = definition->buildSlots(*nodePtr);
            editorNodes.push_back(std::move(editorNode));
        }
    }

    bool FlowchartEditor::Update(double dt, InputState &inputState)
    {
        bool keyboardCaptured = false;
        bool mouseCaptured = false;

        for (auto &editorNode : editorNodes)
        {
            for (auto &slot : editorNode.paramSlots)
            {
                if (slot.valueType == ValueType::BOOL)
                {
                    const Checkbox::Capture cap = slot.checkbox.Update(inputState);
                    keyboardCaptured = keyboardCaptured || cap.keyboard;
                    mouseCaptured = mouseCaptured || cap.mouse;
                }
                else
                {
                    const TextInput::Capture cap = slot.input.Update(inputState);
                    keyboardCaptured = keyboardCaptured || cap.keyboard;
                    mouseCaptured = mouseCaptured || cap.mouse;
                }
            }
        }

        if (!mouseCaptured)
            camera.Update(dt, inputState, renderTarget);

        return keyboardCaptured || mouseCaptured;
    }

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

    void FlowchartEditor::DrawGrid(const ScreenTransform &transform)
    {
        const sf::View view = renderTarget->getView();
        const sf::Vector2f halfSize = view.getSize() * 0.5f;
        const sf::Vector2f center = view.getCenter();

        float step = GRID_SIZE;
        while (step * transform.zoom < 14.f && step < GRID_SIZE * 4096.f)
            step *= 2.f;

        const int x0 = static_cast<int>(std::floor((center.x - halfSize.x) / step));
        const int x1 = static_cast<int>(std::ceil((center.x + halfSize.x) / step));
        const int y0 = static_cast<int>(std::floor((center.y - halfSize.y) / step));
        const int y1 = static_cast<int>(std::ceil((center.y + halfSize.y) / step));

        const sf::Color minorColor(170, 176, 190, 85);
        const sf::Color majorColor(200, 206, 220, 150);

        sf::VertexArray dots(sf::PrimitiveType::Triangles);
        for (int iy = y0; iy <= y1; ++iy)
        {
            for (int ix = x0; ix <= x1; ++ix)
            {
                const bool major = ix % 5 == 0 && iy % 5 == 0;
                const float r = (major ? 2.2f : 1.4f) / transform.zoom;
                const sf::Color color = major ? majorColor : minorColor;
                const float x = ix * step;
                const float y = iy * step;

                const sf::Vertex a{{x - r, y - r}, color, {}}, b{{x + r, y - r}, color, {}};
                const sf::Vertex c{{x + r, y + r}, color, {}}, d{{x - r, y + r}, color, {}};
                for (const sf::Vertex &vertex : {a, b, c, a, c, d})
                    dots.append(vertex);
            }
        }
        renderTarget->draw(dots);
    }

    void FlowchartEditor::Render(InputState &inputState)
    {
        (void)inputState;

        const sf::View originalView = renderTarget->getView();
        camera.SetView(renderTarget);
        const ScreenTransform transform = ComputeScreenTransform();
        if (transform.zoom > 0.0001f && std::isfinite(transform.zoom))
        {
            DrawGrid(transform);

            for (auto &editorNode : editorNodes)
                editorNode.Render(*this, transform);
        }
        renderTarget->setView(originalView);
    }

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

    FlowchartEditor::ParamSlot::ParamSlot(std::string label, ValueType type)
        : label(std::move(label)), valueType(type), input(&defaultFont, PARAM_FONT_SIZE)
    {
        input.SetSize(SLOT_SIZE);
        input.SetFitContent(true);
        input.SetMaxLength(30);
        input.SetValue("test");
    }

    void FlowchartEditor::ParamSlot::Render(FlowchartEditor &editor, const ScreenTransform &transform)
    {
        (void)transform;

        const sf::Vector2f screenPos(editor.renderTarget->mapCoordsToPixel(bounds.position));
        const sf::Vector2f targetSize(editor.renderTarget->getSize());
        const sf::View worldView = editor.renderTarget->getView();
        editor.renderTarget->setView(sf::View(sf::FloatRect({0.f, 0.f}, targetSize)));

        if (valueType == ValueType::BOOL)
        {
            checkbox.SetPosition(screenPos);
            checkbox.Draw(*editor.renderTarget);
        }
        else
        {
            input.SetPosition(screenPos);
            input.Draw(*editor.renderTarget);
        }

        editor.renderTarget->setView(worldView);
    }

    void FlowchartEditor::EditorNode::Render(FlowchartEditor &editor, const ScreenTransform &transform)
    {
        if (!node)
            return;

        // Resolve the node type display name
        const auto *definition = editor.FindNodeDefinition(*node);
        std::string titleStr = (definition && definition->getDisplayName)
                                   ? definition->getDisplayName(*node)
                                   : (node->name.empty() ? "Node" : node->name);

        // Measure title width and height in world units
        sf::Text titleMeasure(defaultFont, titleStr, TITLE_FONT_SIZE);
        const sf::FloatRect titleLocal = titleMeasure.getLocalBounds();
        const float titleWidth = titleLocal.position.x + titleLocal.size.x;
        const float titleHeight = defaultFont.getLineSpacing(TITLE_FONT_SIZE);

        const int slotCount = static_cast<int>(paramSlots.size());
        std::vector<sf::Vector2f> slotSizes(slotCount);
        std::vector<float> labelWidths(slotCount, 0.f);

        const unsigned int scaledParamCharSize =
            std::max(1u, static_cast<unsigned int>(std::round(PARAM_FONT_SIZE * transform.zoom)));

        float maxContentWidth = std::max(SLOT_SIZE.x, titleWidth);
        float slotsHeight = 0.f;
        for (int i = 0; i < slotCount; ++i)
        {
            if (paramSlots[i].valueType == ValueType::BOOL)
            {
                paramSlots[i].checkbox.SetSize(SLOT_SIZE.y * transform.zoom);
                slotSizes[i] = {SLOT_SIZE.y, SLOT_SIZE.y};
            }
            else
            {
                paramSlots[i].input.SetCharacterSize(scaledParamCharSize);
                paramSlots[i].input.SetSize(SLOT_SIZE * transform.zoom);
                slotSizes[i] = paramSlots[i].input.GetSize() / transform.zoom;
            }

            if (!paramSlots[i].label.empty())
            {
                sf::Text labelMeasure(defaultFont, paramSlots[i].label + ":", PARAM_FONT_SIZE);
                const sf::FloatRect lb = labelMeasure.getLocalBounds();
                labelWidths[i] = lb.position.x + lb.size.x;
            }

            const float rowWidth = (labelWidths[i] > 0.f ? labelWidths[i] + LABEL_GAP : 0.f) + slotSizes[i].x;
            maxContentWidth = std::max(maxContentWidth, rowWidth);
            slotsHeight += slotSizes[i].y + (i > 0 ? SLOT_GAP : 0.f);
        }

        const float innerHeight = titleHeight + (slotCount > 0 ? TITLE_GAP + slotsHeight : 0.f);
        const sf::Vector2f nodeSize{maxContentWidth + NODE_MARGIN * 2.f, innerHeight + NODE_MARGIN * 2.f};
        const sf::Vector2f topLeft = node->position - nodeSize * 0.5f;

        // adds a thin divider between title and rest of body
        const sf::Color nodeColor = editor.GetNodeColor(*node);
        const sf::Color dividerColor(
            static_cast<uint8_t>(nodeColor.r * 0.7f),
            static_cast<uint8_t>(nodeColor.g * 0.7f),
            static_cast<uint8_t>(nodeColor.b * 0.7f),
            nodeColor.a);

        const float dividerWidth = nodeSize.x * 0.8f;
        const float dividerHeight = 1.5f;
        const float dividerX = topLeft.x + (nodeSize.x - dividerWidth) * 0.5f;
        const float dividerY = topLeft.y + NODE_MARGIN + titleHeight + (TITLE_GAP - dividerHeight) * 0.3f;

        // Draw outer node polygon + divider line together
        editor.renderTarget->draw(FormArr({MakeRectPoly({topLeft, nodeSize}, nodeColor),
                                           MakeRectPoly({{dividerX, dividerY}, {dividerWidth, dividerHeight}}, dividerColor)}));

        // Draw centered black node title and parameter labels in crisp screen pixels
        const sf::Vector2f targetSize(editor.renderTarget->getSize());
        const sf::View worldView = editor.renderTarget->getView();
        const unsigned int scaledTitleCharSize =
            std::max(1u, static_cast<unsigned int>(std::round(TITLE_FONT_SIZE * transform.zoom)));

        const sf::Vector2f titleScreenCenter(
            editor.renderTarget->mapCoordsToPixel({node->position.x, topLeft.y + NODE_MARGIN + titleHeight * 0.5f}));

        editor.renderTarget->setView(sf::View(sf::FloatRect({0.f, 0.f}, targetSize)));
        sf::Text titleText(defaultFont, titleStr, scaledTitleCharSize);
        titleText.setFillColor(sf::Color::Black);
        const sf::FloatRect tb = titleText.getLocalBounds();
        titleText.setPosition({titleScreenCenter.x - (tb.position.x + tb.size.x * 0.5f),
                               titleScreenCenter.y - (tb.position.y + tb.size.y * 0.5f)});
        editor.renderTarget->draw(titleText);
        editor.renderTarget->setView(worldView);

        // Position and draw each parameter label + white input box
        float cursorY = topLeft.y + NODE_MARGIN + titleHeight + TITLE_GAP;
        for (int i = 0; i < slotCount; ++i)
        {
            const float labelOffset = labelWidths[i] > 0.f ? labelWidths[i] + LABEL_GAP : 0.f;

            if (labelWidths[i] > 0.f)
            {
                const sf::Vector2f labelScreenPos(editor.renderTarget->mapCoordsToPixel(
                    {topLeft.x + NODE_MARGIN, cursorY + slotSizes[i].y * 0.5f}));

                editor.renderTarget->setView(sf::View(sf::FloatRect({0.f, 0.f}, targetSize)));
                sf::Text labelText(defaultFont, paramSlots[i].label + ":", scaledParamCharSize);
                labelText.setFillColor(sf::Color::Black);
                const sf::FloatRect lb = labelText.getLocalBounds();
                labelText.setPosition({labelScreenPos.x - lb.position.x,
                                       labelScreenPos.y - (lb.position.y + lb.size.y * 0.5f)});
                editor.renderTarget->draw(labelText);
                editor.renderTarget->setView(worldView);
            }

            paramSlots[i].bounds = sf::FloatRect({topLeft.x + NODE_MARGIN + labelOffset, cursorY}, slotSizes[i]);
            paramSlots[i].Render(editor, transform);
            cursorY += slotSizes[i].y + SLOT_GAP;
        }
    }
}