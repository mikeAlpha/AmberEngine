#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace DMesh
{
    constexpr char MAGIC[4] = { 'D', 'M', 'S', 'H' };
    constexpr uint32_t VERSION = 2;
    constexpr uint32_t MIN_SUPPORTED_VERSION = 1;

    enum Flags : uint32_t
    {
        FLAG_NONE          = 0,
        FLAG_HAS_NORMALS   = 1u << 0,
        FLAG_HAS_UVS       = 1u << 1,
        FLAG_HAS_COLORS    = 1u << 2,
        FLAG_FLAT_SHADED   = 1u << 3,
        FLAG_HAS_ANIMATION = 1u << 4
    };

    enum SocketTag : uint32_t
    {
        SOCKET_GENERIC     = 0,
        SOCKET_LIGHT       = 1,
        SOCKET_SPAWN       = 2,
        SOCKET_COLLIDER    = 3,
        SOCKET_INTERACTION = 4,
        SOCKET_PATROL      = 5
    };

#pragma pack(push, 1)
    struct FileHeader
    {
        char magic[4];
        uint32_t version;
        uint32_t flags;
        uint32_t submeshCount;
        uint32_t totalVertexCount;
        uint32_t totalIndexCount;
        uint32_t socketCount;
        uint32_t vertexStride;
        float boundsMin[3];
        float boundsMax[3];
        uint32_t reserved[2];
    };

    struct FileSubmesh
    {
        char name[32];
        char materialName[32];
        uint32_t indexOffset;
        uint32_t indexCount;
        float boundsMin[3];
        float boundsMax[3];
    };

    struct FileSocket
    {
        char name[32];
        float position[3];
        float rotation[3];
        float scale[3];
        uint32_t tag;
    };

    struct PackedVertex
    {
        float px, py, pz;
        float nx, ny, nz;
        float u, v;
        float r, g, b;
    };

    struct FileAnimNode
    {
        char name[32];
        int32_t parentIndex;
        float restPosition[3];
        float restRotation[4]; // x, y, z, w
        float restScale[3];
    };

    struct FileAnimClipHeader
    {
        char name[32];
        float duration;
        float fps;
        uint32_t trackCount;
        uint32_t flags;
    };

    struct FileAnimTrackHeader
    {
        int32_t nodeIndex;
        uint32_t posKeyCount;
        uint32_t rotKeyCount;
        uint32_t scaleKeyCount;
    };

    struct FileVec3Key
    {
        float time;
        float value[3];
    };

    struct FileQuatKey
    {
        float time;
        float value[4]; // x, y, z, w
    };
#pragma pack(pop)

    static_assert(sizeof(FileHeader) == 64, "DMesh::FileHeader must be 64 bytes");
    static_assert(sizeof(FileSubmesh) == 96, "DMesh::FileSubmesh must be 96 bytes");
    static_assert(sizeof(FileSocket) == 72, "DMesh::FileSocket must be 72 bytes");
    static_assert(sizeof(PackedVertex) == 44, "DMesh::PackedVertex must be 44 bytes");
    static_assert(sizeof(FileAnimNode) == 76, "DMesh::FileAnimNode must be 76 bytes");
    static_assert(sizeof(FileAnimClipHeader) == 48, "DMesh::FileAnimClipHeader must be 48 bytes");
    static_assert(sizeof(FileAnimTrackHeader) == 16, "DMesh::FileAnimTrackHeader must be 16 bytes");
    static_assert(sizeof(FileVec3Key) == 16, "DMesh::FileVec3Key must be 16 bytes");
    static_assert(sizeof(FileQuatKey) == 20, "DMesh::FileQuatKey must be 20 bytes");

    inline void CopyFixedString(char* dst, size_t dstSize, const std::string& src)
    {
        std::memset(dst, 0, dstSize);
        if (dstSize == 0) return;
        size_t len = src.size() < (dstSize - 1) ? src.size() : (dstSize - 1);
        std::memcpy(dst, src.data(), len);
    }

    inline std::string ReadFixedString(const char* src, size_t maxLen)
    {
        size_t len = 0;
        while (len < maxLen && src[len] != '\0')
            ++len;
        return std::string(src, len);
    }

    struct MaterialMeta
    {
        std::string name;
        glm::vec3 color{ 0.7f, 0.7f, 0.7f };
        glm::vec3 emissive{ 0.0f, 0.0f, 0.0f };
        float emissiveStrength = 0.0f;
        float roughness = 0.85f;
    };

    struct SocketMeta
    {
        std::string name;
        uint32_t tag = SOCKET_GENERIC;
        glm::vec3 position{ 0.0f };
        glm::vec3 rotation{ 0.0f };
        glm::vec3 scale{ 1.0f };
    };

    struct SubmeshData
    {
        std::string name;
        std::string materialName;
        uint32_t indexOffset = 0;
        uint32_t indexCount = 0;
        glm::vec3 boundsMin{ 0.0f };
        glm::vec3 boundsMax{ 0.0f };
        int32_t nodeIndex = -1;
    };

    struct AnimNode
    {
        std::string name;
        int32_t parentIndex = -1;
        glm::vec3 restPosition{ 0.0f };
        glm::quat restRotation{ 1.0f, 0.0f, 0.0f, 0.0f };
        glm::vec3 restScale{ 1.0f };
    };

    struct AnimVec3Key
    {
        float time = 0.0f;
        glm::vec3 value{ 0.0f };
    };

    struct AnimQuatKey
    {
        float time = 0.0f;
        glm::quat value{ 1.0f, 0.0f, 0.0f, 0.0f };
    };

    struct AnimTrack
    {
        int32_t nodeIndex = -1;
        std::vector<AnimVec3Key> positionKeys;
        std::vector<AnimQuatKey> rotationKeys;
        std::vector<AnimVec3Key> scaleKeys;
    };

    struct AnimClip
    {
        std::string name;
        float duration = 0.0f;
        float fps = 30.0f;
        uint32_t flags = 0;
        std::vector<AnimTrack> tracks;
    };

    struct AssetMeta
    {
        std::string name;
        std::string meshFile;
        std::string category = "prop";
        std::string author = "dmesh_compiler";
        bool animated = false;
        std::string tag = "solid";
        bool solid = true;
        std::string collider = "aabb";
        bool mineable = false;
        int maxHits = 3;
        int oreValue = 1;
        float noiseRadius = 0.0f;
        glm::vec3 boundsMin{ 0.0f };
        glm::vec3 boundsMax{ 0.0f };
        std::vector<MaterialMeta> materials;
        std::vector<SocketMeta> sockets;
        std::vector<std::string> animationClips;
    };

    struct CPUAsset
    {
        uint32_t flags = FLAG_HAS_NORMALS | FLAG_HAS_UVS | FLAG_HAS_COLORS | FLAG_FLAT_SHADED;
        glm::vec3 boundsMin{ 0.0f };
        glm::vec3 boundsMax{ 0.0f };
        std::vector<PackedVertex> vertices;
        std::vector<uint32_t> indices;
        std::vector<SubmeshData> submeshes;
        std::vector<SocketMeta> sockets;
        std::vector<AnimNode> animNodes;
        std::vector<AnimClip> animClips;
        AssetMeta meta;

        bool IsAnimated() const
        {
            return meta.animated || (flags & FLAG_HAS_ANIMATION) != 0 || !animNodes.empty() || !animClips.empty();
        }
    };

    inline const char* SocketTagToString(uint32_t tag)
    {
        switch (tag)
        {
        case SOCKET_LIGHT:       return "light";
        case SOCKET_SPAWN:       return "spawn";
        case SOCKET_COLLIDER:    return "collider";
        case SOCKET_INTERACTION: return "interaction";
        case SOCKET_PATROL:      return "patrol";
        default:                 return "generic";
        }
    }

    inline uint32_t StringToSocketTag(const std::string& s)
    {
        if (s == "light")       return SOCKET_LIGHT;
        if (s == "spawn")       return SOCKET_SPAWN;
        if (s == "collider")    return SOCKET_COLLIDER;
        if (s == "interaction") return SOCKET_INTERACTION;
        if (s == "patrol")      return SOCKET_PATROL;
        return SOCKET_GENERIC;
    }
}
