#include "FlowchartEditorInternal.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <queue>
#include <unordered_map>
#include <vector>

namespace cc
{
    using namespace flowchart_editor_detail;

    namespace
    {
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
            {
                if (startCell.x == goalCell.x || startCell.y == goalCell.y)
                    return {};

                const int midY = (startCell.y + goalCell.y) / 2;
                std::vector<sf::Vector2f> fallback;
                if (midY != startCell.y)
                    fallback.push_back(GridCellToWorld({startCell.x, midY}));
                if (midY != goalCell.y)
                    fallback.push_back(GridCellToWorld({goalCell.x, midY}));
                return fallback;
            }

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
    }

    // -------------------------------------------------------------------------
    // Connection Routing
    // -------------------------------------------------------------------------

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
                editorNodes[fromIdx].GetPinPosition(PinSide::Output, connection->outputPort),
                connection->bendPoints,
                editorNodes[toIdx].GetPinPosition(PinSide::Input, connection->inputPort),
                true);
        }

        SeparateOverlappingRoutes();
        routesDirty = false;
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
}