#pragma once

#include "DMeshFormat.h"
#include <glad/glad.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

class Shader;

struct DMeshGPUSubmesh
{
    std::string name;
    std::string materialName;
    uint32_t indexOffset = 0;
    uint32_t indexCount = 0;
    glm::vec3 boundsMin{ 0.0f };
    glm::vec3 boundsMax{ 0.0f };
    int32_t nodeIndex = -1;
    glm::vec3 color{ 0.7f, 0.7f, 0.7f };
    glm::vec3 emissive{ 0.0f, 0.0f, 0.0f };
    float emissiveStrength = 0.0f;
    float roughness = 0.85f;
};

struct DMeshColliderPiece
{
    std::vector<glm::vec2> points;
    float minY = 0.0f;
    float maxY = 0.0f;
    bool blocksPlayer = true;
};

class DMeshModel
{
public:
    DMeshModel() = default;
    ~DMeshModel();

    DMeshModel(const DMeshModel&) = delete;
    DMeshModel& operator=(const DMeshModel&) = delete;
    DMeshModel(DMeshModel&& other) noexcept;
    DMeshModel& operator=(DMeshModel&& other) noexcept;

    bool IsValid() const { return m_VAO != 0 && !m_Submeshes.empty(); }
    void Upload(const DMesh::CPUAsset& cpuAsset);
    void Upload(const DMesh::CPUAsset& cpuAsset, std::vector<DMeshColliderPiece> colliderPieces);
    void Destroy();
    void Draw(const Shader& shader, bool useEmissive = true) const;
    void Draw(const Shader& shader, const std::vector<glm::mat4>& nodeTransforms,
              const glm::mat4& rootModel, bool useEmissive = true) const;
    void DrawInstanced(const Shader& shader, unsigned int offsets, size_t count) const;
    void DrawAll() const;

    bool IsAnimated() const
    {
        return m_Meta.animated || (m_Flags & DMesh::FLAG_HAS_ANIMATION) != 0 ||
               !m_AnimNodes.empty() || !m_AnimClips.empty();
    }
    const DMesh::AssetMeta& GetMeta() const { return m_Meta; }
    const std::vector<DMeshGPUSubmesh>& GetSubmeshes() const { return m_Submeshes; }
    const std::vector<DMesh::SocketMeta>& GetSockets() const { return m_Sockets; }
    const std::vector<DMesh::AnimNode>& GetAnimNodes() const { return m_AnimNodes; }
    const std::vector<DMesh::AnimClip>& GetAnimClips() const { return m_AnimClips; }
    const DMesh::AnimClip* FindAnimClip(const std::string& name) const;
    std::vector<glm::mat4> ComputeRestPoseTransforms() const;
    const std::vector<DMeshColliderPiece>& GetColliderPieces() const { return m_ColliderPieces; }
    const DMesh::SocketMeta* FindSocket(const std::string& name) const;
    glm::vec3 GetBoundsMin() const { return m_BoundsMin; }
    glm::vec3 GetBoundsMax() const { return m_BoundsMax; }
    uint32_t GetVertexCount() const { return m_VertexCount; }
    uint32_t GetIndexCount() const { return m_IndexCount; }
    uint32_t GetFlags() const { return m_Flags; }
    const std::string& GetSourcePath() const { return m_SourcePath; }

private:
    unsigned int m_VAO = 0;
    unsigned int m_VBO = 0;
    unsigned int m_EBO = 0;
    uint32_t m_VertexCount = 0;
    uint32_t m_IndexCount = 0;
    uint32_t m_Flags = 0;
    glm::vec3 m_BoundsMin{ 0.0f };
    glm::vec3 m_BoundsMax{ 0.0f };
    std::vector<DMeshColliderPiece> m_ColliderPieces;
    std::vector<DMeshGPUSubmesh> m_Submeshes;
    std::vector<DMesh::SocketMeta> m_Sockets;
    std::vector<DMesh::AnimNode> m_AnimNodes;
    std::vector<DMesh::AnimClip> m_AnimClips;
    DMesh::AssetMeta m_Meta;
    std::string m_SourcePath;

    friend class DMeshIO;
};

class DMeshIO
{
public:
    static bool SaveCPU(const DMesh::CPUAsset& asset, const std::string& dmeshPath, const std::string& xmlPath = "", std::string* outError = nullptr);
    static bool LoadCPU(const std::string& dmeshPath, DMesh::CPUAsset& outAsset, const std::string& xmlPath = "", std::string* outError = nullptr);
    static bool SaveMetaXML(const DMesh::CPUAsset& asset, const std::string& xmlPath, std::string* outError = nullptr);
    static bool LoadMetaXML(const std::string& xmlPath, DMesh::AssetMeta& outMeta, std::string* outError = nullptr);
    static std::vector<DMeshColliderPiece> BuildColliderPieces(
        const DMesh::CPUAsset& asset, const std::function<bool()>& cancelled = {});
    static std::unique_ptr<DMeshModel> UploadPreparedModel(
        const DMesh::CPUAsset& asset, std::vector<DMeshColliderPiece> colliderPieces,
        const std::string& sourcePath = "");
    static std::unique_ptr<DMeshModel> LoadModel(const std::string& dmeshPath, const std::string& xmlPath = "", std::string* outError = nullptr);
    static std::string DefaultMetaPath(const std::string& dmeshPath);
    static void RecomputeBounds(DMesh::CPUAsset& asset);
};
