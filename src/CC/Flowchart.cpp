#include "Flowchart.hpp"

namespace cc
{
    Flowchart::Flowchart()
    {
    }
    void Flowchart::AddNode(FlowchartNode *node)
    {
        nodes.push_back(std::unique_ptr<FlowchartNode>(node));
    }
    void Flowchart::AddConnection(FlowchartConnection *connection)
    {
        connections.push_back(std::unique_ptr<FlowchartConnection>(connection));
    }
    void Flowchart::StartTickingFlowchart()
    {
        nodesRunning.clear();
        for (int i = 0; i < nodes.size(); i++)
        {
            nodes[i]->Reset();
            if (nodes[i]->type == FlowchartNodeType::START)
            {
                nodesRunning.push_back(i);
            }
        }
        finishedTicking = nodesRunning.empty();
        EnsureIds();
        activeConnections.clear();
        activeTicksLeft.clear();
    }

    void Flowchart::Tick(Human *human)
    {
        // Advance signals travelling along connections
        for (std::size_t i = 0; i < activeConnections.size();)
        {
            if (--activeTicksLeft[i] > 0)
            {
                ++i;
                continue;
            }

            const int next = connections[activeConnections[i]]->inputIndex;
            activeConnections.erase(activeConnections.begin() + i);
            activeTicksLeft.erase(activeTicksLeft.begin() + i);

            if (std::find(nodesRunning.begin(), nodesRunning.end(), next) == nodesRunning.end())
            {
                nodes[next]->Reset();
                nodesRunning.push_back(next);
            }
        }

        // Tick nodes; finished ones send signals down their connections
        std::vector<int> stillRunning;
        for (int idx : nodesRunning)
        {
            nodes[idx]->Tick(human);
            if (!nodes[idx]->finished)
            {
                stillRunning.push_back(idx);
                continue;
            }

            for (int c = 0; c < static_cast<int>(connections.size()); ++c)
            {
                if (connections[c]->outputIndex == idx &&
                    nodes[idx]->FiresOutput(connections[c]->outputPort) &&
                    std::find(activeConnections.begin(), activeConnections.end(), c) == activeConnections.end())
                {
                    activeConnections.push_back(c);
                    activeTicksLeft.push_back(TICKS_PER_CONNECTION);
                }
            }
        }

        nodesRunning = std::move(stillRunning);
        finishedTicking = nodesRunning.empty() && activeConnections.empty();
    }
    void Flowchart::Serialize(Serializer &s)
    {
        s.field("nodes", nodes);
        s.field("connections", connections);
        s.field("finishedTicking", finishedTicking);
        s.field("nodesRunning", nodesRunning);
        s.field("nextId", nextId);
        s.field("activeConnections", activeConnections);
        s.field("activeTicksLeft", activeTicksLeft);
    }
    bool Flowchart::IsNodeRunning(int id) const
    {
        return std::any_of(nodesRunning.begin(), nodesRunning.end(),
                           [&](int i)
                           { return nodes[i]->id == id; });
    }

    bool Flowchart::IsConnectionActive(int id) const
    {
        return std::any_of(activeConnections.begin(), activeConnections.end(),
                           [&](int i)
                           { return connections[i]->id == id; });
    }
    namespace
    {
        // True if two nodes differ only in position or finished state
        bool SameSettings(FlowchartNode &live, FlowchartNode &edited)
        {
            const auto position = edited.position;
            const bool finished = edited.finished;
            edited.position = live.position;
            edited.finished = live.finished;

            Serializer a(Serializer::Mode::WRITE, Serializer::Format::BINARY);
            Serializer b(Serializer::Mode::WRITE, Serializer::Format::BINARY);
            live.Serialize(a);
            edited.Serialize(b);

            edited.position = position;
            edited.finished = finished;
            return a.binary() == b.binary();
        }
    }

    void Flowchart::ApplyEdit(Flowchart &edited)
    {
        // Work on a copy so the incoming change isn't modified
        Flowchart copy;
        Serializer writer(Serializer::Mode::WRITE, Serializer::Format::BINARY);
        edited.Serialize(writer);
        Serializer reader(Serializer::Mode::READ, Serializer::Format::BINARY, {}, writer.binary());
        copy.Serialize(reader);

        // Remember where execution is, by ID
        std::vector<int> runningIds;
        for (int i : nodesRunning)
            runningIds.push_back(nodes[i]->id);

        std::vector<std::pair<int, int>> signals; // connection ID, ticks left
        for (std::size_t i = 0; i < activeConnections.size(); ++i)
            signals.push_back({connections[activeConnections[i]]->id, activeTicksLeft[i]});

        // Keep unchanged node objects, along with their internal progress
        for (auto &incoming : copy.nodes)
        {
            for (auto &old : nodes)
            {
                if (old && old->id == incoming->id && SameSettings(*old, *incoming))
                {
                    old->position = incoming->position;
                    incoming = std::move(old);
                    break;
                }
            }
        }

        nodes = std::move(copy.nodes);
        connections = std::move(copy.connections);
        nextId = std::max(nextId, copy.nextId);

        // Restore execution; deleted nodes and connections drop out
        nodesRunning.clear();
        for (int id : runningIds)
            for (int i = 0; i < static_cast<int>(nodes.size()); ++i)
                if (nodes[i]->id == id)
                {
                    nodes[i]->finished = false;
                    nodesRunning.push_back(i);
                }

        activeConnections.clear();
        activeTicksLeft.clear();
        for (const auto &[id, ticks] : signals)
            for (int i = 0; i < static_cast<int>(connections.size()); ++i)
                if (connections[i]->id == id)
                {
                    activeConnections.push_back(i);
                    activeTicksLeft.push_back(ticks);
                }

        // Restart only if the edit removed everything that was in progress
        if (!finishedTicking && nodesRunning.empty() && activeConnections.empty())
            StartTickingFlowchart();
    }
    void Flowchart::LoadStructure(Flowchart &source)
    {
        const std::vector<int> running = nodesRunning;
        const bool done = finishedTicking;
        std::vector<bool> finished;
        for (const auto &node : nodes)
            finished.push_back(node->finished);

        Serializer writer(Serializer::Mode::WRITE, Serializer::Format::BINARY);
        source.Serialize(writer);
        nodes.clear();
        connections.clear();
        Serializer reader(Serializer::Mode::READ, Serializer::Format::BINARY, {}, writer.binary());
        Serialize(reader);

        nodesRunning = running;
        finishedTicking = done;
        for (std::size_t i = 0; i < nodes.size() && i < finished.size(); ++i)
            nodes[i]->finished = finished[i];
    }

    void Flowchart::EnsureIds()
    {
        for (auto &node : nodes)
            if (node->id == 0)
                node->id = nextId++;
        for (auto &connection : connections)
            if (connection->id == 0)
                connection->id = nextId++;
    }

}