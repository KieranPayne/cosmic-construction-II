#include "FlowchartEditorInternal.hpp"

#include <algorithm>
#include <cmath>

namespace cc
{
    using namespace flowchart_editor_detail;

    namespace
    {
        constexpr float BEND_HIT_RADIUS = USER_BEND_SIZE * 0.5f + 3.f;

        float DistancePointToSegment(sf::Vector2f point, sf::Vector2f a, sf::Vector2f b)
        {
            const sf::Vector2f ab = b - a;
            const float lenSq = ab.x * ab.x + ab.y * ab.y;
            if (lenSq <= 0.0001f)
                return std::sqrt(DistanceSquared(point, a));

            const float t = std::clamp(((point.x - a.x) * ab.x + (point.y - a.y) * ab.y) / lenSq, 0.f, 1.f);
            return std::sqrt(DistanceSquared(point, a + ab * t));
        }
    }

    // Priority: nodes (including their pins), then bends, then connections.
    FlowchartTarget FlowchartEditor::FindTargetAt(sf::Vector2f worldPos)
    {
        FlowchartTarget target;
        target.worldPosition = worldPos;

        int node = FindNodeIndexAt(worldPos);
        for (const PinSide side : {PinSide::Input, PinSide::Output})
        {
            if (node >= 0)
                break;
            if (const std::optional<Pin> pin = FindPinAt(side, worldPos))
                node = pin->node;
        }
        if (node >= 0)
        {
            target.kind = FlowchartTarget::Kind::Node;
            target.nodeIndex = node;
            return target;
        }

        for (int c = static_cast<int>(workingFlowchart.connections.size()) - 1; c >= 0; --c)
        {
            const FlowchartConnection *connection = workingFlowchart.connections[c].get();
            if (!connection)
                continue;

            for (int b = 0; b < static_cast<int>(connection->bendPoints.size()); ++b)
            {
                if (DistanceSquared(worldPos, connection->bendPoints[b]) <= BEND_HIT_RADIUS * BEND_HIT_RADIUS)
                {
                    target.kind = FlowchartTarget::Kind::Bend;
                    target.connectionIndex = c;
                    target.bendIndex = b;
                    return target;
                }
            }
        }

        if (const std::optional<ConnectionHit> hit = FindConnectionAt(worldPos))
        {
            target.kind = FlowchartTarget::Kind::Connection;
            target.connectionIndex = hit->connectionIndex;
        }
        return target;
    }

    std::optional<FlowchartEditor::ConnectionHit> FlowchartEditor::FindConnectionAt(sf::Vector2f worldPos)
    {
        EnsureRoutesUpdated();

        float bestDistance = CONNECTION_HIT_DISTANCE;
        std::optional<ConnectionHit> best;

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

            sf::Vector2f prevPoint = editorNodes[fromIdx].GetPinPosition(PinSide::Output, connection->outputPort);
            auto consider = [&](sf::Vector2f nextPoint, std::size_t userSegment)
            {
                const float distance = DistancePointToSegment(worldPos, prevPoint, nextPoint);
                if (distance < bestDistance)
                {
                    bestDistance = distance;
                    best = ConnectionHit{static_cast<int>(i), userSegment};
                }
                prevPoint = nextPoint;
            };

            for (const Waypoint &wp : routedConnections[i].waypoints)
            {
                // A segment ending at a user bend belongs before that bend
                const bool endsAtBend = wp.kind == BendKind::User && wp.userSegmentIndex > 0;
                consider(wp.position, endsAtBend ? wp.userSegmentIndex - 1 : wp.userSegmentIndex);
            }
            consider(editorNodes[toIdx].GetPinPosition(PinSide::Input, connection->inputPort), connection->bendPoints.size());
        }

        return best;
    }
}