#include "Action.hpp"
#include "../Entities/Human.hpp"
#include "ActionDestroyTile.hpp"
#include "../World/Planet.hpp"
#include "ActionPathfind.hpp"
#include "ActionPickUpItem.hpp"
#include "ActionWait.hpp"
namespace cc
{
    Action* Action::CreateActionFromType(ActionType type)
    {
        switch (type)
        {
            case ActionType::NONE:
                return new Action();
            case ActionType::DESTROY_TILE:
                return new ActionDestroyTile();
            case ActionType::PATHFIND:
                return new ActionPathfind();
            case ActionType::PICK_UP_ITEM:
                return new ActionPickUpItem();
            case ActionType::WAIT:
                return new ActionWait();
        }
    }
    void Action::SetPointers(Human* human)
    {
        context.human = human;
        context.planet = human->planet;
        context.world = human->planet->world;
    }
}