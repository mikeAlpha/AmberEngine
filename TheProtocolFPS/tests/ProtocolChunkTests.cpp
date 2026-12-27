#include "../src/ProtocolAI.h"
#include "Physics/TerrainColliderComponent.h"
#include "Scene/NavigationMesh.h"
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

int main(int argc, char** argv)
{
    try
    {
        for (bool mountainStyle : {false, true})
        {
            TerrainComponent sample;
            sample.size = 40;
            sample.subdivisions = 8;
            sample.height = sample.climb = 0;
            sample.mountains = mountainStyle;
            sample.roadWidth = 0;
            sample.trees = 20;
            sample.vegetation = 40;
            DMesh::CPUAsset ground, expanded, treeMesh, grassMesh;
            TerrainComponent::VegetationInstances instances, repeated;
            std::string vegetationError;
            Require(sample.GenerateChunk(0, 0, ground, false, &vegetationError) &&
                    sample.GenerateChunk(0, 0, expanded, true, &vegetationError) &&
                    sample.GenerateChunkVegetation(0, 0, instances, &vegetationError) &&
                    sample.GenerateChunkVegetation(0, 0, repeated, &vegetationError),
                    "Could not generate vegetation test data");
            TerrainComponent::GenerateVegetationMeshes(mountainStyle, treeMesh, grassMesh);
            Require(instances.trees.size() == 20 && instances.grass.size() == 40 &&
                    instances.trees == repeated.trees && instances.grass == repeated.grass &&
                    instances.treeBounds.size() == instances.trees.size(),
                    "Vegetation placement or tree collision is not deterministic");
            Require(expanded.vertices.size() == ground.vertices.size() +
                    instances.trees.size() * treeMesh.vertices.size() +
                    instances.grass.size() * grassMesh.vertices.size(),
                    "Instanced vegetation differs in geometry count");
            size_t index = ground.vertices.size();
            auto compare = [&](const std::vector<glm::vec3>& positions, const DMesh::CPUAsset& mesh) {
                for (const auto& position : positions)
                    for (const auto& vertex : mesh.vertices)
                    {
                        const auto& original = expanded.vertices[index++];
                        Require(std::abs(original.px - vertex.px - position.x) < 0.0001f &&
                                std::abs(original.py - vertex.py - position.y) < 0.0001f &&
                                std::abs(original.pz - vertex.pz - position.z) < 0.0001f &&
                                std::abs(original.nx - vertex.nx) < 0.0001f &&
                                std::abs(original.ny - vertex.ny) < 0.0001f &&
                                std::abs(original.nz - vertex.nz) < 0.0001f &&
                                original.r == vertex.r && original.g == vertex.g && original.b == vertex.b,
                                "Vegetation instance geometry differs from original");
                    }
            };
            compare(instances.trees, treeMesh);
            compare(instances.grass, grassMesh);
            Require(!sample.GenerateChunkVegetation(0, 0, repeated, &vegetationError, [] { return true; }),
                    "Vegetation generation did not cancel");
        }
        Scene scene;
        auto& object = scene.CreateObject("terrain");
        auto& terrain = object.AddComponent<TerrainComponent>();
        auto& collider = object.AddComponent<TerrainColliderComponent>();
        terrain.size = 4000;
        terrain.chunks = 20;
        terrain.subdivisions = 32;
        terrain.height = 30;
        terrain.frequency = 0.018f;
        terrain.climb = 0;
        terrain.mountains = true;
        terrain.trees = 40;
        terrain.vegetation = 50;
        std::string error;
        Require(collider.Validate(&error), "Chunked terrain collider is invalid");

        DMesh::CPUAsset left, right, next, repeat;
        Require(terrain.GenerateChunk(9, 10, left, true, &error) &&
                terrain.GenerateChunk(10, 10, right, true, &error) &&
                terrain.GenerateChunk(9, 11, next, true, &error) &&
                terrain.GenerateChunk(9, 10, repeat, true, &error), "Chunk generation failed");
        Require(left.vertices.size() == repeat.vertices.size(), "Chunk is not deterministic");
        for (size_t i = 0; i < left.vertices.size(); ++i)
            Require(left.vertices[i].px == repeat.vertices[i].px &&
                    left.vertices[i].py == repeat.vertices[i].py &&
                    left.vertices[i].pz == repeat.vertices[i].pz,
                    "Chunk vertices are not deterministic");
        const size_t groundVertices = static_cast<size_t>(terrain.subdivisions) *
                                      terrain.subdivisions * 6;
        std::map<float, float> boundary;
        for (size_t i = 0; i < groundVertices; ++i)
        {
            const auto& vertex = left.vertices[i];
            if (vertex.px == 0) boundary[vertex.pz] = vertex.py;
        }
        Require(boundary.size() == static_cast<size_t>(terrain.subdivisions + 1),
                "Missing chunk boundary vertices");
        for (size_t i = 0; i < groundVertices; ++i)
        {
            const auto& vertex = right.vertices[i];
            if (vertex.px == 0)
                Require(boundary.count(vertex.pz) && boundary.at(vertex.pz) == vertex.py,
                        "Adjacent chunks have a seam");
        }
        boundary.clear();
        for (size_t i = 0; i < groundVertices; ++i)
        {
            const auto& vertex = left.vertices[i];
            if (vertex.pz == 200) boundary[vertex.px] = vertex.py;
        }
        Require(boundary.size() == static_cast<size_t>(terrain.subdivisions + 1),
                "Missing north-south boundary vertices");
        for (size_t i = 0; i < groundVertices; ++i)
        {
            const auto& vertex = next.vertices[i];
            if (vertex.pz == 200)
                Require(boundary.count(vertex.px) && boundary.at(vertex.px) == vertex.py,
                        "North-south chunks have a seam");
        }
        for (const AABB& tree : terrain.ChunkTreeBounds(9, 10))
            Require(tree.min.x >= -200 && tree.max.x <= 0 &&
                    tree.min.z >= 0 && tree.max.z <= 200,
                    "Tree belongs to the wrong chunk");

        for (float x : {-200.0f, -0.01f, 0.0f, 0.01f, 200.0f})
        {
            float height, hit;
            glm::vec3 normal;
            Require(terrain.Sample(x, 100, height, normal) &&
                    collider.IntersectsRay({x, height + 10, 100}, {0, -1, 0}, 20, hit) &&
                    std::abs(hit - 10) < 0.001f, "Chunk collision disagrees with terrain");
        }
        Require(!terrain.GenerateChunk(-1, 0, repeat, true, &error) && !error.empty(),
                "Invalid chunk coordinates were accepted");
        Require(!terrain.GenerateChunk(0, 0, repeat, true, &error, [] { return true; }),
                "Chunk generation did not cancel");
        XmlNode xml;
        TerrainComponent restored;
        Require(terrain.Serialize(xml) && restored.Deserialize(xml, &error) &&
                restored.chunks == 20 && restored.size == 4000,
                "Chunk settings did not round-trip");

        TerrainComponent flat;
        flat.size = 100;
        flat.chunks = 2;
        flat.subdivisions = 10;
        flat.height = 0;
        flat.climb = 0;
        Scene flatScene;
        auto& flatObject = flatScene.CreateObject("flat");
        auto& flatComponent = flatObject.AddComponent<TerrainComponent>();
        XmlNode flatSettings;
        Require(flat.Serialize(flatSettings) && flatComponent.Deserialize(flatSettings, &error),
                "Could not configure flat chunk collider");
        auto& flatCollider = flatObject.AddComponent<TerrainColliderComponent>();
        float boundaryHit;
        Require(flatCollider.IntersectsRay({-5, 5, -25}, glm::normalize(glm::vec3(1, -1, 0)),
                                           20, boundaryHit) &&
                std::abs(boundaryHit - std::sqrt(50.0f)) < 0.002f,
                "Terrain collider missed a ray crossing a chunk seam");
        NavigationMesh first, second, combined;
        Require(first.BuildTerrainChunk(flat, glm::mat4(1), 0, 0, &error) &&
                second.BuildTerrainChunk(flat, glm::mat4(1), 1, 0, &error),
                "Could not build chunk navigation");
        const std::vector<AABB> blockers = {{{-6, 0, -26}, {-5, 3, -24}}};
        Require(first.CarveObstacles(blockers, 0.35f, 1.7f, 2, &error, true) &&
                second.CarveObstacles({}, 0.35f, 1.7f, 2, &error, true),
                "Could not sample chunk navigation");
        combined.Combine({&first, &second});
        Require(!combined.FindPath({-10, 0, -25}, {10, 0, -25}).empty(),
                "Navigation does not cross chunk boundaries");
        combined.Combine({&first});
        Require(combined.FindPath({-10, 0, -25}, {10, 0, -25}).empty(),
                "Unloaded chunk remained navigable");
        if (argc == 2)
        {
            Scene world;
            Require(world.LoadFromFile(argv[1], &error), "Could not load large scene");
            auto* worldTerrain = world.FindObject("terrain")->GetComponent<TerrainComponent>();
            Require(worldTerrain->size == 4000 && worldTerrain->chunks == 20 &&
                    worldTerrain->size / worldTerrain->chunks == 200,
                    "Large terrain dimensions are incorrect");
            for (const auto& name : {"player", "exit"})
            {
                const auto p = world.FindObject(name)->GetComponent<TransformComponent>()->Position;
                float height;
                glm::vec3 normal;
                Require(worldTerrain->Sample(p.x, p.z, height, normal) && normal.y >= 0.5f &&
                        std::abs(p.y - height - (std::string(name) == "exit" ? 1.5f : 0)) < 0.002f,
                        "World marker is not aligned with walkable terrain");
            }
            NavigationMesh west, east, south, worldNavigation;
            Require(west.BuildTerrainChunk(*worldTerrain, glm::mat4(1), 9, 10, &error) &&
                    east.BuildTerrainChunk(*worldTerrain, glm::mat4(1), 10, 10, &error) &&
                    south.BuildTerrainChunk(*worldTerrain, glm::mat4(1), 10, 9, &error),
                    "Could not build large-world navigation");
            Require(west.CarveObstacles(worldTerrain->ChunkTreeBounds(9, 10), 0.35f, 1.7f, 2, &error, true) &&
                    east.CarveObstacles(worldTerrain->ChunkTreeBounds(10, 10), 0.35f, 1.7f, 2, &error, true) &&
                    south.CarveObstacles(worldTerrain->ChunkTreeBounds(10, 9), 0.35f, 1.7f, 2, &error, true),
                    "Could not carve large-world navigation");
            worldNavigation.Combine({&west, &east, &south});
            bool crossed = false;
            glm::vec3 crossingStart(0), crossingEnd(0);
            for (int z = 20; z <= 180 && !crossed; z += 20)
            {
                float a, b;
                glm::vec3 normal;
                Require(worldTerrain->Sample(-5, z, a, normal) &&
                        worldTerrain->Sample(5, z, b, normal), "Boundary sample missing");
                crossingStart = {-5, a, z};
                crossingEnd = {5, b, z};
                crossed = !worldNavigation.FindPath(crossingStart, crossingEnd).empty();
            }
            Require(crossed, "Mountain navigation did not connect across chunk boundary");
            crossed = false;
            for (int x = 20; x <= 180 && !crossed; x += 20)
            {
                float a, b;
                glm::vec3 normal;
                Require(worldTerrain->Sample(x, -5, a, normal) &&
                        worldTerrain->Sample(x, 5, b, normal), "Boundary sample missing");
                crossed = !worldNavigation.FindPath({x, a, -5}, {x, b, 5}).empty();
            }
            Require(crossed, "Mountain navigation did not connect across the north-south boundary");
            std::vector<Protocol::Obstacle> worldObstacles;
            for (const auto& coordinate : {std::pair<int, int>{9, 10}, {10, 10}, {10, 9}})
                for (const AABB& tree : worldTerrain->ChunkTreeBounds(coordinate.first, coordinate.second))
                    worldObstacles.push_back({tree, true, true});
            auto* worldObject = world.FindObject("terrain");
            Protocol::TerrainSurface worldSurface{
                worldTerrain, worldObject->GetComponent<TransformComponent>(),
                worldObject->GetComponent<TerrainColliderComponent>()};
            auto follow = [&](const glm::vec3& from, const glm::vec3& to) {
                std::vector<Protocol::Soldier> soldiers(1);
                soldiers[0].position = soldiers[0].patrol[0] = from;
                soldiers[0].patrol[1] = to;
                for (int step = 0; step < 300; ++step)
                {
                    Protocol::UpdateSoldiers(soldiers, {5000, 0, 5000}, false, 0.1f, {},
                                             worldObstacles, worldNavigation, &worldSurface);
                    const auto position = soldiers[0].position;
                    if (glm::length(glm::vec2(position.x - to.x, position.z - to.z)) < 0.9f)
                        return true;
                }
                return false;
            };
            Require(follow(crossingStart, crossingEnd),
                    "Soldier could not follow a route across a chunk boundary");
            for (const auto& points : {
                     std::pair<glm::vec2, glm::vec2>{{15, 45}, {10, 25}},
                     {{14, 35}, {12, 15}}, {{13, 20}, {14, 10}}})
            {
                float fromHeight, toHeight;
                glm::vec3 normal;
                Require(worldTerrain->Sample(points.first.x, points.first.y, fromHeight, normal) &&
                        worldTerrain->Sample(points.second.x, points.second.y, toHeight, normal),
                        "Could not sample mountain patrol");
                const glm::vec3 from(points.first.x, fromHeight, points.first.y);
                const glm::vec3 to(points.second.x, toHeight, points.second.y);
                Require(!worldNavigation.FindPath(from, to).empty(), "Large-world patrol is disconnected");
                Require(follow(from, to), "Large-world soldier could not follow its patrol");
            }
        }
        std::cout << "Protocol chunk tests passed.\n";
        return 0;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "Protocol chunk tests failed: " << exception.what() << '\n';
        return 1;
    }
}
