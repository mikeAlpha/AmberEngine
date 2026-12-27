#include "../src/ProtocolAI.h"
#include "Scene/Components/NavigationComponent.h"
#include "Scene/Scene.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

static void Require(bool condition, const std::string& message)
{
    if (!condition) throw std::runtime_error(message);
}

static bool ReferenceTerrainRay(const DMesh::CPUAsset& mesh, const glm::mat4& transform,
                                const glm::vec3& origin, const glm::vec3& direction,
                                float maxDistance, float& distance)
{
    bool found = false;
    distance = maxDistance;
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
    {
        glm::vec3 points[3];
        for (int j = 0; j < 3; ++j)
        {
            const auto& vertex = mesh.vertices[mesh.indices[i + j]];
            points[j] = glm::vec3(transform * glm::vec4(vertex.px, vertex.py, vertex.pz, 1));
        }
        const glm::vec3 e1 = points[1] - points[0], e2 = points[2] - points[0];
        const glm::vec3 p = glm::cross(direction, e2);
        const float determinant = glm::dot(e1, p);
        if (std::abs(determinant) < 1e-7f)
            continue;
        const float inverse = 1.0f / determinant;
        const glm::vec3 offset = origin - points[0];
        const float u = glm::dot(offset, p) * inverse;
        const glm::vec3 q = glm::cross(offset, e1);
        const float v = glm::dot(direction, q) * inverse;
        const float hit = glm::dot(e2, q) * inverse;
        if (u >= -1e-6f && v >= -1e-6f && u + v <= 1.0f + 1e-6f &&
            hit >= 0 && hit <= distance)
        {
            distance = hit;
            found = true;
        }
    }
    return found;
}

int main(int argc, char** argv)
{
    try
    {
        Require(argc == 2, "Usage: ProtocolTerrainTests <terrain scene>");
        Scene scene;
        std::string error;
        Require(scene.LoadFromFile(argv[1], &error), "Scene load failed: " + error);
        auto* object = scene.FindObject("terrain");
        Require(object != nullptr, "Terrain object missing");
        auto* component = object->GetComponent<TerrainComponent>();
        auto* transform = object->GetComponent<TransformComponent>();
        auto* collider = object->GetComponent<TerrainColliderComponent>();
        Require(component && object->GetComponent<NavigationComponent>() && collider &&
                object->GetComponent<ColliderComponent>() == collider && collider->Validate(&error),
                "Terrain collider or components missing: " + error);
        Protocol::TerrainSurface terrain{component, transform, collider};
        DMesh::CPUAsset ground, decorated, repeat;
        Require(component->GenerateMesh(ground, false, &error) &&
                component->GenerateMesh(decorated, true, &error) &&
                component->GenerateMesh(repeat, true, &error), "Terrain generation failed: " + error);
        Require(decorated.vertices.size() > ground.vertices.size() &&
                component->TreeBounds().size() == static_cast<size_t>(component->trees),
                "Procedural vegetation or tree colliders missing");
        Require(decorated.vertices[ground.vertices.size()].nz < -0.9f,
                "Tree faces are not outward-facing");
        for (const auto& vertex : ground.vertices)
            Require(vertex.ny >= std::cos(glm::radians(20.0f)),
                    "Test terrain contains a slope steeper than 20 degrees");
        for (const float x : {-20.0f, 0.0f, 20.0f})
        {
            float previous, current;
            glm::vec3 normal;
            Require(terrain.Sample(x, 24, previous, normal), "Climb start is outside terrain");
            const float start = previous;
            for (int z = 22; z >= -24; z -= 2)
            {
                Require(terrain.Sample(x, static_cast<float>(z), current, normal),
                        "Climb sample is outside terrain");
                Require(current > previous + 0.1f, "Test terrain does not climb gradually");
                previous = current;
            }
            Require(previous - start > 8 && previous - start < 11,
                    "Test terrain climb has an unexpected elevation gain");
        }
        Require(decorated.vertices.size() == repeat.vertices.size() &&
                decorated.vertices.front().py == repeat.vertices.front().py,
                "Terrain generation is not deterministic");
        Require(!component->GenerateMesh(repeat, true, &error, [] { return true; }),
                "Terrain generation did not cancel");

        XmlNode terrainXml;
        TerrainComponent restored;
        Require(component->Serialize(terrainXml) && restored.Deserialize(terrainXml, &error) &&
                std::abs(restored.climb - component->climb) < 0.001f,
                "Terrain climb did not round-trip");
        terrainXml.attributes.erase(
            std::remove_if(terrainXml.attributes.begin(), terrainXml.attributes.end(),
                           [](const auto& attribute) { return attribute.first == "climb"; }),
            terrainXml.attributes.end());
        Require(restored.Deserialize(terrainXml, &error) && restored.climb == 0,
                "Legacy terrain acquired a climb");
        restored.height = 0;
        restored.climb = 12;
        float north, south;
        glm::vec3 rampNormal;
        Require(restored.Sample(0, -30, north, rampNormal) &&
                restored.Sample(0, 30, south, rampNormal) &&
                std::abs(north - south - 12) < 0.001f, "Climb height is incorrect");
        restored.climb = -12;
        Require(restored.Sample(0, -30, north, rampNormal) &&
                restored.Sample(0, 30, south, rampNormal) &&
                std::abs(north - south + 12) < 0.001f, "Negative climb did not reverse the slope");
        terrainXml.SetAttribute("climb", "101");
        Require(!restored.Deserialize(terrainXml, &error), "Out-of-range climb was accepted");

        float sampleHeight;
        glm::vec3 sampleNormal;
        for (const auto& marker : {std::pair<const char*, float>{"player", 0}, {"exit", 1.5f},
                                   {"soldier-0", 0}, {"soldier-1", 0}, {"soldier-2", 0},
                                   {"patrol-0", 0}, {"patrol-1", 0}, {"patrol-2", 0}})
        {
            const auto* markerObject = scene.FindObject(marker.first);
            Require(markerObject != nullptr, "Terrain marker missing");
            const auto position = markerObject->GetComponent<TransformComponent>()->Position;
            Require(terrain.Sample(position.x, position.z, sampleHeight, sampleNormal) &&
                    std::abs(position.y - sampleHeight - marker.second) < 0.003f,
                    std::string(marker.first) + " is not aligned with the terrain");
        }
        Require(terrain.Sample(0.25f, 0.75f, sampleHeight, sampleNormal), "Terrain sample missing");
        const glm::vec3 above(0.25f, sampleHeight + 10, 0.75f);
        float hit = -1;
        const ColliderComponent* baseCollider = collider;
        Require(baseCollider->IntersectsRay(above, {0,-1,0}, 20, hit) && std::abs(hit - 10) < 0.001f,
                "Vertical ray missed the terrain surface");
        Require(!collider->IntersectsRay(above, {0,-1,0}, 5, hit) &&
                !collider->IntersectsRay(above, {0,1,0}, 20, hit),
                "Terrain ray hit outside its range or in the wrong direction");
        Require(collider->IntersectsRay({0.25f, sampleHeight - 1, 0.75f}, {1,0,0}, 2, hit) && hit == 0,
                "Ray starting inside terrain was not blocked");
        Require(collider->IntersectsRay({-35,-100,0}, {1,0,0}, 20, hit) &&
                std::abs(hit - 5) < 0.001f, "Ray entering terrain from outside missed the side");

        uint32_t randomState = 1234567;
        auto random = [&randomState]() {
            randomState = randomState * 1664525u + 1013904223u;
            return static_cast<float>(randomState >> 8) / 16777216.0f;
        };
        for (int i = 0; i < 500; ++i)
        {
            const float x1 = random() * 58 - 29, z1 = random() * 58 - 29;
            const float x2 = random() * 58 - 29, z2 = random() * 58 - 29;
            float y1, y2;
            Require(terrain.Sample(x1, z1, y1, sampleNormal) &&
                    terrain.Sample(x2, z2, y2, sampleNormal), "Random terrain sample missing");
            const glm::vec3 from(x1, y1 + 0.2f + random() * 4, z1);
            const glm::vec3 to(x2, y2 + 0.2f + random() * 4, z2);
            const float length = glm::length(to - from);
            const glm::vec3 direction = (to - from) / length;
            float expected, actual;
            const bool expectedHit = ReferenceTerrainRay(ground, transform->GetTransform(),
                                                          from, direction, length, expected);
            const bool actualHit = collider->IntersectsRay(from, direction, length, actual);
            Require(expectedHit == actualHit &&
                    (!actualHit || std::abs(expected - actual) < 0.002f),
                    "Terrain raycast disagrees with the generated mesh");
        }
        for (int x = -28; x <= 28; x += 2)
        {
            float firstHeight, lastHeight;
            Require(terrain.Sample(static_cast<float>(x), -27.25f, firstHeight, sampleNormal) &&
                    terrain.Sample(static_cast<float>(x), 27.25f, lastHeight, sampleNormal),
                    "Grid-edge sample missing");
            const glm::vec3 endpoints[] = {{x, firstHeight + 1.5f, -27.25f},
                                           {x, lastHeight + 1.5f, 27.25f}};
            for (int side = 0; side < 2; ++side)
            {
                const glm::vec3 delta = endpoints[1 - side] - endpoints[side];
                const float length = glm::length(delta);
                const glm::vec3 direction = delta / length;
                float expected, actual;
                const bool expectedHit = ReferenceTerrainRay(ground, transform->GetTransform(),
                                                              endpoints[side], direction, length, expected);
                const bool actualHit = collider->IntersectsRay(endpoints[side], direction, length, actual);
                Require(expectedHit == actualHit &&
                        (!actualHit || std::abs(expected - actual) < 0.002f),
                        "Grid-edge terrain ray disagrees with the mesh");
            }
        }
        for (const float sign : {-1.0f, 1.0f})
        {
            float firstHeight, lastHeight;
            Require(terrain.Sample(-26.0f, -26.0f * sign, firstHeight, sampleNormal) &&
                    terrain.Sample(26.0f, 26.0f * sign, lastHeight, sampleNormal),
                    "Grid-corner sample missing");
            const glm::vec3 endpoints[] = {{-26, firstHeight + 1.5f, -26 * sign},
                                           {26, lastHeight + 1.5f, 26 * sign}};
            for (int side = 0; side < 2; ++side)
            {
                const glm::vec3 delta = endpoints[1 - side] - endpoints[side];
                const float length = glm::length(delta);
                const glm::vec3 direction = delta / length;
                float expected, actual;
                const bool expectedHit = ReferenceTerrainRay(ground, transform->GetTransform(),
                                                              endpoints[side], direction, length, expected);
                const bool actualHit = collider->IntersectsRay(endpoints[side], direction, length, actual);
                Require(expectedHit == actualHit &&
                        (!actualHit || std::abs(expected - actual) < 0.002f),
                        "Grid-corner terrain ray disagrees with the mesh");
            }
        }

        const glm::vec3 originalPosition = transform->Position;
        const glm::vec3 originalRotation = transform->Rotation;
        const glm::vec3 originalScale = transform->Scale;
        transform->Position = {3, 5, -4};
        transform->Rotation = {0.2f, 0.4f, -0.1f};
        transform->Scale = {1.5f, 2.0f, 0.75f};
        const glm::mat4 matrix = transform->GetTransform();
        const glm::vec3 transformedOrigin(matrix * glm::vec4(0.25f, sampleHeight + 10, 0.75f, 1));
        const glm::vec3 transformedDirection = glm::normalize(glm::vec3(matrix * glm::vec4(0,-1,0,0)));
        Require(collider->IntersectsRay(transformedOrigin, transformedDirection, 25, hit) &&
                std::abs(hit - 20) < 0.002f, "Terrain collider ignored its transform");
        for (int i = 0; i < 150; ++i)
        {
            const float x1 = random() * 58 - 29, z1 = random() * 58 - 29;
            const float x2 = random() * 58 - 29, z2 = random() * 58 - 29;
            float y1, y2;
            Require(component->Sample(x1, z1, y1, sampleNormal) &&
                    component->Sample(x2, z2, y2, sampleNormal), "Transformed sample missing");
            const glm::vec3 from(matrix * glm::vec4(x1, y1 + 1.0f, z1, 1));
            const glm::vec3 to(matrix * glm::vec4(x2, y2 + 1.0f, z2, 1));
            const float length = glm::length(to - from);
            const glm::vec3 direction = (to - from) / length;
            float expected, actual;
            const bool expectedHit = ReferenceTerrainRay(ground, matrix, from, direction, length, expected);
            const bool actualHit = collider->IntersectsRay(from, direction, length, actual);
            Require(expectedHit == actualHit && (!actualHit || std::abs(expected - actual) < 0.003f),
                    "Transformed terrain raycast disagrees with the mesh");
        }
        transform->Position = originalPosition;
        transform->Rotation = originalRotation;
        transform->Scale = originalScale;

        TerrainColliderComponent invalidCollider;
        Require(!invalidCollider.Validate(&error), "Unattached terrain collider was accepted");
        XmlNode serialized;
        Require(collider->Serialize(serialized) && invalidCollider.Deserialize(serialized, &error) &&
                invalidCollider.blocksPlayer && invalidCollider.blocksLineOfSight,
                "Terrain collider flags did not round-trip");

        Scene ridgeScene;
        auto& ridgeObject = ridgeScene.CreateObject("ridge");
        auto& ridgeComponent = ridgeObject.AddComponent<TerrainComponent>();
        ridgeComponent.height = 7;
        ridgeComponent.frequency = 0.3f;
        ridgeComponent.climb = 0;
        ridgeComponent.seed = 42;
        auto& ridgeCollider = ridgeObject.AddComponent<TerrainColliderComponent>();
        Protocol::TerrainSurface ridgeTerrain{&ridgeComponent,
            ridgeObject.GetComponent<TransformComponent>(), &ridgeCollider};
        glm::vec3 blockedFrom, blockedTo;
        bool foundRidge = false;
        for (int z = -28; z <= 28 && !foundRidge; z += 2)
            for (int x = -28; x <= 12 && !foundRidge; x += 2)
                for (int length = 6; length <= 16 && !foundRidge; length += 2)
                {
                    float firstHeight, lastHeight;
                    glm::vec3 firstNormal, lastNormal;
                    if (!ridgeTerrain.Sample(static_cast<float>(x), static_cast<float>(z), firstHeight, firstNormal) ||
                        !ridgeTerrain.Sample(static_cast<float>(x + length), static_cast<float>(z), lastHeight, lastNormal) ||
                        firstNormal.y < 0.5f || lastNormal.y < 0.5f)
                        continue;
                    const glm::vec3 from(x, firstHeight + 1.5f, z), to(x + length, lastHeight + 1.5f, z);
                    if (!Protocol::HasLineOfSight(from, to, {}, &ridgeCollider))
                    {
                        blockedFrom = from;
                        blockedTo = to;
                        foundRidge = true;
                    }
                }
        Require(foundRidge, "No terrain ridge was found for combat tests");
        const glm::vec3 shotDirection = glm::normalize(blockedTo - blockedFrom);
        const float shotDistance = glm::length(blockedTo - blockedFrom);
        Require(Protocol::RaycastSight(blockedFrom, shotDirection, shotDistance, {}, &ridgeCollider, hit) &&
                hit < shotDistance, "Player shot did not hit the ridge");
        const float terrainHit = hit;
        const glm::vec3 obstacleCenter = blockedFrom + shotDirection * (terrainHit * 0.5f);
        const Protocol::Obstacle nearerObstacle{{obstacleCenter - glm::vec3(0.05f),
                                                  obstacleCenter + glm::vec3(0.05f)}, true, true};
        Require(Protocol::RaycastSight(blockedFrom, shotDirection, shotDistance,
                                       {nearerObstacle}, &ridgeCollider, hit) && hit < terrainHit,
                "A nearer obstacle did not take priority over terrain");
        std::vector<Protocol::Soldier> shooter(1);
        shooter[0].position = blockedFrom - glm::vec3(0,1.5f,0);
        shooter[0].facing = {1,0,0};
        shooter[0].state = Protocol::State::Combat;
        shooter[0].suspicion = 1;
        shooter[0].shotCooldown = 0;
        NavigationMesh noNavigation;
        const glm::vec3 target = blockedTo - glm::vec3(0,1.5f,0);
        Require(Protocol::UpdateSoldiers(shooter, target, false, 0.01f, {}, {}, noNavigation, &ridgeTerrain) == 0 &&
                shooter[0].muzzleFlash == 0, "AI fired through terrain");
        ridgeCollider.blocksLineOfSight = false;
        Require(Protocol::HasLineOfSight(blockedFrom, blockedTo, {}, &ridgeCollider) &&
                !Protocol::RaycastSight(blockedFrom, shotDirection, shotDistance, {}, &ridgeCollider, hit),
                "Disabled terrain sight flag still blocks rays");
        Require(Protocol::UpdateSoldiers(shooter, target, false, 0.01f, {}, {}, noNavigation, &ridgeTerrain) == 10,
                "AI could not fire when terrain sight blocking was disabled");
        collider->blocksPlayer = false;
        Require(!terrain.Sample(0.25f, 0.75f, sampleHeight, sampleNormal),
                "Disabled terrain movement flag still provides a collision surface");
        collider->blocksPlayer = true;

        std::vector<Protocol::Obstacle> obstacles;
        for (const AABB& tree : component->TreeBounds())
            obstacles.push_back({tree, true, true});
        glm::vec3 player = scene.FindObject("player")->GetComponent<TransformComponent>()->Position;
        float playerGround;
        glm::vec3 playerNormal;
        Require(terrain.Sample(player.x, player.z, playerGround, playerNormal) &&
                playerNormal.y >= 0.5f && Protocol::CanOccupy(player, 0.35f, obstacles),
                "Player spawn is not on clear, walkable terrain");
        player.y = playerGround;
        bool playerCanMove = false;
        for (const auto& direction : {glm::vec3(1,0,0), glm::vec3(-1,0,0),
                                     glm::vec3(0,0,1), glm::vec3(0,0,-1)})
        {
            glm::vec3 moved = player;
            playerCanMove = playerCanMove || Protocol::MoveOnTerrain(moved, moved + direction * 0.1f,
                                                                     obstacles, terrain);
        }
        Require(playerCanMove, "Player cannot move from the terrain spawn");
        NavigationMesh navigation;
        Require(Protocol::BuildNavigation(scene, obstacles, navigation, &error),
                "Terrain navigation failed: " + error);
        Require(!navigation.Empty(), "Terrain navmesh is empty");
        for (int i = 0; i < 3; ++i)
        {
            const auto* soldier = scene.FindObject("soldier-" + std::to_string(i));
            const auto* marker = scene.FindObject("patrol-" + std::to_string(i));
            Require(soldier && marker, "Soldier or patrol marker missing");
            glm::vec3 from = soldier->GetComponent<TransformComponent>()->Position;
            glm::vec3 to = marker->GetComponent<TransformComponent>()->Position;
            float y;
            glm::vec3 normal;
            Require(terrain.Sample(from.x, from.z, y, normal), "Soldier is outside terrain");
            from.y = y;
            Require(Protocol::CanOccupy(from, 0.35f, obstacles), "Soldier spawned inside a tree");
            Require(terrain.Sample(to.x, to.z, y, normal), "Patrol is outside terrain");
            to.y = y;
            Require(!navigation.FindPath(from, to).empty(), "Terrain patrol route missing");
        }
        for (int soldierIndex = 0; soldierIndex < 3; ++soldierIndex)
        {
            std::vector<Protocol::Soldier> patrolling(1);
            patrolling[0].position = scene.FindObject("soldier-" + std::to_string(soldierIndex))
                                        ->GetComponent<TransformComponent>()->Position;
            patrolling[0].patrol[0] = patrolling[0].position;
            patrolling[0].patrol[1] = scene.FindObject("patrol-" + std::to_string(soldierIndex))
                                         ->GetComponent<TransformComponent>()->Position;
            bool reachedPatrol = false;
            for (int i = 0; i < 600 && !reachedPatrol; ++i)
            {
                Protocol::UpdateSoldiers(patrolling, {100,0,100}, false, 0.05f, {}, obstacles, navigation, &terrain);
                float y;
                glm::vec3 normal;
                const auto& position = patrolling[0].position;
                Require(terrain.Sample(position.x, position.z, y, normal), "AI left the terrain");
                Require(position.y >= y - 0.001f && Protocol::CanOccupy(position, 0.35f, obstacles),
                        "AI entered terrain or a tree");
                reachedPatrol = glm::length(glm::vec2(position.x - patrolling[0].patrol[1].x,
                                                      position.z - patrolling[0].patrol[1].z)) < 0.9f;
            }
            Require(reachedPatrol, "AI " + std::to_string(soldierIndex) + " failed its terrain patrol route");
        }

        glm::vec3 falling(0, 10, 0);
        float velocity = 0, groundHeight;
        glm::vec3 normal;
        Require(terrain.Sample(falling.x, falling.z, groundHeight, normal), "Missing ground sample");
        Protocol::ApplyGravity(falling, velocity, 0.1f, terrain);
        Require(falling.y < 10 && falling.y > groundHeight && velocity < 0,
                "Gravity did not accelerate a falling actor");
        for (int i = 0; i < 30; ++i)
            Protocol::ApplyGravity(falling, velocity, 0.1f, terrain);
        Require(std::abs(falling.y - groundHeight) < 0.001f && velocity == 0,
                "Actor did not land on terrain");

        std::vector<Protocol::Soldier> soldiers(1);
        soldiers[0].position = {0, 10, 0};
        soldiers[0].patrol[0] = soldiers[0].patrol[1] = soldiers[0].position;
        for (int i = 0; i < 30; ++i)
            Protocol::UpdateSoldiers(soldiers, {100,0,100}, false, 0.1f, {}, obstacles, navigation, &terrain);
        Require(std::abs(soldiers[0].position.y - groundHeight) < 0.01f,
                "AI did not fall onto the terrain");

        Scene slopeScene;
        auto& slopeObject = slopeScene.CreateObject("slope");
        auto& slopeTerrain = slopeObject.AddComponent<TerrainComponent>();
        slopeTerrain.size = 20;
        slopeTerrain.subdivisions = 10;
        slopeTerrain.height = 3;
        slopeTerrain.frequency = 0.2f;
        slopeTerrain.climb = 0;
        slopeTerrain.trees = slopeTerrain.vegetation = 0;
        slopeObject.AddComponent<NavigationComponent>();
        DMesh::CPUAsset slopeMesh;
        Require(slopeTerrain.GenerateMesh(slopeMesh, false, &error), "Slope mesh generation failed");
        glm::vec3 sample(0);
        float steepest = 0;
        for (size_t i = 0; i < slopeMesh.indices.size(); i += 3)
        {
            const auto& a = slopeMesh.vertices[slopeMesh.indices[i]];
            const auto& b = slopeMesh.vertices[slopeMesh.indices[i+1]];
            const auto& c = slopeMesh.vertices[slopeMesh.indices[i+2]];
            const float tangent = std::sqrt(a.nx*a.nx + a.nz*a.nz) / a.ny;
            if (tangent > steepest)
            {
                steepest = tangent;
                sample = {(a.px+b.px+c.px)/3, 0, (a.pz+b.pz+c.pz)/3};
            }
        }
        Require(steepest > 0.01f, "Could not find a slope for threshold tests");
        auto* slopeTransform = slopeObject.GetComponent<TransformComponent>();
        Protocol::TerrainSurface slopeSurface{&slopeTerrain, slopeTransform};
        for (const float angle : {59.9f, 60.0f, 60.1f})
        {
            slopeTransform->Scale.y = std::tan(glm::radians(angle)) / steepest;
            NavigationMesh slopeNav;
            Require(slopeNav.Build(slopeScene, &error), "Slope navmesh build failed: " + error);
            float sampled;
            const bool walkable = slopeNav.GetHeightAt(sample.x, sample.z, 1000, sampled);
            Require(walkable == (angle <= 60), "Navigation slope threshold is incorrect");
            Require(slopeSurface.Sample(sample.x, sample.z, sampled, normal), "Slope sample missing");
            glm::vec3 actor(sample.x, sampled, sample.z);
            const bool moved = Protocol::MoveOnTerrain(actor, actor + glm::vec3(0.01f,0,0), {}, slopeSurface);
            Require(moved == (angle <= 60), "Actor slope threshold is incorrect");
            Require(slopeNav.CarveObstacles({{{50,0,50}, {51,3,51}}}, 0.35f, 1.7f, 0.5f, &error),
                    "Could not carve slope navmesh: " + error);
            const bool carvedWalkable = slopeNav.GetHeightAt(sample.x, sample.z, 1000, sampled);
            Require(carvedWalkable == (angle <= 60),
                    "Obstacle carving changed the slope threshold");
        }
        std::cout << "Protocol terrain tests passed.\n";
        return 0;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "Protocol terrain tests failed: " << exception.what() << '\n';
        return 1;
    }
}
