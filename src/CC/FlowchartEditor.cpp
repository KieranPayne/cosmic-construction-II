#include "FlowchartEditor.hpp"
#include "../Main.hpp"
#include "Utils.hpp"

#include <SFML/Graphics/CircleShape.hpp>
#include <SFML/Graphics/VertexArray.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <limits>
#include <queue>
#include <stdexcept>
#include <type_traits>
#include <unordered_map>
#include <utility>

namespace cc
{
    namespace
    {
        using Editor = FlowchartEditor;
        using BendKind = Editor::ConnectionBendKind;
        using Definition = Editor::NodeEditorDefinition;
        using ParamSlot = Editor::ParamSlot;
        using RoutedConnection = Editor::RoutedConnection;
        using ValueType = Editor::ValueType;
        using Waypoint = Editor::ConnectionWaypoint;

        constexpr float GRID_SIZE = 20.f;
        constexpr float NODE_MARGIN = 12.f; // Margin around all contents inside a node
        constexpr float TITLE_GAP = 8.f;    // Vertical gap below the node title
        constexpr float SLOT_GAP = 6.f;     // Vertical gap between parameter rows
        constexpr float SUB_SLOT_GAP = 8.f; // Horizontal gap between inline sub-slots (e.g. x and y)
        constexpr float LABEL_GAP = 6.f;    // Horizontal gap between "Label:" and the input box

        constexpr float PIN_RADIUS = 5.5f;
        constexpr float PIN_HIT_RADIUS = 10.f;
        constexpr float PIN_OUTLINE_THICKNESS = 1.5f;
        constexpr float PIN_PORT_CLEARANCE = 14.f;
        constexpr float NODE_OBSTACLE_PADDING = 12.f; // > GRID_SIZE * 0.5f so no grid step can cross a padded node

        constexpr float CONNECTION_THICKNESS = 4.f;
        constexpr float CONNECTION_HIT_DISTANCE = 9.f;
        constexpr float USER_BEND_RADIUS = 4.5f;

        constexpr sf::Color CONNECTION_COLOR(220, 226, 238);
        constexpr sf::Color PREVIEW_CONNECTION_COLOR(255, 222, 110);
        constexpr sf::Color USER_BEND_COLOR(255, 200, 70);
        constexpr sf::Color PIN_FILL_COLOR(235, 240, 248);
        constexpr sf::Color PIN_HIGHLIGHT_COLOR(255, 222, 95);
        constexpr sf::Color PIN_OUTLINE_COLOR(32, 36, 44);

        constexpr unsigned int PARAM_FONT_SIZE = 14;
        constexpr unsigned int TITLE_FONT_SIZE = 17;
        constexpr sf::Vector2f SLOT_SIZE{28.f, 20.f};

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

        bool IsValidZoom(float zoom)
        {
            return zoom > 0.0001f && std::isfinite(zoom);
        }

        sf::Vector2f SnapToGrid(sf::Vector2f position)
        {
            return {
                std::round(position.x / GRID_SIZE) * GRID_SIZE,
                std::round(position.y / GRID_SIZE) * GRID_SIZE};
        }

        sf::Vector2i WorldToGridCell(sf::Vector2f position)
        {
            return {
                static_cast<int>(std::round(position.x / GRID_SIZE)),
                static_cast<int>(std::round(position.y / GRID_SIZE))};
        }

        sf::Vector2f GridCellToWorld(sf::Vector2i cell)
        {
            return {cell.x * GRID_SIZE, cell.y * GRID_SIZE};
        }

        float DistanceSquared(sf::Vector2f a, sf::Vector2f b)
        {
            const sf::Vector2f d = b - a;
            return d.x * d.x + d.y * d.y;
        }

        float DistancePointToSegment(sf::Vector2f point, sf::Vector2f a, sf::Vector2f b)
        {
            const sf::Vector2f ab = b - a;
            const float lenSq = ab.x * ab.x + ab.y * ab.y;
            if (lenSq <= 0.0001f)
                return std::sqrt(DistanceSquared(point, a));

            const float t = std::clamp(((point.x - a.x) * ab.x + (point.y - a.y) * ab.y) / lenSq, 0.f, 1.f);
            const sf::Vector2f projection = a + ab * t;
            return std::sqrt(DistanceSquared(point, projection));
        }

        sf::FloatRect ExpandRect(sf::FloatRect rect, float padding)
        {
            return sf::FloatRect(
                {rect.position.x - padding, rect.position.y - padding},
                {rect.size.x + padding * 2.f, rect.size.y + padding * 2.f});
        }

        struct GridState
        {
            int x = 0;
            int y = 0;
            int dir = 0;

            bool operator==(const GridState &other) const
            {
                return x == other.x && y == other.y && dir == other.dir;
            }
        };

        struct GridStateHash
        {
            std::size_t operator()(const GridState &s) const noexcept
            {
                std::size_t h = std::hash<int>{}(s.x);
                h ^= std::hash<int>{}(s.y) + 0x9e3779b9u + (h << 6) + (h >> 2);
                h ^= std::hash<int>{}(s.dir) + 0x9e3779b9u + (h << 6) + (h >> 2);
                return h;
            }
        };

        // Routes an orthogonal grid path between two grid cells while avoiding padded node obstacles.
        std::vector<sf::Vector2f> FindGridAvoidanceCorners(sf::Vector2i startCell,
                                                           sf::Vector2i goalCell,
                                                           const std::vector<sf::FloatRect> &obstacles)
        {
            if (startCell == goalCell)
                return {};

            auto isCellBlocked = [&](sf::Vector2i cell) -> bool
            {
                if (cell == startCell || cell == goalCell)
                    return false;

                const sf::Vector2f worldPos = GridCellToWorld(cell);
                for (const sf::FloatRect &obstacle : obstacles)
                {
                    if (obstacle.contains(worldPos))
                        return true;
                }
                return false;
            };

            int minX = std::min(startCell.x, goalCell.x);
            int maxX = std::max(startCell.x, goalCell.x);
            int minY = std::min(startCell.y, goalCell.y);
            int maxY = std::max(startCell.y, goalCell.y);

            for (const sf::FloatRect &obstacle : obstacles)
            {
                minX = std::min(minX, static_cast<int>(std::floor(obstacle.position.x / GRID_SIZE)));
                maxX = std::max(maxX, static_cast<int>(std::ceil((obstacle.position.x + obstacle.size.x) / GRID_SIZE)));
                minY = std::min(minY, static_cast<int>(std::floor(obstacle.position.y / GRID_SIZE)));
                maxY = std::max(maxY, static_cast<int>(std::ceil((obstacle.position.y + obstacle.size.y) / GRID_SIZE)));
            }

            constexpr int SEARCH_MARGIN_CELLS = 10;
            minX -= SEARCH_MARGIN_CELLS;
            maxX += SEARCH_MARGIN_CELLS;
            minY -= SEARCH_MARGIN_CELLS;
            maxY += SEARCH_MARGIN_CELLS;

            constexpr std::array<sf::Vector2i, 4> DIRS{{{0, 1}, {1, 0}, {0, -1}, {-1, 0}}};
            constexpr int STEP_COST = 10;
            constexpr int TURN_PENALTY = 3;
            constexpr int START_DIR = 4;
            constexpr int MAX_EXPANSIONS = 12000;

            struct QueueNode
            {
                int fScore = 0;
                int gScore = 0;
                GridState state;

                bool operator>(const QueueNode &other) const { return fScore > other.fScore; }
            };

            auto heuristic = [&](int x, int y) -> int
            {
                return STEP_COST * (std::abs(x - goalCell.x) + std::abs(y - goalCell.y));
            };

            std::priority_queue<QueueNode, std::vector<QueueNode>, std::greater<QueueNode>> openSet;
            std::unordered_map<GridState, int, GridStateHash> bestG;
            std::unordered_map<GridState, GridState, GridStateHash> cameFrom;

            const GridState startState{startCell.x, startCell.y, START_DIR};
            bestG[startState] = 0;
            openSet.push({heuristic(startCell.x, startCell.y), 0, startState});

            GridState goalState{};
            bool found = false;
            int expansions = 0;

            while (!openSet.empty() && expansions++ < MAX_EXPANSIONS)
            {
                const QueueNode current = openSet.top();
                openSet.pop();

                const auto bestIt = bestG.find(current.state);
                if (bestIt != bestG.end() && current.gScore > bestIt->second)
                    continue;

                if (current.state.x == goalCell.x && current.state.y == goalCell.y)
                {
                    goalState = current.state;
                    found = true;
                    break;
                }

                for (int nextDir = 0; nextDir < 4; ++nextDir)
                {
                    const int nx = current.state.x + DIRS[nextDir].x;
                    const int ny = current.state.y + DIRS[nextDir].y;
                    if (nx < minX || nx > maxX || ny < minY || ny > maxY)
                        continue;

                    if (isCellBlocked({nx, ny}))
                        continue;

                    const int turnCost = (current.state.dir != START_DIR && current.state.dir != nextDir) ? TURN_PENALTY : 0;
                    const int tentativeG = current.gScore + STEP_COST + turnCost;
                    const GridState nextState{nx, ny, nextDir};

                    const auto nextBest = bestG.find(nextState);
                    if (nextBest == bestG.end() || tentativeG < nextBest->second)
                    {
                        bestG[nextState] = tentativeG;
                        cameFrom[nextState] = current.state;
                        openSet.push({tentativeG + heuristic(nx, ny), tentativeG, nextState});
                    }
                }
            }

            if (!found)
                return {};

            std::vector<sf::Vector2i> reversedCells;
            GridState trace = goalState;
            while (true)
            {
                reversedCells.push_back({trace.x, trace.y});
                if (trace == startState)
                    break;
                trace = cameFrom[trace];
            }

            std::reverse(reversedCells.begin(), reversedCells.end());

            // Compress collinear steps down to corner waypoints only (excluding startCell and goalCell).
            std::vector<sf::Vector2f> corners;
            for (std::size_t i = 1; i + 1 < reversedCells.size(); ++i)
            {
                const sf::Vector2i dPrev = reversedCells[i] - reversedCells[i - 1];
                const sf::Vector2i dNext = reversedCells[i + 1] - reversedCells[i];
                if (dPrev != dNext)
                    corners.push_back(GridCellToWorld(reversedCells[i]));
            }
            return corners;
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

        bool MatchesDescriptors(const std::vector<ParamSlot> &slots,
                                const std::vector<ParamDescriptor> &descriptors)
        {
            if (slots.size() != descriptors.size())
                return false;

            for (std::size_t i = 0; i < slots.size(); ++i)
            {
                if (slots[i].label != descriptors[i].label || slots[i].valueType != descriptors[i].type)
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
                ActionDestroyTileParams{}));

            definitions.push_back(MakeActionDefinition<ActionPathfindParams>(
                "pathfind", "Pathfind", ActionType::PATHFIND, sf::Color(66, 133, 214),
                ActionPathfindParams{}));

            definitions.push_back(MakeActionDefinition<ActionPickUpItemParams>(
                "pick_up_item", "Pick Up Item", ActionType::PICK_UP_ITEM, sf::Color(214, 152, 46),
                ActionPickUpItemParams{}, "Pick Up Item"));

            definitions.push_back(MakeActionDefinition<ActionWaitParams>(
                "wait", "Wait", ActionType::WAIT, sf::Color(142, 92, 206),
                ActionWaitParams{.ticks = 60}));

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

    void FlowchartEditor::Hide()
    {
        if (targetHuman && flowchartDirty)
        {
            Serializer writer(Serializer::Mode::WRITE, Serializer::Format::BINARY);
            workingFlowchart.Serialize(writer);

            targetHuman->flowchart.nodes.clear();
            targetHuman->flowchart.connections.clear();

            Serializer reader(Serializer::Mode::READ, Serializer::Format::BINARY, {}, writer.binary());
            targetHuman->flowchart.Serialize(reader);
        }

        targetHuman = nullptr;
        targetHumanId = 0;
        flowchartDirty = false;
        routesDirty = false;
        draggedNode = nullptr;
        dragOffset = {0.f, 0.f};
        pendingConnection.reset();
        hoveredInputNodeIndex.reset();
        hoveredOutputNodeIndex.reset();
    }

    void FlowchartEditor::OpenForHuman(Human *human)
    {
        if (!human)
            return;

        targetHuman = human;
        targetHumanId = human->id;
        flowchartDirty = false;
        routesDirty = true;
        draggedNode = nullptr;
        dragOffset = {0.f, 0.f};
        pendingConnection.reset();
        hoveredInputNodeIndex.reset();
        hoveredOutputNodeIndex.reset();

        Serializer writer(Serializer::Mode::WRITE, Serializer::Format::BINARY);
        human->flowchart.Serialize(writer);

        workingFlowchart.nodes.clear();
        workingFlowchart.connections.clear();
        editorNodes.clear();
        routedConnections.clear();

        Serializer reader(Serializer::Mode::READ, Serializer::Format::BINARY, {}, writer.binary());
        workingFlowchart.Serialize(reader);

        for (auto &nodePtr : workingFlowchart.nodes)
        {
            EditorNode editorNode(nodePtr.get());
            editorNode.RebuildSlots();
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

        if (draggedNode || pendingConnection)
            mouseGuard.Block();

        if (renderTarget)
            UpdateHoverStates(ScreenToWorld(sf::Vector2i(inputState.mousePosition)));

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

        // 3. Rebuild dynamic slots if any toggle changed a node's required parameter list.
        bool anyNodeChanged = false;
        for (auto &editorNode : editorNodes)
        {
            if (editorNode.SyncWithNode())
                anyNodeChanged = true;
        }
        if (anyNodeChanged)
        {
            flowchartDirty = true;
            routesDirty = true;
            SyncNodeLayouts();
        }

        // 4. Create connections by clicking an outgoing pin and wiring to another node (with optional mid-drag bends).
        UpdateConnectionCreation(inputState, mouseCaptured);
        if (mouseCaptured)
            mouseGuard.Block();

        // 5. Drag nodes when clicked outside of pins and parameter slots, snapping to grid points.
        UpdateNodeDrag(inputState, mouseCaptured);
        if (mouseCaptured)
            mouseGuard.Block();

        // 6. Click an existing connection segment to insert a grid-snapped user bend.
        UpdateConnectionClick(inputState, mouseCaptured);
        if (mouseCaptured)
            mouseGuard.Block();

        if (renderTarget)
            UpdateHoverStates(ScreenToWorld(sf::Vector2i(inputState.mousePosition)));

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

    sf::Vector2f FlowchartEditor::ScreenToWorld(sf::Vector2i screenPos)
    {
        const sf::View originalView = renderTarget->getView();
        camera.SetView(renderTarget);
        const sf::Vector2f worldPos = renderTarget->mapPixelToCoords(screenPos);
        renderTarget->setView(originalView);
        return worldPos;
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
            EnsureRoutesUpdated();
        }
        renderTarget->setView(originalView);
    }

    void FlowchartEditor::EnsureRoutesUpdated()
    {
        const std::size_t count = workingFlowchart.connections.size();
        if (!routesDirty && routedConnections.size() == count)
            return;

        routedConnections.resize(count);
        const std::size_t nodeCount = editorNodes.size();

        for (std::size_t i = 0; i < count; ++i)
        {
            const FlowchartConnection *connection = workingFlowchart.connections[i].get();
            if (!connection || connection->outputIndex < 0 || connection->inputIndex < 0)
            {
                routedConnections[i].waypoints.clear();
                continue;
            }

            const auto fromIdx = static_cast<std::size_t>(connection->outputIndex);
            const auto toIdx = static_cast<std::size_t>(connection->inputIndex);
            if (fromIdx >= nodeCount || toIdx >= nodeCount || !editorNodes[fromIdx].node || !editorNodes[toIdx].node)
            {
                routedConnections[i].waypoints.clear();
                continue;
            }

            routedConnections[i] = BuildRoutedConnection(
                editorNodes[fromIdx].GetOutputPinPosition(),
                connection->bendPoints,
                editorNodes[toIdx].GetInputPinPosition(),
                true);
        }

        routesDirty = false;
    }

    int FlowchartEditor::FindNodeIndexAt(sf::Vector2f worldPos) const
    {
        for (int i = static_cast<int>(editorNodes.size()) - 1; i >= 0; --i)
        {
            if (editorNodes[i].node && editorNodes[i].bounds.contains(worldPos))
                return i;
        }
        return -1;
    }

    int FlowchartEditor::FindInputPinNodeAt(sf::Vector2f worldPos) const
    {
        for (int i = static_cast<int>(editorNodes.size()) - 1; i >= 0; --i)
        {
            if (editorNodes[i].node && editorNodes[i].IsInputPinHit(worldPos, PIN_HIT_RADIUS))
                return i;
        }
        return -1;
    }

    int FlowchartEditor::FindOutputPinNodeAt(sf::Vector2f worldPos) const
    {
        for (int i = static_cast<int>(editorNodes.size()) - 1; i >= 0; --i)
        {
            if (editorNodes[i].node && editorNodes[i].IsOutputPinHit(worldPos, PIN_HIT_RADIUS))
                return i;
        }
        return -1;
    }

    void FlowchartEditor::UpdateHoverStates(sf::Vector2f mouseWorldPos)
    {
        hoveredInputNodeIndex.reset();
        hoveredOutputNodeIndex.reset();

        if (pendingConnection)
        {
            int targetIdx = FindInputPinNodeAt(mouseWorldPos);
            if (targetIdx < 0)
                targetIdx = FindNodeIndexAt(mouseWorldPos);

            if (targetIdx >= 0 && targetIdx != pendingConnection->outputNodeIndex)
                hoveredInputNodeIndex = targetIdx;
            return;
        }

        const int outIdx = FindOutputPinNodeAt(mouseWorldPos);
        if (outIdx >= 0)
            hoveredOutputNodeIndex = outIdx;
    }

    RoutedConnection FlowchartEditor::BuildRoutedConnection(sf::Vector2f startPin,
                                                            const std::vector<sf::Vector2f> &userBends,
                                                            sf::Vector2f endPoint,
                                                            bool endIsInputPin) const
    {
        std::vector<sf::FloatRect> obstacles;
        obstacles.reserve(editorNodes.size());
        for (const EditorNode &editorNode : editorNodes)
        {
            if (editorNode.node)
                obstacles.push_back(ExpandRect(editorNode.bounds, NODE_OBSTACLE_PADDING));
        }

        const sf::Vector2f startPort{
            SnapToGrid(startPin).x,
            std::ceil((startPin.y + PIN_PORT_CLEARANCE) / GRID_SIZE) * GRID_SIZE};

        const sf::Vector2f endPort = endIsInputPin
                                         ? sf::Vector2f{
                                               SnapToGrid(endPoint).x,
                                               std::floor((endPoint.y - PIN_PORT_CLEARANCE) / GRID_SIZE) * GRID_SIZE}
                                         : SnapToGrid(endPoint);

        struct Anchor
        {
            sf::Vector2f position;
            bool isUserBend = false;
        };

        std::vector<Anchor> anchors;
        anchors.reserve(userBends.size() + 2);
        anchors.push_back({startPort, false});
        for (const sf::Vector2f &userBend : userBends)
            anchors.push_back({SnapToGrid(userBend), true});
        anchors.push_back({endPort, false});

        RoutedConnection routed;
        auto pushUniqueWaypoint = [&routed](sf::Vector2f pos, BendKind kind, std::size_t userSegIdx)
        {
            if (!routed.waypoints.empty() && DistanceSquared(routed.waypoints.back().position, pos) < 0.01f)
            {
                if (kind == BendKind::User)
                {
                    routed.waypoints.back().kind = BendKind::User;
                    routed.waypoints.back().userSegmentIndex = userSegIdx;
                }
                return;
            }
            routed.waypoints.push_back({pos, kind, userSegIdx});
        };

        if (DistanceSquared(startPin, startPort) > 0.01f)
            pushUniqueWaypoint(startPort, BendKind::Pathfinding, 0);

        for (std::size_t i = 0; i + 1 < anchors.size(); ++i)
        {
            const std::size_t userSegIdx = i;
            const std::vector<sf::Vector2f> autoCorners = FindGridAvoidanceCorners(
                WorldToGridCell(anchors[i].position),
                WorldToGridCell(anchors[i + 1].position),
                obstacles);

            for (const sf::Vector2f &corner : autoCorners)
                pushUniqueWaypoint(corner, BendKind::Pathfinding, userSegIdx);

            if (anchors[i + 1].isUserBend)
                pushUniqueWaypoint(anchors[i + 1].position, BendKind::User, userSegIdx + 1);
        }

        const std::size_t lastUserSeg = userBends.size();
        if (endIsInputPin && DistanceSquared(endPort, endPoint) > 0.01f)
            pushUniqueWaypoint(endPort, BendKind::Pathfinding, lastUserSeg);

        return routed;
    }

    void FlowchartEditor::CommitConnection(int outputNodeIndex, int inputNodeIndex, std::vector<sf::Vector2f> bendPoints)
    {
        if (outputNodeIndex < 0 || inputNodeIndex < 0 || outputNodeIndex == inputNodeIndex)
            return;

        // Replace bends if a connection between these two nodes already exists; otherwise create a new one.
        for (auto &existing : workingFlowchart.connections)
        {
            if (existing && existing->outputIndex == outputNodeIndex && existing->inputIndex == inputNodeIndex)
            {
                existing->bendPoints = std::move(bendPoints);
                flowchartDirty = true;
                routesDirty = true;
                EnsureRoutesUpdated();
                return;
            }
        }

        auto connection = std::make_unique<FlowchartConnection>();
        connection->outputIndex = outputNodeIndex;
        connection->inputIndex = inputNodeIndex;
        connection->bendPoints = std::move(bendPoints);
        workingFlowchart.connections.push_back(std::move(connection));

        flowchartDirty = true;
        routesDirty = true;
        EnsureRoutesUpdated();
    }

    void FlowchartEditor::UpdateConnectionCreation(InputState &inputState, bool &mouseCaptured)
    {
        if (!renderTarget)
            return;

        const sf::Vector2f mouseWorldPos = ScreenToWorld(sf::Vector2i(inputState.mousePosition));

        if (pendingConnection)
        {
            mouseCaptured = true;

            if (inputState.Pressed(sf::Mouse::Button::Right) || inputState.Pressed(sf::Keyboard::Key::Escape))
            {
                pendingConnection.reset();
                hoveredInputNodeIndex.reset();
                return;
            }

            const int sourceIdx = pendingConnection->outputNodeIndex;
            if (sourceIdx < 0 || static_cast<std::size_t>(sourceIdx) >= editorNodes.size() || !editorNodes[sourceIdx].node)
            {
                pendingConnection.reset();
                return;
            }

            const sf::Vector2f startPin = editorNodes[sourceIdx].GetOutputPinPosition();
            if (!editorNodes[sourceIdx].IsOutputPinHit(mouseWorldPos, PIN_HIT_RADIUS))
                pendingConnection->draggedAwayFromPin = true;

            UpdateHoverStates(mouseWorldPos);

            const bool hasValidTarget = hoveredInputNodeIndex.has_value();
            const sf::Vector2f previewEnd = hasValidTarget
                                                ? editorNodes[*hoveredInputNodeIndex].GetInputPinPosition()
                                                : mouseWorldPos;

            pendingConnection->routed = BuildRoutedConnection(
                startPin,
                pendingConnection->bendPoints,
                previewEnd,
                hasValidTarget);

            // Releasing after dragging onto a valid destination node completes the connection immediately.
            if (inputState.Released(sf::Mouse::Button::Left) && pendingConnection->draggedAwayFromPin && hasValidTarget)
            {
                const int targetIdx = *hoveredInputNodeIndex;
                std::vector<sf::Vector2f> bends = std::move(pendingConnection->bendPoints);
                pendingConnection.reset();
                hoveredInputNodeIndex.reset();
                CommitConnection(sourceIdx, targetIdx, std::move(bends));
                return;
            }

            // Clicking either finishes the connection on a destination node or inserts a grid-snapped bend midway.
            if (inputState.Pressed(sf::Mouse::Button::Left))
            {
                if (hasValidTarget)
                {
                    const int targetIdx = *hoveredInputNodeIndex;
                    std::vector<sf::Vector2f> bends = std::move(pendingConnection->bendPoints);
                    pendingConnection.reset();
                    hoveredInputNodeIndex.reset();
                    CommitConnection(sourceIdx, targetIdx, std::move(bends));
                    return;
                }

                const sf::Vector2f snappedBend = SnapToGrid(mouseWorldPos);
                if (pendingConnection->bendPoints.empty() ||
                    DistanceSquared(pendingConnection->bendPoints.back(), snappedBend) > 0.01f)
                {
                    pendingConnection->bendPoints.push_back(snappedBend);
                    pendingConnection->routed = BuildRoutedConnection(
                        startPin,
                        pendingConnection->bendPoints,
                        previewEnd,
                        hasValidTarget);
                }
            }
            return;
        }

        if (mouseCaptured || inputState.mouseIsBlocked || !inputState.Pressed(sf::Mouse::Button::Left))
            return;

        const int outputNodeIdx = FindOutputPinNodeAt(mouseWorldPos);
        if (outputNodeIdx < 0)
            return;

        PendingConnection created;
        created.outputNodeIndex = outputNodeIdx;
        created.routed = BuildRoutedConnection(
            editorNodes[outputNodeIdx].GetOutputPinPosition(),
            created.bendPoints,
            mouseWorldPos,
            false);

        pendingConnection = std::move(created);
        mouseCaptured = true;
    }

    void FlowchartEditor::UpdateNodeDrag(InputState &inputState, bool &mouseCaptured)
    {
        if (!renderTarget)
            return;

        if (draggedNode)
        {
            if (!inputState.Down(sf::Mouse::Button::Left))
            {
                draggedNode = nullptr;
                return;
            }

            mouseCaptured = true;
            const sf::Vector2f mouseWorldPos = ScreenToWorld(sf::Vector2i(inputState.mousePosition));
            const sf::Vector2f snappedPos = SnapToGrid(mouseWorldPos + dragOffset);
            if (draggedNode->position != snappedPos)
            {
                draggedNode->position = snappedPos;
                flowchartDirty = true;
                routesDirty = true;
                SyncNodeLayouts();
            }
            return;
        }

        if (mouseCaptured || inputState.mouseIsBlocked || !inputState.Pressed(sf::Mouse::Button::Left))
            return;

        const sf::Vector2f mouseWorldPos = ScreenToWorld(sf::Vector2i(inputState.mousePosition));
        for (auto it = editorNodes.rbegin(); it != editorNodes.rend(); ++it)
        {
            if (!it->node || !it->bounds.contains(mouseWorldPos))
                continue;

            // Only drag when clicking the node body itself, not a pin or parameter input box.
            if (it->IsInputPinHit(mouseWorldPos, PIN_HIT_RADIUS) ||
                it->IsOutputPinHit(mouseWorldPos, PIN_HIT_RADIUS) ||
                it->FindSlotAt(mouseWorldPos) != nullptr)
            {
                return;
            }

            draggedNode = it->node;
            dragOffset = draggedNode->position - mouseWorldPos;
            mouseCaptured = true;
            return;
        }
    }

    void FlowchartEditor::UpdateConnectionClick(InputState &inputState, bool &mouseCaptured)
    {
        if (!renderTarget || mouseCaptured || inputState.mouseIsBlocked || !inputState.Pressed(sf::Mouse::Button::Left))
            return;

        const sf::Vector2f mouseWorldPos = ScreenToWorld(sf::Vector2i(inputState.mousePosition));

        // Do not intercept clicks on pins or node bodies.
        if (FindInputPinNodeAt(mouseWorldPos) >= 0 ||
            FindOutputPinNodeAt(mouseWorldPos) >= 0 ||
            FindNodeIndexAt(mouseWorldPos) >= 0)
        {
            return;
        }

        EnsureRoutesUpdated();

        float bestDistance = CONNECTION_HIT_DISTANCE;
        int bestConnectionIndex = -1;
        std::size_t bestUserSegmentIndex = 0;

        const std::size_t count = std::min(workingFlowchart.connections.size(), routedConnections.size());
        const std::size_t nodeCount = editorNodes.size();

        for (std::size_t i = 0; i < count; ++i)
        {
            const FlowchartConnection *connection = workingFlowchart.connections[i].get();
            if (!connection || connection->outputIndex < 0 || connection->inputIndex < 0)
                continue;

            const auto fromIdx = static_cast<std::size_t>(connection->outputIndex);
            const auto toIdx = static_cast<std::size_t>(connection->inputIndex);
            if (fromIdx >= nodeCount || toIdx >= nodeCount || !editorNodes[fromIdx].node || !editorNodes[toIdx].node)
                continue;

            const RoutedConnection &routed = routedConnections[i];
            sf::Vector2f prevPoint = editorNodes[fromIdx].GetOutputPinPosition();

            for (const Waypoint &wp : routed.waypoints)
            {
                const float dist = DistancePointToSegment(mouseWorldPos, prevPoint, wp.position);
                if (dist < bestDistance)
                {
                    bestDistance = dist;
                    bestConnectionIndex = static_cast<int>(i);
                    bestUserSegmentIndex = wp.userSegmentIndex;
                }
                prevPoint = wp.position;
            }

            const float lastDist = DistancePointToSegment(
                mouseWorldPos, prevPoint, editorNodes[toIdx].GetInputPinPosition());
            if (lastDist < bestDistance)
            {
                bestDistance = lastDist;
                bestConnectionIndex = static_cast<int>(i);
                bestUserSegmentIndex = connection->bendPoints.size();
            }
        }

        if (bestConnectionIndex < 0)
            return;

        FlowchartConnection *hitConnection = workingFlowchart.connections[bestConnectionIndex].get();
        const sf::Vector2f snappedBend = SnapToGrid(mouseWorldPos);
        const std::size_t insertIdx = std::min(bestUserSegmentIndex, hitConnection->bendPoints.size());

        const bool duplicatesPrev = insertIdx > 0 &&
                                    DistanceSquared(hitConnection->bendPoints[insertIdx - 1], snappedBend) < 0.01f;
        const bool duplicatesNext = insertIdx < hitConnection->bendPoints.size() &&
                                    DistanceSquared(hitConnection->bendPoints[insertIdx], snappedBend) < 0.01f;

        if (!duplicatesPrev && !duplicatesNext)
        {
            hitConnection->bendPoints.insert(
                hitConnection->bendPoints.begin() + static_cast<std::ptrdiff_t>(insertIdx),
                snappedBend);
            flowchartDirty = true;
            routesDirty = true;
            EnsureRoutesUpdated();
        }

        mouseCaptured = true;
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

    void FlowchartEditor::DrawRoutedConnection(const RoutedConnection &routed, sf::Color color) const
    {
        if (routed.waypoints.size() < 2)
            return;

        for (std::size_t i = 0; i + 1 < routed.waypoints.size(); ++i)
        {
            DrawLine(renderTarget,
                     routed.waypoints[i].position,
                     routed.waypoints[i + 1].position,
                     color,
                     CONNECTION_THICKNESS);
        }

        // Fill corner joints smoothly and highlight user-placed bends distinctly from pathfinding bends.
        const float autoJointRadius = CONNECTION_THICKNESS * 0.5f;
        sf::CircleShape joint(autoJointRadius, 16);
        joint.setOrigin({autoJointRadius, autoJointRadius});
        joint.setFillColor(color);

        sf::CircleShape userHandle(USER_BEND_RADIUS, 16);
        userHandle.setOrigin({USER_BEND_RADIUS, USER_BEND_RADIUS});
        userHandle.setFillColor(USER_BEND_COLOR);
        userHandle.setOutlineThickness(1.2f);
        userHandle.setOutlineColor(PIN_OUTLINE_COLOR);

        for (std::size_t i = 1; i + 1 < routed.waypoints.size(); ++i)
        {
            const Waypoint &wp = routed.waypoints[i];
            if (wp.kind == BendKind::User)
            {
                userHandle.setPosition(wp.position);
                renderTarget->draw(userHandle);
            }
            else
            {
                joint.setPosition(wp.position);
                renderTarget->draw(joint);
            }
        }
    }

    void FlowchartEditor::DrawConnections(sf::Vector2f mouseScreenPos) const
    {
        const std::size_t nodeCount = editorNodes.size();
        const std::size_t count = std::min(workingFlowchart.connections.size(), routedConnections.size());

        auto drawFull = [&](sf::Vector2f startPin, const RoutedConnection &inner, sf::Vector2f endPoint, sf::Color color)
        {
            RoutedConnection full;
            full.waypoints.reserve(inner.waypoints.size() + 2);
            full.waypoints.push_back({startPin, BendKind::Pathfinding, 0});
            full.waypoints.insert(full.waypoints.end(), inner.waypoints.begin(), inner.waypoints.end());
            const std::size_t lastSeg = inner.waypoints.empty() ? 0 : inner.waypoints.back().userSegmentIndex;
            full.waypoints.push_back({endPoint, BendKind::Pathfinding, lastSeg});
            DrawRoutedConnection(full, color);
        };

        for (std::size_t i = 0; i < count; ++i)
        {
            const FlowchartConnection *connection = workingFlowchart.connections[i].get();
            if (!connection || connection->outputIndex < 0 || connection->inputIndex < 0)
                continue;

            const auto fromIdx = static_cast<std::size_t>(connection->outputIndex);
            const auto toIdx = static_cast<std::size_t>(connection->inputIndex);
            if (fromIdx >= nodeCount || toIdx >= nodeCount || !editorNodes[fromIdx].node || !editorNodes[toIdx].node)
                continue;

            drawFull(editorNodes[fromIdx].GetOutputPinPosition(),
                     routedConnections[i],
                     editorNodes[toIdx].GetInputPinPosition(),
                     CONNECTION_COLOR);
        }

        if (pendingConnection && pendingConnection->outputNodeIndex >= 0 &&
            static_cast<std::size_t>(pendingConnection->outputNodeIndex) < nodeCount)
        {
            const EditorNode &sourceNode = editorNodes[pendingConnection->outputNodeIndex];
            if (sourceNode.node)
            {
                const bool hasTarget = hoveredInputNodeIndex.has_value();
                const sf::Vector2f endPoint = hasTarget
                                                  ? editorNodes[*hoveredInputNodeIndex].GetInputPinPosition()
                                                  : SnapToGrid(renderTarget->mapPixelToCoords(sf::Vector2i(mouseScreenPos)));
                const RoutedConnection routed = BuildRoutedConnection(
                    sourceNode.GetOutputPinPosition(),
                    pendingConnection->bendPoints,
                    endPoint,
                    hasTarget);

                drawFull(sourceNode.GetOutputPinPosition(), routed, endPoint, PREVIEW_CONNECTION_COLOR);
            }
        }
    }

    void FlowchartEditor::Render(InputState &inputState)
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
            EnsureRoutesUpdated();

            DrawGrid(transform);
            DrawConnections(inputState.mousePosition);

            for (int i = 0; i < static_cast<int>(editorNodes.size()); ++i)
            {
                const bool highlightIn = hoveredInputNodeIndex.has_value() && *hoveredInputNodeIndex == i;
                const bool highlightOut = (hoveredOutputNodeIndex.has_value() && *hoveredOutputNodeIndex == i) ||
                                          (pendingConnection && pendingConnection->outputNodeIndex == i);
                editorNodes[i].Render(*this, transform, highlightIn, highlightOut);
            }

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

    FlowchartEditor::ParamSlot FlowchartEditor::ParamSlot::FromDescriptor(const ParamDescriptor &descriptor)
    {
        ParamSlot slot(descriptor.label, descriptor.type);
        slot.RebindTarget(descriptor.target);
        slot.SyncFromTarget();
        return slot;
    }

    FlowchartEditor::ParamSlot FlowchartEditor::ParamSlot::Coordinate(std::string label, sf::Vector2i initial)
    {
        ParamSlot slot(std::move(label), ValueType::COORDINATE);
        slot.SetCoordinate(initial);
        return slot;
    }

    void FlowchartEditor::ParamSlot::RebindTarget(const ParamDescriptor::Target &target)
    {
        target_ = target;

        if (valueType == ValueType::COORDINATE && subSlots.size() >= 2)
        {
            if (const auto *coord = std::get_if<ParamDescriptor::CoordinateTarget>(&target_); coord && coord->param)
            {
                Param<sf::Vector2i> *vecParam = coord->param;
                subSlots[0].RebindTarget(ParamDescriptor::IntTarget{
                    [vecParam]() -> int
                    { return vecParam->literal.x; },
                    [vecParam](int v)
                    { vecParam->literal.x = v; },
                    &vecParam->xVarName});
                subSlots[1].RebindTarget(ParamDescriptor::IntTarget{
                    [vecParam]() -> int
                    { return vecParam->literal.y; },
                    [vecParam](int v)
                    { vecParam->literal.y = v; },
                    &vecParam->yVarName});
            }
        }
    }

    std::string *FlowchartEditor::ParamSlot::GetBoundVarNamePtr() const
    {
        if (const auto *intTarget = std::get_if<ParamDescriptor::IntTarget>(&target_))
            return intTarget->varName;
        if (const auto *boolTarget = std::get_if<ParamDescriptor::BoolTarget>(&target_); boolTarget && boolTarget->param)
            return &boolTarget->param->varName;
        if (const auto *coordTarget = std::get_if<ParamDescriptor::CoordinateTarget>(&target_); coordTarget && coordTarget->param)
            return &coordTarget->param->varName;
        return nullptr;
    }

    void FlowchartEditor::ParamSlot::SyncFromTarget()
    {
        if (const auto *intTarget = std::get_if<ParamDescriptor::IntTarget>(&target_))
        {
            if (intTarget->getLiteral)
            {
                const int val = intTarget->getLiteral();
                if (valueType == ValueType::DIRECTION)
                {
                    if (auto *dropdown = std::get_if<Dropdown>(&widget_))
                        dropdown->SetSelectedIndex(val);
                }
                else if (auto *input = std::get_if<TextInput>(&widget_))
                {
                    input->SetValue(std::to_string(std::max(0, val)));
                }
            }
            if (intTarget->varName && !intTarget->varName->empty())
            {
                binding.kind = Binding::Kind::Variable;
                binding.sourceId = *intTarget->varName;
                binding.displayLabel = *intTarget->varName;
            }
            else
            {
                binding = Binding{};
            }
        }
        else if (const auto *boolTarget = std::get_if<ParamDescriptor::BoolTarget>(&target_); boolTarget && boolTarget->param)
        {
            if (auto *checkbox = std::get_if<Checkbox>(&widget_))
                checkbox->SetChecked(boolTarget->param->literal);

            if (!boolTarget->param->varName.empty())
            {
                binding.kind = Binding::Kind::Variable;
                binding.sourceId = boolTarget->param->varName;
                binding.displayLabel = boolTarget->param->varName;
            }
            else
            {
                binding = Binding{};
            }
        }
        else if (const auto *coordTarget = std::get_if<ParamDescriptor::CoordinateTarget>(&target_); coordTarget && coordTarget->param)
        {
            if (!coordTarget->param->varName.empty())
            {
                binding.kind = Binding::Kind::Variable;
                binding.sourceId = coordTarget->param->varName;
                binding.displayLabel = coordTarget->param->varName;
            }
            else
            {
                binding = Binding{};
            }

            for (ParamSlot &child : subSlots)
                child.SyncFromTarget();
        }
    }

    void FlowchartEditor::ParamSlot::WriteIntToTarget(int value)
    {
        if (const auto *intTarget = std::get_if<ParamDescriptor::IntTarget>(&target_); intTarget && intTarget->setLiteral)
            intTarget->setLiteral(value);
    }

    void FlowchartEditor::ParamSlot::WriteBoolToTarget(bool value)
    {
        if (const auto *boolTarget = std::get_if<ParamDescriptor::BoolTarget>(&target_); boolTarget && boolTarget->param)
            boolTarget->param->literal = value;
    }

    void FlowchartEditor::ParamSlot::BindVariable(const std::string &varName, std::string displayLabel)
    {
        if (std::string *targetVar = GetBoundVarNamePtr())
            *targetVar = varName;

        binding.kind = Binding::Kind::Variable;
        binding.sourceId = varName;
        binding.displayLabel = displayLabel.empty() ? varName : std::move(displayLabel);
        MarkDirty();
    }

    void FlowchartEditor::ParamSlot::ClearBinding()
    {
        if (std::string *targetVar = GetBoundVarNamePtr())
            targetVar->clear();

        binding = Binding{};
        SyncFromTarget();
        MarkDirty();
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
        const int clamped = std::max(0, value);
        if (auto *input = std::get_if<TextInput>(&widget_))
            input->SetValue(std::to_string(clamped));
        WriteIntToTarget(clamped);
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
        WriteBoolToTarget(value);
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
        WriteIntToTarget(std::max(0, directionIndex));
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
            {
                WriteIntToTarget(std::max(0, dropdown->GetSelectedIndex()));
                MarkDirty();
            }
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
            {
                WriteBoolToTarget(checkbox->GetChecked());
                MarkDirty();
            }
            if (cap.mouse)
                inputState.mouseIsBlocked = true;
            return {cap.keyboard, cap.mouse};
        }

        if (auto *dropdown = std::get_if<Dropdown>(&widget_))
        {
            const int prevIndex = dropdown->GetSelectedIndex();
            const Dropdown::Capture cap = dropdown->Update(inputState);
            if (dropdown->GetSelectedIndex() != prevIndex)
            {
                WriteIntToTarget(std::max(0, dropdown->GetSelectedIndex()));
                MarkDirty();
            }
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
            {
                if (valueType == ValueType::INT)
                    WriteIntToTarget(GetInt());
                MarkDirty();
            }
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

    sf::Vector2f FlowchartEditor::EditorNode::GetInputPinPosition() const
    {
        return {bounds.position.x + bounds.size.x * 0.5f, bounds.position.y};
    }

    sf::Vector2f FlowchartEditor::EditorNode::GetOutputPinPosition() const
    {
        return {bounds.position.x + bounds.size.x * 0.5f, bounds.position.y + bounds.size.y};
    }

    bool FlowchartEditor::EditorNode::IsInputPinHit(sf::Vector2f worldPos, float radius) const
    {
        return DistanceSquared(worldPos, GetInputPinPosition()) <= radius * radius;
    }

    bool FlowchartEditor::EditorNode::IsOutputPinHit(sf::Vector2f worldPos, float radius) const
    {
        return DistanceSquared(worldPos, GetOutputPinPosition()) <= radius * radius;
    }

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

    void FlowchartEditor::EditorNode::RebuildSlots()
    {
        paramSlots.clear();
        if (!node)
            return;

        const std::vector<ParamDescriptor> descriptors = node->GetParamDescriptors();
        paramSlots.reserve(descriptors.size());
        for (const ParamDescriptor &descriptor : descriptors)
            paramSlots.push_back(ParamSlot::FromDescriptor(descriptor));
    }

    bool FlowchartEditor::EditorNode::SyncWithNode()
    {
        bool anyDirty = false;
        for (ParamSlot &slot : paramSlots)
        {
            if (slot.ConsumeDirty())
                anyDirty = true;
        }
        if (!anyDirty || !node)
            return false;

        const std::vector<ParamDescriptor> descriptors = node->GetParamDescriptors();
        if (!MatchesDescriptors(paramSlots, descriptors))
        {
            paramSlots.clear();
            paramSlots.reserve(descriptors.size());
            for (const ParamDescriptor &descriptor : descriptors)
                paramSlots.push_back(ParamSlot::FromDescriptor(descriptor));
        }
        else
        {
            for (std::size_t i = 0; i < paramSlots.size(); ++i)
                paramSlots[i].RebindTarget(descriptors[i].target);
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

    void FlowchartEditor::EditorNode::Render(const FlowchartEditor &editor,
                                             const ScreenTransform &transform,
                                             bool highlightInputPin,
                                             bool highlightOutputPin) const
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

        // Draw incoming (top) and outgoing (bottom) connection pins in world space.
        auto drawPin = [&](sf::Vector2f pinCenter, bool highlighted)
        {
            sf::CircleShape pin(PIN_RADIUS, 20);
            pin.setOrigin({PIN_RADIUS, PIN_RADIUS});
            pin.setPosition(pinCenter);
            pin.setFillColor(highlighted ? PIN_HIGHLIGHT_COLOR : PIN_FILL_COLOR);
            pin.setOutlineThickness(PIN_OUTLINE_THICKNESS);
            pin.setOutlineColor(PIN_OUTLINE_COLOR);
            editor.renderTarget->draw(pin);
        };

        drawPin(GetInputPinPosition(), highlightInputPin);
        drawPin(GetOutputPinPosition(), highlightOutputPin);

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