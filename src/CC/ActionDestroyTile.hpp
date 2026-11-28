#pragma once
#include "Action.hpp"

namespace cc
{
    struct ActionDestroyTileParams
    {
        int direction;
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