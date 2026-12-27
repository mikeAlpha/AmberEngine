#pragma once

#include <chrono>
#include <optional>

namespace Protocol
{
    class PerformanceMetrics
    {
    public:
        using Clock = std::chrono::steady_clock;
        using CpuTime = std::chrono::nanoseconds;

        explicit PerformanceMetrics(unsigned int logicalProcessors);
        bool NeedsSample(Clock::time_point now) const;
        void RecordFrame(Clock::time_point now, std::optional<CpuTime> cpuTime);
        std::optional<double> Fps() const { return m_Fps; }
        std::optional<double> CpuPercent() const { return m_CpuPercent; }
        bool CpuCounterRegressed() const { return m_CpuCounterRegressed; }

    private:
        unsigned int m_LogicalProcessors;
        bool m_Started = false;
        Clock::time_point m_LastSample{};
        std::optional<CpuTime> m_LastCpu;
        unsigned int m_Frames = 0;
        std::optional<double> m_Fps;
        std::optional<double> m_CpuPercent;
        bool m_CpuCounterRegressed = false;
    };

    class PerformanceMonitor
    {
    public:
        PerformanceMonitor();
        void Frame();
        const PerformanceMetrics& Metrics() const { return m_Metrics; }
        bool CpuError() const { return m_CpuError; }

    private:
        unsigned int m_LogicalProcessors;
        PerformanceMetrics m_Metrics;
        bool m_CpuError = false;
    };
}
