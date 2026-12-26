#pragma once

#include <glm/glm.hpp>

#include <string>
#include <vector>

class SceneObject;
class Scene;
struct XmlNode;

enum class ComponentEditorPropertyType
{
    Boolean,
    Integer,
    UnsignedInteger,
    Float,
    Vector3,
    Color3
};

struct ComponentEditorProperty
{
    std::string name;
    ComponentEditorPropertyType type;
    void* value = nullptr;
    float speed = 0.1f;
    float minimum = 0.0f;
    float maximum = 0.0f;
    bool hasLimits = false;
};

class Component
{
public:
    virtual ~Component() = default;

    virtual void OnStart() {}
    virtual void OnUpdate(float dt) {}
    virtual void OnUpdate(Scene& scene, float dt) {}
    virtual const char* SerializationType() const { return nullptr; }
    virtual bool Serialize(XmlNode&) const { return false; }
    virtual bool Deserialize(const XmlNode&, std::string*) { return false; }
    virtual void GetEditorProperties(std::vector<ComponentEditorProperty>&) {}

    SceneObject* GetOwner() const { return m_Owner; }

protected:
    SceneObject* m_Owner = nullptr;

    friend class SceneObject;
};
