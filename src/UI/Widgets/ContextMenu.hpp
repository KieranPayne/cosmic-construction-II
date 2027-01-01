#pragma once
// ContextMenu.hpp - a right-click style popup list of buttons for SFML 3.
//
// Usage (per frame):
//     ContextMenu::Capture cap = menu.Update(in);
//     if (!cap.mouse && in.Pressed(sf::Mouse::Button::Right))
//     {
//         menu.OpenAt(in.mousePosition);
//     }
//     menu.Draw(window); // draw LAST so the menu sits on top of other UI
//
// Setup:
//     ContextMenu menu(font);
//     menu.SetWidth(200.f);
//     menu.SetBounds(sf::Vector2f(window.getSize())); // keeps the menu on screen
//     menu.AddItem("Back", [] { /* ... */ });
//     menu.AddItem("Reload", [] { /* ... */ });
//     menu.AddItem("Paste", [] { /* ... */ }, true); // starts disabled
//
// Keyboard: this class doesn't read keys itself (it only sees InputState's
// mouse). Wire your own keys to Close()/HighlightNext()/HighlightPrevious()/
// ConfirmHighlight() while cap.keyboard is true, and the mouse wheel to
// Scroll() while cap.mouse is true.

#include <SFML/Graphics.hpp>
#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include "../../Input/Input.hpp"

class ContextMenu
{
public:
    struct Capture
    {
        bool keyboard = false; // open (arrow keys / Enter / Escape are yours)
        bool mouse = false;    // pointer over the menu, or a click in progress
    };

    struct Item
    {
        std::string label;
        std::function<void()> onClick;
        bool disabled = false;
    };

    // The font must outlive the menu.
    explicit ContextMenu(const sf::Font &font) : font_(&font) {}

    // ---------------------------------------------------------------- layout
    void SetWidth(float width) { width_ = width; }
    // Height of each row.
    void SetHeight(float height) { height_ = height; }
    void SetCharacterSize(unsigned int size) { charSize_ = size; }
    void SetFont(const sf::Font &font) { font_ = &font; }
    // Max rows shown before the menu scrolls.
    void SetMaxVisibleItems(std::size_t count) { maxVisible_ = std::max<std::size_t>(1, count); }
    // Area the menu must stay inside (usually the window size). {0, 0} = no limit.
    void SetBounds(sf::Vector2f bounds) { bounds_ = bounds; }
    sf::Vector2f GetPosition() const { return position_; } // where it was opened
    float GetWidth() const { return width_; }
    float GetHeight() const { return height_; }

    // ---------------------------------------------------------------- colours
    void SetListColor(sf::Color color) { listColor_ = color; }
    void SetHighlightColor(sf::Color color) { highlightColor_ = color; }
    void SetTextColor(sf::Color color) { textColor_ = color; }
    void SetBorderColor(sf::Color color) { borderColor_ = color; }

    // ------------------------------------------------------------------ items
    void AddItem(const std::string &label, std::function<void()> onClick = {}, bool disabled = false)
    {
        items_.push_back({label, std::move(onClick), disabled});
    }
    void Clear()
    {
        items_.clear();
        scrollOffset_ = 0;
        Close();
    }
    std::size_t GetItemCount() const { return items_.size(); }
    void SetItemDisabled(std::size_t index, bool disabled)
    {
        if (index < items_.size())
        {
            items_[index].disabled = disabled;
        }
    }

    void SetDisabled(bool disabled)
    {
        disabled_ = disabled;
        if (disabled_)
        {
            Close();
        }
    }
    bool GetDisabled() const { return disabled_; }
    void SetName(const std::string &name) { name_ = name; }
    const std::string &GetName() const { return name_; }

    // ------------------------------------------------------------ open / close
    // Opens with a corner at `position`, flipping left/up near the bounds.
    void OpenAt(sf::Vector2f position)
    {
        if (disabled_ || items_.empty())
        {
            return;
        }
        Close(); // reset any hover or click state from last time
        position_ = position;
        scrollOffset_ = 0;
        open_ = true;
    }
    void Close()
    {
        open_ = hovering_ = false;
        highlighted_ = pressedItem_ = -1;
    }
    bool IsOpen() const { return open_; }

    // ------------------------------------------------ keyboard / wheel helpers
    void HighlightNext() { MoveHighlight(+1); }
    void HighlightPrevious() { MoveHighlight(-1); }
    // Enter/Space while open: activate the highlighted row and close.
    void ConfirmHighlight()
    {
        if (open_ && highlighted_ >= 0)
        {
            Choose(highlighted_);
        }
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
        if (!open_)
        {
            return cap;
        }

        ClampScroll();

        const bool blocked = input.mouseIsBlocked;
        const sf::Vector2f mouse = input.mousePosition;
        const sf::FloatRect list = ListRect();
        const bool hoverList = !blocked && list.contains(mouse);

        int hoverItem = -1;
        if (hoverList)
        {
            hoverItem = scrollOffset_ + static_cast<int>((mouse.y - list.position.y) / height_);
            if (hoverItem >= Count())
            {
                hoverItem = -1;
            }
            highlighted_ = (hoverItem >= 0 && !items_[hoverItem].disabled) ? hoverItem : -1;
        }
        else if (hovering_)
        {
            highlighted_ = -1; // pointer just left the menu
        }
        hovering_ = hoverList;

        // Set before any callback runs, so the click that picks a row is captured.
        cap.mouse = hoverList || pressedItem_ >= 0;
        cap.keyboard = true;

        const bool pressed = input.Pressed(sf::Mouse::Button::Left) ||
                             input.Pressed(sf::Mouse::Button::Right);
        const bool released = input.Released(sf::Mouse::Button::Left) ||
                              input.Released(sf::Mouse::Button::Right);

        if (blocked)
        {
            pressedItem_ = -1;
            return cap;
        }
        if (pressed)
        {
            if (hoverList)
            {
                pressedItem_ = hoverItem;
            }
            else
            {
                // Click elsewhere: close. The click is NOT captured,
                // so it still reaches whatever is underneath.
                Close();
                return Capture{};
            }
        }
        if (released)
        {
            const int clicked = (pressedItem_ == hoverItem) ? hoverItem : -1;
            pressedItem_ = -1;
            if (clicked >= 0)
            {
                Choose(clicked);
            }
        }
        return cap;
    }

    void Draw(sf::RenderTarget &target) const
    {
        if (!open_ || items_.empty())
        {
            return;
        }

        const float pad = height_ * 0.3f;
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
            DrawLabel(target, item.label, list.position.x + pad, y, textWidth, color);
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
    sf::Vector2f bounds_{0.f, 0.f};
    float width_ = 160.f;
    float height_ = 28.f;
    unsigned int charSize_ = 16;
    std::size_t maxVisible_ = 10;

    sf::Color listColor_ = sf::Color(35, 35, 40);
    sf::Color highlightColor_ = sf::Color(70, 100, 170);
    sf::Color textColor_ = sf::Color::White;
    sf::Color borderColor_ = sf::Color(110, 110, 120);

    std::vector<Item> items_;
    int highlighted_ = -1;
    int scrollOffset_ = 0; // index of the first visible row
    std::string name_;

    bool disabled_ = false;
    bool open_ = false;
    bool hovering_ = false;
    int pressedItem_ = -1;

    int Count() const { return static_cast<int>(items_.size()); }
    int VisibleCount() const { return static_cast<int>(std::min(items_.size(), maxVisible_)); }

    sf::FloatRect ListRect() const
    {
        const float h = VisibleCount() * height_;
        float x = position_.x;
        float y = position_.y;
        if (bounds_.x > 0.f && x + width_ > bounds_.x)
        {
            x = std::max(0.f, x - width_);
        }
        if (bounds_.y > 0.f && y + h > bounds_.y)
        {
            y = std::max(0.f, y - h);
        }
        return sf::FloatRect({x, y}, {width_, h});
    }

    void ClampScroll()
    {
        const int maxScroll = std::max(0, Count() - VisibleCount());
        scrollOffset_ = std::clamp(scrollOffset_, 0, maxScroll);
    }

    void EnsureVisible(int index)
    {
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
            return;
        }
        // With nothing highlighted, "previous" starts from the bottom.
        const int from = (highlighted_ < 0 && dir < 0) ? Count() : highlighted_;
        const int next = NextEnabled(from, dir);
        if (next >= 0)
        {
            highlighted_ = next;
            EnsureVisible(highlighted_);
        }
    }

    // User-driven activation: closes the menu, then runs the row's action.
    void Choose(int index)
    {
        if (index < 0 || index >= Count() || items_[index].disabled)
        {
            return;
        }
        // Copied first: the action may Clear() or rebuild this menu.
        const std::function<void()> action = items_[index].onClick;
        Close();
        if (action)
        {
            action();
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