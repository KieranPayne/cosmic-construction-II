#pragma once
#include "Action.hpp"

namespace cc
{
    struct ActionWaitParams
    {
        int ticks = 0;

        void Serialize(Serializer& s)
        {
            s.field("ticks", ticks);
        }
    };

    class ActionWait : public Action
    {
    public:
        int ticks = 0;
        int elapsedTicks = 0;

        ActionWait();
        void SetParams(ActionWaitParams params);
        void Tick() override;
        void Serialize(Serializer& s) override;
    };
}