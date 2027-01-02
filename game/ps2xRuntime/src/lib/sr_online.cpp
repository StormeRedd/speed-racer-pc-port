#include "sr_space.h"
#include "sr_online.h"
#include "sr_fall.h"
#include "sr_voice.h"
#include "sr_people.h"
#include "sr_far.h"
#include "sr_calls.h"
#include "sr_physics.h"
#include "sr_words.h"
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#pragma comment(lib, "ws2_32.lib")

// SR_ONLINE=me:port;other:address:port;...   who I am and where I listen, then the others.
// Tests: SR_NETDELAY, SR_NETJITTER (ms, each way), SR_NETLOSS (%) make the network worse; SR_NETLOG=file writes where every car was.
namespace
{
    constexpr uint32_t MAGIC = 0x4E4F5253u; // "SRON"
    constexpr uint16_t VERSION = 7u; // 7: a car that is run into is pushed in its own game too
    constexpr int PLACES = 8;

    struct V { float x = 0, y = 0, z = 0; };
    V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
    V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
    V operator*(V a, float k) { return {a.x * k, a.y * k, a.z * k}; }
    float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    float length(V a) { return std::sqrt(dot(a, a)); }
    V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
    V limit(V a, float most) { const float l = length(a); return l > most ? a * (most / l) : a; }
    struct Q { float w = 1, x = 0, y = 0, z = 0; };
    Q operator*(Q a, Q b)
    {
        return {a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z, a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
                a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x, a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w};
    }
    Q unit(Q q) { const float l = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z); return l > 1e-6f ? Q{q.w / l, q.x / l, q.y / l, q.z / l} : Q{}; }
    Q turned(V w, float t) // the turn made in t seconds at w radians a second (in the world)
    {
        const float a = length(w) * t;
        if (std::fabs(a) < 1e-6f) return {};
        const float s = std::sin(a * 0.5f) / length(w);
        return {std::cos(a * 0.5f), w.x * s, w.y * s, w.z * s};
    }
    V upOf(const Q &q) { return {2.0f * (q.x * q.y - q.w * q.z), 1.0f - 2.0f * (q.x * q.x + q.z * q.z), 2.0f * (q.y * q.z + q.w * q.x)}; }
    V between(Q from, Q to) // the turn that takes one to the other, as an axis times an angle
    {
        Q d = unit(to * Q{from.w, -from.x, -from.y, -from.z});
        if (d.w < 0.0f) d = {-d.w, -d.x, -d.y, -d.z};
        const float s = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        if (s < 1e-6f) return {};
        const float a = 2.0f * std::atan2(s, d.w) / s;
        return {d.x * a, d.y * a, d.z * a};
    }

#pragma pack(push, 1)
    struct State
    {
        double at = 0.0; // the sender's clock
        V place; Q turn; V going, turning;
        float pedal = 0.0f, steer = 0.0f;
        // How it stands in the race.
        uint8_t state = 0, level = 0, boosts = 0, laps = 0, round = 0, fight = 0, done = 0; // done: its player already sees the results; state: 2 races, 4 broken, 0 waits to come back, 6 has finished; level: of the turbo; fight: how strong its move is
        float health = 0.0f, bar = 0.0f, left = 0.0f;  // left: seconds of turbo
        float total = 0.0f, lap = 0.0f, best = -1.0f;
        uint32_t points = 0;
        float fell = 0.0f; uint8_t killer = 255; // survival: how it ended there, and by whose blow
        uint8_t knocks = 0, knock = 0; int8_t side[3] = {}; // how often something struck it, how hard the last time (a quarter of a m/s), from where
    };
    struct Hit { uint16_t number; uint8_t kind, by, on; float points; int8_t way[3] = {}; uint8_t none = 0; }; constexpr uint8_t kShove = 200; // (a shove: points are m/s, way is where to)
    // // one car hit another: the one who drives the first says so
    struct Packet
    {
        uint32_t magic = MAGIC; uint16_t version = VERSION; uint8_t from = 0, has = 0; // has: 1 a car, 2 at the start line, 4 go is set
        uint32_t number = 0, race = 0;
        double sent = 0.0, echo = 0.0, held = 0.0; // when it left; the last one that came from the other, and how long ago that was
        double go = 0.0; // when the race starts
        State car;
        uint8_t hits = 0; Hit hit[6] = {};
    };
    constexpr uint32_t PACK = 0x4B505253u; // "SRPK"
    struct Pack // the game's own drivers, from the player who keeps them
    {
        uint32_t magic = PACK; uint16_t version = VERSION; uint8_t from = 0, count = 0;
        uint32_t number = 0, race = 0;
        struct One { uint8_t place; State car; } cars[8];
    };
    constexpr uint32_t ROOM = 0x4D4F5253u; // "SROM"
    constexpr size_t LONGEST = 15;
    struct Room // who races: what each one has chosen, and the eight cars as the first of the players has settled them
    {
        uint32_t magic = ROOM; uint16_t version = VERSION; uint8_t from = 0, settled = 0, asks = 0;
        uint32_t race = 0;
        char car[LONGEST + 1] = {}, cars[8][LONGEST + 1] = {};
    };
#pragma pack(pop)

    // The same clock for every program of a computer.
    double wall() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
    double number(const char *name) { const char *v = std::getenv(name); return v ? std::atof(v) : 0.0; }

    struct Other
    {
        bool used = false; sockaddr_in to{};
        uint32_t last = 0, race = 0, came = 0, lost = 0;
        bool ready = false; double go = 0.0;
        double sent = 0.0, heard = 0.0;         // its clock in the last packet; mine when it came
        double ping = 0.0, offset = 0.0;        // its clock minus mine
        struct Try { double when, ping, offset; };
        std::deque<Try> tries;
        uint32_t lastPack = 0;
        uint16_t lastHit = 0;
        Room room;
        bool late = false, drives = false;      // it came while the race was running; it has its car in hand
        double asked = 0.0, first = 0.0, echoed = 0.0; // when I first spoke to it in this race, when I first heard it, when it last said that it had just heard me
        uint32_t mine = 0u; double told = 0.0, packed = 0.0; // the number of what I last sent it, and when; when the game's own drivers
        bool deaf = false;                      // it does not hear me by the straight way: from now on the meeting place carries it too
    };
    bool sane(const State &s)
    {
        const float *f = &s.place.x;
        for (int i = 0; i < 15; ++i) if (!std::isfinite(f[i])) return false;
        if (!std::isfinite(s.health) || !std::isfinite(s.bar) || !std::isfinite(s.left) || !std::isfinite(s.total) || !std::isfinite(s.lap) || !std::isfinite(s.best) || !std::isfinite(s.fell) || s.state > 13u || s.level > 4u || s.boosts > 20u) return false;
        return std::isfinite(s.at) && length(s.place) < 50000.0f && length(s.going) < 400.0f && length(s.turning) < 60.0f && std::fabs(std::sqrt(s.turn.w * s.turn.w + s.turn.x * s.turn.x + s.turn.y * s.turn.y + s.turn.z * s.turn.z) - 1.0f) < 0.1f;
    }

    // Blows, for each of the eight places: number, how hard, from where. Mine to tell, and what I was told.
    std::array<std::atomic<uint64_t>, 8> g_knock{}, g_knocked{};
    uint64_t knockOf(const State &s) { return uint64_t(s.knocks) | uint64_t(s.knock) << 8 | uint64_t(uint8_t(s.side[0])) << 16 | uint64_t(uint8_t(s.side[1])) << 24 | uint64_t(uint8_t(s.side[2])) << 32 | uint64_t(1) << 40; }

    // SR_OLDNET=1: as it was until 3.1.1 (tests, to compare).
    bool old() { static const bool yes = std::getenv("SR_OLDNET") != nullptr; return yes; }

    // One of the eight cars, as somebody else tells it.
    struct Shown { bool has = false; int from = -1; State car; V push; }; // push: how its speed changes
    std::array<Shown, 8> g_shown;
    int seat(int who);
    void arrange();
    int driver(int place, double now);
    // How the race ended for each car, as told by the one who drove it.
    struct Result { bool known = false; float total = 0.0f, best = -1.0f; uint32_t points = 0; int killer = -1; double when = 0.0; };
    std::array<Result, 8> g_results;
    // Survival. Each car's own game says when it broke and by whom; so does everybody count the same.
    std::atomic<bool> g_survival{false}; std::vector<std::string> g_bots; std::atomic<int> g_dial{-1}; // the dial: whole seconds; -1: not running yet
    std::array<std::atomic<uint32_t>, 8> g_fallen{}; // the cars that are out: they do not come back
    struct Push { V by; double at = -9.0; };
    std::array<Push, 8> g_kick{};                    // cars of others: how mine has just pushed them
    std::array<std::array<Push, 8>, 8> g_felt{};     // [mine][theirs]: what mine has already felt of it
    std::array<std::array<double, 8>, 8> g_shoved{}; // when it was told last
    std::array<Push, 8> g_went{};                    // how fast each of mine went in the last step
    struct Blow { int by = -1; double when = -1e9; }; std::array<Blow, 8> g_blows; // who struck it last
    std::array<float, 8> g_health{}; std::atomic<double> g_fightAt{0.0}; double g_decided = 0.0; // since when it runs, by the clock of all; when it was decided
    void fell(int place, float total, int killer)
    {
        if (Result &o = g_results[size_t(place)]; !o.known && total > 0.0f) { o = {true, total, -1.0f, 0u, killer >= 0 && killer < 8 && killer != place ? killer : -1, sronline::now()}; std::fprintf(stderr, "[online] survival: place %d %s, %.2f, by %d\n", place, total > sronline::kOut ? "is out" : "is whole", total, o.killer); }
    }
    void ended(int place, const State &car)
    {
        if (Result &o = g_results[size_t(place)]; !o.known && car.total > 0.0f) { o = {true, car.total, car.best, car.points}; std::fprintf(stderr, "[online] result of place %d: %.3f s, best lap %.3f, %u points\n", place, car.total, car.best, car.points); }
    }
    void show(int place, int from, const State &car, double now)
    {
        if (place < 0 || place >= 8 || !sane(car) || driver(place, now) != from) return;
        if (g_survival) { if (car.fell > 0.0f) fell(place, car.fell, int(car.killer)); g_health[size_t(place)] = car.health; }
        else if (car.state == 6u) ended(place, car);
        Shown &o = g_shown[size_t(place)];
        if (o.has && o.from == from && car.at <= o.car.at && o.car.at - car.at < 5.0) return;
        if (o.has && o.from == from && car.at > o.car.at)
        {
            const float dt = float(car.at - o.car.at);
            const V now = dt < 0.3f && length(car.place - o.car.place) < 40.0f ? limit((car.going - o.car.going) * (1.0f / dt), 60.0f) : V{};
            o.push = o.push + (now - o.push) * std::min(1.0f, dt / (old() ? 0.05f : 0.03f));
        }
        else o.push = {};
        o.has = true; o.from = from; o.car = car;
    }
    std::mutex g_lock; std::string g_poster;
    std::deque<Hit> g_hits;                        // came, not given yet
    struct Said { Hit hit; double when; };
    std::deque<Said> g_said;                       // mine: told many times over, so that none is lost
    uint16_t g_hitCount = 0;
    uint32_t g_number = 0, g_packs = 0, g_raceCount = 0;
    std::array<Other, PLACES> g_other;
    int g_me = -1;
    SOCKET g_socket = INVALID_SOCKET;
    std::atomic<sronline::Heard> g_heardRoom{nullptr}; // what is for the room goes there
    bool g_local = false;
    std::FILE *g_log = nullptr;

    void take(const Packet &p, double now)
    {
        if (p.from >= PLACES || int(p.from) == g_me) return;
        std::lock_guard<std::mutex> hold(g_lock);
        Other &o = g_other[p.from];
        if (!o.used) return;
        // How apart away it is and how its clock stands against mine: the quickest answer of the last seconds is the truest.
        if (p.echo > 0.0 && p.held >= 0.0)
        {
            const double ping = std::max(0.0, now - p.echo - p.held);
            if (p.held < 1.0) o.echoed = now;
            if (ping < 5.0)
            {
                o.tries.push_back({now, ping, p.sent - (now - ping * 0.5)});
                while (!o.tries.empty() && now - o.tries.front().when > 6.0) o.tries.pop_front();
                const auto best = std::min_element(o.tries.begin(), o.tries.end(), [](const Other::Try &a, const Other::Try &b) { return a.ping < b.ping; });
                o.offset = o.tries.size() < 8 ? best->offset : o.offset + (best->offset - o.offset) * 0.05;
                o.ping += (ping - o.ping) * (o.tries.size() < 8 ? 0.5 : 0.05);
            }
        }
        if (p.number <= o.last && o.last - p.number < 100000u) return; // an old one that took a longer way
        if (o.last) o.lost += p.number - o.last - 1u;
        o.last = p.number; if (++o.came == 1u || o.first <= 0.0) o.first = now;
        o.sent = p.sent; o.heard = now;
        o.race = p.race; o.ready = (p.has & 2u) != 0u; o.go = p.go;
        if ((p.has & 1u) && p.race == g_raceCount) o.drives = true;
        if (p.has & 1u) show(seat(int(p.from)), int(p.from), p.car, now);
        for (int i = 0; i < int(p.hits) && i < 6; ++i)
        {
            const Hit &h = p.hit[i];
            if (int16_t(uint16_t(h.number - o.lastHit)) <= 0) continue;
            o.lastHit = h.number;
            if (p.race == g_raceCount && h.by < 8u && h.on < 8u && h.by != h.on && std::isfinite(h.points) && h.points >= 0.0f && h.points < 2000.0f && g_hits.size() < 32u) g_hits.push_back(h);
        }
    }

    void takePack(const Pack &k)
    {
        if (k.from >= PLACES || int(k.from) == g_me) return;
        std::lock_guard<std::mutex> hold(g_lock);
        Other &o = g_other[k.from];
        if (!o.used || (k.number <= o.lastPack && o.lastPack - k.number < 100000u) || k.race != o.race) return;
        o.lastPack = k.number;
        for (uint32_t i = 0; i < k.count; ++i) show(k.cars[i].place, k.from, k.cars[i].car, wall());
    }
    void out(const sockaddr_in &to, const void *data, size_t size, bool both = false)
    {
        if (srpeople::beyond(to.sin_addr.s_addr)) srpeople::carry({to.sin_addr.s_addr, to.sin_port}, data, size, both);
        else if (!srfar::way({to.sin_addr.s_addr, to.sin_port}, data, size)) sronline::straight({to.sin_addr.s_addr, to.sin_port}, data, size);
    }
    // Tests: everything goes through a program that plays the internet and the boxes at the wall (praca/casas.py), with the address in front.
    const sockaddr_in &houses()
    {
        static const sockaddr_in at = [] { sockaddr_in a{}; a.sin_family = AF_INET; if (const char *const t = std::getenv("SR_NATBOX")) { a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); a.sin_port = htons(uint16_t(std::atoi(t))); } return a; }();
        return at;
    }
    Room g_room; // mine
    void send(const Other &o, const Room &r, bool both = false) { out(o.to, &r, sizeof r, both); }
    std::array<std::string, 8> g_chosen;  // the cars of the players, from the room
    std::atomic<unsigned> g_missing{0u};  // who is not at the start line yet
    void takeRoom(Room &r)
    {
        r.car[LONGEST] = 0;
        for (auto &c : r.cars) c[LONGEST] = 0;
        if (r.from >= PLACES || int(r.from) == g_me) return;
        std::lock_guard<std::mutex> hold(g_lock);
        Other &o = g_other[r.from];
        if (!o.used) return;
        if (r.race >= o.room.race) o.room = r;
        if (r.asks) { Room mine = g_room; mine.asks = 0; send(o, mine, true); } // both ways: who asks may not hear the straight one, and everybody would wait for it
    }

    bool known(const sockaddr_in &from) // only the players of this race are listened to
    {
        std::lock_guard<std::mutex> hold(g_lock);
        for (const Other &o : g_other) if (o.used && o.to.sin_addr.s_addr == from.sin_addr.s_addr && o.to.sin_port == from.sin_port) return true;
        return false;
    }
    void listen()
    {
        if (!old()) SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST); // when something came is measured here, however busy the computer is
        const double late = number("SR_NETDELAY") / 1000.0, more = number("SR_NETJITTER") / 1000.0, loss = number("SR_NETLOSS") / 100.0;
        std::mt19937 dice(unsigned(g_me) * 77u + 5u);
        std::uniform_real_distribution<double> any(0.0, 1.0);
        struct Held { double when; Packet p; Pack k; bool pack; };
        std::deque<Held> held;
        for (;;)
        {
            fd_set set; FD_ZERO(&set); FD_SET(g_socket, &set);
            timeval wait{0, held.empty() ? 100000 : 1000};
            const int ready = select(0, &set, nullptr, nullptr, &wait);
            if (ready > 0)
            {
                char data[1400]; Packet p; sockaddr_in from{}; int size = sizeof from;
                int got = recvfrom(g_socket, data, sizeof data, 0, reinterpret_cast<sockaddr *>(&from), &size);
                if (houses().sin_port && got >= 6 && from.sin_port == houses().sin_port) { std::memcpy(&from.sin_addr.s_addr, data, 4); std::memcpy(&from.sin_port, data + 4, 2); got -= 6; std::memmove(data, data + 6, size_t(got)); }
                if (got >= 8)
                {
                    sronline::Address who{from.sin_addr.s_addr, from.sin_port};
                    got = srfar::came(who, data, got); if (got >= 8) got = srpeople::came(who, data, got); from.sin_addr.s_addr = who.ip; from.sin_port = who.port;
                    if (got < 8) continue;
                }
                if (got >= 8 && std::memcmp(data, "SRLB", 4) == 0)
                {
                    if (const auto heard = g_heardRoom.load(); heard && !(loss > 0.0 && any(dice) < loss)) heard({from.sin_addr.s_addr, from.sin_port}, data, got);
                    continue;
                }
                if (got >= 8 && std::memcmp(data, "SRVC", 4) == 0) // somebody of the room speaks
                {
                    if (!(loss > 0.0 && any(dice) < loss)) srvoice::came({from.sin_addr.s_addr, from.sin_port}, data, got);
                    continue;
                }
                if (!known(from)) continue;
                if (Room r; got == int(sizeof r) && std::memcmp(data, &ROOM, 4) == 0)
                {
                    std::memcpy(&r, data, sizeof r);
                    if (r.version == VERSION) takeRoom(r);
                    continue;
                }
                if (Pack k; got >= 16 && got <= int(sizeof k) && std::memcmp(data, &PACK, 4) == 0)
                {
                    std::memcpy(&k, data, size_t(got));
                    if (k.version == VERSION && k.count <= 8u && got == int(16u + k.count * sizeof(Pack::One)))
                    {
                        if (loss > 0.0 && any(dice) < loss) continue;
                        held.push_back({wall() + late + more * any(dice), {}, k, true});
                    }
                    continue;
                }
                if (got != int(sizeof p)) continue;
                std::memcpy(&p, data, sizeof p);
                if (p.magic == MAGIC && p.version == VERSION)
                {
                    if (loss > 0.0 && any(dice) < loss) continue;
                    if (late > 0.0 || more > 0.0) held.push_back({wall() + late + more * any(dice), p, {}, false});
                    else take(p, wall());
                }
            }
            const double now = wall();
            for (size_t i = 0; i < held.size();)
                if (held[i].when <= now) { if (held[i].pack) takePack(held[i].k); else take(held[i].p, now); held.erase(held.begin() + std::ptrdiff_t(i)); }
                else ++i;
        }
    }

    // The way in: a port of this computer.
    bool door(int port, bool local, bool say)
    {
        static const bool ready = [] { WSADATA data; return WSAStartup(MAKEWORD(2, 2), &data) == 0; }();
        if (!ready) return false;
        const SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        sockaddr_in mine{}; mine.sin_family = AF_INET; mine.sin_port = htons(uint16_t(port));
        mine.sin_addr.s_addr = htonl(local ? INADDR_LOOPBACK : INADDR_ANY);
        if (s == INVALID_SOCKET || bind(s, reinterpret_cast<sockaddr *>(&mine), sizeof mine) != 0)
        {
            if (say) std::fprintf(stderr, "[online] could not listen on %d (%d)\n", port, WSAGetLastError());
            if (s != INVALID_SOCKET) closesocket(s);
            return false;
        }
        u_long free = 1; ioctlsocket(s, FIONBIO, &free);
        BOOL all = TRUE; setsockopt(s, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char *>(&all), sizeof all);
        DWORD off = 0, got = 0; WSAIoctl(s, _WSAIOW(IOC_VENDOR, 12), &off, sizeof off, nullptr, 0, &got, nullptr, nullptr); // a closed game is not an error here
        g_socket = s; g_local = local && !houses().sin_port;
        if (const char *file = std::getenv("SR_NETLOG")) g_log = std::fopen(file, "wb");
        std::fprintf(stderr, "[online] listening on %d%s\n", port, local ? ", this computer only" : "");
        std::thread(listen).detach();
        return true;
    }
    std::atomic<bool> g_on{false};
    bool open()
    {
        const char *text = std::getenv("SR_ONLINE");
        if (!text || !*text) return false;
        std::string all = text; int port = 0; size_t from = 0;
        for (int n = 0; from <= all.size(); ++n)
        {
            const size_t end = std::min(all.find(';', from), all.size());
            const std::string one = all.substr(from, end - from);
            from = end + 1;
            char address[64] = {}; int id = 0, where = 0;
            if (n == 0) { if (std::sscanf(one.c_str(), "%d:%d", &g_me, &port) != 2) return false; }
            else if (std::sscanf(one.c_str(), "%d:%63[^:]:%d", &id, address, &where) == 3 && id >= 0 && id < PLACES && id != g_me)
            {
                Other &o = g_other[size_t(id)];
                o.to.sin_family = AF_INET; o.to.sin_port = htons(uint16_t(where));
                o.used = inet_pton(AF_INET, address, &o.to.sin_addr) == 1;
            }
        }
        bool local = true; // tests on one computer listen only to it
        for (const Other &o : g_other) if (o.used && (ntohl(o.to.sin_addr.s_addr) >> 24) != 127u) local = false;
        arrange();
        return door(port, local, true);
    }

    double g_go = 0.0;
    double g_count = 0.0, g_counted = 0.0; // the countdown: when it began for all, and how much of it this game has had
    // I come into a race that already runs: until its lights are out here, my car is still driven by a driver of the game, in the game of the one who keeps them.
    std::atomic<bool> g_late{false}, g_drive{false}, g_lights{false}, g_tooLate{false};
    double g_lightsAt = 0.0, g_mineAt = 0.0;
    std::array<std::atomic<float>, 8> g_way{}; std::atomic<int> g_lapsOf{0}, g_lap{1}; // how far each car is, in laps from 1 on
    // Up to three others that I reach straight hear of my car in every step of a 120 picture game; more of them, or through the meeting place, in every second one.
    bool quick(const Other &o)
    {
        int n = 0; for (const Other &a : g_other) n += a.used;
        return !old() && n <= 3 && !o.deaf && srpeople::straight({o.to.sin_addr.s_addr, o.to.sin_port});
    }
    void tell(uint8_t has, const State &car)
    {
        std::lock_guard<std::mutex> hold(g_lock);
        Packet p; p.from = uint8_t(g_me); p.has = has; p.race = g_raceCount; p.go = g_go; p.car = car;
        while (!g_said.empty() && wall() - g_said.front().when > 1.0) g_said.pop_front();
        for (size_t i = g_said.size() > 6u ? g_said.size() - 6u : 0u; i < g_said.size(); ++i) p.hit[p.hits++] = g_said[i].hit;
        static double spoke = 0.0; const double quiet = wall() - spoke; spoke = wall();
        if (quiet > 0.5) for (Other &o : g_other) o.asked = 0.0; // while the track was read I said nothing, and nobody could answer
        for (Other &o : g_other)
            if (o.used)
            {
                p.sent = wall();
                if (p.sent - o.told < 0.0125 && !quick(o)) continue;
                o.told = p.sent; p.number = o.mine = o.mine ? o.mine + 1u : g_number + 1u; g_number = std::max(g_number, p.number); // (each one has its own row of numbers, always above all that came before)
                p.echo = o.sent; p.held = o.heard > 0.0 ? p.sent - o.heard : -1.0;
                // Two computers may hear each other in one direction only, and then each of them sees another race.
                if (o.asked <= 0.0) o.asked = p.sent;
                const bool speaks = o.heard > 0.0 && p.sent - o.heard < 1.0; // (one that still loads the track says nothing: that is no fault)
                const double patience = (has & 1u) ? 1.5 : 0.4; // at the start line everybody waits for it
                if (!o.deaf && (speaks ? p.sent - std::max(o.echoed, std::max(o.asked, o.first)) > patience : g_go > 0.0 && p.sent > g_go + 1.5 && p.sent - std::max(o.heard, o.asked) > 1.5)) { o.deaf = true; std::fprintf(stderr, "[online] player %d does not hear me: the meeting place carries it too\n", int(&o - g_other.data())); }
                out(o.to, &p, sizeof p, o.deaf && p.number % 3u == 0u);
            }
    }

    // Everybody stands on the grid until the last one has loaded the track; then all leave at the same moment.
    void waitForAll()
    {
        const double since = wall(), most = std::getenv("SR_NETWAIT") ? number("SR_NETWAIT") : 60.0;
        g_go = 0.0; g_missing = 0u;
        if (g_late) // they are far away already: only the clocks have to agree, and where my car is now
        {
            for (;;)
            {
                tell(2u, {});
                bool all = true;
                {
                    std::lock_guard<std::mutex> hold(g_lock);
                    for (const Other &o : g_other) if (o.used && wall() - o.heard < 1.0 && o.tries.size() < 6u) all = false;
                    all = all && g_shown[size_t(seat(g_me))].has;
                }
                if (all || wall() - since > 6.0) { std::fprintf(stderr, "[online] race %u: I come in at place %d, ready after %.2f s%s\n", g_raceCount, seat(g_me), wall() - since, all ? "" : " (nobody answers)"); return; }
                srfall::alive(); std::this_thread::sleep_for(std::chrono::milliseconds(15));
            }
        }
        double go = 0.0; // once told, it stands
        int lowest = g_me;
        for (int i = 0; i < PLACES; ++i) if (g_other[size_t(i)].used) lowest = std::min(lowest, i);
        std::fprintf(stderr, "[online] race %u: at the start line\n", g_raceCount);
        unsigned without = 0u;
        for (;;)
        {
            const double now = wall();
            bool all = true; unsigned missing = 0u;
            // Who was here and fell silent, or did not come at all, does not hold the others: whoever comes later drives after them.
            const auto lost = [&](const Other &o) { return o.heard > since ? now - o.heard > 6.0 : now - since > (o.room.race == g_raceCount ? 40.0 : 15.0); }; // (its first word is sent before the track is read, however slow the computer is)
            {
                std::lock_guard<std::mutex> hold(g_lock);
                lowest = g_me;
                for (int i = 0; i < PLACES; ++i) if (const Other &o = g_other[size_t(i)]; o.used && !o.late && !lost(o)) lowest = std::min(lowest, i);
                for (int i = 0; i < PLACES; ++i)
                {
                    const Other &o = g_other[size_t(i)];
                    if (!o.used || o.late) continue;
                    const bool waits = o.race < g_raceCount || (o.race == g_raceCount && !o.ready) || now - o.heard > 3.0;
                    if (waits) missing |= 1u << i;
                    if (waits && lost(o)) { if (!(without & (1u << i))) { without |= 1u << i; std::fprintf(stderr, "[online] player %d is not waited for any more, %.1f s\n", i, now - since); } continue; }
                    if (waits) all = false;
                    if (i == lowest && go == 0.0 && o.race == g_raceCount && o.go > 0.0) go = o.go - o.offset;
                }
            }
            g_missing = go > 0.0 || g_go > 0.0 ? 0u : missing;
            if (lowest == g_me && all && g_go == 0.0)
            {
                // Far enough ahead for the one with the worst connection to hear of it in time.
                double away = 0.0; bool others = false;
                { std::lock_guard<std::mutex> hold(g_lock); for (const Other &o : g_other) if (o.used && !o.late) { others = true; away = std::max(away, o.ping); } }
                g_go = now + (others ? std::clamp(0.35 + away * 2.5, 0.6, 2.5) : 0.02); // alone nobody has to hear of it, and the picture stood still for as long
            }
            if (lowest == g_me) go = g_go;
            tell(uint8_t(2u | (g_go > 0.0 ? 4u : 0u)), {});
            if (go > 0.0 && now >= go) { std::fprintf(stderr, "[online] go after %.2f s, %.1f ms late\n", now - since, (now - go) * 1000.0); g_count = go; g_counted = 0.0; { std::lock_guard<std::mutex> hold(g_lock); g_go = go; } return; }
            if (now - since > most) { std::fprintf(stderr, "[online] nobody came in %.0f s: starting alone\n", most); return; }
            srfall::alive(); std::this_thread::sleep_for(std::chrono::milliseconds(go > 0.0 && go - now < 0.03 ? 1 : 15));
        }
    }

    // The eight cars are the same for everybody: the players in their order, then the game's own drivers. Each game makes its own player first.
    int people() { int n = 1; for (const Other &o : g_other) n += o.used; return n; }
    std::array<int, PLACES> g_place{-1, -1, -1, -1, -1, -1, -1, -1}; // where each player stands among them; who comes later has the place of a driver of the game
    void arrange() { int n = 0; for (int i = 0; i < PLACES; ++i) g_place[size_t(i)] = i == g_me || g_other[size_t(i)].used ? n++ : -1; }
    int seat(int who) { return who < 0 || who >= PLACES ? -1 : g_place[size_t(who)]; } // (declared above)
    int whose(int place) { for (int i = 0; i < PLACES; ++i) if ((i == g_me || g_other[size_t(i)].used) && g_place[size_t(i)] == place) return i; return -1; } // -1: a driver of the game
    int common(int index) // from the order of this game to the one of all
    {
        const int mine = seat(g_me);
        return index == 0 ? mine : index <= mine ? index - 1 : index;
    }
    // Who keeps the game's own drivers: the first of the players who are still racing (a game whose player has finished ends the race for all of its cars).
    // When all have finished: the last one to do so, whose game had them until the end.
    bool g_over = false;            // I have finished
    std::atomic<int> g_stage{0};    // of the race; from 8 on: the results
    bool here(int who, double now) { const Other &o = g_other[size_t(who)]; return who == g_me ? !g_late || g_drive : o.used && now - o.heard < 1.2 && o.race == g_raceCount && (!o.late || o.drives); }
    int keeper(double now)
    {
        int last = g_me; float longest = -1.0f;
        for (int i = 0; i < PLACES; ++i)
        {
            if (!here(i, now)) continue;
            const Result &o = g_results[size_t(seat(i))];
            if (!(i == g_me ? g_over || o.known : o.known)) return i;
            if (o.total > longest) { longest = o.total; last = i; }
        }
        return last;
    }
    // Who drives a car: its player; when that one is gone, the game of the keeper; -1: nobody any more, as its race is over.
    int driver(int place, double now)
    {
        if (const int i = whose(place); i >= 0)
        {
            if (here(i, now)) return i;
            if (g_results[size_t(place)].known) return -1;
        }
        return keeper(now);
    }
    std::atomic<bool> g_go1{false};  // the countdown of this race has begun
    std::atomic<bool> g_gone{false}; // and the waiting for the others is over
    std::atomic<bool> g_made{false}; // its eight cars are there
    uint32_t g_dice = 0u;

    std::array<std::atomic<uint32_t>, PLACES> g_theirs{}; // whose car it is, by the number of the other
}

namespace sronline
{
    bool on() { static const bool yes = open(); return yes || g_on.load(std::memory_order_relaxed); }
    int me() { return on() ? g_me : 0; }
    bool theirs(uint32_t car)
    {
        if (!on()) return false;
        for (const auto &c : g_theirs) if (c.load(std::memory_order_relaxed) == car) return true;
        return false;
    }
    int whoDrives(uint32_t car)
    {
        if (on() && car) for (size_t i = 0; i < g_theirs.size(); ++i) if (g_theirs[i].load(std::memory_order_relaxed) == car) return whose(int(i));
        return -1;
    }
    bool person(uint32_t car)
    {
        if (!on()) return false;
        for (size_t i = 0; i < g_theirs.size(); ++i) if (g_theirs[i].load(std::memory_order_relaxed) == car) return whose(int(i)) >= 0;
        return false;
    }

    bool listenFor(Heard heard)
    {
        g_heardRoom = heard;
        if (g_socket != INVALID_SOCKET) return true;
        const bool local = std::getenv("SR_LOCAL") != nullptr;
        if (const char *const at = std::getenv("SR_DOOR")) return door(kFirstPort + std::atoi(at), local, true); // tests: always the same house
        for (int i = 0; i < kPorts; ++i) if (door(kFirstPort + i, local, i == kPorts - 1)) return true;
        return false;
    }
    bool local() { return g_local; }
    void sendOut(const Address &to, const void *data, size_t size);
    // Tests: SR_LAG="110,40,3" keeps what leaves here for so many milliseconds, up to so many more by chance, and loses so many of a hundred.
    bool lags(const Address &to, const void *data, size_t size)
    {
        static const char *const text = std::getenv("SR_LAG");
        if (!text) return false;
        static float ms = 0.0f, more = 0.0f, lost = 0.0f;
        struct Late { double when; Address to; std::string what; };
        static std::mutex hold; static std::deque<Late> queue; static std::mt19937 dice(7u);
        static const bool begun = [] {
            std::sscanf(text, "%f,%f,%f", &ms, &more, &lost);
            std::thread([] { for (;;) { std::this_thread::sleep_for(std::chrono::milliseconds(1)); std::vector<Late> due; { std::lock_guard<std::mutex> h(hold); for (auto i = queue.begin(); i != queue.end();) if (i->when <= wall()) { due.push_back(*i); i = queue.erase(i); } else ++i; } for (const Late &l : due) sendOut(l.to, l.what.data(), l.what.size()); } }).detach();
            return true; }();
        (void)begun;
        std::lock_guard<std::mutex> h(hold); const auto any = [] { return float(dice() & 0xFFFFu) / 65536.0f; };
        if (any() * 100.0f < lost) return true;
        queue.push_back({wall() + 0.001 * double(ms + more * any()), to, std::string(static_cast<const char *>(data), size)});
        return true;
    }
    bool mute() // tests: SR_TESTMUTE="every,for" in seconds: in the race nothing leaves here for a while, now and then
    {
        static float every = 0.0f, for8 = 0.0f; static const bool on = [] { const char *v = std::getenv("SR_TESTMUTE"); return v && std::sscanf(v, "%f,%f", &every, &for8) == 2; }();
        return on && g_go > 0.0 && wall() > g_go + 8.0 && std::fmod(wall() - g_go, double(every)) < double(for8);
    }
    void straight(const Address &to, const void *data, size_t size) { if (!mute() && !lags(to, data, size)) sendOut(to, data, size); }
    void sendOut(const Address &to, const void *data, size_t size)
    {
        if (g_socket == INVALID_SOCKET || to.port == 0) return;
        sockaddr_in a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = to.ip; a.sin_port = to.port;
        if (const sockaddr_in &box = houses(); box.sin_port) { char all[1500]; if (size + 6 > sizeof all) return; std::memcpy(all, &to.ip, 4); std::memcpy(all + 4, &to.port, 2); std::memcpy(all + 6, data, size); sendto(g_socket, all, int(size + 6), 0, reinterpret_cast<const sockaddr *>(&box), sizeof box); return; }
        sendto(g_socket, static_cast<const char *>(data), int(size), 0, reinterpret_cast<const sockaddr *>(&a), sizeof a);
    }
    void send(const Address &to, const void *data, size_t size)
    {
        if (g_socket == INVALID_SOCKET || to.port == 0) return;
        sockaddr_in a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = to.ip; a.sin_port = to.port;
        out(a, data, size);
    }
    uint16_t port() { sockaddr_in a{}; int n = sizeof a; return g_socket != INVALID_SOCKET && getsockname(g_socket, reinterpret_cast<sockaddr *>(&a), &n) == 0 ? a.sin_port : uint16_t(0); }
    double now() { return wall(); }
    void chosen(const std::array<std::string, 8> &cars) { std::lock_guard<std::mutex> hold(g_lock); g_chosen = cars; }
    unsigned missing() { return g_missing; }
    void race(int me, const std::array<Address, 8> &others, uint32_t number, uint32_t dice, const std::array<int, 8> *places)
    {
        std::lock_guard<std::mutex> hold(g_lock);
        g_me = me; g_raceCount = number - 1u; g_dice = dice; if (const char *same = std::getenv("SR_DICE")) g_dice = uint32_t(std::atoi(same)); // tests: the same luck again
        for (int i = 0; i < PLACES; ++i)
        {
            Other fresh;
            if (const Address &a = others[size_t(i)]; i != me && a.port) { fresh.used = true; fresh.to.sin_family = AF_INET; fresh.to.sin_addr.s_addr = a.ip; fresh.to.sin_port = a.port; }
            fresh.late = places != nullptr;
            g_other[size_t(i)] = fresh;
        }
        arrange();
        if (places) for (int i = 0; i < PLACES; ++i) if (i == me || g_other[size_t(i)].used) g_place[size_t(i)] = (*places)[size_t(i)];
        g_late = places != nullptr; g_drive = false; g_lights = false; g_tooLate = false; g_lap = 1; for (auto &w : g_way) w = 0.0f;
        for (Shown &o : g_shown) o = {};
        g_hits.clear(); g_said.clear(); g_results = {}; g_room = {}; g_blows = {}; g_kick = {}; g_felt = {}; g_shoved = {}; g_went = {}; g_health.fill(1.0f); g_fightAt = 0.0; g_decided = 0.0; g_dial = -1; for (auto &c : g_fallen) c.store(0u, std::memory_order_relaxed);
        g_go1 = false; g_gone = false; g_made = false; g_over = false; g_go = 0.0; g_count = 0.0; g_stage = 0;
        for (auto &c : g_theirs) c.store(0u, std::memory_order_relaxed);
        g_on = true;
        std::fprintf(stderr, "[online] race %u: I am %d of %d%s\n", number, me, people(), places ? ", under way" : "");
    }
    void joins(int who, const Address &at, int place)
    {
        if (who < 0 || who >= PLACES || who == g_me || place < 0 || place >= 8 || !at.port) return;
        std::lock_guard<std::mutex> hold(g_lock);
        if (whose(place) == g_me) return;
        for (int i = 0; i < PLACES; ++i) if (i != g_me && g_place[size_t(i)] == place) { g_other[size_t(i)].used = false; g_place[size_t(i)] = -1; }
        Other fresh; fresh.used = fresh.late = true; fresh.to.sin_family = AF_INET; fresh.to.sin_addr.s_addr = at.ip; fresh.to.sin_port = at.port;
        g_other[size_t(who)] = fresh; g_place[size_t(who)] = place;
        std::fprintf(stderr, "[online] %d comes in at place %d\n", who, place);
    }
    void leaves(int who)
    {
        std::lock_guard<std::mutex> hold(g_lock);
        if (who < 0 || who >= PLACES || who == g_me || !g_other[size_t(who)].used || g_place[size_t(who)] < 0 || g_results[size_t(g_place[size_t(who)])].known) return; // who has finished stays in the results
        std::fprintf(stderr, "[online] %d gives place %d back\n", who, g_place[size_t(who)]);
        g_other[size_t(who)] = {}; g_place[size_t(who)] = -1;
    }
    std::array<Place, 8> field()
    {
        std::array<Place, 8> all;
        static const float test = std::getenv("SR_TESTFINISH") ? float(::number("SR_TESTFINISH")) : 1000.0f;
        const float last = std::min(test, float(g_lapsOf.load()) + 1.0f) - 0.45f; // who comes in later than that would hardly race
        std::lock_guard<std::mutex> hold(g_lock);
        for (int i = 0; i < 8; ++i)
        {
            Place &p = all[size_t(i)]; const float way = g_way[size_t(i)];
            std::memcpy(p.car, g_room.cars[i], sizeof p.car); p.who = whose(i);
            p.free = g_on && g_go1 && g_made && g_room.settled && g_stage < 6 && p.who < 0 && !g_results[size_t(i)].known && way > 1.0f && way < last && (!g_survival || (g_fightAt > 0.0 && g_decided == 0.0 && wall() - g_fightAt < 110.0));
        }
        return all;
    }
    bool taking() { return g_on && g_late && !g_drive; }
    bool tooLate() { return g_on && g_tooLate; }
    bool drives(int who) { std::lock_guard<std::mutex> hold(g_lock); return who == g_me ? !g_late || g_drive : who >= 0 && who < PLACES && g_other[size_t(who)].used && (!g_other[size_t(who)].late || g_other[size_t(who)].drives); }
    bool over(int who) { std::lock_guard<std::mutex> hold(g_lock); const int p = seat(who); return p >= 0 && g_results[size_t(p)].known; }
    int lap() { return g_lap; }
    void alone()
    {
        if (!g_on.exchange(false)) return;
        for (auto &c : g_theirs) c.store(0u, std::memory_order_relaxed);
        std::fprintf(stderr, "[online] alone again\n");
    }
    uint32_t dice() { return g_on.load(std::memory_order_relaxed) ? g_dice : 0u; }
    std::array<Final, 8> finals()
    {
        std::array<Final, 8> all;
        std::lock_guard<std::mutex> hold(g_lock);
        const Room *host = seat(g_me) == 0 || g_room.settled ? &g_room : nullptr;
        for (const Other &o : g_other) if (!host && o.used) { host = &o.room; break; }
        for (int i = 0; i < 8; ++i)
        {
            Final &f = all[size_t(i)]; const Result &o = g_results[size_t(i)];
            f.known = o.known; f.total = o.total; f.best = o.best; f.points = o.points;
            if (host) std::memcpy(f.car, host->cars[i], sizeof f.car);
            f.who = whose(i);
        }
        return all;
    }
    int ping(int who)
    {
        std::lock_guard<std::mutex> hold(g_lock);
        if (who < 0 || who >= PLACES || !g_other[size_t(who)].used || wall() - g_other[size_t(who)].heard > 2.0) return -1;
        return int(g_other[size_t(who)].ping * 1000.0 + 0.5);
    }
    int stage() { return g_stage; }
    bool begun() { return g_go1; }
    double since()
{
    if (!g_on.load(std::memory_order_relaxed)) return -1.0;
    std::lock_guard<std::mutex> hold(g_lock);
    if (g_late && g_go == 0.0) // I came in later: the others know when it began
        for (const Other &o : g_other) if (o.used && o.race == g_raceCount && o.go > 0.0 && o.tries.size() >= 6u) { g_go = o.go - o.offset; break; }
    if (static double told = 0.0; g_late && g_go == 0.0 && wall() - told > 2.0) { told = wall(); for (int i = 0; i < 8; ++i) if (const Other &o = g_other[size_t(i)]; o.used) std::fprintf(stderr, "[online] no clock yet: %d race %u mine %u go %.2f answers %zu\n", i, o.race, g_raceCount, o.go, o.tries.size()); }
    return g_go > 0.0 ? wall() - g_go : -1.0;
}
void survival(bool on) { g_survival = on; }
void bots(const std::vector<std::string> &cars) { std::lock_guard<std::mutex> hold(g_lock); g_bots = cars; }
Fight fight()
{
    Fight f; f.on = g_on && g_survival; if (!f.on) return f;
    const double now = wall(), at = g_fightAt; std::lock_guard<std::mutex> hold(g_lock);
    f.left = at > 0.0 ? std::clamp(kFight - float((g_decided > 0.0 ? g_decided : now) - at), 0.0f, kFight) : kFight; f.done = g_decided > 0.0; f.ago = f.done ? float(now - g_decided) : 0.0f; f.alive = 0; f.mine = seat(g_me);
    for (int i = 0; i < 8; ++i)
    {
        const Result &o = g_results[size_t(i)]; auto &c = f.cars[i]; c.out = o.known && o.total > kOut; f.alive += !c.out; c.health = c.out ? 0.0f : g_health[size_t(i)];
        c.life = c.out ? 4000.0f - o.total : kFight - f.left; c.killer = o.killer; c.ago = o.known ? float(now - o.when) : 0.0f; c.who = whose(i); std::memcpy(c.car, g_room.cars[i], sizeof c.car); if (c.out && o.killer >= 0) ++f.cars[o.killer].broke;
    }
    return f;
}
void shows(const std::string &car) { std::lock_guard<std::mutex> hold(g_lock); g_poster = car; }
bool gone() { return g_gone; }
    bool loaded() { return g_made; }
}

// Cars that come from elsewhere already know what they did to each other: here they only meet mine and the drivers that this game keeps.
// (Each part says what it is, +0x40, and what it meets, +0x48; two parts meet when either asks for the other. 0x20 is the body of a car;
// what it is must stay: around each car there is a bubble of 37 m that feels who is near, and it pushes whatever it does not know.)
static void parts(uint8_t *rdram, uint32_t body, bool theirs)
{
    const auto word = [&](uint32_t a) { uint32_t v; std::memcpy(&v, rdram + (a & 0x7FFFFFCu), 4); return v; };
    uint32_t g = word(body + 0x1Cu);
    for (int n = 0; n < 30 && g >= 0x100000u && g < 0x8000000u && word(g + 0xCu) == body; ++n, g = word(g + 0x10u))
        if (word(g + 0x40u) == 0x20u)
        {
            const uint32_t meets = theirs ? word(g + 0x48u) & ~0x20u : word(g + 0x48u) | 0x20u;
            std::memcpy(rdram + ((g + 0x48u) & 0x7FFFFFCu), &meets, 4);
        }
}

// The game makes the cars of a race one after the other (0x4D1E20): first the player's, then the others, by their names.
int srPlayers(); // speed_racer.cpp
static std::mutex g_aloneLock; static sronline::Alone g_alone;
sronline::Alone sronline::solo() { std::lock_guard<std::mutex> hold(g_aloneLock); return g_alone; }
void srCarMade(uint8_t *rdram, uint32_t list, uint32_t name)
{
    if (name == 0u) return;
    uint32_t index; std::memcpy(&index, rdram + ((list + 0xCu) & 0x7FFFFFCu), 4);
    char *text = reinterpret_cast<char *>(rdram + (name & 0x7FFFFFFu));
    const std::string given(text, strnlen(text, 40));
    if (index >= 8u || given.size() > LONGEST) return;
    if (!sronline::on())
    {
        std::lock_guard<std::mutex> hold(g_aloneLock); if (index == 0u) { ++g_alone.race; g_alone.cars[1].clear(); std::fprintf(stderr, "[race] alone: I drive %s\n", given.c_str()); }
        if (index < 2u) g_alone.cars[index] = given; if (index == 1u && srPlayers() >= 2) std::fprintf(stderr, "[race] and player 2 %s\n", given.c_str());
        return;
    }
    const double since = wall();
    static std::array<std::string, 8> spare; static size_t spares = 0;
    const int mine = seat(g_me);
    if (index == 0u)
    {
        ++g_raceCount; g_go1 = false; g_gone = false; g_go = 0.0; g_count = 0.0; spares = 0;
        std::unique_lock<std::mutex> hold(g_lock);
        g_room = {}; g_room.from = uint8_t(g_me); g_room.race = g_raceCount; g_room.asks = 1;
        std::snprintf(g_room.car, sizeof g_room.car, "%s", given.c_str());
        if (g_late) // it is settled long ago
        {
            for (;;)
            {
                const Other *one = nullptr;
                for (const Other &o : g_other) if (o.used) { if (o.room.race == g_raceCount && o.room.settled) { one = &o; break; } send(o, g_room, true); }
                if (one) { std::memcpy(g_room.cars, one->room.cars, sizeof g_room.cars); g_room.settled = 1; }
                if (one || wall() - since > 10.0) break;
                hold.unlock(); srfall::alive(); std::this_thread::sleep_for(std::chrono::milliseconds(20)); hold.lock();
            }
            std::fprintf(stderr, "[online] race %u: I come in with %s, place %d (%s); asked for %.2f s\n", g_raceCount, given.c_str(), mine, g_room.cars[mine], wall() - since);
            return;
        }
        for (;;) // what the others have chosen
        {
            bool all = true; unsigned missing = 0u; const double waited = wall() - since;
            for (int i = 0; i < PLACES; ++i)
                if (const Other &o = g_other[size_t(i)]; o.used)
                {
                    send(o, g_room, waited > 0.25);
                    if (o.room.race == g_raceCount && o.room.car[0]) continue;
                    missing |= 1u << i;
                    if (waited < 1.0 || g_chosen[size_t(i)].empty()) all = false; // the room knows what it drives: no need to wait for the word of its game
                }
            g_missing = missing;
            if (all && missing) std::fprintf(stderr, "[online] not heard yet: players %x; their cars are taken from the room\n", missing);
            if (all || waited > 30.0) break;
            hold.unlock(); srfall::alive(); std::this_thread::sleep_for(std::chrono::milliseconds(20)); hold.lock();
        }
        for (int i = 0; i < PLACES; ++i)
            if (const char *car = i == g_me ? g_room.car : !g_other[size_t(i)].used ? nullptr : g_other[size_t(i)].room.race == g_raceCount && g_other[size_t(i)].room.car[0] ? g_other[size_t(i)].room.car : g_chosen[size_t(i)].c_str())
                std::snprintf(g_room.cars[seat(i)], sizeof g_room.cars[0], "%s", car);
        std::fprintf(stderr, "[online] race %u: I drive %s; asked the others for %.2f s\n", g_raceCount, given.c_str(), wall() - since);
        return;
    }
    const int place = common(int(index));
    std::string wanted;
    std::unique_lock<std::mutex> hold(g_lock);
    if (g_late) wanted = g_room.cars[place];
    else if (mine == 0) // I settle the game's own drivers
    {
        const auto taken = [&](const std::string &n) { for (int i = 0; i < 8; ++i) if (i != place && n == g_room.cars[i]) return true; return false; };
        if (whose(place) >= 0) { wanted = g_room.cars[place]; spare[spares++] = given; }
        else
        {
            wanted = given;
            while (!g_bots.empty() && taken(g_bots.front())) g_bots.erase(g_bots.begin());
            if (!g_bots.empty()) { wanted = g_bots.front(); g_bots.erase(g_bots.begin()); if (given != wanted && spares < 8u) spare[spares++] = given; } // the same ones as in the race before
            else if (!g_poster.empty() && !taken(g_poster)) { wanted = g_poster; if (given != wanted) spare[spares++] = given; } // the one of the loading screen does race
            g_poster.clear();
            for (size_t i = 0; taken(wanted) && i < spares; ++i) wanted = spare[i];
            std::snprintf(g_room.cars[place], sizeof g_room.cars[0], "%s", wanted.c_str());
        }
        if (index == 7u) { g_room.settled = 1; for (const Other &o : g_other) if (o.used) send(o, g_room, true); }
    }
    else
        for (;;)
        {
            const Other *host = nullptr; // the first of them settles it, but whoever has heard it can tell me
            for (const Other &o : g_other) if (o.used && o.room.race == g_raceCount && o.room.settled) { host = &o; break; }
            if (host) { wanted = host->room.cars[place]; std::memcpy(g_room.cars, host->room.cars, sizeof g_room.cars); g_room.settled = 1; break; }
            static uint32_t race8 = 0; static double from8 = 0.0; if (race8 != g_raceCount) { race8 = g_raceCount; from8 = since; } // for all the cars together, not for each of them
            bool speaks = false; for (const Other &o : g_other) speaks = speaks || (o.used && o.room.race == g_raceCount);
            if (wall() - from8 > (speaks ? 40.0 : 12.0)) break; // nobody at all: the cars that this game wanted will do
            for (const Other &o : g_other) if (o.used) send(o, g_room, wall() - from8 > 0.25);
            hold.unlock(); srfall::alive(); std::this_thread::sleep_for(std::chrono::milliseconds(20)); hold.lock();
        }
    hold.unlock();
    if (!wanted.empty() && wanted.size() < 15u) std::memcpy(text, wanted.c_str(), wanted.size() + 1u); // its own text always has room for that
    std::fprintf(stderr, "[online] car %u is place %d: %s (the game wanted %s)\n", index, place, text, given.c_str());
    if (index == 7u) g_made = true;
}
// Where on the grid (0x4FBC50): by the order of all.
int srGridPlace(int index) { return sronline::on() && index >= 0 && index < 8 ? common(index) : index; }
// How much time the next picture of the game brings (0x142AA0). The game forgets what goes beyond its longest step, so a computer that
// stumbles would count 3, 2, 1 later than the others: until the start the count goes by the clock of all.
float srStep(float step, float most)
{
    if (!sronline::on() || g_count <= 0.0) return step;
    static const char *const stall = std::getenv("SR_STALL"); // tests: "at,for" in seconds: this computer stumbles in the countdown
    static double stalled = 0.0; float at8 = 0.0f, for8 = 0.0f;
    if (stall && stalled != g_count && std::sscanf(stall, "%f,%f", &at8, &for8) == 2 && wall() - g_count > at8)
    {
        stalled = g_count; std::fprintf(stderr, "[online] stumbling for %.2f s, longest step %.3f\n", for8, most);
        srfall::alive(); std::this_thread::sleep_for(std::chrono::milliseconds(int(for8 * 1000.0f)));
    }
    if (std::getenv("SR_OLDCOUNT")) return step;
    const double due = wall() - g_count;
    if (due > 20.0) { g_count = 0.0; return step; }
    const float now = float(std::clamp(due - g_counted, 0.0, double(most)));
    g_counted += now;
    return now;
}
// The race goes to another stage (0x40BAB0).
void srRaceShows(); // speed_racer.cpp
void srRaceStage(int stage)
{
    if (stage >= 2) srRaceShows();
    if (!sronline::on()) return;
    g_stage = stage;
    std::fprintf(stderr, "[online] stage %d at %.2f\n", stage, wall());
}
// "Begin race" was pressed (GABeginRace, 0x406CF0): the countdown comes next, for all at the same moment.
void srRaceBegins()
{
    if (!sronline::on() || g_go1 || !g_raceCount) return;
    g_go1 = true;
    waitForAll();
    g_gone = true;
}

namespace
{
    uint32_t word(const uint8_t *rdram, uint32_t a) { uint32_t v; std::memcpy(&v, rdram + (a & 0x7FFFFFCu), 4); return v; }
    float real(const uint8_t *rdram, uint32_t a) { float v; std::memcpy(&v, rdram + (a & 0x7FFFFFCu), 4); return v; }
    uint8_t octet(const uint8_t *rdram, uint32_t a) { return rdram[a & 0x7FFFFFFu]; }
    uint32_t carAt(const uint8_t *rdram, int place) // place: in the order of all
    {
        const uint32_t race = word(rdram, word(rdram, 0x5ED460u) + 0x30u), cars = word(rdram, race + 0x140u), count = std::min(word(rdram, cars + 0xCu), 8u), list = word(rdram, cars + 0x10u);
        if (!race || !cars) return 0u;
        for (uint32_t k = 0; k < count; ++k) if (common(int(k)) == place) return word(rdram, list + k * 4u);
        return 0u;
    }
    int placeOf(const uint8_t *rdram, uint32_t car) { for (int i = 0; i < 8; ++i) if (car && carAt(rdram, i) == car) return i; return -1; }
    // How strong the move is that a car is making: as the game counts it when two of them meet (0x3E6200).
    uint8_t fighting(const uint8_t *rdram, uint32_t at)
    {
        const bool down = octet(rdram, at + 0x4AAu) || octet(rdram, at + 0x48Bu) || word(rdram, at + 0x7A4u);
        if (octet(rdram, at + 0x4A3u) || octet(rdram, at + 0x4A1u) || (octet(rdram, at + 0x491u) && !down)) return 250u;
        if (octet(rdram, at + 0x4A4u)) return 200u;
        return real(rdram, at + 0x53Cu) > 0.0f ? 150u : 0u;
    }
    // The game ends the race for everybody half a minute after the first one is there, and gives who is still on the way the time of that
    // moment. A way of n laps ends at n + 1. Without having got there the time is one that nobody can have, longer for who was further behind.
    float missed(const uint8_t *rdram, uint32_t car)
    {
        static const float line = std::getenv("SR_TESTFINISH") ? float(number("SR_TESTFINISH")) : 0.0f; // (tests that end early)
        const float whole = line > 0.0f ? std::min(line, float(word(rdram, word(rdram, 0x5ED7A4u) + 0x98u)) + 1.0f) : float(word(rdram, word(rdram, 0x5ED7A4u) + 0x98u)) + 1.0f, way = real(rdram, car + 0x488u);
        return whole < 1.0f || !(way < whole - 0.008f) ? 0.0f : 5998.0f - 7.0f * std::clamp(way / whole, 0.0f, 1.0f);
    }
    void stands(const uint8_t *rdram, uint32_t car, uint32_t at, State &s) // how a car of mine stands in the race
    {
        const uint32_t meter = word(rdram, car + 0x1A4u), info = word(rdram, car + 0x84u), laps = word(rdram, car + 0x1A0u);
        s.state = uint8_t(word(rdram, car + 0x1A8u)); s.level = uint8_t(std::min(word(rdram, at + 0x41Cu), 4u)); s.left = real(rdram, at + 0x530u);
        s.health = real(rdram, meter + 0x64u); s.bar = real(rdram, meter + 0x30u); s.boosts = uint8_t(std::min(word(rdram, meter + 0x58u), 20u));
        s.laps = uint8_t(word(rdram, info + 0x20u)); s.round = uint8_t(word(rdram, laps + 0x24u));
        s.total = real(rdram, info + 0x1Cu); s.lap = real(rdram, info + 0x10u); s.best = real(rdram, info + 0x14u); s.points = word(rdram, info + 0x30u);
        s.fight = fighting(rdram, at);
        if (const float way = real(rdram, car + 0x488u); way > 0.0f && way < 1000.0f) s.fell = -way; // how far it is, as only its own game knows for certain (srWay)
        if (const int k = placeOf(rdram, car); k >= 0)
        {
            const uint64_t n = g_knock[size_t(k)].load(std::memory_order_relaxed);
            s.knocks = uint8_t(n); s.knock = uint8_t(n >> 8); for (int i = 0; i < 3; ++i) s.side[i] = int8_t(uint8_t(n >> (16 + 8 * i)));
            // How it was at the moment it ended: the car goes on by itself afterwards.
            static std::array<float, 8> late{}; static std::array<bool, 8> ended8{};
            const bool ended = s.state == 6u || (octet(rdram, car + 0x4B0u) & 2u) != 0u;
            if (ended && !ended8[size_t(k)]) late[size_t(k)] = missed(rdram, car);
            ended8[size_t(k)] = ended;
            if (ended && late[size_t(k)] > 0.0f) s.total = late[size_t(k)];
            if (g_survival && g_results[size_t(k)].known) { s.fell = g_results[size_t(k)].total; s.killer = uint8_t(g_results[size_t(k)].killer); }
        }
    }
    // ... and one that somebody else drives, here.
    void stand(uint8_t *rdram, int place, uint32_t car, uint32_t at, const State &s, float t, bool own = false)
    {
        const auto put = [&](uint32_t a, auto v) { static_assert(sizeof v == 4); std::memcpy(rdram + (a & 0x7FFFFFCu), &v, 4); };
        const uint32_t meter = word(rdram, car + 0x1A4u), info = word(rdram, car + 0x84u), laps = word(rdram, car + 0x1A0u);
        put(meter + 0x64u, s.health); put(meter + 0x30u, s.bar); put(meter + 0x58u, uint32_t(s.boosts));
        put(info + 0x30u, s.points);
        g_knocked[size_t(place)].store(knockOf(s), std::memory_order_relaxed);
        const bool finished = s.state == 6u;
        if (finished || !g_over)
        {
            put(info + 0x1Cu, s.total + (finished ? 0.0f : t)); put(info + 0x10u, s.lap + (finished ? 0.0f : t)); put(info + 0x14u, s.best); put(info + 0x20u, uint32_t(s.laps));
            static std::array<int, 8> wrong{};
            if (uint8_t(word(rdram, laps + 0x24u)) == s.round) wrong[size_t(place)] = 0;
            else if (++wrong[size_t(place)] > 60) { put(laps + 0x24u, uint32_t(s.round)); wrong[size_t(place)] = 0; } // (at the line the two change a moment apart)
        }
        if (own) return; // (my car, not in my hands yet: the lights and the engine are for me)
        // Its state is changed by the game's own routine, which also shows it: the car breaks, vanishes, comes back.
        uint32_t state = word(rdram, car + 0x1A8u);
        const uint32_t wants = s.state == 8u ? 2u : s.state == 3u ? 0u : s.state;
        if (state != wants && !(g_over && !finished) && !(state == 2u && wants == 1u)) // (the start is the same moment for all: what was told is a little older)
        {
            if (state == 0u && (wants == 2u || wants == 6u) && real(rdram, car + 0x47Cu) != 0.0f) srcalls::ask(0x4BDD00u, car);
            if (!(state == 0u && wants == 2u && real(rdram, car + 0x47Cu) != 0.0f)) srcalls::ask(0x4B9630u, car, wants);
            std::fprintf(stderr, "[online] place %d: state %u, now %u, health %.2f, at %.2f\n", place, state, wants, s.health, s.at);
        }
        const float left = s.left - t, here = real(rdram, at + 0x530u);
        if (s.level > 0u && left > 0.05f && (word(rdram, at + 0x41Cu) != s.level || here <= 0.0f))
        {
            put(at + 0x41Cu, uint32_t(s.level) - 1u);
            srcalls::ask(0x4D85A0u, at);
            if (g_log) std::fprintf(g_log, "T %d %.3f turbo %u for %.2f s\n", place, s.at, s.level, left);
        }
        else if (s.level > 0u && left > 0.05f) put(at + 0x530u, left);
        else if (here > 0.02f) put(at + 0x530u, 0.02f); // it ends here too
    }
}
void sronline::strikes(const uint8_t *ram, uint32_t car, float hard, const float *from)
{
    const int k = on() && ram ? placeOf(ram, car) : -1;
    if (k < 0) return;
    uint64_t n = uint8_t(g_knock[size_t(k)].load(std::memory_order_relaxed) + 1u) | uint64_t(uint8_t(std::clamp(hard * 4.0f, 1.0f, 255.0f))) << 8;
    for (int i = 0; i < 3; ++i) n |= uint64_t(uint8_t(int8_t(std::clamp(from[i], -1.0f, 1.0f) * 127.0f))) << (16 + 8 * i);
    g_knock[size_t(k)].store(n, std::memory_order_relaxed);
}
bool sronline::struck(const uint8_t *ram, uint32_t car, float &hard, float *from)
{
    static std::array<uint64_t, 8> seen{};
    const int k = on() && ram ? placeOf(ram, car) : -1;
    if (k < 0) return false;
    const uint64_t n = g_knocked[size_t(k)].load(std::memory_order_relaxed), was = std::exchange(seen[size_t(k)], n);
    if (!n || !was || uint8_t(n) == uint8_t(was)) return false; // (the first word about a car is not a blow)
    hard = float(uint8_t(n >> 8)) * 0.25f;
    for (int i = 0; i < 3; ++i) from[i] = float(int8_t(uint8_t(n >> (16 + 8 * i)))) / 127.0f;
    return true;
}
// What the game may not decide here, as the car is somebody else's: its state, health, turbo and laps.
static bool finished(const uint8_t *rdram) { const uint32_t car = carAt(rdram, seat(g_me)); return car && (octet(rdram, car + 0x4B0u) & 2u); }
bool srHoldState(uint8_t *rdram, uint32_t car, uint32_t state)
{
    if (sronline::taking() && !srcalls::running() && placeOf(rdram, car) == seat(g_me))
    {
        if (state == 2u && !g_lights) { g_lightsAt = wall(); g_lights = true; std::fprintf(stderr, "[online] the lights are out for me\n"); }
        return state != 1u && state != 2u;
    }
    return !srcalls::running() && sronline::theirs(car) && !(state == 6u && finished(rdram)) && word(rdram, car + 0x1A8u) != state;
}
bool srHoldMeter(uint8_t *rdram, uint32_t meter) { return !srcalls::running() && sronline::theirs(word(rdram, meter + 0x94u)); }
bool srHoldLap(uint8_t *rdram, uint32_t info) { return sronline::theirs(word(rdram, info + 8u)); }
bool srHoldBoost(uint8_t *rdram, uint32_t at) { return !srcalls::running() && sronline::theirs(word(rdram, at + 0x750u)); }
// The game keeps a car between the walls of the piece of track it was on (0x4DF420). One that somebody else drives is put where it
// really is, maybe far from that piece: it was then pushed aside by a hundred metres in every step, for seconds. Its own game does this.
// Two cars that touch: each computer moves its own car by what it sees, and the other one stands in its place like a wall. So the one who ran into another was
// thrown back, and the other never felt it. The game whose car runs into somebody else's says so at once, how hard and which way, as two cars of these weights would
// part; the other's car is pushed there, and here it already goes that way until its own game has answered.
namespace
{
    bool oldBlows() { static const bool o = std::getenv("SR_OLDSHOVE") != nullptr; return o; } // tests, to compare
}
constexpr float kMostShove = 60.0f; // m/s
static void shoves(uint8_t *rdram, int one, uint32_t car, uint32_t body, double clock)
{
    if (oldBlows() || one < 0 || one >= 8) return;
    const auto get = [&](uint32_t a, auto &v) { std::memcpy(&v, rdram + (a & 0x7FFFFFCu), sizeof v); };
    V a, v; get(body + 0x98u, a); get(body + 0xE8u, v);
    const Push was = std::exchange(g_went[size_t(one)], Push{v, clock});
    if (clock <= was.at || clock - was.at > 0.05 || word(rdram, car + 0x1A8u) != 2u) return;
    const V change = v - was.by; const float hard = length(change); if (hard < 0.9f) return;
    for (int two = 0; two < 8; ++two)
    {
        const uint32_t c = two == one ? 0u : carAt(rdram, two); if (!c || !sronline::theirs(c) || word(rdram, c + 0x1A8u) != 2u) continue;
        const uint32_t at2 = word(rdram, c + 0x7Cu), b2 = word(rdram, at2 + 0x754u); if (b2 < 0x100000u || b2 >= 0x8000000u) continue;
        V a2, v2; Q q; get(b2 + 0x98u, a2); get(b2 + 0xE8u, v2); get(b2 + 0xD8u, q);
        const V rel = a - a2; if (dot(rel, rel) > 49.0f) continue;
        const V x{1 - 2 * (q.y * q.y + q.z * q.z), 2 * (q.x * q.y + q.w * q.z), 2 * (q.x * q.z - q.w * q.y)}, z{2 * (q.x * q.z + q.w * q.y), 2 * (q.y * q.z - q.w * q.x), 1 - 2 * (q.x * q.x + q.y * q.y)}, up = upOf(q);
        if (std::fabs(dot(rel, x)) > 2.9f || std::fabs(dot(rel, z)) > 5.6f || std::fabs(dot(rel, up)) > 2.0f) continue;
        const V n = change * (1.0f / hard); if (dot(n, rel) < 0.2f * length(rel)) continue; // it was thrown away from that car, not by a wall or a jump
        Push &felt = g_felt[size_t(one)][size_t(two)]; felt = clock - felt.at < 0.3 ? Push{felt.by + change, felt.at} : Push{change, clock};
        const float closing = dot(v2 + (clock - g_kick[size_t(two)].at < 0.3 ? g_kick[size_t(two)].by : V{}) - was.by, n);
        if (closing < 1.0f || clock - g_shoved[size_t(one)][size_t(two)] < 0.10) continue;
        const uint32_t at1 = word(rdram, car + 0x7Cu); const float m1 = std::clamp(real(rdram, at1 + 0x570u), 100.0f, 20000.0f), m2 = std::clamp(real(rdram, at2 + 0x570u), 100.0f, 20000.0f);
        V by = n * (-1.30f * closing * m1 / (m1 + m2)); by = limit(by - up * std::min(0.0f, dot(by, up)) - up * (0.6f * std::max(0.0f, dot(by, up))), kMostShove);
        const float fast = length(by); if (fast < 0.5f) continue;
        g_shoved[size_t(one)][size_t(two)] = clock;
        // It gives away as much itself. (Against a car that is held where its own game has it, the game's own knock took too little: faster than the other still, it went on into it.)
        static const bool soft = std::getenv("SR_OLDTOUCH") != nullptr; // tests, to compare
        if (const float due = std::min(1.30f * closing * m2 / (m1 + m2), kMostShove) - dot(felt.by, n); !soft && due > 0.3f) { const V level = n - up * dot(n, up); v = v + level * due; std::memcpy(rdram + ((body + 0xE8u) & 0x7FFFFFCu), &v, sizeof v); g_went[size_t(one)].by = v; felt.by = felt.by + level * due; }
        Push &kick = g_kick[size_t(two)]; kick = clock - kick.at < 0.2 ? Push{limit(kick.by + by, kMostShove), kick.at} : Push{by, clock};
        std::lock_guard<std::mutex> hold(g_lock);
        Hit h{++g_hitCount, kShove, uint8_t(one), uint8_t(two), fast}; const V way = by * (127.0f / fast); h.way[0] = int8_t(way.x); h.way[1] = int8_t(way.y); h.way[2] = int8_t(way.z);
        g_said.push_back({h, wall()});
        std::fprintf(stderr, "[online] shove %u: place %d ran into %d, %.1f m/s together, it gets %.1f\n", h.number, one, two, closing, fast);
    }
}
static void shoved(uint8_t *rdram, const Hit &h, double clock)
{
    const uint32_t car = carAt(rdram, h.on), by = carAt(rdram, h.by); if (oldBlows() || !car || !by || sronline::theirs(car) || word(rdram, car + 0x1A8u) != 2u) return;
    const auto get = [&](uint32_t a, auto &v) { std::memcpy(&v, rdram + (a & 0x7FFFFFCu), sizeof v); };
    const auto put = [&](uint32_t a, const auto &v) { std::memcpy(rdram + (a & 0x7FFFFFCu), &v, sizeof v); };
    const uint32_t body = word(rdram, word(rdram, car + 0x7Cu) + 0x754u), his = word(rdram, word(rdram, by + 0x7Cu) + 0x754u); if (body < 0x100000u || body >= 0x8000000u || his < 0x100000u || his >= 0x8000000u) return;
    V way{float(h.way[0]), float(h.way[1]), float(h.way[2])}; const float l = length(way); if (l < 1.0f) return; way = way * (1.0f / l);
    const Push &felt = g_felt[h.on][h.by]; const float had = clock - felt.at < 0.4 ? std::max(0.0f, dot(felt.by, way)) : 0.0f, more = std::min(h.points, kMostShove) - had;
    std::fprintf(stderr, "[online] shoved by place %u, %.1f m/s, of which %.1f were felt here\n", h.by, h.points, had);
    if (more < 0.3f) return;
    V v, w, a, a2; Q q; get(body + 0xE8u, v); get(body + 0xF8u, w); get(body + 0x98u, a); get(his + 0x98u, a2); get(body + 0xD8u, q);
    put(body + 0xE8u, v + way * more); g_went[h.on].by = v + way * more;
    // Struck at a corner it turns a little.
    const V up = upOf(q), arm = limit(a2 - a, 2.4f); const float turn = std::clamp(dot(cross(arm, way * more), up) * 0.10f, -0.9f, 0.9f); put(body + 0xF8u, w + up * turn);
}
static std::atomic<double> g_thrown{0.0}; // tests: until when my car, thrown from elsewhere, is not held by the walls of the piece of track it was on
bool srHoldWalls(uint8_t *rdram, uint32_t at) { return wall() < g_thrown.load(std::memory_order_relaxed) || sronline::theirs(word(rdram, at + 0x750u)) || srspace::loose(at); }
static bool fallen(uint32_t car) { for (const auto &c : g_fallen) if (car && c.load(std::memory_order_relaxed) == car) return true; return false; }
bool srHoldReturn(uint32_t car) { return fallen(car) || (!srcalls::running() && sronline::theirs(car)); }
bool srNoCheats() { return sronline::on(); } // the cheats of the game itself are not for races with others
// Its health is about to be this (0x4E4F10). In the survival the blows hurt more and more, and less and less is healed.
float srHealth(uint8_t *rdram, uint32_t meter, float health)
{
    if (!g_survival || !sronline::on() || g_fightAt <= 0.0) return health;
    const float was = real(rdram, meter + 0x64u), t = float(wall() - g_fightAt);
    if (t < 1.0f || !(was > 0.0f)) return health;
    static const float harder = std::getenv("SR_FIGHT") ? float(std::atof(std::getenv("SR_FIGHT"))) : 1.0f; // tests
    if (health >= was) return was + (health - was) * std::clamp(1.0f - t / 120.0f, 0.0f, 1.0f);
    // Whoever is right beside it had a hand in that, unless a blow has said already who it was.
    const uint32_t car = word(rdram, meter + 0x94u); const int on = placeOf(rdram, car);
    if (g_late && on == seat(g_me) && (!g_drive || wall() - g_mineAt < 5.0)) return was; // whoever comes into a running fight has some seconds to look round
    if (on >= 0 && was - health > 0.004f)
    {
        V p; std::memcpy(&p, rdram + ((car + 0x88u) & 0x7FFFFFCu), sizeof p); int by = -1; float least = 9.0f;
        for (int i = 0; i < 8; ++i) if (const uint32_t c = i == on ? 0u : carAt(rdram, i); c && word(rdram, c + 0x1A8u) == 2u) { V q; std::memcpy(&q, rdram + ((c + 0x88u) & 0x7FFFFFCu), sizeof q); if (const float l = length(q - p); l < least) { least = l; by = i; } }
        std::lock_guard<std::mutex> hold(g_lock); if (Blow &b = g_blows[size_t(on)]; by >= 0 && wall() - b.when > 1.5) b = {by, wall()};
    }
    const float k = harder * (3.0f + t / 18.0f);
    static const bool told = std::getenv("SR_FIGHTLOG") != nullptr; if (told) std::fprintf(stderr, "[online] hurt: place %d at %.1f s, %.3f - %.3f x %.1f\n", on, t, was, was - health, k);
    return was - (was - health) * k;
}
// The game's own dial of the laps shows the time that is left: its texts are changed on the way to the screen.
static void dial(float left) { g_dial = int(std::ceil(left)); }

// How far a car is (+0x488, in laps) is what the game puts the cars in order by. It follows each car from one piece of the track to the next one beside it. A car that somebody else
// drives and that came back to the track elsewhere, or that was not heard of for a moment, is suddenly some pieces further: the game stayed on the old piece, for minutes, and whoever
// led the race there was the last one here. So its own game tells how far it is, and that counts; and the game is put on the right piece again. (0x4BCE70 has just worked it out.)
void srWay(uint8_t *rdram, uint32_t car)
{
    if (!sronline::on() || !sronline::theirs(car)) return;
    static const bool before = std::getenv("SR_OLDWAY") != nullptr; // tests, to compare
    static const double lose = std::getenv("SR_TESTSTRAY") ? number("SR_TESTSTRAY") : 0.0; // tests: every so many seconds the piece of track is another one, half a lap away
    const int k = placeOf(rdram, car); if (k < 0) return;
    struct Told { uint32_t race = 0u; double at = 0.0; float way = 0.0f, rate = 0.0f; double wrong = 0.0, seated = 0.0, lost = 0.0; }; static std::array<Told, 8> all{};
    Told &o = all[size_t(k)]; if (o.race != g_raceCount) { o = {}; o.race = g_raceCount; }
    State s; double age = 0.0; const double now = wall();
    {
        std::lock_guard<std::mutex> hold(g_lock);
        const Shown &shown = g_shown[size_t(k)]; const int owner = driver(k, now);
        if (!shown.has || owner < 0 || owner == g_me || shown.from != owner) return;
        s = shown.car; age = std::clamp(now + g_other[size_t(owner)].offset - s.at, 0.0, 1.2);
    }
    const auto put = [&](uint32_t a, auto v) { static_assert(sizeof v == 4); std::memcpy(rdram + (a & 0x7FFFFFCu), &v, 4); };
    const auto sound = [](uint32_t a) { return a >= 0x100000u && a < 0x8000000u && !(a & 3u); };
    const uint32_t route = word(rdram, word(rdram, word(rdram, 0x5ED460u) + 0x30u) + 0xB8u), follows = word(rdram, car + 0x19Cu), laps = word(rdram, car + 0x1A0u);
    if (!sound(route) || !sound(follows) || !sound(laps) || s.state == 6u) return;
    const uint32_t pieces = word(rdram, route + 0x20u), list = word(rdram, route + 0x24u), lengths = word(rdram, route + 0x34u), known = word(rdram, route + 0x30u); if (pieces < 2u || pieces > 4000u || !sound(list)) return;
    const float whole = sound(lengths) && known > 0u && known < 5000u ? std::clamp(real(rdram, lengths + known * 4u - 4u), 500.0f, 500000.0f) : 5000.0f, each = 1.0f / float(pieces), shift = real(rdram, 0x5EBF94u);
    // Which piece lies there: the other way round to what 0x4621C0 does.
    const auto piece = [&](float way) -> uint32_t
    {
        const int at = int(std::floor((way - std::floor(way)) * float(pieces) + shift)) % int(pieces); const uint32_t course = word(rdram, route + 4u); const bool back = sound(course) && word(rdram, course + 0x54u) != 0u;
        const uint32_t one = word(rdram, list + uint32_t(back ? int(pieces) - 1 - at : at) * 8u); if (!sound(one)) return 0u;
        const uint32_t side = word(rdram, one + (word(rdram, one + 0x20u) ? 0x1Cu : 0x18u)); return sound(side) && sound(word(rdram, side + 4u)) ? word(rdram, side + 4u) : 0u;
    };
    const auto seat8 = [&](float way) { const uint32_t to = piece(way); if (to) { srcalls::ask(0x3ECF40u, follows, to); put(laps + 0x28u, -1.0f); if (word(rdram, word(rdram, car + 0x84u) + 0x20u) > 0u) put(laps + 0x20u, uint32_t(std::clamp(int((way - std::floor(way)) * 8.0f), 0, 7))); } return to != 0u; };
    if (lose > 0.0 && s.state == 2u && s.total > 5.0f && now - o.lost > lose) { o.lost = now; seat8(real(rdram, car + 0x488u) + 0.5f); std::fprintf(stderr, "[way] test: place %d is lost, %u pieces, %.0f m\n", k, pieces, whole); return; }
    const float told = -s.fell; if (before || !(told > 0.0f) || told > 1000.0f) return; // (one that is out in the survival, or a 3.2, does not say)
    if (s.at != o.at)
    {
        const float dt = float(s.at - o.at), by = told - o.way; // what it drives in a second, without the leaps
        if (o.at > 0.0 && dt > 0.001f && dt < 0.5f && std::fabs(by) < 400.0f * dt / whole + 2.0f * each) o.rate += (by / dt - o.rate) * std::min(1.0f, dt / 0.15f); else o.rate = 0.0f;
        o.at = s.at; o.way = told;
    }
    const float is = told + (s.state == 2u ? o.rate * float(age) : 0.0f), part = real(rdram, car + 0x498u), here = part + std::round(is - part), off = std::fabs(here - is);
    const bool right = part >= 0.0f && off < 0.35f * each + 20.0f / whole;
    put(car + 0x488u, right ? here : is); // (as long as both say the same: where it is seen)
    if (right || s.state != 2u) { o.wrong = 0.0; return; }
    if (o.wrong == 0.0) o.wrong = now;
    else if (now - o.wrong > 0.15 && now - o.seated > 0.5)
    {
        o.seated = now; const bool found = seat8(is);
        static int said = 0; if (found && ++said < 200) std::fprintf(stderr, "[way] place %d: the track here was lost at %.4f, it is at %.4f: set right, at %.2f\n", k, here, is, now);
    }
}

// Who is out, and whether it is decided: told by the game that drives each car.
static void fights(uint8_t *rdram, uint32_t race)
{
    if (!g_survival || g_go <= 0.0 || !(g_gone || g_late)) return;
    const double now = wall(); if (g_fightAt == 0.0) { static const double from = number("SR_FIGHTFROM"); g_fightAt = g_go - from; std::fprintf(stderr, "[online] survival begins\n"); }
    const float t = float(now - g_fightAt);
    { const uint32_t laps = 60u; std::memcpy(rdram + ((word(rdram, 0x5ED7A4u) + 0x98u) & 0x7FFFFFCu), &laps, 4); } // nobody crosses the last line
    dial(std::clamp(sronline::kFight - (g_decided > 0.0 ? float(g_decided - g_fightAt) : t), 0.0f, sronline::kFight));
    std::lock_guard<std::mutex> hold(g_lock); (void)race;
    static const char *const dump = std::getenv("SR_RAMDUMP"); if (static bool once = false; dump && !once && t > 12.0f && g_me == 0) { once = true; if (std::FILE *f = std::fopen(dump, "wb")) { std::fwrite(rdram, 1, 0x8000000u, f); std::fclose(f); } } // tests
    const auto broke = [&](int place) { int n = 0; for (const Result &o : g_results) n += o.known && o.total > sronline::kOut && o.killer == place; return n; };
    float ran[8]; int whole = 0; for (int i = 0; i < 8; ++i) { const uint32_t c = carAt(rdram, i); ran[i] = c && !(g_results[size_t(i)].known && g_results[size_t(i)].total > sronline::kOut) ? std::max(0.0f, real(rdram, c + 0x488u)) : -1.0f; whole += ran[i] >= 0.0f; }
    int alive = 0, people = 0; static double worn = 0.0; struct Then { double &w; double n; ~Then() { w = n; } } then{worn, now};
    for (int i = 0; i < 8; ++i)
    {
        const uint32_t car = carAt(rdram, i); if (!car) return;
        const bool mine = i == seat(g_me) ? !g_late || g_drive : driver(i, now) == g_me;
        if (mine && !g_results[size_t(i)].known)
        {
            const uint32_t meter = word(rdram, car + 0x1A4u) + 0x64u; float &h = g_health[size_t(i)]; h = real(rdram, meter);
            // The last minute wears everybody down, the first one slowly and the last one fast: they go one after the other, and one is left.
            if (static uint32_t burst[8]{}; t > 120.0f && g_decided == 0.0 && word(rdram, car + 0x1A8u) == 2u && whole > 1)
            {
                int ahead = 0; for (int k = 0; k < 8; ++k) ahead += k != i && ran[k] >= 0.0f && (ran[k] > ran[i] || (ran[k] == ran[i] && k < i));
                h -= (0.010f + 0.030f * std::pow(float(ahead) / float(whole - 1), 1.5f)) * std::clamp(float(now - worn), 0.0f, 0.1f);
                if (h > 0.0f) std::memcpy(rdram + (meter & 0x7FFFFFCu), &h, 4);
                else if (h = 0.0f; burst[i] != g_raceCount) { burst[i] = g_raceCount; srcalls::ask(0x4B8DB0u, car, 0u); std::fprintf(stderr, "[online] survival: place %d is worn out at %.1f s\n", i, t); }
            }
            if (word(rdram, car + 0x1A8u) == 4u && t > 1.0f) { const Blow &b = g_blows[size_t(i)]; fell(i, 4000.0f - t, now - b.when < 6.0 ? b.by : -1); }
        }
        const Result &o = g_results[size_t(i)];
        if (o.known && o.total > sronline::kOut) g_fallen[size_t(i)].store(car, std::memory_order_relaxed);
        else { ++alive; if (const int who = whose(i); who >= 0 && (who == g_me || here(who, now))) ++people; }
    }
    if (g_decided == 0.0 && (alive <= 1 || people == 0 || t >= sronline::kFight)) { g_decided = now; std::fprintf(stderr, "[online] survival: decided after %.1f s, %d whole, %d of them people\n", t, alive, people); }
    if (g_decided > 0.0) for (int i = 0; i < 8; ++i) if (!g_results[size_t(i)].known && (i == seat(g_me) || driver(i, now) == g_me)) fell(i, 1000.0f - 20.0f * float(broke(i)) - 10.0f * std::clamp(g_health[size_t(i)], 0.0f, 1.0f), -1);
}
// A strong blow slows the time down for a moment. With other people the time is the same for all.
bool srHoldSlow(uint8_t *rdram, uint32_t at) { if (!sronline::on()) return false; rdram[(at + 0x49Fu) & 0x7FFFFFFu] = 0u; return true; }

// One car hits another (0x3E6530). It counts in the game of the one who hits, which tells the others.
bool srBlow(uint8_t *rdram, uint32_t blow)
{
    const uint32_t by = word(rdram, blow + 4u), on = word(rdram, blow + 8u), kind = word(rdram, blow + 0x10u);
    if (!sronline::on()) { srphysics::blow(rdram, kind, by, on, real(rdram, blow + 0xCu)); return true; }
    const int one = placeOf(rdram, by), two = placeOf(rdram, on);
    if (one < 0 || two < 0 || g_stage >= 8) return true;
    const float points = real(rdram, blow + 0xCu);
    if (sronline::theirs(by)) return false;
    std::lock_guard<std::mutex> hold(g_lock);
    if (driver(one, wall()) != g_me || (g_over && one == seat(g_me))) return false; // who has finished does not hurt those who still race
    if (sronline::theirs(on) && g_shown[size_t(two)].has && g_shown[size_t(two)].car.fight > 0u && float(g_shown[size_t(two)].car.fight) >= points) return false; // its move is stronger
    const Hit h{++g_hitCount, uint8_t(kind), uint8_t(one), uint8_t(two), points}; g_blows[size_t(two)] = {one, wall()};
    g_said.push_back({h, wall()});
    std::fprintf(stderr, "[online] hit %u: place %d on %d, kind %u, %.0f points\n", h.number, one, two, kind, points);
    srphysics::blow(rdram, kind, by, on, points);
    return true;
}

// Tests: the finish line comes early (SR_TESTFINISH=1.15: at 15% of the first lap), by the way the game itself takes there.
static void early(uint8_t *rdram, uint32_t car)
{
    static const float line = std::getenv("SR_TESTFINISH") ? float(number("SR_TESTFINISH")) : 0.0f;
    static const float mine = std::getenv("SR_TESTFINISHME") ? float(number("SR_TESTFINISHME")) : line; // ... for the player
    if (line <= 0.0f || word(rdram, car + 0x1A8u) != 2u || real(rdram, car + 0x488u) < (octet(rdram, car + 0x4B0u) & 0x40u ? mine : line) || (octet(rdram, car + 0x4B0u) & 2u)) return;
    const uint32_t laps = word(rdram, word(rdram, 0x5ED7A4u) + 0x98u), info = word(rdram, car + 0x84u);
    std::memcpy(rdram + ((info + 0x20u) & 0x7FFFFFCu), &laps, 4);
    srcalls::ask(0x4B8DB0u, car, 2u);
}
// What this step has to tell: my car, and the game's own that run here. It leaves as soon as the step knows how fast they go now, not in the next step.
namespace
{
    struct Mail
    {
        bool car = false, pack = false; State mine; uint32_t body = 0u; float dt = 0.0f;
        Pack k; std::array<uint32_t, 8> bodies{}; uint32_t left = 0u; // whose new speed is not known yet
    } g_mail;
    void postCar() { if (g_mail.car) { g_mail.car = false; tell(1u, g_mail.mine); } }
    void postPack()
    {
        if (!g_mail.pack) return;
        g_mail.pack = false; Pack &k = g_mail.k; k.number = ++g_packs;
        std::lock_guard<std::mutex> hold(g_lock); const double now = wall();
        for (Other &o : g_other) if (o.used && (now - o.packed >= 0.0125 || quick(o))) { o.packed = now; out(o.to, &k, 16u + k.count * sizeof(Pack::One), o.deaf && k.number % 2u == 0u); }
    }
}
// The game has the new speed of a body and moves it next (0x33DA10).
void srOnlineMoves(uint8_t *rdram, uint32_t body)
{
    if (!g_mail.car && !g_mail.pack) return;
    const auto on = [&](State &s)
    {
        const auto get = [&](uint32_t a, auto &v) { std::memcpy(&v, rdram + (a & 0x7FFFFFCu), sizeof v); };
        get(body + 0x98u, s.place); get(body + 0xD8u, s.turn); get(body + 0xE8u, s.going); get(body + 0xF8u, s.turning);
        s.place = s.place + s.going * g_mail.dt; s.turn = unit(turned(s.turning, g_mail.dt) * s.turn); s.at += g_mail.dt;
    };
    if (g_mail.car && body == g_mail.body) { on(g_mail.mine); postCar(); return; }
    if (!g_mail.pack) return;
    for (uint32_t i = 0; i < g_mail.k.count; ++i)
        if (g_mail.bodies[i] == body && (g_mail.left & 1u << i)) { on(g_mail.k.cars[i].car); g_mail.left &= ~(1u << i); if (!g_mail.left) postPack(); return; }
}

// Tests: SR_TESTRAM=1: every five seconds the first player's car is put behind the second one's and thrown at it, at different speeds and a little to the side; every
// other time the second one stands still. Both games tell how deep the two went into each other (centre to centre, in the lengths of the car that is struck).
static void ram(uint8_t *rdram, uint32_t body, double clock)
{
    static const bool on = std::getenv("SR_TESTRAM") != nullptr;
    if (!on) return;
    const auto get = [&](uint32_t a, auto &v) { std::memcpy(&v, rdram + (a & 0x7FFFFFCu), sizeof v); };
    const auto put = [&](uint32_t a, const auto &v) { std::memcpy(rdram + (a & 0x7FFFFFCu), &v, sizeof v); };
    constexpr uint32_t PLACE = 0x98u, MATRIX = 0xA8u, TURN = 0xD8u, GOES = 0xE8u, TURNING = 0xF8u;
    const uint32_t other = carAt(rdram, g_me == 0 ? 1 : 0), mine = carAt(rdram, seat(g_me));
    if (!other || !mine || word(rdram, other + 0x1A8u) != 2u || word(rdram, mine + 0x1A8u) != 2u) return;
    const uint32_t his = word(rdram, word(rdram, other + 0x7Cu) + 0x754u); if (!his) return;
    V a, v, a2, v2; Q q, q2; get(body + PLACE, a); get(body + GOES, v); get(body + TURN, q); get(his + PLACE, a2); get(his + GOES, v2); get(his + TURN, q2);
    const auto axis = [](const Q &t, int k) { return k == 0 ? V{1 - 2 * (t.y * t.y + t.z * t.z), 2 * (t.x * t.y + t.w * t.z), 2 * (t.x * t.z - t.w * t.y)} : k == 1 ? upOf(t) : V{2 * (t.x * t.z + t.w * t.y), 2 * (t.y * t.z - t.w * t.x), 1 - 2 * (t.x * t.x + t.y * t.y)}; };
    static double next = 0.0, since = 0.0; static int n = 0; static float pushed = 0.0f, aside = 0.0f; static float least = 1e9f, x0 = 0, y0 = 0, z0 = 0, before = 0, turn = 0; static int inside = 0; static V was{}; static bool open = false;
    // How its parts stand: is the body awake, what does each part be and meet.
    const auto parted = [&](uint32_t c) {
        const uint32_t at = word(rdram, c + 0x7Cu), b8 = word(rdram, at + 0x754u), sp = word(rdram, at); std::string t; char one[96];
        std::snprintf(one, sizeof one, "state %u flags %02x body %x whole %x/%x/%x ghost %u;", word(rdram, c + 0x1A8u), octet(rdram, c + 0x4B0u), word(rdram, b8 + 0x18u), word(rdram, sp + 4u), word(rdram, sp + 0x40u), word(rdram, sp + 0x48u), octet(rdram, at + 0x492u)); t = one;
        uint32_t g = word(rdram, b8 + 0x1Cu);
        for (int k = 0; k < 30 && g >= 0x100000u && g < 0x8000000u && word(rdram, g + 0xCu) == b8; ++k, g = word(rdram, g + 0x10u)) if (word(rdram, g + 0x40u) == 0x20u) { std::snprintf(one, sizeof one, " %x/%x/%x", word(rdram, g + 4u), word(rdram, g + 0x40u), word(rdram, g + 0x48u)); t += one; }
        return t; };
    const V rel = a - a2; const float x = dot(rel, axis(q2, 0)), y = dot(rel, axis(q2, 1)), z = dot(rel, axis(q2, 2));
    if (open)
    {
        float deep = std::fabs(y) / 1.1f; for (const V &w : {axis(q, 0), axis(q, 2), axis(q2, 0), axis(q2, 2)}) deep = std::max(deep, std::fabs(dot(rel, w)) / (std::fabs(dot(w, axis(q, 0))) + std::fabs(dot(w, axis(q2, 0))) + 2.2f * (std::fabs(dot(w, axis(q, 2))) + std::fabs(dot(w, axis(q2, 2))))));
        if (deep < 0.78f) std::fprintf(stderr, "[corner] %.3f deep %.2f at %.2f %.2f %.2f, angle %.0f, mine %.1f his %.1f\n", clock - since, deep, x, y, z, std::acos(std::clamp(dot(axis(q, 2), axis(q2, 2)), -1.0f, 1.0f)) * 57.3f, length(v), length(v2));
        if (deep < least) least = deep, x0 = x, y0 = y, z0 = z;
        if (static int step = 0; clock - since < 1.4 && ++step % 3 == 0) std::fprintf(stderr, "[ramt] %.3f: %.2f %.2f %.2f, mine %.1f his %.1f, faster %.1f\n", clock - since, x, y, -z, length(v), length(v2), dot(v - v2, axis(q2, 2)) * -1.0f);
        // Pushed on until it nearly touches, then it is left to itself.
        if (g_me == 0 && pushed > 0.0f && clock - since < 0.9 && z > 4.7f) { const V to = axis(q2, 2) * -1.0f; put(body + GOES, v2 + to * pushed + axis(q2, 0) * ((aside - x) * 4.0f)); get(body + GOES, v); }
        else if (pushed > 0.0f) { if (g_me == 0) std::fprintf(stderr, "[ramt] %.3f: let go\n", clock - since); pushed = 0.0f; }
        inside += deep < 0.80f; turn = std::max(turn, length(v - was));
        if (clock - since > 2.0) { std::fprintf(stderr, "[ram] %s: deepest %.2f at %.2f %.2f %.2f, %d steps inside, greatest change of speed %.1f, ends %.1f ahead\n[ram]   mine %s\n[ram]   his %s\n", g_me == 0 ? "I struck" : "struck by him", least, x0, y0, z0, inside, turn, z, parted(mine).c_str(), parted(other).c_str()); open = false; }
    }
    was = v;
    if (next == 0.0) next = std::floor(clock / 4.0) * 4.0 + 12.0; // (the same moments in both games: their clocks are the computer's)
    const bool stands = std::getenv("SR_TESTRAM")[0] != '2' && (int64_t(next / 4.0) & 1) == 0;
    if (g_me != 0 && stands && next - clock < 2.5 && !open) { put(body + GOES, v * 0.94f); }
    if (clock < next) return;
    next += 4.0; ++n;
    if (n % 5 == 4) { next -= 2.2; if (g_me != 0) { put(word(rdram, mine + 0x1A4u) + 0x64u, 0.0f); srcalls::ask(0x4B8DB0u, mine, 0u); std::fprintf(stderr, "[ram] %d: I break\n", n); } return; } // it breaks and comes back; the next throw meets it afterwards
     least = 1e9f; inside = 0; turn = 0.0f; since = clock; open = true;
    if (g_me != 0) return;
    if (word(rdram, other + 0x1A8u) != 2u) std::fprintf(stderr, "[ram] he is in state %u\n", word(rdram, other + 0x1A8u));
    static const float speeds[4] = {8.0f, 20.0f, 45.0f, 90.0f}, sides[3] = {0.0f, 0.9f, -1.4f};
    const float fast = speeds[(n - 1) / 2 % 4], side = sides[n % 3]; const V ahead = axis(q2, 2) * -1.0f, right = axis(q2, 0);
    const V from = a2 - ahead * (6.0f + fast * 0.08f) + right * side + upOf(q2) * 0.15f, goes = v2 + ahead * fast;
    g_thrown = wall() + 2.0; pushed = fast; aside = side;
    put(body + PLACE, from); put(body + GOES, goes); put(body + TURNING, V{});
    const float m[12] = {1 - 2 * (q2.y * q2.y + q2.z * q2.z), 2 * (q2.x * q2.y - q2.w * q2.z), 2 * (q2.x * q2.z + q2.w * q2.y), 0, 2 * (q2.x * q2.y + q2.w * q2.z), 1 - 2 * (q2.x * q2.x + q2.z * q2.z), 2 * (q2.y * q2.z - q2.w * q2.x), 0, 2 * (q2.x * q2.z - q2.w * q2.y), 2 * (q2.y * q2.z + q2.w * q2.x), 1 - 2 * (q2.x * q2.x + q2.y * q2.y), 0};
    put(body + MATRIX, m); put(body + TURN, q2); was = goes;
    std::fprintf(stderr, "[ram] %d: %.0f m/s faster, %.1f to the side, he goes at %.0f m/s\n", n, fast, side, length(v2));
}

// The game calls this for each car at the beginning of every step of its physics (0x4E23F0).
void srCarStep(uint8_t *rdram, float dt, uint32_t at)
{
    if (!sronline::on() || !(dt > 1e-5f)) return;
    const auto word = [&](uint32_t a) { uint32_t v; std::memcpy(&v, rdram + (a & 0x7FFFFFCu), 4); return v; };
    const auto get = [&](uint32_t a, auto &v) { std::memcpy(&v, rdram + (a & 0x7FFFFFCu), sizeof v); };
    const auto put = [&](uint32_t a, const auto &v) { std::memcpy(rdram + (a & 0x7FFFFFCu), &v, sizeof v); };
    constexpr uint32_t DRIVER = 0x750u, BODY = 0x754u, KIND = 0x4B0u, PEDAL = 0x440u, STEER = 0x444u;
    constexpr uint32_t PLACE = 0x98u, MATRIX = 0xA8u, TURN = 0xD8u, GOES = 0xE8u, TURNING = 0xF8u;
    const uint32_t car = word(at + DRIVER), body = word(at + BODY);
    if (car == 0u || body == 0u) return;
    static uint32_t myBody = 0u; if (car == carAt(rdram, seat(g_me))) myBody = body;
    const uint32_t race = word(word(0x5ED460u) + 0x30u), cars = word(race + 0x140u), count = std::min(word(cars + 0xCu), 8u), list = word(cars + 0x10u);
    if (race == 0u || cars == 0u) return;

    static uint32_t raced = 0u, first = 0u;
    // Where the cars stand now, at the beginning of a step, is where the step before has left them: that is another moment than the one this step leads to
    // (until 3.1.1 both were taken for the same: with uneven pictures the others then stood up to a metre off).
    constexpr double kStep = 1.0 / 120.0; // so that 3.1.1 at 120 pictures sees the same
    static double clock = 0.0, stands8 = 0.0, told = 0.0, began = -1.0; // the time of the physics, which goes on evenly between the pictures
    static uint32_t numbered = 0u;
    if (raced != race || numbered != g_raceCount)
    {
        raced = race; numbered = g_raceCount; first = car;
        for (auto &c : g_theirs) c.store(0u, std::memory_order_relaxed);
        for (auto &c : g_knock) c.store(0u, std::memory_order_relaxed);
        for (auto &c : g_knocked) c.store(0u, std::memory_order_relaxed);
        g_over = false; began = -1.0;
        { std::lock_guard<std::mutex> hold(g_lock); for (Shown &o : g_shown) o = {}; g_hits.clear(); g_said.clear(); g_results = {}; }
        clock = wall(); stands8 = clock - dt; g_mail = {};
    }
    else if (car == first)
    {
        postCar(); postPack(); // what did not move in the step before
        stands8 = clock; clock += dt;
        const double off = wall() - clock;
        static int steps = 0;
        if (g_log && ++steps % 60 == 0) std::fflush(g_log);
        clock += std::fabs(off) > 0.1 ? off : off * 0.03;
    }

    const double moment = old() ? clock : stands8 + kStep;

    int number8 = -1;
    for (uint32_t k = 0; k < count; ++k) if (word(list + k * 4u) == car) number8 = common(int(k));
    if (number8 >= 0) { float way; get(car + 0x488u, way); g_way[size_t(number8)] = way; if (car == first) g_lapsOf = int(word(word(0x5ED7A4u) + 0x98u)); }
    const bool player = (rdram[(car + KIND) & 0x7FFFFFFu] & 0x40u) != 0u;
    if (player && g_late && !g_drive)
    {
        if (clock - told >= (old() ? 0.0155 : 0.0072) || clock < told) { told = clock; tell(2u, {}); }
        bool there = false, ended8 = false;
        {
            std::lock_guard<std::mutex> hold(g_lock);
            const Shown &o = g_shown[size_t(seat(g_me))];
            there = o.has && o.car.state == 2u && word(car + 0x1A8u) == 2u; ended8 = g_results[size_t(seat(g_me))].known || (o.has && o.car.state == 6u);
            if (o.has) g_lap = std::max(1, int(o.car.laps)); // the start counts as one already
            // Nobody should get a car that is just turning around itself: it comes when it runs straight again.
            const Q q = unit(o.car.turn); const V v = o.car.going, w = o.car.turning; const float fast = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
            const float straight = -(2.0f * (q.x * q.z + q.w * q.y) * v.x + 2.0f * (q.y * q.z - q.w * q.x) * v.y + (1.0f - 2.0f * (q.x * q.x + q.y * q.y)) * v.z);
            if (g_lights && wall() - g_lightsAt < 4.0 && ((fast > 12.0f && straight < 0.95f * fast) || w.x * w.x + w.y * w.y + w.z * w.z > 1.2f)) there = false;
        }
        if (ended8) g_tooLate = true;
        else if (g_lights && (there || wall() - g_lightsAt > 6.0))
        {
            g_drive = true; g_mineAt = wall(); g_theirs[size_t(seat(g_me))].store(0u, std::memory_order_relaxed); parts(rdram, body, false);
            std::fprintf(stderr, "[online] the car is mine now, %.2f s after the lights, way %.3f, lap %d\n", wall() - g_lightsAt, g_way[size_t(seat(g_me))].load(), g_lap.load());
        }
    }
    if (player && !(g_late && !g_drive)) // mine
    {
        ram(rdram, body, clock); shoves(rdram, seat(g_me), car, body, clock);
        State s; s.at = moment;
        get(body + PLACE, s.place); get(body + TURN, s.turn); get(body + GOES, s.going); get(body + TURNING, s.turning);
        get(car + PEDAL, s.pedal); get(car + STEER, s.steer);
        const bool over = (rdram[(car + KIND) & 0x7FFFFFFu] & 2u) != 0u;
        const uint32_t info = word(car + 0x84u);
        // The time of the race goes by the clock of all, however well this computer keeps up.
        if (float total; get(info + 0x1Cu, total), !over && total > 0.0f)
        {
            if (began < 0.0) { g_count = 0.0; began = clock - total; std::fprintf(stderr, "[online] the time runs since %.4f\n", began); }
            put(info + 0x1Cu, float(clock - began));
        }
        // So does the time of each lap, which the best one is taken from: counted by the pictures, a computer that fell behind told a better lap than was driven.
        struct Lap { uint32_t info = 0u; double began = 0.0; float told = 0.0f; }; static std::array<Lap, 8> laps{};
        const auto lap = [&](size_t i, uint32_t its) {
            float l; get(its + 0x10u, l); Lap &k = laps[i];
            if (!(l > 0.0f)) { k = {}; return; }
            if (k.info != its || l < k.told - 0.0005f) k = {its, clock - double(l), l}; // a new one
            k.told = float(clock - k.began); put(its + 0x10u, k.told); };
        if (began >= 0.0 && !over) lap(0u, info);
        // So does that of the game's own cars that run here. By the pictures of a computer that fell a little behind they were there "earlier"
        // than whom they had followed over the line: who came in as the third stood in the table as the fourth.
        static const bool own = std::getenv("SR_OLDCLOCK") != nullptr; // tests, to compare
        if (began >= 0.0 && !own)
            for (int i = 0; i < 8; ++i)
                if (const uint32_t c = carAt(rdram, i); c && c != car && !sronline::theirs(c) && !(rdram[(c + KIND) & 0x7FFFFFFu] & 2u))
                {
                    const uint32_t its = word(c + 0x84u);
                    if (float total; its >= 0x100000u && its < 0x8000000u && (get(its + 0x1Cu, total), total > 0.0f)) put(its + 0x1Cu, float(clock - began)), lap(size_t(i), its);
                }
        if (over && !g_over) { float total; get(info + 0x1Cu, total); std::fprintf(stderr, "[online] I have finished: %.3f s, at %.4f, place %u, laps %u of %u, way %.3f, best %.3f\n", total, clock, word(info + 0x34u), word(info + 0x20u), word(word(0x5ED7A4u) + 0x98u), [&] { float w; get(car + 0x488u, w); return w; }(), [&] { float w; get(info + 0x14u, w); return w; }()); told = 0.0; }
        if (g_survival) fights(rdram, race); else early(rdram, car);
        stands(rdram, car, at, s); g_lap = std::max(1, int(s.laps));
        if (over && !g_over) { std::lock_guard<std::mutex> hold(g_lock); g_over = true; ended(seat(g_me), s); }
        const bool results = g_over && g_stage >= 8; // the game puts its cars elsewhere then: the others hear how it was before
        static State before;
        if (!results) before = s;
        else { const double now = s.at; s = before; s.at = now; s.state = 6u; s.going = s.turning = {}; s.pedal = 0.0f; s.done = 1u; }
        {
            std::deque<Hit> hits;
            { std::lock_guard<std::mutex> hold(g_lock); hits.swap(g_hits); for (const Hit &h : hits) if (h.by < 8u && h.on < 8u && h.kind != kShove) g_blows[h.on] = {int(h.by), wall()}; }
            for (const Hit &h : hits)
            {
                if (h.kind == kShove) { if (!results) shoved(rdram, h, clock); continue; }
                const uint32_t by = carAt(rdram, h.by), on = carAt(rdram, h.on);
                std::fprintf(stderr, "[online] told of hit %u: place %u on %u, kind %u, %.0f points\n", h.number, h.by, h.on, h.kind, h.points);
                if (by && on && !results) srcalls::blow(h.kind, by, on, h.points);
            }
        }
        // Tests: the first player hits the next one now and then, in every way there is.
        static const bool hitting = std::getenv("SR_TESTHITS") != nullptr;
        if (static double last = 0.0; hitting && g_me == 0 && s.state == 2u && s.total > 5.0f && clock - last > 3.0 && !over)
        {
            static const uint8_t kinds[8] = {0, 1, 3, 4, 5, 6, 7, 9}; static int n = 0;
            const uint8_t kind = kinds[n++ % 8]; last = clock;
            if (const uint32_t on = carAt(rdram, 1))
            {
                std::lock_guard<std::mutex> hold(g_lock);
                g_said.push_back({{++g_hitCount, kind, 0, 1, 250.0f}, wall()});
                srcalls::blow(kind, car, on, 250.0f);
                std::fprintf(stderr, "[online] test hit %u, kind %u\n", g_hitCount, kind);
            }
        }
        // ... or this player is the one who is hit, all the time: alone with the game's own cars that is enough.
        static const double struck = [] { const char *v = std::getenv("SR_TESTSTRUCK"); return v ? std::atof(v) : 0.0; }();
        if (static double last = 0.0; struck > 0.0 && s.state == 2u && s.total > 3.0f && clock - last > struck && !over)
        {
            static const uint8_t kinds[8] = {0, 1, 3, 4, 5, 6, 7, 9}; static int n = 0;
            last = clock;
            if (const uint32_t by = carAt(rdram, seat(g_me) == 1 ? 2 : 1)) { srcalls::blow(kinds[n++ % 8], by, car, 50.0f); std::fprintf(stderr, "[online] test hit %d on me\n", n); }
        }
        static const double breaks = number("SR_TESTBREAKS"); // ... or it breaks every so many seconds, and comes back to the track
        if (static double last = 0.0; breaks > 0.0 && s.state == 2u && s.total > 6.0f && clock - last > breaks && !over) { last = clock; put(word(car + 0x1A4u) + 0x64u, 0.0f); srcalls::ask(0x4B8DB0u, car, 0u); std::fprintf(stderr, "[way] test: I break at %.4f\n", g_way[size_t(seat(g_me))].load()); }
        static const char *const faster = std::getenv("SR_TESTTURBO"); static const double each = faster && std::strchr(faster, '.') ? std::atof(faster) : 6.0; // ... and everybody uses the turbo, every so many seconds
        if (static double last = 0.0; faster && s.state == 2u && s.total > 4.0f + float(g_me) && clock - last > each && !over) { last = clock; srcalls::ask(0x4D85A0u, at); }
        if (static double last = 0.0; g_log && std::fabs(clock - last) > 0.1)
        {
            last = clock;
            for (int i = 0; i < 8; ++i)
                if (const uint32_t c = carAt(rdram, i))
                {
                    State o; stands(rdram, c, word(c + 0x7Cu), o); float way; get(c + 0x488u, way);
                    std::fprintf(g_log, "R %d %.4f %u %u %.3f %u %.2f %u %.2f %u %u %.3f %.4f %d\n", i, clock, word(word(c + 0x84u) + 0x34u), o.state, o.health, o.boosts, o.bar, o.level, o.left, o.laps, o.points, o.total, way, sronline::theirs(c) ? 1 : 0);
                }
        }
        if (clock - told >= (old() ? 0.0155 : 0.0072) || clock < told)
        {
            told = clock;
            g_mail.car = true; g_mail.mine = s; g_mail.body = body; g_mail.dt = dt; g_mail.left = 0u;
            std::array<bool, 8> keep{}; bool any = false;
            { std::lock_guard<std::mutex> hold(g_lock); for (int i = 0; i < int(count); ++i) { const int d = driver(i, wall()); any |= keep[size_t(i)] = i != seat(g_me) && (d == g_me || (d < 0 && keeper(wall()) == g_me)); } }
            if (any)
            {
                Pack &k = g_mail.k; g_mail.pack = true;
                if (results) for (uint32_t i = 0; i < k.count; ++i) { State &o = k.cars[i].car; o.at = moment; o.done = 1u; o.going = o.turning = {}; }
                else k.count = 0;
                k.from = uint8_t(g_me); k.race = g_raceCount;
                for (int i = 0; i < 8 && !results; ++i)
                {
                    if (!keep[size_t(i)]) continue;
                    const uint32_t c = carAt(rdram, i), b = c ? word(word(c + 0x7Cu) + BODY) : 0u;
                    if (b < 0x100000u || b >= 0x8000000u) continue;
                    g_mail.bodies[k.count] = b; g_mail.left |= 1u << k.count;
                    Pack::One &one = k.cars[k.count++]; State bot; bot.at = moment;
                    get(b + PLACE, bot.place); get(b + TURN, bot.turn); get(b + GOES, bot.going); get(b + TURNING, bot.turning); get(c + PEDAL, bot.pedal); get(c + STEER, bot.steer);
                    stands(rdram, c, word(c + 0x7Cu), bot);
                    one.place = uint8_t(i); one.car = bot;
                    if (!g_survival && bot.state == 6u && driver(i, wall()) == g_me) { std::lock_guard<std::mutex> hold(g_lock); ended(i, bot); }
                }
            }
            if (results || old()) { postCar(); postPack(); }
        }
        if (g_log) std::fprintf(g_log, "M %d %.5f %.3f %.3f %.3f %.4f %.4f %.4f %.4f %.2f %.2f %.2f\n", seat(g_me), s.at, s.place.x, s.place.y, s.place.z, s.turn.w, s.turn.x, s.turn.y, s.turn.z, s.going.x, s.going.y, s.going.z);
        // Tests: is every car as solid and as visible as it should be? Told whenever that changes.
        static const bool solid = std::getenv("SR_SOLID") != nullptr;
        if (solid)
        {
            static std::array<std::array<uint32_t, 6>, 8> last{};
            for (int i = 0; i < 8; ++i)
            {
                const uint32_t c = carAt(rdram, i), b2 = c ? word(word(c + 0x7Cu) + BODY) : 0u;
                if (b2 < 0x100000u || b2 >= 0x8000000u) continue;
                std::array<uint32_t, 6> now6{word(c + 0x1A8u), octet(rdram, c + KIND) & 0xA2u, 0u, 0u, 0u, word(c + 0x1ACu) != 0u};
                uint32_t g = word(b2 + 0x1Cu);
                for (int n = 0; n < 30 && g >= 0x100000u && g < 0x8000000u && word(g + 0xCu) == b2; ++n, g = word(g + 0x10u))
                    if (word(g + 0x40u) == 0x20u) ++now6[2], now6[3] |= word(g + 0x48u), now6[4] += (word(g + 0x48u) & 0x20u) != 0u;
                if (now6 == last[size_t(i)]) continue;
                last[size_t(i)] = now6;
                std::fprintf(stderr, "[solid] place %d%s: state %u, shown %02x, %u parts, meets %08x, %u meet cars, effect %u, at %.2f\n", i, i == seat(g_me) ? " (me)" : g_theirs[size_t(i)].load(std::memory_order_relaxed) == c ? " (theirs)" : "", now6[0], now6[1], now6[2], now6[3], now6[4], now6[5], clock);
            }
        }
        // Does the game keep its pace? The longest time between two pictures.
        static double said = 0.0, step = 0.0, longest = 0.0; static int late = 0, pictures = 0;
        { const double now = wall(), gap = now - step; step = now; if (gap < 5.0 && gap > 0.002) { ++pictures; longest = std::max(longest, gap); late += gap > 0.034; } }
        if (clock - said > 2.0)
        {
            std::fprintf(stderr, "[online] pace: %.1f pictures/s, longest %.1f ms, %d late, at %.2f\n", pictures / std::max(0.1, clock - said), longest * 1000.0, late, clock);
            longest = 0.0; late = pictures = 0;
            said = clock;
            std::lock_guard<std::mutex> hold(g_lock);
            for (int i = 0; i < PLACES; ++i)
                if (const Other &o = g_other[size_t(i)]; o.used)
                    std::fprintf(stderr, "[online] %d: ping %.1f ms, clock %+.2f ms, came %u, lost %u, last %.0f ms ago, %s%s\n", i, o.ping * 1000.0, o.offset * 1000.0, o.came, o.lost, (wall() - o.heard) * 1000.0, srpeople::way({o.to.sin_addr.s_addr, o.to.sin_port}).c_str(), o.deaf ? ", both ways" : "");
        }
        return;
    }

    // Somebody else's?
    int index = -1;
    for (uint32_t k = 0; k < count; ++k) if (word(list + k * 4u) == car) index = int(k);
    const int place8 = index < 0 ? -1 : common(index);
    if (place8 < 0) return;
    State s; V push; double age = 1e9; int who = -1;
    {
        std::lock_guard<std::mutex> hold(g_lock);
        const Shown &o = g_shown[size_t(place8)];
        const double now = wall();
        const int owner = driver(place8, now);
        if (static uint32_t parked[8]{}; owner < 0 && g_late && o.has && o.car.state == 6u && parked[place8] != g_raceCount) { parked[place8] = g_raceCount; age = 0.0; who = o.from; s = o.car; s.done = 1u; put(body + PLACE, s.place); } // it had finished and left before I came
        else if (o.has && owner >= 0 && owner != g_me && o.from == owner && g_other[size_t(owner)].race == g_raceCount) { age = moment + g_other[size_t(owner)].offset - o.car.at; who = owner; s = o.car; push = o.push; }
    }
    const bool was = g_theirs[size_t(place8)].load(std::memory_order_relaxed) == car, results = g_over && g_stage >= 8;
    if (results) who = -1;
    else if (who >= 0 && s.done) { stand(rdram, place8, car, at, s, 0.0f); who = -1; } // its race is over: from here it rolls on by itself
    if (who < 0 || age > 1.2 || age < -0.5) // gone, or mine to keep: the game drives it
    {
        if (!results && !s.done && !g_survival) early(rdram, car);
        if (was)
        {
            g_theirs[size_t(place8)].store(0u, std::memory_order_relaxed); 
            parts(rdram, body, false); std::fprintf(stderr, "[online] place %d goes back to the game\n", place8);
            if (const uint32_t state = word(car + 0x1A8u); state == 0u) put(car + 0x47Cu, 1.0f); else if (state == 4u) put(car + 0x46Cu, 1.0f); // it was broken: the game brings it back
        }
        // Its player went away in the moment of the start: the game let it go while it was still somebody else's, and does not do it again.
        static std::array<double, 8> waits{};
        const uint32_t own = carAt(rdram, seat(g_me)), mine = own ? word(own + 0x1A8u) : 0u, state = word(car + 0x1A8u);
        if (player || own == car || (state != 1u && state != 5u) || (mine != 2u && mine != 4u && mine != 6u)) waits[size_t(place8)] = 0.0;
        else if (waits[size_t(place8)] == 0.0) waits[size_t(place8)] = wall();
        else if (wall() - waits[size_t(place8)] > 0.3) { waits[size_t(place8)] = 0.0; srcalls::ask(0x4B9630u, car, 2u); std::fprintf(stderr, "[online] place %d still waited at the start: now it goes\n", place8); }
        if (!results && !player) shoves(rdram, place8, car, body, clock);
        if (g_log && keeper(wall()) == g_me) { V p, v; Q q; get(body + PLACE, p); get(body + TURN, q); get(body + GOES, v); std::fprintf(g_log, "M %d %.5f %.3f %.3f %.3f %.4f %.4f %.4f %.4f %.2f %.2f %.2f\n", place8, moment, p.x, p.y, p.z, q.w, q.x, q.y, q.z, v.x, v.y, v.z); }
        return;
    }
    if (was && !player && s.state == 0u && word(car + 0x1A8u) == 0u) { stand(rdram, place8, car, at, s, std::clamp(float(age), 0.0f, 0.6f)); return; } // broken and out of sight: it has no place until it comes back
    const bool newly = !was;
    if (newly) { g_theirs[size_t(place8)].store(car, std::memory_order_relaxed); parts(rdram, body, true); }
    // Where it must be now, a little after what was told.
    const float t = std::clamp(float(age), old() ? 0.0f : -0.05f, 0.6f), curve = std::min(t, 0.25f); // (a little before it, when the other's step was already further than mine)
    V place = s.place + s.going * t + push * (0.5f * curve * curve), going = s.going + push * curve;
    Q facing = unit(turned(s.turning, std::min(t, 0.3f)) * s.turn);
    if (const Push &kick = g_kick[size_t(place8)]; !player && clock - kick.at < 0.5 && clock >= kick.at && moment - age < kick.at + g_other[size_t(who)].ping * 0.5 + 0.015) place = place + kick.by * float(clock - kick.at), going = going + kick.by; // mine has pushed it, and its game has not answered yet
    if (static const bool beside = std::getenv("SR_BESIDE") != nullptr; beside && seat(who) == place8) // tests: the others' cars before mine, one from each side
    {
        const uint32_t mine = myBody;
        if (static V ahead{}; mine)
        {
            V at0, v; Q q; get(mine + PLACE, at0); get(mine + GOES, v); get(mine + TURN, q); if (length(v) > 4.0f) ahead = v * (1.0f / length(v)); // (as the ground lies under mine: on a slope too)
            if (length(ahead) > 0.5f) { const int order = (place8 - seat(g_me) + 8) % 8; const float side = order & 1 ? 1.0f : -1.0f; const float level = std::max(0.2f, std::sqrt(ahead.x * ahead.x + ahead.z * ahead.z)); const V right{-ahead.z / level, 0.0f, ahead.x / level}; static const char *const spot = std::getenv("SR_BESIDEAT"); static const float spotAhead = spot ? float(std::atof(spot)) : 6.0f, spotSide = spot && std::strchr(spot, ',') ? float(std::atof(std::strchr(spot, ',') + 1)) : 2.6f; place = at0 + ahead * (spotAhead + 8.0f * float((order - 1) / 2)) + right * (side * spotSide); place.y += 0.1f; get(mine + GOES, going); facing = unit(q * turned(V{0.0f, side * 1.5708f, 0.0f}, 1.0f)); if (static const bool behind = std::atoi(std::getenv("SR_BESIDE")) == 2; behind) { facing = q; place = at0 + ahead * (8.0f + 7.0f * float((order - 1) / 2)) + right * (side * 1.9f); place.y += 0.1f; } }
        }
    }
    V here; Q now; get(body + PLACE, here); get(body + TURN, now);
    // The ground under it, as the game measures it for every car in every step: from each wheel (two in front, two behind) down to the track, and which way the track looks.
    float wheel[4]; V floor; bool stands4 = true; get(at + 0x4u, wheel); get(at + 0x1F4u, floor);
    for (uint32_t k = 0; k < 4u; ++k) stands4 = stands4 && rdram[(at + 0x7A4u + k) & 0x7FFFFFFu] != 0u && wheel[k] > -0.6f && wheel[k] < 1.4f;
    stands4 = stands4 && std::fabs(length(floor) - 1.0f) < 0.05f;
    if (static const bool beside = std::getenv("SR_BESIDE") != nullptr; beside && stands4 && seat(who) == place8) // tests: it lies on the track where it was put, however the track is bent there
    {
        const V top = upOf(facing), axis = cross(top, floor); const float s1 = length(axis), c1 = dot(top, floor);
        if (s1 > 1e-4f) facing = unit(turned(axis * (std::atan2(s1, c1) / s1), 1.0f) * facing);
        const float mean = (wheel[0] + wheel[1] + wheel[2] + wheel[3]) * 0.25f; place = place + floor * (0.56f - mean - dot(place - here, floor));
    }
    // It is told a moment late, and stood inside mine for a moment after each blow, or came out on the other side. It is never shown in it: as long as it is said to be where mine is, it
    // stays at the side of mine that it came from, just touching.
    static const bool through = std::getenv("SR_OLDTOUCH") != nullptr; // tests, to compare
    if (const uint32_t own = through || newly ? 0u : carAt(rdram, seat(g_me)); own && own != car && s.state == 2u && word(own + 0x1A8u) == 2u && !(g_late && !g_drive))
        if (const uint32_t mine = word(word(own + 0x7Cu) + BODY); mine >= 0x100000u && mine < 0x8000000u)
        {
            V at0; Q q; get(mine + PLACE, at0); get(mine + TURN, q);
            const V X{1 - 2 * (q.y * q.y + q.z * q.z), 2 * (q.x * q.y + q.w * q.z), 2 * (q.x * q.z - q.w * q.y)}, Y = upOf(q), Z{2 * (q.x * q.z + q.w * q.y), 2 * (q.y * q.z - q.w * q.x), 1 - 2 * (q.x * q.x + q.y * q.y)};
            constexpr float wide = 0.90f, high = 0.90f, long8 = 2.00f; // half a car, a little less
            // Two boxes that stand at any angle to each other: they are apart when one of these four ways shows a gap between them. (Until 3.1.2 as if both always looked the same way: across the track, or
            // turned against the wall, a corner of the one stood inside the other.)
            const V X2{1 - 2 * (now.y * now.y + now.z * now.z), 2 * (now.x * now.y + now.w * now.z), 2 * (now.x * now.z - now.w * now.y)}, Z2{2 * (now.x * now.z + now.w * now.y), 2 * (now.y * now.z - now.w * now.x), 1 - 2 * (now.x * now.x + now.y * now.y)};
            const V ways[4] = {X, Z, X2, Z2}; float need[4]; static const bool straight = std::getenv("SR_OLDCORNER") != nullptr; // tests, to compare
            const V r0 = here - at0; const float y0 = dot(r0, Y); int best = 0; float most = -1.0f;
            for (int k = 0; k < (straight ? 2 : 4); ++k)
            {
                need[k] = straight ? (k ? 4.0f : 1.8f) : wide * (std::fabs(dot(ways[k], X)) + std::fabs(dot(ways[k], X2))) + long8 * (std::fabs(dot(ways[k], Z)) + std::fabs(dot(ways[k], Z2)));
                if (const float far8 = std::fabs(dot(r0, ways[k])) / need[k]; far8 > most + 0.01f) most = far8, best = k; // the way it came from
            }
            const auto clear = [&](const V &p)
            {
                const V r1 = p - at0; if (std::fabs(dot(r1, Y)) >= high || std::fabs(y0) > high * 0.95f) return p; // (one that flies over the other may)
                for (int k = 0; k < (straight ? 2 : 4); ++k) if (std::fabs(dot(r1, ways[k])) >= need[k]) return p;
                return p + ways[best] * (std::copysign(need[best], dot(r0, ways[best])) - dot(r1, ways[best]));
            };
            const V to = clear(place), is = clear(here);
            if (const V moved = is - here; dot(moved, moved) > 1e-6f) { here = is; put(body + PLACE, here); }
            place = to;
        }
    const V off = place - here;
    const float apart = length(off);
    const auto setTurn = [&](const Q &q)
    {
        const float m[12] = {1 - 2 * (q.y * q.y + q.z * q.z), 2 * (q.x * q.y - q.w * q.z), 2 * (q.x * q.z + q.w * q.y), 0, 2 * (q.x * q.y + q.w * q.z), 1 - 2 * (q.x * q.x + q.z * q.z), 2 * (q.y * q.z - q.w * q.x), 0,
                             2 * (q.x * q.z - q.w * q.y), 2 * (q.y * q.z + q.w * q.x), 1 - 2 * (q.x * q.x + q.y * q.y), 0};
        put(body + MATRIX, m); put(body + TURN, q);
    };
    if (newly || apart > 12.0f)
    {
        put(body + PLACE, place); setTurn(facing);
        put(body + GOES, going); put(body + TURNING, s.turning);
        std::fprintf(stderr, "[online] place %d put %.1f m away\n", place8, apart);
    }
    else
    {
        // It goes as fast as the real one, and a little more towards where it should be.
        const V goes = going + limit(off * 6.0f, 20.0f);
        const float share = 1.0f - std::exp(-dt / 0.022f);
        const Q nearer = unit(turned(between(now, facing), share) * now);
        put(body + GOES, goes); put(body + TURNING, s.turning);
        // Never in the ground, whichever car it is: what lies lower than it should, after a knock or in a loop, comes up at once, and no wheel goes below the track. (Higher is not seen, and goes down slowly.)
        const V top = upOf(facing); V lift = top * std::max(0.0f, dot(off, top) - 0.02f);
        if (stands4) lift = lift + floor * std::clamp(0.45f - std::min({wheel[0], wheel[1], wheel[2], wheel[3]}) - dot(lift, floor), 0.0f, 0.6f);
        put(body + PLACE, here + lift + (off - lift) * (share * 0.5f));
        setTurn(nearer);
    }
    put(car + PEDAL, s.pedal); put(car + STEER, s.steer);
    stand(rdram, place8, car, at, s, std::max(t, 0.0f), player);
    if (g_log && apart > 1.0f) // what holds it?
    {
        float least = 1e9f; uint32_t which = 0u;
        for (uint32_t k = 0; k < count; ++k)
            if (const uint32_t c = word(list + k * 4u); c != car) { V p; get(c + 0x88u, p); if (const float l = length(p - here); l < least) { least = l; which = k; } }
        V up; get(at + 0x170u, up); V is; get(body + GOES, is);
        std::fprintf(g_log, "W %.3f apart %.2f nearest car %u at %.1f m, joint %x, up %.2f, state %d flags %02x %02x %02x air %d%d%d\n", clock, apart, which, least, word(body + 0x14u), up.y, int(word(car + 0x1A8u)), rdram[(car + KIND) & 0x7FFFFFFu], rdram[(car + KIND + 1) & 0x7FFFFFFu], rdram[(car + KIND + 2) & 0x7FFFFFFu], rdram[(at + 0x48Eu) & 0x7FFFFFFu], rdram[(at + 0x486u) & 0x7FFFFFFu], rdram[(at + 0x490u) & 0x7FFFFFFu]);
    }
    static int geoms = 0;
    if (std::getenv("SR_ONLINELOOK") && geoms < 2)
    {
        ++geoms;
        uint32_t g = word(body + 0x1Cu);
        for (int n = 0; n < 30 && g >= 0x100000u && g < 0x8000000u && word(g + 0xCu) == body; ++n, g = word(g + 0x10u))
            std::fprintf(stderr, "[online] geom %x type %x flags %x is %x meets %x\n", g, word(g + 0x1Cu), word(g + 4u), word(g + 0x40u), word(g + 0x48u));
    }
    if (g_log) std::fprintf(g_log, "G %d %.5f %d %.3f %.3f %.3f %.3f\n", place8, clock, stands4 ? 1 : 0, wheel[0], wheel[1], wheel[2], wheel[3]);
    if (g_log) std::fprintf(g_log, "S %d %.5f %.3f %.3f %.3f %.4f %.4f %.4f %.4f %.1f %.3f\n", place8, moment, here.x, here.y, here.z, now.w, now.x, now.y, now.z, age * 1000.0, apart);
}

// How much of the dial's ring is lit: of the lap, or of the time that is left.
float srDialPart(float lap) { return !g_survival || !sronline::on() ? lap : std::clamp((g_dial.load() < 0 ? sronline::kFight : float(g_dial.load())) / sronline::kFight, 0.0f, 1.0f); }
// The display hands a text to one of the pieces of the dial. from: where in the display's code; the answer: the text to show.
uint32_t srDialText(uint8_t *rdram, uint32_t from, uint32_t piece, uint32_t text)
{
    if (!g_survival || !sronline::on()) return text;
    int left = g_dial.load() < 0 ? int(sronline::kFight) : g_dial.load();
    if (g_dial.load() < 0 && g_late && g_go > 0.0) left = int(std::clamp(sronline::kFight - float(wall() - g_go + number("SR_FIGHTFROM")), 0.0f, sronline::kFight));
    constexpr uint32_t kRoom = 0xFF800u; // the room below the program is empty; the drivers' nicks end before this
    const auto say = [&](int place, const std::string &t) { const uint32_t to = kRoom + uint32_t(place) * 16u; std::memset(rdram + to, 0, 16); std::memcpy(rdram + to, t.data(), std::min<size_t>(t.size(), 15u)); return to; };
    char t[8]; std::snprintf(t, sizeof t, ":%02d", left % 60);
    if (from == 0x42B8B0u) return say(0, std::to_string(left / 60));
    if (from == 0x42B940u) return say(1, t);
    if (from == 0x42B954u && piece == 2u) return say(2, srwords::say("Tempo"));
    return text;
}
