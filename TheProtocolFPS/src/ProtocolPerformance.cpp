#include "ProtocolPerformance.h"

#include <iostream>
#include <string>
#include <thread>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <cstring>
#include <time.h>
#endif

namespace Protocol
{
    namespace
    {
        std::optional<PerformanceMetrics::CpuTime> ReadProcessCpu(std::string& error)
        {
#if defined(_WIN32)
            FILETIME creation, exit, kernel, user;
            if (!GetProcessTimes(GetCurrentProcess(), &creation, &exit, &kernel, &user))
            {
                error = "GetProcessTimes failed (error " + std::to_string(GetLastError()) + ").";
                return std::nullopt;
            }
            auto ticks = [](FILETIME value) {
                return (static_cast<unsigned long long>(value.dwHighDateTime) << 32) |
                       value.dwLowDateTime;
            };
            return std::chrono::nanoseconds((ticks(kernel) + ticks(user)) * 100);
#else
            timespec value{};
            if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &value) != 0)
            {
                error = "clock_gettime failed: " + std::string(std::strerror(errno));
                return std::nullopt;
            }
            return std::chrono::seconds(value.tv_sec) + std::chrono::nanoseconds(value.tv_nsec);
#endif
        }
    }

    PerformanceMetrics::PerformanceMetrics(unsigned int logicalProcessors)
        : m_LogicalProcessors(logicalProcessors)
    {
    }

    bool PerformanceMetrics::NeedsSample(Clock::time_point now) const
    {
        return !m_Started || now - m_LastSample >= std::chrono::milliseconds(500);
    }

    void PerformanceMetrics::RecordFrame(Clock::time_point now, std::optional<CpuTime> cpuTime)
    {
        if (!m_Started)
        {
            m_Started = true;
            m_LastSample = now;
            m_LastCpu = cpuTime;
            return;
        }
        ++m_Frames;
        if (!NeedsSample(now))
            return;
        const double seconds = std::chrono::duration<double>(now - m_LastSample).count();
        m_Fps = m_Frames / seconds;
        m_CpuPercent.reset();
        m_CpuCounterRegressed = m_LastCpu && cpuTime && *cpuTime < *m_LastCpu;
        if (m_LogicalProcessors && m_LastCpu && cpuTime && !m_CpuCounterRegressed)
        {
            const double cpuSeconds = std::chrono::duration<double>(*cpuTime - *m_LastCpu).count();
            m_CpuPercent = 100.0 * cpuSeconds / (seconds * m_LogicalProcessors);
        }
        m_LastSample = now;
        m_LastCpu = cpuTime;
        m_Frames = 0;
    }

    PerformanceMonitor::PerformanceMonitor()
        : m_LogicalProcessors(std::thread::hardware_concurrency()),
          m_Metrics(m_LogicalProcessors)
    {
        if (!m_LogicalProcessors)
        {
            m_CpuError = true;
            std::cerr << "[TheProtocolFPS] CPU usage unavailable: logical processor count is unknown.\n";
        }
    }

    void PerformanceMonitor::Frame()
    {
        const auto now = PerformanceMetrics::Clock::now();
        std::optional<PerformanceMetrics::CpuTime> cpu;
        if (m_LogicalProcessors && m_Metrics.NeedsSample(now))
        {
            std::string error;
            cpu = ReadProcessCpu(error);
            if (!cpu)
            {
                if (!m_CpuError)
                    std::cerr << "[TheProtocolFPS] CPU usage unavailable: " << error << '\n';
                m_CpuError = true;
            }
            else
                m_CpuError = false;
        }
        m_Metrics.RecordFrame(now, cpu);
        if (m_Metrics.CpuCounterRegressed())
        {
            if (!m_CpuError)
                std::cerr << "[TheProtocolFPS] CPU usage unavailable: process CPU time went backwards.\n";
            m_CpuError = true;
        }
    }
}
