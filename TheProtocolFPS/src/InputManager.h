#pragma once

class InputManager
{
public:
    struct PlayerInput
    {
        float mouseDX = 0;
        float mouseDY = 0;
        float scrollY = 0;
        bool forward = false;
        bool backward = false;
        bool left = false;
        bool right = false;
        bool crouch = false;
        bool sprint = false;
        bool fire = false;
        bool aim = false;
        bool reload = false;
    };

    struct Frame
    {
        PlayerInput player;
        bool escape = false;
        bool inventory = false;
        bool restart = false;
        bool debug = false;
    };

    static Frame Read();
};
