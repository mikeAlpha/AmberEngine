#include "AbstractScene.h"

#include <unordered_map>
#include <utility>

namespace
{
    using SceneFactoryMap = std::unordered_map<std::string, AbstractScene::Factory>;

    SceneFactoryMap& SceneFactories()
    {
        static SceneFactoryMap factories;
        return factories;
    }
}

bool AbstractScene::RegisterType(const std::string& type, Factory factory,
                                 std::string* outError)
{
    if (type.empty() || !factory)
    {
        if (outError) *outError = "Scene type registration requires a name and factory.";
        return false;
    }

    auto& factories = SceneFactories();
    if (factories.find(type) != factories.end())
    {
        if (outError) *outError = "Scene type is already registered: " + type;
        return false;
    }

    factories.emplace(type, std::move(factory));
    return true;
}

std::unique_ptr<AbstractScene> AbstractScene::Create(const std::string& type,
                                                     std::string* outError)
{
    const auto factory = SceneFactories().find(type);
    if (factory == SceneFactories().end())
    {
        if (outError) *outError = "Unknown scene type '" + type + "'.";
        return nullptr;
    }

    std::unique_ptr<AbstractScene> scene = factory->second();
    if (!scene && outError)
        *outError = "Scene factory returned null for type '" + type + "'.";
    return scene;
}
