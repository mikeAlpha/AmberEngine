#include "../EditorAssetLoader.h"
#include "Assets/DMeshLoader.h"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <unordered_map>

namespace fs = std::filesystem;

static void Require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

static std::unordered_map<uint64_t, EditorAssetLoader::Result> Collect(
    EditorAssetLoader& loader, size_t count)
{
    std::unordered_map<uint64_t, EditorAssetLoader::Result> results;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (results.size() < count && std::chrono::steady_clock::now() < deadline)
    {
        EditorAssetLoader::Result result;
        if (loader.TryPop(result))
            results.emplace(result.id, std::move(result));
        else
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    Require(results.size() == count, "Timed out waiting for asset results");
    return results;
}

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        std::cerr << "Provide a new scratch directory path.\n";
        return 2;
    }

    try
    {
        const fs::path scratch = argv[1];
        Require(fs::create_directory(scratch), "Scratch directory must not already exist");
        const fs::path sourceDir = scratch / "source";
        const fs::path assetDir = scratch / "assets";
        fs::create_directory(sourceDir);
        fs::create_directory(assetDir);

        GridGroundComponent grid;
        grid.cells = { "." };
        DMesh::CPUAsset asset;
        std::string error;
        Require(grid.GenerateMesh(asset, &error), "Could not generate test mesh");
        Require(!DMeshIO::BuildColliderPieces(asset).empty(), "Test mesh has no collider");
        Require(DMeshIO::BuildColliderPieces(asset, [] { return true; }).empty(),
                "Collider generation did not cancel");
        DMesh::CPUAsset cancelled;
        Require(!grid.GenerateMesh(cancelled, &error, [] { return true; }),
                "Grid generation did not cancel");
        const fs::path source = sourceDir / "sample.dmesh";
        Require(DMeshIO::SaveCPU(asset, source.string(), "", &error), "Could not save test mesh");
        fs::copy_file(source, assetDir / "existing.dmesh");
        const fs::path bareSource = sourceDir / "bare.dmesh";
        fs::copy_file(source, bareSource);
        Require(DMeshIO::SaveMetaXML(asset, (assetDir / "bare.dmeta.xml").string(), &error),
                "Could not create existing metadata");

        {
            EditorAssetLoader loader;
            EditorAssetLoader::Request request;
            request.generation = 0;
            request.assetDirectory = assetDir;
            request.kind = EditorAssetLoader::Kind::Mesh;
            request.path = "existing.dmesh";
            request.id = 1;
            loader.Submit(request);
            request.path = "../source/sample.dmesh";
            request.id = 2;
            loader.Submit(request);
            request.kind = EditorAssetLoader::Kind::Import;
            request.path = source;
            request.id = 3;
            loader.Submit(request);
            request.id = 4;
            loader.Submit(request);
            request.path = sourceDir / "missing.dmesh";
            request.id = 5;
            loader.Submit(request);
            request.kind = EditorAssetLoader::Kind::Grid;
            request.id = 6;
            request.grid.cells = {};
            loader.Submit(request);
            request.kind = EditorAssetLoader::Kind::Import;
            request.path = bareSource;
            request.id = 9;
            loader.Submit(request);
            request.kind = EditorAssetLoader::Kind::Terrain;
            request.id = 10;
            request.terrain.height = 0;
            request.terrain.climb = 12;
            request.terrain.trees = request.terrain.vegetation = 0;
            loader.Submit(request);
            request.id = 11;
            request.terrain.mountains = true;
            request.terrain.height = 22;
            request.terrain.frequency = 0.018f;
            request.terrain.roadWidth = 8;
            request.terrain.snowLine = 0.6f;
            request.terrain.erosion = 0.35f;
            DMesh::CPUAsset expectedMountain;
            Require(request.terrain.GenerateMesh(expectedMountain, true, &error),
                    "Could not generate expected mountain preview");
            loader.Submit(request);
            auto results = Collect(loader, 9);
            Require(results.at(1).error.empty() && !results.at(1).colliderPieces.empty(),
                    "Mesh loading failed");
            Require(!results.at(2).error.empty(), "Unsafe mesh path accepted");
            Require(results.at(3).error.empty() && results.at(4).error.empty(),
                    "Concurrent imports failed");
            Require(results.at(3).copied && results.at(4).copied &&
                    results.at(3).assetPath != results.at(4).assetPath,
                    "Concurrent imports did not reserve unique names");
            for (uint64_t id : { 3u, 4u })
                Require(fs::exists(DMeshIO::DefaultMetaPath(results.at(id).sourcePath)),
                        "Imported metadata missing");
            Require(!results.at(5).error.empty(), "Missing import did not report an error");
            Require(!results.at(6).error.empty(), "Invalid grid did not report an error");
            Require(results.at(10).error.empty() && !results.at(10).asset.vertices.empty(),
                    "Asynchronous terrain generation failed");
            Require(std::abs(results.at(10).asset.vertices.front().py - 6) < 0.001f &&
                    std::abs(results.at(10).asset.vertices.back().py + 6) < 0.001f,
                    "Asynchronous terrain generation ignored climb");
            Require(results.at(11).error.empty() &&
                    results.at(11).asset.vertices.size() == expectedMountain.vertices.size(),
                    "Asynchronous mountain generation failed");
            for (size_t i = 0; i < expectedMountain.vertices.size(); ++i)
            {
                const auto& actual = results.at(11).asset.vertices[i];
                const auto& expected = expectedMountain.vertices[i];
                Require(actual.py == expected.py && actual.r == expected.r &&
                        actual.g == expected.g && actual.b == expected.b,
                        "Asynchronous mountain preview differs from generated terrain");
            }
            Require(results.at(9).error.empty() && results.at(9).copied &&
                    results.at(9).assetPath != "bare.dmesh",
                    "Import reused an existing unrelated metadata name");

            request.kind = EditorAssetLoader::Kind::Grid;
            request.id = 7;
            request.grid.cells.assign(300, std::string(300, '.'));
            loader.Submit(request);
            loader.SetGeneration(1);
            request.kind = EditorAssetLoader::Kind::Scan;
            request.generation = 1;
            request.id = 8;
            loader.Submit(request);
            auto scan = Collect(loader, 1);
            Require(scan.count(8) && scan.at(8).error.empty() && scan.at(8).paths.size() == 4,
                    "New generation scan failed");
            for (uint64_t id : { 3u, 4u })
            {
                fs::remove(DMeshIO::DefaultMetaPath(results.at(id).sourcePath));
                fs::remove(results.at(id).sourcePath);
            }
            fs::remove(results.at(9).sourcePath);
        }

        fs::remove(assetDir / "existing.dmesh");
        fs::remove(assetDir / "bare.dmeta.xml");
        fs::remove(DMeshIO::DefaultMetaPath(source.string()));
        fs::remove(bareSource);
        fs::remove(source);

        // Verify static vs animated .dmesh + .dmeta.xml round-trip
        {
            DMesh::CPUAsset staticAsset;
            staticAsset.vertices = {
                { 0.0f, 0.0f, 0.0f, 0, 1, 0, 0, 0, 1, 1, 1 },
                { 1.0f, 0.0f, 0.0f, 0, 1, 0, 1, 0, 1, 1, 1 },
                { 0.0f, 1.0f, 0.0f, 0, 1, 0, 0, 1, 1, 1, 1 }
            };
            staticAsset.indices = { 0, 1, 2 };
            const fs::path staticPath = scratch / "static_test.dmesh";
            std::string err;
            Require(DMeshIO::SaveCPU(staticAsset, staticPath.string(), "", &err),
                    "Failed to save static test dmesh");
            DMesh::AssetMeta staticMeta;
            Require(DMeshIO::LoadMetaXML(DMeshIO::DefaultMetaPath(staticPath.string()), staticMeta, &err),
                    "Failed to load static test meta xml");
            Require(!staticMeta.animated, "Static mesh should have animated=false in XML");
            fs::remove(DMeshIO::DefaultMetaPath(staticPath.string()));
            fs::remove(staticPath);

            DMesh::CPUAsset animAsset = staticAsset;
            animAsset.submeshes.push_back({ "Bolt", "default", 0, 3, {}, {}, 1 });
            animAsset.animNodes.push_back({ "Weapon_Anim_ctrl", -1, { 0, 0, 0 }, { 1, 0, 0, 0 }, { 1, 1, 1 } });
            animAsset.animNodes.push_back({ "Bolt", 0, { 0, 0, 0 }, { 1, 0, 0, 0 }, { 1, 1, 1 } });
            DMesh::AnimClip clip;
            clip.name = "Fire";
            clip.duration = 0.5f;
            clip.fps = 30.0f;
            DMesh::AnimTrack track;
            track.nodeIndex = 1;
            track.positionKeys = { { 0.0f, { 0.0f, 0.0f, 0.0f } }, { 0.5f, { 0.0f, 0.0f, 0.2f } } };
            clip.tracks.push_back(std::move(track));
            animAsset.animClips.push_back(std::move(clip));

            const fs::path animPath = scratch / "anim_test.dmesh";
            Require(DMeshIO::SaveCPU(animAsset, animPath.string(), "", &err),
                    "Failed to save animated test dmesh");

            DMesh::CPUAsset loadedAnim;
            Require(DMeshIO::LoadCPU(animPath.string(), loadedAnim, "", &err),
                    "Failed to load animated test dmesh");
            Require(loadedAnim.IsAnimated() && loadedAnim.meta.animated,
                    "Animated mesh should have animated=true");
            Require(loadedAnim.animNodes.size() == 2 && loadedAnim.animClips.size() == 1,
                    "Animated mesh nodes/clips count mismatch");
            Require(loadedAnim.submeshes.size() == 1 && loadedAnim.submeshes[0].nodeIndex == 1,
                    "Animated submesh nodeIndex mismatch");
            Require(loadedAnim.meta.animationClips.size() == 1 &&
                    loadedAnim.meta.animationClips[0] == "Fire",
                    "Animated mesh XML clip list mismatch");

            fs::remove(DMeshIO::DefaultMetaPath(animPath.string()));
            fs::remove(animPath);
        }

        fs::remove(sourceDir);
        fs::remove(assetDir);
        fs::remove(scratch);
        std::cout << "Editor asset loader tests passed.\n";
        return 0;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "Editor asset loader tests failed: " << exception.what() << "\n";
        return 1;
    }
}
