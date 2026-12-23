#include "MineLevel.h"

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace
{
    constexpr float PI = 3.14159265359f;

    float HashFloat(uint32_t x)
    {
        x ^= x >> 16;
        x *= 0x7feb352du;
        x ^= x >> 15;
        x *= 0x846ca68bu;
        x ^= x >> 16;
        return static_cast<float>(x & 0xFFFFu) / 65535.0f;
    }

    struct MeshBuilder
    {
        DMesh::CPUAsset asset;
        uint32_t seed = 1337;

        void SetMaterial(const std::string& name, const glm::vec3& color,
                         const glm::vec3& emissive = glm::vec3(0.0f),
                         float emissiveStrength = 0.0f, float roughness = 0.85f)
        {
            for (auto& m : asset.meta.materials)
            {
                if (m.name == name)
                {
                    m.color = color;
                    m.emissive = emissive;
                    m.emissiveStrength = emissiveStrength;
                    m.roughness = roughness;
                    return;
                }
            }
            DMesh::MaterialMeta m;
            m.name = name;
            m.color = color;
            m.emissive = emissive;
            m.emissiveStrength = emissiveStrength;
            m.roughness = roughness;
            asset.meta.materials.push_back(m);
        }

        uint32_t BeginSubmesh(const std::string& name, const std::string& materialName)
        {
            DMesh::SubmeshData sm;
            sm.name = name;
            sm.materialName = materialName;
            sm.indexOffset = static_cast<uint32_t>(asset.indices.size());
            sm.indexCount = 0;
            asset.submeshes.push_back(sm);
            return static_cast<uint32_t>(asset.submeshes.size() - 1);
        }

        void EndSubmesh(uint32_t smIndex)
        {
            auto& sm = asset.submeshes[smIndex];
            sm.indexCount = static_cast<uint32_t>(asset.indices.size()) - sm.indexOffset;
        }

        void AddSocket(const std::string& name, uint32_t tag, const glm::vec3& pos,
                       const glm::vec3& rot = glm::vec3(0.0f), const glm::vec3& scale = glm::vec3(1.0f))
        {
            DMesh::SocketMeta s;
            s.name = name;
            s.tag = tag;
            s.position = pos;
            s.rotation = rot;
            s.scale = scale;
            asset.sockets.push_back(s);
        }

        void AddTri(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c,
                    const glm::vec3& baseColor, float jitter = 0.06f,
                    const glm::vec2& uvA = { 0, 0 }, const glm::vec2& uvB = { 1, 0 }, const glm::vec2& uvC = { 0.5f, 1 })
        {
            glm::vec3 n = glm::cross(b - a, c - a);
            float len = glm::length(n);
            if (len < 1e-6f) return;
            n /= len;

            float j = (HashFloat(seed++) - 0.5f) * 2.0f * jitter;
            glm::vec3 col = glm::clamp(baseColor + glm::vec3(j), glm::vec3(0.0f), glm::vec3(1.0f));

            uint32_t base = static_cast<uint32_t>(asset.vertices.size());
            asset.vertices.push_back({ a.x, a.y, a.z, n.x, n.y, n.z, uvA.x, uvA.y, col.r, col.g, col.b });
            asset.vertices.push_back({ b.x, b.y, b.z, n.x, n.y, n.z, uvB.x, uvB.y, col.r, col.g, col.b });
            asset.vertices.push_back({ c.x, c.y, c.z, n.x, n.y, n.z, uvC.x, uvC.y, col.r, col.g, col.b });
            asset.indices.push_back(base + 0);
            asset.indices.push_back(base + 1);
            asset.indices.push_back(base + 2);
        }

        void AddQuad(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec3& d,
                     const glm::vec3& color, float jitter = 0.06f)
        {
            AddTri(a, b, c, color, jitter, { 0, 0 }, { 1, 0 }, { 1, 1 });
            AddTri(a, c, d, color, jitter, { 0, 0 }, { 1, 1 }, { 0, 1 });
        }

        void AddBox(const glm::mat4& xform, const glm::vec3& halfExtents, const glm::vec3& color, float jitter = 0.05f)
        {
            auto T = [&](float x, float y, float z) {
                return glm::vec3(xform * glm::vec4(x * halfExtents.x, y * halfExtents.y, z * halfExtents.z, 1.0f));
            };
            glm::vec3 p000 = T(-1, -1, -1), p100 = T(1, -1, -1), p110 = T(1, 1, -1), p010 = T(-1, 1, -1);
            glm::vec3 p001 = T(-1, -1, 1),  p101 = T(1, -1, 1),  p111 = T(1, 1, 1),  p011 = T(-1, 1, 1);

            AddQuad(p001, p101, p111, p011, color, jitter); // +Z
            AddQuad(p100, p000, p010, p110, color, jitter); // -Z
            AddQuad(p101, p100, p110, p111, color, jitter); // +X
            AddQuad(p000, p001, p011, p010, color, jitter); // -X
            AddQuad(p011, p111, p110, p010, color, jitter); // +Y
            AddQuad(p000, p100, p101, p001, color, jitter); // -Y
        }

        void AddBoxSimple(const glm::vec3& center, const glm::vec3& halfExtents, const glm::vec3& color, float jitter = 0.05f)
        {
            AddBox(glm::translate(glm::mat4(1.0f), center), halfExtents, color, jitter);
        }

        void AddCylinder(const glm::mat4& xform, float rBottom, float rTop, float height, int segs,
                         const glm::vec3& color, float jitter = 0.05f)
        {
            float halfH = height * 0.5f;
            for (int i = 0; i < segs; ++i)
            {
                float a0 = (2.0f * PI * i) / segs;
                float a1 = (2.0f * PI * (i + 1)) / segs;
                glm::vec3 b0 = glm::vec3(xform * glm::vec4(std::cos(a0) * rBottom, -halfH, std::sin(a0) * rBottom, 1.0f));
                glm::vec3 b1 = glm::vec3(xform * glm::vec4(std::cos(a1) * rBottom, -halfH, std::sin(a1) * rBottom, 1.0f));
                glm::vec3 t1 = glm::vec3(xform * glm::vec4(std::cos(a1) * rTop,     halfH, std::sin(a1) * rTop, 1.0f));
                glm::vec3 t0 = glm::vec3(xform * glm::vec4(std::cos(a0) * rTop,     halfH, std::sin(a0) * rTop, 1.0f));
                AddQuad(b0, b1, t1, t0, color, jitter);

                glm::vec3 tc = glm::vec3(xform * glm::vec4(0.0f, halfH, 0.0f, 1.0f));
                glm::vec3 bc = glm::vec3(xform * glm::vec4(0.0f, -halfH, 0.0f, 1.0f));
                if (rTop > 0.001f) AddTri(t0, t1, tc, color, jitter);
                if (rBottom > 0.001f) AddTri(b1, b0, bc, color, jitter);
            }
        }

        void AddLowPolyRock(const glm::mat4& xform, const glm::vec3& radii, const glm::vec3& color, float noiseAmt = 0.22f, int rings = 3, int segs = 7)
        {
            std::vector<std::vector<glm::vec3>> grid(rings + 1, std::vector<glm::vec3>(segs));
            for (int r = 0; r <= rings; ++r)
            {
                float v = static_cast<float>(r) / static_cast<float>(rings);
                float phi = (v - 0.5f) * PI;
                float cp = std::cos(phi);
                float sp = std::sin(phi);
                for (int s = 0; s < segs; ++s)
                {
                    float theta = (2.0f * PI * s) / segs;
                    float n = 1.0f;
                    if (r > 0 && r < rings)
                        n += (HashFloat(seed++) - 0.5f) * 2.0f * noiseAmt;
                    glm::vec3 p(cp * std::cos(theta) * radii.x * n,
                                sp * radii.y * (r == 0 ? 0.85f : n),
                                cp * std::sin(theta) * radii.z * n);
                    grid[r][s] = glm::vec3(xform * glm::vec4(p, 1.0f));
                }
            }
            for (int r = 0; r < rings; ++r)
            {
                for (int s = 0; s < segs; ++s)
                {
                    int sn = (s + 1) % segs;
                    glm::vec3 p00 = grid[r][s];
                    glm::vec3 p10 = grid[r][sn];
                    glm::vec3 p11 = grid[r + 1][sn];
                    glm::vec3 p01 = grid[r + 1][s];
                    if (r == 0)
                        AddTri(p00, p11, p01, color, 0.055f);
                    else if (r == rings - 1)
                        AddTri(p00, p10, p01, color, 0.055f);
                    else
                        AddQuad(p00, p10, p11, p01, color, 0.055f);
                }
            }
        }

        void AddCrystalSpike(const glm::mat4& xform, float baseRadius, float height, int sides, const glm::vec3& color)
        {
            glm::vec3 tip = glm::vec3(xform * glm::vec4(0.0f, height, 0.0f, 1.0f));
            glm::vec3 baseC = glm::vec3(xform * glm::vec4(0.0f, 0.0f, 0.0f, 1.0f));
            for (int i = 0; i < sides; ++i)
            {
                float a0 = (2.0f * PI * i) / sides;
                float a1 = (2.0f * PI * (i + 1)) / sides;
                glm::vec3 b0 = glm::vec3(xform * glm::vec4(std::cos(a0) * baseRadius, 0.0f, std::sin(a0) * baseRadius, 1.0f));
                glm::vec3 b1 = glm::vec3(xform * glm::vec4(std::cos(a1) * baseRadius, 0.0f, std::sin(a1) * baseRadius, 1.0f));
                glm::vec3 m0 = glm::vec3(xform * glm::vec4(std::cos(a0) * baseRadius * 0.72f, height * 0.62f, std::sin(a0) * baseRadius * 0.72f, 1.0f));
                glm::vec3 m1 = glm::vec3(xform * glm::vec4(std::cos(a1) * baseRadius * 0.72f, height * 0.62f, std::sin(a1) * baseRadius * 0.72f, 1.0f));
                AddQuad(b0, b1, m1, m0, color, 0.06f);
                AddTri(m0, m1, tip, color * 1.08f, 0.05f);
                AddTri(b1, b0, baseC, color * 0.7f, 0.04f);
            }
        }
    };

    bool SaveAsset(MeshBuilder& mb, std::vector<SceneAssetData>& outAssets, const std::string& name,
                   const std::string& category, bool solid, const std::string& tag,
                   bool mineable = false, int maxHits = 3, int oreValue = 1, float noiseRadius = 0.0f)
    {
        mb.asset.meta.name = name;
        mb.asset.meta.meshFile = name + ".dmesh";
        mb.asset.meta.category = category;
        mb.asset.meta.author = "TheDepths";
        mb.asset.meta.solid = solid;
        mb.asset.meta.collider = "aabb";
        mb.asset.meta.tag = tag;
        mb.asset.meta.mineable = mineable;
        mb.asset.meta.maxHits = maxHits;
        mb.asset.meta.oreValue = oreValue;
        mb.asset.meta.noiseRadius = noiseRadius;

        outAssets.push_back({ name + ".dmesh", std::move(mb.asset) });
        return true;
    }

    // ---------------------------------------------------------
    // Procedural Low-Poly THE DEPTHS Asset Generators
    // ---------------------------------------------------------

    bool GenOreVein(std::vector<SceneAssetData>& outAssets, const std::string& name,
                    const glm::vec3& crystalColor, const glm::vec3& emissiveColor, float emissiveStrength,
                    int oreValue, int maxHits, float noiseRadius, uint32_t seed)
    {
        MeshBuilder mb;
        mb.seed = seed;
        mb.SetMaterial("dark_rock", { 0.19f, 0.19f, 0.22f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.94f);
        mb.SetMaterial(name + "_crystal", crystalColor, emissiveColor, emissiveStrength, 0.22f);

        auto s0 = mb.BeginSubmesh("rock_outcrop", "dark_rock");
        mb.AddLowPolyRock(glm::translate(glm::mat4(1.0f), { 0.0f, 0.50f, 0.0f }), { 0.72f, 0.62f, 0.64f }, { 0.20f, 0.20f, 0.23f }, 0.24f, 4, 7);
        mb.AddLowPolyRock(glm::translate(glm::mat4(1.0f), { -0.45f, 0.26f, 0.25f }), { 0.36f, 0.32f, 0.34f }, { 0.17f, 0.17f, 0.20f }, 0.25f, 3, 6);
        mb.AddLowPolyRock(glm::translate(glm::mat4(1.0f), { 0.48f, 0.22f, -0.22f }), { 0.34f, 0.28f, 0.32f }, { 0.22f, 0.21f, 0.24f }, 0.25f, 3, 6);
        mb.EndSubmesh(s0);

        auto s1 = mb.BeginSubmesh("ore_crystals", name + "_crystal");
        auto place = [&](glm::vec3 pos, glm::vec3 rotDeg, float rad, float h) {
            glm::mat4 m(1.0f);
            m = glm::translate(m, pos);
            m = glm::rotate(m, glm::radians(rotDeg.x), { 1, 0, 0 });
            m = glm::rotate(m, glm::radians(rotDeg.y), { 0, 1, 0 });
            m = glm::rotate(m, glm::radians(rotDeg.z), { 0, 0, 1 });
            mb.AddCrystalSpike(m, rad, h, 5, crystalColor);
        };
        place({ 0.16f, 0.72f, 0.24f }, { 32, 15, -18 }, 0.14f, 0.52f);
        place({ -0.22f, 0.62f, 0.28f }, { 40, -25, 22 }, 0.12f, 0.44f);
        place({ 0.02f, 0.45f, 0.46f }, { 68, 8, 5 }, 0.13f, 0.40f);
        place({ -0.38f, 0.46f, -0.18f }, { -32, 30, 38 }, 0.11f, 0.38f);
        place({ 0.36f, 0.52f, -0.25f }, { -38, -20, -28 }, 0.12f, 0.42f);
        place({ 0.05f, 0.88f, -0.05f }, { -12, 0, 14 }, 0.11f, 0.36f);
        mb.EndSubmesh(s1);

        mb.AddSocket("hit_spark", DMesh::SOCKET_INTERACTION, { 0.0f, 0.68f, 0.52f });
        mb.AddSocket("ore_glow", DMesh::SOCKET_LIGHT, { 0.0f, 0.85f, 0.25f });
        return SaveAsset(mb, outAssets, name, "mineable", true, "ore", true, maxHits, oreValue, noiseRadius);
    }

    bool GenSupportPillar(std::vector<SceneAssetData>& outAssets)
    {
        MeshBuilder mb;
        mb.seed = 404;
        mb.SetMaterial("timber", { 0.30f, 0.20f, 0.12f }, { 0, 0, 0 }, 0.0f, 0.90f);
        mb.SetMaterial("iron_band", { 0.22f, 0.22f, 0.24f }, { 0, 0, 0 }, 0.0f, 0.55f);

        auto s0 = mb.BeginSubmesh("timber_frame", "timber");
        // Left & right vertical beams (inner span 5.1m)
        mb.AddBoxSimple({ -2.55f, 2.0f, 0.0f }, { 0.18f, 2.05f, 0.18f }, { 0.31f, 0.20f, 0.12f });
        mb.AddBoxSimple({  2.55f, 2.0f, 0.0f }, { 0.18f, 2.05f, 0.18f }, { 0.29f, 0.19f, 0.11f });
        // Cross beam overhead
        mb.AddBoxSimple({ 0.0f, 3.88f, 0.0f }, { 2.75f, 0.18f, 0.19f }, { 0.28f, 0.18f, 0.11f });
        // Diagonal knee braces
        glm::mat4 bl = glm::rotate(glm::translate(glm::mat4(1.0f), { -2.05f, 3.35f, 0.0f }), glm::radians(-45.0f), { 0, 0, 1 });
        glm::mat4 br = glm::rotate(glm::translate(glm::mat4(1.0f), {  2.05f, 3.35f, 0.0f }), glm::radians( 45.0f), { 0, 0, 1 });
        mb.AddBox(bl, { 0.65f, 0.11f, 0.13f }, { 0.30f, 0.20f, 0.12f });
        mb.AddBox(br, { 0.65f, 0.11f, 0.13f }, { 0.30f, 0.20f, 0.12f });
        mb.EndSubmesh(s0);

        auto s1 = mb.BeginSubmesh("brackets", "iron_band");
        mb.AddBoxSimple({ -2.55f, 3.72f, 0.0f }, { 0.21f, 0.08f, 0.21f }, { 0.22f, 0.22f, 0.25f });
        mb.AddBoxSimple({  2.55f, 3.72f, 0.0f }, { 0.21f, 0.08f, 0.21f }, { 0.22f, 0.22f, 0.25f });
        mb.EndSubmesh(s1);

        mb.AddSocket("lamp_hook", DMesh::SOCKET_LIGHT, { 0.0f, 3.70f, 0.0f });
        return SaveAsset(mb, outAssets, "support_pillar", "architecture", false, "support");
    }

    bool GenCeilingLamp(std::vector<SceneAssetData>& outAssets)
    {
        MeshBuilder mb;
        mb.seed = 777;
        mb.SetMaterial("rusted_iron", { 0.20f, 0.17f, 0.16f }, { 0, 0, 0 }, 0.0f, 0.72f);
        mb.SetMaterial("warm_bulb", { 1.0f, 0.85f, 0.55f }, { 1.0f, 0.70f, 0.30f }, 1.9f, 0.15f);

        auto s0 = mb.BeginSubmesh("lamp_housing", "rusted_iron");
        mb.AddCylinder(glm::translate(glm::mat4(1.0f), { 0.0f, -0.28f, 0.0f }), 0.025f, 0.025f, 0.56f, 6, { 0.16f, 0.15f, 0.15f }, 0.02f);
        mb.AddCylinder(glm::translate(glm::mat4(1.0f), { 0.0f, -0.60f, 0.0f }), 0.26f, 0.09f, 0.16f, 6, { 0.24f, 0.19f, 0.16f }, 0.03f);
        mb.AddBoxSimple({ 0.0f, -0.78f, 0.0f }, { 0.11f, 0.02f, 0.11f }, { 0.18f, 0.16f, 0.15f }, 0.02f);
        mb.EndSubmesh(s0);

        auto s1 = mb.BeginSubmesh("lamp_bulb", "warm_bulb");
        mb.AddLowPolyRock(glm::translate(glm::mat4(1.0f), { 0.0f, -0.71f, 0.0f }), { 0.095f, 0.11f, 0.095f }, { 1.0f, 0.86f, 0.56f }, 0.04f, 3, 6);
        mb.EndSubmesh(s1);

        mb.AddSocket("light_origin", DMesh::SOCKET_LIGHT, { 0.0f, -0.76f, 0.0f });
        return SaveAsset(mb, outAssets, "ceiling_lamp", "prop", false, "lamp");
    }

    bool GenPickaxe(std::vector<SceneAssetData>& outAssets)
    {
        MeshBuilder mb;
        mb.seed = 2026;
        mb.SetMaterial("ash_wood", { 0.44f, 0.28f, 0.15f }, { 0, 0, 0 }, 0.0f, 0.82f);
        mb.SetMaterial("grip_wrap", { 0.18f, 0.15f, 0.14f }, { 0, 0, 0 }, 0.0f, 0.95f);
        mb.SetMaterial("forged_steel", { 0.58f, 0.62f, 0.68f }, { 0, 0, 0 }, 0.0f, 0.30f);

        auto s0 = mb.BeginSubmesh("handle", "ash_wood");
        mb.AddCylinder(glm::translate(glm::mat4(1.0f), { 0.0f, 0.35f, 0.0f }), 0.027f, 0.023f, 0.82f, 6, { 0.44f, 0.28f, 0.15f }, 0.04f);
        mb.EndSubmesh(s0);

        auto s1 = mb.BeginSubmesh("grip", "grip_wrap");
        mb.AddCylinder(glm::translate(glm::mat4(1.0f), { 0.0f, 0.10f, 0.0f }), 0.031f, 0.031f, 0.24f, 6, { 0.16f, 0.14f, 0.14f }, 0.03f);
        mb.EndSubmesh(s1);

        auto s2 = mb.BeginSubmesh("steel_head", "forged_steel");
        mb.AddBoxSimple({ 0.0f, 0.72f, 0.0f }, { 0.048f, 0.052f, 0.068f }, { 0.45f, 0.48f, 0.54f }, 0.04f);
        // Pointed forward pick
        glm::mat4 fwd = glm::rotate(glm::translate(glm::mat4(1.0f), { 0.0f, 0.71f, -0.05f }), glm::radians(-98.0f), { 1, 0, 0 });
        mb.AddCrystalSpike(fwd, 0.042f, 0.36f, 4, { 0.66f, 0.70f, 0.76f });
        // Rear chisel wedge
        glm::mat4 bck = glm::rotate(glm::translate(glm::mat4(1.0f), { 0.0f, 0.72f, 0.05f }), glm::radians(92.0f), { 1, 0, 0 });
        mb.AddCrystalSpike(bck, 0.038f, 0.20f, 4, { 0.52f, 0.56f, 0.62f });
        mb.EndSubmesh(s2);

        mb.AddSocket("impact_tip", DMesh::SOCKET_INTERACTION, { 0.0f, 0.66f, -0.40f });
        return SaveAsset(mb, outAssets, "pickaxe_2", "viewmodel", false, "weapon");
    }

    bool GenElevatorCage(std::vector<SceneAssetData>& outAssets)
    {
        MeshBuilder mb;
        mb.seed = 909;
        mb.SetMaterial("industrial_steel", { 0.30f, 0.32f, 0.34f }, { 0, 0, 0 }, 0.0f, 0.55f);
        mb.SetMaterial("hazard_yellow", { 0.85f, 0.62f, 0.14f }, { 0.55f, 0.38f, 0.06f }, 0.25f, 0.50f);
        mb.SetMaterial("beacon_green", { 0.20f, 0.95f, 0.45f }, { 0.15f, 0.95f, 0.42f }, 1.6f, 0.20f);

        auto s0 = mb.BeginSubmesh("cage_frame", "industrial_steel");
        // Floor platform (3.6m x 3.6m)
        mb.AddBoxSimple({ 0.0f, 0.08f, 0.0f }, { 1.85f, 0.10f, 1.85f }, { 0.24f, 0.25f, 0.28f }, 0.03f);
        // Ceiling roof
        mb.AddBoxSimple({ 0.0f, 3.62f, 0.0f }, { 1.85f, 0.12f, 1.85f }, { 0.22f, 0.24f, 0.27f }, 0.03f);
        // Corner pillars
        mb.AddBoxSimple({ -1.72f, 1.85f, -1.72f }, { 0.12f, 1.75f, 0.12f }, { 0.32f, 0.34f, 0.36f });
        mb.AddBoxSimple({  1.72f, 1.85f, -1.72f }, { 0.12f, 1.75f, 0.12f }, { 0.32f, 0.34f, 0.36f });
        mb.AddBoxSimple({ -1.72f, 1.85f,  1.72f }, { 0.12f, 1.75f, 0.12f }, { 0.32f, 0.34f, 0.36f });
        mb.AddBoxSimple({  1.72f, 1.85f,  1.72f }, { 0.12f, 1.75f, 0.12f }, { 0.32f, 0.34f, 0.36f });
        // Back wall lower kickplate & bars
        mb.AddBoxSimple({ 0.0f, 0.65f, -1.76f }, { 1.72f, 0.55f, 0.06f }, { 0.26f, 0.27f, 0.30f });
        for (int i = -2; i <= 2; ++i)
            mb.AddBoxSimple({ i * 0.55f, 2.15f, -1.76f }, { 0.045f, 1.45f, 0.045f }, { 0.36f, 0.38f, 0.40f });
        // Side lower walls & vertical bars
        mb.AddBoxSimple({ -1.76f, 0.65f, 0.0f }, { 0.06f, 0.55f, 1.72f }, { 0.26f, 0.27f, 0.30f });
        mb.AddBoxSimple({  1.76f, 0.65f, 0.0f }, { 0.06f, 0.55f, 1.72f }, { 0.26f, 0.27f, 0.30f });
        for (int i = -2; i <= 2; ++i)
        {
            mb.AddBoxSimple({ -1.76f, 2.15f, i * 0.55f }, { 0.045f, 1.45f, 0.045f }, { 0.36f, 0.38f, 0.40f });
            mb.AddBoxSimple({  1.76f, 2.15f, i * 0.55f }, { 0.045f, 1.45f, 0.045f }, { 0.36f, 0.38f, 0.40f });
        }
        // Overhead cable
        mb.AddCylinder(glm::translate(glm::mat4(1.0f), { 0.0f, 6.8f, 0.0f }), 0.055f, 0.055f, 6.4f, 6, { 0.16f, 0.16f, 0.18f }, 0.02f);
        // Control console inside
        mb.AddBoxSimple({ 1.25f, 1.15f, 1.05f }, { 0.22f, 0.55f, 0.18f }, { 0.24f, 0.25f, 0.28f });
        mb.EndSubmesh(s0);

        auto s1 = mb.BeginSubmesh("hazard_stripes", "hazard_yellow");
        mb.AddBoxSimple({ 0.0f, 0.19f, 1.78f }, { 1.75f, 0.07f, 0.09f }, { 0.88f, 0.64f, 0.14f }, 0.03f);
        mb.AddBoxSimple({ 0.0f, 3.45f, 1.78f }, { 1.75f, 0.09f, 0.09f }, { 0.88f, 0.64f, 0.14f }, 0.03f);
        mb.EndSubmesh(s1);

        auto s2 = mb.BeginSubmesh("call_beacon", "beacon_green");
        mb.AddBoxSimple({ 1.25f, 1.62f, 1.20f }, { 0.09f, 0.09f, 0.06f }, { 0.22f, 0.96f, 0.48f }, 0.02f);
        mb.AddBoxSimple({ 0.0f, 3.40f, 0.0f }, { 0.24f, 0.08f, 0.24f }, { 0.88f, 0.82f, 0.65f }, 0.02f);
        mb.EndSubmesh(s2);

        mb.AddSocket("elevator_lever", DMesh::SOCKET_INTERACTION, { 1.25f, 1.45f, 1.25f });
        mb.AddSocket("elevator_light", DMesh::SOCKET_LIGHT, { 0.0f, 3.25f, 0.0f });
        mb.AddSocket("door_mount", DMesh::SOCKET_INTERACTION, { 0.0f, 0.20f, 1.76f });
        return SaveAsset(mb, outAssets, "elevator_cage", "extraction", false, "elevator");
    }

    bool GenElevatorDoor(std::vector<SceneAssetData>& outAssets)
    {
        MeshBuilder mb;
        mb.seed = 910;
        mb.SetMaterial("gate_steel", { 0.28f, 0.26f, 0.24f }, { 0, 0, 0 }, 0.0f, 0.60f);

        auto s0 = mb.BeginSubmesh("gate_bars", "gate_steel");
        mb.AddBoxSimple({ 0.0f, 0.15f, 0.0f }, { 1.60f, 0.12f, 0.06f }, { 0.28f, 0.26f, 0.24f });
        mb.AddBoxSimple({ 0.0f, 3.10f, 0.0f }, { 1.60f, 0.12f, 0.06f }, { 0.28f, 0.26f, 0.24f });
        mb.AddBoxSimple({ 0.0f, 1.62f, 0.0f }, { 1.60f, 0.09f, 0.055f }, { 0.30f, 0.28f, 0.26f });
        for (int i = -5; i <= 5; ++i)
            mb.AddBoxSimple({ i * 0.29f, 1.62f, 0.0f }, { 0.035f, 1.50f, 0.035f }, { 0.32f, 0.30f, 0.28f });
        mb.EndSubmesh(s0);

        return SaveAsset(mb, outAssets, "elevator_door", "extraction", true, "elevator_door");
    }

    bool GenCrate(std::vector<SceneAssetData>& outAssets)
    {
        MeshBuilder mb;
        mb.seed = 555;
        mb.SetMaterial("crate_wood", { 0.38f, 0.26f, 0.14f }, { 0, 0, 0 }, 0.0f, 0.88f);
        mb.SetMaterial("crate_trim", { 0.24f, 0.17f, 0.10f }, { 0, 0, 0 }, 0.0f, 0.92f);

        auto s0 = mb.BeginSubmesh("body", "crate_wood");
        mb.AddBoxSimple({ 0.0f, 0.45f, 0.0f }, { 0.44f, 0.44f, 0.44f }, { 0.38f, 0.26f, 0.14f }, 0.05f);
        mb.EndSubmesh(s0);

        auto s1 = mb.BeginSubmesh("trim", "crate_trim");
        mb.AddBoxSimple({ 0.0f, 0.86f, 0.0f }, { 0.48f, 0.05f, 0.48f }, { 0.24f, 0.17f, 0.10f }, 0.03f);
        mb.AddBoxSimple({ 0.0f, 0.05f, 0.0f }, { 0.48f, 0.05f, 0.48f }, { 0.24f, 0.17f, 0.10f }, 0.03f);
        mb.EndSubmesh(s1);

        return SaveAsset(mb, outAssets, "mine_crate", "prop", true, "prop");
    }

    bool GenStalagmite(std::vector<SceneAssetData>& outAssets)
    {
        MeshBuilder mb;
        mb.seed = 666;
        mb.SetMaterial("wet_stone", { 0.18f, 0.19f, 0.22f }, { 0, 0, 0 }, 0.0f, 0.85f);

        auto s0 = mb.BeginSubmesh("stalagmites", "wet_stone");
        mb.AddCrystalSpike(glm::translate(glm::mat4(1.0f), { 0.0f, 0.0f, 0.0f }), 0.34f, 1.45f, 6, { 0.19f, 0.20f, 0.23f });
        mb.AddCrystalSpike(glm::rotate(glm::translate(glm::mat4(1.0f), { 0.32f, 0.0f, 0.14f }), glm::radians(-12.0f), { 0, 0, 1 }), 0.22f, 0.92f, 5, { 0.17f, 0.18f, 0.21f });
        mb.AddCrystalSpike(glm::rotate(glm::translate(glm::mat4(1.0f), { -0.26f, 0.0f, -0.18f }), glm::radians(10.0f), { 1, 0, 0 }), 0.20f, 0.78f, 5, { 0.16f, 0.17f, 0.20f });
        mb.EndSubmesh(s0);

        return SaveAsset(mb, outAssets, "stalagmite", "prop", true, "rock");
    }

    bool GenCreature(std::vector<SceneAssetData>& outAssets)
    {
        MeshBuilder mb;
        mb.seed = 616;
        mb.SetMaterial("chitin_flesh", { 0.14f, 0.11f, 0.13f }, { 0, 0, 0 }, 0.0f, 0.65f);
        mb.SetMaterial("pale_bone", { 0.56f, 0.52f, 0.46f }, { 0, 0, 0 }, 0.0f, 0.78f);
        mb.SetMaterial("hunter_eyes", { 1.0f, 0.16f, 0.10f }, { 1.0f, 0.14f, 0.08f }, 3.2f, 0.10f);

        auto s0 = mb.BeginSubmesh("body", "chitin_flesh");
        // Hunched gaunt torso
        glm::mat4 torso = glm::rotate(glm::translate(glm::mat4(1.0f), { 0.0f, 1.55f, 0.08f }), glm::radians(22.0f), { 1, 0, 0 });
        mb.AddLowPolyRock(torso, { 0.42f, 0.62f, 0.30f }, { 0.15f, 0.12f, 0.14f }, 0.18f, 4, 6);
        // Pelvis
        mb.AddLowPolyRock(glm::translate(glm::mat4(1.0f), { 0.0f, 1.02f, -0.05f }), { 0.28f, 0.20f, 0.22f }, { 0.12f, 0.10f, 0.12f }, 0.14f, 3, 6);
        // Head (elongated forward-leaning skull)
        glm::mat4 head = glm::rotate(glm::translate(glm::mat4(1.0f), { 0.0f, 2.25f, 0.38f }), glm::radians(16.0f), { 1, 0, 0 });
        mb.AddLowPolyRock(head, { 0.25f, 0.28f, 0.32f }, { 0.18f, 0.14f, 0.15f }, 0.15f, 3, 6);
        // Long reverse-joint legs
        auto limb = [&](glm::vec3 pos, glm::vec3 rotDeg, float r1, float r2, float h) {
            glm::mat4 m(1.0f);
            m = glm::translate(m, pos);
            m = glm::rotate(m, glm::radians(rotDeg.x), { 1, 0, 0 });
            m = glm::rotate(m, glm::radians(rotDeg.y), { 0, 1, 0 });
            m = glm::rotate(m, glm::radians(rotDeg.z), { 0, 0, 1 });
            mb.AddCylinder(m, r1, r2, h, 5, { 0.13f, 0.10f, 0.12f }, 0.04f);
        };
        limb({ -0.24f, 0.72f, -0.02f }, { -18, 0, 6 }, 0.08f, 0.11f, 0.72f);
        limb({ -0.26f, 0.32f, -0.10f }, {  16, 0, -4 }, 0.06f, 0.085f, 0.68f);
        limb({  0.24f, 0.72f, -0.02f }, { -18, 0, -6 }, 0.08f, 0.11f, 0.72f);
        limb({  0.26f, 0.32f, -0.10f }, {  16, 0, 4 }, 0.06f, 0.085f, 0.68f);
        // Unnaturally long hanging clawed arms
        limb({ -0.52f, 1.48f, 0.16f }, { 14, 0, 16 }, 0.065f, 0.095f, 0.88f);
        limb({ -0.60f, 0.88f, 0.32f }, { -22, 0, -8 }, 0.045f, 0.07f, 0.76f);
        limb({  0.52f, 1.48f, 0.16f }, { 14, 0, -16 }, 0.065f, 0.095f, 0.88f);
        limb({  0.60f, 0.88f, 0.32f }, { -22, 0, 8 }, 0.045f, 0.07f, 0.76f);
        mb.EndSubmesh(s0);

        auto s1 = mb.BeginSubmesh("spines_and_claws", "pale_bone");
        // Dorsal spine ridges
        for (int i = 0; i < 4; ++i)
        {
            float y = 1.40f + i * 0.21f;
            float z = -0.18f + i * 0.08f;
            glm::mat4 m = glm::rotate(glm::translate(glm::mat4(1.0f), { 0.0f, y, z }), glm::radians(-52.0f), { 1, 0, 0 });
            mb.AddCrystalSpike(m, 0.06f, 0.28f - i * 0.02f, 4, { 0.56f, 0.52f, 0.46f });
        }
        // Horns / crown
        mb.AddCrystalSpike(glm::rotate(glm::translate(glm::mat4(1.0f), { -0.15f, 2.46f, 0.30f }), glm::radians(-38.0f), { 1, 0, 0.5f }), 0.05f, 0.36f, 4, { 0.52f, 0.48f, 0.42f });
        mb.AddCrystalSpike(glm::rotate(glm::translate(glm::mat4(1.0f), {  0.15f, 2.46f, 0.30f }), glm::radians(-38.0f), { 1, 0, -0.5f }), 0.05f, 0.36f, 4, { 0.52f, 0.48f, 0.42f });
        // Hand claws
        for (int side : { -1, 1 })
        {
            for (int c = -1; c <= 1; ++c)
            {
                glm::mat4 m = glm::rotate(glm::translate(glm::mat4(1.0f), { side * 0.58f + c * 0.04f, 0.54f, 0.48f }), glm::radians(135.0f), { 1, 0, 0 });
                mb.AddCrystalSpike(m, 0.022f, 0.24f, 3, { 0.62f, 0.58f, 0.52f });
            }
        }
        mb.EndSubmesh(s1);

        auto s2 = mb.BeginSubmesh("eyes", "hunter_eyes");
        mb.AddLowPolyRock(glm::translate(glm::mat4(1.0f), { -0.10f, 2.30f, 0.66f }), { 0.048f, 0.036f, 0.035f }, { 1.0f, 0.16f, 0.10f }, 0.02f, 2, 5);
        mb.AddLowPolyRock(glm::translate(glm::mat4(1.0f), {  0.10f, 2.30f, 0.66f }), { 0.048f, 0.036f, 0.035f }, { 1.0f, 0.16f, 0.10f }, 0.02f, 2, 5);
        mb.EndSubmesh(s2);

        mb.AddSocket("head_eyes", DMesh::SOCKET_LIGHT, { 0.0f, 2.30f, 0.68f });
        mb.AddSocket("audio_mouth", DMesh::SOCKET_INTERACTION, { 0.0f, 2.10f, 0.55f });
        return SaveAsset(mb, outAssets, "creature", "entity", true, "creature");
    }

    bool GenMineRailSegment(std::vector<SceneAssetData>& outAssets)
    {
        MeshBuilder mb;
        mb.seed = 313;
        mb.SetMaterial("rail_steel", { 0.36f, 0.38f, 0.42f }, { 0, 0, 0 }, 0.0f, 0.45f);
        mb.SetMaterial("sleeper_wood", { 0.25f, 0.17f, 0.11f }, { 0, 0, 0 }, 0.0f, 0.92f);

        auto s0 = mb.BeginSubmesh("rails", "rail_steel");
        mb.AddBoxSimple({ -0.62f, 0.09f, 0.0f }, { 0.055f, 0.055f, 3.0f }, { 0.38f, 0.40f, 0.44f }, 0.02f);
        mb.AddBoxSimple({  0.62f, 0.09f, 0.0f }, { 0.055f, 0.055f, 3.0f }, { 0.38f, 0.40f, 0.44f }, 0.02f);
        mb.EndSubmesh(s0);

        auto s1 = mb.BeginSubmesh("sleepers", "sleeper_wood");
        for (int i = 0; i < 6; ++i)
        {
            float z = -2.5f + i * 1.0f;
            mb.AddBoxSimple({ 0.0f, 0.03f, z }, { 0.85f, 0.035f, 0.10f }, { 0.26f, 0.18f, 0.11f }, 0.04f);
        }
        mb.EndSubmesh(s1);

        return SaveAsset(mb, outAssets, "mine_rail", "architecture", false, "rail");
    }

    bool GenTunnelTile(std::vector<SceneAssetData>& outAssets)
    {
        // Reusable 6x6m rocky floor + vaulted ceiling shell for round-trip showcase & modular kit
        MeshBuilder mb;
        mb.seed = 101;
        mb.SetMaterial("mine_floor", { 0.16f, 0.15f, 0.17f }, { 0, 0, 0 }, 0.0f, 0.95f);
        mb.SetMaterial("mine_wall", { 0.21f, 0.19f, 0.20f }, { 0, 0, 0 }, 0.0f, 0.92f);

        auto s0 = mb.BeginSubmesh("floor", "mine_floor");
        const int n = 4;
        const float cell = 6.0f / n;
        for (int x = 0; x < n; ++x)
        {
            for (int z = 0; z < n; ++z)
            {
                float x0 = -3.0f + x * cell, x1 = x0 + cell;
                float z0 = -3.0f + z * cell, z1 = z0 + cell;
                mb.AddQuad({ x0, 0, z1 }, { x1, 0, z1 }, { x1, 0, z0 }, { x0, 0, z0 }, { 0.16f, 0.15f, 0.17f }, 0.035f);
            }
        }
        mb.EndSubmesh(s0);

        auto s1 = mb.BeginSubmesh("walls_and_roof", "mine_wall");
        // Rough low-poly side walls along Z
        for (int z = 0; z < 4; ++z)
        {
            float z0 = -3.0f + z * 1.5f;
            float z1 = z0 + 1.5f;
            float jL0 = (HashFloat(mb.seed++) - 0.5f) * 0.25f;
            float jL1 = (HashFloat(mb.seed++) - 0.5f) * 0.25f;
            float jR0 = (HashFloat(mb.seed++) - 0.5f) * 0.25f;
            float jR1 = (HashFloat(mb.seed++) - 0.5f) * 0.25f;
            // Left wall (+X facing)
            mb.AddQuad({ -2.85f + jL0, 0.0f, z0 }, { -2.85f + jL1, 0.0f, z1 },
                       { -2.65f + jL1, 4.1f, z1 }, { -2.65f + jL0, 4.1f, z0 }, { 0.20f, 0.18f, 0.20f }, 0.05f);
            // Right wall (-X facing)
            mb.AddQuad({ 2.85f + jR1, 0.0f, z1 }, { 2.85f + jR0, 0.0f, z0 },
                       { 2.65f + jR0, 4.1f, z0 }, { 2.65f + jR1, 4.1f, z1 }, { 0.20f, 0.18f, 0.20f }, 0.05f);
            // Ceiling
            mb.AddQuad({ -2.7f, 4.1f, z0 }, { -2.7f, 4.1f, z1 },
                       {  2.7f, 4.1f, z1 }, {  2.7f, 4.1f, z0 }, { 0.14f, 0.13f, 0.15f }, 0.04f);
        }
        mb.EndSubmesh(s1);

        mb.AddSocket("lamp_mount", DMesh::SOCKET_LIGHT, { 0.0f, 3.95f, 0.0f });
        mb.AddSocket("patrol_center", DMesh::SOCKET_PATROL, { 0.0f, 0.0f, 0.0f });
        return SaveAsset(mb, outAssets, "tunnel_straight", "architecture", false, "tunnel");
    }

}

bool MineLevel::BuildAssets(std::vector<SceneAssetData>& outAssets, std::string*)
{
    outAssets.clear();
    bool ok = true;
    ok &= GenOreVein(outAssets, "ore_vein_gold", { 0.96f, 0.72f, 0.18f }, { 0.92f, 0.62f, 0.10f }, 0.85f, 1, 3, 24.0f, 1001);
    ok &= GenOreVein(outAssets, "ore_vein_crystal", { 0.25f, 0.92f, 0.96f }, { 0.18f, 0.80f, 0.98f }, 1.25f, 2, 4, 34.0f, 2002);
    ok &= GenSupportPillar(outAssets);
    ok &= GenCeilingLamp(outAssets);
    ok &= GenPickaxe(outAssets);
    ok &= GenElevatorCage(outAssets);
    ok &= GenElevatorDoor(outAssets);
    ok &= GenCrate(outAssets);
    ok &= GenStalagmite(outAssets);
    ok &= GenCreature(outAssets);
    ok &= GenMineRailSegment(outAssets);
    ok &= GenTunnelTile(outAssets);
    return ok;
}
