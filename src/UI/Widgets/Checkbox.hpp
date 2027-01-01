#pragma once
// Checkbox.hpp - an HTML <input type="checkbox">-style control for SFML 3.
//
// Usage (per frame):
//     Checkbox::Capture cap = box.Update(in);
//     if (!cap.mouse) { /* click is free for the game */ }
//     box.Draw(window);

#include <SFML/Graphics.hpp>
#include <algorithm>
#include <functional>
#include <string>
#include "../../Input/Input.hpp"

class Checkbox
{
public:
    struct Capture
    {
        bool keyboard = false; // focused (Space toggles)
        bool mouse = false;    // pointer over the box or a click in progress
    };

    explicit Checkbox(const std::string &tickImagePath = "content/resources/images/tick.png")
        : tickPath_(tickImagePath)
    {
    }

    // ---------------------------------------------------------------- layout
    void SetPosition(sf::Vector2f position) { position_ = position; }
    void SetSize(float size) { size_ = size; }
    void SetBackgroundColor(sf::Color color) { background_ = color; }
    void SetTickColor(sf::Color color) { tickColor_ = color; }
    sf::Vector2f GetPosition() const { return position_; }
    float GetSize() const { return size_; }

    // ------------------------------------------------- HTML <input> attributes
    void SetChecked(bool checked)
    {
        checked_ = checked;
        indeterminate_ = false;
    }
    bool GetChecked() const { return checked_; }
    void SetIndeterminate(bool indeterminate) { indeterminate_ = indeterminate; }
    bool GetIndeterminate() const { return indeterminate_; }
    void SetDisabled(bool disabled)
    {
        disabled_ = disabled;
        if (disabled_)
        {
            focused_ = pressed_ = false;
        }
    }
    bool GetDisabled() const { return disabled_; }
    void SetRequired(bool required) { required_ = required; }
    bool GetRequired() const { return required_; }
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
        if (!disabled_)
        {
            Toggle();
        }
    }
    // A required checkbox is valid only when checked.
    bool CheckValidity() const { return !required_ || checked_; }

    // "change" event: fires whenever the user toggles the box.
    void SetOnChange(std::function<void(bool)> callback) { onChange_ = std::move(callback); }

    // ------------------------------------------------------------- per frame
    Capture Update(InputState &input)
    {
        Capture cap;
        if (disabled_)
        {
            pressed_ = false;
            return cap;
        }

        const sf::FloatRect rect(position_, {size_, size_});
        const bool hover = !input.mouseIsBlocked && rect.contains(input.mousePosition);

        if (input.mouseIsBlocked)
        {
            pressed_ = false;
        }
        else if (input.Pressed(sf::Mouse::Button::Left))
        {
            pressed_ = hover;
        }
        else if (input.Released(sf::Mouse::Button::Left))
        {
            if (pressed_ && hover)
            {
                Toggle();
            }
            pressed_ = false;
        }

        cap.mouse = hover || pressed_;
        return cap;
    }

    void Draw(sf::RenderTarget &target) const
    {
        sf::Color bg = background_;
        sf::Color tick = tickColor_;
        if (disabled_)
        {
            bg.a = static_cast<std::uint8_t>(bg.a * 0.6f);
            tick.a = static_cast<std::uint8_t>(tick.a * 0.5f);
        }

        sf::RectangleShape box({size_, size_});
        box.setPosition(position_);
        box.setFillColor(bg);
        box.setOutlineThickness(-1.f);
        box.setOutlineColor(sf::Color(tickColor_.r, tickColor_.g, tickColor_.b, 120));
        target.draw(box);

        if (indeterminate_)
        {
            const float pad = size_ * 0.15f;
            sf::RectangleShape bar({size_ - 2.f * pad, std::max(2.f, size_ * 0.12f)});
            bar.setPosition({position_.x + pad, position_.y + (size_ - bar.getSize().y) * 0.5f});
            bar.setFillColor(tick);
            target.draw(bar);
        }
        else if (checked_)
        {
            const sf::Texture &tex = Tick();
            const sf::Vector2f ts(tex.getSize());
            if (ts.x > 0.f && ts.y > 0.f)
            {
                sf::Sprite sprite(tex);
                sprite.setScale({size_ / ts.x, size_ / ts.y});
                sprite.setPosition(position_);
                sprite.setColor(tick);
                target.draw(sprite);
            }
        }
    }

private:
    std::string tickPath_;
    sf::Vector2f position_{0.f, 0.f};
    float size_ = 20.f;
    sf::Color background_ = sf::Color::White;
    sf::Color tickColor_ = sf::Color::Black;

    bool checked_ = false;
    bool indeterminate_ = false;
    bool disabled_ = false;
    bool required_ = false;
    std::string name_;
    std::string value_ = "on";

    bool focused_ = false;
    bool pressed_ = false;
    std::function<void(bool)> onChange_;

    void Toggle()
    {
        checked_ = !checked_;
        indeterminate_ = false;
        if (onChange_)
        {
            onChange_(checked_);
        }
    }

    // Loaded once and shared by every checkbox using the same path.
    const sf::Texture &Tick() const
    {
        static std::string loadedPath;
        static sf::Texture texture;
        if (loadedPath != tickPath_)
        {
            loadedPath = tickPath_;
            if (texture.loadFromFile(tickPath_))
            {
                texture.setSmooth(true);
            }
        }
        return texture;
    }
};