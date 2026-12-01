#pragma once
#include "Action.hpp"

namespace cc
{
    struct ActionDestroyTileParams
    {
        //set to 4 to keep whatever the current direction of the human is
        int direction = 0;
        void Serialize(Serializer& s)
        {
            s.field("direction",direction);
        }
    };
    class ActionDestroyTile : public Action
    {
        public:
        //0-up 1-right 2-down 3-left
        int direction = 0;
        //ticks since started destroying
        float progress = 0;
        ActionDestroyTile();
        void SetParams(ActionDestroyTileParams);
        void Tick();
        void Serialize(Serializer& s);
        private:
        //destroy time of target (saved to avoid rechecking)
        float destroyTime = -1;
    };
}