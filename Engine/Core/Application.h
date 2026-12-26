#pragma once

#include <vector>
#include <memory>
#include <string>
#include <iostream>

#include "Layer.h"
#include "../Platform/Window.h"
#include "../Renderer/Renderer.h"
#include "../Scene/Scene.h"
#include "Time.h"

class Application
{
public:
    Application(int width = 1280, int height = 720, const std::string& title = "Engine Window",
                bool enableImGui = false, bool fullscreen = false);
    virtual ~Application();

    void Run();
    void Stop() { m_Running = false; }
    void PushLayer(std::unique_ptr<Layer> layer);

    Window& GetWindow() { return *m_Window; }
    const Window& GetWindow() const { return *m_Window; }

protected:
    std::unique_ptr<Window> m_Window;
    std::vector<std::unique_ptr<Layer>> m_Layers;
    bool m_Running = true;
    bool m_ImGuiEnabled = false;
};
