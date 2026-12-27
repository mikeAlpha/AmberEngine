#include "../src/ProtocolAI.h"
#include "Scene/Components/NavigationComponent.h"
#include "Scene/Scene.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

static void Require(bool condition, const std::string& message)
{
    if (!condition) throw std::runtime_error(message);
}

int main(int argc, char** argv)
{
    try
    {
        Require(argc == 2, "Usage: ProtocolMountainTests <mountain scene>");
        Scene scene;
        std::string error;
        Require(scene.LoadFromFile(argv[1], &error), "Scene load failed: " + error);
        auto* object = scene.FindObject("terrain");
        Require(object != nullptr, "Mountain terrain missing");
        auto* terrain = object->GetComponent<TerrainComponent>();
        auto* collider = object->GetComponent<TerrainColliderComponent>();
        auto* transform = object->GetComponent<TransformComponent>();
        Require(terrain && terrain->mountains && collider && collider->Validate(&error) &&
                object->GetComponent<NavigationComponent>(), "Mountain components missing");
        Protocol::TerrainSurface surface{terrain, transform, collider};

        DMesh::CPUAsset mesh, repeat, decorated;
        Require(terrain->GenerateMesh(mesh, false, &error) &&
                terrain->GenerateMesh(repeat, false, &error) &&
                terrain->GenerateMesh(decorated, true, &error), "Mountain generation failed: " + error);
        Require(mesh.vertices.size() == repeat.vertices.size() &&
                decorated.vertices.size() > mesh.vertices.size(), "Mountain decorations missing");
        size_t road = 0, snow = 0, grass = 0;
        float minY = 1000, maxY = -1000;
        for (size_t i = 0; i < mesh.vertices.size(); ++i)
        {
            const auto& v = mesh.vertices[i];
            const auto& r = repeat.vertices[i];
            Require(v.py == r.py && v.r == r.r && v.g == r.g && v.b == r.b,
                    "Mountain generation is not deterministic");
            minY = std::min(minY, v.py);
            maxY = std::max(maxY, v.py);
            if (v.r == 0.40f && v.g == 0.34f) ++road;
            if (v.r == 0.88f && v.g == 0.91f) ++snow;
            if (v.r == 0.30f && v.g == 0.46f) ++grass;
        }
        Require(maxY - minY > 6, "Mountain elevation range is too small");
        Require(road > 50 && snow > 50 && grass > 50, "Road, snow or grass is missing");
        Require(!terrain->GenerateMesh(repeat, true, &error, [] { return true; }),
                "Mountain generation did not cancel");
        TerrainComponent changed;
        XmlNode settings;
        Require(terrain->Serialize(settings) && changed.Deserialize(settings, &error),
                "Could not copy mountain settings");
        changed.erosion = 0;
        float erosionDifference = 0;
        for (int z = -50; z <= 50; z += 5)
            for (int x = -50; x <= 50; x += 5)
            {
                float eroded, original;
                glm::vec3 normal;
                Require(terrain->Sample(x, z, eroded, normal) &&
                        changed.Sample(x, z, original, normal), "Mountain sample missing");
                erosionDifference = std::max(erosionDifference, original - eroded);
            }
        Require(erosionDifference > 0.1f, "Erosion does not affect the terrain");
        changed.seed += 1;
        float seedDifference = 0;
        for (int z = -50; z <= 50; z += 10)
            for (int x = -50; x <= 50; x += 10)
            {
                float first, second;
                glm::vec3 normal;
                Require(terrain->Sample(x, z, first, normal) &&
                        changed.Sample(x, z, second, normal), "Seed sample missing");
                seedDifference = std::max(seedDifference, std::abs(first - second));
            }
        Require(seedDifference > 1, "Seed does not affect the terrain");
        Require(changed.Deserialize(settings, &error), "Could not restore mountain settings");
        changed.roadWidth = 0;
        changed.snowLine = 1;
        Require(changed.GenerateMesh(repeat, false, &error), "Could not generate adjusted mountain");
        for (const auto& vertex : repeat.vertices)
            Require(!(vertex.r == 0.40f && vertex.g == 0.34f) &&
                    !(vertex.r == 0.88f && vertex.g == 0.91f),
                    "Road or snow settings did not change the terrain appearance");
        for (int z = -48; z <= 48; z += 2)
        {
            const float x = terrain->size * 0.08f *
                std::sin(z * 0.025f + (terrain->seed % 1000) * 0.013f);
            float y, hit;
            glm::vec3 normal;
            Require(surface.Sample(x, static_cast<float>(z), y, normal) && normal.y > 0.85f,
                    "Mountain road is too steep");
            Require(collider->IntersectsRay({x, y + 10, z}, {0, -1, 0}, 20, hit) &&
                    std::abs(hit - 10) < 0.002f, "Mountain collider does not match the mesh");
        }
        Require(!terrain->TreeBounds().empty(), "Mountain trees missing");
        for (const AABB& tree : terrain->TreeBounds())
        {
            const float x = (tree.min.x + tree.max.x) * 0.5f;
            const float z = (tree.min.z + tree.max.z) * 0.5f;
            const float center = terrain->size * 0.08f *
                std::sin(z * 0.025f + (terrain->seed % 1000) * 0.013f);
            Require(std::abs(x - center) > terrain->roadWidth * 0.5f + 1.59f,
                    "Tree blocks the road");
            float y;
            glm::vec3 normal;
            Require(terrain->Sample(x, z, y, normal) && std::abs(y - tree.min.y) < 0.001f,
                    "Tree collider is not on the surface");
        }

        XmlNode xml;
        TerrainComponent restored;
        Require(terrain->Serialize(xml) && restored.Deserialize(xml, &error) &&
                restored.mountains && restored.roadWidth == terrain->roadWidth &&
                restored.snowLine == terrain->snowLine && restored.erosion == terrain->erosion,
                "Mountain settings did not round-trip");
        xml.attributes.erase(std::remove_if(xml.attributes.begin(), xml.attributes.end(),
            [](const auto& attribute) { return attribute.first == "mountains"; }), xml.attributes.end());
        Require(restored.Deserialize(xml, &error) && !restored.mountains,
                "Old terrain unexpectedly changed style");
        xml.SetAttribute("roadWidth", "-1");
        Require(!restored.Deserialize(xml, &error), "Invalid road width was accepted");

        std::vector<Protocol::Obstacle> obstacles;
        for (const AABB& tree : terrain->TreeBounds())
            obstacles.push_back({tree, true, true});
        for (const auto& marker : {std::pair<const char*, float>{"player", 0}, {"exit", 1.5f},
                                   {"soldier-0", 0}, {"soldier-1", 0}, {"soldier-2", 0},
                                   {"patrol-0", 0}, {"patrol-1", 0}, {"patrol-2", 0}})
        {
            const auto* markerObject = scene.FindObject(marker.first);
            Require(markerObject != nullptr, "Marker missing");
            const auto position = markerObject->GetComponent<TransformComponent>()->Position;
            float y;
            glm::vec3 normal;
            Require(surface.Sample(position.x, position.z, y, normal) &&
                    std::abs(position.y - y - marker.second) < 0.002f && normal.y >= 0.5f,
                    std::string(marker.first) + " is not on walkable terrain");
            Require(Protocol::CanOccupy({position.x, y, position.z}, 0.35f, obstacles),
                    std::string(marker.first) + " is obstructed");
        }
        NavigationMesh navigation;
        Require(Protocol::BuildNavigation(scene, obstacles, navigation, &error),
                "Mountain navigation failed: " + error);
        const auto player = scene.FindObject("player")->GetComponent<TransformComponent>()->Position;
        const auto exit = scene.FindObject("exit")->GetComponent<TransformComponent>()->Position;
        Require(!navigation.FindPath(player, exit).empty(), "Mountain road to the exit is disconnected");
        for (int i = 0; i < 3; ++i)
        {
            const auto from = scene.FindObject("soldier-" + std::to_string(i))
                                  ->GetComponent<TransformComponent>()->Position;
            const auto to = scene.FindObject("patrol-" + std::to_string(i))
                                ->GetComponent<TransformComponent>()->Position;
            Require(!navigation.FindPath(from, to).empty(), "Mountain patrol route missing");
            std::vector<Protocol::Soldier> soldiers(1);
            soldiers[0].position = soldiers[0].patrol[0] = from;
            soldiers[0].patrol[1] = to;
            bool reached = false;
            for (int step = 0; step < 300 && !reached; ++step)
            {
                Protocol::UpdateSoldiers(soldiers, {1000, 0, 1000}, false, 0.1f, {},
                                         obstacles, navigation, &surface);
                const glm::vec3 position = soldiers[0].position;
                float y;
                glm::vec3 normal;
                Require(surface.Sample(position.x, position.z, y, normal) &&
                        position.y >= y - 0.001f && Protocol::CanOccupy(position, 0.35f, obstacles),
                        "Mountain soldier entered terrain or a tree");
                reached = glm::length(glm::vec2(position.x - to.x, position.z - to.z)) < 0.9f;
            }
            Require(reached, "Mountain soldier failed to reach its patrol marker");
        }
        std::cout << "Protocol mountain tests passed.\n";
        return 0;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "Protocol mountain tests failed: " << exception.what() << '\n';
        return 1;
    }
}
