#pragma once

#include "Assets/DMeshLoader.h"
#include "Scene/Components/GridGroundComponent.h"
#include "Scene/Components/TerrainComponent.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class EditorAssetLoader
{
public:
    enum class Kind { Mesh, Grid, Terrain, Import, Scan };

    struct Request
    {
        Kind kind = Kind::Mesh;
        uint64_t generation = 0;
        uint64_t id = 0;
        std::filesystem::path assetDirectory;
        std::filesystem::path path;
        GridGroundComponent grid;
        TerrainComponent terrain;
    };

    struct Result
    {
        Kind kind = Kind::Mesh;
        uint64_t generation = 0;
        uint64_t id = 0;
        std::string assetPath;
        std::string sourcePath;
        std::string error;
        bool copied = false;
        std::vector<std::filesystem::path> paths;
        DMesh::CPUAsset asset;
        std::vector<DMeshColliderPiece> colliderPieces;
    };

    EditorAssetLoader();
    ~EditorAssetLoader();
    EditorAssetLoader(const EditorAssetLoader&) = delete;
    EditorAssetLoader& operator=(const EditorAssetLoader&) = delete;

    void SetGeneration(uint64_t generation);
    void Submit(Request request);
    bool TryPop(Result& result);

private:
    void Worker();
    Result Prepare(const Request& request) const;
    bool IsCancelled(uint64_t generation) const;

    std::mutex m_Mutex;
    std::condition_variable m_Ready;
    std::deque<Request> m_Requests;
    std::deque<Result> m_Results;
    std::vector<std::thread> m_Workers;
    std::atomic<uint64_t> m_Generation{ 0 };
    std::atomic<bool> m_Stopping{ false };
};
