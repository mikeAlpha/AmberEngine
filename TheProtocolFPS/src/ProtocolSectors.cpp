#include "ProtocolSectors.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <random>

namespace Protocol
{
    namespace
    {
        uint32_t Mix(uint32_t value)
        {
            value ^= value >> 16;
            value *= 0x7feb352du;
            value ^= value >> 15;
            value *= 0x846ca68bu;
            return value ^ (value >> 16);
        }

        float Unit(std::mt19937& random)
        {
            return static_cast<float>(random() >> 8) / 16777216.0f;
        }
    }

    SectorPopulation::SectorPopulation(uint32_t seed, float size, int count, glm::vec2 origin)
        : m_Seed(seed), m_Size(size), m_Count(count), m_Origin(origin)
    {
    }

    SectorPlan SectorPopulation::Plan(SectorCoordinate coordinate) const
    {
        const uint32_t seed = Mix(m_Seed ^ Mix(static_cast<uint32_t>(coordinate.first)) ^
                                  Mix(static_cast<uint32_t>(coordinate.second) + 0x9e3779b9u));
        std::mt19937 random(seed);
        const auto density = static_cast<SectorDensity>(random() % 4);
        int count = 0;
        if (density == SectorDensity::Low) count = 1 + random() % 2;
        if (density == SectorDensity::Medium) count = 3 + random() % 3;
        if (density == SectorDensity::High) count = 6 + random() % 3;
        const glm::vec2 minimum = m_Origin + glm::vec2(coordinate.first, coordinate.second) * m_Size;
        const float margin = std::min(25.0f, m_Size * 0.25f);
        const float x = margin + Unit(random) * (m_Size - 2 * margin);
        const float z = margin + Unit(random) * (m_Size - 2 * margin);
        const glm::vec2 center = minimum + glm::vec2(x, z);
        return {density, count, center, static_cast<uint32_t>(random())};
    }

    const char* SectorDensityName(SectorDensity density)
    {
        switch (density)
        {
            case SectorDensity::Empty: return "empty";
            case SectorDensity::Low: return "low";
            case SectorDensity::Medium: return "medium";
            case SectorDensity::High: return "high";
        }
        return "unknown";
    }

    SectorCoordinate SectorPopulation::CoordinateAt(const glm::vec3& position) const
    {
        if (position.x < m_Origin.x || position.z < m_Origin.y ||
            position.x >= m_Origin.x + m_Size * m_Count ||
            position.z >= m_Origin.y + m_Size * m_Count)
            return {-1, -1};
        return {static_cast<int>(std::floor((position.x - m_Origin.x) / m_Size)),
                static_cast<int>(std::floor((position.z - m_Origin.y) / m_Size))};
    }

    SectorPopulation::Population SectorPopulation::Generate(
        SectorCoordinate coordinate, const NavigationMesh& navigation,
        const TerrainSurface& terrain, const std::vector<Obstacle>& obstacles,
        const glm::vec3& playerSpawn) const
    {
        Population population;
        const SectorPlan plan = Plan(coordinate);
        if (plan.count == 0) return population;
        std::mt19937 random(plan.randomSeed);
        const float radius = std::min(20.0f, m_Size * 0.2f);
        auto point = [&](const glm::vec2& center, float extent, glm::vec3& result) {
            const float x = center.x + (Unit(random) * 2 - 1) * extent;
            const float z = center.y + (Unit(random) * 2 - 1) * extent;
            float height, navHeight;
            glm::vec3 normal;
            if (CoordinateAt({x, 0, z}) != coordinate ||
                !terrain.Sample(x, z, height, normal) || normal.y < 0.5f ||
                !navigation.GetHeightAt(x, z, std::numeric_limits<float>::max(), navHeight) ||
                std::abs(height - navHeight) > 1.0f)
                return false;
            result = {x, height, z};
            return CanOccupy(result, 0.35f, obstacles);
        };
        for (int i = 0; i < plan.count; ++i)
        {
            glm::vec3 position;
            bool found = false;
            for (int attempt = 0; attempt < 120 && !found; ++attempt)
            {
                if (!point(plan.center, radius, position) ||
                    glm::length(glm::vec2(position.x - playerSpawn.x, position.z - playerSpawn.z)) < 25)
                    continue;
                found = std::all_of(population.soldiers.begin(), population.soldiers.end(),
                    [&](const Soldier& other) {
                        return glm::length(glm::vec2(position.x - other.position.x,
                                                     position.z - other.position.z)) >= 2.0f;
                    });
            }
            if (!found) break;
            Soldier soldier;
            soldier.position = soldier.patrol[0] = soldier.patrol[1] = position;
            for (int attempt = 0; attempt < 12; ++attempt)
            {
                glm::vec3 patrol;
                if (point({position.x, position.z}, 10, patrol) &&
                    glm::length(glm::vec2(position.x - patrol.x, position.z - patrol.z)) >= 3 &&
                    !navigation.FindPath(position, patrol).empty())
                {
                    soldier.patrol[1] = patrol;
                    break;
                }
            }
            population.soldiers.push_back(std::move(soldier));
        }
        if (population.soldiers.size() != static_cast<size_t>(plan.count))
            std::cerr << "[TheProtocolFPS] Sector " << coordinate.first << ',' << coordinate.second
                      << " placed " << population.soldiers.size() << " of " << plan.count
                      << " enemies; insufficient safe navigable terrain.\n";
        return population;
    }

    void SectorPopulation::Reset()
    {
        m_Populations.clear();
        m_Ready.clear();
        m_ActiveSlots.clear();
    }

    void SectorPopulation::Update(const std::map<SectorCoordinate, const NavigationMesh*>& ready,
                                  std::vector<Soldier>& active, const TerrainSurface& terrain,
                                  const std::vector<Obstacle>& obstacles, const glm::vec3& playerSpawn)
    {
        std::set<SectorCoordinate> coordinates;
        for (const auto& entry : ready)
            coordinates.insert(entry.first);
        bool changed = coordinates != m_Ready;
        if (!changed)
            for (const Soldier& soldier : active)
                if (!coordinates.count(CoordinateAt(soldier.position)))
                {
                    changed = true;
                    break;
                }
        if (!changed) return;

        for (size_t i = 0; i < m_ActiveSlots.size(); ++i)
            m_Populations.at(m_ActiveSlots[i].sector).soldiers[m_ActiveSlots[i].index] = active[i];
        m_Ready = std::move(coordinates);
        for (const auto& entry : ready)
            if (!m_Populations.count(entry.first))
                m_Populations.emplace(entry.first, Generate(entry.first, *entry.second, terrain,
                                                            obstacles, playerSpawn));
        active.clear();
        m_ActiveSlots.clear();
        for (auto& entry : m_Populations)
            for (size_t i = 0; i < entry.second.soldiers.size(); ++i)
            {
                Soldier& soldier = entry.second.soldiers[i];
                if (soldier.health <= 0 || !m_Ready.count(CoordinateAt(soldier.position)))
                    continue;
                soldier.path.clear();
                soldier.pathIndex = 0;
                soldier.repath = 0;
                active.push_back(soldier);
                m_ActiveSlots.push_back({entry.first, i});
            }
    }
}
