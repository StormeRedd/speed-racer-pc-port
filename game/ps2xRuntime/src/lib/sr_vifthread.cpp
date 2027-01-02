#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "sr_vifthread.h"
#include "gs/sr_gpu.h"
#include "runtime/ps2_memory.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <immintrin.h>

namespace
{
    using Clock = std::chrono::steady_clock;
    std::thread g_thread;
    std::function<void(srvif::Job &)> g_run;
    std::function<void()> g_meanwhile;
    std::mutex g_lock;
    std::condition_variable g_wake, g_doneSignal;
    std::deque<srvif::Job> g_jobs;
    std::atomic<uint64_t> g_posted{0}, g_done{0};
    std::atomic<bool> g_on{false}, g_stop{false}, g_waiting{false};
    uint64_t g_lastVSync = 0; // number of the previous picture's job
    thread_local srvif::Job *t_job = nullptr;
    std::mutex g_poolLock;
    std::vector<std::vector<uint8_t>> g_pool;
    std::map<std::string, std::pair<uint64_t, double>> g_waits; // only the game's thread
    std::atomic<uint64_t> g_busyNanos{0};

    bool logging()
    {
        static const bool on = std::getenv("PS2X_PERF_LOG") != nullptr;
        return on;
    }

    void loop()
    {
        SetThreadDescription(GetCurrentThread(), L"Geometry");
        for (;;)
        {
            srvif::Job job;
            {
                std::unique_lock<std::mutex> lock(g_lock);
                if (g_jobs.empty())
                    g_wake.wait(lock, [] { return g_stop.load() || !g_jobs.empty(); });
                if (g_jobs.empty())
                    return;
                job = std::move(g_jobs.front());
                g_jobs.pop_front();
            }
            const auto t0 = Clock::now();
            t_job = &job;
            g_run(job);
            t_job = nullptr;
            srvif::recycle(std::move(job.data));
            for (srvif::Chain &chain : job.chains)
                srvif::recycle(std::move(chain.data));
            g_busyNanos += static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - t0).count());
            g_done.fetch_add(1, std::memory_order_seq_cst);
            if (g_waiting.load(std::memory_order_seq_cst))
            {
                std::lock_guard<std::mutex> lock(g_lock);
                g_doneSignal.notify_all();
            }
        }
    }

    void waitFor(uint64_t number, const char *why)
    {
        if (g_done.load(std::memory_order_acquire) >= number)
            return;
        const auto t0 = Clock::now();
        for (int spin = 0; spin < 4000 && g_done.load(std::memory_order_acquire) < number; ++spin)
            _mm_pause();
        if (g_done.load(std::memory_order_acquire) < number)
        {
            std::unique_lock<std::mutex> lock(g_lock);
            g_waiting.store(true, std::memory_order_seq_cst);
            const auto done = [&] { return g_done.load(std::memory_order_seq_cst) >= number; };
            // A long wait is the sound's hole: it is kept going meanwhile (Windows wakes this up every 2 to 15 thousandths of a second).
            while (!g_doneSignal.wait_for(lock, std::chrono::milliseconds(2), done))
                if (g_meanwhile) { lock.unlock(); g_meanwhile(); lock.lock(); }
            g_waiting.store(false);
        }
        // SR_GEOWAIT=<n>: after n waits, says where the next 12 come from.
        static const long skip = [] { const char *e = std::getenv("SR_GEOWAIT"); return e ? std::strtol(e, nullptr, 10) : -1L; }();
        static long seen = 0;
        if (skip >= 0 && ++seen > skip && seen <= skip + 12)
        {
            void *frames[14];
            const int count = CaptureStackBackTrace(1, 14, frames, nullptr);
            const char *base = reinterpret_cast<const char *>(GetModuleHandleA(nullptr));
            std::fprintf(stderr, "[geowait] %s", why);
            for (int i = 0; i < count; ++i)
                std::fprintf(stderr, " %llx", static_cast<unsigned long long>(reinterpret_cast<const char *>(frames[i]) - base));
            std::fputc('\n', stderr);
        }
        if (logging())
        {
            auto &w = g_waits[why];
            ++w.first;
            w.second += std::chrono::duration<double>(Clock::now() - t0).count();
        }
    }

    void report()
    {
        static auto last = Clock::now();
        static uint64_t jobs = 0, busy = 0;
        const auto now = Clock::now();
        const double seconds = std::chrono::duration<double>(now - last).count();
        if (seconds < 3.0)
            return;
        std::fprintf(stderr, "[geo] jobs/s=%.0f busy=%.0f%% waits:", (g_posted.load() - jobs) / seconds, (g_busyNanos.load() - busy) / seconds / 1e7);
        for (const auto &[why, w] : g_waits)
            std::fprintf(stderr, " %s %.0f/s %.1f%%", why.c_str(), w.first / seconds, w.second / seconds * 100.0);
        std::fputc('\n', stderr);
        g_waits.clear();
        jobs = g_posted.load();
        busy = g_busyNanos.load();
        last = now;
    }
}

namespace srvif
{
    Walk walk;

    void whileWaiting(std::function<void()> does) { g_meanwhile = std::move(does); }

    void start(std::function<void(Job &)> run)
    {
        const char *setting = std::getenv("SR_VIFTHREAD");
        if (g_on || !srgpu::on() || (setting && setting[0] == '0'))
            return;
        g_run = std::move(run);
        g_stop = false;
        g_thread = std::thread(loop);
        g_on = true;
    }

    void stop()
    {
        if (!g_on)
            return;
        {
            std::lock_guard<std::mutex> lock(g_lock);
            g_stop = true;
        }
        g_wake.notify_all();
        g_thread.join();
        g_on = false;
    }

    bool on() { return g_on.load(std::memory_order_relaxed) && t_job == nullptr; }
    Job *current() { return t_job; }
    bool idle() { return g_done.load(std::memory_order_acquire) == g_posted.load(std::memory_order_relaxed); }

    void post(Job &&job)
    {
        {
            std::lock_guard<std::mutex> lock(g_lock);
            g_jobs.push_back(std::move(job));
            g_posted.fetch_add(1, std::memory_order_seq_cst);
        }
        g_wake.notify_one();
    }

    void sync(const char *why)
    {
        if (!on() || idle())
            return;
        waitFor(g_posted.load(), why);
    }

    void vsync(const GSRegisters &regs, uint32_t field)
    {
        if (!on())
        {
            srgpu::vsync(&regs.pmode, field);
            return;
        }
        // Never more than one picture behind: the game may reuse what the picture before it was made from.
        waitFor(g_lastVSync, "picture");
        Job job;
        job.kind = Job::Kind::VSync;
        job.field = field;
        std::memcpy(job.privileged, &regs.pmode, sizeof(job.privileged)); // PMODE to BGCOLOR follow each other
        post(std::move(job));
        g_lastVSync = g_posted.load();
        if (logging())
            report();
    }

    // The pool is kept in order of size. Memory that is new costs more to touch than to copy into, so the big
    // ones must survive: a full pool lets go of its smallest.
    std::vector<uint8_t> buffer(size_t wanted)
    {
        std::vector<uint8_t> out;
        {
            std::lock_guard<std::mutex> lock(g_poolLock);
            if (!g_pool.empty())
            {
                auto at = g_pool.begin();
                while (at + 1 != g_pool.end() && at->capacity() < wanted)
                    ++at;
                out = std::move(*at);
                g_pool.erase(at);
            }
        }
        if (out.capacity() < wanted)
            out.reserve(wanted + wanted / 4u);
        return out;
    }

    void recycle(std::vector<uint8_t> &&used)
    {
        if (used.capacity() == 0u)
            return;
        used.clear();
        std::vector<uint8_t> gone; // let go of outside the lock
        std::lock_guard<std::mutex> lock(g_poolLock);
        auto at = g_pool.begin();
        while (at != g_pool.end() && at->capacity() < used.capacity())
            ++at;
        g_pool.insert(at, std::move(used));
        if (g_pool.size() > 32u)
        {
            gone = std::move(g_pool.front());
            g_pool.erase(g_pool.begin());
        }
    }
}
