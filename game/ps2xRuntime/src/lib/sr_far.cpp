#include "sr_far.h"
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <mutex>
#include <random>
#include <string_view>
#include <thread>
#include <vector>

namespace srfar
{
namespace
{
    using sronline::Address;
    using Id = std::array<uint8_t, 20>;
    // The page of the book where the players of this game write: sha1("speed-racer-pc online 1").
    constexpr Id kPage = {0x95, 0xC7, 0x39, 0xBC, 0xD7, 0x8F, 0x05, 0x03, 0xDE, 0x3D, 0x2C, 0x4E, 0xD9, 0x56, 0x0B, 0x1C, 0xC8, 0x70, 0x54, 0xF3};
    enum Kind : uint8_t { Hello = 32, HelloBack, Others, Link, Relay, Pass, Passed };
#pragma pack(push, 1)
    struct Head { char magic[4] = {'S', 'R', 'P', 'L'}; uint8_t version = 1, kind = 0; uint16_t none = 0; };
    struct HelloP { Head h; uint64_t id = 0; };
    struct OthersP { Head h; uint8_t count = 0; struct One { uint32_t ip = 0; uint16_t port = 0; } one[12]; };
    struct LinkP { Head h; uint64_t room = 0; uint8_t seat = 0, hears = 0; };              // hears: whom of the room I hear without help
    struct PassP { Head h; uint32_t ip = 0; uint16_t port = 0; };                          // Pass: give what follows to this one; Passed: it comes from this one
    struct RelayP { Head h; uint64_t room = 0; uint8_t from = 0, to = 0; };                // what follows is for the seat "to"
#pragma pack(pop)

    std::mutex g_lock; // all that is below
    bool g_allowed = false; uint64_t g_me = 0;
    std::mt19937_64 &luck() { static std::mt19937_64 dice{(uint64_t(std::random_device{}()) << 32) ^ std::random_device{}()}; return dice; }
    const char *tests() { static const char *const at = std::getenv("SR_DHT"); return at; }             // tests: another address book, "ip:port"
    bool on() { return g_allowed && (!sronline::local() || tests()); }
    bool own(uint32_t ip) { const uint32_t a = ntohl(ip); return a >> 24 == 10u || a >> 24 == 127u || a >> 20 == 0xAC1u || a >> 16 == 0xC0A8u || a >> 16 == 0xA9FEu || a >> 22 == (100u << 2 | 1u); }
    bool good(const Address &a) { const uint32_t t = ntohl(a.ip) >> 24; return ntohs(a.port) >= 1024u && t != 0u && t < 224u && !own(a.ip); }

    // --- the computers of other players
    struct Peer { Address at; double learned = 0.0, listed = 0.0, heard = -100.0, knocked = -100.0; bool me = false; uint64_t id = 0; Address teller, by; double passed = -100.0, asked = -100.0; // teller: who told me of it; by: who carries for us, when the two houses do not let each other in
        bool open(double now) const { return !me && now - heard < 9.0; } bool carried(double now) const { return !me && !open(now) && now - passed < 9.0; } };
    std::vector<Peer> g_peers; double g_told = 0.0;
    Peer *peer(const Address &at) { for (Peer &p : g_peers) if (p.at == at) return &p; return nullptr; }
    Peer *learn(const Address &at, double now)
    {
        if (!good(at)) return nullptr;
        if (Peer *const p = peer(at)) { p->listed = now; return p; }
        if (g_peers.size() >= 120u)
        {
            const auto old = std::min_element(g_peers.begin(), g_peers.end(), [&](const Peer &a, const Peer &b) { return std::max(a.heard, a.learned) < std::max(b.heard, b.learned); });
            if (old->open(now)) return nullptr;
            g_peers.erase(old);
        }
        g_peers.push_back({at, now, now}); return &g_peers.back();
    }

    bool pass(const Address &by, Kind kind, const Address &one, const void *data, size_t size)
    {
        char all[1450]; PassP p; p.h.kind = kind; p.ip = one.ip; p.port = one.port; if (size + sizeof p > sizeof all) return false;
        std::memcpy(all, &p, sizeof p); std::memcpy(all + sizeof p, data, size); sronline::straight(by, all, size + sizeof p); return true;
    }
    bool reach(const Peer &p, double now, const void *data, size_t size) { if (p.carried(now)) return pass(p.by, Pass, p.at, data, size); sronline::straight(p.at, data, size); return true; }
    bool twice(const Peer &p, double now) { if (p.id) for (const Peer &q : g_peers) if (&q != &p && q.id == p.id && (q.open(now) || (q.carried(now) && &q < &p))) return true; return false; } // the same computer, by a better way
    double g_strength = 800.0, g_filled = 0.0; // what I carry for others, packets a second in all

    // --- the room
    struct Way { Address at; double heard = -100.0; bool hears = false; bool good(double now) const { return hears && now - heard < 3.5; } };
    uint64_t g_room = 0; int g_seat = -1, g_keeper = -1; bool g_host = false; std::array<Address, 8> g_seats{}; Way g_ways[8]; double g_linked = 0.0;

    // --- the address book
    struct Node { Id id{}; bool named = false; Address at; int state = 0; double asked = 0.0; std::string token; }; // state: 0 new, 1 asked, 2 answered, 3 silent
    std::vector<Node> g_nodes; std::vector<Address> g_known, g_doors; std::filesystem::path g_file;
    Id g_id{}; bool g_searching = false, g_asking = false, g_short = false; double g_whole = 0.0; // short: only the nearest places are asked again
    std::vector<Node> g_near; double g_began = 0.0, g_next = 0.0; int g_sent = 0, g_answers = 0, g_silent = 0, g_searches = 0; double g_answered = -100.0;
    std::vector<Address> g_seen; // my own address, as different places of the book see it
    struct Came { Address from; std::string data; }; std::deque<Came> g_in;

    Id apart(const Id &a) { Id o; for (size_t i = 0; i < 20; ++i) o[i] = uint8_t(a[i] ^ kPage[i]); return o; }
    bool closer(const Node &a, const Node &b) { return a.named != b.named ? a.named : apart(a.id) < apart(b.id); }

    // What the book writes: numbers i4e, texts 3:abc, lists l...e, tables d...e.
    struct Reader
    {
        std::string_view all; size_t at = 0; bool bad = false;
        bool more() { if (at >= all.size()) bad = true; return !bad && all[at] != 'e'; }
        std::string_view word()
        {
            size_t n = 0, d = 0;
            while (at < all.size() && all[at] >= '0' && all[at] <= '9' && d < 6u) { n = n * 10 + size_t(all[at++] - '0'); ++d; }
            if (!d || at >= all.size() || all[at] != ':' || n > all.size() - at - 1) { bad = true; return {}; }
            const std::string_view t = all.substr(at + 1, n); at += 1 + n; return t;
        }
        void skip(int deep = 0)
        {
            if (bad || at >= all.size() || deep > 6) { bad = true; return; }
            const char c = all[at];
            if (c == 'i') { const size_t e = all.find('e', at); if (e == std::string_view::npos) bad = true; else at = e + 1; }
            else if (c == 'l' || c == 'd') { ++at; while (more()) { if (c == 'd') word(); skip(deep + 1); } ++at; }
            else word();
        }
    };
    Address address(const char *t) { Address a; std::memcpy(&a.ip, t, 4); std::memcpy(&a.port, t + 4, 2); return a; }
    std::string wordOf(const void *t, size_t n) { return std::to_string(n) + ":" + std::string(static_cast<const char *>(t), n); }

    void put(const Address &at, const Id *id)
    {
        if (!good(at) || g_nodes.size() > 400u) return;
        for (Node &n : g_nodes) if (n.at == at || (id && n.named && n.id == *id)) return;
        Node n; n.at = at; if (id) { n.id = *id; n.named = true; } g_nodes.push_back(n);
    }
    void doors() // the names take seconds
    {
        if (g_asking) return;
        g_asking = true;
        std::thread([]
        {
            std::vector<Address> got; std::vector<std::pair<std::string, std::string>> names;
            if (const char *const at = tests()) { const std::string t = at; const size_t c = t.rfind(':'); names.push_back({t.substr(0, c), t.substr(c + 1)}); }
            else names = {{"router.bittorrent.com", "6881"}, {"dht.transmissionbt.com", "6881"}, {"router.utorrent.com", "6881"}, {"dht.libtorrent.org", "25401"}};
            for (const auto &n : names)
            {
                addrinfo want{}, *all = nullptr; want.ai_family = AF_INET; want.ai_socktype = SOCK_DGRAM;
                if (getaddrinfo(n.first.c_str(), n.second.c_str(), &want, &all) != 0) continue;
                for (addrinfo *a = all; a; a = a->ai_next) { sockaddr_in s{}; std::memcpy(&s, a->ai_addr, sizeof s); got.push_back({s.sin_addr.s_addr, s.sin_port}); }
                freeaddrinfo(all);
            }
            std::lock_guard<std::mutex> hold(g_lock); g_doors = got; g_asking = false; if (g_searching) for (const Address &a : got) put(a, nullptr);
        }).detach();
    }
    void ask(size_t k, double now)
    {
        Node &n = g_nodes[k]; n.state = 1; n.asked = now; ++g_sent;
        const char t[4] = {'s', 'r', char(k & 0xFF), char(k >> 8)};
        const std::string q = "d1:ad2:id" + wordOf(g_id.data(), 20) + "9:info_hash" + wordOf(kPage.data(), 20) + "e1:q9:get_peers2:roi1e1:t" + wordOf(t, 4) + "1:y1:qe"; // ro: only a visitor, nobody needs to write me down
        sronline::straight(n.at, q.data(), q.size());
    }
    void write(const Node &n) // my note; the place takes the address from which it comes
    {
        const std::string q = "d1:ad2:id" + wordOf(g_id.data(), 20) + "12:implied_porti1e9:info_hash" + wordOf(kPage.data(), 20) + "4:porti" + std::to_string(ntohs(sronline::port())) + "e5:token" + wordOf(n.token.data(), n.token.size()) + "e1:q13:announce_peer2:roi1e1:t4:srok1:y1:qe";
        sronline::straight(n.at, q.data(), q.size());
    }
    void answer(const Came &c, double now)
    {
        Reader r{c.data}; if (c.data.empty() || c.data[0] != 'd') return;
        std::string_view t, y, nodes, token, id, seen; std::vector<Address> notes; r.at = 1;
        while (r.more())
        {
            const std::string_view key = r.word(); if (r.bad) return;
            if (key == "t") t = r.word(); else if (key == "y") y = r.word(); else if (key == "ip") seen = r.word();
            else if (key == "r" && r.at < r.all.size() && r.all[r.at] == 'd')
            {
                ++r.at;
                while (r.more())
                {
                    const std::string_view in = r.word(); if (r.bad) return;
                    if (in == "id") id = r.word(); else if (in == "nodes") nodes = r.word(); else if (in == "token") token = r.word();
                    else if (in == "values" && r.at < r.all.size() && r.all[r.at] == 'l') { ++r.at; while (r.more()) { const std::string_view v = r.word(); if (r.bad) return; if (v.size() == 6u && notes.size() < 200u) notes.push_back(address(v.data())); } ++r.at; }
                    else r.skip();
                }
                ++r.at;
            }
            else r.skip();
            if (r.bad) return;
        }
        if (r.bad || t.size() != 4u || t[0] != 's' || t[1] != 'r') return;
        const size_t k = size_t(uint8_t(t[2])) | size_t(uint8_t(t[3])) << 8;
        if (y != "r" || k >= g_nodes.size() || !(g_nodes[k].at == c.from) || g_nodes[k].state == 2 || id.size() != 20u) return; // only who was asked
        Node &n = g_nodes[k]; n.state = 2; std::memcpy(n.id.data(), id.data(), 20); n.named = true; if (token.size() <= 64u) n.token = token;
        ++g_answers; if (g_short) nodes = {}; g_answered = now;
        if (seen.size() == 6u) { const Address a = address(seen.data()); if (g_seen.size() >= 12u) g_seen.erase(g_seen.begin()); g_seen.push_back(a); }
        const size_t had = g_peers.size(); for (const Address &a : notes) learn(a, now);
        if (g_peers.size() > had) std::fprintf(stderr, "[far] %zu new in the book\n", g_peers.size() - had);
        for (size_t i = 0; i + 26u <= nodes.size() && i < 26u * 16u; i += 26u) { Id o; std::memcpy(o.data(), nodes.data() + i, 20); put(address(nodes.data() + i + 20), &o); }
    }
    void remember()
    {
        if (g_file.empty() || tests()) return;
        std::ofstream out(g_file, std::ios::binary | std::ios::trunc);
        for (const Address &a : g_known) { out.write(reinterpret_cast<const char *>(&a.ip), 4); out.write(reinterpret_cast<const char *>(&a.port), 2); }
    }
    void begin(double now)
    {
        g_nodes.clear(); g_searching = true; g_began = now; g_sent = g_answers = 0;
        g_short = g_near.size() >= 5u && g_searches >= 3 && now - g_whole < 170.0;
        if (g_short) { for (Node n : g_near) { n.state = 0; n.token.clear(); g_nodes.push_back(n); } return; }
        g_whole = now; g_seen.clear();
        if (g_doors.empty() || g_silent) doors();
        for (const Address &a : g_known) put(a, nullptr);
        for (const Address &a : g_doors) put(a, nullptr);
    }
    void search(double now, bool eager)
    {
        for (const Came &c : g_in) answer(c, now);
        g_in.clear();
        if (!g_searching) { if (now >= g_next) begin(now); return; }
        int out = 0; for (Node &n : g_nodes) { if (n.state == 1 && now - n.asked > 1.6) n.state = 3; out += n.state == 1; }
        std::vector<size_t> order(g_nodes.size()); for (size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::sort(order.begin(), order.end(), [](size_t a, size_t b) { return closer(g_nodes[a], g_nodes[b]); });
        // The eight nearest that live are where the notes are: until all of them have answered, the next one is asked.
        int nearest = 0; bool left = false;
        for (const size_t k : order)
        {
            const int s = g_nodes[k].state; if (s == 3) continue;
            if (s == 0) { left = true; if (out < 10 && g_sent < 220) { ask(k, now); ++out; } }
            else if (s == 1) left = true;
            if (g_nodes[k].named && ++nearest >= 8) break;
        }
        const bool ended = !left && !g_asking && !g_nodes.empty();
        if (!ended && now - g_began < 14.0) return;
        g_searching = false; g_next = now + (eager ? 8.0 : 40.0);
        if (g_short) { if (g_answers < 4) { g_near.clear(); g_next = now + 1.0; } return; }
        ++g_searches; g_near.clear(); int wrote = 0; std::vector<Address> live;
        for (const size_t k : order) if (g_nodes[k].state == 2) { if (wrote < 8 && !g_nodes[k].token.empty()) { write(g_nodes[k]); g_near.push_back(g_nodes[k]); ++wrote; } if (live.size() < 60u) live.push_back(g_nodes[k].at); }
        if (g_answers) { g_silent = 0; g_known = live; remember(); } else { ++g_silent; if (g_silent > 2) g_known.clear(); }
        if (!g_answers) g_next = now + 6.0; else if (g_searches < 3) g_next = now + 5.0;
        int ways = 0; for (const Address &a : g_seen) ways += !(a == g_seen[0]);
        if (g_searches < 4 || !g_answers) std::fprintf(stderr, "[far] search %d: %d asked, %d answered, %d notes left, %.1f s; my door %s\n", g_searches, g_sent, g_answers, wrote, now - g_began, g_seen.size() < 3u ? "not known" : ways ? "changes" : "stays");
    }
}

bool mine(uint32_t ip) { return own(ip); }
void allow(bool yes) { std::lock_guard<std::mutex> hold(g_lock); if (g_allowed == yes) return; g_allowed = yes; g_peers.clear(); g_nodes.clear(); g_searching = false; g_next = 0.0; g_searches = 0; g_silent = 0; g_answered = -100.0; g_near.clear(); g_seen.clear(); }
void book(const std::filesystem::path &file)
{
    std::lock_guard<std::mutex> hold(g_lock); if (file == g_file) return;
    g_file = file; g_known.clear(); std::ifstream in(file, std::ios::binary); char t[6]; while (g_known.size() < 60u && in.read(t, 6)) g_known.push_back(address(t));
}
Net net()
{
    std::lock_guard<std::mutex> hold(g_lock);
    if (!on()) return Net::Off;
    if (!g_searches && !g_answers) return Net::Starting;
    if (g_silent) return Net::Silent;
    int other = 0; for (const Address &a : g_seen) other += !(a == g_seen[0]);
    return g_seen.size() >= 3u && other ? Net::Hard : Net::Open;
}
bool young()
{
    std::lock_guard<std::mutex> hold(g_lock); if (!on()) return false;
    const double now = sronline::now(); if (g_searches < 2) return true;
    for (const Peer &p : g_peers) if (!p.me && !p.open(now) && now - p.learned < 12.0) return true;
    return false;
}
int found() { std::lock_guard<std::mutex> hold(g_lock); const double now = sronline::now(); int n = 0; for (const Peer &p : g_peers) n += p.open(now); return n; }
void meet(const Address &at) { std::lock_guard<std::mutex> hold(g_lock); if (on()) learn(at, sronline::now()); }

void tick(uint64_t me, bool eager)
{
    std::lock_guard<std::mutex> hold(g_lock); g_me = me; const double now = sronline::now();
    if (on() && me)
    {
        if (g_id == Id{}) for (uint8_t &b : g_id) b = uint8_t(luck()());
        search(now, eager);
        // To those who were found: both knock at the same time, and the two houses let the answers in.
        HelloP h; h.h.kind = Hello; h.id = me; bool fresh = false;
        for (Peer &p : g_peers)
        {
            if (!p.me && !p.open(now) && std::find(g_seen.begin(), g_seen.end(), p.at) != g_seen.end()) p.me = true; // my own door, as the book sees it
            if (p.me || now - p.knocked < (p.open(now) ? 3.0 : now - p.learned < 14.0 ? 0.4 : 4.0) || (!p.open(now) && now - p.listed > 200.0)) continue;
            p.knocked = now; sronline::straight(p.at, &h, sizeof h);
        }
        // The two houses do not let each other in: the one who told me of it may carry.
        for (Peer &p : g_peers)
        {
            if (p.me || p.open(now) || now - p.learned < 3.0 || now - p.asked < 2.5 || twice(p, now)) continue;
            const Peer *by = peer(p.by); if (!by || !by->open(now)) by = peer(p.teller); if (!by || !by->open(now)) continue;
            p.asked = now; pass(by->at, Pass, p.at, &h, sizeof h);
        }
        std::erase_if(g_peers, [&](const Peer &p) { return !p.open(now) && now - p.listed > 400.0; });
        static size_t before = 0, helped = 0; size_t open = 0, carried = 0; for (const Peer &p : g_peers) { open += p.open(now); carried += p.carried(now) && !twice(p, now); }
        if (carried != helped) { helped = carried; std::fprintf(stderr, "[far] %zu players only through another\n", carried); }
        if (open != before) { fresh = open > before; before = open; std::fprintf(stderr, "[far] %zu players answer\n", open); }
        // Who has found two of them tells each about the other.
        if (open > 1u && (fresh || now - g_told > 6.0))
        {
            g_told = now; OthersP o; o.h.kind = Others; std::vector<const Peer *> all; for (const Peer &p : g_peers) if (p.open(now) && good(p.at)) all.push_back(&p);
            std::sort(all.begin(), all.end(), [](const Peer *a, const Peer *b) { return a->learned > b->learned; });
            for (const Peer *const p : all) { o.count = 0; for (const Peer *const q : all) if (q != p && o.count < 12) o.one[o.count++] = {q->at.ip, q->at.port}; sronline::straight(p->at, &o, sizeof o); }
        }
    }
    // In a room: is there a straight way to each of the others?
    if (g_room && !g_host && g_seat >= 0 && now - g_linked > 0.6)
    {
        g_linked = now; LinkP l; l.h.kind = Link; l.room = g_room; l.seat = uint8_t(g_seat); bool all = true;
        for (int k = 0; k < 8; ++k) if (now - g_ways[k].heard < 3.5) l.hears |= uint8_t(1u << k);
        for (int k = 0; k < 8; ++k)
        {
            if (k == g_seat || k == g_keeper || !g_seats[size_t(k)].port || (ntohl(g_seats[size_t(k)].ip) >> 24) >= 224u) continue; // those are carried by the meeting place
            const bool ok = g_ways[k].good(now); all = all && ok; sronline::straight(ok ? g_ways[k].at : g_seats[size_t(k)], &l, sizeof l);
        }
        if (!all)
        {
            for (const Peer &p : g_peers) if (p.open(now)) sronline::straight(p.at, &l, sizeof l);
            if (!sronline::local()) for (int i = 0; i < sronline::kPorts; ++i) sronline::straight({htonl(INADDR_BROADCAST), htons(uint16_t(sronline::kFirstPort + i))}, &l, sizeof l);
        }
    }
}

void everywhere(const void *data, size_t size)
{
    std::lock_guard<std::mutex> hold(g_lock); const double now = sronline::now();
    if (on()) for (const Peer &p : g_peers) if (p.open(now) || (p.carried(now) && !twice(p, now))) reach(p, now, data, size);
}
void room(uint64_t id, int me, bool host, int keeper, const std::array<Address, 8> &seats)
{
    std::lock_guard<std::mutex> hold(g_lock);
    if (id != g_room) for (Way &w : g_ways) w = {};
    for (size_t k = 0; k < 8; ++k) if (!(seats[k] == g_seats[k])) g_ways[k] = {};
    g_room = id; g_seat = me; g_host = host; g_keeper = keeper; g_seats = seats;
}
bool way(const Address &to, const void *data, size_t size)
{
    std::lock_guard<std::mutex> hold(g_lock);
    const auto carried = [&] { const double now = sronline::now(); const Peer *const p = peer(to); return p && p->carried(now) && pass(p->by, Pass, to, data, size); };
    if (!g_room || g_host || g_seat < 0 || g_keeper < 0 || g_keeper > 7) return carried();
    const Address &keeper = g_seats[size_t(g_keeper)];
    if (to == keeper) { const Way &w = g_ways[g_keeper]; if (!w.at.port || w.at == to || sronline::now() - w.heard > 60.0) return carried(); sronline::straight(w.at, data, size); return true; } // it was one of us before it kept the room
    for (int k = 0; k < 8; ++k)
    {
        if (k == g_seat || !g_seats[size_t(k)].port || !(g_seats[size_t(k)] == to)) continue;
        if (g_ways[k].good(sronline::now())) { sronline::straight(g_ways[k].at, data, size); return true; }
        char all[1400]; RelayP p; p.h.kind = Relay; p.room = g_room; p.from = uint8_t(g_seat); p.to = uint8_t(k); if (!keeper.port || size + sizeof p > sizeof all) return false;
        std::memcpy(all, &p, sizeof p); std::memcpy(all + sizeof p, data, size); if (const Peer *const q = peer(keeper)) reach(*q, sronline::now(), all, size + sizeof p); else sronline::straight(keeper, all, size + sizeof p); return true;
    }
    return carried();
}
int came(Address &from, char *data, int size)
{
    if (size < 8) return 0;
    std::lock_guard<std::mutex> hold(g_lock); const double now = sronline::now(); bool passed = false;
    if (size >= int(sizeof(PassP)) && std::memcmp(data, "SRPL", 4) == 0 && data[4] == 1 && (uint8_t(data[5]) == Pass || uint8_t(data[5]) == Passed))
    {
        PassP p; std::memcpy(&p, data, sizeof p); Peer *const by = peer(from); if (!on() || !by || !by->open(now)) return 0;
        by->heard = now; const Address one{p.ip, p.port}; data += sizeof p; size -= int(sizeof p);
        if (p.h.kind == Pass) // from one neighbour to another, never further, and only so much
        {
            g_strength = std::min(800.0, g_strength + (now - g_filled) * 800.0); g_filled = now;
            if (const Peer *const to = peer(one); to && to != by && to->open(now) && size >= 8 && g_strength >= 1.0) { g_strength -= 1.0; pass(to->at, Passed, by->at, data, size_t(size)); }
            return 0;
        }
        if (size < 8 || data[0] == 'd' || !good(one)) return 0;
        Peer *const q = learn(one, now); if (!q) return 0;
        if (q->open(now)) { /* the straight way is there already */ } else { q->by = from; q->passed = now; }
        from = one; std::memmove(data - sizeof p, data, size_t(size)); data -= sizeof p; passed = true;
        if (std::memcmp(data, "SRPL", 4) == 0 && (uint8_t(data[5]) == Pass || uint8_t(data[5]) == Passed)) return 0;
    }
    if (data[0] == 'd') { if (on() && g_searching && g_in.size() < 200u) g_in.push_back({from, std::string(data, size_t(size))}); return 0; }
    Peer *const known = peer(from); if (known && !passed) known->heard = now;
    const bool ours = std::memcmp(data, "SRPL", 4) == 0;
    if (!ours || uint8_t(data[5]) < Hello)
    {
        if (!ours && g_room && !g_host) for (int k = 0; k < 8; ++k) if (k != g_seat && g_seats[size_t(k)].port && g_ways[k].at == from && now - g_ways[k].heard < 5.0) { from = g_seats[size_t(k)]; break; }
        return size;
    }
    if (data[4] != 1) return 0;
    switch (uint8_t(data[5]))
    {
    case Hello: case HelloBack:
        if (HelloP p; size == int(sizeof p) && on())
        {
            std::memcpy(&p, data, sizeof p); Peer *const q = known ? known : learn(from, now); if (!q) return 0;
            if (p.id == g_me) { q->me = true; return 0; }
            q->me = false; q->id = p.id; q->listed = now; if (!passed) q->heard = now; if (p.h.kind == Hello) { HelloP b; b.h.kind = HelloBack; b.id = g_me; if (passed) pass(q->by, Pass, from, &b, sizeof b); else sronline::straight(from, &b, sizeof b); }
        }
        break;
    case Others:
        if (OthersP p; size == int(sizeof p) && on() && known) { std::memcpy(&p, data, sizeof p); for (int i = 0; i < std::min<int>(p.count, 12); ++i) if (Peer *const q = learn({p.one[i].ip, p.one[i].port}, now)) q->teller = from; }
        break;
    case Link:
        if (LinkP p; size == int(sizeof p) && g_room && !g_host)
        {
            std::memcpy(&p, data, sizeof p); if (p.room != g_room || p.seat > 7u || int(p.seat) == g_seat || !g_seats[p.seat].port) return 0;
            static const bool blind = std::getenv("SR_NODIRECT") != nullptr; if (blind) return 0; // tests
            Way &w = g_ways[p.seat]; const bool was = w.good(now);
            if (!(w.at == from) && now - w.heard < 3.0 && (own(w.at.ip) || !own(from.ip))) return 0; // the nearer way stays
            w.at = from; w.heard = now; w.hears = (p.hears >> g_seat) & 1u; if (!was && w.good(now)) std::fprintf(stderr, "[far] straight to seat %d\n", int(p.seat));
        }
        break;
    case Relay:
        if (RelayP p; size >= int(sizeof p) + 8 && g_room)
        {
            std::memcpy(&p, data, sizeof p); if (p.room != g_room || p.from > 7u || p.to > 7u) return 0;
            if (g_host) { if (g_seats[p.from] == from && int(p.to) != g_seat && g_seats[p.to].port) { if (const Peer *const q = peer(g_seats[p.to])) reach(*q, now, data, size_t(size)); else sronline::straight(g_seats[p.to], data, size_t(size)); } return 0; } // from one to the other
            if (int(p.to) != g_seat || g_keeper < 0 || !(from == g_seats[size_t(g_keeper)]) || !g_seats[p.from].port) return 0;
            from = g_seats[p.from]; size -= int(sizeof p); std::memmove(data, data + sizeof p, size_t(size)); return std::memcmp(data, "SRPL", 4) == 0 ? 0 : size;
        }
        break;
    default: break;
    }
    return 0;
}
}
