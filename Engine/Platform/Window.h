#pragma once
#include <iostream>
#include <string>

struct GLFWwindow;

class Window
{
public:
    Window(int width, int height, const std::string& title, bool fullscreen = false);
    ~Window();

    void PollEvents();
    void SwapBuffers();
    bool IsWindowClosed() const;
    void Close();
    static void ToggleCursor(bool enabled);
    static void ResetMouseTracking();

    int GetWidth() const { return m_Width; }
    int GetHeight() const { return m_Height; }
    float GetAspectRatio() const { return m_Height > 0 ? static_cast<float>(m_Width) / static_cast<float>(m_Height) : 16.0f / 9.0f; }
    void SetSize(int width, int height) { m_Width = width; m_Height = height; }
    void SetTitle(const std::string& title);
    GLFWwindow* GetNativeWindow() const;

private:
    int m_Width;
    int m_Height;
    std::string m_Title;
};
