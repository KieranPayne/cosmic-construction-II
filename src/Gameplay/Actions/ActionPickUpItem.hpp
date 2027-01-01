#pragma once
#include "Action.hpp"
#include "../Entities/Items/Item.hpp"
#include "../../Behaviour/Flowchart/FlowchartParam.hpp"
namespace cc
{
    struct ActionPickUpItemParams
    {
        Param<ItemData::ItemType> type = ItemData::ItemType::NONE;
        Param<bool> pickUpInFront = false;
        //set to 4 to keep humans current direction
        Param<uint8_t> direction = 0;

        std::vector<ParamDescriptor> GetParamDescriptors()
        {
            std::vector<ParamDescriptor> params;
            params.push_back(ParamDescriptor::Int("Item ID", ParamDescriptor::IntTarget::From(type)));
            params.push_back(ParamDescriptor::Bool("In Front", pickUpInFront));
            if (pickUpInFront.literal)
                params.push_back(ParamDescriptor::Direction("Dir", ParamDescriptor::IntTarget::From(direction)));
            return params;
        }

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