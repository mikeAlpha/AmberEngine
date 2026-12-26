#include "Assets/DMeshFormat.h"
#include "Assets/DMeshLoader.h"
#include "SceneCommands.h"
#include <glm/glm.hpp>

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
        std::cout << "AmberEngine Scene & Mesh Asset Compiler (v" << DMesh::VERSION << ")\n"
                  << "Usage:\n"
                  << "  dmesh_compiler --convert <input.obj> <out.dmesh> [category]\n"
                  << "  dmesh_compiler --inspect <file.dmesh>\n"
                  << "  dmesh_compiler --verify <file.dmesh>\n"
                  << "  dmesh_compiler --verify-dir <dir>\n"
                  << "  dmesh_compiler --dump-obj <file.dmesh> <out.obj>\n";
        PrintSceneCommandUsage(std::cout);
    }
}

int main(int argc, char** argv)
{
    int sceneCommandStatus = 0;
    if (TryRunSceneCommand(argc, argv, sceneCommandStatus))
        return sceneCommandStatus;

    if (argc < 2)
    {
        PrintUsage();
        return 1;
    }

    std::string cmd = argv[1];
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
