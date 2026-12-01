#include "FlowchartAction.hpp"
#include "Human.hpp"

namespace cc
{
    Action *FlowchartAction::CreateConfiguredAction() const
    {
        Action *action = Action::CreateActionFromType(actionType);
        if (!action)
            return nullptr;

        switch (actionType)
        {
        case ActionType::DESTROY_TILE:
            if (const auto *p = std::get_if<ActionDestroyTileParams>(&actionParams))
                static_cast<ActionDestroyTile *>(action)->SetParams(*p);
            break;

        case ActionType::PATHFIND:
            if (const auto *p = std::get_if<ActionPathfindParams>(&actionParams))
                static_cast<ActionPathfind *>(action)->SetParams(*p);
            break;

        case ActionType::PICK_UP_ITEM:
            if (const auto *p = std::get_if<ActionPickUpItemParams>(&actionParams))
                static_cast<ActionPickUpItem *>(action)->SetParams(*p);
            break;
        case ActionType::WAIT:
            if (const auto *p = std::get_if<ActionWaitParams>(&actionParams))
                static_cast<ActionWait *>(action)->SetParams(*p);
            break;
        case ActionType::NONE:
        default:
            break;
        }

        return action;
    }

    void FlowchartAction::Tick(Human *human)
    {
        if (!started)
        {
            Action *action = CreateConfiguredAction();
            if (!action)
            {
                finished = true;
                return;
            }
            human->SetCurrAction(action);
            started = true;
            return;
        }

        Action *curr = human->GetCurrAction();
        if (!curr || curr->finished)
        {
            finished = true;
        }
    }

    void FlowchartAction::Serialize(Serializer &s)
    {
        FlowchartNode::Serialize(s);
        s.field("actionType", actionType);
        s.field("started", started);

        if (s.mode == Serializer::Mode::READ)
        {
            switch (actionType)
            {
            case ActionType::DESTROY_TILE:
                actionParams = ActionDestroyTileParams{};
                break;
            case ActionType::PATHFIND:
                actionParams = ActionPathfindParams{};
                break;
            case ActionType::PICK_UP_ITEM:
                actionParams = ActionPickUpItemParams{};
                break;
            case ActionType::WAIT:
                actionParams = ActionWaitParams{};
                break;
            default:
                actionParams = std::monostate{};
                break;
            }
        }

        switch (actionType)
        {
        case ActionType::DESTROY_TILE:
            s.field("params", std::get<ActionDestroyTileParams>(actionParams));
            break;
        case ActionType::PATHFIND:
            s.field("params", std::get<ActionPathfindParams>(actionParams));
            break;
        case ActionType::PICK_UP_ITEM:
            s.field("params", std::get<ActionPickUpItemParams>(actionParams));
            break;
        case ActionType::WAIT:
            s.field("params", std::get<ActionWaitParams>(actionParams));
            break;
        default:
            break;
        }
    }
}