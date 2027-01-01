#include "Human.hpp"
#include "../Actions/ActionPathfind.hpp"
#include "../World/TileInfo.hpp"
#include "../Actions/ActionDestroyTile.hpp"
#include "../Actions/ActionPickUpItem.hpp"
#include "../../Behaviour/Flowchart/FlowchartStartNode.hpp"
#include "../../Behaviour/Flowchart/FlowchartAction.hpp"
namespace cc
{
    Human::Human()
    {
        type = HUMAN;
        inventory.SetNumSlots(3);
        // tree chopping behaviour with flowcharts
        auto *start = new FlowchartStartNode();
        float scale = 5.f;
        start->position = {-50.f * scale, 50.f * scale};
        auto *walkToTree = new FlowchartAction();
        walkToTree->SetAction(ActionType::PATHFIND, ActionPathfindParams{
                                                        .goalIsPosition = false,
                                                        .goalType = TileInfo::nameLookup["Tree"]->id});
        walkToTree->position = {0.f * scale, 50.f * scale};
        auto *chopTree = new FlowchartAction();
        chopTree->SetAction(ActionType::DESTROY_TILE, ActionDestroyTileParams{
                                                          .direction = 4});
        chopTree->position = {40.f * scale, 80.f * scale};

        auto *pickUpWood = new FlowchartAction();
        pickUpWood->SetAction(ActionType::PICK_UP_ITEM, ActionPickUpItemParams{
                                                            .type = ItemData::ItemType::WOOD,
                                                            .pickUpInFront = true,
                                                            .direction = 4});
        pickUpWood->position = {0.f * scale, 120.f * scale};

        flowchart.AddNode(start);      // index 0
        flowchart.AddNode(walkToTree); // index 1
        flowchart.AddNode(chopTree);   // index 2
        flowchart.AddNode(pickUpWood); // index 3

        auto connect = [&](int from, int to)
        {
            auto *c = new FlowchartConnection();
            c->outputIndex = from; // leaves from the bottom pin
            c->inputIndex = to;    // enters the top pin
            flowchart.AddConnection(c);
        };

        connect(0, 1);
        connect(1, 2);
        connect(2, 3);
        connect(3, 1); // Optional: loops back to walkToTree after picking up wood

        flowchart.StartTickingFlowchart();
    }

    sf::Vector2f Human::GetTexCoords()
    {
        return JsonAsVector(EntityInfo::texturesJson["Human"][direction]);
    }
    void Human::SetPointers(Planet *planet)
    {
        Entity::SetPointers(planet);
        if (currAction.get() != nullptr)
        {
            currAction->SetPointers(this);
        }
    }
    void Human::Tick()
    {
        if (!flowchart.finishedTicking)
        {
            flowchart.Tick(this);
        }
        if (currAction && !currAction->finished)
        {
            currAction->Tick();
        }
    }

    void Human::Serialize(Serializer &s)
    {
        Entity::Serialize(s);
        s.field("knowledge", knowledge);
        s.field("currAction", currAction);
        s.field("direction", direction);
        s.field("flowchart", flowchart);
        s.field("inventory", inventory);
    }

    HumanKnowledge *Human::FindKnowledge(int techId)
    {
        for (auto &k : knowledge)
        {
            if (k.techId == techId)
            {
                return &k;
            }
        }
        return nullptr;
    }

    const HumanKnowledge *Human::FindKnowledge(int techId) const
    {
        for (auto &k : knowledge)
        {
            if (k.techId == techId)
            {
                return &k;
            }
        }
        return nullptr;
    }

    HumanKnowledge &Human::GetOrCreateKnowledge(int techId)
    {
        if (HumanKnowledge *existing = FindKnowledge(techId))
        {
            return *existing;
        }
        HumanKnowledge k;
        k.techId = techId;
        knowledge.push_back(k);
        return knowledge.back();
    }

    float Human::GetUnderstanding(int techId) const
    {
        const HumanKnowledge *k = FindKnowledge(techId);
        return k ? k->understanding : 0.f;
    }

    float Human::GetSkill(int techId) const
    {
        const HumanKnowledge *k = FindKnowledge(techId);
        return k ? k->skill : 0.f;
    }
    Action *Human::GetCurrAction()

    {
        return currAction.get();
    }
    void Human::SetCurrAction(Action *action)
    {
        currAction.reset(action);
        if (currAction && planet != nullptr)
        {
            currAction->SetPointers(this);
        }
    }
}