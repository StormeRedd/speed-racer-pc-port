#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
// Speed Racer port: races with other people. Each computer drives its own car and tells the others where it is;
// there it takes the place of one of the game's own drivers.
namespace sronline
{
    bool on();                    // the race (this one or the next) is with others
    int me();                     // my number among the players
    bool theirs(uint32_t car);    // somebody else drives this car now
    int whoDrives(uint32_t car);  // the other player who drives it, or -1
    void strikes(const uint8_t *ram, uint32_t car, float hard, const float *from);  // a car of mine was struck: m/s, and from which side
    bool struck(const uint8_t *ram, uint32_t car, float &hard, float *from);        // one that somebody else drives was, as they say; once for each blow
    bool person(uint32_t car);    // the car of another player, not one of the drivers of the game

    // The way out and in, the same for the room and for the race.
    struct Address
    {
        uint32_t ip = 0; uint16_t port = 0; // as the network writes them
        bool operator==(const Address &o) const { return ip == o.ip && port == o.port; }
    };
    constexpr int kFirstPort = 47010, kPorts = 8; // where the games listen: the first one that is free
    using Heard = void (*)(const Address &from, const char *data, int size); // what is not of the race (it begins with "SRLB"), on the listening thread
    bool listenFor(Heard heard);
    bool local();                 // tests: nothing leaves this computer
    void send(const Address &to, const void *data, size_t size);
    void straight(const Address &to, const void *data, size_t size); // as it is, to that very address
    uint16_t port();              // where this game listens, as the network writes it
    double now();                 // seconds, the clock of the race

    void race(int me, const std::array<Address, 8> &others, uint32_t number, uint32_t dice, const std::array<int, 8> *places = nullptr); // the next race is with these (port 0: nobody); dice: the same luck for all; places: it already runs, and I come in where they say
    // While it runs: somebody takes the place of a driver of the game, or gives it back.
    struct Alone { unsigned race = 0; std::string cars[2]; }; Alone solo(); // the last race that began outside of the online: which one it was, and what the first two in it drive
    void chosen(const std::array<std::string, 8> &cars); // what each player of the next race drives, as the room knows it: if somebody is not heard, that will do
    unsigned missing();           // the players who are not at the start line yet, one bit each
    void joins(int who, const Address &at, int place);
    void leaves(int who);
    struct Place { char car[16] = {}; int who = -1; bool free = false; }; // free: somebody may still take it
    std::array<Place, 8> field();
    bool taking();                // I come in, and a driver of the game still has my car
    bool tooLate();               // ... and it crossed the line before I could
    bool drives(int who);         // that player has its car in hand
    bool over(int who);           // its race has ended
    int lap();                    // mine, from 1
    void alone();                 // and now nobody any more
    uint32_t dice();              // 0: every game has its own
    double since();               // seconds since the race began, the same for all; less than 0: not begun, or nobody else
    // Survival: a car that breaks is out. The last whole one wins, or, when the time is up, who has broken the most. It has no laps.
    void survival(bool on);       // the next race is one
    constexpr float kFight = 180.0f, kOut = 3000.0f; // seconds; totals above that: it broke (4000 less the seconds it held out), so that less is always better
    struct Fight
    {
        bool on = false, done = false; float left = kFight, ago = 0.0f; int alive = 8, mine = -1; // mine: my place; ago: seconds since it was decided
        struct One { bool out = false; float health = 1.0f, life = 0.0f, ago = 0.0f; int killer = -1, broke = 0, who = -1; char car[16] = {}; } cars[8]; // killer: the place of who broke it; ago: seconds since; broke: how many it has broken
    };
    Fight fight();
    void bots(const std::vector<std::string> &cars); // the game's own drivers of the next race, as far as they are free
    struct Final { bool known = false; float total = 0.0f, best = -1.0f; uint32_t points = 0; char car[16] = {}; int who = -1; }; // who: -1 a driver of the game
    std::array<Final, 8> finals();
    int ping(int who);            // ms, -1: not heard
    int stage();                  // of the race; from 8 on: the results
    bool begun();                 // the countdown has started
    void shows(const std::string &car);       // the game's own driver of the loading screen: is among those who race
    bool gone();                  // and nobody is waited for any more: 3, 2, 1
    bool loaded();                // the eight cars have been made
}
