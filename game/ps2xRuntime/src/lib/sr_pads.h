#ifndef SR_PADS_H
#define SR_PADS_H
// Controllers through SDL3.dll (the same library the launcher uses), with vibration.
#include <cstdint>
#include <string>
namespace srpads
{
    bool start();                                   // false: no SDL3.dll, raylib reads them
    void stop();
    bool on();
    bool connected(int index);
    float value(int index, const std::string &name); // 0 to 1: "FaceSouth", "+LeftTrigger", "-LeftX"
    int player(int port);                           // the controller of player 1 (port 0) or 2; -1: none. Alone, player 1 has
                                                    // the one touched last, also when it was plugged in during the game.
    // Two players: what each one plays with. The device they chose their driver with is theirs.
    constexpr int kKeyboard = -1, kNothing = -2;    // or the number of a controller
    void claim(int port, int device);               // kNothing for both: a new game
    int owned(int port);
    int count();                                    // controllers have numbers below this
    // What the player touched last, for the pictures of the buttons. Called by the window, once per picture.
    enum class Device { Keyboard, PlayStation, Xbox };
    Device device(bool focused, bool keyboard);
    Device kind(int owned); // of a device that belongs to a player
    void rumble(int index, uint8_t large, bool small); // until the next call
}
#endif
