#pragma once

#include "Scene/Component.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

class Scene;

class SceneSerializer
{
public:
    using ComponentFactory = std::function<std::unique_ptr<Component>()>;

    static void RegisterComponentType(const std::string& type, ComponentFactory factory);
    static std::vector<std::string> GetRegisteredComponentTypes();
    static std::unique_ptr<Component> CreateComponent(const std::string& type,
                                                      std::string* outError = nullptr);
    static bool Save(const Scene& scene, const std::string& path, std::string* outError = nullptr);
    static bool Load(Scene& scene, const std::string& path, std::string* outError = nullptr);
};
