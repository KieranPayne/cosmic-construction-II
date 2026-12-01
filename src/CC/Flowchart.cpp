#include "Flowchart.hpp"

namespace cc
{
    Flowchart::Flowchart()
    {

    }
    void Flowchart::AddNode(FlowchartNode* node)
    {
        nodes.push_back(std::unique_ptr<FlowchartNode>(node));
    }
    void Flowchart::AddConnection(FlowchartConnection* connection)
    {
        connections.push_back(std::unique_ptr<FlowchartConnection>(connection));
    }
    void Flowchart::StartTickingFlowchart()
    {
        nodesRunning.clear();
        for (int i = 0; i < nodes.size(); i ++)
        {
            if (nodes[i]->type == FlowchartNodeType::START)
            {
                nodesRunning.push_back(i);
            }
        }
        finishedTicking = false;
    }
    void Flowchart::Tick()
    {
        std::vector<int> newList;
        for (int i = 0; i < nodesRunning.size(); i ++)
        {
            nodes[nodesRunning[i]]->Tick();
            if (nodes[nodesRunning[i]]->finished)
            {
                for (int j = 0; j < connections.size(); j ++)
                {
                    if (connections[i]->inputIndex == nodesRunning[i])
                    {
                        if (std::find(newList.begin(),newList.end(),connections[i]->outputIndex) == newList.end())
                        {
                            newList.push_back(connections[i]->outputIndex);
                        }
                    }
                }
            }else
            {
                newList.push_back(nodesRunning[i]);
            }
        }
        nodesRunning = std::move(newList);
        if (nodesRunning.size() == 0)
        {
            finishedTicking = true;
        }
    }
    void Flowchart::Serialize(Serializer& s)
    {
        s.field("nodes",nodes);
        s.field("connections",connections);
        s.field("finishedTicking",finishedTicking);
        s.field("nodesRunning",nodesRunning);
    }

}