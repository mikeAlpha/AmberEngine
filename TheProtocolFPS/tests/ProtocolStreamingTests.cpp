#include "Core/Application.h"
#include "Renderer/BuiltinShaders.h"
#include "Renderer/Shader.h"
#include "Scene/Scene.h"
#include "Scene/TerrainChunkStreamer.h"

#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

static void Require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

int main()
{
    if (!glfwInit())
    {
        std::cerr << "Could not initialize GLFW.\n";
        return 1;
    }
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    try
    {
        Application app(320, 180, "Terrain streaming test", true);
        TerrainComponent terrain;
        terrain.size = 4000;
        terrain.chunks = 20;
        terrain.subdivisions = 32;
        terrain.viewDistance = 5;
        terrain.height = 0;
        terrain.climb = 0;
        terrain.trees = terrain.vegetation = 0;
        TerrainChunkStreamer streamer(terrain, glm::mat4(1), {}, true);
        std::string error;
        const glm::vec3 focus(0, 0, 100);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(90);
        while (std::chrono::steady_clock::now() < deadline)
        {
            size_t before = 0;
            for (const auto& entry : streamer.Chunks())
                before += entry.second.model != nullptr;
            Require(streamer.Update(focus, &error), "Could not update terrain stream");
            const auto& chunks = streamer.Chunks();
            size_t after = 0;
            for (const auto& entry : chunks)
                after += entry.second.model != nullptr;
            Require(after <= before + 1, "More than one terrain chunk was uploaded in an update");
            const auto left = chunks.find({9, 10}), right = chunks.find({10, 10});
            if (left != chunks.end() && right != chunks.end() &&
                left->second.model && right->second.model &&
                left->second.navigation && right->second.navigation)
                break;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        const auto& chunks = streamer.Chunks();
        const auto left = chunks.find({9, 10}), right = chunks.find({10, 10});
        Require(chunks.size() == 2 && left != chunks.end() && right != chunks.end() &&
                left->second.model && right->second.model &&
                left->second.navigation && right->second.navigation,
                "Visible terrain or navigation did not load");
        {
            auto shader = Shader::FromSource(BuiltinShaders::LIT_VERTEX, BuiltinShaders::LIT_FRAGMENT,
                                             "Terrain frustum comparison");
            Require(shader.IsValid(), "Could not create frustum comparison shader");
            const glm::vec3 eye(1, 5, 100);
            const glm::mat4 view = glm::lookAt(eye, eye + glm::vec3(1, 0, 0), glm::vec3(0, 1, 0));
            const glm::mat4 projection = glm::perspective(glm::radians(70.0f), 320.0f / 180.0f,
                                                           0.1f, 150.0f);
            shader.use();
            shader.SetMatrix("uModel", glm::mat4(1));
            shader.SetMatrix("uView", view);
            shader.SetMatrix("uProjection", projection);
            shader.SetVector3("uViewPos", eye);
            shader.SetVector3("uDiffuse", {1, 1, 1});
            shader.SetVector3("uEmissive", {0, 0, 0});
            shader.SetFloat("uRoughness", 0.85f);
            shader.SetInt("uInspectorMode", 1);
            glViewport(0, 0, 320, 180);
            glEnable(GL_DEPTH_TEST);
            glClearColor(0, 0, 0, 1);
            const auto render = [&](bool cull, size_t& drawn) {
                glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
                for (const auto& entry : chunks)
                {
                    const auto& model = *entry.second.model;
                    if (!cull || TerrainChunkStreamer::IntersectsFrustum(
                            model.GetBoundsMin(), model.GetBoundsMax(), projection * view))
                    {
                        model.Draw(shader, false);
                        ++drawn;
                    }
                }
                std::vector<unsigned char> pixels(320 * 180 * 4);
                glReadPixels(0, 0, 320, 180, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
                return pixels;
            };
            size_t allDrawn = 0, visibleDrawn = 0;
            const auto reference = render(false, allDrawn);
            const auto culled = render(true, visibleDrawn);
            size_t colored = 0;
            for (size_t i = 0; i < reference.size(); i += 4)
                colored += reference[i] != 0 || reference[i + 1] != 0 || reference[i + 2] != 0;
            Require(glGetError() == GL_NO_ERROR && colored > 100 && allDrawn == 2 &&
                    visibleDrawn == 1 && reference == culled,
                    "Frustum culling changed visible terrain or failed to skip an outside chunk");
        }
        NavigationMesh navigation;
        uint64_t combinedRevision = 0;
        const auto combineDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(90);
        while (combinedRevision != streamer.NavigationRevision() &&
               std::chrono::steady_clock::now() < combineDeadline)
        {
            Require(streamer.Update(focus, &error) &&
                    streamer.ApplyNavigation(navigation, combinedRevision, &error),
                    "Could not combine terrain navigation");
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        Require(combinedRevision == streamer.NavigationRevision(),
                "Combined navigation did not reach the current revision");
        Require(!navigation.FindPath({-10, 0, 100}, {10, 0, 100}).empty(),
                "Streamed navigation does not cross the chunk boundary");
        int cancelChecks = 0;
        Require(!navigation.Combine({left->second.navigation.get(), right->second.navigation.get()},
                                    [&] { return ++cancelChecks == 3; }) &&
                !navigation.FindPath({-10, 0, 100}, {10, 0, 100}).empty(),
                "Canceled navigation combine replaced the existing mesh");
        const uint64_t revision = streamer.NavigationRevision();
        Require(streamer.Update({600, 0, 100}, &error), "Could not move terrain view");
        Require(!streamer.Chunks().count({9, 10}) && !streamer.Chunks().count({10, 10}) &&
                streamer.NavigationRevision() > revision && !streamer.HasVisualAt(focus),
                "Distant terrain or navigation was not unloaded");
        const auto reloadDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(90);
        while (!streamer.HasVisualAt({600, 0, 100}) &&
               std::chrono::steady_clock::now() < reloadDeadline)
        {
            Require(streamer.Update({600, 0, 100}, &error), "Could not load new terrain view");
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        Require(streamer.HasVisualAt({600, 0, 100}), "New terrain did not load");
        const auto replacementDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(90);
        while (std::chrono::steady_clock::now() < replacementDeadline)
        {
            Require(streamer.Update({600, 0, 100}, &error) &&
                    streamer.ApplyNavigation(navigation, combinedRevision, &error),
                    "Could not replace terrain navigation");
            const auto replacement = streamer.Chunks().find({13, 10});
            if (replacement != streamer.Chunks().end() && replacement->second.model &&
                replacement->second.navigation && combinedRevision == streamer.NavigationRevision())
                break;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        const auto replacement = streamer.Chunks().find({13, 10});
        float oldHeight = 0;
        Require(replacement != streamer.Chunks().end() && replacement->second.navigation &&
                combinedRevision == streamer.NavigationRevision() &&
                !navigation.GetHeightAt(-10, 100, 100, oldHeight),
                "Combined navigation retained an unloaded chunk or missed its latest revision");
        Require(!streamer.HasVisualAt({2001, 0, 0}), "Out-of-world terrain was marked loaded");
        for (int x : {800, 1000, 1200, 1400})
            Require(streamer.Update({x, 0, 100}, &error), "Could not change terrain focus");
        const auto finalDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(90);
        while (!streamer.HasVisualAt({1400, 0, 100}) &&
               std::chrono::steady_clock::now() < finalDeadline)
        {
            Require(streamer.Update({1400, 0, 100}, &error), "Could not load final terrain view");
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        Require(streamer.HasVisualAt({1400, 0, 100}) && !streamer.HasVisualAt({600, 0, 100}),
                "Canceled requests restored old chunks");
        const auto finalNavigationDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(90);
        while (std::chrono::steady_clock::now() < finalNavigationDeadline)
        {
            Require(streamer.Update({1400, 0, 100}, &error) &&
                    streamer.ApplyNavigation(navigation, combinedRevision, &error),
                    "Could not combine the final terrain view");
            const auto finalChunk = streamer.Chunks().find({17, 10});
            if (finalChunk != streamer.Chunks().end() && finalChunk->second.model &&
                finalChunk->second.navigation && combinedRevision == streamer.NavigationRevision())
                break;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        const auto finalChunk = streamer.Chunks().find({17, 10});
        Require(finalChunk != streamer.Chunks().end() && finalChunk->second.navigation &&
                combinedRevision == streamer.NavigationRevision() &&
                navigation.GetHeightAt(1401, 100, 100, oldHeight) &&
                !navigation.GetHeightAt(601, 100, 100, oldHeight),
                "An outdated navigation snapshot replaced the final terrain view");

        terrain.mountains = true;
        terrain.height = 22;
        terrain.frequency = 0.018f;
        terrain.viewDistance = 5;
        TerrainChunkStreamer editorPreview(terrain, glm::mat4(1), {}, false);
        DMesh::CPUAsset expected;
        Require(terrain.GenerateChunk(10, 10, expected, true, &error),
                "Could not generate expected editor preview");
        terrain.height = 0;
        const auto editorDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
        while (!editorPreview.HasVisualAt({100, 0, 100}) &&
               std::chrono::steady_clock::now() < editorDeadline)
        {
            Require(editorPreview.Update({100, 0, 100}, &error), "Editor terrain preview failed");
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        const auto editorChunk = editorPreview.Chunks().find({10, 10});
        Require(editorChunk != editorPreview.Chunks().end() && editorChunk->second.model &&
                std::abs(editorChunk->second.model->GetBoundsMax().y - expected.boundsMax.y) < 0.001f,
                "Editor worker did not retain its terrain settings snapshot");

        TerrainComponent decorated;
        decorated.size = 80;
        decorated.chunks = 2;
        decorated.subdivisions = 8;
        decorated.viewDistance = 5;
        decorated.height = decorated.climb = 0;
        decorated.mountains = true;
        decorated.roadWidth = 0;
        decorated.trees = 20;
        decorated.vegetation = 40;
        TerrainChunkStreamer instanced(decorated, glm::mat4(1), {}, false);
        const auto vegetationDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        while (!instanced.HasVisualAt({-20, 0, -20}) &&
               std::chrono::steady_clock::now() < vegetationDeadline)
        {
            Require(instanced.Update({-20, 0, -20}, &error), "Vegetation streaming failed");
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        const auto found = instanced.Chunks().find({0, 0});
        Require(found != instanced.Chunks().end() && found->second.model && found->second.vegetation,
                "Instanced vegetation chunk did not load");
        const auto& chunk = found->second;
        const glm::mat4 perspective = glm::perspective(glm::radians(70.0f), 1.0f, 0.1f, 100.0f);
        const glm::mat4 view = glm::lookAt(glm::vec3(0), glm::vec3(0, 0, -1), glm::vec3(0, 1, 0));
        const auto visible = [&](const glm::vec3& min, const glm::vec3& max, const glm::mat4& model) {
            return TerrainChunkStreamer::IntersectsFrustum(min, max, perspective * view * model);
        };
        Require(visible({-1, -1, -10}, {1, 1, -8}, glm::mat4(1)) &&
                !visible({-1, -1, 8}, {1, 1, 10}, glm::mat4(1)) &&
                !visible({100, -1, -10}, {102, 1, -8}, glm::mat4(1)) &&
                !visible({-1, -1, -120}, {1, 1, -110}, glm::mat4(1)) &&
                visible({-10, -1, -10}, {0, 1, -8}, glm::mat4(1)) &&
                visible({-1, -1, -1}, {1, 1, 1}, glm::mat4(1)) &&
                visible({-1, -1, -1}, {1, 1, 1},
                        glm::translate(glm::mat4(1), glm::vec3(0, 0, -10))),
                "Terrain frustum culling rejected visible bounds or retained outside bounds");
        const glm::mat4 vegetationView = glm::lookAt(glm::vec3(-20, 40, 25),
                                                     glm::vec3(-20, 0, -20), glm::vec3(0, 1, 0));
        const glm::mat4 vegetationProjection = glm::ortho(-30.0f, 30.0f, -20.0f, 20.0f, 0.1f, 150.0f);
        Require(TerrainChunkStreamer::IntersectsFrustum(chunk.model->GetBoundsMin(),
                    chunk.model->GetBoundsMax(), vegetationProjection * vegetationView),
                "Visible terrain and vegetation were culled");
        Require(chunk.vegetation->treeCount == 20 && chunk.vegetation->grassCount == 40 &&
                chunk.trees.size() == 20 && chunk.model->GetVertexCount() == 8 * 8 * 6,
                "Chunk did not use ground-only geometry and the expected instances");
        GLint treeBytes = 0, grassBytes = 0;
        glBindBuffer(GL_ARRAY_BUFFER, chunk.vegetation->trees);
        glGetBufferParameteriv(GL_ARRAY_BUFFER, GL_BUFFER_SIZE, &treeBytes);
        glBindBuffer(GL_ARRAY_BUFFER, chunk.vegetation->grass);
        glGetBufferParameteriv(GL_ARRAY_BUFFER, GL_BUFFER_SIZE, &grassBytes);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        Require(treeBytes == 20 * sizeof(glm::vec3) && grassBytes == 40 * sizeof(glm::vec3),
                "Vegetation instance buffers contain duplicated geometry");
        DMesh::CPUAsset expanded, treeMesh, grassMesh;
        Require(decorated.GenerateChunk(0, 0, expanded, true, &error),
                "Could not generate expanded comparison mesh");
        for (int axis = 0; axis < 3; ++axis)
            Require(chunk.model->GetBoundsMin()[axis] <= expanded.boundsMin[axis] + 0.001f &&
                    chunk.model->GetBoundsMax()[axis] >= expanded.boundsMax[axis] - 0.001f,
                    "Streamed culling bounds do not contain terrain and vegetation");
        TerrainComponent::GenerateVegetationMeshes(true, treeMesh, grassMesh);
        const size_t vertexBytes = sizeof(DMesh::PackedVertex) + sizeof(uint32_t);
        const size_t instancedBytes = (chunk.model->GetVertexCount() + treeMesh.vertices.size() +
                                       grassMesh.vertices.size()) * vertexBytes + treeBytes + grassBytes;
        Require(instancedBytes * 2 < expanded.vertices.size() * vertexBytes,
                "Instancing did not reduce geometry and instance storage by at least 50 percent");
        DMeshModel expandedModel;
        expandedModel.Upload(expanded, {});
        auto shader = Shader::FromSource(BuiltinShaders::LIT_VERTEX, BuiltinShaders::LIT_FRAGMENT,
                                         "Vegetation comparison");
        Require(shader.IsValid() && expandedModel.IsValid(), "Could not create comparison renderer");
        shader.use();
        shader.SetMatrix("uModel", glm::mat4(1));
        shader.SetMatrix("uView", glm::lookAt(glm::vec3(-20, 40, 25), glm::vec3(-20, 0, -20),
                                              glm::vec3(0, 1, 0)));
        shader.SetMatrix("uProjection", glm::ortho(-30.0f, 30.0f, -20.0f, 20.0f, 0.1f, 150.0f));
        shader.SetVector3("uViewPos", {-20, 40, 25});
        shader.SetVector3("uDiffuse", {1, 1, 1});
        shader.SetVector3("uEmissive", {0, 0, 0});
        shader.SetFloat("uRoughness", 0.85f);
        shader.SetInt("uInspectorMode", 1);
        glViewport(0, 0, 320, 180);
        glEnable(GL_DEPTH_TEST);
        glClearColor(0, 0, 0, 1);
        auto frame = [&] {
            std::vector<unsigned char> pixels(320 * 180 * 4);
            glReadPixels(0, 0, 320, 180, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            return pixels;
        };
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        expandedModel.Draw(shader, false);
        const auto reference = frame();
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        chunk.model->Draw(shader, false);
        const auto groundOnly = frame();
        instanced.DrawVegetation(shader, chunk);
        const auto actual = frame();
        size_t changed = 0, different = 0;
        for (size_t i = 0; i < actual.size(); i += 4)
        {
            bool differs = false, vegetationVisible = false;
            for (size_t channel = 0; channel < 3; ++channel)
            {
                differs |= std::abs(int(actual[i + channel]) - int(reference[i + channel])) > 2;
                vegetationVisible |= actual[i + channel] != groundOnly[i + channel];
            }
            different += differs;
            changed += vegetationVisible;
        }
        Require(glGetError() == GL_NO_ERROR && changed > 100 && different < 500,
                "Instanced vegetation did not render like the expanded mesh");

        Scene singleScene;
        auto& singleObject = singleScene.CreateObject("terrain");
        auto& singleTerrain = singleObject.AddComponent<TerrainComponent>();
        singleTerrain.size = 40;
        singleTerrain.subdivisions = 8;
        singleTerrain.height = singleTerrain.climb = 0;
        singleTerrain.trees = 20;
        singleTerrain.vegetation = 40;
        DMesh::CPUAsset singleExpanded;
        Require(singleTerrain.GenerateMesh(singleExpanded, true, &error) &&
                singleScene.LoadAssets(".", &shader, &error), "Could not load single-chunk terrain");
        const auto* singleRender = singleObject.GetComponent<RenderComponent>();
        Require(singleRender && singleRender->DMeshPtr &&
                singleRender->DMeshPtr->GetVertexCount() == 8 * 8 * 6,
                "Single-chunk terrain did not use instanced vegetation");
        DMeshModel singleReference;
        singleReference.Upload(singleExpanded, {});
        const glm::mat4 singleView = glm::lookAt(glm::vec3(0, 40, 45), glm::vec3(0, 0, 0),
                                                 glm::vec3(0, 1, 0));
        const glm::mat4 projection = glm::ortho(-30.0f, 30.0f, -20.0f, 20.0f, 0.1f, 150.0f);
        shader.SetMatrix("uView", singleView);
        shader.SetMatrix("uProjection", projection);
        shader.SetVector3("uViewPos", {0, 40, 45});
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        singleReference.Draw(shader, false);
        const auto singleExpected = frame();
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        singleScene.Render(projection, singleView);
        const auto singleActual = frame();
        different = 0;
        for (size_t i = 0; i < singleActual.size(); i += 4)
        {
            bool differs = false;
            for (size_t channel = 0; channel < 3; ++channel)
                differs |= std::abs(int(singleActual[i + channel]) - int(singleExpected[i + channel])) > 2;
            different += differs;
        }
        Require(glGetError() == GL_NO_ERROR && different < 500,
                "Single-chunk terrain did not render its vegetation instances");

        Scene fallbackScene;
        auto& fallbackTerrain = fallbackScene.CreateObject("terrain").AddComponent<TerrainComponent>();
        fallbackTerrain.size = 40;
        fallbackTerrain.subdivisions = 8;
        fallbackTerrain.height = fallbackTerrain.climb = 0;
        fallbackTerrain.trees = 20;
        fallbackTerrain.vegetation = 40;
        auto fallbackShader = Shader::FromSource(BuiltinShaders::UNLIT_VERTEX, BuiltinShaders::UNLIT_FRAGMENT,
                                                 "Non-instanced terrain shader");
        Require(fallbackShader.IsValid() && fallbackScene.LoadAssets(".", &fallbackShader, &error),
                "Could not load terrain with a non-instanced shader");
        const auto* fallbackRender = fallbackScene.FindObject("terrain")->GetComponent<RenderComponent>();
        Require(fallbackRender && fallbackRender->DMeshPtr &&
                fallbackRender->DMeshPtr->GetVertexCount() == singleExpanded.vertices.size(),
                "Non-instanced shader fallback lost terrain decorations");
        const GLuint oldTrees = chunk.vegetation->trees;
        const GLuint oldGrass = chunk.vegetation->grass;
        Require(instanced.Update({10000, 0, 10000}, &error) &&
                !instanced.Chunks().count({0, 0}) &&
                !glIsBuffer(oldTrees) && !glIsBuffer(oldGrass),
                "Unloaded chunk retained vegetation instance buffers");
        std::cout << "Protocol streaming tests passed.\n";
        return 0;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "Protocol streaming tests failed: " << exception.what() << '\n';
        return 1;
    }
}
