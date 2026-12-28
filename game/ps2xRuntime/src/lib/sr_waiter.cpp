#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "sr_waiter.h"
#include <algorithm>
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x2
#endif

namespace
{
    HANDLE precise()
    {
        HANDLE t = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        return t ? t : CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS); // before Windows 10 1803
    }

    bool arm(HANDLE timer, std::chrono::steady_clock::time_point limit)
    {
        const auto left = std::chrono::duration_cast<std::chrono::nanoseconds>(limit - std::chrono::steady_clock::now()).count() / 100;
        LARGE_INTEGER due;
        due.QuadPart = -std::max<long long>(1, left);
        return SetWaitableTimerEx(timer, &due, 0, nullptr, nullptr, nullptr, 0) != FALSE;
    }
}

SrWaiter::SrWaiter() : m_event(CreateEventW(nullptr, FALSE, FALSE, nullptr)), m_timer(precise()) {}
SrWaiter::~SrWaiter()
{
    CloseHandle(m_event);
    CloseHandle(m_timer);
}
void SrWaiter::notify_one() { SetEvent(m_event); }

void SrWaiter::sleep(std::unique_lock<std::mutex> &lock, const std::chrono::steady_clock::time_point *limit)
{
    const HANDLE both[2] = {m_event, m_timer};
    const DWORD count = limit && arm(m_timer, *limit) ? 2u : 1u;
    lock.unlock();
    WaitForMultipleObjects(count, both, FALSE, limit && count == 1u ? 1u : INFINITE);
    lock.lock();
}

void srSleepUntil(std::chrono::steady_clock::time_point limit)
{
    thread_local const HANDLE timer = precise();
    if (std::chrono::steady_clock::now() < limit && arm(timer, limit))
        WaitForSingleObject(timer, INFINITE);
}
