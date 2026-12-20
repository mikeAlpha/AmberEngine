#pragma once

#include <memory>
#include <string>
#include <vector>
#include <type_traits>
#include <utility>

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
        comp->m_Owner = this;

        T& ref = *comp;
        m_Components.push_back(std::move(comp));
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
