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
        s.field("variables", variables);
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
    void Flowchart::CopyFrom(const Flowchart &source)
    {
        Serializer writer(Serializer::Mode::WRITE, Serializer::Format::BINARY);
        const_cast<Flowchart &>(source).Serialize(writer); // writing doesn't modify it

        nodes.clear();
        connections.clear();
        variables.clear();
        nodesRunning.clear();
        activeConnections.clear();
        activeTicksLeft.clear();

        Serializer reader(Serializer::Mode::READ, Serializer::Format::BINARY, {}, writer.binary());
        Serialize(reader);
    }

    void Flowchart::ApplyEdit(const Flowchart &edited)
    {
        CopyFrom(edited);
        StartTickingFlowchart();
    }

    void Flowchart::LoadStructure(const Flowchart &source)
    {
        const std::vector<int> running = nodesRunning;
        const bool done = finishedTicking;
        std::vector<bool> finished;
        for (const auto &node : nodes)
            finished.push_back(node->finished);

        CopyFrom(source);

        nodesRunning = running;
        std::erase_if(nodesRunning, [this](int i)
                      { return i >= static_cast<int>(nodes.size()); });
        finishedTicking = done;
        for (std::size_t i = 0; i < nodes.size() && i < finished.size(); ++i)
            nodes[i]->finished = finished[i];
    }

    const FlowchartVariable *Flowchart::FindVariable(const std::string &name) const
    {
        for (const auto &variable : variables)
        {
            if (variable->name == name)
                return variable.get();
        }
        return nullptr;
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