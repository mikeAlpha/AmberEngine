#include "../src/ProtocolAI.h"
#include "Renderer/BuiltinShaders.h"
#include "Renderer/Shader.h"
#include "Scene/Components/NavigationComponent.h"
#include "Scene/Scene.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

static void Require(bool condition, const std::string& message)
{
    if (!condition)
        throw std::runtime_error(message);
}

static void RequireRoute(const NavigationMesh& navigation, glm::vec3 start,
                         const glm::vec3& goal, const std::vector<Protocol::Obstacle>& obstacles)
{
    const auto path = navigation.FindPath(start, goal);
    Require(!path.empty(), "Navigation route was not found");
    for (const auto& point : path)
    {
        const int steps = std::max(1, static_cast<int>(std::ceil(glm::length(point - start) / 0.1f)));
        for (int step = 1; step <= steps; ++step)
            Require(Protocol::CanOccupy(glm::mix(start, point, static_cast<float>(step) / steps),
                                        0.35f, obstacles), "Navigation route crosses a collider");
        start = point;
    }
    Require(glm::length(glm::vec2(start.x - goal.x, start.z - goal.z)) < 0.1f,
            "Navigation route does not reach its goal");
}

int main(int argc, char** argv)
{
    if (argc != 3)
    {
        std::cerr << "Usage: ProtocolSceneTests <scene.dscene> <asset directory>\n";
        return 2;
    }
    if (!glfwInit())
    {
        std::cerr << "Could not initialize GLFW.\n";
        return 1;
    }
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    GLFWwindow* window = glfwCreateWindow(64, 64, "Prototype test", nullptr, nullptr);
    if (!window)
    {
        std::cerr << "Could not create hidden OpenGL context.\n";
        glfwTerminate();
        return 1;
    }
    glfwMakeContextCurrent(window);
    if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)))
    {
        std::cerr << "Could not initialize OpenGL.\n";
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }
    int status = 0;
    try
    {
        Scene scene;
        std::string error;
        auto shader = Shader::FromSource(BuiltinShaders::LIT_VERTEX, BuiltinShaders::LIT_FRAGMENT,
                                         "ProtocolSceneTests");
        Require(shader.IsValid(), "Could not create scene shader");
        if (!scene.LoadFromFile(argv[1], &error))
            throw std::runtime_error("Scene load failed: " + error);
        if (!scene.LoadAssets(argv[2], &shader, &error))
            throw std::runtime_error("Asset load failed: " + error);
        const auto* player = scene.FindObject("player");
        const auto* exit = scene.FindObject("exit");
        Require(player && exit, "Missing player or exit");
        const auto start = player->GetComponent<TransformComponent>()->Position;
        const auto goal = exit->GetComponent<TransformComponent>()->Position;
        const glm::vec3 eye = start + glm::vec3(0, 1.6f, 0);
        glViewport(0, 0, 64, 64);
        glEnable(GL_DEPTH_TEST);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        shader.use();
        shader.SetVector3("uViewPos", eye);
        shader.SetInt("uInspectorMode", 1);
        scene.Render(glm::perspective(glm::radians(65.0f), 1.0f, 0.1f, 200.0f),
                     glm::lookAt(eye, eye + glm::vec3(0,0,-1), glm::vec3(0,1,0)));
        std::vector<unsigned char> pixels(64 * 64 * 4);
        glReadPixels(0, 0, 64, 64, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        Require(glGetError() == GL_NO_ERROR, "OpenGL rendering failed");
        bool hasGeometry = false;
        for (size_t i = 0; i < pixels.size(); i += 4)
            hasGeometry = hasGeometry || pixels[i] || pixels[i + 1] || pixels[i + 2];
        Require(hasGeometry, "Rendered scene was empty");
        std::vector<Protocol::Obstacle> obstacles;
        for (const auto& object : scene.GetObjects())
        {
            const auto* render = object->GetComponent<RenderComponent>();
            if (render && !render->AssetPath.empty())
                Require(render->DMeshPtr && render->DMeshPtr->IsValid(), "Mesh not loaded: " + object->Name);
            const auto* collider = object->GetComponent<ColliderComponent>();
            if (!collider) continue;
            const auto* transform = object->GetComponent<TransformComponent>();
            const auto a = transform->Position + collider->bounds.min * transform->Scale;
            const auto b = transform->Position + collider->bounds.max * transform->Scale;
            obstacles.push_back({{glm::min(a,b), glm::max(a,b)},
                                 collider->blocksPlayer, collider->blocksLineOfSight});
        }
        NavigationMesh navigation;
        Require(Protocol::BuildNavigation(scene, obstacles, navigation, &error), "Navigation build failed: " + error);
        Require(!navigation.Empty(), "Scene has no walkable Navigation component");
        RequireRoute(navigation, start, {-22,0,0}, obstacles);
        RequireRoute(navigation, {-22,0,0}, goal, obstacles);
        RequireRoute(navigation, start, {22,0,0}, obstacles);
        RequireRoute(navigation, {22,0,0}, goal, obstacles);
        for (int i = 0; i < 3; ++i)
        {
            const auto* soldier = scene.FindObject("soldier-" + std::to_string(i));
            const auto* patrol = scene.FindObject("patrol-" + std::to_string(i));
            Require(soldier && patrol, "Missing soldier or patrol marker");
            const auto from = soldier->GetComponent<TransformComponent>()->Position;
            const auto to = patrol->GetComponent<TransformComponent>()->Position;
            Require(Protocol::CanOccupy(from, 0.35f, obstacles), "Soldier spawn is blocked");
            RequireRoute(navigation, from, to, obstacles);
        }

        RequireRoute(navigation, {12,0,-12}, {12,0,-5}, obstacles);
        std::vector<Protocol::Soldier> walking(1);
        walking[0].position = {12,0,-12};
        walking[0].patrol[0] = walking[0].position;
        walking[0].patrol[1] = {12,0,-5};
        bool reachedDoor = false;
        for (int step = 0; step < 300 && !reachedDoor; ++step)
        {
            Protocol::UpdateSoldiers(walking, {100,0,100}, false, 0.1f, {}, obstacles, navigation);
            Require(Protocol::CanOccupy(walking[0].position, 0.35f, obstacles),
                    "Soldier walked into a collider");
            reachedDoor = glm::length(glm::vec2(walking[0].position.x - 12,
                                                walking[0].position.z + 5)) < 0.9f;
        }
        Require(reachedDoor, "Soldier could not walk through the building entrance");

        Protocol::Obstacle thinWall;
        thinWall.bounds.min = {0.45f, 0, -2};
        thinWall.bounds.max = {0.55f, 3, 2};
        const std::vector<Protocol::Obstacle> thinObstacles{thinWall};
        NavigationMesh thinNavigation;
        Require(Protocol::BuildNavigation(scene, thinObstacles, thinNavigation, &error),
                "Thin-wall navigation build failed: " + error);
        RequireRoute(thinNavigation, {-3,0,0}, {3,0,0}, thinObstacles);

        Protocol::Obstacle divider;
        divider.bounds.min = {-0.1f, 0, -31};
        divider.bounds.max = {0.1f, 3, 31};
        NavigationMesh dividedNavigation;
        Require(Protocol::BuildNavigation(scene, {divider}, dividedNavigation, &error),
                "Divided navigation build failed: " + error);
        Require(dividedNavigation.FindPath({-10,0,0}, {10,0,0}).empty(),
                "Disconnected navigation areas were connected");
        Require(navigation.FindPath({100,0,100}, {0,0,0}).empty(),
                "A distant point was incorrectly snapped to the navmesh");

        auto* groundNavigation = scene.FindObject("ground")->GetComponent<NavigationComponent>();
        Require(groundNavigation != nullptr, "Ground is missing its Navigation component");
        groundNavigation->walkable = false;
        NavigationMesh disabledNavigation;
        Require(Protocol::BuildNavigation(scene, obstacles, disabledNavigation, &error) &&
                disabledNavigation.Empty(), "Disabled walkability still created a navmesh");
        groundNavigation->walkable = true;

        Scene emptyScene;
        NavigationMesh emptyNavigation;
        Require(Protocol::BuildNavigation(emptyScene, {}, emptyNavigation, &error) &&
                emptyNavigation.Empty() && emptyNavigation.FindPath({0,0,0}, {1,0,1}).empty(),
                "Missing walkable geometry should not create navigation");
        std::vector<Protocol::Soldier> stranded(1);
        stranded[0].patrol[1] = {5,0,0};
        Protocol::UpdateSoldiers(stranded, {100,0,100}, false, 1.0f, {}, {}, emptyNavigation);
        Require(glm::length(stranded[0].position) < 0.001f,
                "A soldier moved without walkable navigation");
        std::cout << "Protocol scene and OpenGL asset tests passed.\n";
    }
    catch (const std::exception& error)
    {
        std::cerr << "Protocol scene tests failed: " << error.what() << '\n';
        status = 1;
    }
    glfwDestroyWindow(window);
    glfwTerminate();
    return status;
}
