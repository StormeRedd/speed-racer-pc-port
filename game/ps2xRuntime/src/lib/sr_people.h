#pragma once
// Who else is there now: people of the same net, or of the whole world when the meeting place on the internet is known.
// Friends, messages, invitations and the points of everybody. All of it is done by the window, one step per picture.
#include "sr_online.h"
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
namespace srpeople
{
    enum State : uint8_t { Menus, InRoom, Racing, Alone, Gone = 255 }; // Alone: races by itself
    struct Person
    {
        uint64_t id = 0; std::string nick; int face = 0; uint32_t points = 0, wins = 0, races = 0;
        uint8_t state = Gone, open = 0, people = 0, track = 0; bool free = false;             // open: 0 private, 1 anybody, 2 with a password; free: there is a place in the race that runs
        uint64_t room = 0; sronline::Address keeper; std::string name, code, land;            // of its room; code: only in an invitation; land: the country, two letters, when it wants it to be seen
        int ping = -1, place = 0; bool friendly = false, blocked = false, asked = false, keeps = false; double seen = 0.0; // asked: I asked it to be a friend
        bool here() const { return state != Gone; }
        bool in() const { return state == InRoom || state == Racing; }
        bool enters() const { return in() && open != 0 && people < 8 && (state != Racing || free); }
    };
    struct Self { std::string nick; int face = 0; uint8_t state = Menus, open = 0, people = 0, track = 0; bool free = false; uint64_t room = 0; sronline::Address keeper; std::string name, code, land; };
    struct Line { bool mine = false; std::string words; int state = 0; uint32_t number = 0; }; // state of mine: 0 on its way, 1 came, 2 waits for the person, 3 did not come
    enum What : uint8_t { Say = 1, Invite, Ask, Yes, No, Remove };
    struct Event { What what = Say; Person who; std::string words; double at = 0.0; };

    void profile(const std::filesystem::path &file);   // where friends and points are kept
    void place(const std::string &address);            // the meeting place on the internet, "name:port"; empty: only this net
    void tick(const Self &me, bool eager = true);      // once per picture, when the door is open; eager: somebody waits on the screen
    void look(bool on);                                // the lists are on the screen
    bool waiting(); // the meeting place is wanted, and does not answer
bool world();                                      // the meeting place answers
    bool taken();                                      // ... and says that my nick is somebody else's; once
    const Person &me();                                // my points and my place in the ranking
    int online();                                      // how many there are, without me
    const std::vector<Person> &around();               // who is there now
    const std::vector<Person> &friends();              // there or not
    const std::vector<Person> &ranking();              // the best first, me too
    const Person *find(uint64_t id);
    std::vector<Line> &talk(uint64_t id);
    int unread(uint64_t id = 0);                       // 0: of everybody
    void read(uint64_t id);

    void say(uint64_t id, const std::string &words);
    void invite(uint64_t id);                          // to the room where I am
    void ask(uint64_t id);                             // to be a friend
    bool askNick(const std::string &nick);             // the same by the name; false: nobody of that name is there
    void unfriend(uint64_t id);
    void block(uint64_t id, bool on);
    bool next(Event &e);                               // what came
    void answer(const Event &e, bool yes);
    void raced(uint32_t race, const std::vector<std::pair<std::string, int>> &places, int mine); // how a race of two people or more ended: nicks and places, 0 the first

    // By the way out and in (sr_online.cpp). People of the meeting place have addresses of their own, 240.x.y.z.
    inline bool beyond(uint32_t ip) { return (ip & 0xFFu) == 240u; }
    void everywhere(const void *data, size_t size);
    void carry(const sronline::Address &to, const void *data, size_t size, bool both = false); // both: straight and through the meeting place, when nothing came back
    bool straight(const sronline::Address &to); // not through the meeting place
    std::string way(const sronline::Address &to); // for the record: how one is reached
    int came(sronline::Address &from, char *data, int size); // the size of what is in it for the room or the race, or 0
}
