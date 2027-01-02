#pragma once
#include "FlowchartPopup.hpp"
#include "FlowchartParam.hpp"
#include "../../UI/Widgets/Button.hpp"
#include "../../UI/Widgets/Dropdown.hpp"
#include "../../UI/Widgets/TextInput.hpp"

#include <functional>
#include <string>

namespace cc
{
    // Asks for the name and type of a new variable.
    class FlowchartAddVariablePopup : public FlowchartPopup
    {
    public:
        // Returns why the variable was rejected, or "" once it has been added.
        using Submit = std::function<std::string(const std::string &name, FlowchartValueType type)>;

        explicit FlowchartAddVariablePopup(Submit submit);

        bool Update(InputState &inputState, sf::Vector2f screenSize) override;
        void Draw(sf::RenderTarget &target) override;

    private:
        Submit submit_;
        TextInput nameInput_;
        Dropdown typeDropdown_;
        Button addButton_;
        Button cancelButton_;
        std::string error_;
        bool addRequested_ = false;
        bool cancelRequested_ = false;

        sf::FloatRect Layout(sf::Vector2f screenSize); // positions the widgets, returns the window
    };
}