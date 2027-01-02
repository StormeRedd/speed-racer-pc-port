#ifndef SR_VIFTHREAD_H
#define SR_VIFTHREAD_H
// The geometry unit and its packets run on their own thread, as they do on the console. The game's
// thread copies each transfer when it starts it, so nothing here reads the game's memory later.
// Whatever the game can observe (GS status, VIF1 registers, VU1 memory) waits for the work first.
// SR_VIFTHREAD=0 turns it off.
#include <cstdint>
#include <functional>
#include <vector>
struct GSRegisters;
namespace srvif
{
    struct Chain // what the game's VIF1 interrupt handler sends through the GIF in the middle of a transfer
    {
        bool served = false;
        std::vector<uint8_t> data;
    };
    struct Job
    {
        enum class Kind { Gif, Vif1, VSync, Weather } kind = Kind::Vif1;
        std::vector<uint8_t> data;
        std::vector<Chain> chains;
        size_t nextChain = 0;
        uint32_t fbrst = 0;
        uint32_t field = 0;
        uint64_t privileged[15] = {};
    };
    void start(std::function<void(Job &)> run);
    void whileWaiting(std::function<void()> does); // before start: called every few thousandths of a second while the game waits for this thread
    void stop();
    bool on();                       // the thread exists and the caller is not it
    Job *current();                  // the job being done, on that thread only
    bool idle();
    void post(Job &&job);
    void sync(const char *why);      // waits until everything posted is done
    void vsync(const GSRegisters &regs, uint32_t field);
    std::vector<uint8_t> buffer(size_t wanted = 0); // an empty one with room for that much; 0: a small one
    void recycle(std::vector<uint8_t> &&buffer);

    // Follows a VIF1 stream without doing it, to know where its interrupts are served.
    struct Walk
    {
        uint32_t cycle = 0;
        uint32_t image = 0;
    };
    extern Walk walk;
    void follow(const uint8_t *data, uint32_t bytes, Walk &walk, const std::function<void()> &serve);
}
#endif
