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

        // Where an argument slot of a dragged-in source reads and writes.
        ParamDescriptor::Target ArgumentTarget(FlowchartValueSource &argument, FlowchartValueType type)
        {
            if (type == FlowchartValueType::COORDINATE)
                return ParamDescriptor::Target::Coordinate(argument.literal, &argument, nullptr, nullptr);
            return ParamDescriptor::Target::Integer(argument.literal.x, &argument);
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

    void FlowchartEditor::ParamSlot::RebindTarget(const ParamDescriptor::Target &target)
    {
        target_ = target;
        source_ = target.source;
        for (std::size_t i = 0; i < subSlots.size() && i < target.parts.size(); ++i)
            subSlots[i].RebindTarget(target.parts[i]);
    }

    void FlowchartEditor::ParamSlot::SyncFromTarget()
    {
        if (target_.getLiteral)
        {
            const int value = target_.getLiteral();
            if (auto *checkbox = std::get_if<Checkbox>(&widget_))
                checkbox->SetChecked(value != 0);
            else if (auto *dropdown = std::get_if<Dropdown>(&widget_))
                dropdown->SetSelectedIndex(value);
            else if (auto *input = std::get_if<TextInput>(&widget_))
                input->SetValue(std::to_string(std::max(0, value)));
        }

        for (ParamSlot &child : subSlots)
            child.SyncFromTarget();
        RebuildArgumentSlots();
    }

    void FlowchartEditor::ParamSlot::RebuildArgumentSlots()
    {
        argumentSlots_.clear();
        if (!HasBoundValue())
            return;

        displayLabel_ = source_->name.empty() ? source_->kind : source_->name;

        const FlowchartValueSourceKind *kind = FlowchartValueSourceKind::Find(source_->kind);
        if (!kind)
            return;

        source_->arguments.resize(kind->arguments.size()); // the slots point into this
        for (std::size_t i = 0; i < kind->arguments.size(); ++i)
        {
            ParamSlot slot(kind->arguments[i].label, kind->arguments[i].type);
            slot.RebindTarget(ArgumentTarget(source_->arguments[i], kind->arguments[i].type));
            slot.SyncFromTarget();
            argumentSlots_.push_back(std::move(slot));
        }
    }

    void FlowchartEditor::ParamSlot::WriteToTarget(int value)
    {
        if (target_.setLiteral)
            target_.setLiteral(value);
    }

    void FlowchartEditor::ParamSlot::SetSource(FlowchartValueSource source)
    {
        if (!source_)
            return;

        argumentSlots_.clear(); // these point into the source being replaced
        *source_ = std::move(source);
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
        for (ParamSlot &argument : argumentSlots_)
        {
            if (argument.ConsumeDirty())
                wasDirty = true;
        }
        return wasDirty;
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
}