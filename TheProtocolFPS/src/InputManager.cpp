#include "InputManager.h"

#include "Core/Input.h"

#include <GLFW/glfw3.h>

InputManager::Frame InputManager::Read()
{
    Frame frame;
    frame.player.mouseDX = Input::GetMouseDX();
    frame.player.mouseDY = Input::GetMouseDY();
    frame.player.scrollY = Input::GetScrollY();
    frame.player.forward = Input::IsKeyPressed(GLFW_KEY_W);
    frame.player.backward = Input::IsKeyPressed(GLFW_KEY_S);
    frame.player.left = Input::IsKeyPressed(GLFW_KEY_A);
    frame.player.right = Input::IsKeyPressed(GLFW_KEY_D);
    frame.player.crouch = Input::IsKeyPressed(GLFW_KEY_LEFT_CONTROL);
    frame.player.sprint = Input::IsKeyPressed(GLFW_KEY_LEFT_SHIFT);
    frame.player.fire = Input::IsMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
    frame.player.aim = Input::IsMouseButtonPressed(GLFW_MOUSE_BUTTON_RIGHT);
    frame.player.reload = Input::IsKeyJustPressed(GLFW_KEY_R);
    frame.escape = Input::IsKeyJustPressed(GLFW_KEY_ESCAPE);
    frame.inventory = Input::IsKeyJustPressed(GLFW_KEY_I);
    frame.restart = Input::IsKeyJustPressed(GLFW_KEY_ENTER);
    frame.debug = Input::IsKeyJustPressed(GLFW_KEY_F2);
    return frame;
}
