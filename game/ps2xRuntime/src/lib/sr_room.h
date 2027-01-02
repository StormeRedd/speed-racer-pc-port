#pragma once
// The room where people meet before a race. One of them keeps it (the first who came); the others tell that one what they want,
// and hear how everything stands. All of it is done by the window, one step per picture.
#include "sr_online.h"
#include <cstdint>
#include <string>
#include <vector>
namespace srroom
{
    constexpr int kSeats = 8, kNick = 12, kSay = 72, kName = 24;
    constexpr int kTrackKinds = 10; // the six of the game and the four in space
    struct Rules // each number is the place of the choice in its list
    {
        uint8_t mode = 0, track = 0, route = 0, laps = 1, level = 0, weather = 0, physics = 0, open = 0, next = 0, music = 0; // music: of the game (0), one of ours by lot (1), or the one that was chosen (2 to 6); next: after a race another track is drawn (0) or it stays (1); open: 0 only with the code, 1 anybody, 2 with a password
    };
    enum Mark : uint8_t { kReady = 1, kBusy = 2, kStuck = 4, kOver = 8 }; // busy: loading, racing or on its way back; stuck: its game stands still, only the window goes on; over: it has finished the race
    struct Seat { bool used = false; std::string nick; int face = 0, car = -1, ping = -1; uint32_t title = 0; /* what stands under the nick, see sr_lobby_title.inl */ uint32_t paint = 0; /* of its car, see sr_garage.h */ uint32_t photo = 0; /* its own picture, see sr_photo.h; 0: a face of the game */ uint8_t marks = 0; bool ready() const { return marks & kReady; } bool busy() const { return marks & kBusy; } bool stuck() const { return marks & kStuck; } bool over() const { return marks & kOver; } };
    enum class Phase : uint8_t { Waiting, Counting, Racing };
    enum class Trouble { None, NotFound, Full, NickTaken, Closed, Lost, NoDoor, Version, Password, Expelled };
    struct Line { uint32_t id = 0; std::string nick, words; };
    // How a race ended, from the first to the last, as one of those who raced has seen it.
    struct Order { uint32_t race = 0; int count = 0; struct One { int who = -1, car = -1; bool there = false; } at[8]; }; // who: its seat, -1 a driver of the game; there: it did cross the line
    // The championship: four races, the points add up. One line for each person, by the nick, and for each driver of the game, by the car.
    enum Mode : uint8_t { kQuick = 0, kSurvival = 1, kChampionship = 2, kModeCount = 3 };
    constexpr int kRounds = 4, kRows = 12; constexpr int kGiven[8] = {14, 10, 7, 5, 4, 2, 1, 0};
    struct Row { std::string nick; int face = 0, car = -1; bool person = false; int got[kRounds] = {-1, -1, -1, -1}; int sum() const { int n = 0; for (const int g : got) n += g > 0 ? g : 0; return n; } };
    struct View
    {
        bool in = false, host = false, searching = false; int me = -1, keeper = -1, people = 0;
        std::string code, name, pass; bool quick = false; float botsIn = -1.0f; Rules rules; // quick: made by the quick match; botsIn: seconds until it starts with bots alone
        Seat seats[kSeats]; Phase phase = Phase::Waiting; float startsIn = 0.0f, nextIn = -1.0f; /* all have finished: seconds until everybody goes to the next race; -1: not yet */ uint32_t race = 0, dice = 0; uint8_t racers = 0; // racers: who is in the race that runs
        int places[8] = {-1, -1, -1, -1, -1, -1, -1, -1}, cars[8] = {-1, -1, -1, -1, -1, -1, -1, -1}; uint8_t open = 0; int nextTrack = -1, nextRoute = 0; // the track that was drawn for the next race; of that race: where each seat drives, the car of each place, and which places somebody may still take
        std::vector<Line> talk;
        int round = 0, tracks[kRounds] = {-1, -1, -1, -1}; std::vector<Row> table; // the race of the championship that runs or comes next, from 1; 5: it is decided; the best comes first
    };
    struct Me { std::string nick; int face = 0, car = -1; uint32_t paint = 0, photo = 0, title = 0; bool ready = false, busy = false, stuck = false, over = false; Order order; };

    bool open();                               // the door of this computer
    void tick(const Me &me);                   // once per picture; sends and hears
    void create(const Rules &rules, const std::string &name, const std::string &pass, const Me &me);
    // The rooms that can be found now.
    struct Found { sronline::Address at; uint64_t id = 0; std::string name, host; Rules rules; int people = 0, ping = -1, open = 0; bool racing = false, locked = false, quick = false; double seen = 0.0; };
    void browse(bool on);
    const std::vector<Found> &rooms();
    void enter(const Found &room, const std::string &pass, const Me &me);
    void accept(const Found &room, const std::string &code, const Me &me); // somebody called me: the code opens it
    uint64_t id();                             // of the room where I am, 0: none
    sronline::Address keeper();                // who keeps it; nothing when it is me
    void join(const std::string &code, const Me &me, int mode = kQuick); // empty: any room that is open for the quick match
    void rules(const Rules &rules, const std::string &name, const std::string &pass); // by the one who keeps it
    void field(const int (&cars)[8], uint8_t open); // how the race stands, by the one who keeps the room
    void leave();
    void expel(const std::string &nick);       // by the one who keeps it, out of a room of its own: that person cannot come back to this room
    void say(const std::string &words);
    const View &view();
    Trouble trouble();                         // since the last call
    std::string found();                       // who keeps the room that was asked for by its code
    void look(const std::string &code);        // is there one? the answer comes in found()
    std::array<sronline::Address, 8> others(); // of the race
    std::array<sronline::Address, 8> seatsNow(); // where everybody of the room is
}
