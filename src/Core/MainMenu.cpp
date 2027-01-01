#include "MainMenu.hpp"
#include "Main.hpp"
#include "../Deprecated/Timer.hpp"
#include "../Serialization/SaveManager.hpp"
#include "../Utilities/Utils.hpp"
#include "../States/Client.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <algorithm>
#include <cstring>
#include <iomanip>
#include <sstream>

namespace cc
{
	MainMenu::MainMenu(sf::RenderTarget *target)
	{
		currentState = TITLE_SCREEN;
		std::strcpy(saveName, "");
		std::strcpy(seed, "");
		std::strcpy(ipAddress, "");
		connectError = "";
		this->renderTarget = target;

		if (rmlContext)
		{
			Rml::Vector2i dims = rmlContext->GetDimensions();
			float dpRatio = std::max(0.5f, std::min(dims.x / 1280.f, dims.y / 720.f));
			rmlContext->SetDensityIndependentPixelRatio(dpRatio);

			doc = rmlContext->LoadDocument("content/resources/ui/main_menu.rml");
			if (doc)
			{
				// Placeholder focus/blur handling
				BindPlaceholder("input_save_name", "placeholder_save_name");
				BindPlaceholder("input_ip", "placeholder_ip");

				// Title screen buttons
				BindClick("btn_host", [this](Rml::Event &)
						  { SetScreen(HOST_MENU); });
				BindClick("btn_join", [this](Rml::Event &)
						  {
					std::strcpy(ipAddress, "");
					SetInputValue("input_ip", "");
					SetElementVisible("placeholder_ip", true);
					SetConnectError("");
					SetScreen(JOIN_GAME); });
				BindClick("btn_quick_start", [this](Rml::Event &)
						  { pendingAction = []
							{
								SaveManager::CreateSave("quick start save", "");
							}; });

				// Host menu buttons
				BindClick("btn_new_game", [this](Rml::Event &)
						  {
					std::strcpy(saveName, "");
					std::strcpy(seed, "");
					SetInputValue("input_save_name", "");
					SetElementVisible("placeholder_save_name", true);
					SetInputValue("input_seed", "");
					SetScreen(NEW_GAME); });
				BindClick("btn_load_game", [this](Rml::Event &)
						  {
					GetNames();
					RefreshSaveList();
					SetScreen(LOAD_GAME); });
				BindClick("btn_host_back", [this](Rml::Event &)
						  { SetScreen(TITLE_SCREEN); });

				// New game buttons
				BindClick("btn_new_done", [this](Rml::Event &)
						  {
					std::string name = GetInputValue("input_save_name");
					std::string s = GetInputValue("input_seed");
					std::strncpy(saveName, name.c_str(), sizeof(saveName) - 1);
					saveName[sizeof(saveName) - 1] = '\0';
					std::strncpy(seed, s.c_str(), sizeof(seed) - 1);
					seed[sizeof(seed) - 1] = '\0';

					pendingAction = [name, s]
					{
						SaveManager::CreateSave(name.c_str(), s.c_str());
					}; });
				BindClick("btn_new_back", [this](Rml::Event &)
						  { SetScreen(HOST_MENU); });

				// Load game back button
				BindClick("btn_load_back", [this](Rml::Event &)
						  { SetScreen(HOST_MENU); });

				// Join game buttons
				BindClick("btn_connect", [this](Rml::Event &)
						  {
					std::string ip = GetInputValue("input_ip");
					std::strncpy(ipAddress, ip.c_str(), sizeof(ipAddress) - 1);
					ipAddress[sizeof(ipAddress) - 1] = '\0';

					pendingAction = [this]
					{
						ConnectToHost();
					}; });
				BindClick("btn_join_back", [this](Rml::Event &)
						  { SetScreen(TITLE_SCREEN); });

				SetScreen(TITLE_SCREEN);
				doc->Show();
			}
		}
	}

	MainMenu::~MainMenu()
	{
		for (auto &l : saveListListeners)
		{
			l->Detach();
		}
		saveListListeners.clear();

		for (auto &l : listeners)
		{
			l->Detach();
		}
		listeners.clear();

		if (doc)
		{
			doc->Close();
			doc = nullptr;
		}
	}
	void MainMenu::BindClick(const std::string &id, std::function<void(Rml::Event &)> fn)
	{
		BindEvent(id, Rml::EventId::Click, std::move(fn));
	}

	void MainMenu::BindEvent(const std::string &id, Rml::EventId eventId, std::function<void(Rml::Event &)> fn)
	{
		if (!doc)
			return;
		if (Rml::Element *el = doc->GetElementById(id))
		{
			auto listener = std::make_unique<CallbackListener>(std::move(fn), eventId);
			el->AddEventListener(eventId, listener.get());
			listeners.push_back(std::move(listener));
		}
	}

	void MainMenu::BindDynamicClick(const std::string &id, std::function<void(Rml::Event &)> fn)
	{
		if (!doc)
			return;
		if (Rml::Element *el = doc->GetElementById(id))
		{
			auto listener = std::make_unique<CallbackListener>(std::move(fn), Rml::EventId::Click);
			el->AddEventListener(Rml::EventId::Click, listener.get());
			saveListListeners.push_back(std::move(listener));
		}
	}

	void MainMenu::BindPlaceholder(const std::string &inputId, const std::string &placeholderId)
	{
		BindEvent(inputId, Rml::EventId::Focus, [this, placeholderId](Rml::Event &)
				  { SetElementVisible(placeholderId, false); });
		BindEvent(inputId, Rml::EventId::Blur, [this, inputId, placeholderId](Rml::Event &)
				  { SetElementVisible(placeholderId, GetInputValue(inputId).empty()); });
	}

	void MainMenu::SetElementVisible(const std::string &id, bool visible)
	{
		if (!doc)
			return;
		if (Rml::Element *el = doc->GetElementById(id))
		{
			el->SetClass("hidden", !visible);
		}
	}

	std::string MainMenu::GetInputValue(const std::string &id)
	{
		if (!doc)
			return "";
		if (auto *input = rmlui_dynamic_cast<Rml::ElementFormControlInput *>(doc->GetElementById(id)))
		{
			return input->GetValue();
		}
		return "";
	}

	void MainMenu::SetInputValue(const std::string &id, const std::string &value)
	{
		if (!doc)
			return;
		if (auto *input = rmlui_dynamic_cast<Rml::ElementFormControlInput *>(doc->GetElementById(id)))
		{
			input->SetValue(value);
		}
	}

	void MainMenu::SetConnectError(const std::string &msg)
	{
		connectError = msg;
		if (!doc)
			return;
		if (Rml::Element *el = doc->GetElementById("connect_error"))
		{
			el->SetInnerRML(EscapeRml(msg));
			el->SetClass("hidden", msg.empty());
		}
	}

	std::string MainMenu::EscapeRml(const std::string &s)
	{
		std::string out;
		out.reserve(s.size());
		for (char c : s)
		{
			switch (c)
			{
			case '&':
				out += "&amp;";
				break;
			case '<':
				out += "&lt;";
				break;
			case '>':
				out += "&gt;";
				break;
			case '"':
				out += "&quot;";
				break;
			default:
				out += c;
				break;
			}
		}
		return out;
	}

	void MainMenu::SetScreen(MenuState newState)
	{
		currentState = newState;
		if (!doc)
			return;

		if (rmlContext)
		{
			if (Rml::Element *focus = rmlContext->GetFocusElement())
			{
				focus->Blur();
			}
		}

		SetElementVisible("screen_title", currentState == TITLE_SCREEN);
		SetElementVisible("screen_host", currentState == HOST_MENU);
		SetElementVisible("screen_new_game", currentState == NEW_GAME);
		SetElementVisible("screen_load_game", currentState == LOAD_GAME);
		SetElementVisible("screen_join", currentState == JOIN_GAME);
	}

	void MainMenu::DerivedUpdate()
	{
		if (inputState.Pressed(sf::Keyboard::Key::Escape) && (currentState != TITLE_SCREEN))
		{
			if (currentState == NEW_GAME || currentState == LOAD_GAME)
			{
				SetScreen(HOST_MENU);
			}
			else
			{
				SetScreen(TITLE_SCREEN);
			}
		}

		if (pendingAction)
		{
			auto action = std::move(pendingAction); // move out of the member first
			pendingAction = nullptr;
			action(); // may destroy *this; return immediately
			return;	  // do NOT touch any members after this
		}
	}

	void MainMenu::GetNames()
	{
		playTimes = {};
		names = {};
		directories = {};
		std::vector<uint64_t> times = {};
		std::string path = SaveManager::GetSavedataDir();
		if (SaveManager::DirExists(path))
		{
			auto dirs = SaveManager::ListDirectories(path);
			for (auto d : dirs)
			{
				std::string fullPath = path + "/" + d;
				nlohmann::json j = nlohmann::json::parse(SaveManager::ReadData(fullPath + "/metadata.json"));
				uint64_t time = j["modified"];
				std::string playTime;
				int seconds = j["playTime"];
				if (seconds < 60)
				{
					playTime = std::to_string(seconds) + " seconds";
				}
				else if (seconds < 60 * 60)
				{
					playTime = (std::ostringstream() << std::fixed << std::setprecision(1) << (seconds / 60.f)).str() + " minutes";
				}
				else if (seconds < 60 * 60 * 24)
				{
					playTime = (std::ostringstream() << std::fixed << std::setprecision(1) << (seconds / 60.f / 60.f)).str() + " hours";
				}
				else
				{
					playTime = (std::ostringstream() << std::fixed << std::setprecision(1) << (seconds / 60.f / 60.f / 24.f)).str() + " days";
				}

				bool found = false;
				for (int i = 0; i < (int)times.size(); i++)
				{
					if (times[i] < time)
					{
						times.insert(times.begin() + i, time);
						names.insert(names.begin() + i, j["saveName"]);
						playTimes.insert(playTimes.begin() + i, playTime);
						directories.insert(directories.begin() + i, d);
						found = true;
						break;
					}
				}
				if (!found)
				{
					times.push_back(time);
					names.push_back(j["saveName"]);
					directories.push_back(d);
					playTimes.push_back(playTime);
				}
			}
		}
	}

	void MainMenu::RefreshSaveList()
	{
		if (!doc)
			return;
		Rml::Element *list = doc->GetElementById("save_list");
		if (!list)
			return;

		for (auto &l : saveListListeners)
		{
			l->Detach();
		}
		saveListListeners.clear();

		if (names.empty())
		{
			list->SetInnerRML("<div class=\"empty-saves\">No saves found</div>");
			return;
		}

		std::ostringstream rml;
		for (int i = 0; i < (int)names.size(); ++i)
		{
			rml << "<div class=\"save-item\" id=\"save_item_" << i << "\">"
				<< "<div class=\"save-name\">" << EscapeRml(names[i]) << "</div>"
				<< "<div class=\"save-time\">play time: " << EscapeRml(playTimes[i]) << "</div>"
				<< "<button class=\"btn-delete\" id=\"save_delete_" << i << "\">Delete</button>"
				<< "</div>";
		}
		list->SetInnerRML(rml.str());

		for (int i = 0; i < (int)names.size(); ++i)
		{
			std::string dirName = directories[i];

			BindDynamicClick("save_delete_" + std::to_string(i), [this, dirName](Rml::Event &ev)
							 {
				ev.StopPropagation();
				pendingAction = [this, dirName]
				{
					std::string path = dirName;
					SaveManager::DeleteDirectory(path);
					GetNames();
					RefreshSaveList();
				}; });

			BindDynamicClick("save_item_" + std::to_string(i), [this, dirName](Rml::Event &ev)
							 {
				if (Rml::Element *target = ev.GetTargetElement())
				{
					if (target->GetId().rfind("save_delete_", 0) == 0)
						return;
				}
				auto dirs = SaveManager::ListDirectories(SaveManager::GetSavedataDir());
				int index = 0;
				for (int j = 0; j < (int)dirs.size(); j++)
				{
					if (dirs[j] == dirName)
					{
						index = j;
						break;
					}
				}
				int idx = index;
				pendingAction = [idx]
				{
					SaveManager::LoadServer(idx);
				}; });
		}
	}

	void MainMenu::ConnectToHost()
	{
		std::string ip = ipAddress; // copy before we die
		auto ipResult = sf::IpAddress::resolve(ip);
		if (!ipResult)
		{
			SetConnectError("Invalid address");
			return;
		}

		auto c = std::make_unique<Client>(state->renderTarget);
		c->ConnectToServer(*ipResult, 5000);
		state = std::move(c);
	}
}