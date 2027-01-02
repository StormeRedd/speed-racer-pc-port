#include "sr_room.h"
#include "sr_people.h"
#include "sr_far.h"
#include "sr_photo_net.h"
#include "sr_words.h"
#define NOMINMAX
#include <winsock2.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <mutex>
#include <random>

namespace srroom
{
namespace
{
    using sronline::Address;
    constexpr uint8_t VERSION = 11; // 11: the song of the race; 9: the track in space, which an older game does not have; 10: the four of them, and the titles
    enum Kind : uint8_t { Find = 1, Here, Enter, No, State, Mine, Talk, Bye, Want, Piece };
#pragma pack(push, 1)
    uint16_t testGroup() { static const uint16_t n = uint16_t(std::getenv("SR_GROUP") ? std::atoi(std::getenv("SR_GROUP")) : 0); return n; } // tests: copies of another group do not see each other; 0 for everybody else
    struct Head { char magic[4] = {'S', 'R', 'L', 'B'}; uint8_t version = VERSION, kind = 0; uint16_t none = testGroup(); };
    enum What : uint8_t { Code, Quick, List };
    struct FindP { Head h; char code[5] = {}; uint8_t what = Code, mode = 0; double sent = 0.0; };                                                     // is there a room of this name? (empty: any open one)
    // One lap of the worlds of ice, of the sun and of the black hole takes from seven minutes to a quarter of an hour: who comes there by lot runs one; afterwards the number that was chosen comes back.
    void fits(Rules &r) { static int full = -1; if (r.track >= 7) { if (r.laps > 0) full = r.laps; r.laps = 0; } else if (full >= 0) { r.laps = uint8_t(full); full = -1; } }
    struct HereP { Head h; uint64_t room = 0; char code[5] = {}, host[kNick + 1] = {}, name[2 * kName + 1] = {}; Rules rules; uint8_t people = 0, phase = 0, what = 0, quick = 0, open = 0; double sent = 0.0; };
    struct NoP { Head h; uint8_t why = 0; };
    struct MineP // a person, told again and again: also the way to come in
    {
        Head h; char code[5] = {}; uint64_t room = 0, pass = 0, key = 0; char nick[kNick + 1] = {}; uint8_t face = 0, car = 255, marks = 0; uint16_t ping = 0xFFFF; uint32_t paint = 0, photo = 0, title = 0; double sent = 0.0; uint32_t heardTalk = 0, said = 0; char words[kSay + 1] = {};
        uint32_t ended = 0; uint8_t orders = 0; struct EndP { uint8_t who = 255, car = 255, there = 0; } order[8]; // how the last race ended, as it was seen there
    };
    struct SeatP { uint8_t used = 0, face = 0, car = 255, marks = 0; uint16_t ping = 0xFFFF; uint32_t paint = 0, photo = 0, title = 0; char nick[kNick + 1] = {}; uint32_t ip = 0; uint16_t port = 0; };
    struct RowP { char nick[kNick + 1] = {}; uint8_t face = 0, car = 255, person = 0, got[kRounds] = {255, 255, 255, 255}; };
    struct StateP
    {
        Head h; uint32_t number = 0; char code[5] = {}, name[2 * kName + 1] = {}; Rules rules; uint8_t quick = 0, phase = 0, you = 0, keeper = 0, racers = 0; float startsIn = 0.0f; uint32_t race = 0, dice = 0, said = 0; double echo = 0.0, held = 0.0; uint8_t open = 0, places[8] = {}, cars[8] = {}, nextTrack = 255, nextRoute = 0; uint64_t lock = 0; uint8_t round = 0, rows = 0, tracks[kRounds] = {255, 255, 255, 255}; SeatP seats[kSeats]; RowP table[kRows]; // lock: the sealed password, for the one who keeps the room next
    };
    struct TalkP { Head h; uint8_t count = 0; struct One { uint32_t id = 0; char nick[kNick + 1] = {}, words[kSay + 1] = {}; } lines[5]; };
    struct WantP { Head h; uint32_t photo = 0, parts = 0; };                                             // which pieces of it are missing
    struct PieceP { Head h; uint32_t photo = 0; uint16_t size = 0; uint8_t part = 0; unsigned char data[1000] = {}; }; // size: of the whole photo
#pragma pack(pop)
    static_assert(sizeof(PieceP) < 1200 && srphoto::kMost <= 32u * 1000u);
    static_assert(sizeof(StateP) < 1200 && sizeof(TalkP) < 1200);

    struct Came { Address from; int size; char data[1200]; double when = 0.0; };
    double g_when = 0.0; // when the message that is being read arrived: the next picture may be long after that
    std::mutex g_lock;
    std::deque<Came> g_came;
    void heard(const Address &from, const char *data, int size)
    {
        if (size < int(sizeof(Head)) || size > 1200) return;
        std::lock_guard<std::mutex> hold(g_lock);
        if (g_came.size() < 400u) { g_came.push_back({from, size, {}, sronline::now()}); std::memcpy(g_came.back().data, data, size_t(size)); }
    }

    struct Person { uint64_t key = 0; Address at; double heard = 0.0, sent = 0.0; uint32_t said = 0, heardTalk = 0; };
    double g_joined[kSeats] = {};   // since when each one is in the race
    int g_cars[8] = {-1, -1, -1, -1, -1, -1, -1, -1}; uint8_t g_open = 0; // how the race stands in this game
    View g_view;
    Person g_people[kSeats];     // of the room that I keep
    Address g_seats[kSeats];     // where each one is
    Address g_keeper;            // of the room where I am
    Trouble g_trouble = Trouble::None;
    std::string g_wanted, g_looked, g_found; int g_mode = kQuick; // of the match that is looked for
    Order g_orders[kSeats]; struct Raced { std::string nick; int face = 0; } g_raced[kSeats]; // who was in the last race, even if it is gone
    bool g_door = false, g_asking = false, g_any = false;
    bool g_rested = false; // the race that comes was announced by the clock on the results
    double g_since = 0.0, g_asked = 0.0, g_told = 0.0, g_startAt = 0.0, g_restAt = 0.0, g_heard = 0.0, g_lookedAt = 0.0, g_talked = 0.0;
    uint64_t g_key = 0, g_id = 0, g_room = 0, g_pass = 0; // g_id: of the room that I keep; g_room: of the one I go to
    std::vector<Found> g_rooms; bool g_browse = false; double g_browsed = 0.0, g_aloneSince = 0.0, g_merged = 0.0;
    // The password itself does not travel.
    uint64_t sealed(const std::string &pass, uint64_t room) { uint64_t h = 14695981039346656037ull ^ room; for (int n = 0; n < 1000; ++n) for (const char c : pass) { h ^= static_cast<unsigned char>(c); h *= 1099511628211ull; h ^= h >> 29; } return h; }
    uint64_t g_lockOf = 0; double g_unproved = 0.0; // the sealed password of the room; since when I keep it without having heard anybody of it
    uint32_t g_number = 0, g_last = 0, g_said = 0, g_line = 0;
    std::string g_words;         // said, not heard yet
    std::deque<std::string> g_waiting;
    struct Out { std::string nick; uint64_t key = 0; }; std::vector<Out> g_expelled; // who was sent away from the room that I keep
    uint32_t g_told2 = 0;        // the picture of me that was told last
    int g_ping = -1;
    std::mt19937_64 &luck() { static std::mt19937_64 dice{(uint64_t(std::random_device{}()) << 32) ^ std::random_device{}()}; return dice; }

    // Which track comes next: all of them are seen before one comes again, and never the same twice in a row.
    std::vector<int> g_bag;
    int draw(int now)
    {
        if (g_bag.empty()) { for (int i = 0; i < kTrackKinds; ++i) g_bag.push_back(i); std::shuffle(g_bag.begin(), g_bag.end(), luck()); }
        size_t at = g_bag.size() - 1; if (g_bag[at] == now && at > 0) --at;
        const int t = g_bag[at]; g_bag.erase(g_bag.begin() + std::ptrdiff_t(at)); return t == now ? (t + 1 + int(luck()() % unsigned(kTrackKinds - 1))) % kTrackKinds : t;
    }

    // --- the championship
    void remember() { for (int i = 0; i < kSeats; ++i) if (g_view.seats[i].used && (g_view.racers & (1u << i))) g_raced[i] = {g_view.seats[i].nick, g_view.seats[i].face}; }
    void anew() { g_view.round = 0; g_view.table.clear(); for (int &t : g_view.tracks) t = -1; }
    void begins() // a race of it
    {
        for (Order &o : g_orders) o = {};
        if (g_view.rules.mode != kChampionship) { anew(); return; }
        if (g_view.round < 1 || g_view.round > kRounds) { anew(); g_view.round = 1; }
        g_view.tracks[g_view.round - 1] = g_view.rules.track % kTrackKinds;
        std::fprintf(stderr, "[room] championship: race %d of %d, %zu in the table\n", g_view.round, kRounds, g_view.table.size());
    }
    int another() // a track that this championship has not had
    {
        if (g_view.rules.mode != kChampionship || g_view.round >= kRounds) return draw(g_view.rules.track % kTrackKinds);
        std::vector<int> left; for (int t = 0; t < kTrackKinds; ++t) if (std::find(std::begin(g_view.tracks), std::end(g_view.tracks), t) == std::end(g_view.tracks)) left.push_back(t);
        return left.empty() ? draw(g_view.rules.track % kTrackKinds) : left[luck()() % left.size()];
    }
    // The points of the race that runs. Everybody tells how it ended; the one who has seen the most is believed. May be done again when more is known.
    bool scored(const Order &mine)
    {
        if (g_view.rules.mode != kChampionship || g_view.round < 1 || g_view.round > kRounds) return false;
        const Order *o = mine.race == g_view.race && mine.count > 0 ? &mine : nullptr;
        for (int i = 0; i < kSeats; ++i) if (i != g_view.me && g_orders[i].race == g_view.race && g_orders[i].count > (o ? o->count : 0)) o = &g_orders[i];
        if (!o) return false;
        const int column = g_view.round - 1; std::vector<Row> &all = g_view.table; std::vector<int> before; for (const Row &r : all) before.push_back(r.got[column]);
        for (Row &r : all) r.got[column] = -1;
        std::vector<bool> raced(all.size(), false);
        for (int k = 0; k < std::min(o->count, 8); ++k)
        {
            const auto &one = o->at[k]; const bool person = one.who >= 0 && one.who < kSeats && !g_raced[one.who].nick.empty(); size_t at = all.size();
            for (size_t i = 0; i < all.size(); ++i) if (person ? all[i].person && all[i].nick == g_raced[one.who].nick : !all[i].person && all[i].car == one.car) at = i;
            if (at == all.size()) { if (all.size() >= size_t(kRows)) continue; all.push_back({}); raced.push_back(false); before.push_back(-1); all[at].person = person; if (person) all[at].nick = g_raced[one.who].nick; }
            if (person) all[at].face = g_raced[one.who].face;
            all[at].car = one.car; all[at].got[column] = one.there ? kGiven[k] : 0; raced[at] = true;
        }
        bool other = before.size() != all.size(); for (size_t i = 0; i < all.size() && i < before.size(); ++i) other = other || before[i] != all[i].got[column];
        if (o->count >= 8) for (size_t i = all.size(); i-- > 0;) if (!raced[i] && !all[i].person) { all.erase(all.begin() + std::ptrdiff_t(i)); other = true; } // somebody has the place of that driver now
        // The best first; with the same points, who has won more, then who did better in the last race.
        const auto wins = [](const Row &r) { int n = 0; for (const int g : r.got) n += g == kGiven[0]; return n; };
        std::stable_sort(all.begin(), all.end(), [&](const Row &a, const Row &b) { return a.sum() != b.sum() ? a.sum() > b.sum() : wins(a) != wins(b) ? wins(a) > wins(b) : a.got[column] > b.got[column]; });
        if (other) g_told = 0.0;
        return true;
    }
    void ended(const Order &mine) // everybody is back from the race
    {
        if (!scored(mine)) return;
        std::string t; for (const Row &r : g_view.table) t += (t.empty() ? "" : ", ") + (r.person ? r.nick : "bot " + std::to_string(r.car)) + " " + std::to_string(r.sum()); std::fprintf(stderr, "[room] championship: race %d is over: %s\n", g_view.round, t.c_str());
        ++g_view.round;
    }

    template <size_t N> void put(char (&to)[N], const std::string &t) { std::memset(to, 0, N); std::memcpy(to, t.data(), std::min(t.size(), N - 1)); }
    template <size_t N> std::string got(const char (&from)[N]) { return std::string(from, strnlen(from, N - 1)); }
    // Only what the screens can write: no signs of control from the net.
    std::string clean(std::string t) { std::string o; for (const char c : t) if (static_cast<unsigned char>(c) >= 32u && c != 127) o += c; return o; }
    std::string clean(const char *t, size_t n) { return clean(std::string(t, strnlen(t, n))); }
    std::string nickOf(const char *t) { std::string o; for (size_t i = 0; i < size_t(kNick) && t[i]; ++i) { const char c = t[i]; if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-') o += c; } return o; }
    void everywhere(const void *data, size_t size)
    {
        srpeople::everywhere(data, size);
    }
    void ask(const std::string &code, What what, int mode = kQuick) { FindP p; p.h.kind = Find; put(p.code, code); p.what = what; p.mode = uint8_t(mode); p.sent = sronline::now(); everywhere(&p, sizeof p); }
    void say(Line line) { line.id = ++g_line; g_view.talk.push_back(line); if (g_view.talk.size() > 40u) g_view.talk.erase(g_view.talk.begin()); g_talked = 0.0; }
    void out(Trouble why) { leave(); g_trouble = why; }

    int seats() { int n = 0; for (const Seat &s : g_view.seats) n += s.used; return n; }
    bool free(int car, int but) { for (int i = 0; i < kSeats; ++i) if (i != but && g_view.seats[i].used && g_view.seats[i].car == car) return false; return true; }

    // --- of the one who keeps the room
    void tell(int to)
    {
        StateP p; p.h.kind = State; p.number = ++g_number; put(p.code, g_view.code); put(p.name, g_view.name); p.quick = g_view.quick; p.rules = g_view.rules; p.phase = uint8_t(g_view.phase); p.you = uint8_t(to); p.keeper = uint8_t(g_view.me);
        p.racers = g_view.racers; p.startsIn = g_view.phase == Phase::Racing ? g_view.nextIn : g_view.startsIn; p.race = g_view.race; p.dice = g_view.dice; p.said = g_people[to].said; p.echo = g_people[to].sent; p.held = sronline::now() - g_people[to].heard;
        p.lock = g_lockOf; p.nextTrack = uint8_t(g_view.nextTrack); p.nextRoute = uint8_t(g_view.nextRoute); p.open = g_view.open; for (int i = 0; i < 8; ++i) { p.places[i] = uint8_t(g_view.places[i]); p.cars[i] = uint8_t(g_view.cars[i]); }
        p.round = uint8_t(g_view.round); for (int i = 0; i < kRounds; ++i) p.tracks[i] = uint8_t(g_view.tracks[i]);
        for (const Row &r : g_view.table) if (p.rows < kRows) { RowP &o = p.table[p.rows++]; put(o.nick, r.nick); o.face = uint8_t(r.face); o.car = uint8_t(r.car); o.person = r.person; for (int i = 0; i < kRounds; ++i) o.got[i] = uint8_t(r.got[i]); }
        for (int i = 0; i < kSeats; ++i)
        {
            const Seat &s = g_view.seats[i]; SeatP &o = p.seats[i];
            if (!s.used) continue;
            o.used = 1; o.face = uint8_t(s.face); o.car = s.car < 0 ? 255u : uint8_t(s.car); o.paint = s.paint; o.photo = s.photo; o.title = s.title; o.marks = s.marks; o.ping = s.ping < 0 ? 0xFFFFu : uint16_t(std::min(s.ping, 9999)); put(o.nick, s.nick);
            const bool here = (ntohl(g_seats[i].ip) >> 24) == 127u && (ntohl(g_people[to].at.ip) >> 24) != 127u; // on my own computer: found where I am
            o.ip = i == g_view.me || here ? 0u : g_seats[i].ip; o.port = i == g_view.me ? 0u : g_seats[i].port;
        }
        sronline::send(g_people[to].at, &p, sizeof p);
    }
    void tellAll() { for (int i = 0; i < kSeats; ++i) if (i != g_view.me && g_view.seats[i].used) tell(i); g_told = sronline::now(); }
    void talk(int to)
    {
        TalkP p; p.h.kind = Talk;
        for (const Line &l : g_view.talk)
            if (l.id > g_people[to].heardTalk && p.count < 5) { auto &o = p.lines[p.count++]; o.id = l.id; put(o.nick, l.nick); put(o.words, l.words); }
        if (p.count) sronline::send(g_people[to].at, &p, sizeof p);
    }
    void refuse(const Address &to, Trouble why) { NoP p; p.h.kind = No; p.why = uint8_t(why); sronline::send(to, &p, sizeof p); }
    void person(const Address &from, const MineP &p)
    {
        const bool invited = got(p.code) == g_view.code;
        if ((!invited && p.room != g_id) || p.key == 0u) return;
        const std::string nick = nickOf(p.nick);
        int at = -1;
        for (int i = 0; i < kSeats; ++i) if (i != g_view.me && g_view.seats[i].used && g_people[i].key == p.key) at = i;
        for (int i = 0; i < kSeats && at < 0; ++i) // somebody who was here before I kept the room
            if (i != g_view.me && g_view.seats[i].used && g_people[i].key == 0u && g_view.seats[i].nick == nick) // the way to me may be another one than to the last who kept it
            {
                at = i; g_people[i].key = p.key; g_people[i].heardTalk = std::min(p.heardTalk, g_line); g_people[i].said = got(p.words).empty() ? p.said : p.said - 1u; g_unproved = 0.0;
                std::fprintf(stderr, "[room] %s stays with me, seat %d\n", nick.c_str(), i);
            }
        if (at < 0)
        {
            if (nick.empty()) return;
            for (const Out &o : g_expelled) if (o.nick == nick || o.key == p.key) return refuse(from, Trouble::Expelled);
            if (!invited && g_view.rules.open != 1 && (g_view.rules.open == 0 || p.pass != g_lockOf)) return refuse(from, Trouble::Password);
            for (const Seat &s : g_view.seats) if (s.used && s.nick == nick) return refuse(from, Trouble::NickTaken);
            for (int i = 0; i < kSeats && at < 0; ++i) if (!g_view.seats[i].used && !(g_view.racers & (1u << i))) at = i; // the seat of one who raced stays free while the race runs
            for (int i = 0; i < kSeats && at < 0; ++i) if (!g_view.seats[i].used) at = i;
            if (at < 0) return refuse(from, Trouble::Full);
            g_people[at] = {}; g_people[at].key = p.key; g_people[at].heardTalk = g_line;
            g_view.racers &= uint8_t(~(1u << at)); g_view.places[at] = -1; g_view.seats[at] = {}; g_view.seats[at].used = true; g_view.seats[at].nick = nick;
            if (g_view.phase == Phase::Counting) g_view.phase = Phase::Waiting;
            say({0, "", srwords::notice(srwords::CameIn, nick)});
            std::fprintf(stderr, "[room] %s came in, seat %d\n", nick.c_str(), at);
        }
        Person &o = g_people[at]; Seat &s = g_view.seats[at];
        o.at = from; g_seats[at] = from; o.heard = g_when; if (p.sent < o.sent) return; // an old one
        o.sent = p.sent; o.heardTalk = std::max(o.heardTalk, std::min(p.heardTalk, g_line));
        bool other = false;
        const auto set = [&](auto &to, auto v) { if (to != v) { to = v; other = true; } };
        if (!nick.empty() && nick != s.nick && g_view.phase == Phase::Waiting) { bool mine = true; for (int i = 0; i < kSeats; ++i) if (i != at && g_view.seats[i].used && g_view.seats[i].nick == nick) mine = false; if (mine) set(s.nick, nick); }
        set(s.face, int(p.face) % 25); set(s.photo, p.photo); set(s.title, p.title);
        if (g_view.phase != Phase::Racing || !s.busy())
            if (const int car = p.car < 25u ? int(p.car) : -1; car != s.car && free(car, at)) set(s.car, car); // the first to choose keeps it
        if (s.car >= 0 && s.car == int(p.car)) set(s.paint, p.paint); else set(s.paint, 0u);
        set(s.marks, uint8_t(p.marks & (s.car < 0 ? kBusy | kStuck | kOver : (kReady | kBusy | kStuck | kOver))));
        s.ping = p.ping == 0xFFFFu ? -1 : int(p.ping);
        if (p.ended == g_view.race && p.ended && p.orders <= 8u) { Order &q = g_orders[at]; q.race = p.ended; q.count = p.orders; for (int k = 0; k < q.count; ++k) q.at[k] = {p.order[k].who < kSeats ? int(p.order[k].who) : -1, p.order[k].car < 25u ? int(p.order[k].car) : -1, p.order[k].there != 0}; }
        if (p.said == o.said + 1u) { o.said = p.said; if (const std::string w = clean(p.words, kSay); !w.empty()) say({0, s.nick, w}); other = true; }
        if (other) g_told = 0.0;
    }
    void keep(const Me &me, double now)
    {
        Seat &s = g_view.seats[g_view.me];
        const uint8_t marks = uint8_t((me.ready && s.car >= 0 ? kReady : 0) | (me.busy ? kBusy : 0) | (me.stuck ? kStuck : 0) | (me.over ? kOver : 0));
        if (s.nick != me.nick || s.face != me.face || s.photo != me.photo || s.title != me.title || s.marks != marks) g_told = 0.0;
        if (me.car != s.car && free(me.car, g_view.me)) { s.car = me.car; g_told = 0.0; }
        if (const uint32_t paint = s.car == me.car ? me.paint : 0u; paint != s.paint) { s.paint = paint; g_told = 0.0; }
        s.nick = me.nick; s.face = me.face; s.photo = me.photo; s.title = me.title; s.marks = marks; s.ping = 0;
        while (!g_waiting.empty()) { say({0, me.nick, g_waiting.front()}); g_waiting.pop_front(); }
        for (int i = 0; i < kSeats; ++i)
            if (i != g_view.me && g_view.seats[i].used && now - g_people[i].heard > 8.0)
            {
                std::fprintf(stderr, "[room] %s is gone\n", g_view.seats[i].nick.c_str());
                say({0, "", srwords::notice(srwords::Left, g_view.seats[i].nick)}); g_view.seats[i] = {}; g_people[i] = {}; g_told = 0.0;
            }
        if (g_unproved > 0.0 && now - g_unproved > 8.0) return out(Trouble::Lost); // nobody follows: it is my own net that is gone
        // The quick match does not wait for ever: after a while it starts with the bots.
        static const double wait = std::getenv("SR_BOTSAFTER") ? std::atof(std::getenv("SR_BOTSAFTER")) : 0.0; const double patience = wait > 0.0 ? wait : srpeople::world() || srfar::net() == srfar::Net::Off ? 20.0 : 40.0; // from house to house it takes longer to find each other
        if (seats() > 1) g_aloneSince = now;
        g_view.botsIn = g_view.quick && seats() == 1 ? float(std::max(0.0, patience - (now - g_aloneSince))) : -1.0f;
        // All ready, two people at least: three seconds more, and off they go.
        // Who is still in a race that ended for the room, or whose game stands still, does not hold the others: it comes in when it is back.
        bool all = true, busy = false; int free = 0;
        for (int i = 0; i < kSeats; ++i)
            if (const Seat &q = g_view.seats[i]; q.used)
            {
                if (!q.busy()) { ++free; all = all && q.ready(); }
                busy = busy || (q.busy() && !q.stuck() && (g_view.racers & (1u << i)));
            }
        static const int needed = std::getenv("SR_ALONEROOM") ? 1 : 2; // tests: a room of one
        if (g_view.phase == Phase::Waiting && all && free > 0 && (free >= needed || (g_view.quick && g_view.botsIn == 0.0f))) { g_view.phase = Phase::Counting; g_startAt = now + (g_rested ? 1.0 : 3.0); g_told = 0.0; }
        else if (g_view.phase == Phase::Counting && !all) { g_view.phase = Phase::Waiting; g_told = 0.0; }
        g_view.startsIn = g_view.phase == Phase::Counting ? float(std::max(0.0, g_startAt - now)) : 0.0f;
        if (g_view.phase == Phase::Counting && now >= g_startAt)
        {
            if (const char *const at = std::getenv("SR_TESTTRACK")) { int t = 0, r = 0; std::sscanf(at, "%d,%d", &t, &r); g_view.rules.track = uint8_t(t); g_view.rules.route = uint8_t(r); if (t >= 6) g_view.rules.laps = 0; } if (const char *const at = std::getenv("SR_TESTLEVEL")) g_view.rules.level = uint8_t(std::atoi(at)); // tests
            g_view.phase = Phase::Racing; g_view.race = std::max(uint32_t(std::time(nullptr)), g_view.race + 1u); g_view.dice = uint32_t(luck()()) | 1u; g_view.racers = 0; g_view.open = 0; int n = 0;
            for (int i = 0; i < kSeats; ++i) { g_view.places[i] = -1; g_view.cars[i] = -1; if (g_view.seats[i].used && !g_view.seats[i].busy()) { g_view.places[i] = n++; g_joined[i] = now; g_view.racers |= uint8_t(1u << i); g_view.seats[i].marks |= kBusy; } }
            remember(); begins();
            if (g_view.rules.mode == kChampionship) g_view.rules.next = 0;
            g_view.nextTrack = -1; if (g_view.rules.next == 0) { g_view.nextTrack = another(); g_view.nextRoute = int(luck()() % 6u); if (const char *const from = std::getenv("SR_TESTNEXT")) { static int n = std::atoi(from); g_view.nextTrack = n / 6 % 6; g_view.nextRoute = n % 6; ++n; } std::fprintf(stderr, "[room] next: track %d, route %d\n", g_view.nextTrack, g_view.nextRoute); }
            g_since = now; g_told = 0.0; g_restAt = 0.0; g_rested = false; g_view.nextIn = -1.0f;
            std::fprintf(stderr, "[room] race %u with %d people of %d\n", g_view.race, free, seats());
        }
        else if (g_view.phase == Phase::Racing && now - g_since > 4.0 && !busy) { ended(me.order); if (g_view.nextTrack >= 0 && g_view.rules.next == 0) { g_view.rules.track = uint8_t(g_view.nextTrack); g_view.rules.route = uint8_t(g_view.nextRoute); fits(g_view.rules); say({0, "", srwords::notice(srwords::Drawn)}); } g_view.nextTrack = -1; g_view.phase = Phase::Waiting; g_rested = g_restAt > 0.0 && now >= g_restAt; g_restAt = 0.0; g_view.nextIn = -1.0f; g_view.racers = 0; g_view.open = 0; g_told = 0.0; } // everybody is back
        else if (g_view.phase == Phase::Racing)
        {
            remember(); scored(me.order);
            // All who raced have finished: a clock for everybody, and then all of them go on to the next track.
            // Who has gone away, or whose game stands still, is not waited for.
            bool over = now - g_since > 4.0 || g_restAt > 0.0; int left = 0;
            for (int i = 0; i < kSeats; ++i) if (const Seat &q = g_view.seats[i]; (g_view.racers & (1u << i)) && q.used && q.busy() && !q.stuck()) { ++left; over = over && q.over(); }
            static const double rest = std::getenv("SR_TESTREST") ? std::atof(std::getenv("SR_TESTREST")) : 15.0;
            if (!left || !over) { if (g_restAt > 0.0 && left) { g_restAt = 0.0; g_told = 0.0; } }
            else if (g_restAt == 0.0) { g_restAt = now + rest; g_told = 0.0; std::fprintf(stderr, "[room] all have finished: the next race in %.0f s\n", rest); }
            g_view.nextIn = g_restAt > 0.0 ? float(std::max(0.0, g_restAt - now)) : -1.0f;
            if (g_open != g_view.open) g_told = 0.0;
            g_view.open = g_open; std::copy(std::begin(g_cars), std::end(g_cars), std::begin(g_view.cars));
            for (int i = 0; i < kSeats; ++i)
            {
                Seat &q = g_view.seats[i]; const uint8_t bit = uint8_t(1u << i);
                if (g_view.racers & bit) // has it left the race? Then a driver of the game has the car, and somebody else may take it
                {
                    if ((!q.used || !q.busy() || q.stuck()) && now - g_joined[i] > 4.0 && !sronline::over(i)) { g_view.racers &= uint8_t(~bit); g_view.places[i] = -1; g_told = 0.0; std::fprintf(stderr, "[room] seat %d is out of the race\n", i); }
                    continue;
                }
                if (!q.used || !q.ready() || q.busy() || q.car < 0) continue;
                for (int p = 0; p < 8; ++p)
                    if ((g_view.open & (1u << p)) && g_view.cars[p] == q.car) // it takes the place of the driver who has that car
                    {
                        g_view.racers |= bit; g_view.places[i] = p; g_view.open &= uint8_t(~(1u << p)); g_open = g_view.open; q.marks |= kBusy; g_joined[i] = g_since = now; g_told = 0.0;
                        std::fprintf(stderr, "[room] %s comes into the race at place %d\n", q.nick.c_str(), p);
                        say({0, "", srwords::notice(srwords::Joining, q.nick)}); break;
                    }
            }
        }
        if (now - g_told > 0.2) tellAll();
        if (now - g_talked > 0.35) { g_talked = now; for (int i = 0; i < kSeats; ++i) if (i != g_view.me && g_view.seats[i].used) talk(i); }
    }

    // The one who kept the room is gone: the first of those who are left keeps it from now on, and everybody knows who that is.
    bool follow(double now, bool said)
    {
        View &v = g_view; const int gone = v.keeper;
        if (!v.in || v.host || gone < 0) return false;
        int next = -1, left = 0;
        for (int i = 0; i < kSeats; ++i) if (i != gone && v.seats[i].used) { if (next < 0) next = i; ++left; }
        if (next < 0 || (!said && left < 2)) return false;
        const std::string old = v.seats[gone].nick;
        std::fprintf(stderr, "[room] %s is gone, seat %d keeps the room\n", old.c_str(), next);
        remember(); for (Order &o : g_orders) o = {}; v.seats[gone] = {}; g_seats[gone] = {}; v.keeper = next;
        if (next != v.me) { g_keeper = g_seats[next]; g_heard = now; g_told = 0.0; return true; }
        v.host = true; g_id = g_room; g_keeper = {}; g_asking = false; g_number = g_last + 1000u; g_line = v.talk.empty() ? 0u : v.talk.back().id; g_waiting.clear(); g_words.clear();
        for (int i = 0; i < kSeats; ++i) { g_people[i] = {}; g_people[i].at = g_seats[i]; g_people[i].heard = now; g_people[i].heardTalk = g_line; g_joined[i] = now; }
        v.racers &= uint8_t(~(1u << gone)); v.places[gone] = -1; std::copy(std::begin(v.cars), std::end(v.cars), std::begin(g_cars)); g_open = v.open;
        if (v.phase == Phase::Counting) v.phase = Phase::Waiting;
        g_restAt = v.phase == Phase::Racing && v.nextIn >= 0.0f ? now + std::max(v.nextIn, 2.0f) : 0.0; g_rested = false; // the clock to the next race goes on where it was
        g_since = g_aloneSince = now; g_unproved = said ? 0.0 : now; g_told = 0.0;
        say({0, "", srwords::notice(srwords::Left, old)}); say({0, "", srwords::notice(srwords::Owner, v.seats[v.me].nick)});
        return true;
    }

    // --- of the others
    void state(const Address &from, const StateP &p, double now)
    {
        if (!(from == g_keeper) && g_view.in && p.keeper < kSeats && int(p.keeper) != g_view.keeper && from == g_seats[p.keeper] && now - g_heard > 1.0 && p.number > g_last) g_keeper = from; // it keeps the room now, and I did not hear the other one leave
        if (!(from == g_keeper) || p.you >= kSeats || !p.seats[p.you].used || (g_view.in && p.number <= g_last && g_last - p.number < 100000u)) return;
        if (!g_view.in) { g_view.talk.clear(); g_line = 0; std::fprintf(stderr, "[room] I am in %s, seat %d\n", got(p.code).c_str(), p.you); }
        g_last = p.number; g_heard = now; g_asking = false; g_lockOf = p.lock;
        View &v = g_view; v.in = true; v.host = false; v.searching = false; v.me = p.you; v.keeper = p.keeper % kSeats; v.code = got(p.code); v.name = clean(p.name, 2 * kName); v.quick = p.quick != 0; v.rules = p.rules; v.phase = Phase(std::min<uint8_t>(p.phase, 2)); v.startsIn = v.phase == Phase::Racing ? 0.0f : p.startsIn; v.nextIn = v.phase == Phase::Racing && std::isfinite(p.startsIn) ? std::clamp(p.startsIn, -1.0f, 99.0f) : -1.0f; v.race = p.race; v.dice = p.dice; v.racers = p.racers; v.open = p.open; v.nextTrack = p.nextTrack < 6u ? int(p.nextTrack) : -1; v.nextRoute = p.nextRoute % 6;
        for (int i = 0; i < 8; ++i) { v.places[i] = p.places[i] < 8u ? int(p.places[i]) : -1; v.cars[i] = p.cars[i] < 25u ? int(p.cars[i]) : -1; }
        for (int i = 0; i < kSeats; ++i)
        {
            const SeatP &o = p.seats[i]; Seat &s = v.seats[i];
            s = {}; s.used = o.used != 0; if (!s.used) { g_seats[i] = {}; continue; }
            s.nick = nickOf(o.nick); s.face = o.face % 25; s.car = o.car < 25u ? int(o.car) : -1; s.paint = o.paint; s.photo = o.photo; s.title = o.title; s.marks = o.marks; s.ping = o.ping == 0xFFFFu ? -1 : int(o.ping);
            g_seats[i] = i == v.keeper ? g_keeper : Address{o.ip ? o.ip : g_keeper.ip, o.port};
        }
        v.round = std::min<int>(p.round, kRounds + 1); for (int i = 0; i < kRounds; ++i) v.tracks[i] = p.tracks[i] < unsigned(kTrackKinds) ? int(p.tracks[i]) : -1;
        v.table.clear(); for (int k = 0; k < std::min<int>(p.rows, kRows); ++k) { const RowP &o = p.table[k]; Row r; r.nick = nickOf(o.nick); r.face = o.face % 25; r.car = o.car < 25u ? int(o.car) : -1; r.person = o.person != 0; for (int i = 0; i < kRounds; ++i) r.got[i] = o.got[i] <= 14u ? int(o.got[i]) : -1; v.table.push_back(r); }
        remember();
        if (p.said >= g_said && !g_words.empty()) g_words.clear();
        if (p.echo > 0.0 && p.held >= 0.0) { const double ms = std::max(0.0, g_when - p.echo - p.held) * 1000.0; g_ping = ms > 5000.0 ? g_ping : g_ping < 0 ? int(ms + 0.5) : int(double(g_ping) * 0.8 + ms * 0.2 + 0.5); }
    }
    void mine(const Me &me, double now)
    {
        const Seat &s = g_view.seats[std::max(0, g_view.me)];
        if (g_words.empty() && !g_waiting.empty()) { g_words = g_waiting.front(); g_waiting.pop_front(); ++g_said; g_told = 0.0; }
        const uint8_t marks = uint8_t((me.ready ? kReady : 0) | (me.busy ? kBusy : 0) | (me.stuck ? kStuck : 0) | (me.over ? kOver : 0));
        const uint32_t picture = uint32_t(me.face) | uint32_t(me.car & 255) << 8 | uint32_t(marks) << 16;
        static uint32_t painted = 0, shown = 0, named = 0; if (now - g_told < 0.2 && picture == g_told2 && painted == me.paint && shown == me.photo && named == me.title) return;
        g_told = now; g_told2 = picture; painted = me.paint; shown = me.photo; named = me.title;
        MineP p; p.h.kind = Mine; put(p.code, g_wanted); p.room = g_room; p.pass = g_pass; p.key = g_key; put(p.nick, me.nick); p.face = uint8_t(me.face); p.car = me.car < 0 ? 255u : uint8_t(me.car); p.paint = me.paint; p.photo = me.photo; p.title = me.title; p.marks = marks; p.ping = g_ping < 0 ? 0xFFFFu : uint16_t(g_ping);
        p.sent = now; p.said = g_said; put(p.words, g_words); p.heardTalk = g_view.talk.empty() ? 0u : g_view.talk.back().id;
        p.ended = me.order.race; p.orders = uint8_t(std::clamp(me.order.count, 0, 8)); for (int k = 0; k < p.orders; ++k) p.order[k] = {uint8_t(me.order.at[k].who), uint8_t(me.order.at[k].car), uint8_t(me.order.at[k].there)};
        sronline::send(g_keeper, &p, sizeof p);
        (void)s;
    }

    // --- the photos: the one who keeps the room fetches them from everybody, everybody else from that one. One at a time, slowly while a race runs.
    struct Fetch { uint32_t photo = 0, got = 0; std::vector<unsigned char> data; double asked = 0.0; int tries = 0; } g_fetch;
    std::vector<std::pair<uint32_t, double>> g_later; // which did not come, and when to ask again
    uint32_t allOf(size_t size) { const uint32_t n = uint32_t((size + 999u) / 1000u); return n >= 32u ? ~0u : (1u << n) - 1u; }
    void notNow(uint32_t photo, double until) { std::erase_if(g_later, [&](const auto &l) { return l.first == photo; }); if (g_later.size() > 60u) g_later.clear(); g_later.push_back({photo, until}); }
    void photos(const Me &me, double now)
    {
        if (!g_view.in) { g_fetch = {}; return; }
        const Address *from = nullptr; uint32_t next = 0; const Address *nextFrom = nullptr;
        for (int i = 0; i < kSeats; ++i)
        {
            const Seat &s = g_view.seats[i]; if (i == g_view.me || !s.used || !s.photo || srphoto::known(s.photo)) continue;
            const Address *const at = g_view.host ? &g_people[i].at : &g_keeper; if (!at->port) continue;
            if (s.photo == g_fetch.photo) from = at;
            else if (!next && std::none_of(g_later.begin(), g_later.end(), [&](const auto &l) { return l.first == s.photo && l.second > now; })) { next = s.photo; nextFrom = at; }
        }
        if (!from) { g_fetch = {}; if (!next) return; g_fetch.photo = next; from = nextFrom; }
        if (now - g_fetch.asked < (me.busy ? 0.4 : 0.15)) return;
        if (++g_fetch.tries > 14) { notNow(g_fetch.photo, now + 12.0); g_fetch = {}; return; }
        g_fetch.asked = now; WantP p; p.h.kind = Want; p.photo = g_fetch.photo; p.parts = (g_fetch.data.empty() ? ~0u : allOf(g_fetch.data.size())) & ~g_fetch.got; sronline::send(*from, &p, sizeof p);
    }
    void wanted(const Address &from, const WantP &p, bool racing)
    {
        bool ours = !g_view.host && from == g_keeper; if (g_view.host) for (int i = 0; i < kSeats; ++i) ours = ours || (i != g_view.me && g_view.seats[i].used && g_people[i].at == from);
        const std::vector<unsigned char> *const all = ours ? srphoto::packedOf(p.photo) : nullptr; if (!all || all->empty() || all->size() > srphoto::kMost) return;
        bool shown = false; for (const Seat &s : g_view.seats) shown = shown || (s.used && s.photo == p.photo); if (!shown) return;
        uint32_t left = p.parts & allOf(all->size());
        for (int n = racing ? 1 : 3, k = 0; k < 32 && n > 0; ++k)
            if (left & (1u << k)) { PieceP o; o.h.kind = Piece; o.photo = p.photo; o.size = uint16_t(all->size()); o.part = uint8_t(k); std::memcpy(o.data, all->data() + size_t(k) * 1000u, std::min<size_t>(1000u, all->size() - size_t(k) * 1000u)); sronline::send(from, &o, sizeof o); --n; }
    }
    void piece(const Address &from, const PieceP &p, double now)
    {
        if (!g_view.in || p.photo != g_fetch.photo || !p.photo || p.size < 8u || p.size > srphoto::kMost || size_t(p.part) * 1000u >= p.size) return;
        bool ours = !g_view.host && from == g_keeper; if (g_view.host) for (int i = 0; i < kSeats; ++i) ours = ours || (i != g_view.me && g_view.seats[i].used && g_view.seats[i].photo == p.photo && g_people[i].at == from);
        if (!ours) return;
        if (g_fetch.data.size() != p.size) { g_fetch.data.assign(p.size, 0); g_fetch.got = 0; }
        std::memcpy(g_fetch.data.data() + size_t(p.part) * 1000u, p.data, std::min<size_t>(1000u, p.size - size_t(p.part) * 1000u)); if (!(g_fetch.got & (1u << p.part))) g_fetch.tries = 0; g_fetch.got |= 1u << p.part;
        if (g_fetch.got != allOf(p.size)) return;
        if (!srphoto::take(p.photo, g_fetch.data)) notNow(p.photo, now + 60.0);
        g_fetch = {};
    }
}

bool open() { if (!g_door) { g_door = sronline::listenFor(heard); if (!g_door) g_trouble = Trouble::NoDoor; } return g_door; }
const View &view() { return g_view; }
Trouble trouble() { const Trouble t = g_trouble; g_trouble = Trouble::None; return t; }
std::string found() { return g_found; }
void look(const std::string &code) { g_looked = code; g_found.clear(); g_lookedAt = 0.0; }
void say(const std::string &words) { if (!words.empty() && g_view.in && g_waiting.size() < 5u) { std::string w = clean(words); if (w.size() > size_t(kSay)) { w.resize(size_t(kSay)); while (!w.empty() && (static_cast<unsigned char>(w.back()) & 0xC0u) == 0x80u) w.pop_back(); if (!w.empty() && static_cast<unsigned char>(w.back()) >= 0xC0u) w.pop_back(); } g_waiting.push_back(w); } }
void rules(const Rules &r, const std::string &name, const std::string &pass) { if (g_view.host) { if (r.mode != g_view.rules.mode) anew(); g_view.rules = r; g_view.name = name; if (g_view.pass != pass || g_lockOf == 0u) { g_view.pass = pass; g_lockOf = sealed(pass, g_id); } g_told = 0.0; } }
void field(const int (&cars)[8], uint8_t open) { std::copy(std::begin(cars), std::end(cars), std::begin(g_cars)); g_open = open; }
void browse(bool on) { if (on && !g_browse) { open(); g_browsed = 0.0; g_rooms.clear(); } g_browse = on; }
const std::vector<Found> &rooms() { return g_rooms; }
void enter(const Found &f, const std::string &pass, const Me &)
{
    leave();
    if (!open()) return;
    srfar::meet(f.at); g_key = luck()(); g_room = f.id; g_pass = sealed(pass, f.id); g_keeper = f.at; g_asking = true; g_view.searching = true; g_since = g_heard = sronline::now(); g_told = 0.0; g_said = 0;
}
void accept(const Found &f, const std::string &code, const Me &me) { enter(f, {}, me); g_wanted = code; }
uint64_t id() { return !g_view.in ? 0u : g_view.host ? g_id : g_room; }
Address keeper() { return !g_view.in || g_view.host ? Address{} : g_keeper; }
void leave()
{
    if (g_view.in || g_asking)
    {
        Head p; p.kind = Bye; struct { Head h; uint64_t key; } b{p, g_key};
        if (g_view.host) { for (int i = 0; i < kSeats; ++i) if (i != g_view.me && g_view.seats[i].used) for (int n = 0; n < 3; ++n) sronline::send(g_people[i].at, &b, sizeof b); }
        else for (int n = 0; n < 3; ++n) sronline::send(g_keeper, &b, sizeof b);
        std::fprintf(stderr, "[room] left\n");
    }
    srfar::room(0, -1, false, -1, {}); g_view = {}; g_keeper = {}; g_asking = false; g_any = false; g_waiting.clear(); g_words.clear(); g_ping = -1; g_line = 0; g_number = 0; g_last = 0; g_id = g_room = g_pass = g_lockOf = 0; g_unproved = 0.0; g_wanted.clear(); g_expelled.clear();
    for (auto &p : g_people) p = {};
    for (auto &a : g_seats) a = {};
}
void expel(const std::string &nick)
{
    if (!g_view.host || g_view.quick) return;
    for (int i = 0; i < kSeats; ++i)
        if (i != g_view.me && g_view.seats[i].used && g_view.seats[i].nick == nick)
        {
            std::fprintf(stderr, "[room] %s is sent away\n", nick.c_str());
            if (g_expelled.size() < 64u) g_expelled.push_back({nick, g_people[i].key});
            if (g_people[i].at.port) for (int n = 0; n < 3; ++n) refuse(g_people[i].at, Trouble::Expelled); // (it goes on telling me about itself if none of them came, and is told again)
            say({0, "", srwords::notice(srwords::Expelled, nick)}); g_view.seats[i] = {}; g_people[i] = {}; g_told = 0.0;
        }
}
void create(const Rules &r, const std::string &name, const std::string &pass, const Me &me)
{
    leave();
    if (!open()) return;
    static const char letters[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    g_key = luck()(); g_id = luck()() | 1u; g_aloneSince = sronline::now();
    for (int i = 0; i < 4; ++i) g_view.code += letters[luck()() % (sizeof letters - 1)];
    if (const char *fixed = std::getenv("SR_ROOMCODE")) g_view.code = std::string(fixed).substr(0, 4); // tests
    g_view.in = g_view.host = true; g_view.me = g_view.keeper = 0; g_view.rules = r; g_view.name = name; g_view.pass = pass; g_lockOf = sealed(pass, g_id);
    Seat &s = g_view.seats[0]; s.used = true; s.nick = me.nick; s.face = me.face; s.car = me.car; s.paint = me.car >= 0 ? me.paint : 0u; s.photo = me.photo; s.ping = 0; g_told = 0.0;
    std::fprintf(stderr, "[room] I keep %s\n", g_view.code.c_str());
}
void join(const std::string &code, const Me &, int mode)
{
    leave(); g_mode = mode;
    if (!open()) return;
    g_key = luck()(); g_wanted = code; g_asking = true; g_any = code.empty(); g_view.searching = true; g_since = sronline::now(); g_asked = 0.0; g_said = 0;
}
void tick(const Me &me)
{
    if (!g_door) return;
    const double now = sronline::now();
    std::deque<Came> came;
    { std::lock_guard<std::mutex> hold(g_lock); came.swap(g_came); }
    for (const Came &c : came)
    {
        Head h; std::memcpy(&h, c.data, sizeof h); g_when = c.when;
        const auto as = [&](auto &p) { if (c.size != int(sizeof p)) return false; std::memcpy(&p, c.data, sizeof p); return true; };
        if (h.none != testGroup()) continue;
        if (h.version != VERSION) { if (h.kind == Here && g_asking) g_trouble = Trouble::Version; continue; }
        if (h.kind == Find)
        {
            if (FindP p; as(p) && g_view.host && (p.what == Code ? got(p.code) == g_view.code : p.what == Quick ? g_view.rules.open == 1 && g_view.rules.mode == p.mode : g_view.rules.open != 0))
            {
                HereP o; o.h.kind = Here; o.room = g_id; if (p.what == Code) put(o.code, g_view.code); put(o.host, g_view.seats[g_view.me].nick); put(o.name, g_view.name); o.rules = g_view.rules; o.people = uint8_t(seats()); o.phase = uint8_t(g_view.phase); o.what = p.what; o.quick = g_view.quick; for (int i = 0; i < 8; ++i) o.open += (g_view.open >> i) & 1u; o.sent = p.sent + (sronline::now() - c.when); /* what it waited here is no distance */
                sronline::send(c.from, &o, sizeof o);
            }
        }
        else if (h.kind == Here)
        {
            if (HereP p; as(p))
            {
                const std::string name = clean(p.name, 2 * kName), host = nickOf(p.host);
                if (p.what == List && g_browse && p.room != g_id)
                {
                    Found *f = nullptr; for (Found &o : g_rooms) if (o.id == p.room) f = &o;
                    if (!f && g_rooms.size() < 60u) { g_rooms.push_back({}); f = &g_rooms.back(); f->id = p.room; }
                    if (f && !(f->at == c.from) && srfar::mine(f->at.ip) && !srfar::mine(c.from.ip) && now - f->seen < 2.0) continue; // the shorter way stays
                    if (f) { f->at = c.from; f->name = name; f->host = host; f->rules = p.rules; f->people = std::min<int>(p.people, kSeats); f->racing = Phase(p.phase) == Phase::Racing; f->open = p.open; f->locked = p.rules.open == 2; f->quick = p.quick != 0; f->seen = now; const double ms = (g_when - p.sent) * 1000.0; f->ping = ms < 0.0 || ms > 5000.0 ? -1 : int(ms + 0.5); }
                    continue;
                }
                // Two who wait alone in a quick match, each in a room of their own, come together in one of them.
                static const bool aloneRoom = std::getenv("SR_ALONEROOM") != nullptr; // tests: many copies at once, each for itself
                if (!aloneRoom && p.what == Quick && g_view.host && g_view.quick && p.rules.mode == g_view.rules.mode && seats() == 1 && g_view.phase == Phase::Waiting && p.room != g_id && p.people < 8 && (Phase(p.phase) != Phase::Racing ? p.people > 1 || !p.quick || p.room < g_id : p.open > 0))
                {
                    const uint64_t to = p.room; std::fprintf(stderr, "[room] another one waits: I go there\n");
                    leave(); g_key = luck()(); g_room = to; g_keeper = c.from; g_asking = g_any = true; g_view.searching = true; g_since = g_heard = now; g_told = 0.0; g_said = 0;
                    continue;
                }
                if (!g_looked.empty() && got(p.code) == g_looked)
                {
                    g_found = (name.empty() ? F("Sala de {0}", host) : name) + " \xC2\xB7 " + F("{0} de 8 jogadores", int(p.people));
                }
                if (g_asking && !g_view.in && !g_keeper.port && (g_any ? p.what == Quick && p.rules.mode == g_mode && p.people < 8 && (Phase(p.phase) != Phase::Racing || (p.open > 0 && now - g_since > 1.2)) : p.what == Code && got(p.code) == g_wanted)) { g_keeper = c.from; g_room = p.room; g_heard = now; g_told = 0.0; }
            }
        }
        else if (h.kind == No) { if (NoP p; as(p) && c.from == g_keeper && (!g_view.in || p.why == uint8_t(Trouble::Expelled))) out(Trouble(std::min<uint8_t>(p.why, 9))); }
        else if (h.kind == Mine) { if (MineP p; as(p) && g_view.host) person(c.from, p); }
        else if (h.kind == State) { if (StateP p; as(p) && !g_view.host && (g_view.in || g_asking)) state(c.from, p, now); }
        else if (h.kind == Want) { if (WantP p; as(p) && g_view.in) wanted(c.from, p, me.busy); }
        else if (h.kind == Piece) { if (PieceP p; as(p)) piece(c.from, p, now); }
        else if (h.kind == Talk)
        {
            if (TalkP p; as(p) && g_view.in && !g_view.host && c.from == g_keeper)
                for (int i = 0; i < std::min<int>(p.count, 5); ++i)
                    if (g_view.talk.empty() || p.lines[i].id > g_view.talk.back().id)
                    {
                        g_view.talk.push_back({p.lines[i].id, nickOf(p.lines[i].nick), (!p.lines[i].nick[0] && p.lines[i].words[0] == 1 ? "\x01" : "") + clean(p.lines[i].words, kSay)}); // the room's own notices begin with a 1
                        if (g_view.talk.size() > 40u) g_view.talk.erase(g_view.talk.begin());
                    }
        }
        else if (h.kind == Bye)
        {
            struct { Head h; uint64_t key; } b;
            if (!as(b)) continue;
            if (g_view.host) { for (int i = 0; i < kSeats; ++i) if (i != g_view.me && g_view.seats[i].used && g_people[i].key == b.key) g_people[i].heard = -100.0; }
            else if (g_view.in && c.from == g_keeper && !follow(now, true)) out(Trouble::Closed);
        }
    }
    photos(me, now);
    if (g_looked.size() == 4u && g_found.empty() && now - g_lookedAt > 0.5) { g_lookedAt = now; ask(g_looked, Code); }
    if (g_browse && now - g_browsed > 0.7) { g_browsed = now; ask({}, List); }
    std::erase_if(g_rooms, [&](const Found &f) { return now - f.seen > 2.6; });
    if (g_view.host)
    {
        srfar::room(g_id, g_view.me, true, g_view.me, seatsNow()); keep(me, now);
        if (g_view.quick && seats() == 1 && g_view.phase == Phase::Waiting && now - g_merged > 1.0) { g_merged = now; ask({}, Quick, g_view.rules.mode); }
    }
    else if (g_view.in || g_keeper.port)
    {
        srfar::room(id(), g_view.me, false, g_view.keeper, seatsNow()); mine(me, now);
        if (now - g_heard > 8.0) { if (!follow(now, false)) out(Trouble::Lost); }
        else if (g_view.phase == Phase::Counting) g_view.startsIn = std::max(0.0f, g_view.startsIn);
    }
    else if (g_asking)
    {
        if (now - g_asked > 0.4) { g_asked = now; ask(g_any ? std::string() : g_wanted, g_any ? Quick : Code, g_mode); }
        if (now - g_since > (g_any ? 2.0 : srpeople::world() || srfar::net() == srfar::Net::Off ? 4.0 : 45.0)) { if (g_any) { Rules r; r.open = 1; r.mode = uint8_t(g_mode); r.track = uint8_t(draw(-1)); r.route = uint8_t(luck()() % 6u); fits(r); create(r, {}, {}, me); g_view.quick = true; } else out(Trouble::NotFound); } // nobody waits: I open one and wait for the others
    }
}
std::array<Address, 8> seatsNow()
{
    std::array<Address, 8> all{};
    if (g_view.in) for (int i = 0; i < kSeats; ++i) if (i != g_view.me && g_view.seats[i].used) all[size_t(i)] = g_view.host ? g_people[i].at : g_seats[i];
    return all;
}
std::array<Address, 8> others()
{
    std::array<Address, 8> all{};
    for (int i = 0; i < kSeats; ++i) if (i != g_view.me && g_view.seats[i].used && (g_view.racers & (1u << i))) all[size_t(i)] = g_seats[i];
    return all;
}
}
