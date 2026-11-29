#include "Human.hpp"
#include "ActionPathfind.hpp"
#include "TileInfo.hpp"
#include "ActionDestroyTile.hpp"
#include "ActionPickUpItem.hpp"
namespace cc
{
    Human::Human()
    {
        type = HUMAN;
        inventory.SetNumSlots(3);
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
        if (!currAction)
        {
            SetDefaultAction();
        }
        currAction->Tick();
        if (currAction->finished)
        {
            if (walkingToTree)
            {
                ActionDestroyTile* newAction = new ActionDestroyTile();
                ActionDestroyTileParams params{
                    .direction = direction
                };
                newAction->SetParams(params);
                SetCurrAction(newAction);
                walkingToTree = false;
                destroyingTree = true;
            }else
            {
                if (destroyingTree)
                {
                    ActionPickUpItem* newAction = new ActionPickUpItem();
                    ActionPickUpItemParams params{
                        .type = ItemData::ItemType::WOOD,
                        .pickUpInFront = true,
                        .direction = direction,
                    };
                    newAction->SetParams(params);
                    SetCurrAction(newAction);
                    walkingToTree = false;
                    destroyingTree = false;
                }else
                {
                    SetDefaultAction();
                }
            }
        }
    }

    void Human::Serialize(Serializer &s)
    {
        Entity::Serialize(s);
        s.field("knowledge", knowledge);
        s.field("currAction", currAction);
        s.field("direction",direction);
        s.field("walkingToTree",walkingToTree);
        s.field("destroyingTree",destroyingTree);
        s.field("inventory",inventory);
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
        if (planet != nullptr)
        {
            currAction->SetPointers(this);
        }
    }
    void Human::SetDefaultAction()
    {
        static uint16_t treeType = TileInfo::nameLookup["Tree"]->id;
        ActionPathfind* action = new ActionPathfind();
        ActionPathfindParams params{
            .goalIsPosition = false,
            .goalType = treeType
        };
        action->SetParams(params);
        SetCurrAction(action);
        walkingToTree = true;
    }
}