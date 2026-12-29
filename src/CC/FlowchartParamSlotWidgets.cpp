#include "FlowchartEditorInternal.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace cc
{
    using namespace flowchart_editor_detail;

    // -------------------------------------------------------------------------
    // ParamSlot: layout, hit-testing, input & rendering
    // -------------------------------------------------------------------------

    float FlowchartEditor::ParamSlot::GetLabelWorldWidth() const
    {
        return label.empty() ? 0.f : MeasureTextWidth(label + ":", PARAM_FONT_SIZE);
    }

    sf::Vector2f FlowchartEditor::ParamSlot::MeasureWorldSize(const ScreenTransform &transform)
    {
        const unsigned int scaledCharSize = ComputeScaledCharSize(PARAM_FONT_SIZE, transform.zoom);

        if (HasBoundValue())
        {
            const std::string &pillLabel = binding.displayLabel.empty() ? std::string("var") : binding.displayLabel;
            const float textW = MeasureTextWidth(pillLabel, PARAM_FONT_SIZE);
            float contentW = std::max(SLOT_SIZE.x, textW + PILL_PADDING * 2.f);
            float contentH = SLOT_SIZE.y;

            for (std::size_t i = 0; i < binding.argumentSlots.size(); ++i)
            {
                const float argLabelW = binding.argumentSlots[i].GetLabelWorldWidth();
                const sf::Vector2f argSize = binding.argumentSlots[i].MeasureWorldSize(transform);
                contentW += SUB_SLOT_GAP + (argLabelW > 0.f ? argLabelW + LABEL_GAP : 0.f) + argSize.x;
                contentH = std::max(contentH, argSize.y);
            }

            bounds.size = {contentW, contentH};
            return bounds.size;
        }

        if (IsComposite())
        {
            float totalWidth = 0.f;
            float maxHeight = SLOT_SIZE.y;

            for (std::size_t i = 0; i < subSlots.size(); ++i)
            {
                const float childLabelW = subSlots[i].GetLabelWorldWidth();
                const sf::Vector2f childSize = subSlots[i].MeasureWorldSize(transform);
                const float itemWidth = (childLabelW > 0.f ? childLabelW + LABEL_GAP : 0.f) + childSize.x;

                totalWidth += itemWidth + (i > 0 ? SUB_SLOT_GAP : 0.f);
                maxHeight = std::max(maxHeight, childSize.y);
            }

            bounds.size = {std::max(SLOT_SIZE.x, totalWidth), maxHeight};
            return bounds.size;
        }

        if (auto *checkbox = std::get_if<Checkbox>(&widget_))
        {
            checkbox->SetSize(SLOT_SIZE.y * transform.zoom);
            bounds.size = {SLOT_SIZE.y, SLOT_SIZE.y};
            return bounds.size;
        }

        if (auto *dropdown = std::get_if<Dropdown>(&widget_))
        {
            const float scaledHeight = std::max(1.f, SLOT_SIZE.y * transform.zoom);
            float maxOptionPixelWidth = 0.f;
            for (const DirectionOption &option : DIRECTION_OPTIONS)
                maxOptionPixelWidth = std::max(maxOptionPixelWidth, MeasureTextWidth(option.label, scaledCharSize));

            // Account for Dropdown's left padding (0.3h), right arrow zone (1.0h), and breathing room.
            const float minPixelWidth = SLOT_SIZE.x * transform.zoom;
            const float fittedPixelWidth = maxOptionPixelWidth + scaledHeight * 1.7f + 8.f;
            const float scaledWidth = std::max(minPixelWidth, fittedPixelWidth);

            dropdown->SetCharacterSize(scaledCharSize);
            dropdown->SetWidth(scaledWidth);
            dropdown->SetHeight(scaledHeight);
            bounds.size = {scaledWidth / transform.zoom, SLOT_SIZE.y};
            return bounds.size;
        }

        if (auto *input = std::get_if<TextInput>(&widget_))
        {
            input->SetCharacterSize(scaledCharSize);
            input->SetSize(SLOT_SIZE * transform.zoom);
            bounds.size = input->GetSize() / transform.zoom;
            return bounds.size;
        }

        bounds.size = SLOT_SIZE;
        return bounds.size;
    }

    void FlowchartEditor::ParamSlot::ArrangeLayout(sf::Vector2f topLeft, const sf::RenderTarget &target,
                                                   const ScreenTransform &transform)
    {
        bounds.position = topLeft;
        screenPos_ = sf::Vector2f(target.mapCoordsToPixel(bounds.position));
        screenSize_ = sf::Vector2f(target.mapCoordsToPixel(bounds.position + bounds.size)) - screenPos_;
        if (HasBoundValue())
        {
            const std::string &pillLabel = binding.displayLabel.empty() ? std::string("var") : binding.displayLabel;
            float cursorX = topLeft.x + MeasureTextWidth(pillLabel, PARAM_FONT_SIZE) + PILL_PADDING * 2.f;

            for (ParamSlot &arg : binding.argumentSlots)
            {
                cursorX += SUB_SLOT_GAP;
                const float argLabelW = arg.GetLabelWorldWidth();
                if (argLabelW > 0.f)
                {
                    const sf::Vector2f argLabelWorld{cursorX, topLeft.y + bounds.size.y * 0.5f};
                    arg.SetLabelScreenPosition(sf::Vector2f(target.mapCoordsToPixel(argLabelWorld)));
                    cursorX += argLabelW + LABEL_GAP;
                }
                const float argY = topLeft.y + (bounds.size.y - arg.bounds.size.y) * 0.5f;
                arg.ArrangeLayout({cursorX, argY}, target, transform);
                cursorX += arg.bounds.size.x;
            }
            return;
        }

        if (IsComposite())
        {
            float cursorX = topLeft.x;
            for (std::size_t i = 0; i < subSlots.size(); ++i)
            {
                ParamSlot &child = subSlots[i];
                const float childLabelW = child.GetLabelWorldWidth();
                if (childLabelW > 0.f)
                {
                    const sf::Vector2f childLabelWorld{cursorX, topLeft.y + bounds.size.y * 0.5f};
                    child.SetLabelScreenPosition(sf::Vector2f(target.mapCoordsToPixel(childLabelWorld)));
                    cursorX += childLabelW + LABEL_GAP;
                }

                const float childY = topLeft.y + (bounds.size.y - child.bounds.size.y) * 0.5f;
                child.ArrangeLayout({cursorX, childY}, target, transform);
                cursorX += child.bounds.size.x + SUB_SLOT_GAP;
            }
            return;
        }

        if (auto *checkbox = std::get_if<Checkbox>(&widget_))
            checkbox->SetPosition(screenPos_);
        else if (auto *dropdown = std::get_if<Dropdown>(&widget_))
            dropdown->SetPosition(screenPos_);
        else if (auto *input = std::get_if<TextInput>(&widget_))
            input->SetPosition(screenPos_);
    }

    FlowchartEditor::ParamSlot *FlowchartEditor::ParamSlot::FindSlotAt(sf::Vector2f worldPos,
                                                                       std::optional<ValueType> requiredType)
    {
        return const_cast<ParamSlot *>(
            static_cast<const ParamSlot *>(this)->FindSlotAt(worldPos, requiredType));
    }

    const FlowchartEditor::ParamSlot *FlowchartEditor::ParamSlot::FindSlotAt(sf::Vector2f worldPos,
                                                                             std::optional<ValueType> requiredType) const
    {
        // Check innermost slots first so individual coordinate components (x / y) take priority over their container.
        if (HasBoundValue())
        {
            for (const ParamSlot &arg : binding.argumentSlots)
            {
                if (const ParamSlot *hit = arg.FindSlotAt(worldPos, requiredType))
                    return hit;
            }
        }
        else if (IsComposite())
        {
            for (const ParamSlot &child : subSlots)
            {
                if (const ParamSlot *hit = child.FindSlotAt(worldPos, requiredType))
                    return hit;
            }
        }

        if (bounds.contains(worldPos) && (!requiredType || valueType == *requiredType))
            return this;

        return nullptr;
    }

    FlowchartEditor::WidgetCapture FlowchartEditor::ParamSlot::UpdatePriorityOverlays(
        InputState &inputState, std::vector<const ParamSlot *> &handled)
    {
        WidgetCapture total;

        if (HasBoundValue())
        {
            for (ParamSlot &arg : binding.argumentSlots)
            {
                const WidgetCapture cap = arg.UpdatePriorityOverlays(inputState, handled);
                total.keyboard = total.keyboard || cap.keyboard;
                total.mouse = total.mouse || cap.mouse;
            }
            return total;
        }

        if (IsComposite())
        {
            for (ParamSlot &child : subSlots)
            {
                const WidgetCapture cap = child.UpdatePriorityOverlays(inputState, handled);
                total.keyboard = total.keyboard || cap.keyboard;
                total.mouse = total.mouse || cap.mouse;
            }
            return total;
        }

        if (auto *dropdown = std::get_if<Dropdown>(&widget_); dropdown && dropdown->IsOpen())
        {
            const int prevIndex = dropdown->GetSelectedIndex();
            const Dropdown::Capture cap = dropdown->Update(inputState);
            if (dropdown->GetSelectedIndex() != prevIndex)
            {
                WriteIntToTarget(std::max(0, dropdown->GetSelectedIndex()));
                MarkDirty();
            }
            if (cap.mouse)
                inputState.mouseIsBlocked = true;
            handled.push_back(this);
            return {cap.keyboard, cap.mouse};
        }

        return total;
    }

    FlowchartEditor::WidgetCapture FlowchartEditor::ParamSlot::UpdateRemainingWidgets(
        InputState &inputState, const std::vector<const ParamSlot *> &handled)
    {
        WidgetCapture total;

        if (HasBoundValue())
        {
            for (ParamSlot &arg : binding.argumentSlots)
            {
                const WidgetCapture cap = arg.UpdateRemainingWidgets(inputState, handled);
                total.keyboard = total.keyboard || cap.keyboard;
                total.mouse = total.mouse || cap.mouse;
            }
            return total;
        }

        if (IsComposite())
        {
            for (ParamSlot &child : subSlots)
            {
                const WidgetCapture cap = child.UpdateRemainingWidgets(inputState, handled);
                total.keyboard = total.keyboard || cap.keyboard;
                total.mouse = total.mouse || cap.mouse;
            }
            return total;
        }

        if (std::find(handled.begin(), handled.end(), this) != handled.end())
            return total;

        if (auto *checkbox = std::get_if<Checkbox>(&widget_))
        {
            const bool prevChecked = checkbox->GetChecked();
            const Checkbox::Capture cap = checkbox->Update(inputState);
            if (checkbox->GetChecked() != prevChecked)
            {
                WriteBoolToTarget(checkbox->GetChecked());
                MarkDirty();
            }
            if (cap.mouse)
                inputState.mouseIsBlocked = true;
            return {cap.keyboard, cap.mouse};
        }

        if (auto *dropdown = std::get_if<Dropdown>(&widget_))
        {
            const int prevIndex = dropdown->GetSelectedIndex();
            const Dropdown::Capture cap = dropdown->Update(inputState);
            if (dropdown->GetSelectedIndex() != prevIndex)
            {
                WriteIntToTarget(std::max(0, dropdown->GetSelectedIndex()));
                MarkDirty();
            }
            if (cap.mouse)
                inputState.mouseIsBlocked = true;
            return {cap.keyboard, cap.mouse};
        }

        if (auto *input = std::get_if<TextInput>(&widget_))
        {
            const bool wasFocused = input->IsFocused();
            const std::string prevValue = input->GetValue();
            const TextInput::Capture cap = input->Update(inputState);
            if (valueType == ValueType::INT)
            {
                const bool committed = (wasFocused && !input->IsFocused()) ||
                                       (input->IsFocused() && inputState.Pressed(sf::Keyboard::Key::Enter));
                if (committed && input->GetValue().empty())
                    input->SetValue("0");
            }
            if (input->GetValue() != prevValue)
            {
                if (valueType == ValueType::INT)
                    WriteIntToTarget(GetInt());
                MarkDirty();
            }
            if (cap.mouse)
                inputState.mouseIsBlocked = true;
            return {cap.keyboard, cap.mouse};
        }

        return total;
    }

    void FlowchartEditor::ParamSlot::DrawBase(sf::RenderTarget &target, unsigned int scaledCharSize) const
    {
        if (!label.empty())
        {
            sf::Text labelText(defaultFont, label + ":", scaledCharSize);
            labelText.setFillColor(NODE_TEXT_COLOR);
            const sf::FloatRect lb = labelText.getLocalBounds();
            labelText.setPosition({labelScreenPos_.x - lb.position.x,
                                   labelScreenPos_.y - (lb.position.y + lb.size.y * 0.5f)});
            target.draw(labelText);
        }

        if (HasBoundValue())
        {
            const sf::Vector2f pixelSize = screenSize_;
            // const sf::Vector2f brScreen(target.mapCoordsToPixel(bounds.position + bounds.size));
            // const sf::Vector2f pixelSize = brScreen - screenPos_;

            sf::RectangleShape pill(pixelSize);
            pill.setPosition(screenPos_);
            pill.setFillColor(PILL_FILL_COLOR);
            pill.setOutlineThickness(-PILL_OUTLINE_THICKNESS);
            pill.setOutlineColor(PILL_OUTLINE_COLOR);
            target.draw(pill);

            const std::string &pillLabel = binding.displayLabel.empty() ? std::string("var") : binding.displayLabel;
            sf::Text text(defaultFont, pillLabel, scaledCharSize);
            text.setFillColor(PILL_TEXT_COLOR);
            const sf::FloatRect tb = text.getLocalBounds();
            text.setPosition({screenPos_.x + PILL_PADDING - tb.position.x,
                              screenPos_.y + (pixelSize.y - (tb.position.y + tb.size.y)) * 0.5f});
            target.draw(text);

            for (const ParamSlot &arg : binding.argumentSlots)
                arg.DrawBase(target, scaledCharSize);
        }
        else if (IsComposite())
        {
            for (const ParamSlot &child : subSlots)
                child.DrawBase(target, scaledCharSize);
        }
        else if (const auto *checkbox = std::get_if<Checkbox>(&widget_))
        {
            checkbox->Draw(target);
        }
        else if (const auto *dropdown = std::get_if<Dropdown>(&widget_))
        {
            if (!dropdown->IsOpen())
                dropdown->Draw(target);
        }
        else if (const auto *input = std::get_if<TextInput>(&widget_))
        {
            input->Draw(target);
        }

        if (dropHighlighted_)
        {
            // const sf::Vector2f brScreen(target.mapCoordsToPixel(bounds.position + bounds.size));
            // sf::RectangleShape ring(brScreen - screenPos_);
            sf::RectangleShape ring(screenSize_);
            ring.setPosition(screenPos_);
            ring.setFillColor(sf::Color::Transparent);
            ring.setOutlineThickness(DROP_RING_THICKNESS);
            ring.setOutlineColor(DROP_RING_COLOR);
            target.draw(ring);
        }
    }

    void FlowchartEditor::ParamSlot::DrawOverlay(sf::RenderTarget &target) const
    {
        if (HasBoundValue())
        {
            for (const ParamSlot &arg : binding.argumentSlots)
                arg.DrawOverlay(target);
            return;
        }

        if (IsComposite())
        {
            for (const ParamSlot &child : subSlots)
                child.DrawOverlay(target);
            return;
        }

        if (const auto *dropdown = std::get_if<Dropdown>(&widget_); dropdown && dropdown->IsOpen())
            dropdown->Draw(target);
    }
}