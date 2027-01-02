#pragma once
#include "../../Core/PCH.hpp"
#include "../../Input/Input.hpp"

namespace cc
{
    // A modal window over the editor, which receives all input while open.
    // To open one, pass it to FlowchartEditor::OpenPopup().
    class FlowchartPopup
    {
    public:
        virtual ~FlowchartPopup() = default;

        // Returns false once the popup should close.
        virtual bool Update(InputState &inputState, sf::Vector2f screenSize) = 0;
        virtual void Draw(sf::RenderTarget &target) = 0; // in screen pixels
    };
}