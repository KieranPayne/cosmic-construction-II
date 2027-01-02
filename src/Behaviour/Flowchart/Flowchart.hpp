#pragma once
#include "FlowchartNode.hpp"
#include "FlowchartConnection.hpp"
#include "FlowchartVariable.hpp"

namespace cc
{
    class Human;
    class Flowchart
    {
    public:
        std::vector<std::unique_ptr<FlowchartNode>> nodes;
        std::vector<std::unique_ptr<FlowchartConnection>> connections;
        std::vector<std::unique_ptr<FlowchartVariable>> variables;
        static constexpr int TICKS_PER_CONNECTION = 30;
        static_assert(TICKS_PER_CONNECTION > 0);
        void EnsureIds();
        bool IsNodeRunning(int id) const;
        const FlowchartVariable *FindVariable(const std::string &name) const; // or nullptr
        bool IsConnectionActive(int id) const;
        Flowchart();
        // Deep copy, including execution state.
        void CopyFrom(const Flowchart &source);
        // Takes the edited nodes and connections, then runs again from the start.
        void ApplyEdit(const Flowchart &edited);
        // Takes the source's nodes and connections, but keeps the current progress.
        void LoadStructure(const Flowchart &source);
        void AddNode(FlowchartNode *node);
        void AddConnection(FlowchartConnection *connection);
        // should go through list of nodes and any that have type start are added to the nodes running list
        void StartTickingFlowchart();
        /*  tick all nodes in nodesRunning, if any finish then go through connections and add connected nodes
            if nodesRunning is empty, set finished to true*/
        void Tick(Human *human);
        bool finishedTicking = true;
        void Serialize(Serializer &s);

    private:
        std::vector<int> nodesRunning;
        int nextId = 1;
        std::vector<int> activeConnections; // connection indexes
        std::vector<int> activeTicksLeft;   // parallel to the above
    };
}