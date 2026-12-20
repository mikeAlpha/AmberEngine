#include "SoundEngine.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#endif

namespace
{
    constexpr int SAMPLE_RATE = 22050;
    constexpr float TWO_PI = 6.28318530718f;

    float RandFloat()
    {
        return (static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX)) * 2.0f - 1.0f;
    }

    int16_t ClampSample(float v)
    {
        if (v > 1.0f) v = 1.0f;
        if (v < -1.0f) v = -1.0f;
        return static_cast<int16_t>(v * 30000.0f);
    }

    std::vector<int16_t> MakeNoiseBurst(float duration, float decay, float lpAlpha, float amp)
    {
        int n = static_cast<int>(duration * SAMPLE_RATE);
        std::vector<int16_t> out(n);
        float lp = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float t = static_cast<float>(i) / SAMPLE_RATE;
            lp = lp * (1.0f - lpAlpha) + RandFloat() * lpAlpha;
            float env = std::exp(-t * decay);
            out[i] = ClampSample(lp * env * amp);
        }
        return out;
    }
}

struct SoundEngine::Voice
{
#ifdef _WIN32
    WAVEHDR header{};
    std::vector<int16_t> data;
    bool inUse = false;
#endif
};

SoundEngine::SoundEngine()
{
    GenerateAllBuffers();
#ifdef _WIN32
    WAVEFORMATEX wfx{};
    wfx.wFormatTag = WAVE_FORMAT_PCM;
    wfx.nChannels = 1;
    wfx.nSamplesPerSec = SAMPLE_RATE;
    wfx.wBitsPerSample = 16;
    wfx.nBlockAlign = 2;
    wfx.nAvgBytesPerSec = SAMPLE_RATE * 2;

    HWAVEOUT hwo = nullptr;
    if (waveOutOpen(&hwo, WAVE_MAPPER, &wfx, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR)
    {
        m_WaveOut = hwo;
        m_Initialized = true;
        m_Voices.resize(8, nullptr);
        for (auto*& v : m_Voices)
            v = new Voice();
    }
#endif
}

SoundEngine::~SoundEngine()
{
#ifdef _WIN32
    if (m_WaveOut)
    {
        HWAVEOUT hwo = static_cast<HWAVEOUT>(m_WaveOut);
        waveOutReset(hwo);
        for (auto* v : m_Voices)
        {
            if (v)
            {
                if (v->header.dwFlags & WHDR_PREPARED)
                    waveOutUnprepareHeader(hwo, &v->header, sizeof(WAVEHDR));
                delete v;
            }
        }
        m_Voices.clear();
        waveOutClose(hwo);
        m_WaveOut = nullptr;
    }
#endif
}

void SoundEngine::GenerateAllBuffers()
{
    // Footsteps
    m_FootstepSoft.samples = MakeNoiseBurst(0.11f, 28.0f, 0.25f, 0.35f);
    m_FootstepHard.samples = MakeNoiseBurst(0.13f, 22.0f, 0.42f, 0.55f);

    // Pickaxe swing whoosh
    {
        int n = static_cast<int>(0.18f * SAMPLE_RATE);
        m_PickSwing.samples.resize(n);
        float lp = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float u = static_cast<float>(i) / n;
            lp = lp * 0.72f + RandFloat() * 0.28f;
            float env = std::sin(u * 3.14159f) * 0.42f;
            m_PickSwing.samples[i] = ClampSample(lp * env);
        }
    }

    // Pickaxe metallic hit + stone crack
    {
        int n = static_cast<int>(0.34f * SAMPLE_RATE);
        m_PickHit.samples.resize(n);
        float lp = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float t = static_cast<float>(i) / SAMPLE_RATE;
            lp = lp * 0.5f + RandFloat() * 0.5f;
            float ring = std::sin(TWO_PI * 1180.0f * t) * 0.35f * std::exp(-t * 14.0f)
                       + std::sin(TWO_PI * 2410.0f * t) * 0.22f * std::exp(-t * 22.0f);
            float crack = lp * 0.75f * std::exp(-t * 32.0f);
            m_PickHit.samples[i] = ClampSample((ring + crack) * 0.85f);
        }
    }

    // Ore shatter + crystalline chime
    {
        int n = static_cast<int>(0.65f * SAMPLE_RATE);
        m_OreBreak.samples.resize(n);
        float lp = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float t = static_cast<float>(i) / SAMPLE_RATE;
            lp = lp * 0.65f + RandFloat() * 0.35f;
            float rubble = lp * 0.75f * std::exp(-t * 7.5f);
            float chime = std::sin(TWO_PI * 660.0f * t) * 0.25f * std::exp(-t * 6.0f)
                        + std::sin(TWO_PI * 990.0f * t) * 0.18f * std::exp(-t * 8.0f);
            m_OreBreak.samples[i] = ClampSample(rubble + chime);
        }
    }

    // Creature low guttural growl
    {
        int n = static_cast<int>(1.15f * SAMPLE_RATE);
        m_Growl.samples.resize(n);
        float lp = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float t = static_cast<float>(i) / SAMPLE_RATE;
            float u = static_cast<float>(i) / n;
            float freq = 58.0f + 16.0f * std::sin(TWO_PI * 3.1f * t);
            float base = std::sin(TWO_PI * freq * t) + 0.5f * std::sin(TWO_PI * freq * 1.98f * t);
            lp = lp * 0.88f + RandFloat() * 0.12f;
            float env = std::sin(u * 3.14159f);
            m_Growl.samples[i] = ClampSample((base * 0.45f + lp * 0.55f) * env * 0.85f);
        }
    }

    // Creature shriek
    {
        int n = static_cast<int>(0.90f * SAMPLE_RATE);
        m_Scream.samples.resize(n);
        float phase = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float t = static_cast<float>(i) / SAMPLE_RATE;
            float u = static_cast<float>(i) / n;
            float freq = 720.0f - 360.0f * u + 85.0f * std::sin(TWO_PI * 24.0f * t);
            phase += TWO_PI * freq / SAMPLE_RATE;
            float harsh = std::sin(phase) + 0.6f * std::sin(phase * 1.49f) + RandFloat() * 0.35f;
            float env = std::min(1.0f, u * 12.0f) * std::exp(-t * 2.2f);
            m_Scream.samples[i] = ClampSample(harsh * 0.38f * env);
        }
    }

    // Heartbeat lub-dub
    {
        int n = static_cast<int>(0.55f * SAMPLE_RATE);
        m_Heartbeat.samples.resize(n);
        for (int i = 0; i < n; ++i)
        {
            float t = static_cast<float>(i) / SAMPLE_RATE;
            float lub = std::sin(TWO_PI * 52.0f * t) * std::exp(-t * 22.0f);
            float t2 = t - 0.19f;
            float dub = (t2 > 0.0f) ? std::sin(TWO_PI * 44.0f * t2) * std::exp(-t2 * 26.0f) * 0.72f : 0.0f;
            m_Heartbeat.samples[i] = ClampSample((lub + dub) * 0.90f);
        }
    }

    // Elevator warning bell
    {
        int n = static_cast<int>(1.4f * SAMPLE_RATE);
        m_ElevatorBell.samples.resize(n);
        for (int i = 0; i < n; ++i)
        {
            float t = static_cast<float>(i) / SAMPLE_RATE;
            float sig = std::sin(TWO_PI * 520.0f * t) * 0.45f * std::exp(-t * 2.8f)
                      + std::sin(TWO_PI * 1045.0f * t) * 0.28f * std::exp(-t * 3.8f)
                      + std::sin(TWO_PI * 1580.0f * t) * 0.16f * std::exp(-t * 5.2f);
            m_ElevatorBell.samples[i] = ClampSample(sig);
        }
    }

    // Elevator mechanical hum/chime
    {
        int n = static_cast<int>(1.8f * SAMPLE_RATE);
        m_ElevatorAscend.samples.resize(n);
        for (int i = 0; i < n; ++i)
        {
            float t = static_cast<float>(i) / SAMPLE_RATE;
            float u = static_cast<float>(i) / n;
            float env = std::min(1.0f, u * 6.0f) * (1.0f - u * 0.35f);
            float hum = std::sin(TWO_PI * (75.0f + 55.0f * u) * t) * 0.40f
                      + std::sin(TWO_PI * 150.0f * t) * 0.18f;
            m_ElevatorAscend.samples[i] = ClampSample(hum * env);
        }
    }

    m_ClickOn.samples = MakeNoiseBurst(0.035f, 80.0f, 0.75f, 0.55f);
    m_ClickOff.samples = MakeNoiseBurst(0.035f, 85.0f, 0.55f, 0.45f);
}

void SoundEngine::PlayBuffer(const SoundBuffer& buf, float volume, float /*pan*/)
{
    if (!m_Initialized || m_Muted || buf.samples.empty())
        return;

#ifdef _WIN32
    HWAVEOUT hwo = static_cast<HWAVEOUT>(m_WaveOut);
    // Reclaim finished voices and pick a free slot
    Voice* slot = nullptr;
    for (auto* v : m_Voices)
    {
        if (v->inUse && (v->header.dwFlags & WHDR_DONE))
        {
            waveOutUnprepareHeader(hwo, &v->header, sizeof(WAVEHDR));
            v->inUse = false;
        }
        if (!v->inUse && !slot)
            slot = v;
    }
    if (!slot)
        return;

    slot->data.resize(buf.samples.size());
    float vol = std::clamp(volume, 0.0f, 1.5f);
    for (size_t i = 0; i < buf.samples.size(); ++i)
    {
        int s = static_cast<int>(buf.samples[i] * vol);
        if (s > 32767) s = 32767;
        if (s < -32768) s = -32768;
        slot->data[i] = static_cast<int16_t>(s);
    }

    std::memset(&slot->header, 0, sizeof(WAVEHDR));
    slot->header.lpData = reinterpret_cast<LPSTR>(slot->data.data());
    slot->header.dwBufferLength = static_cast<DWORD>(slot->data.size() * sizeof(int16_t));
    if (waveOutPrepareHeader(hwo, &slot->header, sizeof(WAVEHDR)) == MMSYSERR_NOERROR)
    {
        if (waveOutWrite(hwo, &slot->header, sizeof(WAVEHDR)) == MMSYSERR_NOERROR)
            slot->inUse = true;
        else
            waveOutUnprepareHeader(hwo, &slot->header, sizeof(WAVEHDR));
    }
#else
    (void)volume;
#endif
}

void SoundEngine::PlayFootstep(bool crouching, bool sprinting)
{
    if (crouching)
        PlayBuffer(m_FootstepSoft, 0.28f);
    else if (sprinting)
        PlayBuffer(m_FootstepHard, 0.85f);
    else
        PlayBuffer(m_FootstepSoft, 0.52f);
}

void SoundEngine::PlayPickaxeSwing() { PlayBuffer(m_PickSwing, 0.55f); }
void SoundEngine::PlayPickaxeHit(float /*pitchScale*/) { PlayBuffer(m_PickHit, 0.85f); }
void SoundEngine::PlayOreBreak() { PlayBuffer(m_OreBreak, 0.92f); }
void SoundEngine::PlayCreatureGrowl(float volume, float /*pitch*/) { PlayBuffer(m_Growl, volume); }
void SoundEngine::PlayCreatureScream() { PlayBuffer(m_Scream, 0.88f); }
void SoundEngine::PlayHeartbeat(float intensity) { PlayBuffer(m_Heartbeat, std::clamp(intensity, 0.2f, 1.0f)); }
void SoundEngine::PlayElevatorBell() { PlayBuffer(m_ElevatorBell, 0.88f); }
void SoundEngine::PlayElevatorAscend() { PlayBuffer(m_ElevatorAscend, 0.72f); }
void SoundEngine::PlayFlashlightClick(bool on) { PlayBuffer(on ? m_ClickOn : m_ClickOff, 0.55f); }
