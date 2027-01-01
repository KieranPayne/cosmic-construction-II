#include "Input.hpp"
#include "../Core/Main.hpp"
#include "../imgui/imgui-SFML.h"
#include "../imgui/imgui.h"
#include "../RmlUi_Backend/RmlUi_Platform_SFML.h" // adjust path as needed
#include "../RmlUi_Backend/RmlUi_Renderer_GL3.h"// adjust path as needed
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>

Input::Input()
{
}

InputState Input::ProcessEvents(sf::RenderWindow &window)
{
	InputState result;
	result.keysDown = {};
	result.keysPressed = {};
	result.keysReleased = {};
	result.mouseButtonsDown = {};
	result.mouseButtonsPressed = {};
	result.mouseButtonsReleased = {};
	std::string typedText = "";
	result.scroll = {0.f, 0.f};

	while (const std::optional event = window.pollEvent())
	{
		bool rmlConsumed = false;
		if (!macro.active)
		{
			ImGui::SFML::ProcessEvent(window, *event);
			if (rmlContext)
			{
				// InputHandler returns false when RmlUi consumes the event
				rmlConsumed = !RmlSFML::InputHandler(rmlContext, *event);
			}
		}

		if (event->is<sf::Event::Closed>())
		{
			window.close();
			exit(0);
		}

		if (const auto *keyPressed = event->getIf<sf::Event::KeyPressed>())
		{
			if (!rmlConsumed)
			{
				result.keysPressed.push_back(keyPressed->code);
				if (!currentState.Down(keyPressed->code))
				{
					currentState.keysDown.push_back(keyPressed->code);
				}
			}
		}
		else if (const auto *keyReleased = event->getIf<sf::Event::KeyReleased>())
		{
			// Always process releases so keys don't get stuck down
			result.keysReleased.push_back(keyReleased->code);
			if (currentState.Down(keyReleased->code))
			{
				currentState.RemoveInput(keyReleased->code);
			}
		}
		else if (const auto *mb = event->getIf<sf::Event::MouseButtonPressed>())
		{
			if (!rmlConsumed && !currentState.Down(mb->button))
			{
				currentState.mouseButtonsDown.push_back(mb->button);
				result.mouseButtonsPressed.push_back(mb->button);
			}
		}
		else if (const auto *mb = event->getIf<sf::Event::MouseButtonReleased>())
		{
			// Always process releases so buttons don't get stuck down
			if (currentState.Down(mb->button))
			{
				currentState.RemoveInput(mb->button);
				result.mouseButtonsReleased.push_back(mb->button);
			}
		}
		else if (const auto *resized = event->getIf<sf::Event::Resized>())
		{
			result.windowResized = true;
		}
		else if (const auto *t = event->getIf<sf::Event::TextEntered>())
		{
			if (!rmlConsumed)
			{
				typedText += t->unicode;
			}
		}
		else if (const auto *t = event->getIf<sf::Event::MouseWheelScrolled>())
		{
			if (!rmlConsumed)
			{
				result.scroll.y = t->delta;
			}
		}
	}

	result.mouseIsBlocked = false;
	result.typedText = typedText;

	if (result.windowResized)
	{
		sf::Vector2u size = window.getSize();
		sf::View view(sf::FloatRect({0.f, 0.f}, {(float)size.x, (float)size.y}));
		window.setView(view);

		if (rmlContext)
		{
			rmlContext->SetDimensions(Rml::Vector2i((int)size.x, (int)size.y));
		}
		if (auto *renderer = static_cast<RenderInterface_GL3 *>(Rml::GetRenderInterface()))
		{
			renderer->SetViewport((int)size.x, (int)size.y);
		}
	}

	result.mousePosition = (sf::Vector2f)(sf::Mouse::getPosition(window));
	result.mousePositionDelta = result.mousePosition - currentState.mousePosition;
	currentState.mousePosition = result.mousePosition;

	for (int i = 0; i < currentState.keysDown.size(); i++)
	{
		result.keysDown.push_back(currentState.keysDown[i]);
	}
	for (int i = 0; i < currentState.mouseButtonsDown.size(); i++)
	{
		result.mouseButtonsDown.push_back(currentState.mouseButtonsDown[i]);
	}

	bool rmlWantsMouse = rmlContext && rmlContext->IsMouseInteracting();
	bool rmlWantsKeyboard = false;
	if (rmlContext)
	{
		if (Rml::Element *focus = rmlContext->GetFocusElement())
		{
			const Rml::String &tag = focus->GetTagName();
			rmlWantsKeyboard = (tag == "input" || tag == "textarea");
		}
	}

	if (ImGui::GetIO().WantCaptureKeyboard || rmlWantsKeyboard)
	{
		result.keysDown = {};
		result.keysPressed = {};
		result.keysReleased = {};
		result.typedText = "";
	}
	if (ImGui::GetIO().WantCaptureMouse || rmlWantsMouse)
	{
		result.mouseButtonsDown = {};
		result.mouseButtonsPressed = {};
		result.mouseButtonsReleased = {};
		result.scroll.y = 0;
		result.mouseIsBlocked = true;
	}

	return result;
}