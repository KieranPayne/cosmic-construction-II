#pragma once
#include "../../Core/PCH.hpp"
#include "FlowchartNode.hpp"
#include "../../Gameplay/Actions/Action.hpp"
#include "../../Gameplay/Actions/ActionDestroyTile.hpp"
#include "../../Gameplay/Actions/ActionPathfind.hpp"
#include "../../Gameplay/Actions/ActionPickUpItem.hpp"
#include "../../Gameplay/Actions/ActionWait.hpp"
namespace cc
{
    using ActionParamsVariant = std::variant<
        std::monostate,
        ActionDestroyTileParams,
        ActionPathfindParams,
        ActionPickUpItemParams,
        ActionWaitParams
    >;

    class FlowchartAction : public FlowchartNode
    {
    public:
        ActionType actionType = ActionType::NONE;
        ActionParamsVariant actionParams;
        bool started = false;

        FlowchartAction()
        {
            type = FlowchartNodeType::ACTION;
            name = "Action";
        }

        template <typename ParamsT>
        void SetAction(ActionType newType, const ParamsT& params)
        {
            actionType = newType;
            static std::string names[] = {"Action","Destroy Tile", "Pathfind", "Pick up", "Wait"};
            name = names[(uint16_t)newType];
            actionParams = params;
        }

        void SetAction(ActionType newType)
        {
            actionType = newType;
            actionParams = std::monostate{};
        }

        std::vector<ParamDescriptor> GetParamDescriptors() override;

        void Reset() override
        {
            FlowchartNode::Reset();
            started = false;
        }

        void Tick(Human* human) override;
        void Serialize(Serializer& s) override;

    private:
        Action* CreateConfiguredAction(Human* human) const;
    };
}