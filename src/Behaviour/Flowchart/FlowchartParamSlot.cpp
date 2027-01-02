#include "FlowchartEditorInternal.hpp"

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <string>
#include <utility>

namespace cc
{
    using namespace flowchart_editor_detail;

    namespace
    {
        Dropdown CreateDirectionDropdown()
        {
            Dropdown dropdown(defaultFont);
            ApplyDropdownStyle(dropdown);

            for (const DirectionOption &option : DIRECTION_OPTIONS)
                dropdown.AddItem(option.label, option.value);

            dropdown.SetSelectedIndex(0);
            return dropdown;
        }

        TextInput CreateIntegerInput()
        {
            TextInput input(&defaultFont, PARAM_FONT_SIZE);
            input.SetSize(SLOT_SIZE);
            input.SetFitContent(true);
            input.SetType(TextInput::Type::Integer);
            input.SetMaxLength(10);
            input.SetValue("0");
            return input;
        }
    }

    // -------------------------------------------------------------------------
    // ParamSlot: construction, binding & values
    // -------------------------------------------------------------------------

    FlowchartEditor::ParamSlot::ParamSlot(std::string label, ValueType type)
        : label(std::move(label)), valueType(type)
    {
        switch (valueType)
        {
        case ValueType::BOOL:
            widget_.emplace<Checkbox>();
            break;

        case ValueType::DIRECTION:
            widget_.emplace<Dropdown>(CreateDirectionDropdown());
            break;

        case ValueType::COORDINATE:
            subSlots.reserve(2);
            subSlots.emplace_back("x", ValueType::INT);
            subSlots.emplace_back("y", ValueType::INT);
            break;

        case ValueType::INT:
        default:
            widget_.emplace<TextInput>(CreateIntegerInput());
            break;
        }
    }

    FlowchartEditor::ParamSlot FlowchartEditor::ParamSlot::FromDescriptor(const ParamDescriptor &descriptor)
    {
        ParamSlot slot(descriptor.label, descriptor.type);
        slot.RebindTarget(descriptor.target);
        slot.SyncFromTarget();
        return slot;
    }

    FlowchartEditor::ParamSlot FlowchartEditor::ParamSlot::Coordinate(std::string label, sf::Vector2i initial)
    {
        ParamSlot slot(std::move(label), ValueType::COORDINATE);
        slot.SetCoordinate(initial);
        return slot;
    }

    void FlowchartEditor::ParamSlot::RebindTarget(const ParamDescriptor::Target &target)
    {
        target_ = target;

        if (valueType == ValueType::COORDINATE && subSlots.size() >= 2)
        {
            if (const auto *coord = std::get_if<ParamDescriptor::CoordinateTarget>(&target_); coord && coord->param)
            {
                Param<sf::Vector2i> *vecParam = coord->param;
                subSlots[0].RebindTarget(ParamDescriptor::IntTarget{
                    [vecParam]() -> int
                    { return vecParam->literal.x; },
                    [vecParam](int v)
                    { vecParam->literal.x = v; },
                    &vecParam->xVarName});
                subSlots[1].RebindTarget(ParamDescriptor::IntTarget{
                    [vecParam]() -> int
                    { return vecParam->literal.y; },
                    [vecParam](int v)
                    { vecParam->literal.y = v; },
                    &vecParam->yVarName});
            }
        }
    }

    std::string *FlowchartEditor::ParamSlot::GetBoundVarNamePtr() const
    {
        if (const auto *intTarget = std::get_if<ParamDescriptor::IntTarget>(&target_))
            return intTarget->varName;
        if (const auto *boolTarget = std::get_if<ParamDescriptor::BoolTarget>(&target_); boolTarget && boolTarget->param)
            return &boolTarget->param->varName;
        if (const auto *coordTarget = std::get_if<ParamDescriptor::CoordinateTarget>(&target_); coordTarget && coordTarget->param)
            return &coordTarget->param->varName;
        return nullptr;
    }

    void FlowchartEditor::ParamSlot::SyncFromTarget()
    {
        if (const auto *intTarget = std::get_if<ParamDescriptor::IntTarget>(&target_))
        {
            if (intTarget->getLiteral)
            {
                const int val = intTarget->getLiteral();
                if (valueType == ValueType::DIRECTION)
                {
                    if (auto *dropdown = std::get_if<Dropdown>(&widget_))
                        dropdown->SetSelectedIndex(val);
                }
                else if (auto *input = std::get_if<TextInput>(&widget_))
                {
                    input->SetValue(std::to_string(std::max(0, val)));
                }
            }
            if (intTarget->varName && !intTarget->varName->empty())
            {
                binding.kind = Binding::Kind::Variable;
                binding.sourceId = *intTarget->varName;
                binding.displayLabel = *intTarget->varName;
            }
            else
            {
                binding = Binding{};
            }
        }
        else if (const auto *boolTarget = std::get_if<ParamDescriptor::BoolTarget>(&target_); boolTarget && boolTarget->param)
        {
            if (auto *checkbox = std::get_if<Checkbox>(&widget_))
                checkbox->SetChecked(boolTarget->param->literal);

            if (!boolTarget->param->varName.empty())
            {
                binding.kind = Binding::Kind::Variable;
                binding.sourceId = boolTarget->param->varName;
                binding.displayLabel = boolTarget->param->varName;
            }
            else
            {
                binding = Binding{};
            }
        }
        else if (const auto *coordTarget = std::get_if<ParamDescriptor::CoordinateTarget>(&target_); coordTarget && coordTarget->param)
        {
            if (!coordTarget->param->varName.empty())
            {
                binding.kind = Binding::Kind::Variable;
                binding.sourceId = coordTarget->param->varName;
                binding.displayLabel = coordTarget->param->varName;
            }
            else
            {
                binding = Binding{};
            }

            for (ParamSlot &child : subSlots)
                child.SyncFromTarget();
        }
    }

    void FlowchartEditor::ParamSlot::WriteIntToTarget(int value)
    {
        if (const auto *intTarget = std::get_if<ParamDescriptor::IntTarget>(&target_); intTarget && intTarget->setLiteral)
            intTarget->setLiteral(value);
    }

    void FlowchartEditor::ParamSlot::WriteBoolToTarget(bool value)
    {
        if (const auto *boolTarget = std::get_if<ParamDescriptor::BoolTarget>(&target_); boolTarget && boolTarget->param)
            boolTarget->param->literal = value;
    }

    void FlowchartEditor::ParamSlot::BindVariable(const std::string &varName, std::string displayLabel)
    {
        if (std::string *targetVar = GetBoundVarNamePtr())
            *targetVar = varName;

        binding.kind = Binding::Kind::Variable;
        binding.sourceId = varName;
        binding.displayLabel = displayLabel.empty() ? varName : std::move(displayLabel);
        MarkDirty();
    }

    void FlowchartEditor::ParamSlot::ClearBinding()
    {
        if (std::string *targetVar = GetBoundVarNamePtr())
            targetVar->clear();

        binding = Binding{};
        SyncFromTarget();
        MarkDirty();
    }

    void FlowchartEditor::ParamSlot::ForEachSlot(const std::function<void(ParamSlot &)> &visit)
    {
        visit(*this);
        for (ParamSlot &child : VisibleChildren())
            child.ForEachSlot(visit);
    }

    void FlowchartEditor::ParamSlot::Blur()
    {
        ForEachSlot([](ParamSlot &slot)
                    {
                        if (auto *input = std::get_if<TextInput>(&slot.widget_))
                            input->Blur();
                        else if (auto *dropdown = std::get_if<Dropdown>(&slot.widget_))
                            dropdown->Blur(); });
    }

    bool FlowchartEditor::ParamSlot::ConsumeDirty()
    {
        bool wasDirty = std::exchange(dirty_, false);
        for (ParamSlot &child : subSlots)
        {
            if (child.ConsumeDirty())
                wasDirty = true;
        }
        for (ParamSlot &arg : binding.argumentSlots)
        {
            if (arg.ConsumeDirty())
                wasDirty = true;
        }
        return wasDirty;
    }

    void FlowchartEditor::ParamSlot::SetInt(int value)
    {
        const int clamped = std::max(0, value);
        if (auto *input = std::get_if<TextInput>(&widget_))
            input->SetValue(std::to_string(clamped));
        WriteIntToTarget(clamped);
    }

    int FlowchartEditor::ParamSlot::GetInt() const
    {
        const auto *input = std::get_if<TextInput>(&widget_);
        if (!input)
            return 0;

        const std::string &text = input->GetValue();
        if (text.empty())
            return 0;

        char *end = nullptr;
        const long long parsed = std::strtoll(text.c_str(), &end, 10);
        if (end == text.c_str() || *end != '\0')
            return 0;

        return static_cast<int>(std::clamp<long long>(
            parsed,
            std::numeric_limits<int>::min(),
            std::numeric_limits<int>::max()));
    }

    void FlowchartEditor::ParamSlot::SetBool(bool value)
    {
        if (auto *checkbox = std::get_if<Checkbox>(&widget_))
            checkbox->SetChecked(value);
        WriteBoolToTarget(value);
    }

    bool FlowchartEditor::ParamSlot::GetBool() const
    {
        const auto *checkbox = std::get_if<Checkbox>(&widget_);
        return checkbox ? checkbox->GetChecked() : false;
    }

    void FlowchartEditor::ParamSlot::SetDirection(int directionIndex)
    {
        if (auto *dropdown = std::get_if<Dropdown>(&widget_))
            dropdown->SetSelectedIndex(directionIndex);
        WriteIntToTarget(std::max(0, directionIndex));
    }

    int FlowchartEditor::ParamSlot::GetDirection() const
    {
        const auto *dropdown = std::get_if<Dropdown>(&widget_);
        return dropdown ? dropdown->GetSelectedIndex() : -1;
    }

    void FlowchartEditor::ParamSlot::SetCoordinate(sf::Vector2i value)
    {
        if (subSlots.size() >= 2)
        {
            subSlots[0].SetInt(value.x);
            subSlots[1].SetInt(value.y);
        }
    }

    sf::Vector2i FlowchartEditor::ParamSlot::GetCoordinate() const
    {
        if (subSlots.size() >= 2)
            return {subSlots[0].GetInt(), subSlots[1].GetInt()};
        return {0, 0};
    }
}