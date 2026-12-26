#include "MineLevel.h"

std::vector<glm::vec3> MineLevel::FindPath(const glm::vec3& start, const glm::vec3& goal) const
{
    return m_NavigationMesh.FindPath(start, goal);
}

bool MineLevel::GetGroundHeight(float x, float z, float maxHeight, float& outHeight) const
{
    return m_NavigationMesh.GetHeightAt(x, z, maxHeight, outHeight);
}

glm::vec3 MineLevel::GetRandomPatrolPoint(const glm::vec3& avoidPosition) const
{
    if (m_NavigationMesh.Empty())
        return m_CreatureSpawn;
    return m_NavigationMesh.GetRandomPoint(avoidPosition, true);
}
