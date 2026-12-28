#pragma once
#include "FlowchartNode.hpp"
#include "FlowchartConnection.hpp"

namespace cc
{
    class Human;
    class Flowchart
    {
        public:
        std::vector<std::unique_ptr<FlowchartNode>> nodes;
        std::vector<std::unique_ptr<FlowchartConnection>> connections;
        Flowchart();
        void LoadStructure(Flowchart &source);
        void AddNode(FlowchartNode* node);
        void AddConnection(FlowchartConnection* connection);
        //should go through list of nodes and any that have type start are added to the nodes running list
        void StartTickingFlowchart();
        /*  tick all nodes in nodesRunning, if any finish then go through connections and add connected nodes
            if nodesRunning is empty, set finished to true*/
        void Tick(Human* human);
        bool finishedTicking = true;
        void Serialize(Serializer& s);
        private:
        std::vector<int> nodesRunning;
    };
}