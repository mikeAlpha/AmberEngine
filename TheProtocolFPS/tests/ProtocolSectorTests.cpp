#include "../src/ProtocolSectors.h"
#include "Scene/Scene.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <map>
#include <stdexcept>

static void Require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

int main()
{
    try
    {
        Protocol::SectorPopulation plans(42, 200, 20, {-2000, -2000});
        int types[4] = {};
        for (int z = 0; z < 20; ++z)
            for (int x = 0; x < 20; ++x)
            {
                const auto plan = plans.Plan({x, z});
                const auto repeat = plans.Plan({x, z});
                Require(plan.density == repeat.density && plan.count == repeat.count &&
                        plan.center == repeat.center && plan.randomSeed == repeat.randomSeed,
                        "Sector plan is not deterministic");
                ++types[static_cast<int>(plan.density)];
                const bool valid =
                    (plan.density == Protocol::SectorDensity::Empty && plan.count == 0) ||
                    (plan.density == Protocol::SectorDensity::Low && plan.count >= 1 && plan.count <= 2) ||
                    (plan.density == Protocol::SectorDensity::Medium && plan.count >= 3 && plan.count <= 5) ||
                    (plan.density == Protocol::SectorDensity::High && plan.count >= 6 && plan.count <= 8);
                Require(valid, "Sector density count is incorrect");
                Require(plan.center.x >= -2000 + x * 200 && plan.center.x < -1800 + x * 200 &&
                        plan.center.y >= -2000 + z * 200 && plan.center.y < -1800 + z * 200,
                        "Sector center is outside its grid cell");
            }
        for (int count : types) Require(count > 0, "Seeded world is missing a density");

        int seed = 0;
        for (;; ++seed)
        {
            Protocol::SectorPopulation candidate(seed, 200, 2, {-200, -200});
            if (candidate.Plan({0, 0}).density == Protocol::SectorDensity::High &&
                candidate.Plan({1, 0}).density == Protocol::SectorDensity::Empty)
                break;
            Require(seed < 1000, "Could not select test sector plans");
        }
        Scene scene;
        auto& object = scene.CreateObject("terrain");
        auto& terrain = object.AddComponent<TerrainComponent>();
        terrain.size = 400;
        terrain.chunks = 2;
        terrain.subdivisions = 20;
        terrain.height = terrain.climb = 0;
        terrain.trees = terrain.vegetation = 0;
        Protocol::TerrainSurface surface{&terrain, object.GetComponent<TransformComponent>(), nullptr};
        Protocol::SectorPopulation population(seed, 200, 2, {-200, -200});
        const auto center = population.Plan({0, 0}).center;
        const AABB blocker{{center.x - 6, 0, center.y - 6},
                           {center.x + 6, 3, center.y + 6}};
        const std::vector<Protocol::Obstacle> obstacles{{blocker, true, true}};
        NavigationMesh first, second;
        std::string error;
        Require(first.BuildTerrainChunk(terrain, glm::mat4(1), 0, 0, &error) &&
                second.BuildTerrainChunk(terrain, glm::mat4(1), 1, 0, &error) &&
                first.CarveObstacles({blocker}, 0.35f, 1.7f, 2, &error, true) &&
                second.CarveObstacles({}, 0.35f, 1.7f, 2, &error, true),
                "Could not create test navigation");
        const int expected = population.Plan({0, 0}).count;
        const std::map<Protocol::SectorCoordinate, const NavigationMesh*> west{{{0, 0}, &first}};
        const std::map<Protocol::SectorCoordinate, const NavigationMesh*> east{{{1, 0}, &second}};
        const glm::vec3 playerSpawn(5000, 0, 5000);
        std::vector<Protocol::Soldier> active;
        population.Update(west, active, surface, obstacles, playerSpawn);
        Require(active.size() == static_cast<size_t>(expected), "Wrong generated enemy count");
        for (size_t i = 0; i < active.size(); ++i)
        {
            const auto& soldier = active[i];
            float navHeight;
            Require(soldier.position.x >= -200 && soldier.position.x < 0 &&
                    soldier.position.z >= -200 && soldier.position.z < 0 &&
                    std::abs(soldier.position.x - center.x) <= 20 &&
                    std::abs(soldier.position.z - center.y) <= 20 &&
                    first.GetHeightAt(soldier.position.x, soldier.position.z, 10, navHeight) &&
                    std::abs(soldier.position.y - navHeight) < 0.01f &&
                    Protocol::CanOccupy(soldier.position, 0.35f, obstacles) &&
                    !first.FindPath(soldier.position, soldier.patrol[1]).empty(),
                    "Enemy or patrol is not on reachable terrain");
            for (size_t j = 0; j < i; ++j)
                Require(glm::length(active[j].position - soldier.position) >= 2.0f,
                        "Enemies were placed on top of each other");
        }
        std::vector<Protocol::Soldier> moving{active.front()};
        const glm::vec3 start = moving.front().position;
        float furthest = 0;
        for (int step = 0; step < 100; ++step)
        {
            Protocol::UpdateSoldiers(moving, playerSpawn, false, 0.1f, {}, obstacles, first, &surface);
            furthest = std::max(furthest, glm::length(moving.front().position - start));
        }
        Require(furthest > 1.0f, "Generated soldier did not follow its patrol");
        const glm::vec3 firstPosition = active.front().position;
        active.front().health = 37;
        active.back().health = 0;
        population.Update({}, active, surface, obstacles, playerSpawn);
        Require(active.empty(), "Unloaded sector still has active enemies");
        population.Update(west, active, surface, obstacles, playerSpawn);
        Require(active.size() == static_cast<size_t>(expected - 1) &&
                active.front().health == 37 && active.front().position == firstPosition,
                "Sector unload did not preserve damage and deaths");
        active.front().position.x = 10;
        population.Update(west, active, surface, obstacles, playerSpawn);
        Require(active.size() == static_cast<size_t>(expected - 2),
                "Enemy outside loaded terrain remained active");
        population.Update(east, active, surface, obstacles, playerSpawn);
        Require(active.size() == 1 && active.front().health == 37 && active.front().position.x == 10,
                "Enemy did not follow its current sector when streaming");
        population.Reset();
        active.clear();
        population.Update(west, active, surface, obstacles, playerSpawn);
        Require(active.size() == static_cast<size_t>(expected) && active.front().health == 100 &&
                active.front().position == firstPosition,
                "Restart did not restore the deterministic population");
        Protocol::SectorPopulation protectedSpawn(seed, 200, 2, {-200, -200});
        std::vector<Protocol::Soldier> protectedEnemies;
        const glm::vec3 nearbySpawn(center.x + 20, 0, center.y);
        protectedSpawn.Update(west, protectedEnemies, surface, obstacles, nearbySpawn);
        Require(!protectedEnemies.empty(), "Safe placement produced no enemies");
        for (const auto& soldier : protectedEnemies)
            Require(glm::length(glm::vec2(soldier.position.x - nearbySpawn.x,
                                          soldier.position.z - nearbySpawn.z)) >= 25,
                    "Enemy was placed too close to the player spawn");
        std::cout << "Protocol sector tests passed.\n";
        return 0;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "Protocol sector tests failed: " << exception.what() << '\n';
        return 1;
    }
}
