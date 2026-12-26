#pragma once

#include "Scene/Component.h"
#include "Physics/ColliderComponent.h"
#include "Scene/SceneSerializer.h"
#include "Scene/Serialization/ComponentXml.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/SceneObject.h"

#include <glm/glm.hpp>
#include <memory>
#include <stdexcept>
#include <string>

class MineColliderComponent : public ColliderComponent
{
public:
    bool onlyWhenElevatorDoorClosed = false;

    const char* SerializationType() const override { return "MineCollider"; }

    bool Serialize(XmlNode& node) const override
    {
        ColliderComponent::Serialize(node);
        node.SetAttribute("onlyWhenElevatorDoorClosed", onlyWhenElevatorDoorClosed ? "true" : "false");
        return true;
    }

    void GetEditorProperties(std::vector<ComponentEditorProperty>& properties) override
    {
        properties.push_back({ "Only while elevator door is closed",
                               ComponentEditorPropertyType::Boolean,
                               &onlyWhenElevatorDoorClosed });
    }

    bool Deserialize(const XmlNode& node, std::string* outError) override
    {
        return ColliderComponent::Deserialize(node, outError) &&
               ComponentXml::ParseBool(node, "onlyWhenElevatorDoorClosed", onlyWhenElevatorDoorClosed, outError);
    }
};

class MineOreComponent : public Component
{
public:
    int id = 0;
    bool isCrystal = false;
    int hitsRemaining = 3;
    int maxHits = 3;
    int oreValue = 1;
    float noiseRadius = 24.0f;
    bool depleted = false;
    float hitFlash = 0.0f;
    float shakeTimer = 0.0f;
    AABB collider;

    const char* SerializationType() const override { return "MineOre"; }

    void GetEditorProperties(std::vector<ComponentEditorProperty>& properties) override
    {
        properties.push_back({ "ID", ComponentEditorPropertyType::Integer, &id });
        properties.push_back({ "Crystal", ComponentEditorPropertyType::Boolean, &isCrystal });
        properties.push_back({ "Hits remaining", ComponentEditorPropertyType::Integer,
                               &hitsRemaining });
        properties.push_back({ "Max hits", ComponentEditorPropertyType::Integer, &maxHits });
        properties.push_back({ "Ore value", ComponentEditorPropertyType::Integer, &oreValue });
        properties.push_back({ "Noise radius", ComponentEditorPropertyType::Float,
                               &noiseRadius, 0.1f, 0.0f, 1000.0f, true });
        properties.push_back({ "Collider min", ComponentEditorPropertyType::Vector3, &collider.min });
        properties.push_back({ "Collider max", ComponentEditorPropertyType::Vector3, &collider.max });
    }

    bool Serialize(XmlNode& node) const override
    {
        node.SetAttribute("id", std::to_string(id));
        node.SetAttribute("isCrystal", isCrystal ? "true" : "false");
        node.SetAttribute("hitsRemaining", std::to_string(hitsRemaining));
        node.SetAttribute("maxHits", std::to_string(maxHits));
        node.SetAttribute("oreValue", std::to_string(oreValue));
        node.SetAttribute("noiseRadius", ComponentXml::FormatFloat(noiseRadius));
        node.SetAttribute("depleted", depleted ? "true" : "false");
        node.SetAttribute("hitFlash", ComponentXml::FormatFloat(hitFlash));
        node.SetAttribute("shakeTimer", ComponentXml::FormatFloat(shakeTimer));
        node.SetAttribute("colliderMin", ComponentXml::FormatVec3(collider.min));
        node.SetAttribute("colliderMax", ComponentXml::FormatVec3(collider.max));
        return true;
    }

    bool Deserialize(const XmlNode& node, std::string* outError) override
    {
        return ComponentXml::ParseInt(node, "id", id, outError) &&
               ComponentXml::ParseBool(node, "isCrystal", isCrystal, outError) &&
               ComponentXml::ParseInt(node, "hitsRemaining", hitsRemaining, outError) &&
               ComponentXml::ParseInt(node, "maxHits", maxHits, outError) &&
               ComponentXml::ParseInt(node, "oreValue", oreValue, outError) &&
               ComponentXml::ParseFloat(node, "noiseRadius", noiseRadius, outError) &&
               ComponentXml::ParseBool(node, "depleted", depleted, outError) &&
               ComponentXml::ParseFloat(node, "hitFlash", hitFlash, outError) &&
               ComponentXml::ParseFloat(node, "shakeTimer", shakeTimer, outError) &&
               ComponentXml::ParseVec3(node, "colliderMin", collider.min, outError) &&
               ComponentXml::ParseVec3(node, "colliderMax", collider.max, outError);
    }
};

class MineLightComponent : public Component
{
public:
    glm::vec3 color{ 1.0f, 0.72f, 0.35f };
    float radius = 14.0f;
    float baseIntensity = 1.0f;
    bool flickers = false;
    float phase = 0.0f;

    const char* SerializationType() const override { return "MineLight"; }

    void GetEditorProperties(std::vector<ComponentEditorProperty>& properties) override
    {
        properties.push_back({ "Color", ComponentEditorPropertyType::Color3, &color });
        properties.push_back({ "Radius", ComponentEditorPropertyType::Float,
                               &radius, 0.1f, 0.0f, 1000.0f, true });
        properties.push_back({ "Intensity", ComponentEditorPropertyType::Float,
                               &baseIntensity, 0.01f, 0.0f, 100.0f, true });
        properties.push_back({ "Flickers", ComponentEditorPropertyType::Boolean, &flickers });
        properties.push_back({ "Phase", ComponentEditorPropertyType::Float, &phase, 0.01f });
    }

    bool Serialize(XmlNode& node) const override
    {
        node.SetAttribute("color", ComponentXml::FormatVec3(color));
        node.SetAttribute("radius", ComponentXml::FormatFloat(radius));
        node.SetAttribute("baseIntensity", ComponentXml::FormatFloat(baseIntensity));
        node.SetAttribute("flickers", flickers ? "true" : "false");
        node.SetAttribute("phase", ComponentXml::FormatFloat(phase));
        return true;
    }

    bool Deserialize(const XmlNode& node, std::string* outError) override
    {
        return ComponentXml::ParseVec3(node, "color", color, outError) &&
               ComponentXml::ParseFloat(node, "radius", radius, outError) &&
               ComponentXml::ParseFloat(node, "baseIntensity", baseIntensity, outError) &&
               ComponentXml::ParseBool(node, "flickers", flickers, outError) &&
               ComponentXml::ParseFloat(node, "phase", phase, outError);
    }
};

class MinePlayerComponent : public Component
{
public:
    float yaw = -90.0f;
    float pitch = 0.0f;
    float verticalVelocity = 0.0f;
    float eyeHeight = 1.68f;
    float currentEyeHeight = 1.68f;
    float headBobPhase = 0.0f;
    float footstepAccum = 0.0f;
    float stamina = 1.0f;
    float flashlightFlicker = 1.0f;
    float screenShake = 0.0f;
    bool isCrouching = false;
    bool isSprinting = false;
    bool flashlightOn = true;
    bool nearElevatorLever = false;
};

enum class ElevatorPhase
{
    LOCKED,
    READY,
    ARRIVING,
    OPEN,
    ASCENDING
};

class MineElevatorComponent : public Component
{
public:
    ElevatorPhase phase = ElevatorPhase::LOCKED;
    float timer = 0.0f;
    float height = 0.0f;
    float doorOpen = 0.0f;
};

class MinePickaxeComponent : public Component
{
public:
    int targetOreIndex = -1;
    float swingTimer = 0.0f;
    float swingDuration = 0.42f;
    bool swingHitDone = false;
};

class SparkParticleComponent : public Component
{
public:
    glm::vec3 velocity{ 0.0f };
    glm::vec3 color{ 1.0f, 0.8f, 0.25f };
    float life = 0.0f;
    float maxLife = 0.5f;

    void OnUpdate(float dt) override
    {
        SceneObject* owner = GetOwner();
        TransformComponent* transform = owner ? owner->GetComponent<TransformComponent>() : nullptr;
        if (!transform)
            throw std::logic_error("SparkParticleComponent requires a TransformComponent");

        life -= dt;
        velocity.y -= 9.8f * dt;
        transform->Position += velocity * dt;
        if (transform->Position.y < 0.03f)
        {
            transform->Position.y = 0.03f;
            velocity.y *= -0.35f;
            velocity.x *= 0.6f;
            velocity.z *= 0.6f;
        }
    }
};

inline void RegisterMineSceneComponents()
{
    SceneSerializer::RegisterComponentType("MineCollider", [] {
        return std::make_unique<MineColliderComponent>();
    });
    SceneSerializer::RegisterComponentType("MineOre", [] {
        return std::make_unique<MineOreComponent>();
    });
    SceneSerializer::RegisterComponentType("MineLight", [] {
        return std::make_unique<MineLightComponent>();
    });
}
