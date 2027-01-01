#pragma once
#include "../Core/PCH.hpp"
#include "InputState.hpp"

class Input
{
private:
	InputState currentState;

public:
	Input();
	InputState ProcessEvents(sf::RenderWindow &window);
};