#include "EditorAssetLoader.h"

#include "Scene/Scene.h"

#include <algorithm>
#include <exception>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

namespace
{
    bool CopyImportedMesh(const fs::path& source, const fs::path& directory,
                          fs::path& destination, bool& retained, std::string& error)
    {
        const fs::path sourceMetadata = DMeshIO::DefaultMetaPath(source.string());
        std::error_code ec;
        const bool hasMetadata = fs::exists(sourceMetadata, ec);
        if (ec)
        {
            error = "Could not inspect the mesh metadata sidecar: " + ec.message();
            return false;
        }

        for (size_t suffix = 1;; ++suffix)
        {
            const std::string name = source.stem().string() +
                (suffix == 1 ? "" : " (" + std::to_string(suffix) + ")") +
                source.extension().string();
            destination = directory / name;
            const fs::path metadata = DMeshIO::DefaultMetaPath(destination.string());
            if (fs::exists(metadata, ec))
                continue;
            if (ec)
            {
                error = "Could not inspect the project assets directory: " + ec.message();
                return false;
            }

            if (!fs::copy_file(source, destination, fs::copy_options::none, ec))
            {
                if (ec == std::errc::file_exists)
                {
                    ec.clear();
                    continue;
                }
                error = "Could not copy the selected mesh into assets/: " + ec.message();
                return false;
            }
            retained = true;

            if (hasMetadata && !fs::copy_file(sourceMetadata, metadata, fs::copy_options::none, ec))
            {
                std::error_code cleanupError;
                fs::remove(destination, cleanupError);
                retained = static_cast<bool>(cleanupError);
                error = "Could not copy the mesh metadata sidecar: " + ec.message();
                if (cleanupError)
                    error += " Could not remove the copied mesh: " + cleanupError.message();
                return false;
            }
            return true;
        }
    }
}

EditorAssetLoader::EditorAssetLoader()
{
    const unsigned int count = std::max(1u, std::min(4u, std::thread::hardware_concurrency()));
    m_Workers.reserve(count);
    try
    {
        for (unsigned int i = 0; i < count; ++i)
            m_Workers.emplace_back(&EditorAssetLoader::Worker, this);
    }
    catch (const std::system_error&)
    {
        m_Stopping.store(true);
        m_Ready.notify_all();
        for (std::thread& worker : m_Workers)
            worker.join();
        throw;
    }
}

EditorAssetLoader::~EditorAssetLoader()
{
    m_Stopping.store(true);
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_Requests.clear();
    }
    m_Ready.notify_all();
    for (std::thread& worker : m_Workers)
        worker.join();
}

void EditorAssetLoader::SetGeneration(uint64_t generation)
{
    m_Generation.store(generation);
    std::lock_guard<std::mutex> lock(m_Mutex);
    m_Requests.clear();
}

void EditorAssetLoader::Submit(Request request)
{
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_Requests.push_back(std::move(request));
    }
    m_Ready.notify_one();
}

bool EditorAssetLoader::TryPop(Result& result)
{
    std::lock_guard<std::mutex> lock(m_Mutex);
    if (m_Results.empty())
        return false;
    result = std::move(m_Results.front());
    m_Results.pop_front();
    return true;
}

bool EditorAssetLoader::IsCancelled(uint64_t generation) const
{
    return m_Stopping.load() || m_Generation.load() != generation;
}

void EditorAssetLoader::Worker()
{
    for (;;)
    {
        Request request;
        {
            std::unique_lock<std::mutex> lock(m_Mutex);
            m_Ready.wait(lock, [this] { return m_Stopping.load() || !m_Requests.empty(); });
            if (m_Stopping.load())
                return;
            request = std::move(m_Requests.front());
            m_Requests.pop_front();
        }

        Result result;
        try
        {
            result = Prepare(request);
        }
        catch (const std::exception& exception)
        {
            result.kind = request.kind;
            result.generation = request.generation;
            result.id = request.id;
            result.assetPath = request.path.generic_string();
            result.error = exception.what();
        }
        if (IsCancelled(request.generation) && !result.copied)
            continue;
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_Results.push_back(std::move(result));
    }
}

EditorAssetLoader::Result EditorAssetLoader::Prepare(const Request& request) const
{
    Result result;
    result.kind = request.kind;
    result.generation = request.generation;
    result.id = request.id;
    result.assetPath = request.path.generic_string();
    if (IsCancelled(request.generation))
        return result;

    if (request.kind == Kind::Scan)
    {
        std::error_code ec;
        fs::recursive_directory_iterator it(
            request.assetDirectory, fs::directory_options::skip_permission_denied, ec);
        const fs::recursive_directory_iterator end;
        if (ec)
        {
            result.error = "Could not enumerate asset directory: " + ec.message();
            return result;
        }
        while (it != end && !IsCancelled(request.generation))
        {
            if (it->is_regular_file(ec) && !ec && it->path().extension() == ".dmesh")
                result.paths.push_back(it->path().lexically_relative(request.assetDirectory));
            if (ec)
            {
                result.error = "Could not inspect asset directory: " + ec.message();
                return result;
            }
            it.increment(ec);
            if (ec)
            {
                result.error = "Could not enumerate asset directory: " + ec.message();
                return result;
            }
        }
        std::sort(result.paths.begin(), result.paths.end());
        return result;
    }

    fs::path source;
    fs::path root;
    bool copyImport = false;
    if (request.kind == Kind::Grid)
    {
        if (!request.grid.GenerateMesh(result.asset, &result.error,
                [this, &request] { return IsCancelled(request.generation); }))
            return result;
    }
    else if (request.kind == Kind::Terrain)
    {
        if (!request.terrain.GenerateMesh(result.asset, true, &result.error,
                [this, &request] { return IsCancelled(request.generation); }))
            return result;
    }
    else
    {
        if (request.kind == Kind::Import)
        {
            std::error_code ec;
            source = fs::canonical(request.path, ec);
            if (ec || !fs::is_regular_file(source, ec) || ec || source.extension() != ".dmesh")
            {
                result.error = "Could not read the selected .dmesh file.";
                return result;
            }
            root = fs::canonical(request.assetDirectory, ec);
            if (ec || !fs::is_directory(root, ec) || ec)
            {
                result.error = "Could not resolve the project assets directory.";
                return result;
            }
            const fs::path relative = source.lexically_relative(root);
            copyImport = relative.empty() || relative.is_absolute() || *relative.begin() == "..";
            if (!copyImport)
                result.assetPath = relative.generic_string();
        }
        else
        {
            std::string resolved;
            if (!Scene::ResolveAssetPath(request.assetDirectory.string(), result.assetPath,
                                         resolved, &result.error))
                return result;
            source = resolved;
        }

        result.sourcePath = source.string();
        if (!DMeshIO::LoadCPU(result.sourcePath, result.asset, "", &result.error))
            return result;
    }

    if (request.kind != Kind::Terrain)
        result.colliderPieces = DMeshIO::BuildColliderPieces(
            result.asset, [this, &request] { return IsCancelled(request.generation); });
    if (IsCancelled(request.generation))
        return result;
    if (request.kind == Kind::Import && result.colliderPieces.empty())
    {
        result.error = "Could not create a non-degenerate mesh-footprint collider for the imported mesh.";
        return result;
    }

    if (copyImport)
    {
        fs::path destination;
        const bool copied = CopyImportedMesh(source, root, destination, result.copied, result.error);
        if (result.copied)
        {
            result.assetPath = destination.lexically_relative(root).generic_string();
            result.sourcePath = destination.string();
        }
        if (!copied)
            return result;
    }
    return result;
}
