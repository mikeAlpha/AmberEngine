#pragma once

#include <string>

class SceneObject;
class Scene;
struct XmlNode;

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

    SceneObject* GetOwner() const { return m_Owner; }

protected:
    SceneObject* m_Owner = nullptr;

    friend class SceneObject;
};
