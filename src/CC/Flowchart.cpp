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
        std::vector<int> newList;
        for (int i = 0; i < nodesRunning.size(); i++)
        {
            int currIdx = nodesRunning[i];
            nodes[currIdx]->Tick(human);

            if (nodes[currIdx]->finished)
            {
                for (int j = 0; j < connections.size(); j++)
                {
                    if (connections[j]->inputIndex == currIdx)
                    {
                        int nextIdx = connections[j]->outputIndex;
                        if (std::find(newList.begin(), newList.end(), nextIdx) == newList.end())
                        {
                            nodes[nextIdx]->Reset();
                            newList.push_back(nextIdx);
                        }
                    }
                }
            }
            else
            {
                newList.push_back(currIdx);
            }
        }
        nodesRunning = std::move(newList);
        if (nodesRunning.empty())
        {
            finishedTicking = true;
        }
    }
    void Flowchart::Serialize(Serializer &s)
    {
        s.field("nodes", nodes);
        s.field("connections", connections);
        s.field("finishedTicking", finishedTicking);
        s.field("nodesRunning", nodesRunning);
    }

}