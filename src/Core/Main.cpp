#include "Main.hpp"
#include "MainMenu.hpp"
#include "../UI/UsernameMenu.hpp"
#include "../Gameplay/World/TileInfo.hpp"
#include "../Input/Input.hpp"
#include "../Deprecated/Timer.hpp"
#include "../Gameplay/Entities/EntityInfo.hpp"
#include "../imgui/imgui-SFML.h"
#include "../imgui/imgui.h"
#include <fstream>
#include <iostream>
#include "../Deprecated/MacroRunner.hpp"

// RmlUi headers
#include <RmlUi/Core.h>
#include <RmlUi/Debugger.h>
#include "../RmlUi_Backend/RmlUi_Platform_SFML.h"
#include "../RmlUi_Backend/RmlUi_Renderer_GL3.h"
#include "DefaultFont.hpp"

// a unique pointer to the window object; this is unique to prevent accidentally creating multiple windows
std::unique_ptr<sf::RenderWindow> window;
// width and height of the window
int width = 1280;
int height = 720;
std::unique_ptr<Kosmic::State> state;
std::unique_ptr<cc::Server> server;
Kosmic::Macro macro;

// Global RmlUi context (also declare `extern Rml::Context *rmlContext;` in Main.hpp)
Rml::Context *rmlContext = nullptr;
sf::Font defaultFont;
// the main procedure that runs the program
int main()
{
	srand(time(NULL));
	defaultFont.openFromFile("content/resources/fonts/default font.ttf");
	sf::ContextSettings settings;
	settings.antiAliasingLevel = 2;
	window = std::make_unique<sf::RenderWindow>(
		sf::VideoMode({(unsigned int)width, (unsigned int)height}),
		"Cosmic Construction II",
		sf::Style::Default,
		sf::State::Windowed,
		settings);
	window->setFramerateLimit(9999);
	window->setVerticalSyncEnabled(false);

	// set the icon image that is displayed in the corner of the window
	sf::Image icon;
	if (!icon.loadFromFile("content/resources/images/icon.png"))
	{
		return 1;
	}
	window->setIcon({256, 256}, icon.getPixelsPtr());

	if (!ImGui::SFML::Init(*window))
		return -1;

	// --- 1. Initialize RmlUi ---
	SystemInterface_SFML rmlSystemInterface;
	rmlSystemInterface.SetWindow(window.get());
	// Make sure SFML's OpenGL context is active on this thread
	if (!window->setActive(true))
		return -1;

	// Load OpenGL 3 function pointers (glCreateShader, etc.)
	Rml::String err_msg;
	if (!RmlGL3::Initialize(&err_msg))
	{
		std::cerr << "Failed to initialize RmlGL3: " << err_msg << std::endl;
		return -1;
	}

	// NOW it is safe to construct RenderInterface_GL3
	RenderInterface_GL3 rmlRenderInterface;
	if (!rmlRenderInterface)
	{
		std::cerr << "Failed to initialize RmlUi GL3 render interface!" << std::endl;
		return -1;
	}
	rmlRenderInterface.SetViewport(width, height);

	Rml::SetSystemInterface(&rmlSystemInterface);
	Rml::SetRenderInterface(&rmlRenderInterface);

	if (!Rml::Initialise())
	{
		std::cerr << "Failed to initialize RmlUi!" << std::endl;
		return -1;
	}

	rmlContext = Rml::CreateContext("main", Rml::Vector2i(width, height));
	if (!rmlContext)
	{
		Rml::Shutdown();
		return -1;
	}

	// Optional: Built-in visual debugger (press F8 in your Input handler to toggle if desired)
	Rml::Debugger::Initialise(rmlContext);

	// Load your existing font into RmlUi
	if (!Rml::LoadFontFace("content/resources/fonts/default font.ttf", true))
	{
		std::cerr << "Failed to load font for RmlUi!" << std::endl;
	}
	// ---------------------------
	Input input;
	cc::UsernameMenu *usernameMenu = new cc::UsernameMenu(window.get());
	if (usernameMenu->CheckForExisting())
	{
		delete usernameMenu;
		state = std::unique_ptr<Kosmic::State>(new cc::MainMenu(window.get()));
	}
	else
	{
		state = std::unique_ptr<Kosmic::State>(usernameMenu);
	}

	sf::Clock deltaClock;
	cc::TileInfo::Init();
	cc::EntityInfo::Init();
	cc::EntityInfo::Build();

	auto &io = ImGui::GetIO();
	io.Fonts->Clear();
	io.Fonts->AddFontFromFileTTF("content/resources/fonts/default font.ttf", 20.f);
	if (!ImGui::SFML::UpdateFontTexture())
	{
		window->close();
	}

	macro.active = false;
	while (window->isOpen())
	{
		// Forward SFML events into rmlContext inside input.ProcessEvents(*window)
		InputState inputState = input.ProcessEvents(*window);
		auto time = deltaClock.restart();
		double dt = time.asSeconds();

		ImGui::SFML::Update(*window, time);
		rmlContext->Update(); // --- 2. Update RmlUi ---

		inputState.DrawToWindow();
		if (macro.active)
		{
			macro.Execute(state.get());
			InputState copy = InputState(macro.inputState);
			inputState = copy;
		}
		state->Update(inputState, dt);

		window->clear(sf::Color(0, 0, 0));
		state->Render();

		// --- 3. Render RmlUi ---
		// pushGLStates / popGLStates keeps RmlUi's GL3 state from breaking SFML or ImGui
		window->pushGLStates();
		rmlRenderInterface.BeginFrame();
		rmlContext->Render();
		rmlRenderInterface.EndFrame();
		window->popGLStates();

		ImGui::SFML::Render(*window);

		window->display();
	}

	// --- 4. Shutdown RmlUi (before rmlSystemInterface / rmlRenderInterface go out of scope) ---
	Rml::Shutdown();
	ImGui::SFML::Shutdown();

	if (server)
		server->Stop();
	return 0;
}