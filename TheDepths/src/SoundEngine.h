#pragma once

#include <cstdint>
#include <vector>

class SoundEngine
{
public:
    SoundEngine();
    ~SoundEngine();

    bool IsInitialized() const { return m_Initialized; }
    void SetMuted(bool muted) { m_Muted = muted; }
    bool IsMuted() const { return m_Muted; }

    void PlayFootstep(bool crouching, bool sprinting);
    void PlayPickaxeSwing();
    void PlayPickaxeHit(float pitchScale = 1.0f);
    void PlayOreBreak();
    void PlayCreatureGrowl(float volume = 0.65f, float pitch = 1.0f);
    void PlayCreatureScream();
    void PlayHeartbeat(float intensity = 0.7f);
    void PlayElevatorBell();
    void PlayElevatorAscend();
    void PlayFlashlightClick(bool on);

private:
    struct SoundBuffer
    {
        std::vector<int16_t> samples;
    };

    void PlayBuffer(const SoundBuffer& buf, float volume = 1.0f, float pan = 0.0f);
    void GenerateAllBuffers();

    bool m_Initialized = false;
    bool m_Muted = false;

    SoundBuffer m_FootstepSoft;
    SoundBuffer m_FootstepHard;
    SoundBuffer m_PickSwing;
    SoundBuffer m_PickHit;
    SoundBuffer m_OreBreak;
    SoundBuffer m_Growl;
    SoundBuffer m_Scream;
    SoundBuffer m_Heartbeat;
    SoundBuffer m_ElevatorBell;
    SoundBuffer m_ElevatorAscend;
    SoundBuffer m_ClickOn;
    SoundBuffer m_ClickOff;

    void* m_WaveOut = nullptr;
    struct Voice;
    std::vector<Voice*> m_Voices;
};
