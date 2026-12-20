#pragma once

#include <unordered_map>

class Input
{
public:
    static void BeginFrame()
    {
        s_KeysPressed.clear();
        s_MouseButtonsPressed.clear();
        s_MouseDX = 0.0f;
        s_MouseDY = 0.0f;
        s_ScrollY = 0.0f;
    }

    static void SetKey(int key, bool pressed)
    {
        bool wasDown = IsKeyPressed(key);
        s_Keys[key] = pressed;
        if (pressed && !wasDown)
            s_KeysPressed[key] = true;
    }

    static bool IsKeyPressed(int key)
    {
        auto it = s_Keys.find(key);
        return it != s_Keys.end() && it->second;
    }

    static bool IsKeyJustPressed(int key)
    {
        auto it = s_KeysPressed.find(key);
        return it != s_KeysPressed.end() && it->second;
    }

    static void SetMouseButton(int button, bool pressed)
    {
        bool wasDown = IsMouseButtonPressed(button);
        s_MouseButtons[button] = pressed;
        if (pressed && !wasDown)
            s_MouseButtonsPressed[button] = true;
    }

    static bool IsMouseButtonPressed(int button)
    {
        auto it = s_MouseButtons.find(button);
        return it != s_MouseButtons.end() && it->second;
    }

    static bool IsMouseButtonJustPressed(int button)
    {
        auto it = s_MouseButtonsPressed.find(button);
        return it != s_MouseButtonsPressed.end() && it->second;
    }

    static void AddMouseDelta(float dx, float dy)
    {
        s_MouseDX += dx;
        s_MouseDY += dy;
    }

    static void AddScroll(float dy)
    {
        s_ScrollY += dy;
    }

    static float GetMouseDX() { return s_MouseDX; }
    static float GetMouseDY() { return s_MouseDY; }
    static float GetScrollY() { return s_ScrollY; }

    static void EndFrame()
    {
        s_KeysPressed.clear();
        s_MouseButtonsPressed.clear();
        s_MouseDX = 0.0f;
        s_MouseDY = 0.0f;
        s_ScrollY = 0.0f;
    }

    static void ResetAll()
    {
        s_Keys.clear();
        s_KeysPressed.clear();
        s_MouseButtons.clear();
        s_MouseButtonsPressed.clear();
        s_MouseDX = 0.0f;
        s_MouseDY = 0.0f;
        s_ScrollY = 0.0f;
    }

private:
    inline static std::unordered_map<int, bool> s_Keys{};
    inline static std::unordered_map<int, bool> s_KeysPressed{};
    inline static std::unordered_map<int, bool> s_MouseButtons{};
    inline static std::unordered_map<int, bool> s_MouseButtonsPressed{};
    inline static float s_MouseDX = 0.0f;
    inline static float s_MouseDY = 0.0f;
    inline static float s_ScrollY = 0.0f;
};
