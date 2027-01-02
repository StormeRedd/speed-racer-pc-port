#pragma once
// The online part of the game's own menu: its screens over the game's picture, and how a race is opened and left from them.
#include <cstdint>
#include <string>
namespace srlobby
{
    // By the window, once per picture.
    void draw(int width, int height);
    void bye();                                 // the window closes: the others in the room hear it at once
    // By the game's thread.
    bool covers();                              // the screens are over the game: it gets no buttons
    bool closed();                              // they have just closed (says it once): what closed them is not for the game
    bool racing();                              // an online race: "start" is not the game's pause
    bool finished(); // an online race is over: its results, and the way back to the menus
    int step(); // tests: where the online screens are, 0 off to 7 on the way back to the main menu
    unsigned press();                           // what this program presses for the game (bits of the pad)
    void script(uint8_t *rdram, uint32_t text); // the game is about to run this text (0x15A2E0)
    bool menus();                               // one of the game's own menus is open, in the modern look
    bool masks();                               // what is drawn here covers the game's picture
    bool idle();                                // the menu waited for long: no demonstration now (0x434480)
    std::string weather(const std::string &own);
    bool better(bool own); // the improved handling: the room decides in its races
}
