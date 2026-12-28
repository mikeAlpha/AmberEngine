#pragma once

#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>

class Math
{
public:
    static float Clamp(float value, float minValue, float maxValue)
    {
        return std::clamp(value, minValue, maxValue);
    }

    static float Lerp(float a, float b, float t)
    {
        return a + (b - a) * Clamp(t, 0.0f, 1.0f);
    }

    static float LerpUnclamped(float a, float b, float t)
    {
        return a + (b - a) * t;
    }

    static glm::vec3 Lerp(const glm::vec3& a, const glm::vec3& b, float t)
    {
        return a + (b - a) * Clamp(t, 0.0f, 1.0f);
    }

    static float SmoothLerp(float current, float target, float speed, float dt)
    {
        const float factor = 1.0f - std::exp(-std::max(0.0f, speed) * std::max(0.0f, dt));
        return Lerp(current, target, factor);
    }

    static glm::vec3 SmoothLerp(const glm::vec3& current, const glm::vec3& target, float speed, float dt)
    {
        const float factor = 1.0f - std::exp(-std::max(0.0f, speed) * std::max(0.0f, dt));
        return Lerp(current, target, factor);
    }
};
