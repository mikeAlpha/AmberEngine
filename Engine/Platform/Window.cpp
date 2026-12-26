#include "Window.h"
#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include "Core/Input.h"

GLFWwindow* window = nullptr;

static bool s_FirstMouse = true;
static double s_LastX = 0.0, s_LastY = 0.0;
static bool s_CursorEnabled = true;

static void CursorPosCallback(GLFWwindow*, double xpos, double ypos);
static void KeyCallback(GLFWwindow*, int key, int, int action, int);
static void MouseButtonCallback(GLFWwindow*, int button, int action, int);
static void ScrollCallback(GLFWwindow*, double xoffset, double yoffset);
static void FramebufferSizeCallback(GLFWwindow* win, int width, int height);

Window::Window(int width, int height, const std::string& title, bool fullscreen)
    : m_Width(width), m_Height(height), m_Title(title)
{
    if (!glfwInit())
    {
        std::cerr << "[Window] Failed to initialize GLFW\n";
        return;
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_SAMPLES, 4);

    GLFWmonitor* monitor = fullscreen ? glfwGetPrimaryMonitor() : nullptr;
    if (fullscreen)
    {
        const GLFWvidmode* mode = monitor ? glfwGetVideoMode(monitor) : nullptr;
        if (!mode)
        {
            std::cerr << "[Window] Failed to get the primary monitor video mode for fullscreen.\n";
            glfwTerminate();
            return;
        }
        m_Width = mode->width;
        m_Height = mode->height;
    }

    std::cout << "[Window] Creating: " << m_Title
              << " (" << m_Width << "x" << m_Height << ")\n";
    window = glfwCreateWindow(m_Width, m_Height, m_Title.c_str(), monitor, nullptr);
    if (!window)
    {
        std::cerr << "[Window] Failed to create GLFW window\n";
        glfwTerminate();
        return;
    }

    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);
    glfwSetWindowUserPointer(window, this);
    glfwSetKeyCallback(window, KeyCallback);
    glfwSetMouseButtonCallback(window, MouseButtonCallback);
    glfwSetCursorPosCallback(window, CursorPosCallback);
    glfwSetScrollCallback(window, ScrollCallback);
    glfwSetFramebufferSizeCallback(window, FramebufferSizeCallback);

    if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress))
    {
        std::cerr << "[Window] Failed to initialize GLAD\n";
        return;
    }

    glEnable(GL_MULTISAMPLE);
    int fbW = m_Width, fbH = m_Height;
    glfwGetFramebufferSize(window, &fbW, &fbH);
    m_Width = fbW;
    m_Height = fbH;
    glViewport(0, 0, fbW, fbH);
}

Window::~Window()
{
    if (window)
    {
        glfwDestroyWindow(window);
        window = nullptr;
    }
    glfwTerminate();
}

void Window::ToggleCursor(bool enabled)
{
    if (!window || s_CursorEnabled == enabled)
        return;

    s_CursorEnabled = enabled;
    if (enabled)
    {
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    }
    else
    {
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
        if (glfwRawMouseMotionSupported())
            glfwSetInputMode(window, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
    }
    s_FirstMouse = true;
}

void Window::ResetMouseTracking()
{
    s_FirstMouse = true;
}

bool Window::IsWindowClosed() const
{
    return !window || glfwWindowShouldClose(window);
}

void Window::Close()
{
    if (window)
        glfwSetWindowShouldClose(window, GLFW_TRUE);
}

void Window::PollEvents()
{
    glfwPollEvents();
}

void Window::SwapBuffers()
{
    if (window)
        glfwSwapBuffers(window);
}

void Window::SetTitle(const std::string& title)
{
    m_Title = title;
    if (window)
        glfwSetWindowTitle(window, m_Title.c_str());
}

GLFWwindow* Window::GetNativeWindow() const
{
    return window;
}

static void KeyCallback(GLFWwindow*, int key, int, int action, int)
{
    if (action == GLFW_PRESS)
        Input::SetKey(key, true);
    else if (action == GLFW_RELEASE)
        Input::SetKey(key, false);
}

static void MouseButtonCallback(GLFWwindow*, int button, int action, int)
{
    if (action == GLFW_PRESS)
        Input::SetMouseButton(button, true);
    else if (action == GLFW_RELEASE)
        Input::SetMouseButton(button, false);
}

static void ScrollCallback(GLFWwindow*, double, double yoffset)
{
    Input::AddScroll(static_cast<float>(yoffset));
}

static void CursorPosCallback(GLFWwindow*, double xpos, double ypos)
{
    if (s_FirstMouse)
    {
        s_LastX = xpos;
        s_LastY = ypos;
        s_FirstMouse = false;
        return;
    }

    Input::AddMouseDelta(
        static_cast<float>(xpos - s_LastX),
        static_cast<float>(s_LastY - ypos)
    );

    s_LastX = xpos;
    s_LastY = ypos;
}

static void FramebufferSizeCallback(GLFWwindow* win, int width, int height)
{
    glViewport(0, 0, width, height);
    if (auto* self = static_cast<Window*>(glfwGetWindowUserPointer(win)))
        self->SetSize(width, height);
}
