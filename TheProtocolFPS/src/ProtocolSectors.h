#pragma once

#include "ProtocolAI.h"

#include <cstdint>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace Protocol
{
    using SectorCoordinate = std::pair<int, int>;
    enum class SectorDensity { Empty, Low, Medium, High };
    const char* SectorDensityName(SectorDensity density);

    struct SectorPlan
    {
        SectorDensity density;
        int count;
        glm::vec2 center;
        uint32_t randomSeed;
    };

    class SectorPopulation
    {
    public:
        SectorPopulation(uint32_t seed, float size, int count, glm::vec2 origin);
        SectorPlan Plan(SectorCoordinate coordinate) const;
        SectorCoordinate CoordinateAt(const glm::vec3& position) const;
        size_t ReadySectorCount() const { return m_Ready.size(); }
        void Reset();
        void Update(const std::map<SectorCoordinate, const NavigationMesh*>& ready,
                    std::vector<Soldier>& active, const TerrainSurface& terrain,
                    const std::vector<Obstacle>& obstacles, const glm::vec3& playerSpawn);

    private:
        struct Population
        {
            std::vector<Soldier> soldiers;
        };
        struct Slot
        {
            SectorCoordinate sector;
            size_t index;
        };

        Population Generate(SectorCoordinate coordinate, const NavigationMesh& navigation,
                            const TerrainSurface& terrain, const std::vector<Obstacle>& obstacles,
                            const glm::vec3& playerSpawn) const;

        uint32_t m_Seed;
        float m_Size;
        int m_Count;
        glm::vec2 m_Origin;
        std::map<SectorCoordinate, Population> m_Populations;
        std::set<SectorCoordinate> m_Ready;
        std::vector<Slot> m_ActiveSlots;
    };
}
