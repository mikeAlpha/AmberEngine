#include "SceneSerializer.h"

#include "Assets/XmlParser.h"
#include "Physics/ColliderComponent.h"
#include "Physics/TerrainColliderComponent.h"
#include "Scene/Components/GridGroundComponent.h"
#include "Scene/Components/TerrainComponent.h"
#include "Scene/Components/NavigationComponent.h"
#include "Scene/Components/RenderComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/Scene.h"

#include <algorithm>
#include <unordered_map>

namespace
{
    using FactoryMap = std::unordered_map<std::string, SceneSerializer::ComponentFactory>;

    FactoryMap& Factories()
    {
        static FactoryMap factories;
        return factories;
    }

    void RegisterBuiltins()
    {
        static const bool registered = [] {
            SceneSerializer::RegisterComponentType("Transform", [] {
                return std::make_unique<TransformComponent>();
            });
            SceneSerializer::RegisterComponentType("Render", [] {
                return std::make_unique<RenderComponent>();
            });
            SceneSerializer::RegisterComponentType("Collider", [] {
                return std::make_unique<ColliderComponent>();
            });
            SceneSerializer::RegisterComponentType("TerrainCollider", [] {
                return std::make_unique<TerrainColliderComponent>();
            });
            SceneSerializer::RegisterComponentType("GridGround", [] {
                return std::make_unique<GridGroundComponent>();
            });
            SceneSerializer::RegisterComponentType("Terrain", [] {
                return std::make_unique<TerrainComponent>();
            });
            SceneSerializer::RegisterComponentType("Navigation", [] {
                return std::make_unique<NavigationComponent>();
            });
            return true;
        }();
        (void)registered;
    }

    bool ParseBoolAttribute(const XmlNode& node, const std::string& name, bool& value,
                            std::string* outError)
    {
        return ComponentXml::ParseBool(node, name, value, outError);
    }
}

void SceneSerializer::RegisterComponentType(const std::string& type, ComponentFactory factory)
{
    if (type.empty() || !factory)
        return;
    Factories()[type] = std::move(factory);
}

std::vector<std::string> SceneSerializer::GetRegisteredComponentTypes()
{
    RegisterBuiltins();
    std::vector<std::string> types;
    types.reserve(Factories().size());
    for (const auto& entry : Factories())
        types.push_back(entry.first);
    std::sort(types.begin(), types.end());
    return types;
}

std::unique_ptr<Component> SceneSerializer::CreateComponent(const std::string& type,
                                                            std::string* outError)
{
    RegisterBuiltins();
    const auto factory = Factories().find(type);
    if (factory == Factories().end())
    {
        if (outError) *outError = "Unknown component type '" + type + "'.";
        return nullptr;
    }

    std::unique_ptr<Component> component = factory->second();
    if (!component && outError)
        *outError = "Could not create component type '" + type + "'.";
    return component;
}

bool SceneSerializer::Save(const Scene& scene, const std::string& path, std::string* outError)
{
    RegisterBuiltins();

    XmlDocument document;
    document.root.tag = "Scene";
    document.root.SetAttribute("version", "1");
    document.root.SetAttribute("name", scene.Name);
    XmlNode& objects = document.root.AddChild("Objects");

    for (const auto& object : scene.GetObjects())
    {
        XmlNode& objectNode = objects.AddChild("Object");
        objectNode.SetAttribute("name", object->Name);
        objectNode.SetAttribute("visible", object->Visible ? "true" : "false");

        for (const auto& component : object->GetComponents())
        {
            const char* type = component->SerializationType();
            if (!type)
                continue;

            XmlNode& componentNode = objectNode.AddChild("Component");
            componentNode.SetAttribute("type", type);
            if (!component->Serialize(componentNode))
            {
                if (outError) *outError = "Failed to serialize component type '" + std::string(type) + "'.";
                return false;
            }
        }
    }

    return document.SaveToFile(path, outError);
}

bool SceneSerializer::Load(Scene& scene, const std::string& path, std::string* outError)
{
    RegisterBuiltins();

    XmlDocument document;
    if (!document.LoadFromFile(path, outError))
        return false;
    if (document.root.tag != "Scene" || document.root.GetAttribute("version") != "1")
    {
        if (outError) *outError = "Unsupported or invalid .dscene document: " + path;
        return false;
    }

    const XmlNode* objects = document.root.FindChild("Objects");
    if (!objects)
    {
        if (outError) *outError = "The .dscene document is missing its <Objects> element.";
        return false;
    }

    Scene loaded;
    loaded.SetName(document.root.GetAttribute("name", "Untitled"));
    for (const XmlNode* objectNode : objects->FindChildren("Object"))
    {
        SceneObject& object = loaded.CreateObject(objectNode->GetAttribute("name"));
        if (!ParseBoolAttribute(*objectNode, "visible", object.Visible, outError))
            return false;

        bool hasTransform = false;
        for (const XmlNode* componentNode : objectNode->FindChildren("Component"))
        {
            const std::string type = componentNode->GetAttribute("type");
            auto factory = Factories().find(type);
            if (factory == Factories().end())
            {
                if (outError) *outError = "Unknown component type '" + type + "' in .dscene.";
                return false;
            }

            std::unique_ptr<Component> instance;
            if (type != "Transform")
            {
                instance = factory->second();
                if (!instance)
                {
                    if (outError) *outError = "Could not create component type '" + type + "'.";
                    return false;
                }
            }

            if (type != "Transform")
            {
                for (const auto& existing : object.GetComponents())
                {
                    const char* existingType = existing->SerializationType();
                    if (existingType && type == existingType)
                    {
                        if (outError) *outError = "An object cannot contain multiple '" + type + "' components.";
                        return false;
                    }
                }
                if (dynamic_cast<ColliderComponent*>(instance.get()) &&
                    object.GetComponent<ColliderComponent>())
                {
                    if (outError) *outError = "An object cannot contain multiple Collider components.";
                    return false;
                }
            }

            Component* component = nullptr;
            if (type == "Transform")
            {
                if (hasTransform)
                {
                    if (outError) *outError = "An object cannot contain multiple Transform components.";
                    return false;
                }
                hasTransform = true;
                component = object.GetComponent<TransformComponent>();
            }
            else
            {
                component = &object.AddComponentInstance(std::move(instance));
            }

            if (!component->Deserialize(*componentNode, outError))
                return false;
        }
    }

    scene = std::move(loaded);
    return true;
}

bool Scene::SaveToFile(const std::string& path, std::string* outError) const
{
    return SceneSerializer::Save(*this, path, outError);
}

bool Scene::LoadFromFile(const std::string& path, std::string* outError)
{
    return SceneSerializer::Load(*this, path, outError);
}
