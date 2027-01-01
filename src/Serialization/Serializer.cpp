#include "Serializer.hpp"
#include "../Gameplay/Entities/Entity.hpp"
#include "../Gameplay/Actions/Action.hpp"
#include "../Behaviour/Flowchart/FlowchartNode.hpp"

namespace cc
{
    template <typename BaseT, typename EnumT, typename FactoryFn>
    void Serializer::serializePolymorphic(
        const std::string &name,
        std::unique_ptr<BaseT> &value,
        FactoryFn factory,
        const char *typeName)
    {
        using RawT = std::underlying_type_t<EnumT>;

        if (format == Format::JSON)
        {
            if (mode == Mode::WRITE)
            {
                if (!value)
                {
                    j_[name] = nullptr;
                }
                else
                {
                    Serializer sub(mode, format);
                    value->Serialize(sub);
                    j_[name] = sub.json();
                }
            }
            else // READ
            {
                if (!j_.contains(name) || j_.at(name).is_null())
                {
                    value.reset();
                    return;
                }
                const auto &obj = j_.at(name);
                auto type = static_cast<EnumT>(obj.value("type", RawT{0}));
                value.reset(factory(type));
                if (value)
                {
                    Serializer sub(mode, format, obj);
                    value->Serialize(sub);
                }
            }
        }
        else // BINARY
        {
            if (mode == Mode::WRITE)
            {
                bool hasValue = (value != nullptr);
                writeRaw(hasValue);
                if (hasValue)
                {
                    value->Serialize(*this);
                }
            }
            else // READ
            {
                bool hasValue = false;
                readRaw(hasValue);
                if (!hasValue)
                {
                    value.reset();
                    return;
                }

                RawT rawType = 0;
                readRaw(rawType);
                readPos_ -= sizeof(RawT);

                value.reset(factory(static_cast<EnumT>(rawType)));
                if (value)
                {
                    value->Serialize(*this);
                }
                else
                {
                    throw std::runtime_error(std::string("Serializer: unknown ") + typeName + " " + std::to_string(rawType));
                }
            }
        }
    }

    template <typename BaseT, typename EnumT, typename FactoryFn>
    void Serializer::serializePolymorphicVector(
        const std::string &name,
        std::vector<std::unique_ptr<BaseT>> &value,
        FactoryFn factory,
        const char *typeName)
    {
        using RawT = std::underlying_type_t<EnumT>;

        if (format == Format::JSON)
        {
            if (mode == Mode::WRITE)
            {
                nlohmann::json arr = nlohmann::json::array();
                for (auto &elem : value)
                {
                    if (!elem)
                    {
                        arr.push_back(nullptr);
                        continue;
                    }
                    Serializer sub(mode, format);
                    elem->Serialize(sub);
                    arr.push_back(sub.json());
                }
                j_[name] = arr;
            }
            else // READ
            {
                if (!j_.contains(name))
                    return;
                value.clear();
                for (auto &elem_json : j_.at(name))
                {
                    if (elem_json.is_null())
                    {
                        value.push_back(nullptr);
                        continue;
                    }
                    auto type = static_cast<EnumT>(elem_json.value("type", RawT{0}));
                    std::unique_ptr<BaseT> elem(factory(type));
                    if (elem)
                    {
                        Serializer sub(mode, format, elem_json);
                        elem->Serialize(sub);
                    }
                    value.push_back(std::move(elem));
                }
            }
        }
        else // BINARY
        {
            if (mode == Mode::WRITE)
            {
                uint32_t count = static_cast<uint32_t>(value.size());
                writeRaw(count);
                for (auto &elem : value)
                {
                    bool hasValue = (elem != nullptr);
                    writeRaw(hasValue);
                    if (hasValue)
                        elem->Serialize(*this);
                }
            }
            else // READ
            {
                uint32_t count = 0;
                readRaw(count);
                value.clear();
                value.reserve(count);
                for (uint32_t i = 0; i < count; i++)
                {
                    bool hasValue = false;
                    readRaw(hasValue);
                    if (!hasValue)
                    {
                        value.push_back(nullptr);
                        continue;
                    }

                    RawT rawType = 0;
                    readRaw(rawType);
                    readPos_ -= sizeof(RawT);

                    std::unique_ptr<BaseT> elem(factory(static_cast<EnumT>(rawType)));
                    if (!elem)
                        throw std::runtime_error(std::string("Serializer: unknown ") + typeName + " " + std::to_string(rawType));

                    elem->Serialize(*this);
                    value.push_back(std::move(elem));
                }
            }
        }
    }

    void Serializer::field(const std::string name, std::unique_ptr<Entity> &value)
    {
        serializePolymorphic<Entity, Entity::EntityType>(name, value, CreateEntityFromType, "EntityType");
    }

    void Serializer::field(const std::string name, std::vector<std::unique_ptr<Entity>> &value)
    {
        serializePolymorphicVector<Entity, Entity::EntityType>(name, value, CreateEntityFromType, "EntityType");
    }

    void Serializer::field(const std::string name, std::unique_ptr<Action> &value)
    {
        serializePolymorphic<Action, ActionType>(name, value, Action::CreateActionFromType, "ActionType");
    }

    void Serializer::field(const std::string name, std::vector<std::unique_ptr<Action>> &value)
    {
        serializePolymorphicVector<Action, ActionType>(name, value, Action::CreateActionFromType, "ActionType");
    }

    void Serializer::field(const std::string name, std::unique_ptr<FlowchartNode> &value)
    {
        serializePolymorphic<FlowchartNode, FlowchartNodeType>(name, value, FlowchartNode::CreateFlowchartNodeFromType, "FlowchartNodeType");
    }

    void Serializer::field(const std::string name, std::vector<std::unique_ptr<FlowchartNode>> &value)
    {
        serializePolymorphicVector<FlowchartNode, FlowchartNodeType>(name, value, FlowchartNode::CreateFlowchartNodeFromType, "FlowchartNodeType");
    }
}