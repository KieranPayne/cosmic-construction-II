#include "ActionWait.hpp"

namespace cc
{
    ActionWait::ActionWait()
    {
        type = ActionType::WAIT;
    }

    void ActionWait::SetParams(ActionWaitParams params)
    {
        ticks = params.ticks;
        elapsedTicks = 0;
    }

    void ActionWait::Tick()
    {
        elapsedTicks++;
        if (elapsedTicks >= ticks)
        {
            finished = true;
        }
    }

    void ActionWait::Serialize(Serializer& s)
    {
        Action::Serialize(s);
        s.field("ticks", ticks);
        s.field("elapsedTicks", elapsedTicks);
    }
}