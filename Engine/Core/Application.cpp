#include "Application.h"
#include "Input.h"

#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

float Time::DeltaTime = 1.0f / 60.0f;
float Time::ElapsedTime = 0.0f;

Application::Application(int width, int height, const std::string& title,
                         bool enableImGui, bool fullscreen)
    : m_ImGuiEnabled(enableImGui)
{
    std::cout << "[Application] Created\n";
    m_Window = std::make_unique<Window>(width, height, title, fullscreen);
    Renderer::Init();

    if (m_ImGuiEnabled && m_Window->GetNativeWindow())
    {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        ImGui::StyleColorsDark();

        ImGui_ImplGlfw_InitForOpenGL(m_Window->GetNativeWindow(), true);
        ImGui_ImplOpenGL3_Init("#version 330 core");
    }
}

Application::~Application()
{
    for (auto& layer : m_Layers)
        layer->OnDetach();
    m_Layers.clear();

    if (m_ImGuiEnabled)
    {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
    }

    std::cout << "[Application] Destroyed\n";
}

void Application::Run()
{
    std::cout << "[Application] Run\n";

    double lastTime = glfwGetTime();

    while (m_Running && !m_Window->IsWindowClosed())
    {
        double now = glfwGetTime();
        float dt = static_cast<float>(now - lastTime);
        lastTime = now;
        if (dt > 0.05f) dt = 0.05f;
        if (dt < 0.0001f) dt = 0.0001f;

        Time::DeltaTime = dt;
        Time::ElapsedTime = static_cast<float>(now);

        Input::BeginFrame();
        m_Window->PollEvents();

        for (auto& layer : m_Layers)
            layer->OnUpdate(dt);

        if (m_ImGuiEnabled)
        {
            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplGlfw_NewFrame();
            ImGui::NewFrame();

            for (auto& layer : m_Layers)
                layer->OnImGuiRender();

            ImGui::Render();
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        }

        m_Window->SwapBuffers();
    }
}

void Application::PushLayer(std::unique_ptr<Layer> layer)
{
    std::cout << "[Application] PushLayer\n";
    layer->OnAttach();
    m_Layers.emplace_back(std::move(layer));
}
