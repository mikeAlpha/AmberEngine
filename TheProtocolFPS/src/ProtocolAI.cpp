#include "ProtocolAI.h"

#include <algorithm>
#include <cmath>

namespace Protocol
{
    namespace
    {
        constexpr float kRadius = 0.35f;

        glm::vec3 Flat(glm::vec3 p) { p.y = 0; return p; }
        float Distance(const glm::vec3& a, const glm::vec3& b)
        {
            return glm::length(Flat(a - b));
        }

        bool ClearMovement(const glm::vec3& from, const glm::vec3& to,
                           const std::vector<Obstacle>& obstacles)
        {
            const int steps = std::max(1, static_cast<int>(std::ceil(Distance(from, to) / 0.25f)));
            for (int step = 1; step <= steps; ++step)
                if (!CanOccupy(glm::mix(from, to, static_cast<float>(step) / steps),
                               kRadius, obstacles))
                    return false;
            return true;
        }

        void SetState(Soldier& soldier, State state)
        {
            if (soldier.state == state)
                return;
            soldier.state = state;
            soldier.stateTime = 0;
            soldier.repath = 0;
            soldier.path.clear();
            soldier.pathIndex = 0;
            if (state == State::Search)
                soldier.searchStep = 0;
        }

        void Move(Soldier& soldier, const glm::vec3& goal, float dt,
                  const std::vector<Obstacle>& obstacles, const NavigationMesh& navigation,
                  const TerrainSurface* terrain)
        {
            soldier.repath -= dt;
            if (soldier.repath <= 0 || Distance(soldier.destination, goal) > 1.5f)
            {
                soldier.destination = goal;
                soldier.path = navigation.FindPath(soldier.position, goal);
                soldier.pathIndex = 0;
                soldier.repath = 1.5f;
            }
            const float speed = soldier.state == State::Combat ? 3.2f : 2.0f;
            float remaining = std::max(0.0f, speed * dt);
            while (remaining > 0 && soldier.pathIndex < soldier.path.size())
            {
                const glm::vec3 delta = Flat(soldier.path[soldier.pathIndex] - soldier.position);
                const float length = glm::length(delta);
                if (length < 0.001f)
                {
                    ++soldier.pathIndex;
                    continue;
                }
                soldier.facing = delta / length;
                const float distance = std::min(length, remaining);
                glm::vec3 next = soldier.position + soldier.facing * distance;
                if (!terrain)
                    next.y = glm::mix(soldier.position.y, soldier.path[soldier.pathIndex].y, distance / length);
                if (terrain ? !MoveOnTerrain(soldier.position, next, obstacles, *terrain)
                            : !ClearMovement(soldier.position, next, obstacles))
                {
                    soldier.repath = 0;
                    break;
                }
                if (!terrain)
                    soldier.position = next;
                remaining -= distance;
                if (distance >= length)
                    ++soldier.pathIndex;
            }
        }
    }

    bool CanOccupy(const glm::vec3& position, float radius,
                   const std::vector<Obstacle>& obstacles)
    {
        for (const auto& obstacle : obstacles)
            if (obstacle.movement && obstacle.bounds.max.y > position.y + 0.15f &&
                obstacle.bounds.min.y < position.y + 1.7f &&
                obstacle.bounds.IntersectsCircleXZ(position, radius))
                return false;
        return true;
    }

    bool MoveOnTerrain(glm::vec3& position, const glm::vec3& target,
                       const std::vector<Obstacle>& obstacles, const TerrainSurface& terrain)
    {
        const glm::vec3 start = position;
        const int steps = std::max(1, static_cast<int>(std::ceil(Distance(start, target) / 0.2f)));
        for (int step = 1; step <= steps; ++step)
        {
            glm::vec3 next = glm::mix(start, target, static_cast<float>(step) / steps);
            next.y = position.y;
            float ground;
            glm::vec3 normal;
            if (terrain.Sample(next.x, next.z, ground, normal))
            {
                if (normal.y + 1e-6f < 0.5f && ground >= position.y - 0.25f)
                    return false;
                if (ground > position.y)
                {
                    if (ground - position.y > Distance(position, next) * 1.7321f + 0.02f)
                        return false;
                    next.y = ground;
                }
            }
            if (!CanOccupy(next, kRadius, obstacles))
                return false;
            position = next;
        }
        return true;
    }

    bool RaycastSight(const glm::vec3& origin, const glm::vec3& direction, float maxDistance,
                      const std::vector<Obstacle>& obstacles,
                      const ColliderComponent* terrain, float& outDistance)
    {
        float nearest = maxDistance;
        bool blocked = false;
        for (const auto& obstacle : obstacles)
        {
            float hit;
            if (obstacle.sight && obstacle.bounds.IntersectsRay(origin, direction, nearest, hit))
            {
                nearest = hit;
                blocked = true;
            }
        }
        float hit;
        if (terrain && terrain->blocksLineOfSight &&
            terrain->IntersectsRay(origin, direction, nearest, hit))
        {
            nearest = hit;
            blocked = true;
        }
        if (blocked)
            outDistance = nearest;
        return blocked;
    }

    bool HasLineOfSight(const glm::vec3& from, const glm::vec3& to,
                        const std::vector<Obstacle>& obstacles,
                        const ColliderComponent* terrain)
    {
        const glm::vec3 difference = to - from;
        const float distance = glm::length(difference);
        if (distance < 0.0001f)
            return true;
        const glm::vec3 direction = difference / distance;
        float hit;
        return !RaycastSight(from, direction, distance, obstacles, terrain, hit);
    }

    bool BuildNavigation(const Scene& scene, const std::vector<Obstacle>& obstacles,
                         NavigationMesh& navigation, std::string* error)
    {
        if (!navigation.Build(scene, error))
            return false;
        std::vector<AABB> blockers;
        for (const auto& obstacle : obstacles)
            if (obstacle.movement)
                blockers.push_back(obstacle.bounds);
        return navigation.CarveObstacles(blockers, kRadius, 1.7f, 0.5f, error);
    }

    int UpdateSoldiers(std::vector<Soldier>& soldiers, const glm::vec3& player,
                       bool crouched, float dt, const Noise& noise,
                       const std::vector<Obstacle>& obstacles, const NavigationMesh& navigation,
                       const TerrainSurface* terrain)
    {
        int damage = 0;
        struct Alert { size_t sender; glm::vec3 position; std::string source; };
        std::vector<Alert> alerts;
        for (size_t i = 0; i < soldiers.size(); ++i)
        {
            Soldier& soldier = soldiers[i];
            soldier.muzzleFlash = std::max(0.0f, soldier.muzzleFlash - dt);
            soldier.hitFlash = std::max(0.0f, soldier.hitFlash - dt);
            if (soldier.health <= 0)
            {
                SetState(soldier, State::Dead);
                continue;
            }
            soldier.stateTime += dt;
            soldier.shotCooldown -= dt;
            const glm::vec3 toPlayer = Flat(player - soldier.position);
            const float distance = glm::length(toPlayer);
            const bool inCone = distance < 0.01f ||
                glm::dot(soldier.facing, toPlayer / distance) > 0.5f;
            const bool visible = distance < (crouched ? 11.0f : 18.0f) && inCone &&
                HasLineOfSight(soldier.position + glm::vec3(0, 1.5f, 0),
                               player + glm::vec3(0, crouched ? 0.9f : 1.5f, 0), obstacles,
                               terrain ? terrain->collider : nullptr);
            if (visible)
            {
                soldier.clue = player;
                soldier.source = "sight";
                soldier.lostSight = 0;
                soldier.suspicion += dt * (crouched ? 0.65f : 1.25f);
                if (soldier.suspicion >= 1.0f)
                {
                    if (distance > 0.01f)
                        soldier.facing = toPlayer / distance;
                    const bool newlySpotted = soldier.state != State::Combat;
                    SetState(soldier, State::Combat);
                    if (newlySpotted)
                        alerts.push_back({i, soldier.clue, "squad sighting"});
                }
                else if (soldier.state == State::Patrol)
                    SetState(soldier, State::Suspicious);
            }
            else
            {
                soldier.suspicion = std::max(0.0f, soldier.suspicion - dt * 0.3f);
                if (soldier.state == State::Combat)
                {
                    soldier.lostSight += dt;
                    if (soldier.lostSight >= 1.0f)
                        SetState(soldier, State::Search);
                }
            }

            if (noise.active && soldier.state != State::Combat &&
                Distance(noise.position, soldier.position) <= noise.radius)
            {
                const float offset = 1.5f + static_cast<float>(i) * 0.4f;
                soldier.clue = noise.position + glm::vec3(offset, 0, -offset);
                soldier.source = noise.source;
                SetState(soldier, State::Investigate);
                soldier.stateTime = 0;
                soldier.repath = 0;
                alerts.push_back({i, soldier.clue, "squad sound report"});
            }

            switch (soldier.state)
            {
            case State::Patrol:
                Move(soldier, soldier.patrol[soldier.patrolIndex], dt, obstacles, navigation, terrain);
                if (Distance(soldier.position, soldier.patrol[soldier.patrolIndex]) < 0.8f)
                    soldier.patrolIndex = 1 - soldier.patrolIndex;
                break;
            case State::Suspicious:
                if (!visible && soldier.suspicion <= 0)
                    SetState(soldier, State::Patrol);
                break;
            case State::Investigate:
                Move(soldier, soldier.clue, dt, obstacles, navigation, terrain);
                if (Distance(soldier.position, soldier.clue) < 1.5f || soldier.stateTime > 12)
                    SetState(soldier, State::Search);
                break;
            case State::Search:
            {
                const glm::vec3 offsets[] = {{0,0,0},{3,0,0},{0,0,3},{-3,0,0},{0,0,-3}};
                const glm::vec3 target = soldier.clue + offsets[(soldier.searchStep + i) % 5];
                Move(soldier, target, dt, obstacles, navigation, terrain);
                if (Distance(soldier.position, target) < 1.0f)
                    ++soldier.searchStep;
                if (soldier.stateTime > 15.0f)
                {
                    soldier.source = "none";
                    SetState(soldier, State::Patrol);
                }
                break;
            }
            case State::Combat:
                if (visible && soldier.shotCooldown <= 0)
                {
                    damage += 10;
                    soldier.shotCooldown = 2.0f;
                    soldier.muzzleFlash = 0.12f;
                }
                break;
            case State::Dead:
                break;
            }
            if (terrain)
                ApplyGravity(soldier.position, soldier.verticalVelocity, dt, *terrain);
        }
        for (const auto& alert : alerts)
        {
            for (size_t i = 0; i < soldiers.size(); ++i)
            {
                Soldier& receiver = soldiers[i];
                if (i == alert.sender || receiver.health <= 0 || receiver.state == State::Combat ||
                    Distance(receiver.position, soldiers[alert.sender].position) > 14.0f)
                    continue;
                receiver.clue = alert.position;
                receiver.source = alert.source;
                SetState(receiver, State::Investigate);
                receiver.stateTime = 0;
                receiver.repath = 0;
            }
        }
        return damage;
    }

    const char* StateName(State state)
    {
        switch (state)
        {
        case State::Patrol: return "Patrol";
        case State::Suspicious: return "Suspicious";
        case State::Investigate: return "Investigate";
        case State::Search: return "Search";
        case State::Combat: return "Combat";
        case State::Dead: return "Dead";
        }
        return "Unknown";
    }
}
