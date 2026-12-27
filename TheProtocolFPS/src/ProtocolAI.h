#pragma once

#include "Physics/ColliderComponent.h"
#include "Scene/NavigationMesh.h"
#include "ProtocolTerrain.h"

#include <glm/glm.hpp>
#include <string>
#include <vector>

namespace Protocol
{
    struct Obstacle
    {
        AABB bounds;
        bool movement = true;
        bool sight = true;
    };

    enum class State { Patrol, Suspicious, Investigate, Search, Combat, Dead };

    struct Soldier
    {
        glm::vec3 position{0};
        glm::vec3 facing{0, 0, 1};
        glm::vec3 patrol[2]{};
        glm::vec3 clue{0};
        glm::vec3 destination{0};
        std::vector<glm::vec3> path;
        size_t pathIndex = 0;
        int patrolIndex = 1;
        float suspicion = 0;
        float stateTime = 0;
        float lostSight = 0;
        float shotCooldown = 1;
        float muzzleFlash = 0;
        float hitFlash = 0;
        float repath = 0;
        float verticalVelocity = 0;
        int searchStep = 0;
        int health = 100;
        State state = State::Patrol;
        std::string source = "none";
    };

    struct Noise
    {
        bool active = false;
        glm::vec3 position{0};
        float radius = 0;
        std::string source;
    };

    bool CanOccupy(const glm::vec3& position, float radius,
                   const std::vector<Obstacle>& obstacles);
    bool HasLineOfSight(const glm::vec3& from, const glm::vec3& to,
                        const std::vector<Obstacle>& obstacles,
                        const ColliderComponent* terrain = nullptr);
    bool RaycastSight(const glm::vec3& origin, const glm::vec3& direction, float maxDistance,
                      const std::vector<Obstacle>& obstacles,
                      const ColliderComponent* terrain, float& outDistance);
    bool MoveOnTerrain(glm::vec3& position, const glm::vec3& target,
                       const std::vector<Obstacle>& obstacles, const TerrainSurface& terrain);
    bool BuildNavigation(const Scene& scene, const std::vector<Obstacle>& obstacles,
                         NavigationMesh& navigation, std::string* error);
    int UpdateSoldiers(std::vector<Soldier>& soldiers, const glm::vec3& player,
                       bool crouched, float dt, const Noise& noise,
                       const std::vector<Obstacle>& obstacles, const NavigationMesh& navigation,
                       const TerrainSurface* terrain = nullptr);
    const char* StateName(State state);
}
