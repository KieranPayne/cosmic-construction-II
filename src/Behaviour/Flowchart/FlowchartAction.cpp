#include "FlowchartAction.hpp"
#include "../../Gameplay/Entities/Human.hpp"

namespace cc
{
    std::vector<ParamDescriptor> FlowchartAction::GetParamDescriptors()
    {
        std::vector<ParamDescriptor> descriptors = std::visit(
            [](auto &params) -> std::vector<ParamDescriptor>
            {
                using T = std::decay_t<decltype(params)>;
                if constexpr (std::is_same_v<T, std::monostate>)
                    return {};
                else
                    return params.GetParamDescriptors();
            },
            actionParams);

        // The kind of pathfinding goal is fixed by the node type, so it isn't editable.
        if (actionType == ActionType::PATHFIND)
        {
            std::erase_if(descriptors, [](const ParamDescriptor &descriptor)
                          { return descriptor.type == FlowchartValueType::BOOL; });
        }
        return descriptors;
    }

    Action *FlowchartAction::CreateConfiguredAction(Human *human) const
    {
        Action *action = Action::CreateActionFromType(actionType);
        if (!action)
            return nullptr;

        const FlowchartEvalContext ctx{human};

        switch (actionType)
        {
        case ActionType::DESTROY_TILE:
            if (const auto *p = std::get_if<ActionDestroyTileParams>(&actionParams))
            {
                ActionDestroyTileParams resolved;
                resolved.direction = p->direction.Evaluate(ctx);
                static_cast<ActionDestroyTile *>(action)->SetParams(resolved);
            }
            break;

        case ActionType::PATHFIND:
            if (const auto *p = std::get_if<ActionPathfindParams>(&actionParams))
            {
                ActionPathfindParams resolved;
                resolved.goalIsPosition = p->goalIsPosition.literal;
                resolved.goalPos = p->goalPos.Evaluate(ctx);
                resolved.goalType = p->goalType.Evaluate(ctx);
                static_cast<ActionPathfind *>(action)->SetParams(resolved);
            }
            break;

        case ActionType::PICK_UP_ITEM:
            if (const auto *p = std::get_if<ActionPickUpItemParams>(&actionParams))
            {
                ActionPickUpItemParams resolved;
                resolved.type = p->type.Evaluate(ctx);
                resolved.pickUpInFront = p->pickUpInFront.Evaluate(ctx);
                resolved.direction = p->direction.Evaluate(ctx);
                static_cast<ActionPickUpItem *>(action)->SetParams(resolved);
            }
            break;

        case ActionType::WAIT:
            if (const auto *p = std::get_if<ActionWaitParams>(&actionParams))
            {
                ActionWaitParams resolved;
                resolved.ticks = p->ticks.Evaluate(ctx);
                static_cast<ActionWait *>(action)->SetParams(resolved);
            }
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
            Action *action = CreateConfiguredAction(human);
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