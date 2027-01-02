#include "sr_people.h"
#include "sr_room.h"
#include "sr_far.h"
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <random>
#include <thread>

namespace srpeople
{
namespace
{
    using sronline::Address;
    constexpr uint8_t VERSION = 1;
    enum Kind : uint8_t { Here = 1, Away, Note, Got, Knock, KnockBack, /* with the meeting place */ Who, Proof, Count, People, Carried, Meet, RankAsk, Rank, Result, Taken };
#pragma pack(push, 1)
    struct Head { char magic[4] = {'S', 'R', 'P', 'L'}; uint8_t version = VERSION, kind = 0; uint16_t none = 0; };
    struct Core { uint64_t id = 0; char nick[13] = {}; uint8_t face = 0; uint32_t points = 0, wins = 0, races = 0; uint8_t state = 0, open = 0, people = 0, track = 0, free = 0; uint64_t room = 0; uint32_t kip = 0; uint16_t kport = 0; char name[49] = {}; };
    struct HereP { Head h; Core c; double sent = 0.0; uint8_t want = 0; uint32_t lan = 0; uint16_t lanPort = 0; };
    struct AwayP { Head h; uint64_t id = 0; };
    struct NoteP { Head h; uint64_t from = 0, to = 0; uint32_t number = 0; uint8_t what = 0; char toNick[13] = {}; Core c; char code[5] = {}, words[73] = {}; };
    struct GotP { Head h; uint64_t from = 0, to = 0; uint32_t number = 0; uint8_t state = 0; };
    struct KnockP { Head h; uint32_t number = 0; };                                          // of the one who knocks
    struct WhoP { Head h; uint64_t nonce = 0; };
    struct ProofP { Head h; uint64_t id = 0; uint8_t key[32] = {}, proof[32] = {}; char nick[13] = {}; }; // key: only for somebody new
    struct CountP { Head h; uint32_t number = 0, online = 0, place = 0, points = 0, wins = 0, races = 0; double echo = 0.0; };
    struct PeopleP { Head h; uint8_t count = 0; struct One { uint32_t number = 0, place = 0; Core c; } one[8]; };
    struct CarriedP { Head h; uint32_t number = 0; };                                        // to or from; what follows is for the race or the room
    struct MeetP { Head h; uint32_t number = 0, ip = 0, lan = 0; uint16_t port = 0, lanPort = 0; };
    struct ResultP { Head h; uint32_t race = 0; uint64_t room = 0; uint8_t count = 0; struct One { char nick[13] = {}; uint8_t place = 0; } one[8]; };
#pragma pack(pop)
    static_assert(sizeof(Core) == 102 && sizeof(PeopleP) < 1200);

    template <size_t N> void put(char (&to)[N], const std::string &t) { std::memset(to, 0, N); std::memcpy(to, t.data(), std::min(t.size(), N - 1)); }
    std::string clean(const char *t, size_t n) { std::string o; for (size_t i = 0; i < n && t[i]; ++i) if (static_cast<unsigned char>(t[i]) >= 32u && t[i] != 127) o += t[i]; return o; }
    std::string nickOf(const char *t, size_t n) { std::string o; for (size_t i = 0; i < n && t[i] && o.size() < 12u; ++i) { const char c = t[i]; if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-') o += c; } return o; }
    std::mt19937_64 &luck() { static std::mt19937_64 dice{(uint64_t(std::random_device{}()) << 32) ^ std::random_device{}()}; return dice; }
    using Seal = std::array<uint8_t, 32>;
    Seal seal(const void *a, size_t n, const void *b = nullptr, size_t m = 0)
    {
        Seal out{}; BCRYPT_ALG_HANDLE alg = nullptr; BCRYPT_HASH_HANDLE hash = nullptr;
        if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0)
        {
            if (BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) == 0) { BCryptHashData(hash, PUCHAR(a), ULONG(n), 0); if (m) BCryptHashData(hash, PUCHAR(b), ULONG(m), 0); BCryptFinishHash(hash, out.data(), 32, 0); BCryptDestroyHash(hash); }
            BCryptCloseAlgorithmProvider(alg, 0);
        }
        return out;
    }

    std::filesystem::path g_file; std::string g_secret; bool g_changed = false;
    Self g_self; Person g_me; bool g_look = false; double g_told = 0.0;
    std::vector<Person> g_around, g_friends, g_known, g_ranking; std::vector<uint64_t> g_blocked;
    std::map<uint64_t, std::vector<Line>> g_talk; std::map<uint64_t, int> g_unread;
    std::deque<Event> g_events; uint32_t g_number = 0;
    struct Out { NoteP p; double first, last; }; std::vector<Out> g_out;
    std::deque<std::pair<uint64_t, uint32_t>> g_had; std::map<uint64_t, std::deque<double>> g_often;

    // --- the meeting place
    std::mutex g_routes; Address g_place; bool g_known_ = false; uint32_t g_mine = 0; // its address; my number there
    std::string g_placeName; double g_placedAt = -100.0; double g_heard = 0.0, g_askedPlace = 0.0, g_rankAt = 0.0; bool g_world = false, g_taken = false, g_asked = false; int g_online = 0;
    struct Route { uint32_t number = 0; Address direct, maybe[2]; double heard = -100.0, begun = 0.0, knocked = 0.0, trip = -1.0; }; std::vector<Route> g_route;
    std::vector<Person> g_rankNew;
    Address farOf(uint32_t number) { return {240u | (number & 0xFFu) << 24 | (number & 0xFF00u) << 8 | (number & 0xFF0000u) >> 8, htons(1)}; }
    uint32_t numberOf(uint32_t ip) { return (ip >> 24) | (ip >> 8 & 0xFF00u) | (ip << 8 & 0xFF0000u); }
    void toPlace(const void *data, size_t size) { Address a; { std::lock_guard<std::mutex> hold(g_routes); a = g_place; } if (a.port) sronline::send(a, data, size); }

    struct Came { Address from; int size; char data[1300]; double when = 0.0; };
    std::atomic<float> g_away{-1.0f}; // the time to the meeting place and back, in ms
    std::mutex g_lock; std::deque<Came> g_came;

    Person *of(std::vector<Person> &all, uint64_t id) { for (Person &p : all) if (p.id == id) return &p; return nullptr; }
    bool isBlocked(uint64_t id) { return std::find(g_blocked.begin(), g_blocked.end(), id) != g_blocked.end(); }

    void keep()
    {
        g_changed = false; std::ofstream out(g_file, std::ios::trunc);
        out << "[Pessoas]\nChave=" << g_secret << "\nPontos=" << g_me.points << ";" << g_me.wins << ";" << g_me.races << "\n";
        char id[24]; const auto hex = [&](uint64_t v) { std::snprintf(id, sizeof id, "%016llx", static_cast<unsigned long long>(v)); return id; };
        for (const Person &p : g_friends) out << (p.asked ? "Pedido=" : "Amigo=") << hex(p.id) << ";" << p.nick << ";" << p.face << "\n";
        for (const uint64_t b : g_blocked) out << "Bloqueado=" << hex(b) << "\n";
        for (const Person &p : g_known) out << "Visto=" << hex(p.id) << ";" << p.nick << ";" << p.face << ";" << p.points << ";" << p.wins << ";" << p.races << "\n";
    }
    std::string brief(std::string t) { if (t.size() > 45u) { size_t n = 45; while (n && (static_cast<unsigned char>(t[n]) & 0xC0) == 0x80) --n; t.resize(n); } return t; } // cut between two letters
    void fill(Core &c)
    {
        c = {}; c.id = g_me.id; put(c.nick, g_self.nick); c.face = uint8_t(g_self.face); c.points = g_me.points; c.wins = g_me.wins; c.races = g_me.races;
        c.state = g_self.state; c.open = g_self.open; c.people = g_self.people; c.track = g_self.track; c.free = g_self.free; c.room = g_self.room; c.kip = g_self.keeper.ip; c.kport = g_self.keeper.port; put(c.name, brief(g_self.name)); if (g_self.land.size() == 2u) { c.name[46] = g_self.land[0]; c.name[47] = g_self.land[1]; } // (behind the end of the name: who does not know of it does not see it)
    }
    Person person(const Core &c, const Address &from)
    {
        Person p; p.id = c.id; p.nick = nickOf(c.nick, sizeof c.nick); p.face = c.face % 25; p.points = std::min(c.points, 99999999u); p.wins = std::min(c.wins, 9999999u); p.races = std::min(c.races, 9999999u);
        p.state = std::min<uint8_t>(c.state, Alone); p.open = c.open % 3; p.people = std::min<uint8_t>(c.people, 8); p.track = c.track % srroom::kTrackKinds; p.free = c.free != 0; p.room = c.room; p.name = clean(c.name, sizeof c.name - 1); { const auto big = [](char v) { return v >= 'A' && v <= 'Z'; }; if (!c.name[45] && big(c.name[46]) && big(c.name[47])) p.land = {c.name[46], c.name[47]}; }
        // Where its room is kept: by itself, or by somebody of its own net (never this computer's own loop, when it is another one).
        p.keeper = c.kport ? Address{c.kip, c.kport} : from;
        if ((p.keeper.ip & 0xFFu) == 127u && (from.ip & 0xFFu) != 127u) p.keeper.ip = from.ip;
        // An address of another house's net says nothing here: the one who keeps the room is asked where it is.
        if (c.kport && srfar::mine(p.keeper.ip) && !srfar::mine(from.ip)) for (const Person &q : g_around) if (q.id != p.id && q.room == p.room && q.room && q.keeps) p.keeper = q.keeper;
        p.keeps = !c.kport;
        p.friendly = false; p.blocked = isBlocked(p.id); if (const Person *const f = of(g_friends, p.id)) { p.friendly = !f->asked; p.asked = f->asked; }
        p.seen = sronline::now(); return p;
    }
    void saw(Person p)
    {
        if (!p.id || p.id == g_me.id || p.nick.empty()) return;
        if (Person *const f = of(g_friends, p.id)) { if (f->nick != p.nick || f->face != p.face) g_changed = true; const bool asked = f->asked; *f = p; f->asked = asked; f->friendly = !asked; }
        if (!g_world)
        {
            if (Person *const k = of(g_known, p.id)) { if (k->points != p.points || k->nick != p.nick) g_changed = true; *k = p; }
            else if (g_known.size() < 200u && p.races) { g_known.push_back(p); g_changed = true; }
        }
        if (Person *const a = of(g_around, p.id)) { p.ping = p.ping < 0 ? a->ping : p.ping; *a = p; }
        else if (g_around.size() < 400u) g_around.push_back(p);
    }
    std::map<uint64_t, Address> g_where; // of the people of this net

    void post(NoteP &p, uint64_t to, What what)
    {
        p.h.kind = Note; p.from = g_me.id; p.to = to; p.what = what; fill(p.c); if (!g_number) g_number = uint32_t(luck()()) | 1u; p.number = ++g_number;
        g_out.push_back({p, sronline::now(), -100.0});
    }
    void send(const NoteP &p) { if (g_world) toPlace(&p, sizeof p); else if (const auto at = g_where.find(p.to); at != g_where.end()) sronline::send(at->second, &p, sizeof p); }
    void given(uint32_t number, int state)
    {
        for (auto &t : g_talk) for (Line &l : t.second) if (l.mine && l.number == number) l.state = state;
        std::erase_if(g_out, [&](const Out &o) { return o.p.number == number; });
    }
    bool befriend(uint64_t id, bool asked)
    {
        Person *f = of(g_friends, id); if (!f) { if (g_friends.size() >= 200u) return false; Person p; if (const Person *const a = of(g_around, id)) p = *a; p.id = id; g_friends.push_back(p); f = &g_friends.back(); }
        f->asked = asked; f->friendly = !asked; if (Person *const a = of(g_around, id)) { a->asked = asked; a->friendly = !asked; } g_changed = true; return true;
    }
    void note(const Address &from, const NoteP &p, double now)
    {
        if (p.from == g_me.id || (p.to != g_me.id && p.to != 0u)) return;
        if (p.to == 0u && nickOf(p.toNick, sizeof p.toNick) != g_self.nick) return; // by the name: somebody else's
        GotP g; g.h.kind = Got; g.from = g_me.id; g.to = p.from; g.number = p.number; g.state = 1;
        if (g_world) toPlace(&g, sizeof g); else sronline::send(from, &g, sizeof g);
        if (std::find(g_had.begin(), g_had.end(), std::make_pair(p.from, p.number)) != g_had.end()) return;
        g_had.push_back({p.from, p.number}); if (g_had.size() > 200u) g_had.pop_front();
        auto &often = g_often[p.from]; while (!often.empty() && now - often.front() > 6.0) often.pop_front(); if (often.size() >= 8u) return; often.push_back(now); // nobody floods another one
        if (isBlocked(p.from) || p.c.id != p.from) return;
        Event e; e.what = What(p.what); e.who = person(p.c, from); e.who.code = clean(p.code, 4); e.words = clean(p.words, 72); e.at = now;
        if (e.who.nick.empty()) return;
        const Person *const f = of(g_friends, p.from);
        switch (e.what)
        {
        case Say: if (e.words.empty()) return; { auto &t = g_talk[p.from]; t.push_back({false, e.words, 1, 0}); if (t.size() > 60u) t.erase(t.begin()); ++g_unread[p.from]; if (!of(g_around, p.from)) saw(e.who); } break;
        case Invite: if (!e.who.in() || !e.who.room) return; std::erase_if(g_events, [&](const Event &o) { return o.what == Invite && o.who.id == p.from; }); break;
        case Ask: if (f && !f->asked) { NoteP y; post(y, p.from, Yes); return; } if (f) { befriend(p.from, false); NoteP y; post(y, p.from, Yes); e.what = Yes; } break; // both asked: friends
        case Yes: if (!f || !f->asked) return; befriend(p.from, false); break;
        case No: if (e.words.empty()) { if (!f || !f->asked) return; std::erase_if(g_friends, [&](const Person &o) { return o.id == p.from; }); g_changed = true; if (Person *const a = of(g_around, p.from)) a->asked = false; } break;
        case Remove: if (f) { std::erase_if(g_friends, [&](const Person &o) { return o.id == p.from; }); g_changed = true; if (Person *const a = of(g_around, p.from)) a->friendly = a->asked = false; } return;
        default: return;
        }
        if (g_events.size() < 30u) g_events.push_back(e);
    }
    // The ranking of the world, and at its end whoever is online right now without a place in it.
    void everybody()
    {
        g_ranking = g_rankNew;
        for (const Person &p : g_around) if (!of(g_ranking, p.id)) { g_ranking.push_back(p); g_ranking.back().place = 0; }
        if (!of(g_ranking, g_me.id) && !g_me.nick.empty()) { g_ranking.push_back(g_me); g_ranking.back().place = 0; }
        std::stable_sort(g_ranking.begin(), g_ranking.end(), [](const Person &a, const Person &b) { return (a.place > 0) != (b.place > 0) ? a.place > 0 : a.place != b.place ? a.place < b.place : a.nick < b.nick; });
    }
    void sorted()
    {
        const auto order = [](const Person &a, const Person &b) { return a.friendly != b.friendly ? a.friendly : a.nick != b.nick ? a.nick < b.nick : a.id < b.id; };
        std::sort(g_around.begin(), g_around.end(), order);
        std::sort(g_friends.begin(), g_friends.end(), [](const Person &a, const Person &b) { return a.here() != b.here() ? a.here() : a.nick != b.nick ? a.nick < b.nick : a.id < b.id; });
        if (!g_world) // those whom this computer has seen
        {
            g_me.nick = g_self.nick; g_me.face = g_self.face; g_me.state = g_self.state; g_ranking = g_known; g_ranking.push_back(g_me);
            for (Person &p : g_ranking) if (const Person *const a = of(g_around, p.id)) { const uint32_t points = p.points; p = *a; p.points = std::max(p.points, points); }
            std::stable_sort(g_ranking.begin(), g_ranking.end(), [](const Person &a, const Person &b) { return a.points != b.points ? a.points > b.points : a.wins != b.wins ? a.wins > b.wins : a.nick < b.nick; });
            for (size_t i = 0; i < g_ranking.size(); ++i) { g_ranking[i].place = int(i) + 1; if (g_ranking[i].id == g_me.id) g_me.place = int(i) + 1; }
        }
        else { g_me.nick = g_self.nick; g_me.face = g_self.face; everybody(); }
    }
}

void profile(const std::filesystem::path &file)
{
    if (file == g_file) return;
    g_file = file; g_secret.clear(); g_friends.clear(); g_known.clear(); g_blocked.clear(); g_me = {};
    std::ifstream in(file); const auto parts = [](const std::string &v) { std::vector<std::string> o; size_t a = 0; for (size_t b; (b = v.find(';', a)) != std::string::npos; a = b + 1) o.push_back(v.substr(a, b - a)); o.push_back(v.substr(a)); return o; };
    const auto number = [](const std::string &v) { return uint32_t(std::strtoul(v.c_str(), nullptr, 10)); };
    for (std::string line; std::getline(in, line);)
    {
        const size_t at = line.find('='); if (at == std::string::npos) continue;
        const std::string name = line.substr(0, at), value = line.substr(at + 1); const auto p = parts(value);
        if (name == "Chave" && value.size() >= 32u) g_secret = value;
        else if (name == "Pontos" && p.size() >= 3u) { g_me.points = number(p[0]); g_me.wins = number(p[1]); g_me.races = number(p[2]); }
        else if (name == "Bloqueado") g_blocked.push_back(std::strtoull(value.c_str(), nullptr, 16));
        else if ((name == "Amigo" || name == "Pedido" || name == "Visto") && p.size() >= 3u)
        {
            Person o; o.id = std::strtoull(p[0].c_str(), nullptr, 16); o.nick = nickOf(p[1].c_str(), p[1].size()); o.face = int(number(p[2]) % 25u); if (!o.id || o.nick.empty()) continue;
            if (name == "Visto") { if (p.size() >= 6u) { o.points = number(p[3]); o.wins = number(p[4]); o.races = number(p[5]); } g_known.push_back(o); }
            else { o.asked = name == "Pedido"; o.friendly = !o.asked; g_friends.push_back(o); }
        }
    }
    if (g_secret.empty()) { char t[17]; for (int i = 0; i < 4; ++i) { std::snprintf(t, sizeof t, "%016llx", static_cast<unsigned long long>(luck()() ^ uint64_t(std::random_device{}()) << 17)); g_secret += t; } g_changed = true; }
    const Seal s = seal(g_secret.data(), g_secret.size(), "id", 2); std::memcpy(&g_me.id, s.data(), 8); g_me.id |= 1u; g_me.state = Menus;
    if (g_changed) keep();
}
void place(const std::string &address)
{
    if (address == g_placeName) return;
    g_placeName = address; g_placedAt = sronline::now(); g_known_ = false; g_world = false; g_askedPlace = -100.0; std::lock_guard<std::mutex> hold(g_routes); g_place = {};
}
static void lookFor(double now) // to find a name may take seconds, and the internet may come later
{
    if (g_placeName.empty() || now - g_askedPlace < 8.0) return;
    { std::lock_guard<std::mutex> hold(g_routes); if (g_place.port && (g_world || now - g_askedPlace < 60.0)) return; }
    g_askedPlace = now;
    std::thread([address = g_placeName]
    {
        const size_t at = address.rfind(':'); addrinfo want{}, *got = nullptr; want.ai_family = AF_INET; want.ai_socktype = SOCK_DGRAM;
        if (at == std::string::npos || getaddrinfo(address.substr(0, at).c_str(), address.substr(at + 1).c_str(), &want, &got) != 0 || !got) return;
        sockaddr_in a{}; std::memcpy(&a, got->ai_addr, sizeof a); freeaddrinfo(got);
        std::lock_guard<std::mutex> hold(g_routes); g_place = {a.sin_addr.s_addr, a.sin_port};
    }).detach();
}
bool waiting() { return !g_placeName.empty() && !g_world; }
void look(bool on) { if (on && !g_look) g_told = g_rankAt = 0.0; g_look = on; }
bool world() { return g_world; }
bool taken() { const bool t = g_taken; g_taken = false; return t; }
const Person &me() { return g_me; }
int online() { return g_world ? std::max(0, g_online - 1) : int(g_around.size()); }
const std::vector<Person> &around() { return g_around; }
const std::vector<Person> &friends() { return g_friends; }
const std::vector<Person> &ranking() { return g_ranking; }
const Person *find(uint64_t id) { if (const Person *const a = of(g_around, id)) return a; if (const Person *const f = of(g_friends, id)) return f; return of(g_ranking, id); }
std::vector<Line> &talk(uint64_t id) { return g_talk[id]; }
int unread(uint64_t id) { if (id) { const auto a = g_unread.find(id); return a == g_unread.end() ? 0 : a->second; } int n = 0; for (const auto &u : g_unread) n += u.second; return n; }
void read(uint64_t id) { g_unread.erase(id); }
void say(uint64_t id, const std::string &words)
{
    std::string w = clean(words.data(), words.size()); while (w.size() > 72u) { w.pop_back(); while (!w.empty() && (static_cast<unsigned char>(w.back()) & 0xC0u) == 0x80u) w.pop_back(); }
    if (w.empty() || id == g_me.id) return;
    NoteP p; put(p.words, w); post(p, id, Say); auto &t = g_talk[id]; t.push_back({true, w, 0, p.number}); if (t.size() > 60u) t.erase(t.begin());
}
void invite(uint64_t id) { NoteP p; put(p.code, g_self.code); post(p, id, Invite); }
void ask(uint64_t id) { if (id == g_me.id) return; if (const Person *const f = of(g_friends, id); f && !f->asked) return; if (befriend(id, true)) { NoteP p; post(p, id, Ask); } }
bool askNick(const std::string &nick)
{
    for (const Person &p : g_around) if (p.nick == nick) { ask(p.id); return true; }
    if (g_world) { NoteP p; put(p.toNick, nick); post(p, 0, Ask); return true; }
    return false;
}
void unfriend(uint64_t id) { std::erase_if(g_friends, [&](const Person &o) { return o.id == id; }); if (Person *const a = of(g_around, id)) a->friendly = a->asked = false; g_changed = true; NoteP p; post(p, id, Remove); }
void block(uint64_t id, bool on)
{
    std::erase(g_blocked, id); if (on) { g_blocked.push_back(id); g_unread.erase(id); std::erase_if(g_events, [&](const Event &e) { return e.who.id == id; }); if (of(g_friends, id)) unfriend(id); }
    if (Person *const a = of(g_around, id)) a->blocked = on; g_changed = true;
}
bool next(Event &e) { if (g_events.empty()) return false; e = g_events.front(); g_events.pop_front(); return true; }
void answer(const Event &e, bool yes)
{
    if (e.what == Ask) { if (yes) befriend(e.who.id, false); if (Person *const f = of(g_friends, e.who.id); yes && f && f->nick.empty()) { *f = e.who; f->friendly = true; f->asked = false; } NoteP p; post(p, e.who.id, yes ? Yes : No); }
    else if (e.what == Invite && !yes) { NoteP p; put(p.words, "convite"); post(p, e.who.id, No); }
}
void raced(uint32_t race, const std::vector<std::pair<std::string, int>> &places, int mine)
{
    static const uint32_t given[] = {14, 10, 7, 5, 4, 2, 1, 0}; static uint32_t last = 0;
    if (race == last || places.size() < 2u || mine < 0 || mine > 7) return;
    last = race;
    if (g_world) // the meeting place counts, when those who raced say the same
    {
        ResultP p; p.h.kind = Result; p.race = race; p.room = g_self.room; for (const auto &one : places) if (p.count < 8) { put(p.one[p.count].nick, one.first); p.one[p.count++].place = uint8_t(one.second); }
        for (int n = 0; n < 3; ++n) toPlace(&p, sizeof p);
    }
    else { g_me.points += given[mine]; g_me.wins += mine == 0; ++g_me.races; keep(); std::fprintf(stderr, "[people] place %d: %u points now\n", mine + 1, g_me.points); }
}

void tick(const Self &me, bool eager)
{
    const double now = sronline::now(); const bool other = me.state != g_self.state || me.room != g_self.room || me.people != g_self.people || me.open != g_self.open || me.free != g_self.free || me.nick != g_self.nick || me.face != g_self.face;
    g_self = me; if (g_me.id == 0u || me.nick.empty()) return;
    lookFor(now); srfar::tick(g_world || (!g_placeName.empty() && now - g_placedAt < 6.0) ? 0u : g_me.id, eager); // with a meeting place nobody needs to look around
    std::deque<Came> came_; { std::lock_guard<std::mutex> hold(g_lock); came_.swap(g_came); }
    Address place_; { std::lock_guard<std::mutex> hold(g_routes); place_ = g_place; }
    for (const Came &c : came_)
    {
        Head h; std::memcpy(&h, c.data, sizeof h); if (h.version != VERSION) continue;
        const auto as = [&](auto &p) { if (c.size != int(sizeof p)) return false; std::memcpy(&p, c.data, sizeof p); return true; };
        const bool official = place_.port && c.from == place_;
        switch (h.kind)
        {
        case Here: if (HereP p; as(p) && !g_world && p.c.id != g_me.id) { if (const auto w = g_where.find(p.c.id); w != g_where.end() && !(w->second == c.from) && srfar::mine(w->second.ip) && !srfar::mine(c.from.ip)) if (const Person *const a = of(g_around, p.c.id); a && now - a->seen < 3.0) break; /* heard on this net too: that way is the shorter one */ g_where[p.c.id] = c.from; if (p.want == 2u) { if (Person *const a = of(g_around, p.c.id); a && p.sent > 0.0 && now >= p.sent) { a->ping = int((now - p.sent) * 1000.0 + 0.5); if (Person *const f = of(g_friends, p.c.id)) f->ping = a->ping; } } else { saw(person(p.c, c.from)); if (p.want == 1u) { HereP b; b.h.kind = Here; fill(b.c); b.sent = p.sent; b.want = 2; sronline::send(c.from, &b, sizeof b); } } } break;
        case Away: if (AwayP p; as(p)) if (Person *const a = of(g_around, p.id)) a->seen = -100.0; break;
        case Note: if (NoteP p; as(p) && (official || !g_world)) note(p.c.kport || !official ? c.from : c.from, p, now); break;
        case Got: if (GotP p; as(p)) given(p.number, std::clamp<int>(p.state, 1, 3)); break;
        case Who: if (WhoP p; official && as(p)) { ProofP a; a.h.kind = Proof; a.id = g_me.id; const Seal key = seal(g_secret.data(), g_secret.size(), "key", 3), proof = seal(key.data(), key.size(), &p.nonce, 8); std::memcpy(a.key, key.data(), 32); std::memcpy(a.proof, proof.data(), 32); put(a.nick, g_self.nick); toPlace(&a, sizeof a); } break;
        case Taken: if (official) { g_taken = true; g_heard = now; } break;
        case Count: if (CountP p; official && as(p)) { if (!g_world) { g_world = true; g_around.clear(); std::fprintf(stderr, "[people] the meeting place knows me: number %u, %u online\n", p.number, p.online); } g_heard = now; g_online = int(p.online); g_me.place = int(p.place); g_me.points = p.points; g_me.wins = p.wins; g_me.races = p.races; g_me.ping = p.echo > 0.0 ? int((c.when - p.echo) * 1000.0 + 0.5) : -1; if (p.echo > 0.0) g_away = float((c.when - p.echo) * 1000.0); std::lock_guard<std::mutex> hold(g_routes); g_mine = p.number; g_known_ = true; } break;
        case People: if (PeopleP p; official && as(p)) for (int i = 0; i < std::min<int>(p.count, 8); ++i) { Person q = person(p.one[i].c, farOf(p.one[i].number)); q.place = int(p.one[i].place); saw(q); } break;
        case Rank: if (PeopleP p; official && as(p)) { for (int i = 0; i < std::min<int>(p.count, 8); ++i) { Person q = person(p.one[i].c, {}); q.place = int(p.one[i].place); if (!p.one[i].number) q.state = Gone; q.seen = now; if (Person *const a = of(g_rankNew, q.id)) *a = q; else g_rankNew.push_back(q); } std::erase_if(g_rankNew, [&](const Person &o) { return now - o.seen > 14.0; }); /* a part that got lost comes again with the next one: until then the old one stays */ everybody(); } break;
        default: break;
        }
    }
    if (g_world && now - g_heard > 9.0) { g_world = false; g_around.clear(); std::fprintf(stderr, "[people] the meeting place is silent\n"); }
    // I am here.
    if (now - g_told > (g_world ? 3.0 : 1.4) || (other && now - g_told > 0.15) || g_told == 0.0)
    {
        g_told = now; HereP p; p.h.kind = Here; fill(p.c); p.sent = now; p.want = g_look;
        if (place_.port) { char name[256]; if (static uint32_t lan = 0; true) { if (!lan && gethostname(name, sizeof name) == 0) if (addrinfo want{0, AF_INET}, *got = nullptr; getaddrinfo(name, nullptr, &want, &got) == 0 && got) { lan = reinterpret_cast<sockaddr_in *>(got->ai_addr)->sin_addr.s_addr; freeaddrinfo(got); } p.lan = sronline::local() ? htonl(INADDR_LOOPBACK) : lan; } p.lanPort = sronline::port(); toPlace(&p, sizeof p); }
        if (!g_world) everywhere(&p, sizeof p);
    }
    if (g_world && g_look && now - g_rankAt > 4.0) { g_rankAt = now; Head h; h.kind = RankAsk; toPlace(&h, sizeof h); }
    for (Person &p : g_friends) if (!of(g_around, p.id)) p.state = Gone; else if (now - of(g_around, p.id)->seen > 8.0) p.state = Gone;
    std::erase_if(g_around, [&](const Person &p) { return now - p.seen > (g_world ? 14.0 : 5.0); });
    // What was said goes out again until it has come.
    for (Out &o : g_out) if (now - o.last > 0.6) { o.last = now; send(o.p); }
    for (size_t i = 0; i < g_out.size();) if (now - g_out[i].first > 6.0) given(g_out[i].p.number, 3); else ++i;
    // The straight way to those of the meeting place.
    {
        std::lock_guard<std::mutex> hold(g_routes); KnockP k; k.h.kind = Knock; k.number = g_mine;
        for (Route &r : g_route)
        {
            const bool open = now - r.heard < 6.0;
            if (now - r.knocked < (open ? 1.5 : 0.2) || (!open && now - r.begun > 3.0)) continue;
            r.knocked = now; if (open) sronline::send(r.direct, &k, sizeof k); else for (const Address &a : r.maybe) if (a.port) sronline::send(a, &k, sizeof k);
        }
    }
    sorted(); if (g_changed) keep();
}

void everywhere(const void *data, size_t size)
{
    bool place_; { std::lock_guard<std::mutex> hold(g_routes); place_ = g_known_; }
    if (place_ && g_world) { carry(farOf(0), data, size); return; }
    srfar::everywhere(data, size);
    static const bool noLan = std::getenv("SR_NOLAN") != nullptr; if (noLan) return; // tests
    for (int i = 0; i < sronline::kPorts; ++i)
    {
        const uint16_t port = htons(uint16_t(sronline::kFirstPort + i));
        sronline::send({htonl(INADDR_LOOPBACK), port}, data, size);
        if (!sronline::local()) sronline::send({htonl(INADDR_BROADCAST), port}, data, size);
    }
}
// To somebody of the meeting place: straight, when the two have found each other, or through it.
void carry(const Address &to, const void *data, size_t size, bool both)
{
    char all[1400]; if (size + sizeof(CarriedP) > sizeof all) return;
    CarriedP p; p.h.kind = Carried; p.number = numberOf(to.ip); Address at;
    {
        std::lock_guard<std::mutex> hold(g_routes); at = g_place;
        for (const Route &r : g_route) if (r.number == p.number && sronline::now() - r.heard < 5.0) { sronline::send(r.direct, data, size); if (both) break; return; }
    }
    if (!at.port) return;
    std::memcpy(all, &p, sizeof p); std::memcpy(all + sizeof p, data, size); sronline::send(at, all, sizeof p + size);
}
bool straight(const Address &to)
{
    if (!beyond(to.ip)) return true;
    std::lock_guard<std::mutex> hold(g_routes);
    for (const Route &r : g_route) if (r.number == numberOf(to.ip) && sronline::now() - r.heard < 5.0) return true;
    return false;
}
std::string way(const Address &to)
{
    if (!beyond(to.ip)) return "at its own address";
    char t[120]; const float away = g_away; std::lock_guard<std::mutex> hold(g_routes);
    for (const Route &r : g_route) if (r.number == numberOf(to.ip) && sronline::now() - r.heard < 5.0) { std::snprintf(t, sizeof t, "straight, %.0f ms (the meeting place is %.0f ms away)", r.trip * 1000.0, away); return t; }
    std::snprintf(t, sizeof t, "through the meeting place, which is %.0f ms away", away); return t;
}
int came(Address &from, char *data, int size)
{
    if (size < 8) return 0;
    const bool mine = std::memcmp(data, "SRPL", 4) == 0;
    if (!mine)
    {
        static const bool deaf = std::getenv("SR_DEAF") != nullptr; if (deaf && std::memcmp(data, "SRLB", 4) != 0) return 0; // tests: nothing of the race arrives by the straight way
        std::lock_guard<std::mutex> hold(g_routes);
        // The newest first: who closed the game and came back has another number at the same address.
        for (size_t i = g_route.size(); i-- > 0;) if (Route &r = g_route[i]; r.direct == from && r.direct.port) { r.heard = sronline::now(); from = farOf(r.number); return size; }
        // Two ways may lead to the same person, and each side may have settled on another one: it is that person all the same.
        for (size_t i = g_route.size(); i-- > 0;) if (const Route &r = g_route[i]; from.port && (r.maybe[0] == from || r.maybe[1] == from)) { from = farOf(r.number); return size; }
        return size;
    }
    const uint8_t kind = uint8_t(data[5]); static const bool noDirect = std::getenv("SR_NODIRECT") != nullptr; // tests
    if (kind == Carried)
    {
        CarriedP p; { std::lock_guard<std::mutex> hold(g_routes); if (size < int(sizeof p) + 8 || !(from == g_place)) return 0; }
        std::memcpy(&p, data, sizeof p); size -= int(sizeof p); std::memmove(data, data + sizeof p, size_t(size));
        if (std::memcmp(data, "SRPL", 4) == 0) return 0;
        from = farOf(p.number); return size;
    }
    if (kind == Meet && size == int(sizeof(MeetP)))
    {
        MeetP p; std::memcpy(&p, data, sizeof p); std::lock_guard<std::mutex> hold(g_routes);
        if (!(from == g_place) || noDirect) return 0;
        Route *r = nullptr; for (Route &o : g_route) if (o.number == p.number) r = &o;
        std::erase_if(g_route, [&](const Route &o) { return o.number != p.number && o.direct.port && (o.direct == Address{p.ip, p.port} || o.maybe[0] == Address{p.ip, p.port}); }); // the same place under an old number
        r = nullptr; for (Route &o : g_route) if (o.number == p.number) r = &o;
        if (!r) { if (g_route.size() > 60u) g_route.erase(g_route.begin()); g_route.push_back({}); r = &g_route.back(); r->number = p.number; }
        r->maybe[0] = {p.ip, p.port}; r->maybe[1] = {p.lan, p.lanPort}; r->begun = sronline::now(); r->knocked = 0.0; return 0;
    }
    if ((kind == Knock || kind == KnockBack) && size == int(sizeof(KnockP)))
    {
        KnockP p; std::memcpy(&p, data, sizeof p); std::lock_guard<std::mutex> hold(g_routes);
        for (Route &r : g_route)
            if (r.number == p.number)
            {
                if (kind == KnockBack && (r.maybe[0] == from || r.maybe[1] == from || r.direct == from)) { if (sronline::now() - r.heard > 6.0) std::fprintf(stderr, "[people] straight to number %u\n", r.number); r.direct = from; r.heard = sronline::now(); if (r.knocked > 0.0) { const double t = r.heard - r.knocked; r.trip = r.trip < 0.0 ? t : r.trip * 0.7 + t * 0.3; } }
                if (kind == Knock) { KnockP b; b.h.kind = KnockBack; b.number = g_mine; sronline::send(from, &b, sizeof b); if (!(r.maybe[0] == from) && !(r.maybe[1] == from) && !(r.direct == from)) r.maybe[1] = from; }
            }
        return 0;
    }
    std::lock_guard<std::mutex> hold(g_lock);
    if (g_came.size() < 400u && size <= int(sizeof(Came::data))) { g_came.push_back({from, size, {}, sronline::now()}); std::memcpy(g_came.back().data, data, size_t(size)); }
    return 0;
}
}
