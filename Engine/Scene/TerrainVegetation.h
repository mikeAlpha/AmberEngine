#pragma once

#include "Assets/DMeshLoader.h"
#include "Components/TerrainComponent.h"

class TerrainVegetationBatch
{
public:
    TerrainVegetationBatch() = default;
    ~TerrainVegetationBatch();
    TerrainVegetationBatch(const TerrainVegetationBatch&) = delete;
    TerrainVegetationBatch& operator=(const TerrainVegetationBatch&) = delete;

    bool Upload(const TerrainComponent::VegetationInstances& instances, std::string* error);
    unsigned int trees = 0;
    unsigned int grass = 0;
    size_t treeCount = 0;
    size_t grassCount = 0;
};

class TerrainVegetation
{
public:
    bool Initialize(bool mountains, std::string* error);
    void Draw(const Shader& shader, const TerrainVegetationBatch& batch) const;

private:
    DMeshModel m_Tree;
    DMeshModel m_Grass;
};
