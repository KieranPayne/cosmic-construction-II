#pragma once
#include "Action.hpp"
#include "Tile.hpp"
namespace cc
{
    struct ActionPathfindParams
    {
        bool goalIsPosition = true;
        sf::Vector2i goalPos = {0,0};
        uint16_t goalType = 0;
        void Serialize(Serializer& s)
        {
            s.field("goalIsPosition",goalIsPosition);
            s.field("goalPos",goalPos);
            s.field("goalType",goalType);
        }
    };
    class ActionPathfind : public Action
    {
        public:
        std::vector<sf::Vector2i> path;
        int pathIndex = 0;
        int ticksPerTile = 20;
        ActionPathfind();
        // void SetGoal(sf::Vector2i tilePos, bool calculatePath = true);
        void Tick();
        void Serialize(Serializer& s);
        sf::Vector2i GetGoal();
        void SetParams(ActionPathfindParams params);
        private:
        void CalculatePath();
        bool goalIsPosition;
        uint16_t goalType;
        int ticksSinceMoved = 0;
        // bool stepPath();
        sf::Vector2i goalPos = sf::Vector2i(0,0);
        int tryPathfindCooldown = 0;
        sf::Vector2f humanStartPos = sf::Vector2f(0,0);
        void FaceCorrectDirection(sf::Vector2f currPos, sf::Vector2f targetPos);
    };
}