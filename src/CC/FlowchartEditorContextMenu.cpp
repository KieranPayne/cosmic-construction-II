// The right-click menu. To add behaviour, add an entry to GetContextActions()
// or call FlowchartEditor::RegisterContextAction().
#include "FlowchartEditorInternal.hpp"

#include <stdexcept>
#include <utility>

namespace cc
{
    using namespace flowchart_editor_detail;

    std::vector<FlowchartEditor::ContextAction> &FlowchartEditor::GetContextActions()
    {
        using Kind = FlowchartTarget::Kind;
        using Target = const FlowchartTarget &;

        static std::vector<ContextAction> actions{
            {Kind::Node, "Duplicate", [](FlowchartEditor &editor, Target t)
             { editor.BeginNodeDuplicate(t.nodeIndex, t.worldPosition); }},
            {Kind::Node, "Delete", [](FlowchartEditor &editor, Target t)
             { editor.DeleteNode(t.nodeIndex); }},
            {Kind::Connection, "Delete connection", [](FlowchartEditor &editor, Target t)
             { editor.DeleteConnection(t.connectionIndex); }},
            {Kind::Bend, "Delete bend", [](FlowchartEditor &editor, Target t)
             { editor.DeleteBend(t.connectionIndex, t.bendIndex); }},
            {Kind::Bend, "Delete connection", [](FlowchartEditor &editor, Target t)
             { editor.DeleteConnection(t.connectionIndex); }},
        };
        return actions;
    }

    void FlowchartEditor::RegisterContextAction(ContextAction action)
    {
        if (action.appliesTo == FlowchartTarget::Kind::None || action.label.empty() || !action.run)
            throw std::invalid_argument("A context action needs a target kind, a label and a callback.");

        GetContextActions().push_back(std::move(action));
    }

    void FlowchartEditor::OpenContextMenu(const FlowchartTarget &target, sf::Vector2f screenPos)
    {
        contextMenu.Clear();
        menuTarget = target;
        ApplyMenuStyle(contextMenu);
        for (const ContextAction &action : GetContextActions())
        {
            if (action.appliesTo != target.kind)
                continue;

            contextMenu.AddItem(action.label, [this, run = action.run, target]
                                { run(*this, target); });
        }

        contextMenu.SetBounds(sf::Vector2f(renderTarget->getSize()));
        contextMenu.OpenAt(screenPos); // does nothing if there are no items
    }
}