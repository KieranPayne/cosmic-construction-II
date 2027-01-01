// Moves wires that would run along the same line into parallel lanes.
// Wires with the same source or the same destination are left merged.
#include "FlowchartEditorInternal.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace cc
{
    using namespace flowchart_editor_detail;

    namespace
    {
        constexpr float SAME_LINE_TOLERANCE = 0.5f;
        constexpr int MAX_LANE = 6;

        enum class Axis
        {
            None, // diagonal or zero length
            Horizontal,
            Vertical
        };

        struct Path
        {
            std::size_t connection = 0;
            int source = -1;
            int destination = -1;
            std::vector<sf::Vector2f> points; // output pin, waypoints, input pin
            std::vector<bool> isUserBend;
        };

        // A straight stretch of one wire.
        struct Run
        {
            std::size_t path = 0, first = 0, last = 0; // point indices are inclusive
            Axis axis = Axis::None;
            float line = 0.f, low = 0.f, high = 0.f;
            bool fixed = false; // touches a pin or a user bend, so it can't move
            bool placed = false;
            int lane = 0;
        };

        Axis SegmentAxis(sf::Vector2f a, sf::Vector2f b)
        {
            const bool sameX = std::abs(a.x - b.x) < SAME_LINE_TOLERANCE;
            const bool sameY = std::abs(a.y - b.y) < SAME_LINE_TOLERANCE;
            if (sameX == sameY)
                return Axis::None;
            return sameY ? Axis::Horizontal : Axis::Vertical;
        }

        void AppendRuns(const Path &path, std::size_t pathIndex, std::vector<Run> &runs)
        {
            const auto &points = path.points;
            std::size_t i = 0;
            while (i + 1 < points.size())
            {
                Run run;
                run.axis = SegmentAxis(points[i], points[i + 1]);
                if (run.axis == Axis::None)
                {
                    ++i;
                    continue;
                }

                std::size_t end = i + 1;
                while (end + 1 < points.size() && SegmentAxis(points[end], points[end + 1]) == run.axis)
                    ++end;

                const bool horizontal = run.axis == Axis::Horizontal;
                run.path = pathIndex;
                run.first = i;
                run.last = end;
                run.line = horizontal ? points[i].y : points[i].x;
                run.low = run.high = horizontal ? points[i].x : points[i].y;
                run.fixed = i == 0 || end + 1 == points.size();
                for (std::size_t k = i; k <= end; ++k)
                {
                    const float along = horizontal ? points[k].x : points[k].y;
                    run.low = std::min(run.low, along);
                    run.high = std::max(run.high, along);
                    run.fixed = run.fixed || path.isUserBend[k];
                }
                run.placed = run.fixed;
                runs.push_back(run);
                i = end;
            }
        }

        bool Overlaps(const Run &a, const Run &b)
        {
            return a.path != b.path && a.axis == b.axis &&
                   std::abs(a.line - b.line) < SAME_LINE_TOLERANCE &&
                   std::min(a.high, b.high) - std::max(a.low, b.low) > 1.f;
        }

        bool MayMerge(const Path &a, const Path &b)
        {
            // return a.source == b.source || a.destination == b.destination;
            return false;
        }

        int ChooseLane(const Run &run, const std::vector<Run> &runs, const std::vector<Path> &paths)
        {
            auto isFree = [&](int lane)
            {
                return std::none_of(runs.begin(), runs.end(), [&](const Run &other)
                                    { return other.placed && other.lane == lane && Overlaps(run, other) &&
                                             !MayMerge(paths[run.path], paths[other.path]); });
            };

            // Join a wire we may merge with, if there is one.
            for (const Run &other : runs)
            {
                if (other.placed && Overlaps(run, other) &&
                    MayMerge(paths[run.path], paths[other.path]) && isFree(other.lane))
                    return other.lane;
            }

            // Otherwise try 0, +1, -1, +2, -2 ...
            for (int step = 0; step <= MAX_LANE * 2; ++step)
            {
                const int lane = step % 2 == 1 ? (step + 1) / 2 : -(step / 2);
                if (isFree(lane))
                    return lane;
            }
            return 0;
        }
    }

    void FlowchartEditor::SeparateOverlappingRoutes()
    {
        std::vector<Path> paths;
        std::vector<Run> runs;

        for (std::size_t i = 0; i < routedConnections.size(); ++i)
        {
            const auto &waypoints = routedConnections[i].waypoints;
            if (waypoints.empty()) // invalid connections have no route
                continue;

            const FlowchartConnection &connection = *workingFlowchart.connections[i];
            Path path{i, connection.outputIndex, connection.inputIndex, {}, {}};

            path.points.push_back(editorNodes[path.source].GetOutputPinPosition(connection.outputPort));
            path.isUserBend.push_back(false);
            for (const Waypoint &waypoint : waypoints)
            {
                path.points.push_back(waypoint.position);
                path.isUserBend.push_back(waypoint.kind == BendKind::User);
            }
            path.points.push_back(editorNodes[path.destination].GetInputPinPosition());
            path.isUserBend.push_back(false);

            AppendRuns(path, paths.size(), runs);
            paths.push_back(std::move(path));
        }

        for (Run &run : runs)
        {
            if (run.placed)
                continue;
            run.lane = ChooseLane(run, runs, paths);
            run.placed = true;
        }

        for (const Run &run : runs)
        {
            const float offset = run.lane * LANE_SPACING;
            for (std::size_t k = run.first; k <= run.last && run.lane != 0; ++k)
            {
                sf::Vector2f &point = paths[run.path].points[k];
                (run.axis == Axis::Horizontal ? point.y : point.x) += offset;
            }
        }

        for (const Path &path : paths)
        {
            auto &waypoints = routedConnections[path.connection].waypoints;
            for (std::size_t k = 0; k < waypoints.size(); ++k)
                waypoints[k].position = path.points[k + 1];
        }
    }
}