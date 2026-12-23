#pragma once

#include <memory>
#include <string>
#include <vector>
#include <type_traits>
#include <utility>
#include <stdexcept>

#include "Component.h"

class SceneObject
{
public:
    explicit SceneObject(std::string name = {}) : Name(std::move(name)) {}

    template<typename T, typename... Args>
    T& AddComponent(Args&&... args)
    {
        static_assert(std::is_base_of<Component, T>::value,
                      "T must derive from Component");

        auto comp = std::make_unique<T>(std::forward<Args>(args)...);
        T& ref = *comp;
        AddComponentInstance(std::move(comp));
        return ref;
    }

    Component& AddComponentInstance(std::unique_ptr<Component> component)
    {
        if (!component)
            throw std::invalid_argument("Cannot add a null component to a SceneObject.");
        component->m_Owner = this;
        Component& ref = *component;
        m_Components.push_back(std::move(component));
        return ref;
    }

    template<typename T>
    T* GetComponent()
    {
        for (auto& c : m_Components)
            if (auto casted = dynamic_cast<T*>(c.get()))
                return casted;

        return nullptr;
    }

    template<typename T>
    const T* GetComponent() const
    {
        for (const auto& c : m_Components)
            if (auto casted = dynamic_cast<const T*>(c.get()))
                return casted;

        return nullptr;
    }

    template<typename T>
    bool HasComponent() const { return GetComponent<T>() != nullptr; }

    std::vector<std::unique_ptr<Component>>& GetComponents() { return m_Components; }
    const std::vector<std::unique_ptr<Component>>& GetComponents() const { return m_Components; }

    std::string Name;
    bool Visible = true;

private:
    std::vector<std::unique_ptr<Component>> m_Components;
};
