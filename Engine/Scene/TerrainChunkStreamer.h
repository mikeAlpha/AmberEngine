#pragma once

#include "Assets/DMeshLoader.h"
#include "Components/TerrainComponent.h"
#include "NavigationMesh.h"
#include "TerrainVegetation.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <thread>
#include <utility>

class TerrainChunkStreamer
{
public:
    using Coordinate = std::pair<int, int>;

    struct Chunk
    {
        std::unique_ptr<DMeshModel> model;
        std::shared_ptr<const NavigationMesh> navigation;
        std::vector<AABB> trees;
        std::unique_ptr<TerrainVegetationBatch> vegetation;
    };

    TerrainChunkStreamer(const TerrainComponent& terrain, const glm::mat4& transform,
                         std::vector<AABB> obstacles, bool navigation);
    ~TerrainChunkStreamer();
    TerrainChunkStreamer(const TerrainChunkStreamer&) = delete;
    TerrainChunkStreamer& operator=(const TerrainChunkStreamer&) = delete;

    bool Update(const glm::vec3& localPosition, std::string* error, float horizontalScale = 1.0f);
    bool HasVisualAt(const glm::vec3& localPosition) const;
    const std::map<Coordinate, Chunk>& Chunks() const { return m_Chunks; }
    uint64_t NavigationRevision() const { return m_NavigationRevision; }
    bool ApplyNavigation(NavigationMesh& navigation, uint64_t& revision, std::string* error);
    static bool IntersectsFrustum(const glm::vec3& boundsMin, const glm::vec3& boundsMax,
                                  const glm::mat4& localToClip);
    void DrawVegetation(const Shader& shader, const Chunk& chunk) const;

private:
    struct Job
    {
        Coordinate coordinate;
        uint64_t generation;
    };
    struct Result
    {
        Job job;
        bool navigation = false;
        DMesh::CPUAsset asset;
        TerrainComponent::VegetationInstances vegetation;
        std::unique_ptr<NavigationMesh> mesh;
        std::string error;
    };
    struct CombineJob
    {
        uint64_t revision;
        std::vector<std::shared_ptr<const NavigationMesh>> meshes;
    };
    struct CombineResult
    {
        uint64_t revision;
        std::unique_ptr<NavigationMesh> mesh;
        std::string error;
    };

    void Worker(bool navigation);
    void CombineWorker();
    void RequestNavigationCombine();

    TerrainComponent m_Terrain;
    glm::mat4 m_Transform;
    std::vector<AABB> m_Obstacles;
    bool m_BuildNavigation;
    std::unique_ptr<TerrainVegetation> m_Vegetation;
    std::map<Coordinate, Chunk> m_Chunks;
    std::set<Coordinate> m_Wanted;
    uint64_t m_NavigationRevision = 0;
    std::mutex m_TerrainMutex;
    std::condition_variable m_Ready;
    std::deque<Job> m_VisualJobs;
    std::deque<Job> m_NavigationJobs;
    std::deque<Result> m_Results;
    std::optional<CombineJob> m_CombineJob;
    std::optional<CombineResult> m_CombineResult;
    std::atomic<uint64_t> m_RequestedNavigationRevision{0};
    std::thread m_VisualWorker;
    std::thread m_NavigationWorker;
    std::thread m_CombineWorker;
    std::atomic<uint64_t> m_Generation{0};
    std::atomic<bool> m_Stopping{false};
};
