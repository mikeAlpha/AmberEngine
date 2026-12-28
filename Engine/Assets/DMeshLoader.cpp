#include "DMeshLoader.h"
#include "XmlParser.h"
#include "Renderer/Shader.h"

#include <algorithm>
#include <cfloat>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace
{
    struct ColliderPiece
    {
        std::vector<glm::vec2> points;
        float minY = 0.0f;
        float maxY = 0.0f;
        float area = 0.0f;
        bool blocksPlayer = true;
    };

    float Cross2D(const glm::vec2& origin, const glm::vec2& a, const glm::vec2& b)
    {
        const glm::vec2 edgeA = a - origin;
        const glm::vec2 edgeB = b - origin;
        return edgeA.x * edgeB.y - edgeA.y * edgeB.x;
    }

    std::vector<glm::vec2> BuildConvexHull(std::vector<glm::vec2> points)
    {
        std::sort(points.begin(), points.end(), [](const glm::vec2& a, const glm::vec2& b) {
            return a.x < b.x || (a.x == b.x && a.y < b.y);
        });
        points.erase(std::unique(points.begin(), points.end(), [](const glm::vec2& a, const glm::vec2& b) {
            return a.x == b.x && a.y == b.y;
        }), points.end());
        if (points.size() < 3)
            return {};

        std::vector<glm::vec2> hull;
        hull.reserve(points.size() * 2);
        for (const auto& point : points)
        {
            while (hull.size() >= 2 &&
                   Cross2D(hull[hull.size() - 2], hull.back(), point) <= 1e-6f)
                hull.pop_back();
            hull.push_back(point);
        }

        const size_t lowerSize = hull.size();
        for (auto it = points.rbegin() + 1; it != points.rend(); ++it)
        {
            while (hull.size() > lowerSize &&
                   Cross2D(hull[hull.size() - 2], hull.back(), *it) <= 1e-6f)
                hull.pop_back();
            hull.push_back(*it);
        }
        hull.pop_back();
        return hull.size() >= 3 ? hull : std::vector<glm::vec2>{};
    }

    float PolygonArea(const std::vector<glm::vec2>& points)
    {
        float twiceArea = 0.0f;
        for (size_t i = 0; i < points.size(); ++i)
        {
            const glm::vec2& a = points[i];
            const glm::vec2& b = points[(i + 1) % points.size()];
            twiceArea += a.x * b.y - a.y * b.x;
        }
        return std::fabs(twiceArea) * 0.5f;
    }

    bool SamePoint(const glm::vec2& a, const glm::vec2& b)
    {
        const glm::vec2 delta = a - b;
        return glm::dot(delta, delta) <= 1e-10f;
    }

    bool ShareEdge(const ColliderPiece& a, const ColliderPiece& b)
    {
        int sharedPoints = 0;
        for (const glm::vec2& pointA : a.points)
        {
            for (const glm::vec2& pointB : b.points)
            {
                if (SamePoint(pointA, pointB))
                {
                    if (++sharedPoints >= 2)
                        return true;
                    break;
                }
            }
        }
        return false;
    }

    bool TryMerge(ColliderPiece& a, const ColliderPiece& b)
    {
        constexpr float verticalTolerance = 1e-4f;
        constexpr size_t maxHullPoints = 12;
        if (a.maxY < b.minY - verticalTolerance ||
            b.maxY < a.minY - verticalTolerance ||
            a.blocksPlayer != b.blocksPlayer ||
            !ShareEdge(a, b))
            return false;

        std::vector<glm::vec2> points = a.points;
        points.insert(points.end(), b.points.begin(), b.points.end());
        std::vector<glm::vec2> hull = BuildConvexHull(std::move(points));
        if (hull.size() < 3 || hull.size() > maxHullPoints)
            return false;

        const float hullArea = PolygonArea(hull);
        const float combinedArea = a.area + b.area;
        const float areaTolerance = std::max(1e-5f, combinedArea * 1e-4f);
        if (std::fabs(hullArea - combinedArea) > areaTolerance)
            return false;

        a.points = std::move(hull);
        a.area = hullArea;
        a.minY = std::min(a.minY, b.minY);
        a.maxY = std::max(a.maxY, b.maxY);
        return true;
    }

    std::vector<DMeshColliderPiece> BuildColliderPiecesImpl(
        const DMesh::CPUAsset& asset, const std::function<bool()>& cancelled)
    {
        std::vector<ColliderPiece> pieces;
        pieces.reserve(asset.indices.size() / 3);
        for (size_t i = 0; i + 2 < asset.indices.size(); i += 3)
        {
            if ((i % 768 == 0) && cancelled && cancelled())
                return {};
            const uint32_t ia = asset.indices[i];
            const uint32_t ib = asset.indices[i + 1];
            const uint32_t ic = asset.indices[i + 2];
            if (ia >= asset.vertices.size() || ib >= asset.vertices.size() ||
                ic >= asset.vertices.size())
                continue;

            const auto& va = asset.vertices[ia];
            const auto& vb = asset.vertices[ib];
            const auto& vc = asset.vertices[ic];
            const glm::vec3 normal = glm::cross(
                glm::vec3(vb.px - va.px, vb.py - va.py, vb.pz - va.pz),
                glm::vec3(vc.px - va.px, vc.py - va.py, vc.pz - va.pz));
            const float normalLength = glm::length(normal);
            if (!std::isfinite(normalLength) || normalLength <= 1e-8f)
                continue;

            ColliderPiece piece;
            piece.blocksPlayer = std::fabs(normal.y) / normalLength < 0.7f;
            piece.points = BuildConvexHull({
                { va.px, va.pz }, { vb.px, vb.pz }, { vc.px, vc.pz }
            });
            if (piece.points.size() < 3)
                continue;

            piece.minY = std::min({ va.py, vb.py, vc.py });
            piece.maxY = std::max({ va.py, vb.py, vc.py });
            piece.area = PolygonArea(piece.points);
            if (piece.area > 1e-8f)
                pieces.push_back(std::move(piece));
        }

        for (size_t i = 0; i < pieces.size(); ++i)
        {
            if (cancelled && cancelled())
                return {};
            bool merged = true;
            while (merged)
            {
                merged = false;
                for (size_t j = i + 1; j < pieces.size(); ++j)
                {
                    if ((j % 256 == 0) && cancelled && cancelled())
                        return {};
                    if (!TryMerge(pieces[i], pieces[j]))
                        continue;
                    pieces.erase(pieces.begin() + static_cast<std::ptrdiff_t>(j));
                    merged = true;
                    break;
                }
            }
        }

        std::vector<DMeshColliderPiece> result;
        result.reserve(pieces.size());
        for (auto& piece : pieces)
            result.push_back({ std::move(piece.points), piece.minY, piece.maxY,
                               piece.blocksPlayer });
        return result;
    }

    std::string FormatVec3(const glm::vec3& v)
    {
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(3) << v.x << ' ' << v.y << ' ' << v.z;
        return oss.str();
    }

    glm::vec3 ParseVec3(const std::string& s, const glm::vec3& fallback = glm::vec3(0.0f))
    {
        std::istringstream iss(s);
        glm::vec3 v = fallback;
        if (!(iss >> v.x >> v.y >> v.z))
            return fallback;
        return v;
    }

    std::string BaseFilename(const std::string& path)
    {
        size_t pos = path.find_last_of("/\\");
        return pos == std::string::npos ? path : path.substr(pos + 1);
    }

    std::string StripExtension(const std::string& name)
    {
        size_t dot = name.find_last_of('.');
        return dot == std::string::npos ? name : name.substr(0, dot);
    }

    bool ParseBool(const std::string& s, bool fallback)
    {
        if (s == "true" || s == "1" || s == "yes") return true;
        if (s == "false" || s == "0" || s == "no") return false;
        return fallback;
    }
}

DMeshModel::~DMeshModel()
{
    Destroy();
}

DMeshModel::DMeshModel(DMeshModel&& other) noexcept
    : m_VAO(other.m_VAO)
    , m_VBO(other.m_VBO)
    , m_EBO(other.m_EBO)
    , m_VertexCount(other.m_VertexCount)
    , m_IndexCount(other.m_IndexCount)
    , m_Flags(other.m_Flags)
    , m_BoundsMin(other.m_BoundsMin)
    , m_BoundsMax(other.m_BoundsMax)
    , m_ColliderPieces(std::move(other.m_ColliderPieces))
    , m_Submeshes(std::move(other.m_Submeshes))
    , m_Sockets(std::move(other.m_Sockets))
    , m_AnimNodes(std::move(other.m_AnimNodes))
    , m_AnimClips(std::move(other.m_AnimClips))
    , m_Meta(std::move(other.m_Meta))
    , m_SourcePath(std::move(other.m_SourcePath))
{
    other.m_VAO = 0;
    other.m_VBO = 0;
    other.m_EBO = 0;
    other.m_VertexCount = 0;
    other.m_IndexCount = 0;
}

DMeshModel& DMeshModel::operator=(DMeshModel&& other) noexcept
{
    if (this != &other)
    {
        Destroy();
        m_VAO = other.m_VAO;
        m_VBO = other.m_VBO;
        m_EBO = other.m_EBO;
        m_VertexCount = other.m_VertexCount;
        m_IndexCount = other.m_IndexCount;
        m_Flags = other.m_Flags;
        m_BoundsMin = other.m_BoundsMin;
        m_BoundsMax = other.m_BoundsMax;
        m_ColliderPieces = std::move(other.m_ColliderPieces);
        m_Submeshes = std::move(other.m_Submeshes);
        m_Sockets = std::move(other.m_Sockets);
        m_AnimNodes = std::move(other.m_AnimNodes);
        m_AnimClips = std::move(other.m_AnimClips);
        m_Meta = std::move(other.m_Meta);
        m_SourcePath = std::move(other.m_SourcePath);
        other.m_VAO = 0;
        other.m_VBO = 0;
        other.m_EBO = 0;
        other.m_VertexCount = 0;
        other.m_IndexCount = 0;
    }
    return *this;
}

void DMeshModel::Destroy()
{
    if (m_VBO) { glDeleteBuffers(1, &m_VBO); m_VBO = 0; }
    if (m_EBO) { glDeleteBuffers(1, &m_EBO); m_EBO = 0; }
    if (m_VAO) { glDeleteVertexArrays(1, &m_VAO); m_VAO = 0; }
    m_Submeshes.clear();
    m_Sockets.clear();
    m_AnimNodes.clear();
    m_AnimClips.clear();
    m_ColliderPieces.clear();
    m_VertexCount = 0;
    m_IndexCount = 0;
}

void DMeshModel::Upload(const DMesh::CPUAsset& cpuAsset)
{
    Upload(cpuAsset, DMeshIO::BuildColliderPieces(cpuAsset));
}

void DMeshModel::Upload(const DMesh::CPUAsset& cpuAsset,
                        std::vector<DMeshColliderPiece> colliderPieces)
{
    Destroy();

    m_Flags = cpuAsset.flags;
    m_BoundsMin = cpuAsset.boundsMin;
    m_BoundsMax = cpuAsset.boundsMax;
    m_ColliderPieces = std::move(colliderPieces);
    m_VertexCount = static_cast<uint32_t>(cpuAsset.vertices.size());
    m_IndexCount = static_cast<uint32_t>(cpuAsset.indices.size());
    m_Sockets = cpuAsset.sockets;
    m_AnimNodes = cpuAsset.animNodes;
    m_AnimClips = cpuAsset.animClips;
    m_Meta = cpuAsset.meta;

    // Resolve XML material info per submesh
    for (const auto& sm : cpuAsset.submeshes)
    {
        DMeshGPUSubmesh gpuSm;
        gpuSm.name = sm.name;
        gpuSm.materialName = sm.materialName;
        gpuSm.indexOffset = sm.indexOffset;
        gpuSm.indexCount = sm.indexCount;
        gpuSm.boundsMin = sm.boundsMin;
        gpuSm.boundsMax = sm.boundsMax;
        gpuSm.nodeIndex = sm.nodeIndex;

        for (const auto& mat : cpuAsset.meta.materials)
        {
            if (mat.name == sm.materialName)
            {
                gpuSm.color = mat.color;
                gpuSm.emissive = mat.emissive;
                gpuSm.emissiveStrength = mat.emissiveStrength;
                gpuSm.roughness = mat.roughness;
                break;
            }
        }
        m_Submeshes.push_back(std::move(gpuSm));
    }

    if (cpuAsset.vertices.empty() || cpuAsset.indices.empty())
        return;

    glGenVertexArrays(1, &m_VAO);
    glGenBuffers(1, &m_VBO);
    glGenBuffers(1, &m_EBO);

    glBindVertexArray(m_VAO);

    glBindBuffer(GL_ARRAY_BUFFER, m_VBO);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(cpuAsset.vertices.size() * sizeof(DMesh::PackedVertex)),
                 cpuAsset.vertices.data(),
                 GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_EBO);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(cpuAsset.indices.size() * sizeof(uint32_t)),
                 cpuAsset.indices.data(),
                 GL_STATIC_DRAW);

    const GLsizei stride = static_cast<GLsizei>(sizeof(DMesh::PackedVertex));
    // layout(location = 0) vec3 position
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(DMesh::PackedVertex, px)));
    // layout(location = 1) vec3 normal
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(DMesh::PackedVertex, nx)));
    // layout(location = 2) vec2 uv
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(DMesh::PackedVertex, u)));
    // layout(location = 3) vec3 color
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(DMesh::PackedVertex, r)));

    glBindVertexArray(0);
}

void DMeshModel::Draw(const Shader& shader, bool useEmissive) const
{
    if (!m_VAO) return;
    glBindVertexArray(m_VAO);
    for (const auto& sm : m_Submeshes)
    {
        if (useEmissive)
        {
            shader.SetVector3("uEmissive", sm.emissive * sm.emissiveStrength);
            shader.SetFloat("uRoughness", sm.roughness);
        }
        const void* offsetPtr = reinterpret_cast<const void*>(static_cast<uintptr_t>(sm.indexOffset) * sizeof(uint32_t));
        glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(sm.indexCount), GL_UNSIGNED_INT, offsetPtr);
    }
    glBindVertexArray(0);
}

void DMeshModel::Draw(const Shader& shader, const std::vector<glm::mat4>& nodeTransforms,
                      const glm::mat4& rootModel, bool useEmissive) const
{
    if (!m_VAO) return;
    glBindVertexArray(m_VAO);
    for (const auto& sm : m_Submeshes)
    {
        glm::mat4 modelMatrix = rootModel;
        if (sm.nodeIndex >= 0 && static_cast<size_t>(sm.nodeIndex) < nodeTransforms.size())
            modelMatrix = rootModel * nodeTransforms[static_cast<size_t>(sm.nodeIndex)];
        shader.SetMatrix("uModel", modelMatrix);
        if (useEmissive)
        {
            shader.SetVector3("uEmissive", sm.emissive * sm.emissiveStrength);
            shader.SetFloat("uRoughness", sm.roughness);
        }
        const void* offsetPtr = reinterpret_cast<const void*>(static_cast<uintptr_t>(sm.indexOffset) * sizeof(uint32_t));
        glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(sm.indexCount), GL_UNSIGNED_INT, offsetPtr);
    }
    glBindVertexArray(0);
}

const DMesh::AnimClip* DMeshModel::FindAnimClip(const std::string& name) const
{
    for (const auto& clip : m_AnimClips)
    {
        if (clip.name == name)
            return &clip;
    }
    return nullptr;
}

std::vector<glm::mat4> DMeshModel::ComputeRestPoseTransforms() const
{
    std::vector<glm::mat4> worldTransforms(m_AnimNodes.size(), glm::mat4(1.0f));
    for (size_t i = 0; i < m_AnimNodes.size(); ++i)
    {
        const auto& node = m_AnimNodes[i];
        glm::mat4 local = glm::translate(glm::mat4(1.0f), node.restPosition) *
                          glm::mat4_cast(glm::normalize(node.restRotation)) *
                          glm::scale(glm::mat4(1.0f), node.restScale);
        if (node.parentIndex >= 0 && static_cast<size_t>(node.parentIndex) < i)
            worldTransforms[i] = worldTransforms[static_cast<size_t>(node.parentIndex)] * local;
        else
            worldTransforms[i] = local;
    }
    return worldTransforms;
}

void DMeshModel::DrawAll() const
{
    if (!m_VAO || m_IndexCount == 0) return;
    glBindVertexArray(m_VAO);
    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(m_IndexCount), GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);
}

void DMeshModel::DrawInstanced(const Shader& shader, unsigned int offsets, size_t count) const
{
    if (!m_VAO || !offsets || count == 0) return;
    shader.SetInt("uInstanced", 1);
    glBindVertexArray(m_VAO);
    glBindBuffer(GL_ARRAY_BUFFER, offsets);
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 3, GL_FLOAT, GL_FALSE, sizeof(glm::vec3), nullptr);
    glVertexAttribDivisor(4, 1);
    for (const auto& sm : m_Submeshes)
    {
        const void* offset = reinterpret_cast<const void*>(static_cast<uintptr_t>(sm.indexOffset) * sizeof(uint32_t));
        glDrawElementsInstanced(GL_TRIANGLES, static_cast<GLsizei>(sm.indexCount),
                                GL_UNSIGNED_INT, offset, static_cast<GLsizei>(count));
    }
    glVertexAttribDivisor(4, 0);
    glDisableVertexAttribArray(4);
    glBindBuffer(GL_ARRAY_BUFFER, m_VBO);
    glVertexAttribPointer(4, 3, GL_FLOAT, GL_FALSE, sizeof(DMesh::PackedVertex), nullptr);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    shader.SetInt("uInstanced", 0);
}

const DMesh::SocketMeta* DMeshModel::FindSocket(const std::string& name) const
{
    for (const auto& s : m_Sockets)
    {
        if (s.name == name)
            return &s;
    }
    return nullptr;
}

std::string DMeshIO::DefaultMetaPath(const std::string& dmeshPath)
{
    size_t dot = dmeshPath.find_last_of('.');
    if (dot != std::string::npos)
        return dmeshPath.substr(0, dot) + ".dmeta.xml";
    return dmeshPath + ".dmeta.xml";
}

void DMeshIO::RecomputeBounds(DMesh::CPUAsset& asset)
{
    if (asset.vertices.empty())
    {
        asset.boundsMin = glm::vec3(0.0f);
        asset.boundsMax = glm::vec3(0.0f);
        return;
    }

    glm::vec3 minB(FLT_MAX);
    glm::vec3 maxB(-FLT_MAX);
    for (const auto& v : asset.vertices)
    {
        glm::vec3 p(v.px, v.py, v.pz);
        minB = glm::min(minB, p);
        maxB = glm::max(maxB, p);
    }
    asset.boundsMin = minB;
    asset.boundsMax = maxB;
    asset.meta.boundsMin = minB;
    asset.meta.boundsMax = maxB;

    for (auto& sm : asset.submeshes)
    {
        glm::vec3 sMin(FLT_MAX);
        glm::vec3 sMax(-FLT_MAX);
        bool any = false;
        uint32_t end = sm.indexOffset + sm.indexCount;
        for (uint32_t i = sm.indexOffset; i < end && i < asset.indices.size(); ++i)
        {
            uint32_t vi = asset.indices[i];
            if (vi >= asset.vertices.size()) continue;
            const auto& v = asset.vertices[vi];
            glm::vec3 p(v.px, v.py, v.pz);
            sMin = glm::min(sMin, p);
            sMax = glm::max(sMax, p);
            any = true;
        }
        sm.boundsMin = any ? sMin : glm::vec3(0.0f);
        sm.boundsMax = any ? sMax : glm::vec3(0.0f);
    }
}

bool DMeshIO::SaveMetaXML(const DMesh::CPUAsset& asset, const std::string& xmlPath, std::string* outError)
{
    XmlDocument doc;
    doc.root.tag = "DepthsAsset";
    doc.root.SetAttribute("format", "dmesh");
    doc.root.SetAttribute("version", std::to_string(DMesh::VERSION));

    auto& info = doc.root.AddChild("Info");
    info.SetAttribute("name", asset.meta.name.empty() ? StripExtension(BaseFilename(xmlPath)) : asset.meta.name);
    info.SetAttribute("mesh", asset.meta.meshFile);
    info.SetAttribute("category", asset.meta.category);
    info.SetAttribute("author", asset.meta.author);
    info.SetAttribute("animated", asset.IsAnimated() ? "true" : "false");

    auto& stats = doc.root.AddChild("Stats");
    stats.SetAttribute("vertices", std::to_string(asset.vertices.size()));
    stats.SetAttribute("triangles", std::to_string(asset.indices.size() / 3));
    stats.SetAttribute("submeshes", std::to_string(asset.submeshes.size()));
    stats.SetAttribute("sockets", std::to_string(asset.sockets.size()));
    if (asset.IsAnimated())
    {
        stats.SetAttribute("nodes", std::to_string(asset.animNodes.size()));
        stats.SetAttribute("clips", std::to_string(asset.animClips.size()));
    }

    auto& bounds = doc.root.AddChild("Bounds");
    bounds.SetAttribute("min", FormatVec3(asset.boundsMin));
    bounds.SetAttribute("max", FormatVec3(asset.boundsMax));

    auto& phys = doc.root.AddChild("Physics");
    phys.SetAttribute("solid", asset.meta.solid ? "true" : "false");
    phys.SetAttribute("collider", asset.meta.collider);
    phys.SetAttribute("tag", asset.meta.tag);

    auto& gameplay = doc.root.AddChild("Gameplay");
    gameplay.SetAttribute("mineable", asset.meta.mineable ? "true" : "false");
    gameplay.SetAttribute("maxHits", std::to_string(asset.meta.maxHits));
    gameplay.SetAttribute("oreValue", std::to_string(asset.meta.oreValue));
    std::ostringstream noiseStr;
    noiseStr << std::fixed << std::setprecision(1) << asset.meta.noiseRadius;
    gameplay.SetAttribute("noiseRadius", noiseStr.str());

    auto& mats = doc.root.AddChild("Materials");
    for (const auto& mat : asset.meta.materials)
    {
        auto& m = mats.AddChild("Material");
        m.SetAttribute("name", mat.name);
        m.SetAttribute("color", FormatVec3(mat.color));
        m.SetAttribute("emissive", FormatVec3(mat.emissive));
        std::ostringstream es, rs;
        es << std::fixed << std::setprecision(2) << mat.emissiveStrength;
        rs << std::fixed << std::setprecision(2) << mat.roughness;
        m.SetAttribute("emissiveStrength", es.str());
        m.SetAttribute("roughness", rs.str());
    }

    auto& sockets = doc.root.AddChild("Sockets");
    for (const auto& sock : asset.sockets)
    {
        auto& s = sockets.AddChild("Socket");
        s.SetAttribute("name", sock.name);
        s.SetAttribute("tag", DMesh::SocketTagToString(sock.tag));
        s.SetAttribute("pos", FormatVec3(sock.position));
        s.SetAttribute("rot", FormatVec3(sock.rotation));
        s.SetAttribute("scale", FormatVec3(sock.scale));
    }

    if (asset.IsAnimated())
    {
        auto& anims = doc.root.AddChild("Animations");
        for (const auto& clip : asset.animClips)
        {
            auto& c = anims.AddChild("Clip");
            c.SetAttribute("name", clip.name);
            std::ostringstream durStr, fpsStr;
            durStr << std::fixed << std::setprecision(3) << clip.duration;
            fpsStr << std::fixed << std::setprecision(1) << clip.fps;
            c.SetAttribute("duration", durStr.str());
            c.SetAttribute("fps", fpsStr.str());
            c.SetAttribute("tracks", std::to_string(clip.tracks.size()));
        }
    }

    return doc.SaveToFile(xmlPath, outError);
}

bool DMeshIO::LoadMetaXML(const std::string& xmlPath, DMesh::AssetMeta& outMeta, std::string* outError)
{
    XmlDocument doc;
    if (!doc.LoadFromFile(xmlPath, outError))
        return false;

    if (doc.root.tag != "DepthsAsset")
    {
        if (outError) *outError = "Unexpected XML root tag: " + doc.root.tag;
        return false;
    }

    if (const auto* info = doc.root.FindChild("Info"))
    {
        outMeta.name = info->GetAttribute("name", outMeta.name);
        outMeta.meshFile = info->GetAttribute("mesh", outMeta.meshFile);
        outMeta.category = info->GetAttribute("category", outMeta.category);
        outMeta.author = info->GetAttribute("author", outMeta.author);
        if (info->HasAttribute("animated"))
            outMeta.animated = ParseBool(info->GetAttribute("animated"), outMeta.animated);
    }

    if (const auto* anim = doc.root.FindChild("Animation"))
    {
        if (anim->HasAttribute("animated"))
            outMeta.animated = ParseBool(anim->GetAttribute("animated"), outMeta.animated);
    }

    if (const auto* bounds = doc.root.FindChild("Bounds"))
    {
        outMeta.boundsMin = ParseVec3(bounds->GetAttribute("min"), outMeta.boundsMin);
        outMeta.boundsMax = ParseVec3(bounds->GetAttribute("max"), outMeta.boundsMax);
    }

    if (const auto* phys = doc.root.FindChild("Physics"))
    {
        outMeta.solid = ParseBool(phys->GetAttribute("solid"), outMeta.solid);
        outMeta.collider = phys->GetAttribute("collider", outMeta.collider);
        outMeta.tag = phys->GetAttribute("tag", outMeta.tag);
    }

    if (const auto* gp = doc.root.FindChild("Gameplay"))
    {
        outMeta.mineable = ParseBool(gp->GetAttribute("mineable"), outMeta.mineable);
        if (gp->HasAttribute("maxHits")) outMeta.maxHits = std::stoi(gp->GetAttribute("maxHits"));
        if (gp->HasAttribute("oreValue")) outMeta.oreValue = std::stoi(gp->GetAttribute("oreValue"));
        if (gp->HasAttribute("noiseRadius")) outMeta.noiseRadius = std::stof(gp->GetAttribute("noiseRadius"));
    }

    if (const auto* mats = doc.root.FindChild("Materials"))
    {
        outMeta.materials.clear();
        for (const auto* m : mats->FindChildren("Material"))
        {
            DMesh::MaterialMeta mat;
            mat.name = m->GetAttribute("name");
            mat.color = ParseVec3(m->GetAttribute("color"), glm::vec3(0.7f));
            mat.emissive = ParseVec3(m->GetAttribute("emissive"), glm::vec3(0.0f));
            if (m->HasAttribute("emissiveStrength")) mat.emissiveStrength = std::stof(m->GetAttribute("emissiveStrength"));
            if (m->HasAttribute("roughness")) mat.roughness = std::stof(m->GetAttribute("roughness"));
            outMeta.materials.push_back(std::move(mat));
        }
    }

    if (const auto* socks = doc.root.FindChild("Sockets"))
    {
        outMeta.sockets.clear();
        for (const auto* s : socks->FindChildren("Socket"))
        {
            DMesh::SocketMeta sock;
            sock.name = s->GetAttribute("name");
            sock.tag = DMesh::StringToSocketTag(s->GetAttribute("tag"));
            sock.position = ParseVec3(s->GetAttribute("pos"));
            sock.rotation = ParseVec3(s->GetAttribute("rot"));
            sock.scale = ParseVec3(s->GetAttribute("scale"), glm::vec3(1.0f));
            outMeta.sockets.push_back(std::move(sock));
        }
    }

    if (const auto* anims = doc.root.FindChild("Animations"))
    {
        outMeta.animationClips.clear();
        for (const auto* c : anims->FindChildren("Clip"))
        {
            std::string clipName = c->GetAttribute("name");
            if (!clipName.empty())
                outMeta.animationClips.push_back(std::move(clipName));
        }
    }

    return true;
}

bool DMeshIO::SaveCPU(const DMesh::CPUAsset& assetIn, const std::string& dmeshPath, const std::string& xmlPath, std::string* outError)
{
    DMesh::CPUAsset asset = assetIn;
    if (asset.meta.meshFile.empty())
        asset.meta.meshFile = BaseFilename(dmeshPath);
    if (asset.meta.name.empty())
        asset.meta.name = StripExtension(asset.meta.meshFile);
    if (asset.submeshes.empty() && !asset.indices.empty())
    {
        DMesh::SubmeshData sm;
        sm.name = asset.meta.name;
        sm.materialName = "default";
        sm.indexOffset = 0;
        sm.indexCount = static_cast<uint32_t>(asset.indices.size());
        asset.submeshes.push_back(sm);
    }
    RecomputeBounds(asset);

    if (asset.IsAnimated())
    {
        asset.flags |= DMesh::FLAG_HAS_ANIMATION;
        asset.meta.animated = true;
    }

    std::ofstream ofs(dmeshPath, std::ios::binary);
    if (!ofs.is_open())
    {
        if (outError) *outError = "Failed to open .dmesh for writing: " + dmeshPath;
        return false;
    }

    DMesh::FileHeader header{};
    std::memcpy(header.magic, DMesh::MAGIC, 4);
    header.version = DMesh::VERSION;
    header.flags = asset.flags;
    header.submeshCount = static_cast<uint32_t>(asset.submeshes.size());
    header.totalVertexCount = static_cast<uint32_t>(asset.vertices.size());
    header.totalIndexCount = static_cast<uint32_t>(asset.indices.size());
    header.socketCount = static_cast<uint32_t>(asset.sockets.size());
    header.vertexStride = static_cast<uint32_t>(sizeof(DMesh::PackedVertex));
    header.boundsMin[0] = asset.boundsMin.x;
    header.boundsMin[1] = asset.boundsMin.y;
    header.boundsMin[2] = asset.boundsMin.z;
    header.boundsMax[0] = asset.boundsMax.x;
    header.boundsMax[1] = asset.boundsMax.y;
    header.boundsMax[2] = asset.boundsMax.z;

    ofs.write(reinterpret_cast<const char*>(&header), sizeof(header));

    for (const auto& sm : asset.submeshes)
    {
        DMesh::FileSubmesh fsm{};
        DMesh::CopyFixedString(fsm.name, sizeof(fsm.name), sm.name);
        DMesh::CopyFixedString(fsm.materialName, sizeof(fsm.materialName), sm.materialName);
        fsm.indexOffset = sm.indexOffset;
        fsm.indexCount = sm.indexCount;
        fsm.boundsMin[0] = sm.boundsMin.x; fsm.boundsMin[1] = sm.boundsMin.y; fsm.boundsMin[2] = sm.boundsMin.z;
        fsm.boundsMax[0] = sm.boundsMax.x; fsm.boundsMax[1] = sm.boundsMax.y; fsm.boundsMax[2] = sm.boundsMax.z;
        ofs.write(reinterpret_cast<const char*>(&fsm), sizeof(fsm));
    }

    for (const auto& sock : asset.sockets)
    {
        DMesh::FileSocket fsock{};
        DMesh::CopyFixedString(fsock.name, sizeof(fsock.name), sock.name);
        fsock.position[0] = sock.position.x; fsock.position[1] = sock.position.y; fsock.position[2] = sock.position.z;
        fsock.rotation[0] = sock.rotation.x; fsock.rotation[1] = sock.rotation.y; fsock.rotation[2] = sock.rotation.z;
        fsock.scale[0] = sock.scale.x; fsock.scale[1] = sock.scale.y; fsock.scale[2] = sock.scale.z;
        fsock.tag = sock.tag;
        ofs.write(reinterpret_cast<const char*>(&fsock), sizeof(fsock));
    }

    if (!asset.vertices.empty())
    {
        ofs.write(reinterpret_cast<const char*>(asset.vertices.data()),
                  static_cast<std::streamsize>(asset.vertices.size() * sizeof(DMesh::PackedVertex)));
    }
    if (!asset.indices.empty())
    {
        ofs.write(reinterpret_cast<const char*>(asset.indices.data()),
                  static_cast<std::streamsize>(asset.indices.size() * sizeof(uint32_t)));
    }

    if ((asset.flags & DMesh::FLAG_HAS_ANIMATION) != 0)
    {
        const uint32_t nodeCount = static_cast<uint32_t>(asset.animNodes.size());
        const uint32_t clipCount = static_cast<uint32_t>(asset.animClips.size());
        ofs.write(reinterpret_cast<const char*>(&nodeCount), sizeof(nodeCount));
        ofs.write(reinterpret_cast<const char*>(&clipCount), sizeof(clipCount));

        for (const auto& sm : asset.submeshes)
        {
            const int32_t nodeIdx = sm.nodeIndex;
            ofs.write(reinterpret_cast<const char*>(&nodeIdx), sizeof(nodeIdx));
        }

        for (const auto& node : asset.animNodes)
        {
            DMesh::FileAnimNode fn{};
            DMesh::CopyFixedString(fn.name, sizeof(fn.name), node.name);
            fn.parentIndex = node.parentIndex;
            fn.restPosition[0] = node.restPosition.x;
            fn.restPosition[1] = node.restPosition.y;
            fn.restPosition[2] = node.restPosition.z;
            fn.restRotation[0] = node.restRotation.x;
            fn.restRotation[1] = node.restRotation.y;
            fn.restRotation[2] = node.restRotation.z;
            fn.restRotation[3] = node.restRotation.w;
            fn.restScale[0] = node.restScale.x;
            fn.restScale[1] = node.restScale.y;
            fn.restScale[2] = node.restScale.z;
            ofs.write(reinterpret_cast<const char*>(&fn), sizeof(fn));
        }

        for (const auto& clip : asset.animClips)
        {
            DMesh::FileAnimClipHeader fch{};
            DMesh::CopyFixedString(fch.name, sizeof(fch.name), clip.name);
            fch.duration = clip.duration;
            fch.fps = clip.fps;
            fch.trackCount = static_cast<uint32_t>(clip.tracks.size());
            fch.flags = clip.flags;
            ofs.write(reinterpret_cast<const char*>(&fch), sizeof(fch));

            for (const auto& track : clip.tracks)
            {
                DMesh::FileAnimTrackHeader fth{};
                fth.nodeIndex = track.nodeIndex;
                fth.posKeyCount = static_cast<uint32_t>(track.positionKeys.size());
                fth.rotKeyCount = static_cast<uint32_t>(track.rotationKeys.size());
                fth.scaleKeyCount = static_cast<uint32_t>(track.scaleKeys.size());
                ofs.write(reinterpret_cast<const char*>(&fth), sizeof(fth));

                for (const auto& k : track.positionKeys)
                {
                    DMesh::FileVec3Key fk{ k.time, { k.value.x, k.value.y, k.value.z } };
                    ofs.write(reinterpret_cast<const char*>(&fk), sizeof(fk));
                }
                for (const auto& k : track.rotationKeys)
                {
                    DMesh::FileQuatKey fk{ k.time, { k.value.x, k.value.y, k.value.z, k.value.w } };
                    ofs.write(reinterpret_cast<const char*>(&fk), sizeof(fk));
                }
                for (const auto& k : track.scaleKeys)
                {
                    DMesh::FileVec3Key fk{ k.time, { k.value.x, k.value.y, k.value.z } };
                    ofs.write(reinterpret_cast<const char*>(&fk), sizeof(fk));
                }
            }
        }
    }

    if (!ofs.good())
    {
        if (outError) *outError = "I/O error writing .dmesh: " + dmeshPath;
        return false;
    }

    std::string finalXml = xmlPath.empty() ? DefaultMetaPath(dmeshPath) : xmlPath;
    asset.meta.sockets = asset.sockets;
    return SaveMetaXML(asset, finalXml, outError);
}

bool DMeshIO::LoadCPU(const std::string& dmeshPath, DMesh::CPUAsset& outAsset, const std::string& xmlPath, std::string* outError)
{
    std::ifstream ifs(dmeshPath, std::ios::binary);
    if (!ifs.is_open())
    {
        if (outError) *outError = "Failed to open .dmesh: " + dmeshPath;
        return false;
    }

    DMesh::FileHeader header{};
    if (!ifs.read(reinterpret_cast<char*>(&header), sizeof(header)))
    {
        if (outError) *outError = "Truncated .dmesh header: " + dmeshPath;
        return false;
    }

    if (std::memcmp(header.magic, DMesh::MAGIC, 4) != 0)
    {
        if (outError) *outError = "Invalid .dmesh magic bytes: " + dmeshPath;
        return false;
    }

    if (header.version < DMesh::MIN_SUPPORTED_VERSION || header.version > DMesh::VERSION)
    {
        if (outError) *outError = "Unsupported .dmesh version: " + std::to_string(header.version);
        return false;
    }

    if (header.vertexStride != sizeof(DMesh::PackedVertex))
    {
        if (outError) *outError = "Unexpected vertex stride in .dmesh: " + std::to_string(header.vertexStride);
        return false;
    }

    outAsset = DMesh::CPUAsset{};
    outAsset.flags = header.flags;
    outAsset.boundsMin = glm::vec3(header.boundsMin[0], header.boundsMin[1], header.boundsMin[2]);
    outAsset.boundsMax = glm::vec3(header.boundsMax[0], header.boundsMax[1], header.boundsMax[2]);
    outAsset.meta.meshFile = BaseFilename(dmeshPath);
    outAsset.meta.name = StripExtension(outAsset.meta.meshFile);
    outAsset.meta.boundsMin = outAsset.boundsMin;
    outAsset.meta.boundsMax = outAsset.boundsMax;

    outAsset.submeshes.reserve(header.submeshCount);
    for (uint32_t i = 0; i < header.submeshCount; ++i)
    {
        DMesh::FileSubmesh fsm{};
        if (!ifs.read(reinterpret_cast<char*>(&fsm), sizeof(fsm)))
        {
            if (outError) *outError = "Truncated submesh table in: " + dmeshPath;
            return false;
        }
        DMesh::SubmeshData sm;
        sm.name = DMesh::ReadFixedString(fsm.name, sizeof(fsm.name));
        sm.materialName = DMesh::ReadFixedString(fsm.materialName, sizeof(fsm.materialName));
        sm.indexOffset = fsm.indexOffset;
        sm.indexCount = fsm.indexCount;
        sm.boundsMin = glm::vec3(fsm.boundsMin[0], fsm.boundsMin[1], fsm.boundsMin[2]);
        sm.boundsMax = glm::vec3(fsm.boundsMax[0], fsm.boundsMax[1], fsm.boundsMax[2]);
        outAsset.submeshes.push_back(std::move(sm));
    }

    outAsset.sockets.reserve(header.socketCount);
    for (uint32_t i = 0; i < header.socketCount; ++i)
    {
        DMesh::FileSocket fsock{};
        if (!ifs.read(reinterpret_cast<char*>(&fsock), sizeof(fsock)))
        {
            if (outError) *outError = "Truncated socket table in: " + dmeshPath;
            return false;
        }
        DMesh::SocketMeta sock;
        sock.name = DMesh::ReadFixedString(fsock.name, sizeof(fsock.name));
        sock.position = glm::vec3(fsock.position[0], fsock.position[1], fsock.position[2]);
        sock.rotation = glm::vec3(fsock.rotation[0], fsock.rotation[1], fsock.rotation[2]);
        sock.scale = glm::vec3(fsock.scale[0], fsock.scale[1], fsock.scale[2]);
        sock.tag = fsock.tag;
        outAsset.sockets.push_back(std::move(sock));
    }

    outAsset.vertices.resize(header.totalVertexCount);
    if (header.totalVertexCount > 0)
    {
        if (!ifs.read(reinterpret_cast<char*>(outAsset.vertices.data()),
                      static_cast<std::streamsize>(header.totalVertexCount * sizeof(DMesh::PackedVertex))))
        {
            if (outError) *outError = "Truncated vertex buffer in: " + dmeshPath;
            return false;
        }
    }

    outAsset.indices.resize(header.totalIndexCount);
    if (header.totalIndexCount > 0)
    {
        if (!ifs.read(reinterpret_cast<char*>(outAsset.indices.data()),
                      static_cast<std::streamsize>(header.totalIndexCount * sizeof(uint32_t))))
        {
            if (outError) *outError = "Truncated index buffer in: " + dmeshPath;
            return false;
        }
    }

    // Validate index bounds
    for (uint32_t idx : outAsset.indices)
    {
        if (idx >= header.totalVertexCount)
        {
            if (outError) *outError = "Out-of-range vertex index in: " + dmeshPath;
            return false;
        }
    }

    if ((header.flags & DMesh::FLAG_HAS_ANIMATION) != 0)
    {
        outAsset.meta.animated = true;
        uint32_t nodeCount = 0;
        uint32_t clipCount = 0;
        if (!ifs.read(reinterpret_cast<char*>(&nodeCount), sizeof(nodeCount)) ||
            !ifs.read(reinterpret_cast<char*>(&clipCount), sizeof(clipCount)))
        {
            if (outError) *outError = "Truncated animation header in: " + dmeshPath;
            return false;
        }

        for (auto& sm : outAsset.submeshes)
        {
            int32_t nodeIdx = -1;
            if (!ifs.read(reinterpret_cast<char*>(&nodeIdx), sizeof(nodeIdx)))
            {
                if (outError) *outError = "Truncated submesh node table in: " + dmeshPath;
                return false;
            }
            sm.nodeIndex = nodeIdx;
        }

        outAsset.animNodes.reserve(nodeCount);
        for (uint32_t i = 0; i < nodeCount; ++i)
        {
            DMesh::FileAnimNode fn{};
            if (!ifs.read(reinterpret_cast<char*>(&fn), sizeof(fn)))
            {
                if (outError) *outError = "Truncated animation node table in: " + dmeshPath;
                return false;
            }
            DMesh::AnimNode node;
            node.name = DMesh::ReadFixedString(fn.name, sizeof(fn.name));
            node.parentIndex = fn.parentIndex;
            node.restPosition = glm::vec3(fn.restPosition[0], fn.restPosition[1], fn.restPosition[2]);
            node.restRotation = glm::quat(fn.restRotation[3], fn.restRotation[0], fn.restRotation[1], fn.restRotation[2]);
            node.restScale = glm::vec3(fn.restScale[0], fn.restScale[1], fn.restScale[2]);
            outAsset.animNodes.push_back(std::move(node));
        }

        outAsset.animClips.reserve(clipCount);
        for (uint32_t c = 0; c < clipCount; ++c)
        {
            DMesh::FileAnimClipHeader fch{};
            if (!ifs.read(reinterpret_cast<char*>(&fch), sizeof(fch)))
            {
                if (outError) *outError = "Truncated animation clip header in: " + dmeshPath;
                return false;
            }
            DMesh::AnimClip clip;
            clip.name = DMesh::ReadFixedString(fch.name, sizeof(fch.name));
            clip.duration = fch.duration;
            clip.fps = fch.fps;
            clip.flags = fch.flags;
            clip.tracks.reserve(fch.trackCount);

            for (uint32_t t = 0; t < fch.trackCount; ++t)
            {
                DMesh::FileAnimTrackHeader fth{};
                if (!ifs.read(reinterpret_cast<char*>(&fth), sizeof(fth)))
                {
                    if (outError) *outError = "Truncated animation track header in: " + dmeshPath;
                    return false;
                }
                DMesh::AnimTrack track;
                track.nodeIndex = fth.nodeIndex;
                track.positionKeys.resize(fth.posKeyCount);
                for (uint32_t k = 0; k < fth.posKeyCount; ++k)
                {
                    DMesh::FileVec3Key fk{};
                    if (!ifs.read(reinterpret_cast<char*>(&fk), sizeof(fk)))
                    {
                        if (outError) *outError = "Truncated position keyframe in: " + dmeshPath;
                        return false;
                    }
                    track.positionKeys[k] = { fk.time, glm::vec3(fk.value[0], fk.value[1], fk.value[2]) };
                }

                track.rotationKeys.resize(fth.rotKeyCount);
                for (uint32_t k = 0; k < fth.rotKeyCount; ++k)
                {
                    DMesh::FileQuatKey fk{};
                    if (!ifs.read(reinterpret_cast<char*>(&fk), sizeof(fk)))
                    {
                        if (outError) *outError = "Truncated rotation keyframe in: " + dmeshPath;
                        return false;
                    }
                    track.rotationKeys[k] = { fk.time, glm::quat(fk.value[3], fk.value[0], fk.value[1], fk.value[2]) };
                }

                track.scaleKeys.resize(fth.scaleKeyCount);
                for (uint32_t k = 0; k < fth.scaleKeyCount; ++k)
                {
                    DMesh::FileVec3Key fk{};
                    if (!ifs.read(reinterpret_cast<char*>(&fk), sizeof(fk)))
                    {
                        if (outError) *outError = "Truncated scale keyframe in: " + dmeshPath;
                        return false;
                    }
                    track.scaleKeys[k] = { fk.time, glm::vec3(fk.value[0], fk.value[1], fk.value[2]) };
                }
                clip.tracks.push_back(std::move(track));
            }
            outAsset.animClips.push_back(std::move(clip));
        }
    }

    // Load optional sidecar XML metadata
    std::string finalXml = xmlPath.empty() ? DefaultMetaPath(dmeshPath) : xmlPath;
    std::ifstream xmlCheck(finalXml);
    if (xmlCheck.is_open())
    {
        xmlCheck.close();
        std::string xmlErr;
        if (!LoadMetaXML(finalXml, outAsset.meta, &xmlErr))
        {
            std::cerr << "[DMeshIO] Warning: failed to parse metadata XML (" << finalXml << "): " << xmlErr << "\n";
        }
    }

    return true;
}

std::vector<DMeshColliderPiece> DMeshIO::BuildColliderPieces(
    const DMesh::CPUAsset& asset, const std::function<bool()>& cancelled)
{
    return BuildColliderPiecesImpl(asset, cancelled);
}

std::unique_ptr<DMeshModel> DMeshIO::UploadPreparedModel(
    const DMesh::CPUAsset& asset, std::vector<DMeshColliderPiece> colliderPieces,
    const std::string& sourcePath)
{
    auto model = std::make_unique<DMeshModel>();
    model->m_SourcePath = sourcePath;
    model->Upload(asset, std::move(colliderPieces));
    return model;
}

std::unique_ptr<DMeshModel> DMeshIO::LoadModel(const std::string& dmeshPath, const std::string& xmlPath, std::string* outError)
{
    DMesh::CPUAsset cpu;
    if (!LoadCPU(dmeshPath, cpu, xmlPath, outError))
        return nullptr;

    auto model = std::make_unique<DMeshModel>();
    model->m_SourcePath = dmeshPath;
    model->Upload(cpu);
    return model;
}
