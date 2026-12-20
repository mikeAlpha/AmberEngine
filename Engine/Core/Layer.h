#pragma once
#include <iostream>

class Layer
{
public:
    virtual ~Layer() = default;

    virtual void OnAttach() {}
    virtual void OnDetach() {}
    virtual void OnUpdate(float dt) { (void)dt; }
    virtual void OnImGuiRender() {}
};
