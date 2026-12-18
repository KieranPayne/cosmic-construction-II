#pragma once
#include "../State.hpp"
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/EventListener.h>
#include <RmlUi/Core/ID.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace cc
{
	class MainMenu : public Kosmic::State
	{
	public:
		enum MenuState
		{
			TITLE_SCREEN,
			HOST_MENU,
			NEW_GAME,
			LOAD_GAME,
			JOIN_GAME
		} currentState;

		char saveName[100];
		char seed[100];
		char ipAddress[100];
		std::string connectError;

		std::vector<std::string> names;
		std::vector<std::string> directories;
		std::vector<std::string> playTimes;

		MainMenu(sf::RenderTarget *target);
		~MainMenu();

		void GetNames();
		void SetScreen(MenuState newState);
		void RefreshSaveList();
		void ConnectToHost();
		void DerivedUpdate();

		// Kept for safe deferred state transitions (actions may destroy *this)
		std::function<void()> pendingAction;

	private:
		struct CallbackListener : public Rml::EventListener
		{
			std::function<void(Rml::Event &)> fn;
			Rml::Element *attachedElement = nullptr;
			Rml::EventId eventId = Rml::EventId::Invalid;

			CallbackListener(std::function<void(Rml::Event &)> f, Rml::EventId id)
				: fn(std::move(f)), eventId(id) {}

			void ProcessEvent(Rml::Event &event) override
			{
				if (fn)
					fn(event);
			}

			void OnAttach(Rml::Element *element) override
			{
				attachedElement = element;
			}

			void OnDetach(Rml::Element *) override
			{
				attachedElement = nullptr;
			}

			void Detach()
			{
				if (attachedElement)
				{
					Rml::Element *el = attachedElement;
					attachedElement = nullptr;
					el->RemoveEventListener(eventId, this);
				}
			}
		};

		Rml::ElementDocument *doc = nullptr;
		std::vector<std::unique_ptr<CallbackListener>> listeners;
		std::vector<std::unique_ptr<CallbackListener>> saveListListeners;

		void BindEvent(const std::string &id, Rml::EventId eventId, std::function<void(Rml::Event &)> fn);
		void BindClick(const std::string &id, std::function<void(Rml::Event &)> fn);
		void BindDynamicClick(const std::string &id, std::function<void(Rml::Event &)> fn);
		void BindPlaceholder(const std::string &inputId, const std::string &placeholderId);
		void SetElementVisible(const std::string &id, bool visible);
		std::string GetInputValue(const std::string &id);
		void SetInputValue(const std::string &id, const std::string &value);
		void SetConnectError(const std::string &msg);
		static std::string EscapeRml(const std::string &s);
	};
}