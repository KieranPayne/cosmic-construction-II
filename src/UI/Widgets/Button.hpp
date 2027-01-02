#pragma once
// Button.hpp - an HTML <button>-style control for SFML 3.
//
// Usage (per frame):
//     Button::Capture cap = button.Update(in);
//     if (!cap.mouse) { /* click is free for the game */ }
//     button.Draw(window);
//
// Setup:
//     Button button(font, "Start");
//     button.SetPosition({20.f, 20.f});
//     button.SetSize({160.f, 32.f});
//     button.SetOnClick([] { /* ... */ });
//
// Keyboard: this class doesn't read keys itself (it only sees InputState's
// mouse). Wire Enter/Space to Click() while cap.keyboard is true.

#include <SFML/Graphics.hpp>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include "../../Input/Input.hpp"

class Button
{
public:
    struct Capture
    {
        bool keyboard = false; // focused (Enter / Space are yours)
        bool mouse = false;    // pointer over the button or a click in progress
    };

    // The font must outlive the button.
    explicit Button(const sf::Font &font, const std::string &label = "")
        : font_(&font), label_(label)
    {
    }

    // ---------------------------------------------------------------- layout
    void SetPosition(sf::Vector2f position) { position_ = position; }
    void SetSize(sf::Vector2f size) { size_ = size; }
    void SetCharacterSize(unsigned int size) { charSize_ = size; }
    void SetFont(const sf::Font &font) { font_ = &font; }
    sf::Vector2f GetPosition() const { return position_; }
    sf::Vector2f GetSize() const { return size_; }

    // ---------------------------------------------------------------- colours
    void SetBackgroundColor(sf::Color color) { background_ = color; }
    void SetHoverColor(sf::Color color) { hoverColor_ = color; }
    void SetPressedColor(sf::Color color) { pressedColor_ = color; }
    void SetTextColor(sf::Color color) { textColor_ = color; }
    void SetBorderColor(sf::Color color) { borderColor_ = color; }

    // ------------------------------------------------ HTML <button> attributes
    // The text shown on the button (UTF-8).
    void SetLabel(const std::string &label) { label_ = label; }
    const std::string &GetLabel() const { return label_; }
    void SetDisabled(bool disabled)
    {
        disabled_ = disabled;
        if (disabled_)
        {
            focused_ = pressed_ = hovered_ = false;
        }
    }
    bool GetDisabled() const { return disabled_; }
    void SetName(const std::string &name) { name_ = name; }
    const std::string &GetName() const { return name_; }
    void SetValue(const std::string &value) { value_ = value; }
    const std::string &GetValue() const { return value_; }

    // ------------------------------------------------------------- DOM methods
    void Focus()
    {
        if (!disabled_)
        {
            focused_ = true;
        }
    }
    void Blur() { focused_ = false; }
    bool IsFocused() const { return focused_; }
    void Click() // like element.click()
    {
        if (disabled_)
        {
            return;
        }
        // Copied first: the action may replace this callback.
        const std::function<void()> action = onClick_;
        if (action)
        {
            action();
        }
    }

    // "click" event: fires when the user presses and releases on the button.
    void SetOnClick(std::function<void()> callback) { onClick_ = std::move(callback); }

    // ------------------------------------------------------------- per frame
    Capture Update(InputState &input)
    {
        Capture cap;
        if (disabled_)
        {
            pressed_ = hovered_ = false;
            return cap;
        }

        const sf::FloatRect rect(position_, size_);
        hovered_ = !input.mouseIsBlocked && rect.contains(input.mousePosition);
        bool clicked = false;

        if (input.mouseIsBlocked)
        {
            pressed_ = false;
        }
        else if (input.Pressed(sf::Mouse::Button::Left))
        {
            // Pressing elsewhere blurs. That click is NOT captured.
            pressed_ = focused_ = hovered_;
        }
        else if (input.Released(sf::Mouse::Button::Left))
        {
            clicked = pressed_ && hovered_;
            pressed_ = false;
        }

        cap.mouse = hovered_ || pressed_;
        cap.keyboard = focused_;

        // Last, so the action is free to change this button.
        if (clicked)
        {
            Click();
        }
        return cap;
    }

    void Draw(sf::RenderTarget &target) const
    {
        sf::Color bg = background_;
        if (pressed_ && hovered_)
        {
            bg = pressedColor_;
        }
        else if (hovered_ || pressed_)
        {
            bg = hoverColor_;
        }
        sf::Color text = textColor_;
        sf::Color border = focused_ ? sf::Color(60, 120, 255) : borderColor_;
        if (disabled_)
        {
            bg.a = static_cast<std::uint8_t>(bg.a * 0.6f);
            text.a = static_cast<std::uint8_t>(text.a * 0.5f);
            border.a = static_cast<std::uint8_t>(border.a * 0.6f);
        }

        sf::RectangleShape box(size_);
        box.setPosition(position_);
        box.setFillColor(bg);
        box.setOutlineThickness(-1.f);
        box.setOutlineColor(border);
        target.draw(box);

        DrawLabel(target, text);
    }

private:
    const sf::Font *font_;
    std::string label_;
    sf::Vector2f position_{0.f, 0.f};
    sf::Vector2f size_{160.f, 28.f};
    unsigned int charSize_ = 16;

    sf::Color background_ = sf::Color(50, 50, 55);
    sf::Color hoverColor_ = sf::Color(70, 100, 170);
    sf::Color pressedColor_ = sf::Color(50, 75, 130);
    sf::Color textColor_ = sf::Color::White;
    sf::Color borderColor_ = sf::Color(110, 110, 120);

    std::string name_;
    std::string value_;

    bool disabled_ = false;
    bool focused_ = false;
    bool hovered_ = false;
    bool pressed_ = false;
    std::function<void()> onClick_;

    // Draws the label centred, truncated with "..." if it doesn't fit.
    void DrawLabel(sf::RenderTarget &target, sf::Color color) const
    {
        auto make = [this](const std::string &s)
        {
            return sf::Text(*font_, sf::String::fromUtf8(s.begin(), s.end()), charSize_);
        };

        const float maxWidth = size_.x - size_.y * 0.6f;
        sf::Text text = make(label_);
        if (text.getLocalBounds().size.x > maxWidth)
        {
            std::string cut = label_;
            while (!cut.empty())
            {
                cut.pop_back();
                text = make(cut + "...");
                if (text.getLocalBounds().size.x <= maxWidth)
                {
                    break;
                }
            }
        }
        text.setFillColor(color);
        const sf::FloatRect bounds = text.getLocalBounds();
        const float lineH = font_->getLineSpacing(charSize_);
        // Rounded to whole pixels so the text stays sharp.
        text.setPosition({std::round(position_.x + (size_.x - bounds.size.x) * 0.5f - bounds.position.x),
                          std::round(position_.y + (size_.y - lineH) * 0.5f)});
        target.draw(text);
    }
};