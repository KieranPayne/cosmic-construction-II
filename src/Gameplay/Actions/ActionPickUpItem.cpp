#include "ActionPickUpItem.hpp"
#include "../../Utilities/Utils.hpp"
#include "../Entities/Human.hpp"
#include "../World/Planet.hpp"
namespace cc
{
    ActionPickUpItem::ActionPickUpItem()
    {
        type = ActionType::PICK_UP_ITEM;
    }
    void ActionPickUpItem::Tick()
    {
        sf::Vector2i pos = EntityToTilePos(context.human->position);
        static sf::Vector2i offsets[4]
        {
            {0,-1},
            {1,0},
            {0,1},
            {-1,0}
        };
        if (direction == 4)
        {
            direction = context.human->direction;
        }
        if (pickUpInFront)
        {
            pos += offsets[direction];
            context.human->direction = direction;
        }
        auto entities = context.planet->GetEntitiesAtTile(pos);
        for (auto& e : entities)
        {
            if (e->type == Entity::EntityType::ITEM)
            {
                Item* item = (Item*)e;
                if (item->itemData.type == itemType)
                {
                    if (context.human->inventory.AddItem(&item->itemData))
                    {
                        context.planet->RemoveEntity(item);
                    }else
                    {
                        break;
                    }
                }
            }

        }
        finished = true;
    }
    void ActionPickUpItem::Serialize(Serializer& s)
    {
        Action::Serialize(s);
        s.field("pickUpInFront",pickUpInFront);
        s.field("itemType",itemType);
        s.field("direction",direction);
    }
    void ActionPickUpItem::SetParams(ActionPickUpItemParams params)
    {
        pickUpInFront = params.pickUpInFront;
        itemType = params.type;
        direction = params.direction;
    }
}