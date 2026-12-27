#include "../src/ProtocolPerformance.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>

static void Require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

int main()
{
    using namespace std::chrono;
    try
    {
        Protocol::PerformanceMetrics metrics(4);
        const auto start = Protocol::PerformanceMetrics::Clock::time_point{};
        Require(metrics.NeedsSample(start), "Initial CPU sample was not requested");
        metrics.RecordFrame(start, nanoseconds(0));
        Require(!metrics.Fps() && !metrics.CpuPercent(), "Initial readings were fabricated");
        for (int i = 1; i < 5; ++i)
        {
            const auto time = start + milliseconds(i * 100);
            Require(!metrics.NeedsSample(time), "Sample was requested too early");
            metrics.RecordFrame(time, std::nullopt);
        }
        Require(metrics.NeedsSample(start + milliseconds(500)), "CPU sample was not requested");
        metrics.RecordFrame(start + milliseconds(500), milliseconds(200));
        Require(metrics.Fps() && std::abs(*metrics.Fps() - 10.0) < 1e-6 &&
                metrics.CpuPercent() && std::abs(*metrics.CpuPercent() - 10.0) < 1e-6,
                "FPS or normalized process CPU calculation is wrong");
        metrics.RecordFrame(start + milliseconds(2500), milliseconds(400));
        Require(metrics.Fps() && std::abs(*metrics.Fps() - 0.5) < 1e-6 &&
                metrics.CpuPercent() && std::abs(*metrics.CpuPercent() - 2.5) < 1e-6,
                "Long frames were clamped or CPU usage was miscalculated");
        metrics.RecordFrame(start + milliseconds(3000), std::nullopt);
        Require(metrics.Fps() && !metrics.CpuPercent(), "A failed CPU sample was not surfaced");
        metrics.RecordFrame(start + milliseconds(3500), milliseconds(450));
        Require(!metrics.CpuPercent(), "CPU usage was calculated without a baseline");
        metrics.RecordFrame(start + milliseconds(4000), milliseconds(500));
        Require(metrics.CpuPercent() && std::abs(*metrics.CpuPercent() - 2.5) < 1e-6,
                "CPU sampling did not recover");
        metrics.RecordFrame(start + milliseconds(4500), milliseconds(100));
        Require(!metrics.CpuPercent() && metrics.CpuCounterRegressed(),
                "A backwards CPU counter was not reported");
        Protocol::PerformanceMetrics unknownProcessors(0);
        unknownProcessors.RecordFrame(start, nanoseconds(0));
        unknownProcessors.RecordFrame(start + milliseconds(500), milliseconds(200));
        Require(unknownProcessors.Fps() && !unknownProcessors.CpuPercent(),
                "Unknown processor count produced a CPU percentage");

        Protocol::PerformanceMonitor monitor;
        monitor.Frame();
        const auto deadline = steady_clock::now() + milliseconds(650);
        volatile std::uint64_t work = 0;
        while (steady_clock::now() < deadline)
            ++work;
        monitor.Frame();
        Require(monitor.Metrics().Fps() && *monitor.Metrics().Fps() < 4 &&
                monitor.Metrics().CpuPercent() && *monitor.Metrics().CpuPercent() > 0,
                "Real process timing did not produce live readings");
        std::cout << "Protocol performance tests passed.\n";
        return 0;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "Protocol performance tests failed: " << exception.what() << '\n';
        return 1;
    }
}
