#pragma once

#include "Scene/Component.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/SceneObject.h"

#include <glm/glm.hpp>
#include <stdexcept>

struct AABB
{
    glm::vec3 min{ 0.0f };
    glm::vec3 max{ 0.0f };

    bool ContainsXZ(const glm::vec3& p, float radius = 0.0f) const
    {
        return p.x + radius > min.x && p.x - radius < max.x &&
               p.z + radius > min.z && p.z - radius < max.z;
    }

    bool IntersectsCircleXZ(const glm::vec3& p, float radius) const
    {
        float cx = glm::clamp(p.x, min.x, max.x);
        float cz = glm::clamp(p.z, min.z, max.z);
        float dx = p.x - cx;
        float dz = p.z - cz;
        return (dx * dx + dz * dz) < (radius * radius);
    }
};

class MineColliderComponent : public Component
{
public:
    AABB bounds;
    bool blocksPlayer = true;
    bool blocksLineOfSight = false;
    bool onlyWhenElevatorDoorClosed = false;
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
};

class MineLightComponent : public Component
{
public:
    glm::vec3 color{ 1.0f, 0.72f, 0.35f };
    float radius = 14.0f;
    float baseIntensity = 1.0f;
    bool flickers = false;
    float phase = 0.0f;
};

class MinePlayerComponent : public Component
{
public:
    float yaw = -90.0f;
    float pitch = 0.0f;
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
