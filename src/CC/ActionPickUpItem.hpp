#pragma once
#include "Action.hpp"
#include "Item.hpp"
namespace cc
{
    struct ActionPickUpItemParams
    {
        ItemData::ItemType type = ItemData::ItemType::NONE;
        bool pickUpInFront = false;
        //set to 4 to keep humans current direction
        uint8_t direction = 0;
        void Serialize(Serializer& s)
        {
            s.field("type",type);
            s.field("pickUpInFront",pickUpInFront);
            s.field("direction",direction);
        }
    };

    class ActionPickUpItem : public Action
    {
        public:
        ActionPickUpItem();
        void Tick();
        void Serialize(Serializer& s);
        void SetParams(ActionPickUpItemParams params);
        private:
        bool pickUpInFront;
        ItemData::ItemType itemType;
        uint8_t direction;
    };
}