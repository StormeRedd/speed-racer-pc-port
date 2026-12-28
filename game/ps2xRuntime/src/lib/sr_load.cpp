#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>
#pragma comment(lib, "pdh.lib")
#include "sr_load.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace
{
    using Clock = std::chrono::steady_clock;
    std::mutex g_lock;
    std::condition_variable g_signal;
    srload::Numbers g_numbers;
    std::thread g_thread;
    bool g_stop = false;
    std::atomic<int64_t> g_asked{0};

    uint64_t whole(const FILETIME &t) { return (uint64_t(t.dwHighDateTime) << 32) | t.dwLowDateTime; }

    // Every instance of a counter whose name starts the same way.
    bool values(PDH_HCOUNTER counter, std::vector<uint8_t> &room, std::vector<std::pair<std::wstring, double>> &out)
    {
        out.clear();
        DWORD bytes = 0, count = 0;
        if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &bytes, &count, nullptr) != static_cast<PDH_STATUS>(PDH_MORE_DATA))
            return false;
        room.resize(bytes + 4096u);
        bytes = static_cast<DWORD>(room.size());
        auto *items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W *>(room.data());
        if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &bytes, &count, items) != ERROR_SUCCESS)
            return false;
        for (DWORD i = 0; i < count; ++i)
            if (items[i].FmtValue.CStatus == PDH_CSTATUS_VALID_DATA || items[i].FmtValue.CStatus == PDH_CSTATUS_NEW_DATA)
                out.emplace_back(items[i].szName, items[i].FmtValue.doubleValue);
        return true;
    }

    void measure()
    {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        PDH_HQUERY query = nullptr;
        PDH_HCOUNTER engines = nullptr, memory = nullptr;
        if (PdhOpenQueryW(nullptr, 0, &query) == ERROR_SUCCESS)
        {
            if (PdhAddEnglishCounterW(query, L"\\GPU Engine(*)\\Utilization Percentage", 0, &engines) != ERROR_SUCCESS)
                engines = nullptr;
            if (PdhAddEnglishCounterW(query, L"\\GPU Adapter Memory(*)\\Dedicated Usage", 0, &memory) != ERROR_SUCCESS)
                memory = nullptr;
            PdhCollectQueryData(query);
        }
        std::vector<uint8_t> room;
        std::vector<std::pair<std::wstring, double>> list;
        FILETIME idle0 = {}, kernel0 = {}, user0 = {};
        GetSystemTimes(&idle0, &kernel0, &user0);
        std::unique_lock<std::mutex> lock(g_lock);
        while (!g_stop)
        {
            g_signal.wait_for(lock, std::chrono::seconds(1));
            if (g_stop)
                break;
            if (Clock::now().time_since_epoch().count() - g_asked.load() > std::chrono::duration_cast<Clock::duration>(std::chrono::seconds(3)).count())
                continue; // not on the screen
            lock.unlock();
            srload::Numbers n;
            FILETIME idle, kernel, user;
            if (GetSystemTimes(&idle, &kernel, &user))
            {
                const double all = static_cast<double>(whole(kernel) - whole(kernel0) + whole(user) - whole(user0));
                if (all > 0.0)
                    n.processor = static_cast<float>(100.0 * (1.0 - static_cast<double>(whole(idle) - whole(idle0)) / all));
                idle0 = idle;
                kernel0 = kernel;
                user0 = user;
            }
            MEMORYSTATUSEX status = {sizeof(status)};
            if (GlobalMemoryStatusEx(&status))
                n.memory = static_cast<float>(static_cast<double>(status.ullTotalPhys - status.ullAvailPhys) / (1024.0 * 1024.0 * 1024.0));
            if (query && PdhCollectQueryData(query) == ERROR_SUCCESS)
            {
                if (engines && values(engines, room, list))
                {
                    // "pid_1_luid_a_b_phys_0_eng_3_engtype_3D": added up over the programs, the busiest part counts.
                    std::map<std::wstring, double> parts;
                    for (const auto &item : list)
                        parts[item.first.substr(std::min(item.first.find(L"luid"), item.first.size()))] += item.second;
                    double most = 0.0;
                    for (const auto &part : parts)
                        most = std::max(most, part.second);
                    n.card = static_cast<float>(std::min(100.0, most));
                }
                if (memory && values(memory, room, list))
                {
                    double most = 0.0;
                    for (const auto &item : list)
                        most = std::max(most, item.second);
                    n.cardMemory = static_cast<float>(most / (1024.0 * 1024.0 * 1024.0));
                }
            }
            lock.lock();
            g_numbers = n;
        }
        lock.unlock();
        if (query)
            PdhCloseQuery(query);
    }
}

namespace srload
{
    Numbers now()
    {
        g_asked = Clock::now().time_since_epoch().count();
        std::lock_guard<std::mutex> lock(g_lock);
        if (!g_thread.joinable() && !g_stop)
            g_thread = std::thread(measure);
        return g_numbers;
    }

    void stop()
    {
        {
            std::lock_guard<std::mutex> lock(g_lock);
            g_stop = true;
        }
        g_signal.notify_all();
        if (g_thread.joinable())
            g_thread.join();
    }

    const char *systemFont()
    {
        static std::string path;
        if (path.empty())
        {
            char folder[MAX_PATH] = {};
            GetWindowsDirectoryA(folder, MAX_PATH);
            for (const char *name : {"\\Fonts\\bahnschrift.ttf", "\\Fonts\\seguisb.ttf", "\\Fonts\\arial.ttf"})
            {
                path = std::string(folder) + name;
                if (GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES)
                    break;
            }
        }
        return path.c_str();
    }
}
