#include "TerrainVegetation.h"

TerrainVegetationBatch::~TerrainVegetationBatch()
{
    if (trees) glDeleteBuffers(1, &trees);
    if (grass) glDeleteBuffers(1, &grass);
}

bool TerrainVegetationBatch::Upload(const TerrainComponent::VegetationInstances& instances,
                                    std::string* error)
{
    if (trees || grass)
    {
        if (error) *error = "Terrain vegetation batch has already been uploaded.";
        return false;
    }
    if (glGetError() != GL_NO_ERROR)
    {
        if (error) *error = "OpenGL error before uploading terrain vegetation.";
        return false;
    }
    auto upload = [](const std::vector<glm::vec3>& positions, unsigned int& buffer, size_t& count) {
        count = positions.size();
        if (positions.empty()) return;
        glGenBuffers(1, &buffer);
        glBindBuffer(GL_ARRAY_BUFFER, buffer);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(positions.size() * sizeof(glm::vec3)),
                     positions.data(), GL_STATIC_DRAW);
    };
    upload(instances.trees, trees, treeCount);
    upload(instances.grass, grass, grassCount);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    if (glGetError() != GL_NO_ERROR || (treeCount && !trees) || (grassCount && !grass))
    {
        if (error) *error = "Could not upload terrain vegetation instance buffers.";
        return false;
    }
    return true;
}

bool TerrainVegetation::Initialize(bool mountains, std::string* error)
{
    if (!glDrawElementsInstanced || !glVertexAttribDivisor)
    {
        if (error) *error = "OpenGL instanced drawing is unavailable.";
        return false;
    }
    DMesh::CPUAsset tree, grass;
    TerrainComponent::GenerateVegetationMeshes(mountains, tree, grass);
    if (glGetError() != GL_NO_ERROR)
    {
        if (error) *error = "OpenGL error before uploading terrain vegetation meshes.";
        return false;
    }
    m_Tree.Upload(tree, {});
    m_Grass.Upload(grass, {});
    if (glGetError() != GL_NO_ERROR || !m_Tree.IsValid() || !m_Grass.IsValid())
    {
        if (error) *error = "Could not upload shared terrain vegetation meshes.";
        return false;
    }
    return true;
}

void TerrainVegetation::Draw(const Shader& shader, const TerrainVegetationBatch& batch) const
{
    m_Tree.DrawInstanced(shader, batch.trees, batch.treeCount);
    m_Grass.DrawInstanced(shader, batch.grass, batch.grassCount);
}
