#include "TerrainChunkStreamer.h"

#include "Assets/XmlParser.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <system_error>

TerrainChunkStreamer::TerrainChunkStreamer(const TerrainComponent& terrain, const glm::mat4& transform,
                                           std::vector<AABB> obstacles, bool navigation)
    : m_Transform(transform), m_Obstacles(std::move(obstacles)), m_BuildNavigation(navigation)
{
    XmlNode settings;
    std::string error;
    if (!terrain.Serialize(settings) || !m_Terrain.Deserialize(settings, &error))
        throw std::invalid_argument("Invalid streamed terrain: " + error);
    try
    {
        m_VisualWorker = std::thread(&TerrainChunkStreamer::Worker, this, false);
        if (m_BuildNavigation)
        {
            m_NavigationWorker = std::thread(&TerrainChunkStreamer::Worker, this, true);
            m_CombineWorker = std::thread(&TerrainChunkStreamer::CombineWorker, this);
        }
    }
    catch (const std::exception&)
    {
        {
            std::lock_guard<std::mutex> lock(m_TerrainMutex);
            m_Stopping = true;
        }
        m_Ready.notify_all();
        if (m_VisualWorker.joinable()) m_VisualWorker.join();
        if (m_NavigationWorker.joinable()) m_NavigationWorker.join();
        throw;
    }
}

TerrainChunkStreamer::~TerrainChunkStreamer()
{
    {
        std::lock_guard<std::mutex> lock(m_TerrainMutex);
        m_Stopping = true;
    }
    m_Ready.notify_all();
    if (m_VisualWorker.joinable()) m_VisualWorker.join();
    if (m_NavigationWorker.joinable()) m_NavigationWorker.join();
    if (m_CombineWorker.joinable()) m_CombineWorker.join();
}

bool TerrainChunkStreamer::IntersectsFrustum(const glm::vec3& boundsMin, const glm::vec3& boundsMax,
                                             const glm::mat4& localToClip)
{
    const glm::mat4 rows = glm::transpose(localToClip);
    const glm::vec4 planes[] = {rows[3] + rows[0], rows[3] - rows[0],
                                rows[3] + rows[1], rows[3] - rows[1],
                                rows[3] + rows[2], rows[3] - rows[2]};
    for (const glm::vec4& plane : planes)
    {
        const glm::vec3 positive(plane.x >= 0 ? boundsMax.x : boundsMin.x,
                                 plane.y >= 0 ? boundsMax.y : boundsMin.y,
                                 plane.z >= 0 ? boundsMax.z : boundsMin.z);
        if (glm::dot(glm::vec3(plane), positive) + plane.w < -0.001f)
            return false;
    }
    return true;
}

bool TerrainChunkStreamer::ApplyNavigation(NavigationMesh& navigation, uint64_t& revision,
                                           std::string* error)
{
    std::optional<CombineResult> result;
    {
        std::lock_guard<std::mutex> lock(m_TerrainMutex);
        if (!m_CombineResult || m_CombineResult->revision != m_NavigationRevision)
            return true;
        result = std::move(m_CombineResult);
        m_CombineResult.reset();
    }
    if (!result->error.empty())
    {
        if (error) *error = result->error;
        return false;
    }
    navigation = std::move(*result->mesh);
    revision = result->revision;
    return true;
}

bool TerrainChunkStreamer::HasVisualAt(const glm::vec3& position) const
{
    const float half = m_Terrain.size * 0.5f;
    if (!std::isfinite(position.x) || !std::isfinite(position.z) ||
        position.x < -half || position.x > half || position.z < -half || position.z > half)
        return false;
    const float chunkSize = m_Terrain.size / m_Terrain.chunks;
    const int x = std::min(m_Terrain.chunks - 1, static_cast<int>((position.x + half) / chunkSize));
    const int z = std::min(m_Terrain.chunks - 1, static_cast<int>((position.z + half) / chunkSize));
    const auto found = m_Chunks.find({x, z});
    return found != m_Chunks.end() && found->second.model;
}

void TerrainChunkStreamer::DrawVegetation(const Shader& shader, const Chunk& chunk) const
{
    if (m_Vegetation && chunk.vegetation)
        m_Vegetation->Draw(shader, *chunk.vegetation);
}

bool TerrainChunkStreamer::Update(const glm::vec3& position, std::string* error, float horizontalScale)
{
    if (!std::isfinite(position.x) || !std::isfinite(position.z) ||
        !std::isfinite(horizontalScale) || horizontalScale < 1e-6f)
    {
        if (error) *error = "Terrain streaming position or horizontal scale is invalid.";
        return false;
    }
    const float chunkSize = m_Terrain.size / m_Terrain.chunks;
    const float half = m_Terrain.size * 0.5f;
    const float radius = m_Terrain.viewDistance / horizontalScale;
    auto index = [&](double value) {
        return static_cast<int>(std::clamp(std::floor((value + half) / chunkSize),
                                           -1.0, static_cast<double>(m_Terrain.chunks)));
    };
    const int firstX = std::max(0, index(static_cast<double>(position.x) - radius));
    const int lastX = std::min(m_Terrain.chunks - 1, index(static_cast<double>(position.x) + radius));
    const int firstZ = std::max(0, index(static_cast<double>(position.z) - radius));
    const int lastZ = std::min(m_Terrain.chunks - 1, index(static_cast<double>(position.z) + radius));
    std::set<Coordinate> wanted;
    if (m_Terrain.chunks == 1) wanted.emplace(0, 0);
    for (int z = firstZ; z <= lastZ; ++z)
        for (int x = firstX; x <= lastX; ++x)
        {
            const float minX = -half + x * chunkSize, minZ = -half + z * chunkSize;
            const float nearestX = std::clamp(position.x, minX, minX + chunkSize);
            const float nearestZ = std::clamp(position.z, minZ, minZ + chunkSize);
            const float dx = position.x - nearestX, dz = position.z - nearestZ;
            if (dx * dx + dz * dz <= radius * radius)
                wanted.emplace(x, z);
        }

    if (wanted != m_Wanted)
    {
        const uint64_t generation = ++m_Generation;
        m_Wanted = std::move(wanted);
        for (auto it = m_Chunks.begin(); it != m_Chunks.end();)
        {
            if (!m_Wanted.count(it->first))
            {
                if (it->second.navigation) ++m_NavigationRevision;
                it = m_Chunks.erase(it);
            }
            else
                ++it;
        }
        std::vector<Coordinate> ordered(m_Wanted.begin(), m_Wanted.end());
        std::sort(ordered.begin(), ordered.end(), [&](Coordinate a, Coordinate b) {
            auto distance = [&](Coordinate c) {
                const float x = -half + (c.first + 0.5f) * chunkSize - position.x;
                const float z = -half + (c.second + 0.5f) * chunkSize - position.z;
                return x * x + z * z;
            };
            return distance(a) < distance(b);
        });
        {
            std::lock_guard<std::mutex> lock(m_TerrainMutex);
            m_VisualJobs.clear();
            m_NavigationJobs.clear();
            m_Results.clear();
            for (const Coordinate coordinate : ordered)
            {
                const auto existing = m_Chunks.find(coordinate);
                if (existing == m_Chunks.end() || !existing->second.model)
                {
                    m_VisualJobs.push_back({coordinate, generation});
                }
                if (m_BuildNavigation && (existing == m_Chunks.end() || !existing->second.navigation))
                {
                    m_NavigationJobs.push_back({coordinate, generation});
                }
            }
        }
        m_Ready.notify_all();
    }

    bool uploadedVisual = false;
    for (int processed = 0; processed < 2; ++processed)
    {
        Result result;
        {
            std::lock_guard<std::mutex> lock(m_TerrainMutex);
            if (m_Results.empty()) break;
            if (uploadedVisual && !m_Results.front().navigation) break;
            result = std::move(m_Results.front());
            m_Results.pop_front();
        }
        if (result.job.generation != m_Generation || !m_Wanted.count(result.job.coordinate))
            continue;
        if (!result.error.empty())
        {
            if (error) *error = result.error;
            return false;
        }
        auto& chunk = m_Chunks[result.job.coordinate];
        if (result.navigation)
        {
            chunk.navigation = std::move(result.mesh);
            ++m_NavigationRevision;
        }
        else
        {
            uploadedVisual = true;
            if (!m_Vegetation)
            {
                auto vegetation = std::make_unique<TerrainVegetation>();
                if (!vegetation->Initialize(m_Terrain.mountains, error)) return false;
                m_Vegetation = std::move(vegetation);
            }
            auto batch = std::make_unique<TerrainVegetationBatch>();
            if (!batch->Upload(result.vegetation, error)) return false;
            auto model = std::make_unique<DMeshModel>();
            model->Upload(result.asset, {});
            if (!model->IsValid())
            {
                if (error) *error = "Could not upload streamed terrain chunk.";
                return false;
            }
            chunk.model = std::move(model);
            chunk.trees = std::move(result.vegetation.treeBounds);
            chunk.vegetation = std::move(batch);
            if (chunk.navigation) ++m_NavigationRevision;
        }
    }
    if (m_BuildNavigation && m_RequestedNavigationRevision != m_NavigationRevision)
        RequestNavigationCombine();
    return true;
}

void TerrainChunkStreamer::RequestNavigationCombine()
{
    CombineJob job;
    job.revision = m_NavigationRevision;
    for (const auto& entry : m_Chunks)
        if (entry.second.model && entry.second.navigation)
            job.meshes.push_back(entry.second.navigation);
    {
        std::lock_guard<std::mutex> lock(m_TerrainMutex);
        m_RequestedNavigationRevision = job.revision;
        m_CombineJob = std::move(job);
        m_CombineResult.reset();
    }
    m_Ready.notify_all();
}

void TerrainChunkStreamer::CombineWorker()
{
    for (;;)
    {
        CombineJob job;
        {
            std::unique_lock<std::mutex> lock(m_TerrainMutex);
            m_Ready.wait(lock, [&] { return m_Stopping || m_CombineJob.has_value(); });
            if (m_Stopping) return;
            job = std::move(*m_CombineJob);
            m_CombineJob.reset();
        }
        CombineResult result;
        result.revision = job.revision;
        try
        {
            std::vector<const NavigationMesh*> meshes;
            meshes.reserve(job.meshes.size());
            for (const auto& mesh : job.meshes)
                meshes.push_back(mesh.get());
            result.mesh = std::make_unique<NavigationMesh>();
            const auto cancelled = [&] {
                return m_Stopping || job.revision != m_RequestedNavigationRevision;
            };
            if (!result.mesh->Combine(meshes, cancelled))
                continue;
        }
        catch (const std::exception& exception)
        {
            result.error = std::string("Could not combine streamed navigation: ") + exception.what();
        }
        {
            std::lock_guard<std::mutex> lock(m_TerrainMutex);
            if (!m_Stopping && result.revision == m_RequestedNavigationRevision)
                m_CombineResult = std::move(result);
        }
    }
}

void TerrainChunkStreamer::Worker(bool navigation)
{
    while (!m_Stopping)
    {
        Job job;
        {
            std::unique_lock<std::mutex> lock(m_TerrainMutex);
            auto& jobs = navigation ? m_NavigationJobs : m_VisualJobs;
            m_Ready.wait(lock, [&] { return m_Stopping || !jobs.empty(); });
            if (m_Stopping) return;
            job = jobs.front();
            jobs.pop_front();
        }
        Result result;
        result.job = job;
        result.navigation = navigation;
        auto cancelled = [&] { return m_Stopping || job.generation != m_Generation; };
        const int x = job.coordinate.first, z = job.coordinate.second;
        if (navigation)
        {
            result.mesh = std::make_unique<NavigationMesh>();
            if (!result.mesh->BuildTerrainChunk(m_Terrain, m_Transform, x, z, &result.error))
                result.mesh.reset();
            else if (!result.mesh->Empty())
            {
                std::vector<AABB> obstacles = m_Obstacles;
                for (const AABB& tree : m_Terrain.ChunkTreeBounds(x, z))
                {
                    const glm::vec3 a(m_Transform * glm::vec4(tree.min, 1));
                    const glm::vec3 b(m_Transform * glm::vec4(tree.max, 1));
                    obstacles.push_back({glm::min(a, b), glm::max(a, b)});
                }
                if (!result.mesh->CarveObstacles(obstacles, 0.35f, 1.7f, 2.0f, &result.error, true))
                    result.mesh.reset();
            }
        }
        else if (m_Terrain.GenerateChunk(x, z, result.asset, false, &result.error, cancelled) &&
                 m_Terrain.GenerateChunkVegetation(x, z, result.vegetation, &result.error, cancelled))
        {
            const glm::vec3 treeMin(-1.3f, 0, -1.3f);
            const glm::vec3 treeMax(1.3f, m_Terrain.mountains ? 5.4f : 4.8f, 1.3f);
            for (const glm::vec3& position : result.vegetation.trees)
            {
                result.asset.boundsMin = glm::min(result.asset.boundsMin, position + treeMin);
                result.asset.boundsMax = glm::max(result.asset.boundsMax, position + treeMax);
            }
            for (const glm::vec3& position : result.vegetation.grass)
            {
                result.asset.boundsMin = glm::min(result.asset.boundsMin, position + glm::vec3(-0.16f, 0, -0.16f));
                result.asset.boundsMax = glm::max(result.asset.boundsMax, position + glm::vec3(0.16f, 0.55f, 0.16f));
            }
        }
        else if (!cancelled() && result.error.empty())
            result.error = "Could not generate streamed terrain chunk.";
        if (cancelled()) continue;
        {
            std::lock_guard<std::mutex> lock(m_TerrainMutex);
            if (job.generation == m_Generation)
                m_Results.push_back(std::move(result));
        }
    }
}
