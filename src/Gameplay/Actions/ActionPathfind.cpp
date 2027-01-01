#include "ActionPathfind.hpp"
#include "../Pathfinding/Pathfinder.hpp"
#include "../Entities/Human.hpp"
#include "../World/TileInfo.hpp"
namespace cc
{
    ActionPathfind::ActionPathfind()
    {
        type = ActionType::PATHFIND;
    }
    // void ActionPathfind::SetGoal(sf::Vector2i tilePos, bool calculatePath)
    // {
    //     // goalPos = tilePos;
        
    // }
    void ActionPathfind::Tick()
    {
        if (path.size() > 0)
        {
            sf::Vector2f posA;
            sf::Vector2f posB;
            if (pathIndex == 0)
            {
                posA = humanStartPos;
                posB = (sf::Vector2f)path[0];
            }else
            {
                posA = (sf::Vector2f)path[pathIndex-1];
                posB = (sf::Vector2f)path[pathIndex];
            }
            FaceCorrectDirection(posA,posB);
            context.human->position = Lerp(posA,posB,(float)ticksSinceMoved / ticksPerTile);
            ticksSinceMoved ++;
            if (ticksSinceMoved > ticksPerTile)
            {
                ticksSinceMoved = 0;
                pathIndex ++;
                if (pathIndex > path.size() - 1)
                {
                    //ended up next to goal tile, need to face it
                    if (path.size() > 0 && path.back() != goalPos)
                    {
                        FaceCorrectDirection((sf::Vector2f)path.back(),(sf::Vector2f)goalPos);
                    }
                    finished = true;
                }else
                {
                    //tile was added in path, recalculate path upon reaching
                    if (!context.planet->IsTileWalkable(path[pathIndex]))
                    {
                        CalculatePath();
                        // SetGoal(goalPos);
                    }
                }
            }
        }else
        {
            tryPathfindCooldown --;
            if (tryPathfindCooldown <= 0)
            {
                CalculatePath();
                // SetGoal(goalPos);
            }
        }
    }
    void ActionPathfind::Serialize(Serializer& s)
    {
        Action::Serialize(s);
        s.field("path",path);
        s.field("pathIndex",pathIndex);
        s.field("ticksPerTile",ticksPerTile);
        s.field("ticksSincedMoved",ticksSinceMoved);
        s.field("goalPos",goalPos);
        s.field("goalIsPosition",goalIsPosition);
        s.field("goalType",goalType);
        s.field("tryPathfindCooldown",tryPathfindCooldown);
        s.field("humanStartPos",humanStartPos);
    }
    sf::Vector2i ActionPathfind::GetGoal()
    {
        return goalPos;
    }
    void ActionPathfind::SetParams(ActionPathfindParams params)
    {
        goalPos = params.goalPos;
        goalIsPosition = params.goalIsPosition;
        goalType = params.goalType;
        tryPathfindCooldown = 0;
    }
    void ActionPathfind::CalculatePath()
    {
        if (goalIsPosition)
        {   
            auto pathResult = Pathfinder::FindPath(context.planet,context.human->position,goalPos,true);
            if (!pathResult.found)
            {
                //wait 1 seconds before trying to find a path again
                tryPathfindCooldown = 60;
                return;
            }
            humanStartPos = context.human->position;
            path = std::move(pathResult.waypoints);
            pathIndex = 0;
            ticksSinceMoved = 0;
        }else
        {
            bool allowAdjacent = TileInfo::tileRegistry[goalType].solid;
            auto pathResult = Pathfinder::FindPathToTileType(context.planet,context.human->position,goalType,allowAdjacent);
            goalPos = pathResult.goalTile;
            if (!pathResult.found)
            {
                //wait 1 seconds before trying to find a path again
                tryPathfindCooldown = 60;
                return;
            }
            // if (pathResult.waypoints.size() == 0)
            // {
            //     FaceCorrectDirection(context.human->position,)
            // }
            humanStartPos = context.human->position;
            path = std::move(pathResult.waypoints);
            pathIndex = 0;
            ticksSinceMoved = 0;
        }
    }

    void ActionPathfind::FaceCorrectDirection(sf::Vector2f currPos, sf::Vector2f targetPos)
    {
        sf::Vector2f diff = targetPos - currPos;
        float xAbs = abs(diff.x);
        float yAbs = abs(diff.y);
        uint8_t direction = 0;
        if (xAbs > yAbs)
        {
            if (diff.x > 0)
            {
                direction = 1;
            }else
            {
                direction = 3;
            }
        }else if (diff.y > 0)
        {
            direction = 2;
        }
        context.human->direction = direction;
    }

}