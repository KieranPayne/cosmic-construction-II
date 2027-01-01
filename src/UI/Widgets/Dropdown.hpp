#pragma once
// Dropdown.hpp - an HTML <select>-style control for SFML 3.
//
// Usage (per frame):
//     Dropdown::Capture cap = box.Update(in);
//     if (!cap.mouse) { /* click is free for the game */ }
//     box.Draw(window); // draw LAST so the open list sits on top of other UI
//
// Setup:
//     Dropdown dd(font);
//     dd.SetPosition({20.f, 20.f});
//     dd.SetWidth(200.f);
//     dd.AddItem("Low", "low");
//     dd.AddItem("Medium", "med");
//     dd.AddItem("High", "high");
//     dd.SetOnChange([](int index) { /* user picked an item */ });
//
// Keyboard: this class doesn't read keys itself (it only sees InputState's
// mouse). Wire your own keys to Open()/Close()/HighlightNext()/
// HighlightPrevious()/ConfirmHighlight() while cap.keyboard is true, and the
// mouse wheel to Scroll() while cap.mouse is true.

#include <SFML/Graphics.hpp>
#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include "../../Input/Input.hpp"

class Dropdown
{
public:
    struct Capture
    {
        bool keyboard = false; // focused or open (arrow keys / Enter / Escape are yours)
        bool mouse = false;    // pointer over the header or open list, or a click in progress
    };

    struct Item
    {
        std::string label;
        std::string value;
        bool disabled = false;
    };

    // The font must outlive the dropdown.
    explicit Dropdown(const sf::Font &font) : font_(&font) {}

    // ---------------------------------------------------------------- layout
    void SetPosition(sf::Vector2f position) { position_ = position; }
    void SetWidth(float width) { width_ = width; }
    // Height of the header, and of each row in the list.
    void SetHeight(float height) { height_ = height; }
    void SetCharacterSize(unsigned int size) { charSize_ = size; }
    void SetFont(const sf::Font &font) { font_ = &font; }
    // Max rows shown before the list scrolls.
    void SetMaxVisibleItems(std::size_t count) { maxVisible_ = std::max<std::size_t>(1, count); }
    // Open the list above the header instead of below it.
    void SetOpenUpward(bool upward) { openUpward_ = upward; }
    sf::Vector2f GetPosition() const { return position_; }
    float GetWidth() const { return width_; }
    float GetHeight() const { return height_; }

    // ---------------------------------------------------------------- colours
    void SetBackgroundColor(sf::Color color) { background_ = color; }
    void SetListColor(sf::Color color) { listColor_ = color; }
    void SetHighlightColor(sf::Color color) { highlightColor_ = color; }
    void SetTextColor(sf::Color color) { textColor_ = color; }
    void SetPlaceholderColor(sf::Color color) { placeholderColor_ = color; }
    void SetBorderColor(sf::Color color) { borderColor_ = color; }

    // ------------------------------------------------------------------ items
    void AddItem(const std::string &label, const std::string &value = "", bool disabled = false)
    {
        items_.push_back({label, value.empty() ? label : value, disabled});
    }
    void SetItems(const std::vector<std::string> &labels)
    {
        Clear();
        for (const std::string &label : labels)
        {
            AddItem(label);
        }
    }
    void Clear()
    {
        items_.clear();
        selected_ = highlighted_ = -1;
        scrollOffset_ = 0;
        open_ = false;
    }
    std::size_t GetItemCount() const { return items_.size(); }
    void SetItemDisabled(std::size_t index, bool disabled)
    {
        if (index < items_.size())
        {
            items_[index].disabled = disabled;
        }
    }

    // ------------------------------------------------- HTML <select> attributes
    // -1 = nothing selected (the placeholder is shown). Like HTML, setting the
    // selection from code does not fire the change event.
    void SetSelectedIndex(int index)
    {
        selected_ = (index >= 0 && index < Count()) ? index : -1;
    }
    int GetSelectedIndex() const { return selected_; }
    // Select by value; returns false if no item has that value.
    bool SetSelectedValue(const std::string &value)
    {
        for (int i = 0; i < Count(); ++i)
        {
            if (items_[i].value == value)
            {
                selected_ = i;
                return true;
            }
        }
        return false;
    }
    std::string GetSelectedLabel() const { return selected_ >= 0 ? items_[selected_].label : std::string(); }
    std::string GetSelectedValue() const { return selected_ >= 0 ? items_[selected_].value : std::string(); }

    void SetPlaceholder(const std::string &placeholder) { placeholder_ = placeholder; }
    void SetDisabled(bool disabled)
    {
        disabled_ = disabled;
        if (disabled_)
        {
            open_ = focused_ = pressedHeader_ = false;
            pressedItem_ = -1;
        }
    }
    bool GetDisabled() const { return disabled_; }
    void SetRequired(bool required) { required_ = required; }
    bool GetRequired() const { return required_; }
    void SetName(const std::string &name) { name_ = name; }
    const std::string &GetName() const { return name_; }

    // ------------------------------------------------------------- DOM methods
    void Focus()
    {
        if (!disabled_)
        {
            focused_ = true;
        }
    }
    void Blur()
    {
        focused_ = false;
        open_ = false;
    }
    bool IsFocused() const { return focused_; }
    bool IsOpen() const { return open_; }
    void Open()
    {
        if (disabled_ || items_.empty())
        {
            return;
        }
        open_ = true;
        focused_ = true;
        highlighted_ = (selected_ >= 0) ? selected_ : NextEnabled(-1, +1);
        EnsureVisible(highlighted_);
    }
    void Close() { open_ = false; }
    void Click() // like element.click()
    {
        open_ ? Close() : Open();
    }
    // A required dropdown is valid only when something is selected.
    bool CheckValidity() const { return !required_ || selected_ >= 0; }

    // "change" event: fires with the new index whenever the user picks an item.
    void SetOnChange(std::function<void(int)> callback) { onChange_ = std::move(callback); }

    // ------------------------------------------------ keyboard / wheel helpers
    void HighlightNext() { MoveHighlight(+1); }
    void HighlightPrevious() { MoveHighlight(-1); }
    // Enter/Space while open: pick the highlighted row and close.
    void ConfirmHighlight()
    {
        if (open_ && highlighted_ >= 0)
        {
            Choose(highlighted_);
        }
        open_ = false;
    }
    // Positive = scroll down. One unit per mouse-wheel notch.
    void Scroll(int rows)
    {
        scrollOffset_ += rows;
        ClampScroll();
    }

    // ------------------------------------------------------------- per frame
    Capture Update(InputState &input)
    {
        Capture cap;
        if (disabled_)
        {
            open_ = pressedHeader_ = false;
            pressedItem_ = -1;
            return cap;
        }

        ClampScroll();

        const bool blocked = input.mouseIsBlocked;
        const sf::Vector2f mouse = input.mousePosition;
        const sf::FloatRect header(position_, {width_, height_});
        const sf::FloatRect list = ListRect();

        const bool hoverHeader = !blocked && header.contains(mouse);
        const bool hoverList = !blocked && open_ && list.contains(mouse);

        int hoverItem = -1;
        if (hoverList)
        {
            hoverItem = scrollOffset_ + static_cast<int>((mouse.y - list.position.y) / height_);
            if (hoverItem >= Count())
            {
                hoverItem = -1;
            }
        }
        if (hoverItem >= 0 && !items_[hoverItem].disabled)
        {
            highlighted_ = hoverItem;
        }

        if (blocked)
        {
            pressedHeader_ = false;
            pressedItem_ = -1;
        }
        else if (input.Pressed(sf::Mouse::Button::Left))
        {
            if (hoverHeader)
            {
                pressedHeader_ = true;
                focused_ = true;
            }
            else if (hoverList)
            {
                pressedItem_ = hoverItem;
                focused_ = true;
            }
            else
            {
                // Click elsewhere: close and blur. The click is NOT captured,
                // so it still reaches whatever is underneath.
                open_ = false;
                focused_ = false;
            }
        }
        else if (input.Released(sf::Mouse::Button::Left))
        {
            if (pressedHeader_ && hoverHeader)
            {
                Click();
            }
            else if (pressedItem_ >= 0 && pressedItem_ == hoverItem)
            {
                Choose(hoverItem);
                open_ = false;
            }
            pressedHeader_ = false;
            pressedItem_ = -1;
        }

        cap.mouse = hoverHeader || hoverList || pressedHeader_ || pressedItem_ >= 0;
        cap.keyboard = focused_ || open_;
        return cap;
    }

    void Draw(sf::RenderTarget &target) const
    {
        auto dim = [this](sf::Color c, float factor)
        {
            if (disabled_)
            {
                c.a = static_cast<std::uint8_t>(c.a * factor);
            }
            return c;
        };

        const float pad = height_ * 0.3f;
        const float arrowZone = height_; // square at the right end of the header

        // ---- header
        sf::RectangleShape box({width_, height_});
        box.setPosition(position_);
        box.setFillColor(dim(background_, 0.6f));
        box.setOutlineThickness(-1.f);
        box.setOutlineColor(focused_ ? sf::Color(60, 120, 255) : dim(borderColor_, 0.6f));
        target.draw(box);

        const bool hasSelection = selected_ >= 0;
        DrawLabel(target, hasSelection ? items_[selected_].label : placeholder_,
                  position_.x + pad, position_.y, width_ - pad - arrowZone,
                  hasSelection ? dim(textColor_, 0.5f) : dim(placeholderColor_, 0.5f));

        // ---- arrow (points down when closed, up when open)
        const float cx = position_.x + width_ - arrowZone * 0.5f;
        const float cy = position_.y + height_ * 0.5f;
        const float a = height_ * 0.15f;
        sf::ConvexShape arrow(3);
        if (open_)
        {
            arrow.setPoint(0, {cx - a, cy + a * 0.5f});
            arrow.setPoint(1, {cx + a, cy + a * 0.5f});
            arrow.setPoint(2, {cx, cy - a * 0.8f});
        }
        else
        {
            arrow.setPoint(0, {cx - a, cy - a * 0.5f});
            arrow.setPoint(1, {cx + a, cy - a * 0.5f});
            arrow.setPoint(2, {cx, cy + a * 0.8f});
        }
        arrow.setFillColor(dim(textColor_, 0.5f));
        target.draw(arrow);

        if (!open_ || items_.empty())
        {
            return;
        }

        // ---- list
        const sf::FloatRect list = ListRect();
        sf::RectangleShape panel(list.size);
        panel.setPosition(list.position);
        panel.setFillColor(listColor_);
        panel.setOutlineThickness(-1.f);
        panel.setOutlineColor(borderColor_);
        target.draw(panel);

        const int visible = VisibleCount();
        const bool scrollable = Count() > visible;
        const float textWidth = width_ - 2.f * pad - (scrollable ? 6.f : 0.f);

        for (int row = 0; row < visible; ++row)
        {
            const int index = scrollOffset_ + row;
            const float y = list.position.y + row * height_;
            const Item &item = items_[index];

            if (index == highlighted_ && !item.disabled)
            {
                sf::RectangleShape hl({width_ - 2.f, height_});
                hl.setPosition({list.position.x + 1.f, y});
                hl.setFillColor(highlightColor_);
                target.draw(hl);
            }

            sf::Color color = textColor_;
            if (item.disabled)
            {
                color.a = static_cast<std::uint8_t>(color.a * 0.4f);
            }
            DrawLabel(target, item.label, position_.x + pad, y, textWidth, color);

            if (index == selected_)
            {
                // Small marker on the selected row.
                sf::RectangleShape mark({3.f, height_ * 0.5f});
                mark.setPosition({list.position.x + 2.f, y + height_ * 0.25f});
                mark.setFillColor(sf::Color(50, 190, 80));
                target.draw(mark);
            }
        }

        if (scrollable)
        {
            const float trackH = list.size.y - 2.f;
            const float thumbH = std::max(12.f, trackH * visible / Count());
            const float maxScroll = static_cast<float>(Count() - visible);
            const float thumbY = list.position.y + 1.f + (trackH - thumbH) * (scrollOffset_ / maxScroll);
            sf::RectangleShape thumb({4.f, thumbH});
            thumb.setPosition({list.position.x + width_ - 6.f, thumbY});
            thumb.setFillColor(sf::Color(255, 255, 255, 90));
            target.draw(thumb);
        }
    }

private:
    const sf::Font *font_;
    sf::Vector2f position_{0.f, 0.f};
    float width_ = 160.f;
    float height_ = 28.f;
    unsigned int charSize_ = 16;
    std::size_t maxVisible_ = 6;
    bool openUpward_ = false;

    sf::Color background_ = sf::Color(50, 50, 55);
    sf::Color listColor_ = sf::Color(35, 35, 40);
    sf::Color highlightColor_ = sf::Color(70, 100, 170);
    sf::Color textColor_ = sf::Color::White;
    sf::Color placeholderColor_ = sf::Color(150, 150, 150);
    sf::Color borderColor_ = sf::Color(110, 110, 120);

    std::vector<Item> items_;
    int selected_ = -1;
    int highlighted_ = -1;
    int scrollOffset_ = 0; // index of the first visible row
    std::string placeholder_ = "Select...";
    std::string name_;

    bool disabled_ = false;
    bool required_ = false;
    bool focused_ = false;
    bool open_ = false;
    bool pressedHeader_ = false;
    int pressedItem_ = -1;
    std::function<void(int)> onChange_;

    int Count() const { return static_cast<int>(items_.size()); }
    int VisibleCount() const { return static_cast<int>(std::min(items_.size(), maxVisible_)); }

    sf::FloatRect ListRect() const
    {
        const float h = VisibleCount() * height_;
        const float y = openUpward_ ? position_.y - h : position_.y + height_;
        return sf::FloatRect({position_.x, y}, {width_, h});
    }

    void ClampScroll()
    {
        const int maxScroll = std::max(0, Count() - VisibleCount());
        scrollOffset_ = std::clamp(scrollOffset_, 0, maxScroll);
    }

    void EnsureVisible(int index)
    {
        if (index < 0)
        {
            return;
        }
        if (index < scrollOffset_)
        {
            scrollOffset_ = index;
        }
        else if (index >= scrollOffset_ + VisibleCount())
        {
            scrollOffset_ = index - VisibleCount() + 1;
        }
        ClampScroll();
    }

    // Next enabled item after `from` in direction `dir`; -1 if none.
    int NextEnabled(int from, int dir) const
    {
        for (int i = from + dir; i >= 0 && i < Count(); i += dir)
        {
            if (!items_[i].disabled)
            {
                return i;
            }
        }
        return -1;
    }

    void MoveHighlight(int dir)
    {
        if (!open_)
        {
            Open();
            return;
        }
        const int next = NextEnabled(highlighted_, dir);
        if (next >= 0)
        {
            highlighted_ = next;
            EnsureVisible(highlighted_);
        }
    }

    // User-driven selection: fires the change event when the value changes.
    void Choose(int index)
    {
        if (index < 0 || index >= Count() || items_[index].disabled)
        {
            return;
        }
        const bool changed = (index != selected_);
        selected_ = index;
        if (changed && onChange_)
        {
            onChange_(selected_);
        }
    }

    // Draws a single-line label, truncated with "..." to fit maxWidth,
    // vertically centred in a row starting at `top`.
    void DrawLabel(sf::RenderTarget &target, const std::string &label,
                   float x, float top, float maxWidth, sf::Color color) const
    {
        auto make = [this](const std::string &s)
        {
            return sf::Text(*font_, sf::String::fromUtf8(s.begin(), s.end()), charSize_);
        };

        sf::Text text = make(label);
        if (text.getLocalBounds().size.x > maxWidth)
        {
            std::string cut = label;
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
        const float lineH = font_->getLineSpacing(charSize_);
        text.setPosition({x, top + (height_ - lineH) * 0.5f});
        target.draw(text);
    }
};