#include "Assets/DMeshFormat.h"
#include "Assets/DMeshLoader.h"

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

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

    bool SaveAsset(MeshBuilder& mb, const fs::path& outDir, const std::string& name,
                   const std::string& category, bool solid, const std::string& tag,
                   bool mineable = false, int maxHits = 3, int oreValue = 1, float noiseRadius = 0.0f)
    {
        mb.asset.meta.name = name;
        mb.asset.meta.meshFile = name + ".dmesh";
        mb.asset.meta.category = category;
        mb.asset.meta.author = "dmesh_compiler";
        mb.asset.meta.solid = solid;
        mb.asset.meta.collider = "aabb";
        mb.asset.meta.tag = tag;
        mb.asset.meta.mineable = mineable;
        mb.asset.meta.maxHits = maxHits;
        mb.asset.meta.oreValue = oreValue;
        mb.asset.meta.noiseRadius = noiseRadius;

        std::string err;
        fs::path dmeshPath = outDir / (name + ".dmesh");
        if (!DMeshIO::SaveCPU(mb.asset, dmeshPath.string(), "", &err))
        {
            std::cerr << "[Error] " << err << "\n";
            return false;
        }
        std::cout << "[Generated] " << dmeshPath.string()
                  << " (" << mb.asset.vertices.size() << " verts, "
                  << mb.asset.indices.size() / 3 << " tris, "
                  << mb.asset.submeshes.size() << " submeshes, "
                  << mb.asset.sockets.size() << " sockets)\n";
        return true;
    }

    // ---------------------------------------------------------
    // Procedural Low-Poly THE DEPTHS Asset Generators
    // ---------------------------------------------------------

    bool GenOreVein(const fs::path& outDir, const std::string& name,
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
        return SaveAsset(mb, outDir, name, "mineable", true, "ore", true, maxHits, oreValue, noiseRadius);
    }

    bool GenSupportPillar(const fs::path& outDir)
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
        return SaveAsset(mb, outDir, "support_pillar", "architecture", false, "support");
    }

    bool GenCeilingLamp(const fs::path& outDir)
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
        return SaveAsset(mb, outDir, "ceiling_lamp", "prop", false, "lamp");
    }

    bool GenPickaxe(const fs::path& outDir)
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
        return SaveAsset(mb, outDir, "pickaxe", "viewmodel", false, "weapon");
    }

    bool GenElevatorCage(const fs::path& outDir)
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
        return SaveAsset(mb, outDir, "elevator_cage", "extraction", false, "elevator");
    }

    bool GenElevatorDoor(const fs::path& outDir)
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

        return SaveAsset(mb, outDir, "elevator_door", "extraction", true, "elevator_door");
    }

    bool GenCrate(const fs::path& outDir)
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

        return SaveAsset(mb, outDir, "mine_crate", "prop", true, "prop");
    }

    bool GenStalagmite(const fs::path& outDir)
    {
        MeshBuilder mb;
        mb.seed = 666;
        mb.SetMaterial("wet_stone", { 0.18f, 0.19f, 0.22f }, { 0, 0, 0 }, 0.0f, 0.85f);

        auto s0 = mb.BeginSubmesh("stalagmites", "wet_stone");
        mb.AddCrystalSpike(glm::translate(glm::mat4(1.0f), { 0.0f, 0.0f, 0.0f }), 0.34f, 1.45f, 6, { 0.19f, 0.20f, 0.23f });
        mb.AddCrystalSpike(glm::rotate(glm::translate(glm::mat4(1.0f), { 0.32f, 0.0f, 0.14f }), glm::radians(-12.0f), { 0, 0, 1 }), 0.22f, 0.92f, 5, { 0.17f, 0.18f, 0.21f });
        mb.AddCrystalSpike(glm::rotate(glm::translate(glm::mat4(1.0f), { -0.26f, 0.0f, -0.18f }), glm::radians(10.0f), { 1, 0, 0 }), 0.20f, 0.78f, 5, { 0.16f, 0.17f, 0.20f });
        mb.EndSubmesh(s0);

        return SaveAsset(mb, outDir, "stalagmite", "prop", true, "rock");
    }

    bool GenCreature(const fs::path& outDir)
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
        return SaveAsset(mb, outDir, "creature", "entity", true, "creature");
    }

    bool GenMineRailSegment(const fs::path& outDir)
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

        return SaveAsset(mb, outDir, "mine_rail", "architecture", false, "rail");
    }

    bool GenTunnelTile(const fs::path& outDir)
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
        return SaveAsset(mb, outDir, "tunnel_straight", "architecture", false, "tunnel");
    }

    // ---------------------------------------------------------
    // Dependency-free Wavefront OBJ converter
    // ---------------------------------------------------------
    bool ConvertOBJ(const std::string& inputPath, const std::string& outputPath, const std::string& category)
    {
        if (fs::path(inputPath).extension() != ".obj")
        {
            std::cerr << "[Error] Only Wavefront .obj conversion is supported.\n";
            return false;
        }

        std::ifstream in(inputPath);
        if (!in)
        {
            std::cerr << "[Error] Cannot open " << inputPath << "\n";
            return false;
        }

        std::vector<glm::vec3> positions;
        std::vector<glm::vec3> normals;
        std::vector<glm::vec2> uvs;
        DMesh::CPUAsset cpu;
        cpu.flags = DMesh::FLAG_HAS_NORMALS | DMesh::FLAG_HAS_UVS | DMesh::FLAG_HAS_COLORS | DMesh::FLAG_FLAT_SHADED;
        cpu.meta.category = category;
        cpu.meta.author = "dmesh_compiler";
        cpu.meta.name = fs::path(outputPath).stem().string();
        cpu.meta.meshFile = fs::path(outputPath).filename().string();

        DMesh::SubmeshData submesh;
        submesh.name = "default";
        submesh.materialName = "default";
        submesh.indexOffset = 0;

        std::string line;
        while (std::getline(in, line))
        {
            std::istringstream iss(line);
            std::string keyword;
            iss >> keyword;
            if (keyword == "v")
            {
                glm::vec3 p;
                iss >> p.x >> p.y >> p.z;
                positions.push_back(p);
            }
            else if (keyword == "vn")
            {
                glm::vec3 n;
                iss >> n.x >> n.y >> n.z;
                normals.push_back(n);
            }
            else if (keyword == "vt")
            {
                glm::vec2 uv;
                iss >> uv.x >> uv.y;
                uvs.push_back(uv);
            }
            else if (keyword == "f")
            {
                std::vector<std::array<uint32_t, 3>> face;
                std::string token;
                while (iss >> token)
                {
                    uint32_t vi = 0, ti = 0, ni = 0;
                    std::array<std::string, 3> parts;
                    size_t start = 0;
                    for (int p = 0; p < 3; ++p)
                    {
                        size_t slash = token.find('/', start);
                        parts[p] = token.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
                        if (slash == std::string::npos) break;
                        start = slash + 1;
                    }

                    if (!parts[0].empty()) vi = static_cast<uint32_t>(std::stoi(parts[0]) - 1);
                    if (!parts[1].empty()) ti = static_cast<uint32_t>(std::stoi(parts[1]) - 1);
                    if (!parts[2].empty()) ni = static_cast<uint32_t>(std::stoi(parts[2]) - 1);
                    face.push_back({ vi, ti, ni });
                }

                for (size_t i = 1; i + 1 < face.size(); ++i)
                {
                    const std::array<uint32_t, 3> triangle[] = { face[0], face[i], face[i + 1] };
                    for (const auto& corner : triangle)
                    {
                        DMesh::PackedVertex vertex{};
                        if (corner[0] < positions.size())
                        {
                            vertex.px = positions[corner[0]].x;
                            vertex.py = positions[corner[0]].y;
                            vertex.pz = positions[corner[0]].z;
                        }
                        if (corner[1] < uvs.size())
                        {
                            vertex.u = uvs[corner[1]].x;
                            vertex.v = uvs[corner[1]].y;
                        }
                        if (corner[2] < normals.size())
                        {
                            vertex.nx = normals[corner[2]].x;
                            vertex.ny = normals[corner[2]].y;
                            vertex.nz = normals[corner[2]].z;
                        }
                        else
                        {
                            vertex.ny = 1.0f;
                        }
                        vertex.r = 0.7f;
                        vertex.g = 0.7f;
                        vertex.b = 0.7f;
                        cpu.indices.push_back(static_cast<uint32_t>(cpu.vertices.size()));
                        cpu.vertices.push_back(vertex);
                    }
                }
            }
        }

        submesh.indexCount = static_cast<uint32_t>(cpu.indices.size());
        cpu.submeshes.push_back(submesh);
        DMesh::MaterialMeta material;
        material.name = "default";
        cpu.meta.materials.push_back(material);

        std::string err;
        if (!DMeshIO::SaveCPU(cpu, outputPath, "", &err))
        {
            std::cerr << "[Error] " << err << "\n";
            return false;
        }
        std::cout << "[Converted] " << inputPath << " -> " << outputPath
                  << " (" << cpu.vertices.size() << " verts, "
                  << cpu.indices.size() / 3 << " tris)\n";
        return true;
    }

    bool InspectAsset(const std::string& dmeshPath)
    {
        DMesh::CPUAsset cpu;
        std::string err;
        if (!DMeshIO::LoadCPU(dmeshPath, cpu, "", &err))
        {
            std::cerr << "[Error] " << err << "\n";
            return false;
        }

        auto fileSize = fs::file_size(dmeshPath);
        std::cout << "=== .dmesh Asset Report ===\n";
        std::cout << "File       : " << dmeshPath << " (" << fileSize << " bytes)\n";
        std::cout << "Name       : " << cpu.meta.name << " | Category: " << cpu.meta.category << " | Author: " << cpu.meta.author << "\n";
        std::cout << "Flags      : 0x" << std::hex << cpu.flags << std::dec << "\n";
        std::cout << "Geometry   : " << cpu.vertices.size() << " verts, " << cpu.indices.size() / 3 << " tris\n";
        std::cout << std::fixed << std::setprecision(3);
        std::cout << "Bounds Min : (" << cpu.boundsMin.x << ", " << cpu.boundsMin.y << ", " << cpu.boundsMin.z << ")\n";
        std::cout << "Bounds Max : (" << cpu.boundsMax.x << ", " << cpu.boundsMax.y << ", " << cpu.boundsMax.z << ")\n";
        std::cout << "Physics    : solid=" << (cpu.meta.solid ? "true" : "false") << " tag=" << cpu.meta.tag << "\n";
        std::cout << "Gameplay   : mineable=" << (cpu.meta.mineable ? "true" : "false")
                  << " maxHits=" << cpu.meta.maxHits
                  << " oreValue=" << cpu.meta.oreValue
                  << " noiseRadius=" << cpu.meta.noiseRadius << "\n";

        std::cout << "Submeshes  (" << cpu.submeshes.size() << "):\n";
        for (const auto& sm : cpu.submeshes)
            std::cout << "  - " << sm.name << " [mat=" << sm.materialName << ", offset=" << sm.indexOffset << ", tris=" << sm.indexCount / 3 << "]\n";

        std::cout << "Materials  (" << cpu.meta.materials.size() << "):\n";
        for (const auto& m : cpu.meta.materials)
            std::cout << "  - " << m.name << " col=(" << m.color.r << "," << m.color.g << "," << m.color.b << ") emissive=" << m.emissiveStrength << "\n";

        std::cout << "Sockets    (" << cpu.sockets.size() << "):\n";
        for (const auto& s : cpu.sockets)
            std::cout << "  - " << s.name << " [" << DMesh::SocketTagToString(s.tag) << "] pos=(" << s.position.x << "," << s.position.y << "," << s.position.z << ")\n";

        return true;
    }

    bool VerifyRoundTrip(const std::string& dmeshPath)
    {
        DMesh::CPUAsset cpu;
        std::string err;
        if (!DMeshIO::LoadCPU(dmeshPath, cpu, "", &err))
        {
            std::cerr << "[FAIL] Load failed for " << dmeshPath << ": " << err << "\n";
            return false;
        }

        fs::path tmpDir = fs::temp_directory_path() / "dmesh_roundtrip_test";
        fs::create_directories(tmpDir);
        fs::path tmpMesh = tmpDir / "tmp_rt.dmesh";
        fs::path tmpXml = tmpDir / "tmp_rt.dmeta.xml";

        if (!DMeshIO::SaveCPU(cpu, tmpMesh.string(), tmpXml.string(), &err))
        {
            std::cerr << "[FAIL] Re-save failed: " << err << "\n";
            return false;
        }

        auto readBytes = [](const fs::path& p) {
            std::ifstream ifs(p, std::ios::binary);
            return std::vector<char>((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        };

        auto origBytes = readBytes(dmeshPath);
        auto rtBytes = readBytes(tmpMesh);

        bool exact = (origBytes == rtBytes);
        fs::remove_all(tmpDir);

        if (!exact)
        {
            std::cerr << "[FAIL] Byte mismatch on round-trip for " << dmeshPath
                      << " (orig=" << origBytes.size() << ", rt=" << rtBytes.size() << ")\n";
            return false;
        }

        std::cout << "[PASS] Round-trip verified byte-for-byte: " << dmeshPath
                  << " (" << origBytes.size() << " bytes, "
                  << cpu.vertices.size() << " verts, "
                  << cpu.indices.size() / 3 << " tris)\n";
        return true;
    }

    bool DumpToObj(const std::string& dmeshPath, const std::string& objPath)
    {
        DMesh::CPUAsset cpu;
        std::string err;
        if (!DMeshIO::LoadCPU(dmeshPath, cpu, "", &err))
        {
            std::cerr << "[Error] " << err << "\n";
            return false;
        }
        std::ofstream ofs(objPath);
        if (!ofs.is_open())
        {
            std::cerr << "[Error] Cannot open output OBJ: " << objPath << "\n";
            return false;
        }
        ofs << "# Exported from " << dmeshPath << " via dmesh_compiler\n";
        for (const auto& v : cpu.vertices)
            ofs << "v " << v.px << ' ' << v.py << ' ' << v.pz << ' ' << v.r << ' ' << v.g << ' ' << v.b << "\n";
        for (const auto& v : cpu.vertices)
            ofs << "vn " << v.nx << ' ' << v.ny << ' ' << v.nz << "\n";
        for (const auto& sm : cpu.submeshes)
        {
            ofs << "o " << sm.name << "\n";
            for (uint32_t i = sm.indexOffset; i + 2 < sm.indexOffset + sm.indexCount; i += 3)
            {
                uint32_t a = cpu.indices[i] + 1;
                uint32_t b = cpu.indices[i + 1] + 1;
                uint32_t c = cpu.indices[i + 2] + 1;
                ofs << "f " << a << "//" << a << ' ' << b << "//" << b << ' ' << c << "//" << c << "\n";
            }
        }
        std::cout << "[Dumped OBJ] " << objPath << "\n";
        return true;
    }

    void PrintUsage()
    {
        std::cout << "THE DEPTHS .dmesh Asset Compiler & Verifier (v" << DMesh::VERSION << ")\n"
                  << "Usage:\n"
                  << "  dmesh_compiler --generate-depths <out_dir>\n"
                  << "  dmesh_compiler --convert <input.obj> <out.dmesh> [category]\n"
                  << "  dmesh_compiler --inspect <file.dmesh>\n"
                  << "  dmesh_compiler --verify <file.dmesh>\n"
                  << "  dmesh_compiler --verify-dir <dir>\n"
                  << "  dmesh_compiler --dump-obj <file.dmesh> <out.obj>\n";
    }
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        PrintUsage();
        return 1;
    }

    std::string cmd = argv[1];
    if (cmd == "--generate-depths" && argc >= 3)
    {
        fs::path outDir = argv[2];
        fs::create_directories(outDir);
        bool ok = true;
        ok &= GenOreVein(outDir, "ore_vein_gold", { 0.96f, 0.72f, 0.18f }, { 0.92f, 0.62f, 0.10f }, 0.85f, 1, 3, 24.0f, 1001);
        ok &= GenOreVein(outDir, "ore_vein_crystal", { 0.25f, 0.92f, 0.96f }, { 0.18f, 0.80f, 0.98f }, 1.25f, 2, 4, 34.0f, 2002);
        ok &= GenSupportPillar(outDir);
        ok &= GenCeilingLamp(outDir);
        ok &= GenPickaxe(outDir);
        ok &= GenElevatorCage(outDir);
        ok &= GenElevatorDoor(outDir);
        ok &= GenCrate(outDir);
        ok &= GenStalagmite(outDir);
        ok &= GenCreature(outDir);
        ok &= GenMineRailSegment(outDir);
        ok &= GenTunnelTile(outDir);
        return ok ? 0 : 2;
    }
    if (cmd == "--convert" && argc >= 4)
    {
        std::string cat = argc >= 5 ? argv[4] : "prop";
        return ConvertOBJ(argv[2], argv[3], cat) ? 0 : 2;
    }
    if (cmd == "--inspect" && argc >= 3)
    {
        return InspectAsset(argv[2]) ? 0 : 2;
    }
    if (cmd == "--verify" && argc >= 3)
    {
        return VerifyRoundTrip(argv[2]) ? 0 : 2;
    }
    if (cmd == "--verify-dir" && argc >= 3)
    {
        int total = 0, passed = 0;
        for (const auto& entry : fs::directory_iterator(argv[2]))
        {
            if (entry.path().extension() == ".dmesh")
            {
                ++total;
                if (VerifyRoundTrip(entry.path().string()))
                    ++passed;
            }
        }
        std::cout << "=== Verification Summary: " << passed << "/" << total << " passed ===\n";
        return (total > 0 && passed == total) ? 0 : 2;
    }
    if (cmd == "--dump-obj" && argc >= 4)
    {
        return DumpToObj(argv[2], argv[3]) ? 0 : 2;
    }

    PrintUsage();
    return 1;
}
