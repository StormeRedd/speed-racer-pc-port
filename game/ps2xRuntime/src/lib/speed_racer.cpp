#include <atomic>
#include <chrono>
#include <cmath>
#include <vector>
#include <algorithm>
// Ajustes so do Speed Racer.
#include "sr_space.h"
#include "ps2_runtime.h"
#include "sr_weather.h"
#include "sr_config.h"
#include "sr_online.h"
#include "gs/sr_gpu.h"
#include "runtime/ee_scheduler.h"
#include "ps2_runtime_macros.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace
{
    const char *text(uint8_t *rdram, uint32_t a)
    {
        if (a == 0u) return "(null)";
        const char *s = reinterpret_cast<const char *>(rdram + (a & PS2_RAM_MASK));
        uint32_t p;
        std::memcpy(&p, s, 4);
        // MabString: o primeiro campo aponta para o texto
        if (p >= 0x600000u && p < 0x8000000u) { const char *q = reinterpret_cast<const char *>(rdram + p); if (*q == 0 || (*q >= 32 && *q < 127)) return q; }
        return s;
    }
}

// Para os testes: SR_PLAY=1 aperta os botoes sozinho ate a corrida, SR_TURBO=1 vai ate la sem esperar o relogio.
bool g_raceRunning = false;
static std::atomic<bool> g_opening{true}; // until the first loading is over
bool srTurbo()
{
    static const bool on = std::getenv("SR_TURBO") != nullptr, off = std::getenv("SR_NOHURRY") != nullptr;
    // The first loading was made for a disc: it reads a little and waits for the next pictures. Here nothing is worth waiting for.
    return (on && !g_raceRunning) || (g_opening.load(std::memory_order_relaxed) && !off);
}
// SR_NOGS=1 deixa de desenhar durante a corrida; =2 nem le os pacotes de desenho do VU1 (so para medir o resto).
int srNoGs()
{
    static const int mode = std::getenv("SR_NOGS") ? std::atoi(std::getenv("SR_NOGS")) : 0;
    return g_raceRunning ? mode : 0;
}
// SR_HOLD=0200,4000,10000: what to hold down in the race, two seconds each (pad bits; 10000 left stick up, 20000 right stick up).
unsigned srHold()
{
    static const char *list = std::getenv("SR_HOLD");
    if (!list || !g_raceRunning) return 0u;
    static const auto start = std::chrono::steady_clock::now();
    static const double each = std::getenv("SR_HOLDSEC") ? std::atof(std::getenv("SR_HOLDSEC")) : 2.0;
    size_t turn = static_cast<size_t>(std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() / each);
    const char *at = list;
    while (turn-- > 0) { const char *next = std::strchr(at, ','); if (!next) break; at = next + 1; }
    return static_cast<unsigned>(std::strtoul(at, nullptr, 16));
}
bool srAutoCross()
{
    static const bool only = std::getenv("SR_DRIVE") != nullptr, on = only || std::getenv("SR_PLAY") != nullptr; // SR_DRIVE=1: it drives, the keys do the menus
    static unsigned polls = 0u;
    static const bool drive = std::getenv("SR_NODRIVE") == nullptr; // SR_NODRIVE=1: only the keys drive the race
    return on && (g_raceRunning ? drive : !only && ++polls % 40u < 8u);
}

// How fast the player's car goes along the track, from the way it has gone since the last picture (the game counts it in metres).
static uint8_t *g_ram = nullptr;
static std::atomic<uint32_t> g_car{0u}; // written by the game, read by the window
static std::atomic<int64_t> g_carSeen{0};
static int64_t millis() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static std::atomic<int64_t> g_twoSeen{-1000000}; // when two players shared the screen
// Who may move the menus now, as the game's window manager keeps it (0x5EE58C, a list of controllers from 0): 1 player 1,
// 2 player 2, 3 both.
int srTurn()
{
    if (!g_ram) return 0;
    const auto word = [](uint32_t a) { uint32_t v; std::memcpy(&v, g_ram + (a & PS2_RAM_MASK & ~3u), 4); return v; };
    const uint32_t windows = word(0x5EE58Cu);
    if (windows < 0x100000u || windows >= 0x8000000u) return 0;
    const uint32_t count = word(windows + 0xB4u), list = word(windows + 0xB8u);
    if (count > 4u || list < 0x100000u || list >= 0x8000000u) return 0;
    int who = 0;
    for (uint32_t n = 0; n < count; ++n)
        if (const uint32_t c = word(list + n * 4u); c < 2u) who |= 1 << c;
    return who;
}

// How many people play, as the game knows it (its script asks for it as GAIsMultiplayerGame).
int srPlayers()
{
    if (!g_ram) return 1;
    uint32_t mode = 0u, players = 1u;
    std::memcpy(&mode, g_ram + 0x5ED7A4u, 4);
    if (mode < 0x100000u || mode >= PS2_RAM_SIZE - 104u) return 1;
    std::memcpy(&players, g_ram + mode + 100u, 4);
    return players >= 2u && players <= 4u ? static_cast<int>(players) : 1;
}
float srSpeed()
{
    using clock = std::chrono::steady_clock;
    static float now = 0.0f, before = 0.0f;
    static clock::time_point last;
    const auto t = clock::now();
    const float dt = std::chrono::duration<float>(t - last).count();
    const uint32_t car = g_car.load(std::memory_order_relaxed);
    static const bool told = std::getenv("SR_PACE") != nullptr; static int each = 0;
    if (told && ++each % 120 == 0) { float w = 0.0f; if (g_ram && car) std::memcpy(&w, g_ram + ((car + 0x494u) & PS2_RAM_MASK), 4); std::fprintf(stderr, "[speed] car=%x alone=%d seen=%lld way=%.2f dt=%.4f now=%.2f\n", car, millis() - g_twoSeen.load() < 1500 ? 0 : 1, (long long)(millis() - g_carSeen.load()), w, dt, now); }
    if (!g_ram || !car || millis() - g_twoSeen.load(std::memory_order_relaxed) < 1500 || millis() - g_carSeen.load(std::memory_order_relaxed) > 250)
    {
        last = t;
        return now *= 0.90f;
    }
    float way;
    std::memcpy(&way, g_ram + ((car + 0x494u) & PS2_RAM_MASK), 4);
    if (dt < 0.012f)
        return now;
    const float v = (way - before) / dt;
    before = way;
    last = t;
    if (v > -5.0f && v < 400.0f) // the finish line and going back to the track are jumps
        now += (v - now) * (1.0f - std::exp(-dt / 0.22f));
    return now;
}

// Tests: a driver that follows the way the first of the other cars has gone. steer: -1 left to 1 right.
bool srDrive(float &steer, bool &faster, bool &brake)
{
    struct P { float x, y, z; };
    struct Step { P at; float fast; };
    static std::vector<Step> way;
    static size_t near = 0;
    static int64_t still = 0, backUntil = 0, freed = 0;
    static int tries = 0; // how many times in a row it did not get away
    steer = 0.0f; faster = true; brake = false;
    if (!g_ram || !g_raceRunning) { way.clear(); near = 0; return false; }
    const auto word = [](uint32_t a) { uint32_t v; std::memcpy(&v, g_ram + (a & PS2_RAM_MASK & ~3u), 4); return v; };
    const auto vec = [](uint32_t a) { P p; std::memcpy(&p, g_ram + (a & PS2_RAM_MASK & ~3u), 12); return p; };
    const auto less = [](P a, P b) { return P{a.x - b.x, a.y - b.y, a.z - b.z}; };
    const auto dot = [](P a, P b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
    const auto len = [&](P a) { return std::sqrt(dot(a, a)); };
    const uint32_t race = word(word(0x5ED460u) + 0x30u), cars = word(race + 0x140u), count = std::min(word(cars + 0xCu), 8u), list = word(cars + 0x10u);
    uint32_t mine = 0u, other = 0u;
    static const bool after = std::getenv("SR_DRIVEAFTER") != nullptr; // goes after the other player
    int skip = sronline::me(); // each player's test driver follows another one
    for (uint32_t i = 0; i < count; ++i)
    {
        const uint32_t car = word(list + i * 4u);
        if (g_ram[(car + 0x4B0u) & PS2_RAM_MASK] & 0x40u) { if (!mine) mine = car; }
        else if (!other && (after ? sronline::person(car) : !sronline::person(car) && skip-- <= 0)) other = car;
    }
    if (!mine || !other) return false;
    const P lead = vec(other + 0x88u);
    if (way.empty() || len(less(lead, way.back().at)) > 4.0f)
        way.push_back({lead, len(vec(other + 0x60u))});
    const P at = vec(mine + 0x88u), up = vec(mine + 0xF4u);
    const float fast = len(vec(mine + 0x60u));
    const P f0 = vec(mine + 0xC4u), f1 = vec(mine + 0xD0u), b0 = vec(mine + 0xDCu), b1 = vec(mine + 0xE8u);
    P ahead = {f0.x + f1.x - b0.x - b1.x, f0.y + f1.y - b0.y - b1.y, f0.z + f1.z - b0.z - b1.z};
    const float size = std::max(len(ahead), 1e-3f);
    ahead = {ahead.x / size, ahead.y / size, ahead.z / size};
    const P right = {ahead.y * up.z - ahead.z * up.y, ahead.z * up.x - ahead.x * up.z, ahead.x * up.y - ahead.y * up.x};
    float best = 1e9f;
    size_t found = near;
    static uint32_t raced = 0u;
    if (static const float stands = std::getenv("SR_TESTSTAND") ? static_cast<float>(std::atof(std::getenv("SR_TESTSTAND"))) : 0.0f; stands > 0.0f) // tests: it stands for so many seconds before it goes
    {
        static uint32_t stood = 0u; static int64_t since = 0;
        if (stood != race) { stood = race; since = millis(); }
        if (millis() - since < static_cast<int64_t>(stands * 1000.0f)) { steer = 0.0f; faster = brake = false; return true; }
        if (millis() - since < static_cast<int64_t>(stands * 1000.0f) + 3000) { steer = 0.0f; faster = true; brake = false; return true; } // and as a person does: off, straight on
    }
    if (raced != race) { raced = race; way.clear(); way.push_back({lead, 0.0f}); near = found = 0; tries = 0; still = millis(); }
    for (size_t i = near > 6 ? near - 6 : 0; i < std::min(way.size(), near + 80); ++i)
        if (const float d = len(less(way[i].at, at)); d < best) { best = d; found = i; }
    if (best > 30.0f) // back on the track somewhere else
        for (size_t i = 0; i < way.size(); ++i)
            if (const float d = len(less(way[i].at, at)); d < best) { best = d; found = i; }
    near = found;
    const size_t want = std::min(way.size() - 1, near + static_cast<size_t>((14.0f + fast * 0.38f) / 4.0f));
    P to = less(way[want].at, at);
    static const float beside = std::getenv("SR_DRIVESIDE") ? static_cast<float>(std::atof(std::getenv("SR_DRIVESIDE"))) : 0.0f; // tests: so many metres to the right of the other's way
    to = {to.x + right.x * beside, to.y + right.y * beside, to.z + right.z * beside};
    const float turn = std::atan2(dot(to, right), dot(to, ahead));
    if (static const bool wheel = std::getenv("SR_STEERTEST") != nullptr; wheel) // tests: does the car go straight on alone, and as much to the left as to the right?
    {
        static int64_t since = 0; static P from, nose, side; static int part = 0; static float was = 0.0f; const int64_t t = millis();
        if (!since && fast > 3.0f) { since = t; from = at; nose = ahead; side = right; }
        faster = true; brake = false; steer = 0.0f; if (!since) return true;
        if (static int64_t each = 0; t - each > 14 && t - since < 5200) { each = t; std::fprintf(stderr, "[yaw] %lld %.0f side %.1f up %.2f fast %.1f along %.1f hold %x\n", static_cast<long long>(t - since), std::atan2(dot(ahead, side), dot(ahead, nose)) * 57.2958f, dot(less(at, from), side), up.y, fast, dot(vec(mine + 0x60u), ahead), srHold()); }
        constexpr int64_t until[] = {2200, 2600, 3200, 3600, 4200}; constexpr float what[] = {0.0f, -1.0f, 0.0f, 1.0f, 0.0f}; constexpr const char *name[] = {"alone", "left", "after left", "right", "after right"};
        if (part < 5) { steer = what[part]; if (t - since > until[part]) {
            const float head = std::atan2(dot(ahead, side), dot(ahead, nose)) * 57.2958f; const P d = less(at, from);
            std::fprintf(stderr, "[steer] %s: nose turned %.1f, %.1f m to the side after %.0f m, fast %.1f\n", name[part], head - was, dot(d, side), dot(d, nose), fast); was = head; ++part; } }
        return true;
    }
    if (best > 30.0f && fast > 12.0f && !std::getenv("SR_TESTWAY")) return true; // it came in later and knows no way yet: straight on
    const int64_t now = millis();
    if (static const bool jumps = std::getenv("SR_TESTWAY") != nullptr; jumps) // tests: the car is put to other places, the way of the other one does not help there
        if (srspace::P p; srspace::line({at.x, at.y, at.z}, {ahead.x, ahead.y, ahead.z}, 16.0f + fast * 0.42f, p))
        {
            const P d = less({p.x, p.y, p.z}, at); const float t = std::atan2(dot(d, right), dot(d, ahead)); static int64_t moved = 0; static bool back = false; if (fast > 4.0f) moved = now;
            if (!back && now - moved > 1800) back = true, moved = now; else if (back && now - moved > 1300) back = false, moved = now;
            steer = back ? (t > 0.0f ? -1.0f : 1.0f) : std::clamp(t * 2.4f, -1.0f, 1.0f); static const float most = [] { const char *s = std::getenv("SR_DRIVEMOST"); return s ? float(std::atof(s)) : 98.0f; }(); faster = !back && fast < most; brake = back || fast > std::max(most * 1.25f, most < 98.0f ? 0.0f : 130.0f); return true;
        }
    static const bool tell = std::getenv("SR_DRIVELOG") != nullptr;
    static int64_t told = 0;
    if (tell && now - told > 400)
    {
        told = now;
        const P v = vec(mine + 0x60u);
        std::fprintf(stderr, "[drive] hold %x at %.1f %.1f %.1f fast %.1f along %.1f up %.2f ahead %.2f %.2f %.2f near %zu/%zu off %.1f turn %.2f back %d tries %d\n",
                     srHold(), at.x, at.y, at.z, fast, dot(v, ahead), up.y, ahead.x, ahead.y, ahead.z, near, way.size(), best, turn, int(now < backUntil), tries);
    }
    if (fast > 4.0f || way.size() < 12) still = now;
    // Turned round by a blow: backwards with the wheels the other way until the nose points along the track again.
    static bool round = false;
    static int64_t roundSince = 0;
    if (!round && std::fabs(turn) > 1.9f && fast < 14.0f && now >= backUntil) { round = true; roundSince = now; }
    if (round && (std::fabs(turn) < 0.9f || now - roundSince > 3500)) { round = false; still = now; if (std::fabs(turn) > 0.9f) backUntil = 0; }
    if (round) { steer = turn > 0.0f ? -1.0f : 1.0f; faster = false; brake = true; freed = now; return true; }
    if (now - still > 1500) { ++tries; backUntil = now + 900 + 700 * (tries % 4); still = backUntil; }
    if (now < backUntil) { steer = (turn > 0.0f) == (tries % 3 != 2) ? -1.0f : 1.0f; faster = false; brake = true; freed = now; return true; }
    if (fast > 25.0f && now - freed > 3000) tries = 0;
    steer = std::clamp(turn * 2.4f, -1.0f, 1.0f);
    faster = want + 1 < way.size() && fast < way[want].fast + 9.0f;
    if (way.size() < 30) faster = true;
    brake = fast > way[want].fast + 25.0f;
    static const float lean = std::getenv("SR_LEAN") ? static_cast<float>(std::atof(std::getenv("SR_LEAN"))) : 0.0f; // tests: along the wall
    if (lean != 0.0f && fast > 25.0f) steer = lean;
    return true;
}

// Is there a race on the screen? The list of cars that the game keeps for it, read as the shadows do.
// The names that the race shows for the drivers: a person's car carries that person's nick while they race together.
// Each car of the game has a record: what it is (0x5EA360), then its texts of 16 bytes: which car, the full name, the short one.
// A text of up to 10 letters stands in the record itself (length * 2, letters); a longer one is somewhere else (room | 1, length, where).
void srDriverNames(const std::vector<std::pair<std::string, std::string>> &wanted) // car, nick; the others get their own name back
{
    struct Record { uint32_t at; std::string car, now; uint8_t own[12]; };
    static std::vector<Record> records;
    constexpr uint32_t kKind = 0x5EA360u, kRoom = 0xFF000u; // the room below the program is empty
    if (!g_ram || (wanted.empty() && std::none_of(records.begin(), records.end(), [](const Record &r) { return !r.now.empty(); }))) return;
    const auto word = [](uint32_t a) { uint32_t v; std::memcpy(&v, g_ram + a, 4); return v; };
    const auto text = [&](uint32_t a)
    {
        if (!(g_ram[a] & 1u)) return std::string(reinterpret_cast<const char *>(g_ram) + a + 1, std::min<size_t>(g_ram[a] / 2u, 10u));
        const uint32_t n = word(a + 4u), p = word(a + 8u); return n < 64u && p > 0x100000u && p < 0x7FFFF00u ? std::string(reinterpret_cast<const char *>(g_ram) + p, n) : std::string();
    };
    if (records.empty() || word(records[0].at) != kKind || text(records[0].at + 4u) != records[0].car)
    {
        records.clear();
        for (uint32_t a = 0x600000u; a < 0x1000000u; a += 4u)
            if (word(a) == kKind)
                if (const std::string car = text(a + 4u); !car.empty()) { Record r{a, car, {}, {}}; std::memcpy(r.own, g_ram + a + 0x24u, 12); records.push_back(r); }
        std::fprintf(stderr, "[names] %zu cars\n", records.size());
    }
    for (size_t i = 0; i < records.size() && i < 64u; ++i)
    {
        Record &r = records[i]; std::string nick;
        for (const auto &[car, name] : wanted) if (car == r.car) nick = name.substr(0, 15);
        if (nick == r.now) continue;
        uint8_t *const to = g_ram + r.at + 0x24u;
        if (nick.empty()) { std::memcpy(to + 4, r.own + 4, 8); std::memcpy(to, r.own, 4); }
        else
        {
            const uint32_t room = kRoom + uint32_t(i) * 16u, how[3] = {0x11u, uint32_t(nick.size()), room};
            std::memset(g_ram + room, 0, 16); std::memcpy(g_ram + room, nick.data(), nick.size()); std::memcpy(to + 4, how + 1, 8); std::memcpy(to, how, 4);
        }
        std::fprintf(stderr, "[names] %s: %s\n", r.car.c_str(), nick.empty() ? "its own" : nick.c_str()); r.now = nick;
    }
}

// Tests: SR_RAM=folder writes the game's memory there each time Z is pressed.
extern "C" bool IsKeyDown(int key); // raylib
void srKeepRam()
{
    static const char *folder = std::getenv("SR_RAM");
    static int number = 0;
    static bool down = false;
    if (!folder || !g_ram) return;
    // SR_RAMZONE=1: by itself, two seconds before the fourth boost could come (at a time of the race) and one second into it.
    static const bool byZone = std::getenv("SR_RAMZONE") != nullptr;
    bool now = IsKeyDown(90);
    if (byZone)
    {
        const auto at = [](uint32_t a) { uint32_t v = 0u; if (a >= 0x100000u && a < 0x7FFFFFCu) std::memcpy(&v, g_ram + (a & ~3u), 4); return v; };
        const uint32_t list = at(at(at(at(0x5ED460u) + 0x30u) + 0x140u) + 0x10u), body = at(at(list) + 0x7Cu), level = body ? at(body + 0x41Cu) : 0u;
        static int64_t since = 0;
        const int64_t t = millis();
        if (number == 0 && level == 1u) now = true, since = 0;
        else if (number == 1 && level == 4u) { if (!since) since = t; now = t - since > 1000; }
        else if (number == 2 && level == 0u) { if (since > 0) since = -t; now = t + since > 1500; }
        else now = false;
    }
    if (now && !down)
        if (std::FILE *f = std::fopen((std::string(folder) + "/ram" + std::to_string(++number) + ".bin").c_str(), "wb"))
        {
            std::fwrite(g_ram, 1, 0x8000000u, f);
            std::fclose(f);
        }
    down = now;
}
std::atomic<uint32_t> g_races{0u}; // how many races have begun
std::atomic<bool> g_raceOn{false};
uint32_t srRaces() { return g_races.load(std::memory_order_relaxed); }
// While a race is being loaded its first cars are there already, and what is still drawn is the garage behind the menu:
// only once the cameras of its cars are set is it the race that is seen (or, should that ever fail, after some time).
std::atomic<int64_t> g_raceSince{0}; std::atomic<bool> g_raceShows{false};
void srRaceShows() { if (g_raceOn.load(std::memory_order_relaxed) && !g_raceShows.exchange(true)) std::fprintf(stderr, "[race] shows after %.1f s\n", double(millis() - g_raceSince.load()) * 0.001); }
bool srRaceShown() { return g_raceShows.load(std::memory_order_relaxed) || millis() - g_raceSince.load(std::memory_order_relaxed) > 25000; }
bool srRaceOn() { return g_raceOn.load(std::memory_order_relaxed); } // as last seen by the window, which looks in the menus too
bool srRacing()
{
    if (!g_ram)
        return false;
    const auto word = [](uint32_t a) { uint32_t v = 0u; if (a >= 0x100000u && a < 0x8000000u - 4u) std::memcpy(&v, g_ram + (a & ~3u), 4); return v; };
    const uint32_t race = word(word(0x5ED460u) + 0x30u), cars = race ? word(race + 0x140u) : 0u, count = cars ? word(cars + 0xCu) : 0u;
    const bool now = count >= 1u && count <= 16u;
    if (g_raceOn.exchange(now) != now) // (the window and the game both ask)
    {
        g_raceShows.store(false); g_raceSince.store(millis());
        if (now)
            g_races.fetch_add(1u);
        std::fprintf(stderr, "[race] %s, %u cars\n", now ? "on" : "off", count);
    }
    return now;
}

// "Unlock everything": a dozen places of the game look for its makers' code cheat_unlock_all among the codes that
// were typed, all through the search at 0x3C5910(found, codes, &name); their only question is whether it was found.
// While a prize is being given (0x3C5DC0) the truth is told, so that what the player really wins is still written down.
bool sr_cheat(uint8_t *rdram, R5900Context *ctx)
{
    if (!srcfg::get().unlocked)
        return false;
    const auto word = [&](uint32_t a) { uint32_t v; std::memcpy(&v, rdram + (a & PS2_RAM_MASK), 4); return v; };
    const uint32_t name = word(GPR_U32(ctx, 6)), from = GPR_U32(ctx, 31);
    if (std::strncmp(reinterpret_cast<const char *>(rdram + (name & PS2_RAM_MASK)), "cheat_unlock_all", 17) != 0)
        return false;
    const uint32_t asked = from >= 0x3C5800u && from < 0x3C58F0u ? word(GPR_U32(ctx, 29) + 0x30u) : 0u;
    if (asked >= 0x3C5DC0u && asked < 0x3C5F40u)
        return false;
    const uint32_t found = GPR_U32(ctx, 5); // anything but the end of the list
    std::memcpy(rdram + (GPR_U32(ctx, 4) & PS2_RAM_MASK), &found, 4);
    return true;
}

std::atomic<unsigned> g_loadsOver{0}; std::atomic<bool> g_loading{false};
bool srLoading() { return g_loading.load(std::memory_order_relaxed); } // the game has a thread of its own that prepares what comes next
unsigned srLoadsOver() { return g_loadsOver.load(std::memory_order_relaxed); } // how many times the game has finished loading
// Diario do proprio jogo: funcao 0x12FFE0(grupo, nivel, texto, ...).
void sr_log(uint8_t *rdram, R5900Context *ctx)
{
    g_ram = rdram;
    static const bool on = std::getenv("SR_LOG") != nullptr;
    const char *f = text(rdram, GPR_U32(ctx, 6));
    if (g_raceOn.load(std::memory_order_relaxed) && !g_raceShows.load(std::memory_order_relaxed) && std::strstr(f, "SRVehicleCameraUpdater::SetConfig")) srRaceShows();
    if (std::strstr(f, " loading thread "))
    {
        static const auto start = std::chrono::steady_clock::now();
        g_opening.store(false, std::memory_order_relaxed); if (std::strstr(f, "Killed")) g_loadsOver.fetch_add(1u);
        g_loading.store(std::strstr(f, "Spawning") != nullptr, std::memory_order_relaxed);
        if (on) std::fprintf(stderr, "[load] %.2f %s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(), std::strstr(f, "Killed") ? "over" : "begins");
    }
    if (GPR_U32(ctx, 31) == 0x10257Cu) // no memory was left: which pool, how much was asked for, and by whom
    {
        static int told = 0; const uint32_t heap = GPR_U32(ctx, 17), size = GPR_U32(ctx, 18), sp = GPR_U32(ctx, 29); uint32_t back = 0, up = 0, pool[4] = {};
        std::memcpy(&back, rdram + ((sp + 0x30u) & PS2_RAM_MASK), 4); std::memcpy(pool, rdram + ((0x5F0420u + heap * 16u) & PS2_RAM_MASK), 16); uint32_t part[4] = {}; if (pool[1]) std::memcpy(part, rdram + (pool[1] & PS2_RAM_MASK), 16); (void)up;
        if (told++ < 40 || told % 500 == 0) std::fprintf(stderr, "[memory] none left in pool %u: %u bytes for %x; pool %x at %x, %u KB (%x %x)\n", heap, size, back, pool[0], part[1], part[2] / 1024u, part[0], part[3]);
    }
    if (!on) return;
    std::string out;
    int reg = 7;
    uint32_t stack = GPR_U32(ctx, 29);
    auto next = [&]() -> uint64_t
    {
        uint64_t v;
        if (reg <= 11) v = GPR_U64(ctx, reg++);
        else { std::memcpy(&v, rdram + (stack & PS2_RAM_MASK), 8); stack += 8; }
        return v;
    };
    for (; *f && out.size() < 900; ++f)
    {
        if (*f != '%') { out += *f; continue; }
        std::string spec = "%";
        for (++f; *f && std::strchr("-+ #0123456789.lh", *f); ++f) if (*f != 'l' && *f != 'h') spec += *f;
        if (!*f) break;
        char b[256];
        if (*f == '%') { out += '%'; continue; }
        spec += *f;
        if (*f == 's') std::snprintf(b, sizeof b, spec.c_str(), text(rdram, static_cast<uint32_t>(next())));
        else if (std::strchr("feg", *f)) { double d; uint64_t v = next(); std::memcpy(&d, &v, 8); std::snprintf(b, sizeof b, spec.c_str(), d); }
        else std::snprintf(b, sizeof b, spec.c_str(), static_cast<uint32_t>(next()));
        out += b;
    }
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    static bool loaded = false;
    if (out.find("SRVehicleCameraUpdater::SetConfig") != std::string::npos) loaded = true;
    if (loaded && !g_raceRunning && out.find("Playing track") != std::string::npos) { g_raceRunning = true; std::fprintf(stderr, "RACE STARTED\n"); }
    std::fprintf(stderr, "[game %x/%x] %s (from 0x%x)\n", GPR_U32(ctx, 4), GPR_U32(ctx, 5), out.c_str(), GPR_U32(ctx, 31));
}
// SR_LAPS=1: how the game counts the laps of the player's car (0x4D03B0).
void srLapTrace(uint8_t *rdram, uint32_t tracker)
{
    const auto word = [&](uint32_t a) { uint32_t v; std::memcpy(&v, rdram + (a & PS2_RAM_MASK), 4); return v; };
    if (const uint32_t mine = word(tracker + 0x14u); rdram[(mine + 0x4B0u) & PS2_RAM_MASK] & 0x40u)
    {
        const int64_t now = millis();
        if (const uint32_t other = g_car.load(std::memory_order_relaxed); other && other != mine && now - g_carSeen.load(std::memory_order_relaxed) < 100)
            g_twoSeen.store(now, std::memory_order_relaxed);
        g_car.store(mine, std::memory_order_relaxed);
        g_carSeen.store(now, std::memory_order_relaxed);
    }
    static const bool on = std::getenv("SR_LAPS") != nullptr;
    if (!on) return;
    const auto real = [&](uint32_t a) { float v; std::memcpy(&v, rdram + (a & PS2_RAM_MASK), 4); return v; };
    const uint32_t car = word(tracker + 0x14u);
    if (!(rdram[(car + 0x4B0u) & PS2_RAM_MASK] & 0x40u)) return;
    static std::FILE *const cars = std::getenv("SR_CARLOG") ? std::fopen(std::getenv("SR_CARLOG"), "wb") : nullptr; // the whole car, every step
    if (cars) { std::fwrite(rdram + (car & PS2_RAM_MASK), 1, 0x1000, cars); std::fflush(cars); }
    static uint32_t before = ~0u; static int n = 0;
    const uint32_t eighth = word(tracker + 0x20u);
    if (eighth == before && ++n % 60 != 0) return;
    before = eighth;
    const uint32_t follow = word(tracker + 4u);
    std::fprintf(stderr, "[lap] lap=%d eighth=%d laps2=%d at=%.4f dist=%.1f seg=%x along=%.4f line=%.4f onseg=%d done=%d state=%d\n", (int)word(word(car + 0x84u) + 0x20u), (int)eighth, (int)word(tracker + 0x24u),
                 real(car + 0x498u), real(car + 0x494u), word(follow + 0x6Cu), real(follow + 0x74u), real(tracker + 0x10u), rdram[(tracker + 0xCu) & PS2_RAM_MASK], rdram[(tracker + 0xDu) & PS2_RAM_MASK], (int)word(car + 0x1A8u));
}

// The game has finished a picture and swaps (0x22F0F0). In a race it does not wait for the screen.
void srFlip(uint8_t *rdram, uint32_t renderer)
{
    static const bool told = std::getenv("SR_PACE") != nullptr;
    if (!told) return;
    static int swaps = 0; static int64_t since = millis();
    ++swaps;
    const int64_t now = millis();
    if (now - since >= 1000)
    {
        std::fprintf(stderr, "[swap] %.1f/s waits for the screen=%d\n", swaps * 1000.0 / static_cast<double>(now - since), rdram[(renderer + 0xA49u) & PS2_RAM_MASK]);
        swaps = 0; since = now;
    }
}

// The picture is chosen: in a race it is shown now and the game goes on when the next one is due. Left to itself it
// draws as fast as the console's clock allows, eight times the same picture on a light screen.
std::atomic<uint32_t> g_shows{0u}; // pictures the game has finished
void srShow(R5900Context *ctx, PS2Runtime *runtime)
{
    g_shows.fetch_add(1u, std::memory_order_relaxed);
    static const bool free = std::getenv("SR_FREE") != nullptr; // to compare
    if (free || !srgpu::on()) return;
    srweather::picture(g_ram);
    ctx->pc = 0x22F188u;
    static const uint32_t most = std::getenv("SR_RATE") ? static_cast<uint32_t>(std::atoi(std::getenv("SR_RATE"))) : 0u; // tests: how many this computer could make
    runtime->eeScheduler().swapPaced((most ? most : srcfg::get().rate) / 60u); // 0: one picture in two fields
}
