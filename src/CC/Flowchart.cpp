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
    }

    void Flowchart::Tick(Human *human)
    {
        std::vector<int> newList, finishedList;
        for (int idx : nodesRunning)
        {
            nodes[idx]->Tick(human);
            (nodes[idx]->finished ? finishedList : newList).push_back(idx);
        }

        for (int idx : finishedList)
        {
            for (const auto &connection : connections)
            {
                if (connection->outputIndex != idx) // outputIndex is the source
                    continue;

                const int next = connection->inputIndex;
                if (std::find(newList.begin(), newList.end(), next) != newList.end())
                    continue;

                nodes[next]->Reset();
                newList.push_back(next);
            }
        }

        nodesRunning = std::move(newList);
        if (nodesRunning.empty())
            finishedTicking = true;
    }
    void Flowchart::Serialize(Serializer &s)
    {
        s.field("nodes", nodes);
        s.field("connections", connections);
        s.field("finishedTicking", finishedTicking);
        s.field("nodesRunning", nodesRunning);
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

}