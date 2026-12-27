#pragma once

#include <algorithm>

namespace Protocol
{
    struct PlayerFeedback
    {
        static constexpr float HitDuration = 0.55f;
        static constexpr float FallDuration = 1.1f;

        float hitTime = 0.0f;
        float fallTime = 0.0f;
        float fallStartHeight = 1.6f;
        bool dying = false;

        void Hit(bool lethal, float eyeHeight)
        {
            hitTime = HitDuration;
            if (lethal && !dying)
            {
                dying = true;
                fallTime = 0.0f;
                fallStartHeight = eyeHeight;
            }
        }

        void Update(float dt)
        {
            hitTime = std::max(0.0f, hitTime - dt);
            if (dying)
                fallTime = std::min(FallDuration, fallTime + dt);
        }

        float FallProgress() const
        {
            const float t = std::clamp(fallTime / FallDuration, 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }
    };
}
