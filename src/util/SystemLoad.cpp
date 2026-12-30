#include "util/SystemLoad.hpp"
#include "util/SystemInfo.hpp"

#include <algorithm>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/resource.h>
#endif
#ifdef __APPLE__
#include <mach/mach.h>
#include <sys/sysctl.h>
#endif

namespace perlin::sysinfo {
    uint64_t UsedMemory() {
#if defined(__linux__)
        std::ifstream f("/proc/meminfo");
        std::string key;
        uint64_t kb = 0, total = 0;
        while (f >> key >> kb) {
            if (key == "MemTotal:")
                total = kb;
            else if (key == "MemAvailable:")
                return total > kb ? (total - kb) * 1024 : 0;
            f.ignore(256, '\n');
        }
        return 0;
#elif defined(_WIN32)
        MEMORYSTATUSEX m{};
        m.dwLength = sizeof(m);
        return GlobalMemoryStatusEx(&m) ? m.ullTotalPhys - m.ullAvailPhys : 0;
#elif defined(__APPLE__)
        vm_statistics64_data_t pages{};
        mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
        if (host_statistics64(mach_host_self(), HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&pages),
                              &count) != KERN_SUCCESS)
            return 0;
        return (uint64_t{pages.active_count} + pages.wire_count + pages.compressor_page_count) * vm_page_size;
#else
        return 0;
#endif
    }

    uint64_t UptimeSeconds() {
#if defined(__linux__)
        double seconds = 0;
        std::ifstream("/proc/uptime") >> seconds;
        return static_cast<uint64_t>(std::max(0.0, seconds));
#elif defined(_WIN32)
        return GetTickCount64() / 1000;
#elif defined(__APPLE__)
        timeval boot{};
        size_t size = sizeof(boot);
        if (sysctlbyname("kern.boottime", &boot, &size, nullptr, 0) != 0)
            return 0;
        return static_cast<uint64_t>(std::max<time_t>(0, std::time(nullptr) - boot.tv_sec));
#else
        return 0;
#endif
    }

    int UtcOffsetMinutes() {
        const std::time_t now = std::time(nullptr);
        std::tm local{}, utc{};
#ifdef _WIN32
        localtime_s(&local, &now);
        gmtime_s(&utc, &now);
#else
        localtime_r(&now, &local);
        gmtime_r(&now, &utc);
#endif
        const int minutes = (local.tm_hour - utc.tm_hour) * 60 + local.tm_min - utc.tm_min;
        const int days =
            local.tm_year != utc.tm_year ? local.tm_year - utc.tm_year : local.tm_yday - utc.tm_yday;
        return minutes + days * 24 * 60;
    }

    GpuLoadState GpuState() {
        GpuLoadState out;
#if defined(__linux__) && !defined(__ANDROID__)
        namespace fs = std::filesystem;
        std::error_code ec;
        int cards = 0;
        for (fs::directory_iterator it("/sys/class/drm", ec), end; !ec && it != end; it.increment(ec)) {
            const std::string name = it->path().filename().string();
            if (!name.starts_with("card") || name.contains('-'))
                continue;
            ++cards;
            float busy = 0;
            uint64_t memory = 0;
            if (std::ifstream(it->path() / "device/gpu_busy_percent") >> busy)
                out.load = std::clamp(busy / 100.0f, 0.0f, 1.0f);
            if (std::ifstream(it->path() / "device/mem_info_vram_total") >> memory)
                out.memory = memory;
        }
        if (cards != 1)
            return {};
#endif
        return out;
    }

    CpuMeter::CpuMeter() : last(Take()) {}

    CpuMeter::Sample CpuMeter::Take() {
        Sample out;
        out.at = std::chrono::steady_clock::now();
#ifdef _WIN32
        const auto seconds = [](const FILETIME& time) {
            return static_cast<double>((uint64_t{time.dwHighDateTime} << 32) | time.dwLowDateTime) * 1e-7;
        };
        FILETIME idle{}, kernel{}, user{}, begun{}, ended{};
#ifndef PERLIN_UWP
        if (GetSystemTimes(&idle, &kernel, &user)) {
            out.total = seconds(kernel) + seconds(user);
            out.busy = out.total - seconds(idle);
        }
#endif
        if (GetProcessTimes(GetCurrentProcess(), &begun, &ended, &kernel, &user))
            out.process = seconds(kernel) + seconds(user);
#else
        rusage usage{};
        if (getrusage(RUSAGE_SELF, &usage) == 0) {
            const auto seconds = [](const timeval& time) {
                return static_cast<double>(time.tv_sec) + static_cast<double>(time.tv_usec) * 1e-6;
            };
            out.process = seconds(usage.ru_utime) + seconds(usage.ru_stime);
        }
#if defined(__linux__)
        std::ifstream f("/proc/stat");
        std::string cpu;
        double value = 0, total = 0, idle = 0;
        // user, nice, system, idle, iowait, irq, softirq, steal
        if (f >> cpu && cpu == "cpu")
            for (int i = 0; i < 8 && f >> value; ++i) {
                total += value;
                if (i == 3 || i == 4)
                    idle += value;
            }
        if (total > 0) {
            out.total = total;
            out.busy = total - idle;
        }
#elif defined(__APPLE__)
        host_cpu_load_info_data_t ticks{};
        mach_msg_type_number_t count = HOST_CPU_LOAD_INFO_COUNT;
        if (host_statistics(mach_host_self(), HOST_CPU_LOAD_INFO, reinterpret_cast<host_info_t>(&ticks),
                            &count) == KERN_SUCCESS) {
            out.total = 0;
            for (const auto value : ticks.cpu_ticks)
                out.total += value;
            out.busy = out.total - ticks.cpu_ticks[CPU_STATE_IDLE];
        }
#endif
#endif
        return out;
    }

    CpuMeter::Load CpuMeter::Read() {
        constexpr double kShortest = 0.25; // seconds between two samples
        const Sample now = Take();
        const double passed = std::chrono::duration<double>(now.at - last.at).count();
        if (passed < kShortest)
            return load;
        load = {};
        if (now.total > last.total && last.total >= 0)
            load.system =
                static_cast<float>(std::clamp((now.busy - last.busy) / (now.total - last.total), 0.0, 1.0));
        if (now.process >= 0 && last.process >= 0)
            load.process = static_cast<float>(
                std::clamp((now.process - last.process) / (passed * std::max(1, CpuThreads())), 0.0, 1.0));
        last = now;
        return load;
    }
}
