#ifndef SR_WAITER_H
#define SR_WAITER_H
// A condition variable for one waiting thread whose time limit is kept to a fraction of a millisecond.
// The standard one wakes on Windows' own tick (up to 15.6 ms late), which costs pictures.
#include <chrono>
#include <mutex>
class SrWaiter
{
public:
    SrWaiter();
    ~SrWaiter();
    SrWaiter(const SrWaiter &) = delete;
    SrWaiter &operator=(const SrWaiter &) = delete;
    void notify_one();
    void notify_all() { notify_one(); }
    template <class Ready> void wait(std::unique_lock<std::mutex> &lock, Ready ready)
    {
        while (!ready())
            sleep(lock, nullptr);
    }
    template <class Ready> bool wait_until(std::unique_lock<std::mutex> &lock, std::chrono::steady_clock::time_point limit, Ready ready)
    {
        while (!ready())
        {
            if (std::chrono::steady_clock::now() >= limit)
                return ready();
            sleep(lock, &limit);
        }
        return true;
    }
private:
    void sleep(std::unique_lock<std::mutex> &lock, const std::chrono::steady_clock::time_point *limit);
    void *m_event, *m_timer;
};
void srSleepUntil(std::chrono::steady_clock::time_point limit); // the same precision for a plain sleep
#endif
