#include "FlowchartEditor.hpp"
#include "../Main.hpp"
#include "Utils.hpp"

#include <SFML/Graphics/VertexArray.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <utility>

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
        constexpr float SUB_SLOT_GAP = 8.f; // Horizontal gap between inline sub-slots (e.g. x and y)
        constexpr float LABEL_GAP = 6.f;    // Horizontal gap between "Label:" and the input box
        constexpr unsigned int PARAM_FONT_SIZE = 14;
        constexpr unsigned int TITLE_FONT_SIZE = 17;
        constexpr sf::Vector2f SLOT_SIZE{28.f, 20.f};

        struct DirectionOption
        {
            const char *label;
            const char *value;
        };

        constexpr std::array<DirectionOption, 5> DIRECTION_OPTIONS{{
            {"Up", "0"},
            {"Right", "1"},
            {"Down", "2"},
            {"Left", "3"},
            {"Current Direction", "4"},
        }};

        // RAII guard that switches to a 1:1 screen-pixel view and restores the previous view on exit.
        class ScreenSpaceScope
        {
        public:
            explicit ScreenSpaceScope(sf::RenderTarget &target)
                : target_(target), previousView_(target.getView())
            {
                const sf::Vector2f targetSize(target_.getSize());
                target_.setView(sf::View(sf::FloatRect({0.f, 0.f}, targetSize)));
            }

            ~ScreenSpaceScope() { target_.setView(previousView_); }

            ScreenSpaceScope(const ScreenSpaceScope &) = delete;
            ScreenSpaceScope &operator=(const ScreenSpaceScope &) = delete;

        private:
            sf::RenderTarget &target_;
            sf::View previousView_;
        };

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

        bool IsValidZoom(float zoom)
        {
            return zoom > 0.0001f && std::isfinite(zoom);
        }

        unsigned int ComputeScaledCharSize(unsigned int baseSize, float zoom)
        {
            return std::max(1u, static_cast<unsigned int>(std::round(baseSize * zoom)));
        }

        float MeasureTextWidth(const std::string &text, unsigned int charSize)
        {
            sf::Text measured(defaultFont, text, charSize);
            const sf::FloatRect bounds = measured.getLocalBounds();
            return bounds.position.x + bounds.size.x;
        }

        bool HaveSameSlotStructure(const std::vector<ParamSlot> &a, const std::vector<ParamSlot> &b)
        {
            if (a.size() != b.size())
                return false;

            for (std::size_t i = 0; i < a.size(); ++i)
            {
                if (a[i].label != b[i].label || a[i].valueType != b[i].valueType)
                    return false;
                if (!HaveSameSlotStructure(a[i].subSlots, b[i].subSlots))
                    return false;
            }
            return true;
        }

        Dropdown CreateDirectionDropdown()
        {
            Dropdown dropdown(defaultFont);
            dropdown.SetHeight(SLOT_SIZE.y);
            dropdown.SetCharacterSize(PARAM_FONT_SIZE);
            dropdown.SetBackgroundColor(sf::Color::White);
            dropdown.SetListColor(sf::Color::White);
            dropdown.SetTextColor(sf::Color::Black);
            dropdown.SetPlaceholderColor(sf::Color(110, 110, 110));
            dropdown.SetHighlightColor(sf::Color(210, 228, 255));
            dropdown.SetBorderColor(sf::Color(90, 90, 95));

            for (const DirectionOption &option : DIRECTION_OPTIONS)
                dropdown.AddItem(option.label, option.value);

            dropdown.SetSelectedIndex(0);
            return dropdown;
        }

        TextInput CreateIntegerInput()
        {
            TextInput input(&defaultFont, PARAM_FONT_SIZE);
            input.SetSize(SLOT_SIZE);
            input.SetFitContent(true);
            input.SetType(TextInput::Type::Integer);
            input.SetMaxLength(10);
            input.SetValue("0");
            return input;
        }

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
        Definition MakeActionDefinition(
            std::string id, std::string displayName, ActionType actionType, sf::Color color,
            TParams defaultParams,
            std::function<std::vector<ParamSlot>(const TParams &)> buildSlots,
            std::function<void(TParams &, const std::vector<ParamSlot> &)> applySlots,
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
            definition.applySlots = [actionType, applySlots](FlowchartNode &node, const std::vector<ParamSlot> &slots)
            {
                if (auto *params = GetActionParams<TParams>(node, actionType); params && applySlots)
                    applySlots(*params, slots);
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
                [](const ActionDestroyTileParams &params)
                {
                    ParamSlot dir("Dir", ValueType::DIRECTION);
                    dir.SetDirection(params.direction);
                    return std::vector<ParamSlot>{std::move(dir)};
                },
                [](ActionDestroyTileParams &params, const std::vector<ParamSlot> &slots)
                {
                    if (!slots.empty())
                        params.direction = std::max(0, slots[0].GetDirection());
                }));

            definitions.push_back(MakeActionDefinition<ActionPathfindParams>(
                "pathfind", "Pathfind", ActionType::PATHFIND, sf::Color(66, 133, 214), ActionPathfindParams{},
                [](const ActionPathfindParams &params)
                {
                    ParamSlot usePos("Use Pos", ValueType::BOOL);
                    usePos.SetBool(params.goalIsPosition);

                    if (params.goalIsPosition)
                        return std::vector<ParamSlot>{std::move(usePos), ParamSlot::Coordinate("", params.goalPos)};

                    ParamSlot tileId("Tile ID", ValueType::INT);
                    tileId.SetInt(static_cast<int>(params.goalType));
                    return std::vector<ParamSlot>{std::move(usePos), std::move(tileId)};
                },
                [](ActionPathfindParams &params, const std::vector<ParamSlot> &slots)
                {
                    if (slots.empty())
                        return;

                    const bool wasPosition = params.goalIsPosition;
                    params.goalIsPosition = slots[0].GetBool();

                    // Only read the target slot when the mode didn't just flip this frame;
                    // when it flips, preserve the stored goalPos / goalType so the rebuilt
                    // slot displays the previously saved value.
                    if (params.goalIsPosition == wasPosition && slots.size() >= 2)
                    {
                        if (params.goalIsPosition)
                            params.goalPos = slots[1].GetCoordinate();
                        else
                            params.goalType = static_cast<uint16_t>(std::clamp(
                                slots[1].GetInt(), 0, static_cast<int>(std::numeric_limits<uint16_t>::max())));
                    }
                }));

            definitions.push_back(MakeActionDefinition<ActionPickUpItemParams>(
                "pick_up_item", "Pick Up Item", ActionType::PICK_UP_ITEM, sf::Color(214, 152, 46),
                ActionPickUpItemParams{},
                [](const ActionPickUpItemParams &params)
                {
                    ParamSlot itemId("Item ID", ValueType::INT);
                    itemId.SetInt(static_cast<int>(params.type));

                    ParamSlot inFront("In Front", ValueType::BOOL);
                    inFront.SetBool(params.pickUpInFront);

                    if (params.pickUpInFront)
                    {
                        ParamSlot dir("Dir", ValueType::DIRECTION);
                        dir.SetDirection(static_cast<int>(params.direction));
                        return std::vector<ParamSlot>{std::move(itemId), std::move(inFront), std::move(dir)};
                    }
                    return std::vector<ParamSlot>{std::move(itemId), std::move(inFront)};
                },
                [](ActionPickUpItemParams &params, const std::vector<ParamSlot> &slots)
                {
                    if (slots.size() < 2)
                        return;

                    params.type = static_cast<ItemData::ItemType>(std::max(0, slots[0].GetInt()));
                    const bool wasInFront = params.pickUpInFront;
                    params.pickUpInFront = slots[1].GetBool();

                    if (params.pickUpInFront && wasInFront && slots.size() >= 3)
                        params.direction = static_cast<uint8_t>(std::clamp(slots[2].GetDirection(), 0, 255));
                },
                "Pick Up Item"));

            definitions.push_back(MakeActionDefinition<ActionWaitParams>(
                "wait", "Wait", ActionType::WAIT, sf::Color(142, 92, 206), ActionWaitParams{.ticks = 60},
                [](const ActionWaitParams &params)
                {
                    ParamSlot ticks("Ticks", ValueType::INT);
                    ticks.SetInt(params.ticks);
                    return std::vector<ParamSlot>{std::move(ticks)};
                },
                [](ActionWaitParams &params, const std::vector<ParamSlot> &slots)
                {
                    if (!slots.empty())
                        params.ticks = slots[0].GetInt();
                }));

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

    // -------------------------------------------------------------------------
    // Node Definitions
    // -------------------------------------------------------------------------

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

    // -------------------------------------------------------------------------
    // FlowchartEditor Lifecycle, Update & Render
    // -------------------------------------------------------------------------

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

        SyncNodeLayouts();
    }

    bool FlowchartEditor::Update(double dt, InputState &inputState)
    {
        SyncNodeLayouts();

        bool keyboardCaptured = false;
        bool mouseCaptured = false;
        ScopedMouseBlock mouseGuard(inputState);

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

        // 2. Update all remaining parameter controls recursively.
        for (auto &editorNode : editorNodes)
        {
            for (auto &slot : editorNode.paramSlots)
                accumulate(slot.UpdateRemainingWidgets(inputState, handledSlots));
        }

        // 3. Push any edited slot values back into the underlying FlowchartNode and rebuild dynamic slots if needed.
        bool anyNodeChanged = false;
        for (auto &editorNode : editorNodes)
        {
            if (editorNode.SyncWithNode(*this))
                anyNodeChanged = true;
        }
        if (anyNodeChanged)
        {
            flowchartDirty = true;
            SyncNodeLayouts();
        }

        if (!mouseCaptured)
            camera.Update(dt, inputState, renderTarget);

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

    void FlowchartEditor::SyncNodeLayouts()
    {
        if (!renderTarget)
            return;

        const sf::View originalView = renderTarget->getView();
        camera.SetView(renderTarget);
        const ScreenTransform transform = ComputeScreenTransform();
        if (IsValidZoom(transform.zoom))
        {
            for (auto &editorNode : editorNodes)
                editorNode.UpdateLayout(*this, transform);
        }
        renderTarget->setView(originalView);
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
        if (!renderTarget)
            return;

        const sf::View originalView = renderTarget->getView();
        camera.SetView(renderTarget);
        const ScreenTransform transform = ComputeScreenTransform();
        if (IsValidZoom(transform.zoom))
        {
            for (auto &editorNode : editorNodes)
                editorNode.UpdateLayout(*this, transform);

            DrawGrid(transform);

            for (const auto &editorNode : editorNodes)
                editorNode.Render(*this, transform);

            // Overlay pass: render open dropdown menus on top of all nodes and slots.
            ScreenSpaceScope screenScope(*renderTarget);
            for (const auto &editorNode : editorNodes)
            {
                for (const auto &slot : editorNode.paramSlots)
                    slot.DrawOverlay(*renderTarget);
            }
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

    // -------------------------------------------------------------------------
    // ParamSlot
    // -------------------------------------------------------------------------

    FlowchartEditor::ParamSlot::ParamSlot(std::string label, ValueType type)
        : label(std::move(label)), valueType(type)
    {
        switch (valueType)
        {
        case ValueType::BOOL:
            widget_.emplace<Checkbox>();
            break;

        case ValueType::DIRECTION:
            widget_.emplace<Dropdown>(CreateDirectionDropdown());
            break;

        case ValueType::COORDINATE:
            subSlots.reserve(2);
            subSlots.emplace_back("x", ValueType::INT);
            subSlots.emplace_back("y", ValueType::INT);
            break;

        case ValueType::INT:
        default:
            widget_.emplace<TextInput>(CreateIntegerInput());
            break;
        }
    }

    FlowchartEditor::ParamSlot FlowchartEditor::ParamSlot::Coordinate(std::string label, sf::Vector2i initial)
    {
        ParamSlot slot(std::move(label), ValueType::COORDINATE);
        slot.SetCoordinate(initial);
        return slot;
    }

    bool FlowchartEditor::ParamSlot::ConsumeDirty()
    {
        bool wasDirty = std::exchange(dirty_, false);
        for (ParamSlot &child : subSlots)
        {
            if (child.ConsumeDirty())
                wasDirty = true;
        }
        for (ParamSlot &arg : binding.argumentSlots)
        {
            if (arg.ConsumeDirty())
                wasDirty = true;
        }
        return wasDirty;
    }

    void FlowchartEditor::ParamSlot::SetInt(int value)
    {
        if (auto *input = std::get_if<TextInput>(&widget_))
            input->SetValue(std::to_string(std::max(0, value)));
    }

    int FlowchartEditor::ParamSlot::GetInt() const
    {
        const auto *input = std::get_if<TextInput>(&widget_);
        if (!input)
            return 0;

        const std::string &text = input->GetValue();
        if (text.empty())
            return 0;

        char *end = nullptr;
        const long long parsed = std::strtoll(text.c_str(), &end, 10);
        if (end == text.c_str() || *end != '\0')
            return 0;

        return static_cast<int>(std::clamp<long long>(
            parsed,
            std::numeric_limits<int>::min(),
            std::numeric_limits<int>::max()));
    }

    void FlowchartEditor::ParamSlot::SetBool(bool value)
    {
        if (auto *checkbox = std::get_if<Checkbox>(&widget_))
            checkbox->SetChecked(value);
    }

    bool FlowchartEditor::ParamSlot::GetBool() const
    {
        const auto *checkbox = std::get_if<Checkbox>(&widget_);
        return checkbox ? checkbox->GetChecked() : false;
    }

    void FlowchartEditor::ParamSlot::SetDirection(int directionIndex)
    {
        if (auto *dropdown = std::get_if<Dropdown>(&widget_))
            dropdown->SetSelectedIndex(directionIndex);
    }

    int FlowchartEditor::ParamSlot::GetDirection() const
    {
        const auto *dropdown = std::get_if<Dropdown>(&widget_);
        return dropdown ? dropdown->GetSelectedIndex() : -1;
    }

    void FlowchartEditor::ParamSlot::SetCoordinate(sf::Vector2i value)
    {
        if (subSlots.size() >= 2)
        {
            subSlots[0].SetInt(value.x);
            subSlots[1].SetInt(value.y);
        }
    }

    sf::Vector2i FlowchartEditor::ParamSlot::GetCoordinate() const
    {
        if (subSlots.size() >= 2)
            return {subSlots[0].GetInt(), subSlots[1].GetInt()};
        return {0, 0};
    }

    float FlowchartEditor::ParamSlot::GetLabelWorldWidth() const
    {
        return label.empty() ? 0.f : MeasureTextWidth(label + ":", PARAM_FONT_SIZE);
    }

    sf::Vector2f FlowchartEditor::ParamSlot::MeasureWorldSize(const ScreenTransform &transform)
    {
        const unsigned int scaledCharSize = ComputeScaledCharSize(PARAM_FONT_SIZE, transform.zoom);

        if (HasBoundValue())
        {
            const std::string &pillLabel = binding.displayLabel.empty() ? std::string("var") : binding.displayLabel;
            const float textW = MeasureTextWidth(pillLabel, PARAM_FONT_SIZE);
            float contentW = std::max(SLOT_SIZE.x, textW + 12.f);
            float contentH = SLOT_SIZE.y;

            for (std::size_t i = 0; i < binding.argumentSlots.size(); ++i)
            {
                const float argLabelW = binding.argumentSlots[i].GetLabelWorldWidth();
                const sf::Vector2f argSize = binding.argumentSlots[i].MeasureWorldSize(transform);
                contentW += SUB_SLOT_GAP + (argLabelW > 0.f ? argLabelW + LABEL_GAP : 0.f) + argSize.x;
                contentH = std::max(contentH, argSize.y);
            }

            bounds.size = {contentW, contentH};
            return bounds.size;
        }

        if (IsComposite())
        {
            float totalWidth = 0.f;
            float maxHeight = SLOT_SIZE.y;

            for (std::size_t i = 0; i < subSlots.size(); ++i)
            {
                const float childLabelW = subSlots[i].GetLabelWorldWidth();
                const sf::Vector2f childSize = subSlots[i].MeasureWorldSize(transform);
                const float itemWidth = (childLabelW > 0.f ? childLabelW + LABEL_GAP : 0.f) + childSize.x;

                totalWidth += itemWidth + (i > 0 ? SUB_SLOT_GAP : 0.f);
                maxHeight = std::max(maxHeight, childSize.y);
            }

            bounds.size = {std::max(SLOT_SIZE.x, totalWidth), maxHeight};
            return bounds.size;
        }

        if (auto *checkbox = std::get_if<Checkbox>(&widget_))
        {
            checkbox->SetSize(SLOT_SIZE.y * transform.zoom);
            bounds.size = {SLOT_SIZE.y, SLOT_SIZE.y};
            return bounds.size;
        }

        if (auto *dropdown = std::get_if<Dropdown>(&widget_))
        {
            const float scaledHeight = std::max(1.f, SLOT_SIZE.y * transform.zoom);
            float maxOptionPixelWidth = 0.f;
            for (const DirectionOption &option : DIRECTION_OPTIONS)
                maxOptionPixelWidth = std::max(maxOptionPixelWidth, MeasureTextWidth(option.label, scaledCharSize));

            // Account for Dropdown's left padding (0.3h), right arrow zone (1.0h), and breathing room.
            const float minPixelWidth = SLOT_SIZE.x * transform.zoom;
            const float fittedPixelWidth = maxOptionPixelWidth + scaledHeight * 1.7f + 8.f;
            const float scaledWidth = std::max(minPixelWidth, fittedPixelWidth);

            dropdown->SetCharacterSize(scaledCharSize);
            dropdown->SetWidth(scaledWidth);
            dropdown->SetHeight(scaledHeight);
            bounds.size = {scaledWidth / transform.zoom, SLOT_SIZE.y};
            return bounds.size;
        }

        if (auto *input = std::get_if<TextInput>(&widget_))
        {
            input->SetCharacterSize(scaledCharSize);
            input->SetSize(SLOT_SIZE * transform.zoom);
            bounds.size = input->GetSize() / transform.zoom;
            return bounds.size;
        }

        bounds.size = SLOT_SIZE;
        return bounds.size;
    }

    void FlowchartEditor::ParamSlot::ArrangeLayout(sf::Vector2f topLeft, const sf::RenderTarget &target,
                                                   const ScreenTransform &transform)
    {
        bounds.position = topLeft;
        screenPos_ = sf::Vector2f(target.mapCoordsToPixel(bounds.position));

        if (HasBoundValue())
        {
            const std::string &pillLabel = binding.displayLabel.empty() ? std::string("var") : binding.displayLabel;
            float cursorX = topLeft.x + MeasureTextWidth(pillLabel, PARAM_FONT_SIZE) + 12.f;

            for (ParamSlot &arg : binding.argumentSlots)
            {
                cursorX += SUB_SLOT_GAP;
                const float argLabelW = arg.GetLabelWorldWidth();
                if (argLabelW > 0.f)
                {
                    const sf::Vector2f argLabelWorld{cursorX, topLeft.y + bounds.size.y * 0.5f};
                    arg.SetLabelScreenPosition(sf::Vector2f(target.mapCoordsToPixel(argLabelWorld)));
                    cursorX += argLabelW + LABEL_GAP;
                }
                const float argY = topLeft.y + (bounds.size.y - arg.bounds.size.y) * 0.5f;
                arg.ArrangeLayout({cursorX, argY}, target, transform);
                cursorX += arg.bounds.size.x;
            }
            return;
        }

        if (IsComposite())
        {
            float cursorX = topLeft.x;
            for (std::size_t i = 0; i < subSlots.size(); ++i)
            {
                ParamSlot &child = subSlots[i];
                const float childLabelW = child.GetLabelWorldWidth();
                if (childLabelW > 0.f)
                {
                    const sf::Vector2f childLabelWorld{cursorX, topLeft.y + bounds.size.y * 0.5f};
                    child.SetLabelScreenPosition(sf::Vector2f(target.mapCoordsToPixel(childLabelWorld)));
                    cursorX += childLabelW + LABEL_GAP;
                }

                const float childY = topLeft.y + (bounds.size.y - child.bounds.size.y) * 0.5f;
                child.ArrangeLayout({cursorX, childY}, target, transform);
                cursorX += child.bounds.size.x + SUB_SLOT_GAP;
            }
            return;
        }

        if (auto *checkbox = std::get_if<Checkbox>(&widget_))
            checkbox->SetPosition(screenPos_);
        else if (auto *dropdown = std::get_if<Dropdown>(&widget_))
            dropdown->SetPosition(screenPos_);
        else if (auto *input = std::get_if<TextInput>(&widget_))
            input->SetPosition(screenPos_);
    }

    FlowchartEditor::ParamSlot *FlowchartEditor::ParamSlot::FindSlotAt(sf::Vector2f worldPos,
                                                                       std::optional<ValueType> requiredType)
    {
        return const_cast<ParamSlot *>(
            static_cast<const ParamSlot *>(this)->FindSlotAt(worldPos, requiredType));
    }

    const FlowchartEditor::ParamSlot *FlowchartEditor::ParamSlot::FindSlotAt(sf::Vector2f worldPos,
                                                                             std::optional<ValueType> requiredType) const
    {
        // Check innermost slots first so individual coordinate components (x / y) take priority over their container.
        if (HasBoundValue())
        {
            for (const ParamSlot &arg : binding.argumentSlots)
            {
                if (const ParamSlot *hit = arg.FindSlotAt(worldPos, requiredType))
                    return hit;
            }
        }
        else if (IsComposite())
        {
            for (const ParamSlot &child : subSlots)
            {
                if (const ParamSlot *hit = child.FindSlotAt(worldPos, requiredType))
                    return hit;
            }
        }

        if (bounds.contains(worldPos) && (!requiredType || valueType == *requiredType))
            return this;

        return nullptr;
    }

    FlowchartEditor::WidgetCapture FlowchartEditor::ParamSlot::UpdatePriorityOverlays(
        InputState &inputState, std::vector<const ParamSlot *> &handled)
    {
        WidgetCapture total;

        if (HasBoundValue())
        {
            for (ParamSlot &arg : binding.argumentSlots)
            {
                const WidgetCapture cap = arg.UpdatePriorityOverlays(inputState, handled);
                total.keyboard = total.keyboard || cap.keyboard;
                total.mouse = total.mouse || cap.mouse;
            }
            return total;
        }

        if (IsComposite())
        {
            for (ParamSlot &child : subSlots)
            {
                const WidgetCapture cap = child.UpdatePriorityOverlays(inputState, handled);
                total.keyboard = total.keyboard || cap.keyboard;
                total.mouse = total.mouse || cap.mouse;
            }
            return total;
        }

        if (auto *dropdown = std::get_if<Dropdown>(&widget_); dropdown && dropdown->IsOpen())
        {
            const int prevIndex = dropdown->GetSelectedIndex();
            const Dropdown::Capture cap = dropdown->Update(inputState);
            if (dropdown->GetSelectedIndex() != prevIndex)
                MarkDirty();
            if (cap.mouse)
                inputState.mouseIsBlocked = true;
            handled.push_back(this);
            return {cap.keyboard, cap.mouse};
        }

        return total;
    }

    FlowchartEditor::WidgetCapture FlowchartEditor::ParamSlot::UpdateRemainingWidgets(
        InputState &inputState, const std::vector<const ParamSlot *> &handled)
    {
        WidgetCapture total;

        if (HasBoundValue())
        {
            for (ParamSlot &arg : binding.argumentSlots)
            {
                const WidgetCapture cap = arg.UpdateRemainingWidgets(inputState, handled);
                total.keyboard = total.keyboard || cap.keyboard;
                total.mouse = total.mouse || cap.mouse;
            }
            return total;
        }

        if (IsComposite())
        {
            for (ParamSlot &child : subSlots)
            {
                const WidgetCapture cap = child.UpdateRemainingWidgets(inputState, handled);
                total.keyboard = total.keyboard || cap.keyboard;
                total.mouse = total.mouse || cap.mouse;
            }
            return total;
        }

        if (std::find(handled.begin(), handled.end(), this) != handled.end())
            return total;

        if (auto *checkbox = std::get_if<Checkbox>(&widget_))
        {
            const bool prevChecked = checkbox->GetChecked();
            const Checkbox::Capture cap = checkbox->Update(inputState);
            if (checkbox->GetChecked() != prevChecked)
                MarkDirty();
            if (cap.mouse)
                inputState.mouseIsBlocked = true;
            return {cap.keyboard, cap.mouse};
        }

        if (auto *dropdown = std::get_if<Dropdown>(&widget_))
        {
            const int prevIndex = dropdown->GetSelectedIndex();
            const Dropdown::Capture cap = dropdown->Update(inputState);
            if (dropdown->GetSelectedIndex() != prevIndex)
                MarkDirty();
            if (cap.mouse)
                inputState.mouseIsBlocked = true;
            return {cap.keyboard, cap.mouse};
        }

        if (auto *input = std::get_if<TextInput>(&widget_))
        {
            const bool wasFocused = input->IsFocused();
            const std::string prevValue = input->GetValue();
            const TextInput::Capture cap = input->Update(inputState);
            if (valueType == ValueType::INT)
            {
                const bool committed = (wasFocused && !input->IsFocused()) ||
                                       (input->IsFocused() && inputState.Pressed(sf::Keyboard::Key::Enter));
                if (committed && input->GetValue().empty())
                    input->SetValue("0");
            }
            if (input->GetValue() != prevValue)
                MarkDirty();
            if (cap.mouse)
                inputState.mouseIsBlocked = true;
            return {cap.keyboard, cap.mouse};
        }

        return total;
    }

    void FlowchartEditor::ParamSlot::DrawBase(sf::RenderTarget &target, unsigned int scaledCharSize) const
    {
        if (!label.empty())
        {
            sf::Text labelText(defaultFont, label + ":", scaledCharSize);
            labelText.setFillColor(sf::Color::Black);
            const sf::FloatRect lb = labelText.getLocalBounds();
            labelText.setPosition({labelScreenPos_.x - lb.position.x,
                                   labelScreenPos_.y - (lb.position.y + lb.size.y * 0.5f)});
            target.draw(labelText);
        }

        if (HasBoundValue())
        {
            const sf::Vector2f brScreen(target.mapCoordsToPixel(bounds.position + bounds.size));
            const sf::Vector2f pixelSize = brScreen - screenPos_;

            sf::RectangleShape pill(pixelSize);
            pill.setPosition(screenPos_);
            pill.setFillColor(sf::Color(255, 140, 26));
            pill.setOutlineThickness(-1.5f);
            pill.setOutlineColor(sf::Color(160, 75, 0));
            target.draw(pill);

            const std::string &pillLabel = binding.displayLabel.empty() ? std::string("var") : binding.displayLabel;
            sf::Text text(defaultFont, pillLabel, scaledCharSize);
            text.setFillColor(sf::Color::White);
            const sf::FloatRect tb = text.getLocalBounds();
            text.setPosition({screenPos_.x + 6.f - tb.position.x,
                              screenPos_.y + (pixelSize.y - (tb.position.y + tb.size.y)) * 0.5f});
            target.draw(text);

            for (const ParamSlot &arg : binding.argumentSlots)
                arg.DrawBase(target, scaledCharSize);
        }
        else if (IsComposite())
        {
            for (const ParamSlot &child : subSlots)
                child.DrawBase(target, scaledCharSize);
        }
        else if (const auto *checkbox = std::get_if<Checkbox>(&widget_))
        {
            checkbox->Draw(target);
        }
        else if (const auto *dropdown = std::get_if<Dropdown>(&widget_))
        {
            if (!dropdown->IsOpen())
                dropdown->Draw(target);
        }
        else if (const auto *input = std::get_if<TextInput>(&widget_))
        {
            input->Draw(target);
        }

        if (dropHighlighted_)
        {
            const sf::Vector2f brScreen(target.mapCoordsToPixel(bounds.position + bounds.size));
            sf::RectangleShape ring(brScreen - screenPos_);
            ring.setPosition(screenPos_);
            ring.setFillColor(sf::Color::Transparent);
            ring.setOutlineThickness(2.f);
            ring.setOutlineColor(sf::Color(255, 230, 80));
            target.draw(ring);
        }
    }

    void FlowchartEditor::ParamSlot::DrawOverlay(sf::RenderTarget &target) const
    {
        if (HasBoundValue())
        {
            for (const ParamSlot &arg : binding.argumentSlots)
                arg.DrawOverlay(target);
            return;
        }

        if (IsComposite())
        {
            for (const ParamSlot &child : subSlots)
                child.DrawOverlay(target);
            return;
        }

        if (const auto *dropdown = std::get_if<Dropdown>(&widget_); dropdown && dropdown->IsOpen())
            dropdown->Draw(target);
    }

    // -------------------------------------------------------------------------
    // EditorNode
    // -------------------------------------------------------------------------

    FlowchartEditor::ParamSlot *FlowchartEditor::EditorNode::FindSlotAt(sf::Vector2f worldPos,
                                                                        std::optional<ValueType> requiredType)
    {
        return const_cast<ParamSlot *>(
            static_cast<const EditorNode *>(this)->FindSlotAt(worldPos, requiredType));
    }

    const FlowchartEditor::ParamSlot *FlowchartEditor::EditorNode::FindSlotAt(sf::Vector2f worldPos,
                                                                              std::optional<ValueType> requiredType) const
    {
        if (!bounds.contains(worldPos))
            return nullptr;

        for (const ParamSlot &slot : paramSlots)
        {
            if (const ParamSlot *hit = slot.FindSlotAt(worldPos, requiredType))
                return hit;
        }
        return nullptr;
    }

    bool FlowchartEditor::EditorNode::SyncWithNode(const FlowchartEditor &editor)
    {
        bool anyDirty = false;
        for (ParamSlot &slot : paramSlots)
        {
            if (slot.ConsumeDirty())
                anyDirty = true;
        }
        if (!anyDirty || !node)
            return false;

        if (const auto *definition = editor.FindNodeDefinition(*node))
        {
            if (definition->applySlots)
                definition->applySlots(*node, paramSlots);

            if (definition->buildSlots)
            {
                std::vector<ParamSlot> rebuilt = definition->buildSlots(*node);
                if (!HaveSameSlotStructure(paramSlots, rebuilt))
                    paramSlots = std::move(rebuilt);
            }
        }
        return true;
    }

    void FlowchartEditor::EditorNode::UpdateLayout(const FlowchartEditor &editor, const ScreenTransform &transform)
    {
        if (!node)
            return;

        const auto *definition = editor.FindNodeDefinition(*node);
        const std::string titleStr = (definition && definition->getDisplayName)
                                         ? definition->getDisplayName(*node)
                                         : (node->name.empty() ? "Node" : node->name);

        const float titleWidth = MeasureTextWidth(titleStr, TITLE_FONT_SIZE);
        const float titleHeight = defaultFont.getLineSpacing(TITLE_FONT_SIZE);

        const std::size_t slotCount = paramSlots.size();
        std::vector<sf::Vector2f> slotSizes(slotCount);
        std::vector<float> labelWidths(slotCount, 0.f);

        float maxContentWidth = std::max(SLOT_SIZE.x, titleWidth);
        float slotsHeight = 0.f;

        for (std::size_t i = 0; i < slotCount; ++i)
        {
            slotSizes[i] = paramSlots[i].MeasureWorldSize(transform);
            labelWidths[i] = paramSlots[i].GetLabelWorldWidth();

            const float rowWidth = (labelWidths[i] > 0.f ? labelWidths[i] + LABEL_GAP : 0.f) + slotSizes[i].x;
            maxContentWidth = std::max(maxContentWidth, rowWidth);
            slotsHeight += slotSizes[i].y + (i > 0 ? SLOT_GAP : 0.f);
        }

        const float innerHeight = titleHeight + (slotCount > 0 ? TITLE_GAP + slotsHeight : 0.f);
        const sf::Vector2f nodeSize{maxContentWidth + NODE_MARGIN * 2.f, innerHeight + NODE_MARGIN * 2.f};
        const sf::Vector2f topLeft = node->position - nodeSize * 0.5f;
        bounds = sf::FloatRect(topLeft, nodeSize);

        float cursorY = topLeft.y + NODE_MARGIN + titleHeight + TITLE_GAP;
        for (std::size_t i = 0; i < slotCount; ++i)
        {
            if (labelWidths[i] > 0.f)
            {
                const sf::Vector2f labelWorld{topLeft.x + NODE_MARGIN, cursorY + slotSizes[i].y * 0.5f};
                paramSlots[i].SetLabelScreenPosition(
                    sf::Vector2f(editor.renderTarget->mapCoordsToPixel(labelWorld)));
            }

            const float labelOffset = labelWidths[i] > 0.f ? labelWidths[i] + LABEL_GAP : 0.f;
            paramSlots[i].ArrangeLayout({topLeft.x + NODE_MARGIN + labelOffset, cursorY},
                                        *editor.renderTarget, transform);
            cursorY += slotSizes[i].y + SLOT_GAP;
        }
    }

    void FlowchartEditor::EditorNode::Render(const FlowchartEditor &editor, const ScreenTransform &transform) const
    {
        if (!node)
            return;

        const auto *definition = editor.FindNodeDefinition(*node);
        const std::string titleStr = (definition && definition->getDisplayName)
                                         ? definition->getDisplayName(*node)
                                         : (node->name.empty() ? "Node" : node->name);

        const float titleHeight = defaultFont.getLineSpacing(TITLE_FONT_SIZE);
        const sf::Vector2f topLeft = bounds.position;
        const sf::Vector2f nodeSize = bounds.size;

        // Draw node background and title divider in world space.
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

        editor.renderTarget->draw(FormArr({
            MakeRectPoly({topLeft, nodeSize}, nodeColor),
            MakeRectPoly({{dividerX, dividerY}, {dividerWidth, dividerHeight}}, dividerColor),
        }));

        const sf::Vector2f titleScreenCenter(
            editor.renderTarget->mapCoordsToPixel({node->position.x, topLeft.y + NODE_MARGIN + titleHeight * 0.5f}));

        const unsigned int scaledTitleCharSize = ComputeScaledCharSize(TITLE_FONT_SIZE, transform.zoom);
        const unsigned int scaledParamCharSize = ComputeScaledCharSize(PARAM_FONT_SIZE, transform.zoom);

        ScreenSpaceScope screenScope(*editor.renderTarget);

        sf::Text titleText(defaultFont, titleStr, scaledTitleCharSize);
        titleText.setFillColor(sf::Color::Black);
        const sf::FloatRect tb = titleText.getLocalBounds();
        titleText.setPosition({titleScreenCenter.x - (tb.position.x + tb.size.x * 0.5f),
                               titleScreenCenter.y - (tb.position.y + tb.size.y * 0.5f)});
        editor.renderTarget->draw(titleText);

        for (const ParamSlot &slot : paramSlots)
            slot.DrawBase(*editor.renderTarget, scaledParamCharSize);
    }
}