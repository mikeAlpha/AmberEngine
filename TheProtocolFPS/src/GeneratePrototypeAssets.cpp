#include "Assets/DMeshLoader.h"

#include <filesystem>
#include <iostream>

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        std::cerr << "Usage: ProtocolAssetGenerator <new .dmesh path>\n";
        return 2;
    }
    const std::filesystem::path path(argv[1]);
    if (std::filesystem::exists(path) ||
        std::filesystem::exists(DMeshIO::DefaultMetaPath(path.string())))
    {
        std::cerr << "Asset or metadata already exists; refusing to overwrite it.\n";
        return 1;
    }

    DMesh::CPUAsset asset;
    asset.meta.name = "greybox_cube";
    const glm::vec3 normals[] = {
        {1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}, {0,0,1}, {0,0,-1}
    };
    const glm::vec3 corners[][4] = {
        {{.5f,-.5f,-.5f},{.5f,-.5f,.5f},{.5f,.5f,.5f},{.5f,.5f,-.5f}},
        {{-.5f,-.5f,.5f},{-.5f,-.5f,-.5f},{-.5f,.5f,-.5f},{-.5f,.5f,.5f}},
        {{-.5f,.5f,-.5f},{.5f,.5f,-.5f},{.5f,.5f,.5f},{-.5f,.5f,.5f}},
        {{-.5f,-.5f,.5f},{.5f,-.5f,.5f},{.5f,-.5f,-.5f},{-.5f,-.5f,-.5f}},
        {{.5f,-.5f,.5f},{-.5f,-.5f,.5f},{-.5f,.5f,.5f},{.5f,.5f,.5f}},
        {{-.5f,-.5f,-.5f},{.5f,-.5f,-.5f},{.5f,.5f,-.5f},{-.5f,.5f,-.5f}}
    };
    for (unsigned face = 0; face < 6; ++face)
    {
        const unsigned base = static_cast<unsigned>(asset.vertices.size());
        for (const glm::vec3& p : corners[face])
            asset.vertices.push_back({p.x,p.y,p.z, normals[face].x,normals[face].y,normals[face].z,
                                      0,0, 1,1,1});
        for (unsigned index : {0u, 2u, 1u, 0u, 3u, 2u})
            asset.indices.push_back(base + index);
    }
    std::string error;
    if (!DMeshIO::SaveCPU(asset, path.string(), "", &error))
    {
        std::cerr << error << '\n';
        return 1;
    }
    return 0;
}
