#include "sr_songs.h"
#include "sr_space.h"
#include "sr_lobby.h"
#include "sr_config.h"
#include "sr_online.h"
#include "sr_pads.h"
#include "sr_mods.h"
#include "sr_garage.h"
#include "sr_globe.h"
#include "sr_view.h"
#include "sr_lands.h"
#include <tuple>
#include <functional>
#include "sr_photo.h"
#include "sr_paint.h"
#include "sr_voice.h"
#include "sr_people.h"
#include "sr_far.h"
#include "sr_room.h"
#include "sr_weather.h"
#include "sr_words.h"
#include "sr_fall.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <vector>

void srDriverNames(const std::vector<std::pair<std::string, std::string>> &wanted); // speed_racer.cpp
bool srRacing(); // speed_racer.cpp: a race of any kind is on the screen
float srSpeed();
const char *srButtonKind(); // what the player uses now: teclado, playstation, xbox

bool srRaceOn(); int srPlayers(); unsigned srLoadsOver(); // speed_racer.cpp
using namespace srpaint;
namespace
{
    // Where the game is: Off, its own menus; Menu, the online screens over its main menu; Going, the race was asked for; Loading; Racing;
    // Done, the results; Leaving, on its way out of the race; Returning, the main menu is being loaded.
    enum class Step { Off, Menu, Going, Loading, Racing, Done, Leaving, Returning };
    std::atomic<Step> g_step{Step::Off};
    std::atomic<bool> g_original{false};
    std::atomic<bool> g_release{false}, g_fromRace{false}, g_opened{false};
    double g_loadBy = 0.0;
    std::mutex g_lock;
    std::string g_go, g_weather; // what starts the race; its weather

    enum class Screen { Modes, Name, Profile, Faces, Create, Code, Search, Room, Pilot, Person, Phone, Sure, Trouble, RaceMenu, List, Word, People, Act, Talk, Call, Net, Mode, Garage, Expel, Photo, Title };
    Screen g_screen = Screen::Modes, g_after = Screen::Modes;
    int g_pick[28] = {};
    int &pick(Screen s) { return g_pick[int(s)]; }

    std::string g_nick = "", g_typed, g_code, g_message, g_note;
    int g_face = 0, g_car = -1, g_last = -1;
    std::string g_lost; // why the room went away while its race was on
    bool g_ready = false, g_talking = false, g_again = false, g_raceMenu = false, g_editing = false, g_nickTaken = false;
    double g_noteAt = -10.0, g_chooseBy = 0.0, g_searching = 0.0, g_quitBy = 0.0;
    std::string g_person; int g_lastKey = 10; bool g_readyAfter = false;
    struct Mute { std::string nick; bool chat = false, voice = false; int volume = 70; }; std::vector<Mute> g_mutes; // only for this player, by nick
    Mute *muteOf(const std::string &nick) { for (Mute &m : g_mutes) if (m.nick == nick) return &m; return nullptr; }
    // The photos: mine, when it is wanted, and those of the people I have met. A place in the list of the photos, from 1000 on, stands for a face wherever one is drawn.
    uint32_t g_title = 0; bool g_own = false, g_land = true; std::vector<uint32_t> g_shots; std::vector<std::pair<std::string, uint32_t>> g_shotOf;
    int looks(const std::string &nick, int face)
    {
        uint32_t photo = 0; if (nick == g_nick) photo = g_own ? srphoto::mark() : 0u;
        else { for (const auto &o : g_shotOf) if (o.first == nick) photo = o.second; if (const Mute *const m = photo ? muteOf(nick) : nullptr; m && m->chat) photo = 0; } // who does not read somebody does not see that one's photo either
        if (!photo || !srphoto::of(photo)) return face;
        for (size_t i = 0; i < g_shots.size(); ++i) if (g_shots[i] == photo) return 1000 + int(i);
        g_shots.push_back(photo); return 999 + int(g_shots.size());
    }
    int myLooks() { return looks(g_nick, g_face); }
    void visage(int who, float x, float y, float d, float seen = 1.0f)
    {
        if (who < 1000) { srpaint::face(who, x, y, d, seen); return; }
        if (const Texture2D *const t = size_t(who - 1000) < g_shots.size() ? srphoto::of(g_shots[size_t(who - 1000)]) : nullptr) srpaint::picture(*t, x + d * 0.5f, y + d * 0.5f, d, d, seen);
    }
    void meetPhotos(const srroom::View &v)
    {
        srphoto::tick(); if (!v.in) return;
        for (const auto &s : v.seats) if (s.used && !s.nick.empty())
        {
            bool there = false; for (auto &o : g_shotOf) if (o.first == s.nick) { o.second = s.photo; there = true; }
            if (!there && s.photo) { if (g_shotOf.size() > 200u) g_shotOf.erase(g_shotOf.begin()); g_shotOf.push_back({s.nick, s.photo}); }
        }
    }
    srvoice::Choice g_voice; int g_voiceKey = KEY_V; // how this player speaks and hears; the key to hold
    std::atomic<bool> g_picked{false}; double g_pickedAt = 0.0; // the line ONLINE of the game's menu
    uint32_t g_started = 0;
    srroom::Rules g_rules = [] { srroom::Rules r; r.open = 1; return r; }();
    std::string g_roomName, g_roomPass; bool g_quick = false; int g_quickMode = 0, g_raceRound = 0; uint8_t g_fell = 0; srroom::Found g_target; // the mode of the match that is looked for; which race of the championship runs; which cars are known to be out
    // Painted cars: the three saved ones, as they are changed now, and the one of the race that has no place of its own. g_slot: which of them, -1 that last one.
    struct Saved { int car = 0; uint32_t paint = 0; std::string name; bool used = false; bool operator==(const Saved &) const = default; } g_saved[3], g_work[3], g_try;
    constexpr double kChooseFor = 50.0; int g_slot = 0, g_card = -1; uint32_t g_coat = 0, g_newer = 0; std::atomic<bool> g_versions{false}; std::atomic<uint32_t> g_newerRaces{0}; std::atomic<int> g_ownRaces{-1}; bool g_atRace = false, g_leaving = false, g_leavingNew = false, g_typing = false; float g_turnBy = 0.0f; double g_turnedAt = -99.0; // g_coat: the paint of my car; g_newer: a bit for each car I have in the other version of it; g_versions: the two are shown to choose; g_newerRaces: the one of the race with others is
    bool newerOf(int car) { return car >= 0 && car < srgarage::kCars && (g_newer >> car & 1u) != 0; }
    uint32_t dressed(int car, uint32_t paint) { return newerOf(car) && srgarage::versions(car) ? paint | srgarage::kV2 : paint; }
    enum class What { RoomName, RoomPass, JoinPass, Friend, CarName } g_what = What::RoomName; std::string g_word; // what is being written
    // The people: which list, whose line, where it leads back to.
    int g_tab = 0; bool g_inviting = false, g_people = false; uint64_t g_whom = 0, g_callAfter = 0; Screen g_home = Screen::Modes, g_before = Screen::Modes;
    std::vector<srpeople::Event> g_calls; std::vector<std::pair<uint64_t, double>> g_called; std::string g_service; int g_internet = -1; bool g_tallied = false; double g_tallyAt = 0.0;
    struct Name { std::string nick; int face = 0; } g_names[8];
    srroom::Rules g_raceRules; double g_carAt = -9.0; // when I chose my car

    // The six of the game, whose names are the same everywhere, and the four of the Grand Prix Space: each is a world of its own with one road.
    const char *const kTrackNames[] = {"Thunderhead", "Onuris", "Fuji", "Aurora", "Grand Prix", "Skorost", "Cintur\u00E3o de Asteroides", "Planeta de Gelo", "Templo do Sol", "Buraco Negro"};
    constexpr int kFirstSpace = 6; static_assert(std::size(kTrackNames) >= size_t(srroom::kTrackKinds));
    struct TrackNames { const char *operator[](size_t i) const { return i < size_t(kFirstSpace) ? kTrackNames[i] : T(kTrackNames[i]); } }; constexpr TrackNames kTracks;
    const char *const kRoutesOf[] = {"Curto", "M\u00E9dio", "Longo", "Curto ao contr\u00E1rio", "M\u00E9dio ao contr\u00E1rio", "Longo ao contr\u00E1rio"};
    const char *const kWeathersOf[] = {"Sorteado", "Sol", "Nublado", "Chuva", "Noite", "Noite com chuva", "Neblina", "Como no jogo", "Neve", "Noite com neve", "Nevasca", "Neblina com chuva"};
    const char *const kWeatherIds[] = {"auto", "sol", "nublado", "sempre", "noite", "noitechuva", "neblina", "nunca", "neve", "noiteneve", "nevasca", "neblinachuva"};
    const char *const kPhrasesOf[] = {"Bora!", "Espera a\u00ED", "Boa corrida", "Mais uma?"};
    constexpr srwords::List kRoutes{kRoutesOf}, kWeathers{kWeathersOf}, kPhrases{kPhrasesOf};
    // Out there it does not rain. Each planet has its own storm, which the owner of the room leaves on or turns off; the weathers of the other tracks are only for them.
    // A room keeps both apart in one number: 0 to 11 is a weather of the six tracks, 12 to 16 what was chosen for the planets. What was not chosen is the storm of the planet, or a draw on the six.
    const char *const kAirsOf[] = {"Tempestade", "Desligada", "Poeira estelar", "Tempestade solar", "Sorteado"}; const char *const kAirIds[] = {"proprio", "limpo", "poeira", "solar", "auto"};
    const char *const kStormsOf[] = {"Tempestade de areia", "Tempestade de gelo", "Tempestade de fogo", "Tempestade do espa\u00E7o"};
    int airOf(int weather) { return weather >= 12 ? (weather - 12) % 5 : 0; }
    int skyOf(int weather) { return weather < 12 ? weather : 0; }
    const char *weatherOf(int track, int weather) { const int air = airOf(weather); return track < kFirstSpace ? kWeathers[size_t(skyOf(weather))] : T(air ? kAirsOf[air] : kStormsOf[(track - kFirstSpace) % 4]); }
    const char *const kAirSays[] = {"A tempestade deste planeta, igual para todos. Para correr sem ela, escolha Desligada.", "Sem poeira nem tempestade: s\u00F3 as estrelas e o planeta.", "Gr\u00E3os que brilham no ar, da cor de cada planeta. Bem pouca, sem atrapalhar a vis\u00E3o.", "Ondas de luz saem do sol e, de vez em quando, um clar\u00E3o suave.", "Cada corrida sorteia o c\u00E9u, igual para todos, e ele pode mudar no meio."};
    const char *routeOf(int track, int route) { return track < kFirstSpace ? kRoutes[size_t(route % 6)] : T(route % 6 < 3 ? "Sentido normal" : "Ao contr\u00E1rio"); }
    const char *const kSpaceOf[] = {"Uma arena no meio dos asteroides, com o sol de verdade e uma volta completa no ar.", "Um mundo de gelo com auroras no c\u00E9u e curvas longas.", "Um templo sobre um mar de lava, bem perto do sol.", "A maior de todas: a corrida acontece em volta de um buraco negro."};
    const char *longSpace(int track) { static const char *const how[] = {"Pista curta", "Pista m\u00E9dia", "Pista longa", "Pista infinita, a maior de todas"}; return T(how[std::clamp(track - kFirstSpace, 0, 3)]); }
    const char *aboutSpace(int track) { return T(kSpaceOf[std::clamp(track - kFirstSpace, 0, 3)]); }
    constexpr int kCarName = 16;
    constexpr const char *kGrid = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";

    double now() { return sronline::now(); }
    std::string modelOf(int car, uint32_t paint);
    void tell(int who, const std::string &words, const std::string &more, bool big = false);
    std::string number(int v) { return std::to_string(v); }
    std::string roomName(const std::string &name, const std::string &owner, bool quick = false) { return !name.empty() ? name : quick ? std::string(T("Partida r\u00E1pida")) : F("Sala de {0}", owner); }
    std::string crowd(int people) { return people >= 8 ? F("{0} pessoas", people) : F(people == 1 ? "{0} pessoa e {1} bots" : people == 7 ? "{0} pessoas e {1} bot" : "{0} pessoas e {1} bots", people, 8 - people); }
    std::filesystem::path file() { if (const wchar_t *other = _wgetenv(L"SR_PROFILE")) return other; return srcfg::home() / L"online.ini"; }
    void keepProfile()
    {
        std::ofstream out(file(), std::ios::trunc);
        out << "[Perfil]\nNick=" << g_nick << "\nRosto=" << g_face << "\nTitulo=" << g_title << "\nMinhaFoto=" << int(g_own) << "\nPais=" << int(g_land) << "\nCarro=" << g_last << "\nSala=" << g_roomName << "\n"; if (g_internet >= 0) out << "Internet=" << g_internet << "\n"; if (!g_service.empty()) out << "Servico=" << g_service << "\n";
        out << "Voz=" << int(g_voice.on) << "\nMicrofone=" << g_voice.mic << "\nFone=" << g_voice.out << "\nFalar=" << int(g_voice.always) << "\nVolumeVoz=" << g_voice.volume << "\nTeclaFalar=" << g_voiceKey << "\n";
        out << "Pintura=" << g_coat << "\nVersaoMach6=" << (newerOf(0) ? 2 : 1) << "\nVersoesV2=" << g_newer << "\n"; for (int k = 0; k < 3; ++k) if (g_saved[k].used) out << "Salvo" << k + 1 << "=" << g_saved[k].car << "," << g_saved[k].paint << "," << g_saved[k].name << "\n";
        for (size_t k = g_mutes.size() > 60 ? g_mutes.size() - 60 : 0; k < g_mutes.size(); ++k) if (const Mute &m = g_mutes[k]; m.voice || m.chat || m.volume != 70) out << "Mudo=" << m.nick << "," << int(m.voice) + 2 * int(m.chat) << "," << m.volume << "\n";
    }
    void readProfile()
    {
        std::ifstream in(file());
        for (std::string line; std::getline(in, line);)
        {
            const size_t at = line.find('=');
            if (at == std::string::npos) continue;
            const std::string name = line.substr(0, at), value = line.substr(at + 1);
            if (name == "Nick") { g_nick.clear(); for (const char c : value) if (((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) && g_nick.size() < size_t(srroom::kNick)) g_nick += c; }
            else if (name == "Voz") g_voice.on = value != "0";
            else if (name == "Microfone") g_voice.mic = value.substr(0, 250);
            else if (name == "Fone") g_voice.out = value.substr(0, 250);
            else if (name == "Falar") g_voice.always = value == "1";
            else if (name == "VolumeVoz") g_voice.volume = std::clamp(std::atoi(value.c_str()), 0, 100);
            else if (name == "TeclaFalar") g_voiceKey = std::atoi(value.c_str());
            else if (name == "Rosto") g_face = std::clamp(std::atoi(value.c_str()), 0, 24);
            else if (name == "Titulo") g_title = uint32_t(std::strtoul(value.c_str(), nullptr, 10));
            else if (name == "MinhaFoto") g_own = value == "1";
            else if (name == "Pais") g_land = value != "0";
            else if (name == "Servico") g_service = value;
            else if (name == "Internet") g_internet = value == "1" ? 1 : value == "0" ? 0 : -1;
            else if (name == "Sala") g_roomName = value.substr(0, 2 * srroom::kName);
            else if (name == "Pintura") g_coat = srgarage::pack(srgarage::unpack(uint32_t(std::strtoul(value.c_str(), nullptr, 10)) & ~srgarage::kV2));
            else if (name == "VersaoMach6") g_newer = value == "2" ? g_newer | 1u : g_newer & ~1u;
            else if (name == "VersoesV2") g_newer = uint32_t(std::strtoul(value.c_str(), nullptr, 10)) & ((1u << srgarage::kCars) - 1u); // all of them; the line before it is for the program of 3.0
            else if (name.size() == 6 && name.compare(0, 5, "Salvo") == 0 && name[5] >= '1' && name[5] <= '3')
            {
                Saved &s = g_saved[name[5] - '1']; const size_t a = value.find(','), b = a == std::string::npos ? a : value.find(',', a + 1); if (b == std::string::npos) continue;
                s = {}; s.car = std::clamp(std::atoi(value.c_str()), 0, 24); s.paint = srgarage::pack(srgarage::unpack(uint32_t(std::strtoul(value.c_str() + a + 1, nullptr, 10)) & ~srgarage::kV2)); s.used = true; s.name = value.substr(b + 1, 2 * size_t(kCarName));
            }
            else if (name == "Mudo") // whom this player does not want to hear or read, also the next time
            {
                Mute m; const size_t a = value.find(','), b = a == std::string::npos ? a : value.find(',', a + 1); if (b == std::string::npos || a == 0 || a > size_t(srroom::kNick) || g_mutes.size() >= 60) continue;
                m.nick = value.substr(0, a); const int what = std::atoi(value.c_str() + a + 1); m.voice = what & 1; m.chat = what & 2; m.volume = std::clamp(std::atoi(value.c_str() + b + 1), 0, 100); if (!muteOf(m.nick)) g_mutes.push_back(m);
            }
            else if (name == "Carro") g_last = std::clamp(std::atoi(value.c_str()), -1, 24);
        }
        srvoice::want(g_voice);
        if (static bool read = false; !read) { read = true; std::filesystem::path at = srcfg::home(); if (_wgetenv(L"SR_PROFILE")) { at = file(); at.replace_filename(at.stem().wstring() + L"-foto"); } srphoto::home(at); }
        g_own = g_own && srphoto::mine();
    }

    // The internet, as the person wants it: by the meeting place, when this game has one (jogo\\servidor.txt, one line "name:port"), and without it by themselves.
    void reachOut()
    {
        std::string at = g_service; if (at.empty()) { std::ifstream in(srcfg::home() / L"servidor.txt"); std::getline(in, at); while (!at.empty() && (at.back() == '\r' || at.back() == ' ')) at.pop_back(); }
        const char *const test = std::getenv("SR_PLAZA"); srpeople::place(test ? test : g_internet == 1 ? at : std::string()); srfar::allow(g_internet == 1);
    }
    srfar::Net reached() { return srpeople::world() ? srfar::Net::Open : srfar::net(); }

    // --- what is pressed
    enum Key { Up, Down, Left, Right, Ok, Back, Square, Start, L1, L2, R1, Version, Keys };
    struct Hands { bool now[Keys] = {}, hit[Keys] = {}; double since[Keys] = {}, again[Keys] = {}; bool fresh = true; } g_hands;
    // What the person holds now: in the classic look the game's own signs are always those of the PlayStation.
    int g_byKeys = -1;
    const char *device()
    {
        static const char *pad = "playstation"; const char *const kind = srButtonKind(); const bool keys = !std::strcmp(kind, "teclado");
        if (!keys) pad = !std::strcmp(kind, "xbox") ? "xbox" : "playstation"; // a key that does nothing here does not turn an Xbox's buttons into the other's
        return g_byKeys == 1 ? "teclado" : g_byKeys == 0 && keys ? pad : kind;
    }
    bool versionKeyFree();
    void feel(bool typing, bool driving)
    {
        const srcfg::Settings &set = srcfg::get();
        static const int inputs[Keys] = {srcfg::Up, srcfg::Down, srcfg::Left, srcfg::Right, srcfg::Cross, srcfg::Triangle, srcfg::Square, srcfg::Start, srcfg::L1, srcfg::L2, srcfg::R1, srcfg::R1};
        static const int sticks[4] = {srcfg::LUp, srcfg::LDown, srcfg::LLeft, srcfg::LRight};
        static const int fixed[Keys] = {KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_ENTER, KEY_ESCAPE, 0, KEY_R, KEY_T, 0, 0, KEY_V};
        static const bool none = std::getenv("SR_NOPADS") != nullptr, testing = std::getenv("SR_FAKEPADS") != nullptr;
        const bool pads = !none && srpads::on() && (testing || IsWindowFocused());
        const double t = now(); static bool drove = false; const bool turned = drove != driving; drove = driving; // Enter and Esc mean other things then: a key still held is no new press
        for (int k = 0; k < Keys; ++k)
        {
            bool down = fixed[k] && !(typing && k >= Square) && !(driving && (k == Start || k == L1)) && !(k == Version && !versionKeyFree()) && IsKeyDown(fixed[k]);
            if (driving && k == Start) down = IsKeyDown(KEY_ESCAPE) || (set.keys[srcfg::Start] && IsKeyDown(set.keys[srcfg::Start]));
            if (k == Ok && IsKeyDown(KEY_KP_ENTER)) down = true;
            if (!typing && set.keys[inputs[k]] && set.keys[inputs[k]] != KEY_ENTER) down = down || IsKeyDown(set.keys[inputs[k]]);
            const bool key = down;
            for (int n = 0; pads && n < srpads::count(); ++n)
            {
                down = down || srpads::value(n, set.buttons[inputs[k]]) > 0.5f;
                if (k < 4) down = down || srpads::value(n, set.buttons[sticks[k]]) > 0.6f;
            }
            g_hands.hit[k] = down && !g_hands.now[k] && !g_hands.fresh && !turned;
            if (g_hands.hit[k]) { g_byKeys = key; g_hands.since[k] = t; g_hands.again[k] = t + 0.36; }
            else if (down && k < 4 && !g_hands.fresh && t >= g_hands.again[k]) { g_hands.hit[k] = true; g_hands.again[k] = t + 0.10; }
            g_hands.now[k] = down;
        }
        if (g_hands.fresh) { bool any = false; for (const bool d : g_hands.now) any = any || d; for (bool &d : g_hands.now) d = true; if (!any) { g_hands.fresh = false; for (bool &d : g_hands.now) d = false; } }
    }
    bool hit(Key k) { return g_hands.hit[k]; }
    void to(Screen s) { g_screen = s; g_typed.clear(); }
    void note(const std::string &t) { g_note = t; g_noteAt = now(); }
    void trouble(const std::string &t, Screen after) { g_message = t; g_after = after; g_screen = Screen::Trouble; }

    // --- movement: when the scene, the window over it and the chosen line came
    double g_sceneAt = -10.0, g_popAt = -10.0, g_selAt = -10.0; int g_way = 1;
    float since(double from, double wait, double lasts) { const float t = float(std::clamp((now() - from - wait) / lasts, 0.0, 1.0)); return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t); }
    float in(int turn) { return since(g_sceneAt, 0.06 + 0.032 * turn, 0.30); } // the pieces come one after the other
    float chosen(double lasts = 0.15) { return since(g_selAt, 0.0, lasts); }
    struct Slide { Slide(float dx, float dy, float t) { push(dx * (1.0f - t), dy * (1.0f - t), t); } ~Slide() { pop(); } Slide(const Slide &) = delete; };
    struct Pop { Pop() { const float t = since(g_popAt, 0.0, 0.20); push(0, 26 * (1.0f - t), t, 0.90f + 0.10f * t); } ~Pop() { pop(); } Pop(const Pop &) = delete; };
    void dim(unsigned char dark) { veil(static_cast<unsigned char>(dark * since(g_popAt, 0.0, 0.16))); }
    struct Seen { std::string what; double at; }; std::vector<Seen> g_seenAt; // when somebody came, or got ready
    float fresh(const std::string &what, double lasts) { for (const Seen &o : g_seenAt) if (o.what == what) return since(std::max(o.at, g_sceneAt + 0.1), 0.0, lasts); g_seenAt.push_back({what, now()}); return 0.0f; }
    void forget(const std::string &what) { std::erase_if(g_seenAt, [&](const Seen &o) { return o.what == what; }); }
    enum Scene { SModes, SCreate, SSearch, SList, SRoom, SPilot, SPeople, SResults, SRace, SGarage, SNone };
    Scene scene()
    {
        const Step s = g_step;
        if (s == Step::Off) return SNone;
        if (s == Step::Racing || s == Step::Loading) return SRace;
        if (s == Step::Done) return SResults;
        if (s == Step::Going) return SRoom;
        switch (g_screen)
        {
        case Screen::Create: return SCreate; case Screen::Search: return SSearch; case Screen::List: return SList; case Screen::Pilot: return SPilot;
        case Screen::Room: case Screen::Person: case Screen::Sure: case Screen::Expel: return SRoom;
        case Screen::Garage: return SGarage;
        case Screen::Word: return g_what == What::CarName ? SGarage : g_what == What::Friend ? SPeople : g_what == What::JoinPass ? SList : SCreate;
        case Screen::People: case Screen::Act: case Screen::Talk: return SPeople;
        case Screen::Call: return g_before == Screen::Room ? SRoom : g_before == Screen::List ? SList : g_before == Screen::People ? SPeople : SModes;
        default: return SModes;
        }
    }
    void still(void (*screen)()) { const Hands keep = g_hands; for (bool &h : g_hands.hit) h = false; screen(); g_hands = keep; } // behind a window

    // --- pieces that several screens share
    const char *keyName(int key)
    {
        static char one[2]; if (key > 32 && key < 127) { one[0] = char(key); one[1] = 0; return one; }
        return key == KEY_SPACE ? T("Espa\u00E7o") : key == KEY_ENTER ? "Enter" : key == KEY_ESCAPE ? "Esc" : key == KEY_LEFT_SHIFT ? "Shift" : key == KEY_LEFT_CONTROL ? "Ctrl" : key == KEY_TAB ? "Tab" : key == KEY_BACKSPACE ? T("Apagar") : key == KEY_LEFT ? "<" : key == KEY_RIGHT ? ">" : key == KEY_UP ? "^" : key == KEY_DOWN ? "v" : "?";
    }
#include "sr_lobby_keys.inl"
    // The two of a window, side by side however long their words are; apart: how far their right ends stand at least.
    void two(float right, float y, const std::string &back, const std::string &ok, float apart, Color color = kDark) { const float w = button(right, y, ok, Ok, 'r', color); button(right - std::max(apart, w + 26), y, back, Back, 'r'); }
    float item(float x, float y, const std::string &t, bool on, Color color, float cap, float h, bool dim = false)
    {
        const float w = srpaint::width(t, cap, Plain, 1.05f) + 34 + cap, moved = on ? chosen() : 1.0f;
        if (on) x += 12 * moved;
        plate(x, y, w, h, on ? color : kDark, on ? Color{255, 214, 214, 255} : kEdge);
        text(x + 36, y + h / 2 - cap / 2, t, cap, dim ? Color{140, 150, 172, 255} : kWhite, Plain, 'l', false, 1.05f);
        if (on) { const Slide s(-34, 0, moved); plate(x + w + 18, y, 68, h, color, {255, 214, 214, 255}); chevron(x + w + 44 + 3.0f * float(std::sin(now() * 6.0)), y + h / 2, h * 0.21f); }
        return w;
    }
    void me(float x = 1500, float y = 986)
    {
        const Slide s(200, 0, in(6)); visage(myLooks(), x, y - 20, 72); const srroom::View &v = srroom::view(); const int ping = v.in && !v.host ? v.seats[v.me].ping : -1;
        text(x + 88, y + (ping < 0 ? 6 : -6), g_nick, 21, kWhite, Slanted, 'l', true);
        if (ping >= 0) { bars(x + 88, y + 26, ping, 20); text(x + 134, y + 30, std::to_string(ping) + " ms", 15, kGreen); }
    }
    // One line of the race's own table; x, y: the middle of the face.
    void raceRow(float x, float y, int place, const std::string &nick, int who, const std::string &time, bool mine, int ping, bool bot = false)
    {
        plate(x + 20, y - 43, 367, 83, mine ? Color{196, 24, 30, 255} : Color{30, 35, 50, 255}, mine ? Color{255, 150, 150, 255} : Color{110, 120, 142, 255}, 0.3f, false, 1.4f); visage(who, x - 48, y - 48, 96);
        const Color c = mine ? kPure : Color{255, 170, 40, 255}; const bool more = bot || ping >= 0;
        text(x + 66, y - 30, nick, 21, kWhite, Slanted, 'l', true); if (place > 0) text(x + 96, y + 7, std::to_string(place), 26, c, Slanted, 'l', true); text(x + (more ? 262 : 300), y + 11, time, 20, c, Slanted, 'r', true);
        if (ping >= 0) bars(x + 300, y + 6, ping, 24);
        if (bot) { box(x + 292, y + 6, 52, 26, {82, 92, 116, 255}); text(x + 318, y + 13, T("BOT"), 12, kWhite, Plain, 'c'); }
    }
    const char *const kModesOf[] = {"Partida r\u00E1pida", "Sobreviv\u00EAncia", "Campeonato", "Procurar salas", "Criar sala", "Entrar com c\u00F3digo", "Corredores online", "Amigos", "Rank mundial", "Personalizar carro", "Seu perfil"};
    constexpr srwords::List kModes{kModesOf};
    constexpr int kModeCount = 11, kPaint = 9, kProfile = 10;
    void turn(uint8_t &v, int by, int count) { v = uint8_t((int(v) + by + count) % count); }

    // The race as it ended, for whoever keeps the room.
    srroom::Order ended()
    {
        static srroom::Order o; const Step s = g_step; if (o.race != g_started) { o = {}; o.race = g_started; }
        if (!g_started || (s != Step::Done && s != Step::Leaving && s != Step::Returning)) return o;
        const auto f = sronline::finals(); std::vector<int> order; for (int i = 0; i < 8; ++i) if (f[size_t(i)].known) order.push_back(i);
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return f[size_t(a)].total < f[size_t(b)].total; });
        if (int(order.size()) < o.count) return o;
        int count; const Pilot *const all = pilots(count); o.count = int(order.size());
        for (int k = 0; k < o.count; ++k) { const auto &one = f[size_t(order[size_t(k)])]; o.at[k] = {one.who, -1, one.total < 5990.0f}; for (int c = 0; c < count; ++c) if (all[c].car == one.car) o.at[k].car = c; }
        return o;
    }
    srroom::Me self()
    {
        const Step s = g_step;
        return {g_nick, g_face, g_car, g_car >= 0 ? dressed(g_car, g_coat) : 0u, g_own ? srphoto::mark() : 0u, g_title, g_ready, s != Step::Menu && s != Step::Off, (s == Step::Racing || s == Step::Done || s == Step::Leaving || s == Step::Returning) && srfall::still() > 12.0f, s == Step::Done || s == Step::Leaving || s == Step::Returning, ended()};
    }

    // As big as fits.
    void fit(float x, float y, const std::string &t, float cap, float wide, Color c, char at = 'l') { while (cap > 10 && srpaint::width(t, cap) > wide) cap -= 0.5f; text(x, y, t, cap, c, Plain, at); }
    // --- the screens
    void openGarage(bool race, int car = -1, uint32_t paint = 0); void garageScreen(); void message(const char *title, const std::vector<std::string> &items, int &on);
    void lookFor(int mode) // any match of that mode that somebody may join
    {
        if (!srroom::open()) return;
        g_car = -1; g_ready = false; g_quick = true; g_quickMode = mode; srroom::join("", self(), mode); g_searching = now(); to(Screen::Search);
    }
#include "sr_lobby_new.inl"
#include "sr_lobby_place.inl"
    // The menu itself; on: the chosen line, -1 none.
    void menuPicture(int on)
    {
        dotMe(); dotsOf(srpeople::around(), 6); stage(sight(VMenu));
        { const Slide s(-240, 0, in(0)); logo(66, 16, 290); globe(430, 96, 30, kWhite, 3.6f); text(478, 76, "ONLINE", 40, kWhite, Slanted, 'l', true); fitted(400, 150, T("Corra com gente do mundo todo"), 17, 560, kPale); }
        const auto badge = [](float right, float y, const std::string &t, Color c = {38, 176, 96, 255}) { const float b = std::max(26.0f, srpaint::width(t, 12) + 20); box(right - b, y - 11, b, 25, c, kNone, 0, 5); text(right - b / 2, y - 4.5f, t, 12, kPure, Plain, 'c'); };
        {
            const Slide s(-420, 0, in(1)); constexpr float y = 290, h = 136; const float w = wideAt(y, h) - 96; const bool this1 = on == 0; slab(X0, y, w, h, this1); srpaint::slat(X0 + w + 14, y, 66, h, this1 ? kV1 : kD1, this1 ? Color{196, 96, 255, 255} : Color{58, 50, 104, 255}, this1 ? kVl : kLn, this1 ? 3.0f : 2.0f);
            for (int k = 0; k < 3; ++k) { const float x = X0 + w + 32 + 19.0f * float(k) + h * 0.19f - 10, lit = this1 ? 0.35f + 0.65f * std::max(0.0f, float(std::sin(now() * 6.0 - 1.1 * k))) : 0.35f; const Color c{255, 255, 255, static_cast<unsigned char>(255 * lit)}; shape({{x - 9, y + 40}, {x + 3, y + 40}, {x + 17, y + h / 2}, {x + 5, y + h / 2}}, c); shape({{x + 5, y + h / 2}, {x + 17, y + h / 2}, {x + 3, y + h - 40}, {x - 9, y + h - 40}}, c); }
            icon(IBolt, X0 + 92, y + h / 2, 48, kWhite); fitted(X0 + 162, y + 34, kModes[0], 37, w - 180, kWhite); fitted(X0 + 150, y + 90, T("Acha gente e come\u00E7a na hora."), 16, w - 180, kBright);
        }
        {
            const Slide s(-420, 0, in(2)); constexpr float y = 442, h = 90; const float w = (edge(y + h) - X0 - 34 - 14) / 2; const char *const sub[] = {T("O \u00FAltimo carro inteiro vence."), T("Quatro corridas, os pontos somam.")};
            for (int k = 0; k < 2; ++k) { const float x = X0 + float(k) * (w + 14); const bool this1 = on == 1 + k; slab(x, y, w, h, this1); icon(k ? ICup : IHeart, x + 66, y + h / 2, 24, this1 ? kWhite : k ? kSun : kHot); fitted(x + 108, y + 23, kModes[size_t(1 + k)], 20.5f, w - 122, kWhite); fitted(x + 100, y + 56, sub[k], 12.5f, w - 122, this1 ? kBright : kPale); }
        }
        const auto three = [&](float y, int first, const Icon (&icons)[3], const Color (&colours)[3], const std::string (&tags)[3])
        {
            constexpr float h = 68; const float w = (edge(y + h) - X0 - 34 - 24) / 3;
            for (int k = 0; k < 3; ++k) { const float x = X0 + float(k) * (w + 12); const bool this1 = on == first + k; slab(x, y, w, h, this1); icon(icons[k], x + 46, y + h / 2, 17, this1 ? kWhite : colours[k]); folded(x + 76, y + h / 2, kModes[size_t(first + k)], 15.5f, w - 82, kWhite); if (!tags[k].empty()) badge(x + w + h * 0.38f - 8, y, tags[k]); }
        };
        int friends = 0; for (const auto &p : srpeople::friends()) friends += p.here(); std::vector<uint64_t> open; for (const auto &p : srpeople::around()) if (p.in() && p.open && p.room && std::find(open.begin(), open.end(), p.room) == open.end()) open.push_back(p.room);
        { const Slide s(-420, 0, in(3)); group(558, T("SALAS")); three(588, 3, {ILens, IPlus, IKeys}, {kSky, kSky, kSky}, {open.empty() ? "" : number(int(open.size())), "", ""}); }
        const int waits = srpeople::unread() + int(g_calls.size());
        { const Slide s(-420, 0, in(4)); group(682, T("PESSOAS")); three(712, 6, {IMan, IPair, ISteps}, {kLime, kLime, kSun}, {srpeople::online() ? number(srpeople::online()) : "", !waits && friends ? number(friends) : "", srpeople::me().place > 0 ? "#" + number(srpeople::me().place) : ""}); if (waits) { constexpr float h = 68; const float w = (edge(712 + h) - X0 - 34 - 24) / 3; badge(X0 + 2 * w + 12 + h * 0.38f - 8, 712, waits > 9 ? "9+" : number(waits), kRed); } }
        {
            const Slide s(-420, 0, in(5)); group(806, T("VOC\u00CA")); constexpr float y = 836, h = 106; const float w = edge(y + h) - X0 - 34, w1 = w * 0.62f, w2 = w - w1 - 12, x = X0 + w1 + 12; const bool car = on == kPaint, face = on == kProfile;
            if (car) slab(X0, y, w1, h, true); else srpaint::slat(X0, y, w1, h, kD0, {84, 44, 150, 255}, kLn);
            int k = 0; while (k < 2 && !g_saved[k].used) ++k; const Saved &o = g_saved[k]; srgarage::show(17, o.used ? o.car : std::max(0, g_last), dressed(o.used ? o.car : std::max(0, g_last), o.used ? o.paint : 0u), srgarage::Small, 0, X0 + w1 - 172, y - 6, 206, 115);
            folded(X0 + 44, y + h / 2, kModes[kPaint], 18.5f, w1 - 200, kWhite); slab(x, y, w2, h, face); visage(myLooks(), x + 34, y + 20, 66); folded(x + 108, y + h / 2, kModes[kProfile], 16.5f, w2 - 104, kWhite);
        }
        live();
        if (on < 0) return;
        const Slide low(0, 160, in(6)); const float x = card(), t = chosen(0.22); push(30 * (1.0f - t), 0, t);
        const auto say = [&](const std::string &a, const std::string &b) { fitted(x + 86, 946, kModes[size_t(on)], 24, 440, kWhite); fitted(x + 86, 986, a, 15, 446, kPale); fitted(x + 86, 1012, b, 15, 446, kLime); };
        static const Icon icons[] = {IBolt, IHeart, ICup, ILens, IPlus, IKeys, IMan, IPair, ISteps}; static const Color colours[] = {kWhite, kHot, kSun, kSky, kSky, kSky, kLime, kLime, kSun}; if (on < 9) icon(icons[on], x + 34, 982, 34, colours[on]);
        switch (on)
        {
        case 0: say(T("Acha gente e come\u00E7a na hora."), T("De 2 a 8 jogadores, bots completam.")); break;
        case 1: say(T("O \u00FAltimo carro inteiro vence."), T("Quem explode est\u00E1 fora.")); break;
        case 2: say(T("Quatro corridas, os pontos somam."), T("Quem somar mais \u00E9 o campe\u00E3o.")); break;
        case 3: say(T("Veja as salas abertas e entre em uma."), T("As que t\u00EAm cadeado pedem senha.")); break;
        case 4: say(T("Voc\u00EA escolhe a pista, d\u00E1 um nome"), T("e chama os seus amigos.")); break;
        case 5: say(T("Digite as 4 letras que o seu"), T("amigo mandou.")); break;
        case 6: say(T("Veja quem est\u00E1 jogando agora,"), T("mande mensagem e entre na partida.")); break;
        case 7: say(srpeople::friends().empty() ? std::string(T("Adicione pelo nome, converse")) : F(friends == 1 ? "{0} amigo online agora." : "{0} amigos online agora.", friends), srpeople::friends().empty() ? T("e chame para a sua partida.") : T("Converse e chame para a partida.")); break;
        case 8: { const auto &p = srpeople::me(); say(F(p.points == 1 ? "{0} ponto" : "{0} pontos", p.points) + ", " + F(p.wins == 1 ? "{0} vit\u00F3ria" : "{0} vit\u00F3rias", p.wins) + ".", T("Corridas com 2 pessoas ou mais contam.")); break; }
        case kPaint: star(x + 34, 982, 34); say(T("Pinte o seu carro do seu jeito"), T("e guarde at\u00E9 3 para correr.")); break;
        default: visage(myLooks(), x - 6, 942, 80); say(T("Seu nick e o rosto que"), T("aparece para as pessoas.")); break;
        }
        pop(); meHere(946);
    }
    void behind(int on) { srpeople::look(true); menuPicture(on); { const Slide s(0, 110, in(7)); float x = 56; x += button(x, 988, T("Voltar"), Back) + 34; button(x, 988, T("Confirmar"), Ok); } } // under a window
    void modesScreen()
    {
        int &on = pick(Screen::Modes); srpeople::look(true);
        // The lines stand in five rows; going up and down keeps the side one was at.
        static const int first[] = {0, 1, 3, 6, 9}, many[] = {1, 2, 3, 3, 2}; static float across = 0.0f; int row = 4; while (first[row] > on) --row; int column = on - first[row];
        if (hit(Left) || hit(Right)) { column = (column + (hit(Right) ? 1 : many[row] - 1)) % many[row]; if (many[row] > 1) across = float(column) / float(many[row] - 1); }
        if (hit(Up) || hit(Down)) { row = (row + (hit(Down) ? 1 : 4)) % 5; column = int(across * float(many[row] - 1) + 0.5f); }
        if (const int next = first[row] + column; next != on) { on = next; g_selAt = now(); }
        behind(on);
        if (hit(Back)) { srroom::leave(); g_release = true; g_step = Step::Off; return; }
        if (!hit(Ok)) return;
        if (on == 0) lookFor(srroom::kQuick);
        else if (on == 1 || on == 2) { g_quickMode = on; pick(Screen::Mode) = 0; to(Screen::Mode); }
        else if (on == 3) { if (!srroom::open()) return; pick(Screen::List) = 0; to(Screen::List); }
        else if (on == 4) { g_editing = false; g_rules.mode = 0; pick(Screen::Create) = 1; to(Screen::Create); }
        else if (on == 5) { g_code.clear(); srroom::open(); srroom::look(""); to(Screen::Code); }
        else if (on >= 6 && on <= 8) { g_tab = on - 6; g_inviting = false; g_home = Screen::Modes; pick(Screen::People) = 0; g_whom = 0; to(Screen::People); }
        else if (on == kPaint) { if (srgarage::ready()) openGarage(false); else note(T("Faltam os arquivos da pintura: atualize o jogo")); }
        else { pick(Screen::Profile) = 0; to(Screen::Profile); }
    }
    const char *modeName(int mode) { return mode == srroom::kSurvival ? T("Sobreviv\u00EAncia") : mode == srroom::kChampionship ? T("Campeonato") : T("Corrida r\u00E1pida"); }
    const char *modeTitle(int mode) { return mode == srroom::kSurvival ? T("SOBREVIV\u00CANCIA") : mode == srroom::kChampionship ? T("CAMPEONATO") : T("CORRIDA R\u00C1PIDA"); }
    const char *quickTitle() { return g_quickMode ? modeTitle(g_quickMode) : T("PARTIDA R\u00C1PIDA"); }
    std::string championship(const srroom::View &v) // how it stands, in one line
    {
        if (v.rules.mode != srroom::kChampionship) return {};
        int count; const Pilot *const all = pilots(count); const auto who = [&] { const auto &r = v.table[0]; return r.person ? r.nick : r.car >= 0 && r.car < count ? std::string(all[r.car].name) : std::string("..."); };
        if (v.round > srroom::kRounds && !v.table.empty()) return F("Campe\u00E3o: {0}, com {1} pontos", who(), v.table[0].sum());
        const std::string race = F("Corrida {0} de {1}", std::clamp(v.round, 1, srroom::kRounds), srroom::kRounds);
        return v.table.empty() ? race : race + " \u00B7 " + F("Na frente: {0}, {1} pontos", who(), v.table[0].sum());
    }
    // How a mode works, before one goes into it.
    void modeScreen()
    {
        int &on = pick(Screen::Mode); const bool last = g_quickMode == srroom::kSurvival; if (hit(Up) || hit(Down)) on = 1 - on;
        behind(g_quickMode); dim(150); const Pop window; popup(470, 150, 980, 800, modeTitle(g_quickMode));
        if (last) { ring(600, 330, 74, 18, 0, 1, {58, 34, 104, 255}, 24); ring(600, 330, 74, 18, 0, 0.62f + 0.05f * float(std::sin(now() * 1.6)), kRed, 24); text(600, 304, "1", 54, kWhite, Slanted, 'c'); } else star(600, 330, 84 + 3.0f * float(std::sin(now() * 2.2)), kGold);
        text(720, 262, T("COMO FUNCIONA"), 22, kGold, Slanted); fit(720, 306, last ? T("O \u00FAltimo carro inteiro vence.") : T("Quatro corridas, os pontos somam."), 32, 680, kWhite); fit(720, 358, last ? T("Bata nos outros e fuja das batidas deles.") : T("N\u00E3o precisa vencer todas: precisa somar mais."), 21, 680, {206, 196, 236, 255});
        const char *const one[] = {T("8 carros na pista. Quem explode est\u00E1 fora e n\u00E3o volta."), T("As batidas machucam mais a cada minuto que passa."), T("Depois de 2 minutos a vida s\u00F3 cai; atr\u00E1s cai mais r\u00E1pido."), T("Se em 3 minutos sobrar mais de um, ganha quem destruiu mais.")};
        const char *const four[] = {T("As quatro corridas s\u00E3o em pistas diferentes, uma atr\u00E1s da outra."), T("Pontos por chegada: 14, 10, 7, 5, 4, 2, 1 e 0."), T("Os bots s\u00E3o os mesmos nas quatro, e tamb\u00E9m somam pontos."), T("Quem entrar no meio come\u00E7a com zero. No fim, o maior total \u00E9 o campe\u00E3o.")};
        for (int k = 0; k < 4; ++k) { const float y = 446 + 56.0f * k, t = since(g_popAt, 0.10 + 0.06 * k, 0.22); const Slide s(60, 0, t); disc(552, y + 13, 19, kPurple, kLilac, 2); text(552, y + 4, number(k + 1), 18, kPure, Slanted, 'c'); fit(592, y + 3, last ? one[k] : four[k], 21, 810, kWhite); }
        const char *const names[] = {T("Jogar agora"), T("Criar uma sala")}; const char *const who[] = {T("Acha uma partida aberta desse modo, ou abre uma."), T("Voc\u00EA escolhe as regras e chama os seus amigos.")};
        for (int k = 0; k < 2; ++k) { const float y = 684 + 92.0f * k; plate(520, y, 880, 82, k == on ? kPurple : kSoft, k == on ? kLilac : kEdge, 0.3f); fit(960, y + 14, names[k], 26, 780, kWhite, 'c'); fit(960, y + 50, who[k], 18, 780, k == on ? kGold : Color{206, 196, 236, 255}, 'c'); }
        two(1390, 884, T("Voltar"), T("Confirmar"), 230);
        if (hit(Back)) to(Screen::Modes);
        else if (hit(Ok) && on == 0) lookFor(g_quickMode);
        else if (hit(Ok)) { g_editing = false; g_rules.mode = uint8_t(g_quickMode); if (!last) g_rules.next = 0; pick(Screen::Create) = 1; to(Screen::Create); }
    }
    // Once, before anybody of another house can see this computer.
    void netScreen()
    {
        int &on = pick(Screen::Net); if (hit(Up) || hit(Down)) on = 1 - on;
        behind(0); dim(150); const Pop window; popup(470, 200, 980, 700, T("JOGAR PELA INTERNET"));
        globe(960, 334, 46); const char *const lines[] = {T("Cada um joga no seu PC, e quem cria a sala \u00E9 o servidor."), T("O jogo procura os outros jogadores sozinho, sem instalar nada."), T("Para isso, o endere\u00E7o da sua internet fica vis\u00EDvel para eles.")};
        for (int k = 0; k < 3; ++k) fit(960, 406 + 34.0f * k, lines[k], 19, 900, k == 2 ? kGold : kWhite, 'c');
        const char *const names[] = {T("Jogar pela internet"), T("S\u00F3 na minha rede")};
        const char *const who[] = {T("Com o mundo todo: amigos de outras casas e gente nova."), T("S\u00F3 com quem est\u00E1 na mesma casa, no mesmo roteador.")};
        for (int k = 0; k < 2; ++k) { const float y = 522 + 116.0f * k; plate(520, y, 880, 104, k == on ? kPurple : kSoft, k == on ? kLilac : kEdge, 0.3f); text(960, y + 18, names[k], 29, kWhite, Plain, 'c'); fit(960, y + 64, who[k], 22, 800, k == on ? kGold : Color{206, 196, 236, 255}, 'c'); }
        fit(960, 766, T("Para jogar s\u00F3 com amigos de outras casas: internet e uma sala com senha."), 18, 900, kWhite, 'c'); fit(960, 798, T("D\u00E1 para mudar depois em Seu perfil."), 16, 880, kGrey, 'c'); two(1390, 830, T("Voltar"), T("Confirmar"), 230);
        if (hit(Back)) { srroom::leave(); g_release = true; g_step = Step::Off; }
        else if (hit(Ok)) { g_internet = on == 0; keepProfile(); reachOut(); to(g_nick.empty() ? Screen::Name : Screen::Modes); }
    }
    void nameScreen()
    {
        static bool taken = false;
        if (g_nickTaken) { taken = true; g_nickTaken = false; }
        static std::string name; static int on = 0; static Screen before = Screen::Modes;
        if (static double seen = 0.0; now() - seen > 0.5) { name = g_nick; on = 0; before = g_after; seen = now(); } else seen = now();
        for (int c = GetCharPressed(); c > 0; c = GetCharPressed())
        {
            if (c >= 'a' && c <= 'z') c -= 32;
            if (((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) && name.size() < size_t(srroom::kNick)) { name += char(c); taken = false; }
        }
        if ((IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) && !name.empty()) { name.pop_back(); taken = false; }
        const bool keys = !std::strcmp(device(), "teclado");
        std::string other[3]; { const char *const ends[] = {"7", "BR", "X"}; for (int k = 0; k < 3; ++k) other[k] = name.substr(0, size_t(srroom::kNick) - std::strlen(ends[k])) + ends[k]; }
        static int idea = -1; // which of the other nicks is chosen
        if (!taken) idea = -1;
        else if (idea < 0) { if (keys ? (hit(Left) || hit(Right) || hit(Down)) : (hit(Down) && on >= 30)) { idea = 0; for (bool &h : g_hands.hit) h = false; } }
        else { if (hit(Left)) idea = (idea + 2) % 3; if (hit(Right)) idea = (idea + 1) % 3; if (hit(Up)) { idea = -1; g_hands.hit[Up] = false; } if (idea >= 0) g_hands.hit[Left] = g_hands.hit[Right] = g_hands.hit[Down] = g_hands.hit[Up] = false; }
        if (hit(Left)) on = on < 36 ? (on % 10 == 0 ? (on >= 30 ? 37 : on + 9) : on - 1) : on == 36 ? 35 : 36;
        if (hit(Right)) on = on < 36 ? (on == 35 ? 36 : on % 10 == 9 ? on - 9 : on + 1) : on == 36 ? 37 : 30;
        if (hit(Down)) on = on < 26 ? on + 10 : on < 28 ? 36 : on < 30 ? 37 : on < 36 ? on - 30 : on == 36 ? 6 : 8;
        if (hit(Up)) on = on >= 36 ? (on == 36 ? 26 : 28) : on >= 10 ? on - 10 : on < 6 ? on + 30 : on < 8 ? 36 : 37;
        behind(kProfile); dim(150); const Pop window; popup(540, 150, 840, 850, T("SEU NICK"));
        const float x0 = 580; const bool good = name.size() >= 3 && !taken;
        text(x0, 262, T("Como voc\u00EA quer aparecer para as pessoas?"), 22);
        box(x0, 312, 752, 84, {12, 15, 25, 255}, taken ? kBad : kPurple, 3);
        const float w = text(x0 + 28, 338, name, 32, kWhite, Slanted);
        if (std::fmod(now(), 1.0) < 0.6) box(x0 + 28 + (name.empty() ? 0.0f : w + 12), 328, 4, 52, kPure);
        char left[16]; std::snprintf(left, sizeof left, "%d/12", int(name.size())); text(x0 + 730, 344, left, 22, kGrey, Plain, 'r');
        if (taken) text(x0 + 626, 346, T("J\u00E1 tem dono"), 19, kBad, Plain, 'r');
        else if (good && name.size() < 10) { const float q = text(x0 + 626, 346, T("Pode usar"), 19, kGreen, Plain, 'r'); tick(x0 + 626 - q - 22, 355, 12); }
        const int lit = keys ? (name.empty() ? -1 : int(std::strchr(kGrid, name.back()) - kGrid)) : idea >= 0 ? -1 : on; // with the keyboard: the letter typed last
        for (int k = 0; k < 36; ++k)
        {
            const float x = x0 + 76.0f * (k % 10), y = 424 + 72.0f * (k / 10); const bool this1 = k == lit;
            box(x, y, 68, 62, this1 ? kPurple : Color{38, 45, 64, 255}, this1 ? Color{190, 150, 255, 255} : Color{66, 76, 100, 255}, 1.5f); text(x + 34, y + 19, std::string(1, kGrid[k]), 24, kWhite, Plain, 'c');
        }
        for (int k = 0; k < 2; ++k) { const float x = x0 + (k ? 608.0f : 456.0f); const bool this1 = lit == 36 + k; box(x, 640, 144, 62, this1 ? kPurple : Color{38, 45, 64, 255}, this1 ? Color{190, 150, 255, 255} : Color{66, 76, 100, 255}, 1.5f); text(x + 72, 662, k ? T("Limpar") : T("Apagar"), 17, kWhite, Plain, 'c'); }
        if (taken)
        {
            text(x0, 734, T("Outra pessoa j\u00E1 usa esse nick. Que tal um destes?"), 16, kGrey);
            for (int k = 0; k < 3; ++k) { box(x0 + 254.0f * k, 776, 244, 66, k == idea ? kPurple : kSoft, k == idea ? kLilac : Color{140, 96, 230, 255}, 2); text(x0 + 254.0f * k + 122, 798, other[k], srpaint::width(other[k], 22, Slanted) > 220 ? 17.0f : 22.0f, kWhite, Slanted, 'c'); }
        }
        else { text(x0, 734, keys ? T("Digite no teclado, de 3 a 12. No placar fica assim:") : T("Pode digitar no teclado tamb\u00E9m. No placar fica assim:"), 16, kGrey); raceRow(x0 + 52, 822, 1, name.empty() ? "..." : name, myLooks(), "00'00", true, -1); }
        const float bw = button(1340, 916, idea >= 0 ? T("Usar este") : T("Salvar"), keys || idea >= 0 ? Ok : Start, 'r', good || idea >= 0 ? kDark : Color{60, 62, 72, 255}); float bx = 1340 - bw - 34; if (!keys && idea < 0) bx -= button(bx, 916, T("Escolher"), Ok, 'r') + 34; button(bx, 916, T("Voltar"), Back, 'r');
        const Screen back = before == Screen::Room ? Screen::Modes : before;
        if (hit(Back)) { idea = -1; if (g_nick.empty()) { srroom::leave(); g_release = true; g_step = Step::Off; } else to(back); }
        else if (hit(Ok) && idea >= 0) { g_nick = other[idea]; idea = -1; taken = false; keepProfile(); to(back); }
        else if (hit(Start) || (hit(Ok) && keys)) { if (!good) note(taken ? T("Escolha outro nick") : T("O nick precisa de 3 letras ou mais")); else { g_nick = name; keepProfile(); to(back); } }
        else if (hit(Ok)) { if (on < 36) { if (name.size() < size_t(srroom::kNick)) name += kGrid[on]; } else if (on == 36) { if (!name.empty()) name.pop_back(); } else name.clear(); taken = false; }
    }
#include "sr_lobby_photo.inl"
#include "sr_lobby_title.inl"
    void profileScreen()
    {
        int &on = pick(Screen::Profile); constexpr int rows = 7;
        if (hit(Up)) on = (on + rows - 1) % rows;
        if (hit(Down)) on = (on + 1) % rows;
        srpeople::look(true); const auto &p = srpeople::me(); int friends = 0; for (const auto &f : srpeople::friends()) friends += !f.asked;
        dotMe(); stage(sight(VProfile)); banner(T("SEU PERFIL"), T("\u00C9 assim que os outros veem voc\u00EA"));
        {
            const Slide s(-420, 0, in(1)); constexpr float y = 212, h = 228; const float w = wideAt(y, h); srpaint::slat(X0, y, w, h, kD0, {84, 44, 150, 255}, kSun, 3); visage(myLooks(), X0 + 76, y + 20, 188); const bool named = opened(g_title).which > 0; fitted(X0 + 286, y + (named ? 28.0f : 44.0f), g_nick, 36, w - 300, kWhite, Slanted, 'l', true); if (named) titled(X0 + 274, y + 82, g_title, 21, w - 300);
            const std::string land = srlands::name(myLand()); fitted(X0 + 272, y + (named ? 120.0f : 104.0f), land.empty() ? std::string(T("\u00C9 assim que te veem")) : land, 16, w - 290, kPale); const float low = y + (named ? 152.0f : 146.0f); float x = X0 + 256; if (p.place > 0) x += pill(x, low, F("{0} no rank", p.place), kSun, 'l', 14) + 12; pill(x, low, F(friends == 1 ? "{0} amigo" : "{0} amigos", friends), kLime, 'l', 14);
        }
        const std::string names[] = {T("Mudar o nick"), T("T\u00EDtulo de jogador"), T("Usar foto do jogo"), T("Usar minha foto"), T("Editar a foto"), g_internet == 1 ? T("Internet: ligada") : T("Internet: desligada"), g_land ? T("Meu pa\u00EDs no mapa: aparece") : T("Meu pa\u00EDs no mapa: escondido")}; static const Icon icons[] = {IMan, ICup, IPair, IPlus, ILens, ISteps, IBolt}; static const Color colours[] = {kWhite, kSun, kLime, kSky, kSun, kLime, kSky};
        for (int k = 0; k < rows; ++k)
        {
            const Slide s(-420, 0, in(2 + k)); constexpr float h = 64; const float y = 460 + 72.0f * float(k), w = wideAt(y, h); const bool this1 = k == on, can = k != 4 || srphoto::mine(); slab(X0, y, w, h, this1); icon(icons[k], X0 + 62, y + h / 2, 18, !can ? kFaint : this1 ? kWhite : colours[k]);
            fitted(X0 + 108, y + 23, names[k], 18.5f, w - 190, can ? kWhite : kFaint); if ((k == 2 && !g_own) || (k == 3 && g_own)) tick(X0 + w - 62, y + h / 2, 12); chevron(X0 + w - 22 + (this1 ? 3.0f * float(std::sin(now() * 6.0)) : 0.0f), y + h / 2, 9);
        }
        { const Slide s(0, 110, in(7)); float x = 56; x += button(x, 988, T("Voltar"), Back) + 34; button(x, 988, T("Confirmar"), Ok); }
        corner(T("SUA HIST\u00D3RIA"), T("Corridas com 2 pessoas ou mais contam."));
        const std::pair<std::string, const char *> boxes[] = {{number(int(p.races)), T("Corridas")}, {number(int(p.wins)), T("Vit\u00F3rias")}, {number(int(p.points)), T("Pontos")}, {p.place > 0 ? number(p.place) : "-", T("Lugar no rank")}}; const Color tones[] = {kSky, kSun, kLime, kHot};
        for (int k = 0; k < 4; ++k) { const Slide s(0, 160, in(2 + k)); const float x = 930 + 236.0f * float(k); box(x, 776, 220, 118, {16, 15, 40, 238}, {150, 110, 240, 255}, 2, 16); fitted(x + 110, 800, boxes[k].first, 42, 196, tones[k], Slanted, 'c'); fitted(x + 110, 862, boxes[k].second, 14.5f, 196, kPale, Plain, 'c'); }
        {
            const Slide s(0, 160, in(6)); const float x = card(918, 128, {150, 64, 255, 255}, 930, 932); int count; const Pilot *const all = pilots(count); const int car = std::max(0, g_last); srgarage::show(17, car, dressed(car, g_coat), srgarage::Small, 0, x - 18, 926, 196, 110); fitted(x + 190, 932, F("Seu carro: {0}", modelOf(car, dressed(car, g_coat))), 19, 670, kWhite);
            const char *const says = on == 1 ? T("Fica embaixo do seu nick nas salas. Voc\u00EA escolhe o t\u00EDtulo, o estilo e a cor.") : on == 6 ? (g_land ? T("Os outros veem s\u00F3 o seu pa\u00EDs no planeta, nunca a cidade nem o endere\u00E7o.") : T("Voc\u00EA aparece nas listas, mas fora do mapa.")) : on == 5 ? (g_internet == 1 ? T("Joga com pessoas de outras casas. O endere\u00E7o da sua internet fica vis\u00EDvel.") : T("S\u00F3 com quem est\u00E1 na mesma casa, no mesmo roteador.")) : on == 3 ? (!srphoto::mine() ? T("Abre uma janela para escolher uma foto do seu computador.") : !g_own ? T("Volta a usar a foto que voc\u00EA j\u00E1 colocou.") : T("Abre uma janela para escolher outra foto do seu computador.")) : on == 4 ? (srphoto::mine() ? T("Mude o tamanho, o giro, o brilho e a cor da borda da sua foto.") : T("Primeiro escolha uma foto em Usar minha foto.")) : T("O rosto pode ser diferente do piloto que voc\u00EA usa na corrida.");
            folded(x + 190, 1000, says, 15.5f, 670, kPale);
        }
        if (choosing()) return; // the window of Windows is open, or has just answered
        if (hit(Back)) to(Screen::Modes);
        else if (hit(Ok))
        {
            if (on == 0) { g_after = Screen::Profile; to(Screen::Name); }
            else if (on == 1) { g_trying = opened(g_title); g_titleRow = 0; to(Screen::Title); }
            else if (on == 2) { pick(Screen::Faces) = g_face; to(Screen::Faces); }
            else if (on == 3) { if (srphoto::mine() && !g_own) { g_own = true; keepProfile(); note(T("A sua foto est\u00E1 em uso")); } else srphoto::choose(); }
            else if (on == 4) { if (srphoto::mine()) { srphoto::begin(); pick(Screen::Photo) = PZoom; g_moving = false; to(Screen::Photo); } else note(T("Primeiro escolha uma foto em Usar minha foto.")); }
            else if (on == 5) { g_internet = g_internet == 1 ? 0 : 1; keepProfile(); reachOut(); }
            else { g_land = !g_land; keepProfile(); }
        }
    }
    void facesScreen()
    {
        int &on = pick(Screen::Faces);
        if (hit(Left)) on = (on + 24) % 25;
        if (hit(Right)) on = (on + 1) % 25;
        if (hit(Up)) on = on >= 7 ? on - 7 : std::min(24, on + 21);
        if (hit(Down)) on = on + 7 < 25 ? on + 7 : on < 21 ? 24 : on % 7;
        behind(kProfile); dim(150); const Pop window; popup(470, 110, 1000, 860, T("FOTOS DO JOGO")); text(520, 198, T("Escolha um rosto do jogo para o seu perfil"), 22);
        for (int k = 0; k < 25; ++k)
        {
            const float x = 524 + 130.0f * (k % 7), y = 246 + 140.0f * (k / 7);
            if (k == on) box(x - 9, y - 9, 128, 128, {90, 38, 172, 255}, kLilac, 3, 10);
            visage(k, x, y, 110);
            if (k == g_face && !g_own) { disc(x + 100, y + 100, 18, kDark, kGreen); tick(x + 100, y + 100, 11); }
        }
        int count; const Pilot *all = pilots(count);
        text(1080, 706, all[on].name, 26, kWhite, Slanted); text(1080, 752, T("Pode ser um rosto diferente"), 16, kGrey); text(1080, 778, T("do piloto da corrida."), 16, kGrey);
        two(1410, 894, T("Voltar"), T("Usar esta"), 230);
        if (hit(Back)) to(Screen::Profile); else if (hit(Ok)) { g_face = on; g_own = false; keepProfile(); to(Screen::Profile); }
    }
    // What an option means, in up to four lines below its name.
    float wrapped(float cx, float y, const std::string &words, float cap, float wide, float step, Color color)
    {
        std::string line; size_t at = 0;
        while (at <= words.size())
        {
            size_t end = words.find(' ', at); if (end == std::string::npos) end = words.size();
            const std::string word = words.substr(at, end - at), more = line.empty() ? word : line + " " + word;
            if (!line.empty() && srpaint::width(more, cap) > wide) { text(cx, y, line, cap, color, Plain, 'c', true); y += step; line = word; } else line = more;
            at = end + 1;
        }
        if (!line.empty()) { text(cx, y, line, cap, color, Plain, 'c', true); y += step; }
        return y;
    }
    std::string songOf(int music) { return music == 0 ? std::string(T("Do jogo")) : music == 1 ? std::string(T("Sorteada entre as novas")) : std::string(srsongs::name(music - 1)); }
    std::string means(int on, const srroom::Rules &r)
    {
        const char *const track[] = {T("Pista met\u00E1lica e iluminada, com rampas que se cruzam no alto."), T("Deserto colorido com esfinge, palmeiras e uma volta enorme no ar."), T("Montanhas de neve e gelo, com curvas largas."), T("Est\u00E1dio coberto por uma c\u00FApula: l\u00E1 dentro n\u00E3o chove nem neva."), T("Cidade cheia de letreiros e luzes, com a torcida dos dois lados."), T("Base de foguetes no meio das rochas, com uma volta completa no ar.")}, *const route[] = {T("A volta mais curta da pista: corrida r\u00E1pida e disputada."), T("O meio-termo: nem curta, nem longa."), T("A volta mais comprida da pista: a corrida demora mais.")}, *const level[] = {T("A mais lenta. Boa para conhecer as pistas."), T("Mais r\u00E1pida que a categoria 1."), T("Muito r\u00E1pida: exige reflexo nas curvas."), T("Espelho: a pista aparece invertida, o que era esquerda vira direita.")};
        const char *const sky[] = {T("Cada corrida sorteia o tempo, igual para todos, e ele pode mudar no meio."), T("C\u00E9u aberto e pista seca."), T("C\u00E9u fechado, sem chuva: pista seca."), T("Chuva a corrida inteira, pista molhada e reflexos."), T("C\u00E9u escuro com as luzes da pista acesas."), T("Noite, chuva e raios: a mais dif\u00EDcil de enxergar."), T("Neblina na pista: o que est\u00E1 longe some."), T("O c\u00E9u original de cada pista, sem chuva nem neve."), T("Neve caindo de leve e acumulando na pista."), T("Neve \u00E0 noite, com as luzes da pista acesas."), T("Neve forte com vento."), T("Neblina e chuva juntas: pista molhada e pouca vis\u00E3o.")};
        const char *const why[][2] = {{T("N\u00E3o aparece na lista de salas:"), T("s\u00F3 entra quem tiver o c\u00F3digo.")}, {T("Aparece na lista de salas"), T("e qualquer pessoa pode entrar.")}, {T("Aparece na lista com um cadeado"), T("e s\u00F3 entra quem souber a senha.")}};
        const char *const then[][2] = {{T("Quando a corrida acaba, o jogo sorteia"), T("outra pista e outro trajeto.")}, {T("As pr\u00F3ximas corridas s\u00E3o nesta"), T("mesma pista, at\u00E9 voc\u00EA trocar.")}};
        switch (on)
        {
        case 0: return T("\u00C9 o nome que os outros veem na lista de salas.");
        case 1: return r.mode == srroom::kSurvival ? T("Quem explode est\u00E1 fora, e o \u00FAltimo carro inteiro vence. As batidas machucam mais a cada minuto, e em 3 minutos acaba.") : r.mode == srroom::kChampionship ? T("Quatro corridas em pistas diferentes. Cada chegada vale pontos, de 14 para o 1\u00BA at\u00E9 0 para o 8\u00BA, e quem somar mais \u00E9 o campe\u00E3o.") : T("Uma corrida com 8 carros. Vence quem cruzar a linha primeiro; os bots completam as vagas.");
        case 2: return r.track >= kFirstSpace ? aboutSpace(r.track) : track[r.track];
        case 3: if (r.track >= kFirstSpace) return T(r.route % 6 >= 3 ? "Todos correm no sentido contr\u00E1rio." : "Todos correm no sentido normal da pista.");
            return std::string(route[r.route % 3]) + (r.route % 6 >= 3 ? std::string(" ") + T("Todos correm no sentido contr\u00E1rio.") : std::string());
        case 4: if (r.mode == srroom::kSurvival) return T("Aqui n\u00E3o se conta volta: a partida acaba quando sobra um carro, ou em 3 minutos."); return T("Quantas vezes todos passam pela linha. Mais voltas, corrida mais longa.");
        case 5: return level[r.level % 4];
        case 6: return r.track >= kFirstSpace ? T(kAirSays[airOf(r.weather)]) : sky[skyOf(r.weather)];
        case 7: return r.music == 0 ? T("As m\u00FAsicas originais do jogo, como sempre foram.") : r.music == 1 ? T("Cada corrida sorteia uma das cinco m\u00FAsicas novas, a mesma para todos.") : T("Uma m\u00FAsica nova, feita para este jogo. Voc\u00EA j\u00E1 est\u00E1 ouvindo um trecho.");
        case 8: return r.physics ? T("O carro anda como no jogo de PS2: mais solto e escorregadio.") : T("Responde mais r\u00E1pido, segura melhor nas curvas e balan\u00E7a menos. A velocidade m\u00E1xima \u00E9 a mesma.");
        case 9: if (r.mode == srroom::kChampionship) return T("No campeonato as quatro corridas s\u00E3o sempre em pistas diferentes."); return std::string(then[r.next % 2][0]) + " " + then[r.next % 2][1];
        default: return std::string(why[r.open % 3][0]) + " " + why[r.open % 3][1];
        }
    }
    void createScreen()
    {
        int &on = pick(Screen::Create); const int rows = g_rules.open == 2 ? 12 : 11; // the first line: its name; the last: its password
        on = std::min(on, rows - 1);
        if (hit(Up)) on = (on + rows - 1) % rows;
        if (hit(Down)) on = (on + 1) % rows;
        static double other = -1.0; static int side = 1;
        if (const int by = hit(Left) ? -1 : hit(Right) ? 1 : 0)
        {
            srroom::Rules &r = g_rules;
            switch (on) { case 0: case 11: break; case 1: turn(r.mode, by, srroom::kModeCount); if (r.mode == srroom::kChampionship) r.next = 0; break; case 2: { static int full = -1; const bool was = r.track >= kFirstSpace; turn(r.track, by, srroom::kTrackKinds); if (was != (r.track >= kFirstSpace)) r.weather = 0; if (r.track >= 7) { if (full < 0) full = r.laps; r.laps = 0; } else if (full >= 0) { r.laps = uint8_t(full); full = -1; } } if (r.track >= kFirstSpace) r.route = r.route >= 3 ? 3 : 0; other = now(); side = by; break; case 3: if (r.track >= kFirstSpace) r.route = r.route >= 3 ? 0 : 3; else turn(r.route, by, 6); break; case 4: if (r.mode == srroom::kSurvival) note(T("A sobreviv\u00EAncia n\u00E3o tem voltas: acaba em 3 minutos")); else turn(r.laps, by, 5); break; case 5: turn(r.level, by, 4); break; case 6: if (r.track >= kFirstSpace) { r.weather = uint8_t(airOf(r.weather)); turn(r.weather, by, 5); r.weather = uint8_t(r.weather + 12); } else { r.weather = uint8_t(skyOf(r.weather)); turn(r.weather, by, 12); } break; case 7: turn(r.music, by, srsongs::kSongs + 2); break; case 8: turn(r.physics, by, 2); break; case 9: if (r.mode == srroom::kChampionship) note(T("No campeonato cada corrida \u00E9 em uma pista")); else turn(r.next, by, 2); break; default: turn(r.open, by, 3); }
        }
        const srroom::Rules &r = g_rules; const std::string name = g_roomName.empty() ? F("Sala de {0}", g_nick) : g_roomName;
        dotMe(); if (srroom::view().in) dotsOf(srpeople::around(), 6); stage(sight(srroom::view().in ? VRoom : VList)); banner(g_editing ? T("REGRAS DA SALA") : T("CRIAR SALA"), T("Voc\u00EA \u00E9 o dono e escolhe as regras"));
        const char *const who[] = {T("S\u00F3 com c\u00F3digo"), T("Qualquer um"), T("Com senha")};
        const std::string v[12] = {name, modeName(r.mode), F("Pista {0}", r.track + 1), routeOf(r.track, r.route), r.mode == srroom::kSurvival ? std::string(T("Sem voltas")) : number(r.laps + 1), F("Categ. {0}", r.level + 1), weatherOf(r.track, r.weather), songOf(r.music), r.physics ? T("Original") : T("Melhorada"), r.next ? T("Sempre a mesma") : T("Sorteada"), who[r.open % 3], g_roomPass.empty() ? T("Escolha a senha") : g_roomPass};
        const char *const names[12] = {T("Nome da sala"), T("Modo"), T("Pista"), T("Trajeto"), T("Voltas"), T("Categoria"), T(r.track >= kFirstSpace ? "Tempestade" : "Clima"), T("M\u00FAsica"), T("F\u00EDsica"), T("Pr\u00F3xima pista"), T("Quem entra"), T("Senha")};
        { const Slide s(-420, 0, in(0)); constexpr float y = 190, h = 58; const float w = wideAt(y, h); slab(X0, y, w, h, on == 0); fitted(X0 + 44, y + 21, names[0], 16, 230, on == 0 ? kBright : kPale); fitted(X0 + w - 8, y + 19, name, 20, w - 320, kWhite, Plain, 'r'); }
        {
            const Slide s(-420, 0, in(1)); group(264, T("MODO")); constexpr float y = 290, h = 108; const float w = (edge(y + h) - X0 - 34 - 24) / 3;
            for (int k = 0; k < 3; ++k) { const float x = X0 + float(k) * (w + 12); const bool this1 = k == r.mode; if (this1) srpaint::slat(x, y, w, h, kV0, kV1, on == 1 ? kPure : kVl, on == 1 ? 3.0f : 2.0f, on == 1 ? Color{150, 70, 255, 235} : kNone); else slab(x, y, w, h); icon(modeIcon(k), x + w / 2 + 24, y + 40, 26, this1 ? kWhite : modeLight(k)); fitted(x + w / 2 + 6, y + 80, modeName(k), 15.5f, w - 26, kWhite, Plain, 'c'); }
        }
        group(416, T("REGRAS")); const int lines = rows - 2; const float step = lines > 9 ? 51.5f : 57.0f, h = lines > 9 ? 45.0f : 49.0f;
        for (int k = 2; k < rows; ++k)
        {
            const Slide s(-420, 0, k == 11 ? 1.0f : in(k)); const float y = 442 + step * float(k - 2), w = wideAt(y, h), q = X0 + w - 158, m = y + h / 2; const bool this1 = k == on; slab(X0, y, w, h, this1); fitted(X0 + 40, m - 8.5f, names[k], 17, w - 350, this1 ? kWhite : kBright);
            { const Slide n(this1 ? 22.0f * float(g_way) : 0.0f, 0, this1 ? chosen(0.14) : 1.0f); fitted(q, m - 9, k == 2 ? std::string(kTracks[r.track % srroom::kTrackKinds]) : v[k], 18, 236, k == 10 ? (r.open == 0 ? kSun : r.open == 1 ? kLime : kSun) : kWhite, Plain, 'c'); } if (k != 11) { const float n = this1 ? 2.5f * float(std::sin(now() * 6.0)) : 0.0f; chevron(q - 138 - n, m, 8, kPure, true); chevron(q + 138 + n, m, 8); }
        }
        {
            // The option that is chosen, by its name and what it is now, and what that means; beside it the track.
            const Slide s(0, 260, in(3)); const float t = since(other, 0.0, 0.26); card(838, 208, kSun); photo(r.track, 1046, 856, 306, 172); push(0, 0, t); photo(r.track, 1046, 856, 306, 172); pop(); box(1046, 856, 306, 172, kNone, kVl, 2); shape({{1046, 988}, {1352, 988}, {1352, 1028}, {1046, 1028}}, {8, 10, 20, 170}); { const Slide n(60.0f * float(side), 0, t); track(r.track, 1052, 950, 74); fitted(1134, 1000, kTracks[r.track], 18, 210, kWhite, Slanted, 'l', true); }
            static int told = -1; static std::string was; static double at = 0.0; const std::string is = v[on]; if (told != on || was != is) { told = on; was = is; at = now(); }
            const float lit = since(at, 0.0, 0.22); fitted(1376, 856, names[on], 14.5f, 300, kSun, Slanted); static const int choices[] = {0, 3, 6, 6, 5, 4, 12, srsongs::kSongs + 2, 2, 2, 3, 0}; const int of[] = {0, r.mode, r.track, r.route, r.laps, r.level, skyOf(r.weather), r.music, r.physics, r.next, r.open, 0};
            const bool out = r.track >= kFirstSpace; const int all_ = on == 2 ? srroom::kTrackKinds : on == 3 && out ? 2 : on == 6 && out ? 5 : choices[on], own_ = on == 3 && out ? int(r.route >= 3) : on == 6 && out ? airOf(r.weather) : of[on];
            for (int k = 0; k < all_; ++k) disc(1838 - 15.0f * float(all_ - 1 - k), 864, k == own_ ? 5.5f : 3.5f, k == own_ ? kSun : kFaint);
            push(18.0f * (1.0f - lit), 0, lit); fitted(1376, 882, on == 2 ? std::string(kTracks[r.track % srroom::kTrackKinds]) : is, 24, 460, kWhite, Slanted); { const std::string said = means(on, r); float cap = 16; const auto lines_ = [&](float c) { int n = 1; float x = 0; size_t i = 0; while (i <= said.size()) { size_t e = said.find(' ', i); if (e == std::string::npos) e = said.size(); const float w = srpaint::width(said.substr(i, e - i), c); if (x > 0 && x + c * 0.4f + w > 456) { ++n; x = w; } else x += (x > 0 ? c * 0.4f : 0) + w; i = e + 1; } return n; }; while (cap > 11 && lines_(cap) > (cap > 14 ? 4 : 5)) cap -= 0.5f; aside(1376, 922, said, cap, 462, cap * 1.62f, {226, 216, 250, 255}); } pop();
        }
        srsongs::listen(on == 7 && r.music >= 2 ? r.music - 1 : 0);
        live(); const bool writing = on == 0 || on == 11;
        { const Slide s(0, 110, in(7)); float x = 56; x += button(x, 988, T("Voltar"), Back) + 20; if (writing) x += button(x, 988, T("Escrever"), Ok) + 20; button(x, 988, g_editing ? T("Salvar") : T("Criar sala"), writing ? Start : Ok); }
        if (hit(Back)) to(g_editing ? Screen::Room : Screen::Modes);
        else if (writing && hit(Ok)) { g_what = on == 0 ? What::RoomName : What::RoomPass; g_word = on == 0 ? g_roomName : g_roomPass; pick(Screen::Word) = 0; while (GetCharPressed() > 0) {} to(Screen::Word); }
        else if (hit(Ok) || (writing && hit(Start)))
        {
            if (r.open == 2 && g_roomPass.size() < 3) { on = 11; g_selAt = now(); note(T("Escolha a senha da sala primeiro")); return; }
            if (g_editing) srroom::rules(g_rules, g_roomName, g_roomPass); else { g_car = -1; g_ready = false; g_quick = false; srroom::create(g_rules, g_roomName, g_roomPass, self()); }
            if (srroom::view().in) to(Screen::Room);
        }
    }
    // Each mode has its colour, so that one sees at once what a room plays.
    Color modeColour(int mode) { return mode == srroom::kSurvival ? Color{186, 34, 42, 255} : mode == srroom::kChampionship ? Color{176, 116, 10, 255} : Color{28, 92, 190, 255}; }
    void modeTag(float x, float y, float w, float h, int mode)
    {
        const std::string name = modeName(mode); float cap = 17; while (cap > 10 && srpaint::width(name, cap) > w - 34) cap -= 0.5f;
        shape({{x + 9, y}, {x + w, y}, {x + w - 9, y + h}, {x, y + h}}, modeColour(mode), {255, 255, 255, 150}, 1.5f); text(x + w / 2, y + h / 2 - cap / 2, name, cap, kPure, Plain, 'c');
    }
    // The rooms that can be found, those with a password too.
    void listScreen()
    {
        srroom::browse(true); srpeople::look(true); static int only = -1; int &on = pick(Screen::List); static uint64_t chosenRoom = 0; static int top = 0; // only: rooms of this mode, -1 all of them
        if (hit(Left) || hit(Right)) { only = (only + 1 + (hit(Right) ? 1 : 3)) % 4 - 1; top = 0; }
        std::vector<srroom::Found> all; for (const auto &f : srroom::rooms()) if (only < 0 || f.rules.mode == only) all.push_back(f);
        const int n = int(all.size());
        for (int k = 0; k < n; ++k) if (all[size_t(k)].id == chosenRoom) on = k; // the line stays on its room when others come and go
        if (n) { if (hit(Up)) on = (on + n - 1) % n; if (hit(Down)) on = (on + 1) % n; }
        on = std::clamp(on, 0, std::max(0, n - 1)); chosenRoom = n ? all[size_t(on)].id : 0;
        constexpr int seen = 7; top = std::clamp(top, std::max(0, on - seen + 1), on); top = std::min(top, std::max(0, n - seen));
        dotMe(); for (int k = 0; k < n && g_dots.size() < 7u; ++k) { const auto &f = all[size_t(k)]; for (const auto &p : srpeople::around()) if (p.nick == f.host && !p.land.empty()) { Dot d; d.id = f.id; d.nick = roomName(f.name, f.host, f.quick); d.more = number(f.people) + "/8"; dot(d, p.land); break; } }
        stage(sight(VList), chosenRoom); banner(T("PROCURAR SALAS"), {}, number(int(srroom::rooms().size())));
        {
            const Slide s(-420, 0, in(0)); const char *const tabs[] = {T("Todas"), modeName(0), modeName(1), modeName(2)}; float full = 0, cap = 13.5f; const auto wide = [&] { full = 0; for (const char *const t : tabs) full += srpaint::width(t, cap) + 46; return full; }; while (cap > 9 && wide() > edge(174) - 252 - 50) cap -= 0.25f;
            float x = 252; for (int k = 0; k < 4; ++k) { const float w = srpaint::width(tabs[k], cap) + 36; const bool this1 = k == only + 1; plate(x, 136, w, 38, this1 ? kV1 : kD0, this1 ? kVl : kLn, 0.38f, false); text(x + w / 2 + 7, 155 - cap / 2, tabs[k], cap, this1 ? kWhite : kPale, Plain, 'c'); x += w + 10; }
        }
        for (int k = 0; k < seen; ++k)
        {
            const int i = top + k; if (i >= n) break; constexpr float h = 94; const float y = 212 + 107.0f * float(k), w = wideAt(y, h), r = X0 + w; const srroom::Found &f = all[size_t(i)]; const bool this1 = i == on, full = f.people >= 8; const int mode = f.rules.mode;
            const Slide s(-500, 0, std::min(in(1 + k), fresh("sala " + std::to_string(f.id), 0.32))); slab(X0, y, w, h, this1); icon(modeIcon(mode), X0 + 70, y + h / 2, 25, this1 ? kWhite : modeLight(mode));
            const float z = fitted(X0 + 122, y + 24, roomName(f.name, f.host, f.quick), 20, w - 122 - 176 - (f.locked ? 40 : 0), kWhite); if (f.locked) lock(X0 + 122 + z + 14, y + 15, 32); fitted(X0 + 112, y + 60, std::string(modeName(mode)) + " \u00B7 " + kTracks[f.rules.track % srroom::kTrackKinds] + " \u00B7 " + f.host, 13, w - 112 - 236, this1 ? kBright : kPale);
            for (int q = 0; q < 8; ++q) box(r - 148 + 15.0f * float(q), y + 24, 11, 20, q < f.people ? full ? kHot : kSun : Color{70, 60, 120, 255}, kNone, 0, 2);
            const Color b = bars(r - 94, y + 57, f.ping, 18); text(r - 18, y + 61, f.ping < 0 ? "..." : number(f.ping), 13, b, Plain, 'r'); text(r - 108, y + 60, number(f.people) + "/8", 14.5f, kWhite, Plain, 'r'); pill(r - 156, y + 52, full ? T("Cheia") : f.racing ? T("Correndo") : f.locked ? T("Com senha") : T("Aberta"), full ? kHot : f.racing ? kSky : f.locked ? kSun : kLime, 'r', 11.5f, 120);
        }
        corner(T("SALAS PELO MUNDO"), n ? T("O planeta gira at\u00E9 a sala escolhida") : T("Procurando salas..."));
        if (!n)
        {
            const Slide s(0, 40, in(5)); const float cx = X0 + wideAt(430, 60) / 2 + 20, turned = float(std::fmod(now() * 0.55, 1.0)); ring(cx, 420, 74, 16, 0, 1, {52, 46, 100, 255}, 12); for (int k = 0; k < 4; ++k) { const float f = std::fmod(turned + float(k) / 12.0f, 1.0f); const int q = int(f * 12); ring(cx, 420, 74, 16, float(q) / 12.0f, float(q + 1) / 12.0f, {190, 130, 255, static_cast<unsigned char>(110 + 45 * k)}, 12); }
            fitted(cx, 540, T("Procurando salas..."), 28, 700, kWhite, Plain, 'c'); fitted(cx, 596, T("Nenhuma sala apareceu ainda."), 19, 660, kPale, Plain, 'c'); fitted(cx, 628, T("Crie a sua, ou jogue uma partida r\u00E1pida."), 19, 640, kPale, Plain, 'c');
        }
        else
        {
            const Slide s(0, 200, in(4)); const srroom::Found &f = all[size_t(on)]; const float x = card(872, 174, modeLight(f.rules.mode)), t = chosen(0.24); push(30 * (1.0f - t), 0, t); photo(f.rules.track, x - 4, 890, 246, 138); box(x - 4, 890, 246, 138, kNone, kVl, 2); track(f.rules.track, x, 966, 62); const float q = x + 268, w = 1846 - q; const srroom::Rules &r = f.rules;
            fitted(q, 890, roomName(f.name, f.host, f.quick), 23, w, kWhite); fitted(q, 926, std::string(modeName(r.mode)) + " \u00B7 " + kTracks[r.track % srroom::kTrackKinds] + " \u00B7 " + routeOf(r.track, r.route), 15.5f, w, kPale); fitted(q, 953, (r.mode == srroom::kSurvival ? std::string(T("Sem voltas")) : F(r.laps % 5 ? "{0} voltas" : "{0} volta", r.laps % 5 + 1)) + " \u00B7 " + F("Categ. {0}", r.level % 4 + 1) + " \u00B7 " + weatherOf(r.track, r.weather), 15.5f, w, kPale); fitted(q, 980, std::string(T("F\u00EDsica")) + ": " + (r.physics ? T("Original") : T("Melhorada")), 15.5f, w, kPale);
            fitted(q, 1011, f.people >= 8 ? T("Essa sala est\u00E1 cheia.") : f.locked ? T("Essa sala pede senha.") : f.racing ? T("Est\u00E3o correndo: voc\u00EA espera na sala.") : T("Pode entrar!"), 16.5f, w, f.people >= 8 ? kHot : f.locked || f.racing ? kSun : kLime); pop();
        }
        { const Slide s(0, 110, in(7)); float x = 56; x += button(x, 988, T("Voltar"), Back) + 14; if (n) x += button(x, 988, T("Entrar"), Ok) + 14; button(x, 988, T("Criar sala"), Square); }
        if (hit(Back)) to(Screen::Modes);
        else if (hit(Square)) { g_editing = false; pick(Screen::Create) = 1; to(Screen::Create); }
        else if (hit(Ok) && n)
        {
            g_target = all[size_t(on)];
            if (g_target.people >= 8) note(T("Essa sala est\u00E1 cheia"));
            else if (g_target.locked) { g_what = What::JoinPass; g_word.clear(); pick(Screen::Word) = 0; while (GetCharPressed() > 0) {} to(Screen::Word); }
            else { g_car = -1; g_ready = false; g_quick = false; srroom::enter(g_target, {}, self()); g_searching = now(); to(Screen::Search); }
        }
    }
    void peopleScreen();
    // Writing: the name of the room, its password, the password of somebody's room.
    void wordScreen()
    {
        const bool ofCar = g_what == What::CarName, title = g_what == What::RoomName || ofCar; const int most = ofCar ? kCarName : title ? srroom::kName : 12; int &on = pick(Screen::Word);
        for (int c = GetCharPressed(); c > 0; c = GetCharPressed())
        {
            g_byKeys = 1;
            if ((!title || g_word.empty()) && c >= 'a' && c <= 'z') c -= 32; // a name begins with a capital
            if (srpaint::count(g_word) >= most || (title ? !writes(c) || (c == ' ' && g_word.empty()) : !((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')))) continue;
            if (c < 128) g_word += char(c); else { g_word += char(0xC0 | (c >> 6)); g_word += char(0x80 | (c & 63)); }
        }
        const auto shorter = [] { while (g_word.size() > 1 && (static_cast<unsigned char>(g_word.back()) & 0xC0) == 0x80) g_word.pop_back(); if (!g_word.empty()) g_word.pop_back(); };
        if (IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) shorter();
        const bool keys = !std::strcmp(device(), "teclado");
        // The letters, and under them: space, one less, none.
        if (hit(Left)) on = on < 36 ? (on % 10 == 0 ? (on >= 30 ? 38 : on + 9) : on - 1) : on == 36 ? 35 : on - 1;
        if (hit(Right)) on = on < 36 ? (on == 35 ? 36 : on % 10 == 9 ? on - 9 : on + 1) : on == 38 ? 30 : on + 1;
        if (hit(Down)) on = on < 26 ? on + 10 : on < 30 ? (on < 27 ? 36 : on < 29 ? 37 : 38) : on < 36 ? on - 30 : on == 36 ? 6 : on == 37 ? 7 : 9;
        if (hit(Up)) on = on >= 36 ? (on == 36 ? 26 : on == 37 ? 27 : 29) : on >= 10 ? on - 10 : on < 6 ? on + 30 : on < 7 ? 36 : on < 9 ? 37 : 38;
        const bool friend_ = g_what == What::Friend; still(ofCar ? garageScreen : friend_ ? peopleScreen : g_what == What::JoinPass ? listScreen : createScreen); dim(150);
        const Pop window; popup(540, 180, 840, 760, friend_ ? T("ADICIONAR AMIGO") : ofCar ? T("NOME DO CARRO") : title ? T("NOME DA SALA") : g_what == What::RoomPass ? T("SENHA DA SALA") : T("SALA COM SENHA"));
        const float x0 = 580; const bool good = title || g_word.size() >= 3;
        text(x0, 292, friend_ ? T("Escreva o nome da pessoa no jogo") : ofCar ? T("Que nome o seu carro vai ter?") : title ? T("Que nome a sua sala vai ter?") : g_what == What::RoomPass ? T("S\u00F3 entra quem souber essa senha") : T("Escreva a senha da sala"), 22);
        box(x0, 342, 752, 84, {12, 15, 25, 255}, kPurple, 3); float cap = 28; while (cap > 14 && srpaint::width(g_word, cap) > 600) cap -= 0.5f;
        const float w = g_word.empty() ? 0.0f : text(x0 + 28, 384 - cap / 2, g_word, cap); if (g_word.empty() && title) text(x0 + 44, 372, ofCar ? F("Carro {0}", g_slot + 1) : F("Sala de {0}", g_nick), 24, {104, 114, 138, 255});
        if (std::fmod(now(), 1.0) < 0.6) box(x0 + 28 + (g_word.empty() ? 0.0f : w + 10), 358, 4, 52, kPure);
        text(x0 + 730, 374, number(srpaint::count(g_word)) + "/" + number(most), 22, kGrey, Plain, 'r');
        const char last = g_word.empty() ? 0 : g_word.back() >= 'a' && g_word.back() <= 'z' ? char(g_word.back() - 32) : g_word.back(); const char *const there = last ? std::strchr(kGrid, last) : nullptr;
        const int lit = keys ? (there ? int(there - kGrid) : -1) : on;
        const auto key = [&](float x, float y, float wide, const std::string &t, float size, bool this1) { box(x, y, wide, 62, this1 ? kPurple : Color{38, 45, 64, 255}, this1 ? Color{190, 150, 255, 255} : Color{66, 76, 100, 255}, 1.5f); text(x + wide / 2, y + 31 - size / 2, t, size, kWhite, Plain, 'c'); };
        for (int k = 0; k < 36; ++k) key(x0 + 76.0f * (k % 10), 456 + 72.0f * (k / 10), 68, std::string(1, kGrid[k]), 24, k == lit);
        const char *const more[] = {T("Espa\u00E7o"), T("Apagar"), T("Limpar")}; for (int k = 0; k < 3; ++k) key(x0 + 456 + 101.0f * k, 672, 94, more[k], 14, lit == 36 + k);
        text(x0, 768, friend_ ? T("A pessoa recebe o pedido e aceita ou n\u00E3o.") : title ? T("Vazio fica o nome padr\u00E3o.") : T("De 3 a 12 letras ou n\u00FAmeros."), 16, kGrey); text(x0, 796, keys ? T("Pode digitar direto no teclado.") : T("Pode digitar no teclado tamb\u00E9m."), 16, kGrey);
        const char *const done = friend_ ? T("Adicionar") : g_what == What::JoinPass ? T("Entrar") : T("Salvar"); const float bw = button(1340, 860, done, keys ? Ok : Start, 'r', good ? kDark : Color{60, 62, 72, 255}); float bx = 1340 - bw - 34; if (!keys) bx -= button(bx, 860, T("Escolher"), Ok, 'r') + 34; button(bx, 860, T("Voltar"), Back, 'r');
        const Screen back = ofCar ? Screen::Garage : friend_ ? Screen::People : g_what == What::JoinPass ? Screen::List : Screen::Create;
        if (hit(Back)) to(back);
        else if (hit(Start) || (hit(Ok) && keys))
        {
            if (!good) { note(friend_ ? T("O nome tem 3 letras ou mais") : T("A senha precisa de 3 letras ou mais")); return; }
            if (friend_) { if (g_word == g_nick) note(T("Esse \u00E9 voc\u00EA!")); else if (srpeople::askNick(g_word)) { note(F("Pedido enviado para {0}", g_word)); to(back); } else note(F("N\u00E3o achei {0} online agora", g_word)); return; }
            while (!g_word.empty() && g_word.back() == ' ') g_word.pop_back();
            if (ofCar) { const int k = std::clamp(g_slot, 0, 2); g_work[k].name = g_word; if (g_saved[k].used) { g_saved[k].name = g_word; keepProfile(); } to(back); }
            else if (title) { g_roomName = g_word; keepProfile(); to(back); }
            else if (g_what == What::RoomPass) { g_roomPass = g_word; to(back); }
            else { g_car = -1; g_ready = false; g_quick = false; srroom::enter(g_target, g_word, self()); g_searching = now(); to(Screen::Search); }
        }
        else if (hit(Ok)) { if (on < 37) { if (srpaint::count(g_word) < most && (on < 36 || (title && !g_word.empty()))) g_word += on < 36 ? kGrid[on] : ' '; } else if (on == 37) shorter(); else g_word.clear(); }
    }
    void codeScreen()
    {
        static const std::string letters = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
        const std::string before = g_code;
        for (int c = GetCharPressed(); c > 0; c = GetCharPressed())
        {
            if (c >= 'a' && c <= 'z') c -= 32;
            if (g_code.size() < 4 && c < 128 && letters.find(char(c)) != std::string::npos) g_code += char(c);
        }
        if (IsKeyPressed(KEY_BACKSPACE) && !g_code.empty()) g_code.pop_back();
        // With a controller: up and down turn the letter, right goes to the next one.
        if (hit(Up) || hit(Down))
        {
            if (g_code.empty()) g_code = "A";
            else { const size_t at = letters.find(g_code.back()); g_code.back() = letters[(at + (hit(Down) ? 1 : letters.size() - 1)) % letters.size()]; }
        }
        if (hit(Right) && g_code.size() < 4) g_code += "A";
        if (hit(Left) && !g_code.empty()) g_code.pop_back();
        if (g_code != before) srroom::look(g_code.size() == 4 ? g_code : "");
        behind(5); dim(150); const Pop window; popup(510, 280, 900, 500, T("ENTRAR COM C\u00D3DIGO")); text(960, 378, T("Digite o c\u00F3digo que o seu amigo mandou"), 22, kWhite, Plain, 'c');
        for (size_t k = 0; k < 4; ++k)
        {
            box(652 + 160.0f * k, 440, 136, 160, {12, 15, 25, 255}, k == std::min<size_t>(3, g_code.size()) ? kLilac : kPurple, 4);
            if (k < g_code.size()) text(720 + 160.0f * k, 480, std::string(1, g_code[k]), 76, kWhite, Slanted, 'c', false, 1.3f);
        }
        const std::string found = srroom::found();
        if (g_code.size() == 4) text(960, 642, found.empty() ? T("Procurando essa sala...") : found, 19, found.empty() ? kGrey : kGreen, Plain, 'c');
        two(1360, 706, T("Voltar"), T("Entrar"), 230);
        if (hit(Back)) to(Screen::Modes);
        else if (hit(Ok) && g_code.size() == 4) { g_car = -1; g_ready = false; g_quick = false; srroom::join(g_code, self()); g_searching = now(); to(Screen::Search); }
    }
    // A race runs, and I am not in it: the cars that the game itself drives may be taken.
    bool joining() { const srroom::View &v = srroom::view(); return v.in && v.phase == srroom::Phase::Racing && g_step == Step::Menu && !(v.racers & (1u << v.me)); }
    std::vector<int> freeCars() { std::vector<int> o; const srroom::View &v = srroom::view(); for (int p = 0; p < 8; ++p) if ((v.open & (1u << p)) && v.cars[p] >= 0) o.push_back(v.cars[p]); std::sort(o.begin(), o.end()); return o; }
    bool isFree(int car) { const std::vector<int> o = freeCars(); return std::find(o.begin(), o.end(), car) != o.end(); }
    void openPilots(bool ready) { g_again = false; g_readyAfter = ready; g_ready = false; g_chooseBy = now() + kChooseFor; g_card = -1; pick(Screen::Pilot) = g_car >= 0 ? g_car : g_last >= 0 ? g_last : 0; to(Screen::Pilot); }
    void searchScreen()
    {
        const srroom::View &v = srroom::view(); srpeople::look(true);
        if (v.in && !g_quick) { pick(Screen::Room) = -1; to(Screen::Room); return; }
        if (joining() && v.open) { note(T("Achei uma partida rolando: escolha um carro e entre")); openPilots(true); return; }
        std::vector<int> who; if (v.in) { who.push_back(v.me); for (int i = 0; i < srroom::kSeats; ++i) if (i != v.me && v.seats[i].used) who.push_back(i); }
        const int people = std::max(1, int(who.size()));
        dotMe(); if (v.in) dotsOfRoom(); stage(sight(VSearch)); const int s_ = int(now() - g_searching); char clock_[16]; std::snprintf(clock_, sizeof clock_, "%02d'%02d", s_ / 60, s_ % 60);
        banner(g_quick ? quickTitle() : T("ENTRAR NA SALA"), !g_quick ? T("Entrando na sala") : people > 1 ? T("Achei jogadores") : T("Procurando gente para correr"));
        {
            const Slide s(-420, 0, in(1)); constexpr float y = 206, h = 150; const float w = wideAt(y, h); slab(X0, y, w, h, true); const float n = text(X0 + 96, y + 34, number(people), 74, kWhite, Slanted, 'l', true); fitted(X0 + 116 + n, y + 72, F("de {0}", 8), 28, 150, kWhite);
            if (v.botsIn >= 0.0f) { fitted(X0 + w - 14, y + 26, T("Come\u00E7a com bots em"), 16, 300, kBright, Plain, 'r'); text(X0 + w - 26, y + 54, number(int(std::ceil(v.botsIn))), 50, kSun, Slanted, 'r', true); } else { fitted(X0 + w - 14, y + 34, T("Procurando h\u00E1"), 16, 300, kBright, Plain, 'r'); text(X0 + w - 24, y + 62, clock_, 36, kSun, Slanted, 'r', true); }
            box(X0 + 40, y + 126, w - 66, 10, {50, 14, 110, 255}, kNone, 0, 3); box(X0 + 40, y + 126, (w - 66) * float(people) / 8, 10, kSun, kNone, 0, 3); if (people < 8) box(X0 + 40 + (w - 66) * float(people) / 8, y + 126, (w - 66) / 8, 10, {255, 196, 60, static_cast<unsigned char>(110 + 100 * std::sin(now() * 5.0))}, kNone, 0, 3);
        }
        for (int k = 0; k < 8; ++k)
        {
            constexpr float h = 132; const float y = 384 + 144.0f * float(k / 2), w = (edge(y + h) - X0 - 34 - 12) / 2, x = X0 + float(k % 2) * (w + 12); const Slide s(-420, 0, std::min(in(2 + k / 2), k < people ? fresh("lugar " + (k == 0 ? g_nick : v.seats[who[size_t(k)]].nick), 0.34) : 1.0f));
            if (k >= people) { srpaint::slat(x, y, w, h, kEmpty0, kEmpty1, kEmptyLine); fitted(x + w / 2 + 20, y + 42, T("Vaga aberta"), 17, w - 70, kPale, Plain, 'c'); fitted(x + w / 2 + 10, y + 76, T("Bot, se ningu\u00E9m vier"), 13, w - 60, kFaint, Plain, 'c'); continue; }
            const bool mine = k == 0; const srroom::Seat *const one = v.in ? &v.seats[who[size_t(k)]] : nullptr; const std::string nick = mine ? g_nick : one->nick; srpaint::slat(x, y, w, h, kD0, {60, 40, 120, 255}, mine ? kSun : kLn, mine ? 3.0f : 2.0f);
            if (one && one->car >= 0) srgarage::show(20 + k, one->car, one->paint, srgarage::Small, 0, x + w - 172, y + 40, 180, 101);
            visage(looks(nick, mine ? g_face : one->face), x + 40, y + 16, 60); fitted(x + 112, y + 30, nick, 18, w - 100, kWhite, Slanted); if (const uint32_t called = mine ? g_title : one->title; opened(called).which > 0) titled(x + 106, y + 56, called, 13.5f, w - 92); const int ping = one && !(mine && v.host) ? one->ping : -1; if (ping >= 0) { const Color c = bars(x + 38, y + 88, ping, 22); text(x + 84, y + 94, number(ping) + " ms", 14, c); } else fitted(x + 38, y + 94, mine ? T("Voc\u00EA") : "...", 14, w - 70, kPale);
        }
        corner(F("{0} de {1}", people, 8), T("Quem faltar vira bot."));
        {
            const Slide s(0, 160, in(5)); const float x = card(918, 128, kSun); icon(modeIcon(g_quickMode), x + 34, 982, 34, modeLight(g_quickMode)); fitted(x + 86, 944, T("Com 2 pessoas j\u00E1 d\u00E1 para come\u00E7ar."), 19, 450, kWhite); fitted(x + 86, 982, F("Procurando h\u00E1 {0}", clock_), 15, 450, kPale);
            fitted(x + 86, 1010, !g_quick && !srpeople::world() && srfar::net() != srfar::Net::Off && now() - g_searching > 2.0 ? std::string(T("Pela internet pode levar at\u00E9 meio minuto")) : v.botsIn >= 0.0f ? F("Se n\u00E3o vier ningu\u00E9m, come\u00E7a com bots em {0} s", int(std::ceil(v.botsIn))) : std::string(T("Quem faltar vira bot.")), 15, 450, kLime); meHere(946);
        }
        { const Slide low(0, 110, in(7)); float x = 56; x += button(x, 988, T("Cancelar"), Back) + 34; button(x, 988, T("Estou pronto"), Ok, 'l', v.in ? kDark : Color{60, 62, 72, 255}); }
        if (hit(Back)) { srroom::leave(); to(Screen::Modes); }
        else if (v.in && (hit(Ok) || (v.host && v.botsIn == 0.0f))) openPilots(true);
    }
    std::string takenBy(int car)
    {
        const srroom::View &v = srroom::view();
        for (int i = 0; i < srroom::kSeats; ++i) if (i != v.me && v.seats[i].used && v.seats[i].car == car) return v.seats[i].nick;
        return {};
    }
    // Back and confirm at the two ends of the pilots' plate, big as in the game.
    void end(float x, bool right, const std::string &t, Key k)
    {
        const std::string kind = device(); const float w = srpaint::width(t, 25);
        if (right) plate(x - w - 90, 984, w + 90, 46); else plate(x, 984, w + 90, 46);
        text(right ? x - w - 62 : x + 58, 994, t, 25);
        const float cx = right ? x + 10 : x + 14, cy = 1007;
        if (kind == "teclado") { const char *const n = k == Ok ? "Enter" : "Esc"; const float nw = keyWide(n, 42); keycap(cx - nw / 2, cy - 21, nw, 42, n); } else roundkey(cx, cy, 25, kind == "xbox", k);
    }
    void takenTag(float x, float y, const std::string &who, float cap = 19)
    {
        const float w = srpaint::width(who, cap, Slanted) + 70; box(x - w / 2, y, w, 44, {18, 22, 34, 240}, kBad, 2, 8); lock(x - w / 2 + 12, y + 7, 30); text(x - w / 2 + 48, y + 22 - cap / 2, who, cap, kWhite, Slanted);
    }
    void turning(float x, float y, bool keys, const std::string &one, const std::string &other, float n1, float n2) // the two that turn the car
    {
        const bool xbox = !std::strcmp(device(), "xbox"); if (keys) { keycap(x, y, n1, 34, one); keycap(x + n1 + 8, y, n2, 34, other); } else { padcap(x, y + 1, n1, 32, xbox ? "LB" : "L1", true); padcap(x + n1 + 8, y + 1, n2, 32, xbox ? "RB" : "R1", false); }
    }
#include "sr_lobby_garage.inl"
#include "sr_lobby_versions.inl"
    void pilotScreen()
    {
        int &on = pick(Screen::Pilot); int count; const Pilot *all = pilots(count);
        static double moved = 0.0; static int way = 1; if (g_versions && g_chooseBy - now() <= 0.4) closeVersions(); versionKeys(); // the time to choose goes on
        const bool cards = srgarage::ready(); if (cards && hit(Up) && g_card < 0) g_hands.hit[L2] = true; else if (g_card >= 0 && (hit(Down) || hit(Back))) { g_card = -1; g_hands.hit[Back] = false; }
        // A button of its own for the saved cars: every press goes on to the next one that can be had; 1, 2 and 3 of the keyboard go straight to theirs.
        const auto had = [](int k) { return g_saved[k].used && takenBy(g_saved[k].car).empty() && (!joining() || isFree(g_saved[k].car)); };
        const auto toCard = [&](int from, int step) { for (int pass = 0; pass < 2; ++pass) for (int i = 0; i < 3; ++i) { const int k = ((from + step * i) % 3 + 3) % 3; if (pass ? g_saved[k].used : had(k)) return k; } return -1; };
        if (g_card >= 0 && (hit(Left) || hit(Right))) { const int step = hit(Left) ? -1 : 1, k = toCard(g_card + step, step); if (k >= 0) g_card = k; }
        if (cards)
        {
            if (hit(L2)) { const int k = toCard(g_card + 1, 1); if (k >= 0) g_card = k; else note(T("Esse lugar est\u00E1 vazio: pinte um carro e ele fica guardado")); }
            for (int k = 0; k < 3; ++k) { bool other = false; for (const int code : srcfg::get().keys) other = other || code == KEY_ONE + k; if (IsKeyPressed(KEY_KP_1 + k) || (!other && IsKeyPressed(KEY_ONE + k))) { g_byKeys = 1; if (g_saved[k].used) g_card = k; else note(T("Esse lugar est\u00E1 vazio: pinte um carro e ele fica guardado")); } }
        }
        if (static int before = -1; g_card != before) { before = g_card; if (cards && g_card >= 0 && g_saved[g_card].used && joining() && !isFree(g_saved[g_card].car)) note(T("Esse carro n\u00E3o est\u00E1 livre nesta corrida")); }
        const int by = g_card >= 0 ? 0 : hit(Left) ? -1 : hit(Right) ? 1 : 0;
        // Into a race that runs: only the cars of the game's own drivers are there to choose.
        std::vector<int> list; const bool late = joining();
        if (late) { list = freeCars(); if (list.empty()) { note(T("A corrida j\u00E1 est\u00E1 acabando: voc\u00EA entra na pr\u00F3xima")); rest(); pick(Screen::Room) = -1; to(Screen::Room); return; } }
        else for (int i = 0; i < count; ++i) list.push_back(i);
        const int many = int(list.size()); int spot = 0; for (int i = 0; i < many; ++i) if (list[size_t(i)] <= on) spot = i;
        if (by && many > 1) { spot = (spot + by + many) % many; moved = now(); way = by; }
        on = list[size_t(spot)]; if (g_card >= 0 && g_saved[g_card].used && std::find(list.begin(), list.end(), g_saved[g_card].car) != list.end()) { if (on != g_saved[g_card].car) moved = now(); on = g_saved[g_card].car; for (int i = 0; i < many; ++i) if (list[size_t(i)] == on) spot = i; }
        const uint32_t coat = g_card >= 0 && g_saved[g_card].used && g_saved[g_card].car == on ? g_saved[g_card].paint : on == (g_car >= 0 ? g_car : g_last) ? g_coat : 0u, worn_ = dressed(on, coat);
        const auto at = [&](int k) { return list[size_t(((spot + k) % many + many) % many)]; };
        for (int k = -4; k <= 4; ++k) near(at(k));
        backdropRed(); lights(true);
        push(0, -340 * (1.0f - in(0)), 1.0f);
        // The white corner of the game's own screen.
        const float l = std::min(-2.0f, leftEdge() - 2.0f), low = 0.045f * -l;
        const float up = std::min(-2.0f, topEdge() - 2.0f), more = -(up + 2.0f) * 0.367f; // the corner goes on to the top of a squarer window
        shape({{l, up}, {1140 + more, up}, {1043, 262}, {l, 310 + low}}, kPure); shape({{l, up}, {1124 + more, up}, {1029, 250}, {l, 295 + low}}, {222, 28, 32, 255}); shape({{l, up}, {1110 + more, up}, {1018, 240}, {l, 286 + low}}, {243, 243, 247, 255});
        shape({{l, 262 + low}, {1000, 217}, {996, 228}, {l, 273 + low}}, kPurple); globe(150, 112, 44, kPurple, 6); text(222, 68, late ? T("ENTRAR NA CORRIDA") : T("ESCOLHA O CARRO"), 34, {40, 44, 58, 255}, Slanted); text(222, 132, late ? F("Voc\u00EA assume o carro de um bot. Livres: {0}", many) : std::string(T("Quem escolhe primeiro fica com ele")), 22, {84, 90, 106, 255});
        pop(); push(300 * (1.0f - in(1)), 0, in(1));
        text(1760, 112, T("SELECIONAR"), 30, kWhite, Slanted, 'r', true); text(1760, 150, T("PERSONAGEM"), 30, kWhite, Slanted, 'r', true);
        if (const srroom::View &v = srroom::view(); g_again && v.phase == srroom::Phase::Racing && v.nextIn >= 0.0f) g_chooseBy = std::min(g_chooseBy, now() + std::max(0.0f, v.nextIn - 0.5f)); // the next race does not wait
        const double left = std::max(0.0, g_chooseBy - now());
        ring(1690, 262, 50, 12, 0, 1, {70, 24, 30, 255}, 30); ring(1690, 262, 50, 12, 0, float(left / kChooseFor), kPure, 30); text(1690, 249, number(int(std::ceil(left))), 26, left < 10.0 ? kGold : kWhite, Slanted, 'c', true); pop();
        // The others wait at the sides; the chosen one stands beside the car. They glide to their new places.
        const float t = float(std::clamp((now() - moved) / 0.20, 0.0, 1.0)), glide = (1.0f - t) * (1.0f - t) * float(way);
        struct Place { float x, low, h; }; static const Place places[] = {{60, 700, 150}, {212, 760, 230}, {390, 806, 330}, {690, 868, 560}, {1560, 806, 330}, {1690, 740, 200}, {1840, 700, 150}};
        const auto place = [&](int k) { const float p = std::clamp(float(k) + 3.0f + glide, 0.0f, 6.0f); const int a = std::min(5, int(p)); const float f = p - float(a); return Place{places[a].x + (places[a + 1].x - places[a].x) * f, places[a].low + (places[a + 1].low - places[a].low) * f, places[a].h + (places[a + 1].h - places[a].h) * f}; };
        for (const int k : {-2, 2, -1, 1})
        {
            if (many < (k == -1 ? 3 : k == 1 ? 2 : k == -2 ? 5 : 4)) continue; // nobody twice
            Place p = place(k); p.x += (k < 0 ? -700.0f : 700.0f) * (1.0f - in(3 + std::abs(k))); const std::string who = takenBy(at(k)); figure(at(k), p.x, p.low, p.h, !who.empty());
            if (!who.empty()) { if (std::abs(k) == 1) takenTag(p.x, p.low - p.h - 62, who, srpaint::width(who, 19, Slanted) > 170 ? 14.0f : 19.0f); else lock(p.x - 12, p.low - p.h * 0.72f, 30); }
        }
        const std::string who = takenBy(on); Place p = place(0); p.x -= 900.0f * (1.0f - in(2));
        { const float t2 = std::min(since(moved, 0.02, 0.34), in(4)); const Slide s(420.0f * float(way > 0 || t2 >= 1.0f ? 1 : -1), 0, t2); if (!worn_ || !srgarage::ready()) car(on, 790, 880, 690, !who.empty()); else srgarage::show(12, on, worn_, srgarage::Beside, 0, 790, worn_ & srgarage::kV2 ? 440.0f : 476.0f, 690, 404, 1.0f, !who.empty()); } figure(on, p.x, p.low, p.h, !who.empty());
        if (!who.empty()) takenTag(1130, srgarage::ready() ? 468.0f : 440.0f, who);
        plate(52, 560, 82, 78); chevron(102, 599, 17, kPure, true); plate(1786, 560, 82, 78); chevron(1820, 599, 17);
        const std::string model = modelOf(on, worn_); const float w = srpaint::width(all[on].name, 34, Slanted), w2 = srpaint::width(model, 24, Slanted), x = 960 - (w + 46 + w2) / 2; { const Slide s(90.0f * float(way), 0, std::min(in(4), since(moved, 0.0, 0.24))); text(x, 882, all[on].name, 34, kWhite, Slanted, 'l', true); text(x + w + 46, 890, model, 24, kGold, Slanted, 'l', true); }
        push(0, 170 * (1.0f - in(5)), in(5));
        box(374, 930, 1100, 114, {18, 21, 33, 244}, {70, 78, 100, 255}, 1.5f, 12); const float full = 5.0f * std::min(since(moved, 0.04, 0.42), since(g_sceneAt, 0.30, 0.45));
        const char *const rates[] = {T("Velocidade"), T("Acelera\u00E7\u00E3o"), T("Manejo"), T("For\u00E7a")};
        for (int k = 0; k < 4; ++k)
        {
            const float cx = 522 + 275.0f * k; text(cx, 950, rates[k], 25, kWhite, Plain, 'c');
            for (int i = 0; i < 5; ++i) { const float bx = cx - 90 + 30.5f * i, f = float(i) / 4; const Color c = i < all[on].rate[k] && float(i) < full ? Color{static_cast<unsigned char>(20 + 50 * f), static_cast<unsigned char>(196 + 26 * f), static_cast<unsigned char>(236 - 100 * f), 255} : Color{38, 45, 64, 255}; shape({{bx + 8, 994}, {bx + 37, 994}, {bx + 29, 1021}, {bx, 1021}}, c); }
        }
        end(150, false, T("Voltar"), Back); end(1766, true, T("Confirmar"), Ok); pop();
        me(1560, 860); if (cards) { const Slide s(300, 0, in(4)); savedCards(g_card, late); button(1190, 822, T("Pintar carro"), Square, 'l', kPurple); if (srgarage::versions(on)) button(1176, 822, T("Vers\u00F5es"), Version, 'r', kPurple); }
        const auto choose = [&](int car) { chooseCar(car, coat); };
        if (hit(Version) && cards) openVersions(on);
        else if (hit(Square) && cards) { if (g_card >= 0 && g_saved[g_card].used) g_slot = g_card; openGarage(true, on, coat); }
        else if (hit(Ok) && g_card >= 0 && (!g_saved[g_card].used || g_saved[g_card].car != on)) note(g_saved[g_card].used ? T("Esse carro n\u00E3o est\u00E1 livre nesta corrida") : T("Esse lugar est\u00E1 vazio: pinte um carro e ele fica guardado"));
        else if (hit(Back)) { rest(); pick(Screen::Room) = -1; to(g_quick && g_car < 0 && g_readyAfter ? Screen::Search : Screen::Room); }
        else if (hit(Ok)) { if (!who.empty()) note(F("{0} j\u00E1 escolheu esse carro", who)); else choose(on); }
        else if (left <= 0.0) { int car = on; while (!takenBy(car).empty()) car = (car + 1) % count; g_readyAfter = g_readyAfter && g_quick; choose(car); note(T("O tempo acabou: ficou com o carro que estava na tela")); }
        versionPanel(on, coat);
    }
    void words(float x, float y, const srroom::Line &l, float most, float big = 17)
    {
        if (l.nick.empty()) { fitted(x, y, srwords::read(l.words), big - 1, most, kFaint); return; }
        const std::string said = srwords::phrase(l.words); const float w = text(x, y, l.nick + ":", big, {190, 150, 255, 255}); fitted(x + w + 12, y, said, big, most - w - 12, kWhite);
    }
    std::vector<int> orderOf(const srroom::View &v) { std::vector<int> o; if (v.seats[v.me].used) o.push_back(v.me); for (int i = 0; i < srroom::kSeats; ++i) if (i != v.me && v.seats[i].used) o.push_back(i); return o; }
    bool speaks() { return g_voice.on && g_voice.mic != "-"; } // my microphone is switched on
    float redCap(const char *label) { float cap = 30; while (cap > 18 && srpaint::width(label, cap, Slanted) > 420) cap -= 0.5f; return cap; } // the red button of the room stays beside the talk
    void sala(const srroom::View &v, bool live_)
    {
        int &row = pick(Screen::Room); srpeople::look(true); const std::vector<int> order = orderOf(v); const srroom::Rules &r = v.rules; const std::string points = championship(v);
        dotMe(); dotsOfRoom(); stage(sight(VRoom));
        banner(v.quick ? std::string(T("PARTIDA ABERTA")) : roomName(v.name, v.keeper >= 0 ? v.seats[v.keeper].nick : g_nick), {}, number(int(order.size())) + "/8");
        {
            const Slide s(-240, 0, in(0)); const std::string sep = " \u00B7 "; fitted(252, 137, std::string(modeName(r.mode)) + sep + kTracks[r.track % srroom::kTrackKinds] + sep + routeOf(r.track, r.route) + sep + (r.mode == srroom::kSurvival ? std::string(T("Sem voltas")) : F(r.laps ? "{0} voltas" : "{0} volta", r.laps + 1)) + sep + F("Categ. {0}", r.level + 1) + sep + weatherOf(r.track, r.weather) + (r.physics ? sep + T("F\u00EDsica") + ": " + T("Original") : std::string()) + (r.music ? sep + songOf(r.music) : std::string()), 15, edge(150) - 296, kPale);
            if (!points.empty()) fitted(244, 162, points, 14, edge(176) - 288, kSun); else if (v.keeper >= 0) fitted(244, 162, !v.host ? F("{0} \u00E9 o dono: escolhe pista, voltas e clima", v.seats[v.keeper].nick) : std::string(v.quick ? T("Voc\u00EA \u00E9 o dono: escolhe pista, voltas e clima") : T("Voc\u00EA \u00E9 o dono: escolhe pista, voltas e clima, e pode tirar algu\u00E9m da sala")), 13, edge(176) - 288, kFaint);
        }
        int count; const Pilot *const all = pilots(count); row = std::clamp(row, 0, std::min(7, int(order.size())));
        for (int k = 0; k < 8; ++k)
        {
            constexpr float h = 85; const float y = 192 + 97.0f * float(k), w = wideAt(y, h), q = X0 + w - 8; const bool person = k < int(order.size()), this1 = live_ && k == row; const Slide moved(-360, 0, std::min(in(1 + k), person ? fresh("entrou " + v.seats[order[size_t(k)]].nick, 0.34) : 1.0f));
            if (!person)
            {
                const bool next = k == int(order.size()); if (this1) slab(X0, y, w, h, true); else srpaint::slat(X0, y, w, h, kEmpty0, kEmpty1, kEmptyLine);
                if (next) { icon(IPlus, X0 + 64, y + h / 2, 17, this1 ? kWhite : kPale); fitted(X0 + 106, y + h / 2 - 8.5f, T("Chamar algu\u00E9m para esta vaga"), 17, w - 270, this1 ? kWhite : kPale); } else { text(X0 + 64, y + h / 2 - 9, "?", 18, kFaint, Plain, 'c'); fitted(X0 + 106, y + h / 2 - 8.5f, T("Bot"), 17, w - 270, kFaint); }
                fitted(q - 10, y + h / 2 - 7, T("Vaga aberta"), 14, 150, next ? kPale : kFaint, Plain, 'r'); continue;
            }
            const int i = order[size_t(k)]; const srroom::Seat &s = v.seats[i]; const bool mine = i == v.me, owner = i == v.keeper;
            if (this1) slab(X0, y, w, h, true); else srpaint::slat(X0, y, w, h, kD0, mine ? Color{66, 38, 128, 255} : kD1, mine ? kSun : kLn, mine ? 3.0f : 2.0f);
            const float carAt = q - 262; if (s.car >= 0) srgarage::show(20 + k, s.car, s.paint, srgarage::Small, 0, carAt, y - 3, 158, 88); else { disc(carAt + 88, y + h / 2, 21, {24, 22, 52, 255}, kFine, 2); text(carAt + 88, y + h / 2 - 9, "?", 18, kFaint, Plain, 'c'); }
            visage(looks(s.nick, s.face), X0 + 32, y + 12, 61); { const Mute *const m = mine ? nullptr : muteOf(s.nick); disc(X0 + 90, y + 66, 13, {16, 15, 40, 255}, kFine, 1.5f); voice(X0 + 90, y + 66, mine ? !speaks() ? srpaint::Off : srvoice::speaking() ? srpaint::Talking : srpaint::Quiet : m && m->voice ? srpaint::Muted : srvoice::talks(i) ? srpaint::Talking : srvoice::hasMic(i) ? srpaint::Quiet : srpaint::Off, 8.5f); }
            const bool named = opened(s.title).which > 0; const float foot = named ? 5.0f : 0.0f; fitted(X0 + 118, y + (named ? 10.0f : 20.0f), s.nick, 18, carAt - X0 - 122, kWhite, Slanted); if (named) titled(X0 + 112, y + 34, s.title, 13.5f, carAt - X0 - 100); float x = X0 + 110; if (owner) x += pill(x, y + 47 + foot, T("Dono da sala"), kSun, 'l', 11.5f, 150) + 10; fitted(x, y + 54 + foot, s.car < 0 ? T("Escolhendo...") : modelOf(s.car, s.paint).c_str(), 13, carAt + 26 - x, this1 ? kBright : kPale);
            const char *const state = s.stuck() ? T("Travou") : s.busy() ? T("Correndo") : s.ready() ? T("Pronto") : s.car < 0 ? T("Falta o carro") : mine && !g_again ? T("Falta voc\u00EA") : T("Esperando"); pill(q + 2, y + 12, state, s.stuck() ? kHot : s.busy() ? kSky : s.ready() ? kLime : kSun, 'r', 12.5f, 122);
            if (s.ready() && !s.busy()) { const float t = fresh("pronto " + s.nick, 0.30); if (t < 1.0f) { push(0, 0, 1.0f - t, 1.0f + 0.8f * t, q - 40, y + 26); box(q - 80, y + 12, 80, 28, kNone, kLime, 2.5f, 6); pop(); } } else forget("pronto " + s.nick);
            const int ping = mine && v.host ? 0 : owner ? v.seats[v.me].ping : s.ping; if (!(mine && v.host)) { const std::string ms = ping < 0 ? "..." : number(ping) + " ms"; const Color c = bars(q - 10 - srpaint::width(ms, 13) - 44, y + 52, ping, 19); text(q - 10, y + 57, ms, 13, c, Plain, 'r'); }
        }
        // The talk; beside it who speaks now, or while one writes the ready phrases.
        const Slide low(0, 220, in(4)); const float x = card(784, 188, kLime) - 6; std::vector<const srroom::Line *> lines; for (const auto &l : v.talk) if (const Mute *const m = muteOf(l.nick); !m || !m->chat) lines.push_back(&l);
        const size_t from = lines.size() > 4 ? lines.size() - 4 : 0; for (size_t i = from; i < lines.size(); ++i) words(x, 801 + 29.0f * float(i - from), *lines[i], 540, 15.5f); if (lines.empty()) fitted(x, 802, T("CHAT"), 16, 300, kFaint, Slanted);
        box(x, 924, 540, 38, {12, 12, 30, 255}, g_talking ? kVl : kFine, 2, 5);
        if (g_talking) { const float cap = smaller(g_typed, 16, 500), w = text(x + 16, 943 - cap / 2, g_typed, cap); if (std::fmod(now(), 1.0) < 0.6) box(x + 16 + (g_typed.empty() ? 0.0f : w + 6), 931, 2.5f, 24, kPure); } else fitted(x + 16, 936, T("Escreva para a sala"), 14.5f, 500, kFaint);
        box(1604, 800, 2, 156, kFine);
        if (g_talking) for (int k = 0; k < 4; ++k) { const float y = 798 + 42.0f * float(k); const bool this1 = g_typed.empty() && k == g_pick[26]; box(1622, y, 224, 35, this1 ? kV0 : Color{38, 36, 76, 255}, this1 ? kVl : kFine, 1.5f, 5); fitted(1734, y + 10, kPhrases[k], 15, 204, kWhite, Plain, 'c'); }
        else
        {
            const auto line = [&](int k, int who, const std::string &nick) { const float y = 828 + 44.0f * float(k); visage(who, 1622, y, 38); fitted(1668, y + 12, nick, 14, 130, kWhite, Slanted); for (int j = 0; j < 5; ++j) { const float e = 7 + 15.0f * std::abs(float(std::sin(now() * (7.0 + j) + 1.7 * j))); box(1808 + 8.0f * float(j), y + 20 - e / 2, 5, e, kLime); } };
            int n = 0; if (speaks() && srvoice::speaking()) line(n++, myLooks(), g_nick); for (int i = 0; i < srroom::kSeats && n < 3; ++i) if (i != v.me && v.seats[i].used && srvoice::talks(i)) line(n++, looks(v.seats[i].nick, v.seats[i].face), v.seats[i].nick);
            text(1622, 802, n ? T("FALANDO") : T("VOZ"), 15, {214, 170, 255, 255}, Slanted); if (!n) { voice(1636, 846, srpaint::Quiet, 11); fitted(1660, 840, T("Pode falar"), 14, 186, kPale); voice(1636, 882, srpaint::Off, 11); fitted(1660, 876, T("Microfone desligado"), 14, 186, kPale); voice(1636, 918, srpaint::Muted, 11); fitted(1660, 912, T("Mutado por voc\u00EA"), 14, 186, kPale); }
        }
    }
    // The clock that takes everybody to the next track: the same for all, it comes from whoever keeps the room.
    void rests(float cx, float cy, float tx, float ty, char side)
    {
        const srroom::View &v = srroom::view(); if (v.phase != srroom::Phase::Racing) return;
        if (v.nextIn < 0.0f) { const std::string why = T("A contagem come\u00E7a quando todos chegarem"); size_t cut = why.size() / 2; while (cut < why.size() && why[cut] != ' ') ++cut; const std::string one = why.substr(0, cut), two = cut < why.size() ? why.substr(cut + 1) : std::string(); float cap = 20; while (cap > 12 && std::max(srpaint::width(one, cap), srpaint::width(two, cap)) > 440) cap -= 0.5f; const float x = side == 'r' ? tx + 98 : tx; text(x, ty - 12, one, cap, {206, 196, 236, 255}, Plain, side); text(x, ty + 18, two, cap, {206, 196, 236, 255}, Plain, side); return; }
        static float seen = -1.0f; static double at = 0.0; if (seen != v.nextIn) { seen = v.nextIn; at = now(); } // between two words of the room it goes on by itself
        const float left = std::max(0.0f, seen - float(now() - at)), beat = 1.0f + 0.10f * std::max(0.0f, 1.0f - 4.0f * (std::ceil(left) - left));
        disc(cx, cy, 44, {38, 24, 74, 255}, left <= 5.0f ? kGold : kLilac, 4); push(0, 0, 1.0f, beat, cx, cy); text(cx, cy - 20, number(int(std::ceil(left))), 40, left <= 5.0f ? kGold : kWhite, Slanted, 'c'); pop();
        text(tx, ty, T("Pr\u00F3xima corrida em"), 20, kWhite, Plain, side);
    }
    void roomScreen()
    {
        const srroom::View &v = srroom::view();
        if (!v.in)
        {
            // The other one went away in the race. In a quick match "play again" looks for somebody else.
            if (g_again && g_quick) { if (g_step != Step::Menu) { stage(sight(VRoom)); return; } g_again = false; g_lost.clear(); if (!srroom::open()) { to(Screen::Modes); return; } lookFor(g_quickMode); return; }
            g_again = false;
            if (!g_lost.empty()) { trouble(g_lost, Screen::Modes); g_lost.clear(); } else to(Screen::Modes);
            return;
        }
        g_lost.clear();
        const srroom::Seat &mine = v.seats[v.me];
        if (g_car >= 0 && mine.car >= 0 && mine.car != g_car && now() - g_noteAt > 0.6 && now() - g_carAt > 2.0) g_car = mine.car; // somebody was quicker (the one who keeps the room needs a moment to answer)
        if (g_car >= 0 && !takenBy(g_car).empty()) { note(F("{0} escolheu esse carro primeiro", takenBy(g_car))); g_car = mine.car; g_ready = false; }
        const Step step = g_step;
        const bool away = step != Step::Menu;
        if (v.phase == srroom::Phase::Racing && away) g_ready = false;
        if (g_again && !away && v.phase == srroom::Phase::Waiting && mine.car >= 0) { g_again = false; g_ready = true; } // "play again" of the results
        sala(v, !g_talking);
        // At the top, right: the big button of the room, what it waits for, and its code.
        float left = 1862; const Color says{230, 220, 255, 255}; const auto under = [&](const std::string &t, Color c) { fitted(1862, 124, t, 17, 740, c, Plain, 'r', true); };
        const auto red = [&](const char *label, bool done)
        {
            const float beat = 0.5f + 0.5f * float(std::sin(now() * 4.2)); const Color c = done ? Color{30, 132, 70, 255} : Color{static_cast<unsigned char>(200 + 40 * beat), static_cast<unsigned char>(24 + 14 * beat), static_cast<unsigned char>(28 + 14 * beat), 255}; const float cap = redCap(label), w = std::max(330.0f, srpaint::width(label, cap, Slanted) + 90); left = 1862 - w - 32;
            push(300 * (1.0f - in(3)), 0, in(3), 1.0f + (done ? 0.0f : 0.012f * beat), 1862 - w / 2, 66); plate(1830 - w, 24, w, 84, c, done ? Color{190, 255, 200, 255} : Color{255, 214, 214, 255}); text(1846 - w / 2, 66 - cap / 2, label, cap, kWhite, Slanted, 'c'); pop();
        };
        const auto big = [&](const std::string &t, Color c = kWhite) { left = 1862 - fitted(1862, 50, t, 30, 560, c, Slanted, 'r', true) - 20; };
        if (v.phase == srroom::Phase::Counting)
        {
            const float to_ = std::max(0.01f, v.startsIn), t = std::clamp((std::ceil(to_) - to_) / 0.28f, 0.0f, 1.0f), e = 1.0f - (1.0f - t) * (1.0f - t); disc(1415, 497, 118, {30, 18, 66, 240}, kVl, 5); ring(1415, 497, 104, 9, 0, 1, {70, 44, 130, 255}, 40); ring(1415, 497, 104, 9, 0, std::ceil(to_) - to_, kSun, 40); push(0, 0, 0.3f + 0.7f * e, 1.7f - 0.7f * e, 1415, 497); text(1415, 449, number(int(std::ceil(to_))), 96, kWhite, Slanted, 'c', true); pop();
            big(T("A corrida vai come\u00E7ar!"), kSun);
        }
        else if (v.phase == srroom::Phase::Racing)
        {
            if (joining() && (v.open || g_ready)) { red(g_ready ? T("ENTRANDO...") : T("ENTRAR NA CORRIDA"), g_ready); under(std::string(T("A corrida j\u00E1 come\u00E7ou:")) + " " + T("voc\u00EA assume o carro de um bot"), says); }
            else { big(T("Corrida em andamento")); if (v.nextIn >= 0.0f) rests(1415, 497, 1415, 570, 'c'); else under(joining() ? T("Agora n\u00E3o d\u00E1 para entrar: espere um pouco.") : T("A sala volta quando todos terminarem."), says); }
            if (joining() && g_ready && !isFree(g_car)) { g_ready = false; if (v.open) { note(T("Esse carro acabou de ser ocupado: escolha outro")); openPilots(true); return; } }
        }
        else
        {
            red(mine.car < 0 ? T("ESCOLHER O CARRO") : g_ready ? T("PRONTO!") : T("DAR PRONTO"), g_ready); int people = 0, ready = 0; for (const auto &s : v.seats) people += s.used, ready += s.used && s.ready();
            under(people < 2 && v.botsIn >= 0.0f ? (v.botsIn > 0.0f ? F("Sozinho, come\u00E7a com bots em {0} s", int(std::ceil(v.botsIn))) : std::string(g_ready ? T("Come\u00E7ando com os bots") : T("D\u00EA pronto para correr com os bots"))) : people < 2 ? std::string(T("Esperando mais gente entrar")) : F("{0} de {1} prontos", ready, people) + " \u00B7 " + (g_ready ? T("Esperando os outros") : T("Come\u00E7a quando todos derem pronto")), g_ready ? kLime : says);
        }
        if (away) under(T("Voltando ao menu do jogo..."), says);
        { const Slide s(0, -160, in(2)); const float x = left - 20, from = edge(60) + 60; if (x - from > 90) { fitted(x, 30, T("C\u00F3digo da sala"), 13, x - from, kSoftWords, Plain, 'r', true); fitted(x, 52, v.code, 40, x - from, kWhite, Slanted, 'r', true); if (v.host && v.rules.open == 2 && !v.pass.empty()) fitted(x, 102, F("Senha: {0}", v.pass), 13, x - from, kSun, Plain, 'r', true); } }
        float x = 56; const Slide low(0, 110, in(7)); constexpr float at = 988, gap = 24;
        if (g_talking)
        {
            x += button(x, at, T("Voltar"), Back) + 34; button(x, at, T("Enviar"), Ok);
            for (int c = GetCharPressed(); c > 0; c = GetCharPressed())
                if (writes(c) && srpaint::count(g_typed) < 60) { if (c < 128) g_typed += char(c); else { g_typed += char(0xC0 | (c >> 6)); g_typed += char(0x80 | (c & 63)); } }
            if ((IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) && !g_typed.empty()) { while (g_typed.size() > 1 && (static_cast<unsigned char>(g_typed.back()) & 0xC0) == 0x80) g_typed.pop_back(); g_typed.pop_back(); }
            if (hit(Up)) g_pick[26] = (g_pick[26] + 3) % 4;
            if (hit(Down)) g_pick[26] = (g_pick[26] + 1) % 4;
            if (hit(Back)) { g_talking = false; g_typed.clear(); }
            else if (hit(Ok)) { srroom::say(g_typed.empty() ? kPhrases[g_pick[26]] : g_typed); g_typed.clear(); g_talking = false; }
            return;
        }
        const std::vector<int> order = orderOf(v); int &row = pick(Screen::Room);
        const bool other = row > 0 && row < int(order.size()), still = v.phase == srroom::Phase::Waiting;
        x += button(x, at, T("Sair"), Back) + gap;
        if (v.phase != srroom::Phase::Counting) x += button(x, at, T("Piloto"), Square) + gap;
        x += button(x, at, T("Escrever"), L1) + gap; x += button(x, at, T("Falar"), R1) + gap; x += button(x, at, T("Fone"), L2) + gap;
        if (v.host && still) x += button(x, at, T("Regras"), Start) + gap;
        if (other) x += button(x, at, T("Op\u00E7\u00F5es"), Ok) + gap;
        const bool vacant = row == int(order.size()) && order.size() < 8u && v.phase != srroom::Phase::Counting; if (vacant) x += button(x, at, T("Chamar"), Ok) + gap;
        if (hit(Up)) --row;
        if (hit(Down)) ++row;
        if (hit(Back)) { g_message = v.host && orderOf(v).size() > 1 ? T("Voc\u00EA \u00E9 o dono: se sair, a sala passa para outra pessoa.") : T("Voc\u00EA quer sair da sala?"); pick(Screen::Sure) = 1; g_after = Screen::Room; to(Screen::Sure); }
        else if (hit(Square) && v.phase != srroom::Phase::Counting) openPilots(joining());
        else if (hit(L1)) { g_talking = true; g_typed.clear(); while (GetCharPressed() > 0) {} }
        else if (hit(L2) || (hit(R1) && !speaks())) { pick(Screen::Phone) = hit(L2) ? 0 : 1; to(Screen::Phone); }
        else if (hit(Start) && v.host && still) { g_rules = v.rules; g_roomName = v.name; g_roomPass = v.pass; g_editing = true; g_ready = false; pick(Screen::Create) = 1; to(Screen::Create); }
        else if (hit(Ok) && vacant) { g_ready = false; g_inviting = true; g_home = Screen::Room; g_tab = 0; for (const auto &p : srpeople::friends()) if (p.here()) g_tab = 1; pick(Screen::People) = 0; g_whom = 0; to(Screen::People); }
        else if (hit(Ok) && other) { g_person = v.seats[order[size_t(row)]].nick; const Mute *const m = muteOf(g_person); pick(Screen::Person) = m ? int(m->voice) + 2 * int(m->chat) : 0; to(Screen::Person); }
        else if (hit(Ok) && joining()) { if (g_ready) g_ready = false; else if (v.open) { if (g_car >= 0 && isFree(g_car)) g_ready = true; else openPilots(true); } }
        else if (hit(Ok) && !away && v.phase != srroom::Phase::Racing) { if (mine.car < 0) openPilots(false); else g_ready = !g_ready; }
    }
    // The voice: with which microphone, where the others are heard, and when the microphone listens.
    constexpr int kVoiceKeys[] = {KEY_V, KEY_B, KEY_N, KEY_M, KEY_G, KEY_X, KEY_LEFT_CONTROL};
    bool taken(int key) { for (const int k : srcfg::get().keys) if (k == key) return true; return false; } // drives the car
    int voiceKey() { if (!taken(g_voiceKey)) return g_voiceKey; for (const int k : kVoiceKeys) if (!taken(k)) return k; return KEY_V; }
    std::string talkKeyName(int key) { return key == KEY_LEFT_CONTROL ? "Ctrl" : std::string(1, char(key)); }
    std::string padName(bool race) { return race ? T("direcional para cima") : !std::strcmp(srButtonKind(), "xbox") ? "RB" : "R1"; } // in the race the left stick pressed in is the hand brake
    void phoneScreen()
    {
        const srroom::View &v = srroom::view(); if (!v.in) { to(Screen::Modes); return; }
        sala(v, true); dim(130); const Pop window; popup(430, 118, 1060, 852, T("FONE E VOZ"));
        srvoice::Choice &c = g_voice; const srvoice::Choice was = c; int &on = pick(Screen::Phone); constexpr int rows = 6; on = std::clamp(on, 0, rows - 1);
        if (hit(Up)) on = (on + rows - 1) % rows;
        if (hit(Down)) on = (on + 1) % rows;
        phone(566, 266, 56); fit(676, 206, T("Fale com a sala pelo seu fone"), 33, 760, kWhite); fit(676, 258, T("Funciona com qualquer fone com microfone,"), 19, 760, {190, 198, 220, 255}); fit(676, 288, T("com fio, sem fio ou o do pr\u00F3prio controle."), 19, 760, {190, 198, 220, 255});
        // The devices: first what is always there, then those that are found; the chosen one stays in the list even while it is unplugged.
        std::vector<std::string> mics{"-", ""}, outs{""}; for (const auto &m : srvoice::mics()) mics.push_back(m); for (const auto &o : srvoice::outs()) outs.push_back(o);
        const auto placeOf = [](std::vector<std::string> &all, const std::string &one) { for (size_t i = 0; i < all.size(); ++i) if (all[i] == one) return int(i); all.push_back(one); return int(all.size()) - 1; };
        int m = placeOf(mics, c.mic), o = placeOf(outs, c.out);
        if (const int by = hit(Left) ? -1 : hit(Right) ? 1 : 0)
            switch (on)
            {
            case 0: c.on = !c.on; break;
            case 1: m = (m + by + int(mics.size())) % int(mics.size()); c.mic = mics[size_t(m)]; if (c.mic != "-") c.on = true; break;
            case 2: o = (o + by + int(outs.size())) % int(outs.size()); c.out = outs[size_t(o)]; break;
            case 3: c.always = !c.always; break;
            case 4: { constexpr int n = int(std::size(kVoiceKeys)); int k = 0; for (int i = 0; i < n; ++i) if (kVoiceKeys[i] == voiceKey()) k = i; for (int i = 0; i < n; ++i) { k = (k + by + n) % n; if (!taken(kVoiceKeys[k])) break; } g_voiceKey = kVoiceKeys[k]; break; }
            default: c.volume = std::clamp(c.volume + 5 * by, 0, 100); break;
            }
        const std::string held = std::strcmp(device(), "teclado") ? padName(false) : talkKeyName(voiceKey());
        const std::string values[5] = {c.on ? T("Ligada") : T("Desligada"), c.mic == "-" ? std::string(T("Desligado")) : c.mic.empty() ? std::string(T("O do Windows")) : c.mic, c.out.empty() ? std::string(T("A sa\u00EDda do Windows")) : c.out, c.always ? std::string(T("Sempre ligado")) : F("Segurar {0}", held), talkKeyName(voiceKey())};
        const char *const names[rows] = {T("Voz na sala"), T("Microfone"), T("Ouvir por"), T("Como falar"), T("Tecla de falar"), T("Volume das vozes")};
        for (int k = 0; k < 5; ++k)
        {
            const float y = 344 + 62.0f * k; const bool this1 = k == on;
            plate(490, y, 340, 54, kDark, kEdge, 0.3f); fit(528, y + 17, names[k], 20, 280, kWhite); plate(836, y, 582, 54, this1 ? kPurple : kSoft, this1 ? kLilac : kEdge, 0.3f); fit(1127, y + 17, values[k], 20, 430, kWhite, 'c'); chevron(870, y + 27, 9, kPure, true); chevron(1384, y + 27, 9, kPure);
        }
        { const bool this1 = on == 5; const float y = 676, f = float(c.volume) / 100; fit(528, y - 10, names[5], 20, 300, this1 ? kLilac : kWhite); box(860, y - 5, 500, 12, {12, 15, 25, 255}, this1 ? kLilac : Color{66, 76, 100, 255}, 1.5f); if (f > 0) box(860, y - 5, 500 * f, 12, kPurple); disc(860 + 500 * f, y + 1, 13, this1 ? kLilac : kPure); text(1418, y - 9, number(c.volume), 19, {200, 208, 230, 255}, Plain, 'r'); }
        { const float y = 726; fit(528, y + 6, T("Teste o microfone"), 20, 300, kWhite); const int lit = int(srvoice::level() * 26.0f + 0.5f); for (int k = 0; k < 26; ++k) box(860 + 19.4f * k, y, 14, 32, k >= lit ? Color{38, 45, 64, 255} : k < 17 ? kGreen : k < 22 ? kGold : kBad); }
        // What the chosen line means, or why nothing is heard.
        const srvoice::State state = srvoice::mic(); const bool wants = c.on && c.mic != "-"; std::string says; Color tone{236, 232, 250, 255};
        if (wants && (state == srvoice::State::Blocked || state == srvoice::State::Missing) && (on == 1 || on == 3)) { says = state == srvoice::State::Blocked ? T("O Windows bloqueou o microfone. Libere em Configura\u00E7\u00F5es, Privacidade, Microfone.") : T("Esse microfone n\u00E3o respondeu. Veja se ele est\u00E1 ligado ou escolha outro."); tone = kBad; }
        else switch (on)
        {
        case 0: says = c.on ? T("Voc\u00EA ouve quem falar, na sala e na corrida.") : T("Voc\u00EA n\u00E3o ouve ningu\u00E9m, e ningu\u00E9m ouve voc\u00EA."); break;
        case 1: says = c.mic == "-" ? T("Ningu\u00E9m ouve voc\u00EA. Para falar, escolha um microfone.") : T("Fale alguma coisa: a barra tem que se mexer."); break;
        case 2: says = T("Por onde saem as vozes. O som do jogo continua na sa\u00EDda do Windows."); break;
        case 3: says = c.always ? T("O jogo percebe quando voc\u00EA fala. Use com fone, para n\u00E3o dar eco.") : T("Sua voz s\u00F3 sai enquanto voc\u00EA segura."); break;
        case 4: says = F("No teclado, segure {0}. No controle, segure {1} na sala e {2} na corrida.", talkKeyName(voiceKey()), padName(false), padName(true)); break;
        default: says = T("S\u00F3 as vozes. O som do jogo se muda no F1."); break;
        }
        fit(960, 786, says, 19, 940, tone, 'c'); fit(960, 822, T("Para mutar uma pessoa, escolha o nome dela na sala."), 16, 940, kGrey, 'c');
        button(1420, 884, T("Voltar"), Back, 'r');
        if (!(was == c)) srvoice::want(c);
        if (hit(Back) || hit(Ok)) { keepProfile(); to(Screen::Room); }
    }
    // Who speaks now, for the race and the screens around it: small, at the side, one below the other.
    void talkers(float right, float y)
    {
        const srroom::View &v = srroom::view(); if (!v.in || !g_voice.on) return; int shown = 0;
        const auto line = [&](const std::string &nick, int who, bool mine) { const float w = 236, x = right - w; box(x, y, w, 46, {18, 22, 34, 225}, mine ? kLilac : kGreen, 1.8f, 9); if (who >= 0) visage(who, x + 6, y + 4, 38); fit(x + 54, y + 15, nick, 16, 130, kWhite); voice(x + w - 26, y + 23, srpaint::Talking, 11); y += 52; ++shown; };
        if (srvoice::speaking() && v.me >= 0) line(T("Voc\u00EA"), myLooks(), true);
        for (int i = 0; i < srroom::kSeats && shown < 5; ++i) if (i != v.me && v.seats[i].used && srvoice::talks(i)) line(v.seats[i].nick, looks(v.seats[i].nick, v.seats[i].face), false);
    }
    // Once per picture: who is in the room, how loud each one is for me, and whether the key is held.
    void voices(bool racing)
    {
        const srroom::View &v = srroom::view(); std::array<sronline::Address, 8> seats{}; std::array<float, 8> loud; loud.fill(1.0f); bool held = false; uint32_t room = 0;
        if (v.in)
        {
            seats = srroom::seatsNow(); const uint64_t id = srroom::id(); room = uint32_t(id ^ (id >> 32)) | 1u;
            for (int i = 0; i < 8; ++i) if (v.seats[i].used) if (const Mute *const m = muteOf(v.seats[i].nick)) loud[size_t(i)] = m->voice ? 0.0f : std::pow(float(m->volume) / 70.0f, 1.6f);
            static const bool none = std::getenv("SR_NOPADS") != nullptr, testing = std::getenv("SR_FAKEPADS") != nullptr;
            if (!g_typing && !(g_screen == Screen::Pilot && !racing && voiceKey() == KEY_V)) held = IsKeyDown(voiceKey()); if (g_screen == Screen::Room && !racing && !g_talking) held = held || g_hands.now[R1];
            if (!none && srpads::on() && (testing || IsWindowFocused())) for (int n = 0; n < srpads::count(); ++n) held = held || srpads::value(n, srcfg::get().buttons[racing ? srcfg::Up : srcfg::L3]) > 0.5f;
            static bool was = false; if (held && !was && racing && g_voice.on && g_voice.mic == "-") note(T("Seu microfone est\u00E1 desligado: ligue na sala, em Fone")); was = held;
        }
        srvoice::tick(room, v.me, seats, loud, held, v.in && g_screen == Screen::Phone && !racing);
    }
    // What this player wants to hear and read of somebody.
    void personScreen()
    {
        const srroom::View &v = srroom::view(); const srroom::Seat *who = nullptr;
        for (const auto &one : v.seats) if (one.used && one.nick == g_person) who = &one;
        if (!v.in || !who) { to(Screen::Room); return; }
        static int part = 0; const bool mayExpel = v.host && !v.quick; if (part == 3 && !mayExpel) part = 2; bool sound = part == 1; int &on = pick(Screen::Person); // part: what to mute, how loud, friendship
        const srpeople::Person *friend_ = nullptr; for (const auto &p : srpeople::around()) if (p.nick == g_person && (p.room == srroom::id() || !friend_)) friend_ = &p;
        Mute now_; if (const Mute *const m = muteOf(g_person)) now_ = *m; now_.nick = g_person;
        sala(v, true); dim(130); const Pop window; popup(600, 170, 860, 780, T("OP\u00C7\u00D5ES DO JOGADOR"));
        int count; const Pilot *all = pilots(count); visage(looks(who->nick, who->face), 648, 290, 98); const float title = opened(who->title).which ? 12.0f : 0.0f; text(770, 300 - title, who->nick, 34, kWhite, Slanted); if (title > 0) titled(766, 336, who->title, 19, 640); text(770, 354 + title, who->car >= 0 ? all[who->car].model + " \u00B7 " + all[who->car].name : std::string(T("Escolhendo o carro")), 18, kGrey);
        text(650, 420, T("O que voc\u00EA quer mutar?"), 22);
        const char *const names[] = {T("Nada"), T("S\u00F3 a voz"), T("S\u00F3 o chat"), T("Voz e chat")}; const int set = int(now_.voice) + 2 * int(now_.chat);
        if (!part) { if (hit(Left) || hit(Right)) on ^= 1; if (hit(Down)) { if (on < 2) on += 2; else part = 1; } if (hit(Up) && on > 1) on -= 2; }
        else if (part >= 2) { if (hit(Up)) part = 1; if (mayExpel && (hit(Left) || hit(Right))) part = 5 - part; }
        else { if (hit(Up)) part = 0; if (hit(Down)) part = 2; const int by = hit(Left) ? -5 : hit(Right) ? 5 : 0; if (by) { now_.volume = std::clamp(now_.volume + by, 0, 100); if (Mute *const m = muteOf(g_person)) *m = now_; else g_mutes.push_back(now_); } }
        for (int k = 0; k < 4; ++k)
        {
            const float x = 650 + 380.0f * (k % 2), y = 466 + 80.0f * (k / 2); const bool this1 = k == on && !part;
            plate(x, y, 360, 64, this1 ? kPurple : kSoft, this1 ? kLilac : kEdge, 0.3f); const float w = srpaint::width(names[k], 20); text(x + 186, y + 22, names[k], 20, kWhite, Plain, 'c'); if (k == set) tick(x + 186 - w / 2 - 26, y + 32, 12);
        }
        const float f = float(now_.voice ? 0 : now_.volume) / 100; { float cap = 20; while (cap > 10 && srpaint::width(T("Volume da voz"), cap) > 236) cap -= 0.5f; text(650, 640 + (20 - cap) / 2, T("Volume da voz"), cap, sound ? kLilac : kWhite); } box(902, 645, 420, 10, {12, 15, 25, 255}, {66, 76, 100, 255}, 1.5f); if (f > 0) box(902, 645, 420 * f, 10, kPurple); disc(902 + 420 * f, 650, 13, sound ? kLilac : kPure); text(1400, 641, number(int(f * 100 + 0.5f)), 17, kGrey, Plain, 'r');
        {
            const bool this1 = part == 2, can = friend_ && !friend_->blocked; plate(650, 690, mayExpel ? 360.0f : 740.0f, 66, this1 ? kPurple : kSoft, this1 ? kLilac : kEdge, 0.3f); star(702, 723, 14, friend_ && friend_->friendly ? kGold : can ? kLilac : kGrey);
            if (mayExpel) { const bool on3 = part == 3; plate(1030, 690, 360, 66, on3 ? Color{196, 26, 36, 255} : kSoft, on3 ? Color{255, 200, 200, 255} : Color{150, 60, 70, 255}, 0.3f); float cap = 22; while (cap > 11 && srpaint::width(T("Expulsar da sala"), cap) > 316) cap -= 0.5f; text(1212, 723 - cap / 2, T("Expulsar da sala"), cap, on3 ? kWhite : Color{255, 150, 150, 255}, Plain, 'c'); }
            fit(736, 712, !friend_ ? T("Adicionar como amigo") : friend_->friendly ? T("J\u00E1 \u00E9 seu amigo") : friend_->asked ? T("Pedido enviado, esperando") : friend_->blocked ? T("Bloqueado") : T("Adicionar como amigo"), 22, mayExpel ? 250.0f : 600.0f, can ? kWhite : Color{150, 160, 184, 255}); if (!mayExpel && this1 && can && !friend_->friendly && !friend_->asked) chevron(1348, 723, 12);
        }
        text(650, 786, part == 3 ? T("A pessoa sai e n\u00E3o consegue voltar para esta sala.") : part == 2 ? T("A pessoa recebe o pedido e escolhe se aceita.") : T("S\u00F3 voc\u00EA deixa de ouvir e de ler essa pessoa."), 17, kGrey); text(650, 818, part == 3 ? T("Se a corrida estiver rolando, um bot assume o carro.") : part == 2 ? T("Amigos aparecem na sua lista, mesmo fora da sala.") : T("D\u00E1 para voltar atr\u00E1s na hora que quiser."), 17, kGrey);
        const float w = button(1420, 874, T("Confirmar"), Ok, 'r'); button(1420 - w - 30, 874, T("Voltar"), Back, 'r');
        if (hit(Back)) { part = 0; keepProfile(); to(Screen::Room); }
        else if (hit(Ok) && part == 3) { g_message = F("Tirar {0} da sala?", g_person); pick(Screen::Expel) = 1; to(Screen::Expel); }
        else if (hit(Ok) && part == 2)
        {
            if (!friend_) note(T("Ainda n\u00E3o achei essa pessoa na lista: tente de novo")); else if (friend_->friendly) note(F("{0} j\u00E1 \u00E9 seu amigo", g_person)); else if (friend_->asked) note(T("O pedido j\u00E1 foi enviado")); else if (friend_->blocked) note(T("Essa pessoa est\u00E1 bloqueada"));
            else { srpeople::ask(friend_->id); note(F("Pedido enviado para {0}", g_person)); part = 0; to(Screen::Room); }
        }
        else if (hit(Ok)) { now_.voice = on & 1; now_.chat = on & 2; if (Mute *const m = muteOf(g_person)) *m = now_; else g_mutes.push_back(now_); part = 0; keepProfile(); to(Screen::Room); note(F(on == 1 ? "{0}: voz mutada" : on == 2 ? "{0}: chat mutado" : on ? "{0}: voz e chat mutados" : "{0}: sem mutar nada", g_person)); }
    }
    void message(const char *title, const std::vector<std::string> &items, int &on)
    {
        const Pop window; popup(560, 360, 800, 330, title, kRed); float cap = 21; while (cap > 11 && srpaint::width(g_message, cap) > 720) cap -= 0.5f; text(960, 472 - cap / 2, g_message, cap, kWhite, Plain, 'c');
        if (items.size() > 1) { if (hit(Left) || hit(Up)) on = (on + int(items.size()) - 1) % int(items.size()); if (hit(Right) || hit(Down)) on = (on + 1) % int(items.size()); }
        float x = items.size() > 1 ? 640.0f : 860.0f;
        for (int k = 0; k < int(items.size()); ++k) { plate(x, 540, 280, 66, k == on ? kPurple : kSoft, k == on ? kLilac : kEdge, 0.3f); text(x + 150, 562, items[size_t(k)], 22, kWhite, Plain, 'c'); x += 330; }
        button(1320, 630, T("Confirmar"), Ok, 'r');
    }
    void sureScreen()
    {
        if (srroom::view().in) sala(srroom::view(), false); else behind(-1);
        dim(160); int &on = pick(Screen::Sure); message(T("SAIR DA SALA"), {T("Sair"), T("Ficar")}, on);
        if (hit(Back) || (hit(Ok) && on == 1)) to(g_after);
        else if (hit(Ok)) { srroom::leave(); g_ready = false; g_car = -1; if (g_step == Step::Menu) { sronline::alone(); srmods::physics(srcfg::get().physics); } to(Screen::Modes); }
    }
    void expelScreen()
    {
        const srroom::View &v = srroom::view(); bool there = false; for (const auto &s : v.seats) there = there || (s.used && s.nick == g_person);
        if (!v.in || !v.host || !there) { to(Screen::Room); return; }
        sala(v, false); dim(160); int &on = pick(Screen::Expel); message(T("EXPULSAR DA SALA"), {T("Expulsar"), T("Cancelar")}, on);
        if (hit(Back) || (hit(Ok) && on == 1)) to(Screen::Person);
        else if (hit(Ok)) { srroom::expel(g_person); pick(Screen::Room) = 0; to(Screen::Room); note(F("O dono tirou {0} da sala", g_person)); }
    }
    void troubleScreen()
    {
        behind(-1); dim(160); int on = 0; message(T("AVISO"), {T("Entendi")}, on);
        if (hit(Ok) || hit(Back)) { const Screen s = g_after; g_after = Screen::Modes; to(s); }
    }
    std::string clock(float t) { if (!(t > 0.0f) || t > 5999.0f) return "--"; char s[24]; const int c = int(t * 100.0f + 0.5f); std::snprintf(s, sizeof s, "%02d:%02d.%02d", c / 6000, c / 100 % 60, c % 100); return s; }
    void leaveRace(bool again) { g_fromRace = sronline::fight().on && sronline::stage() < 8; g_again = again; g_ready = false; g_step = Step::Leaving; to(Screen::Room); }
    // The points of a race with other people: once, when mine is known and the others have come too, or cannot be waited for.
    void tally(bool last)
    {
        if (g_tallied) return;
        const auto f8 = sronline::fight(); if (f8.on && !f8.done && !last) return; // (who is out waits for the others)
        const auto f = sronline::finals(); std::vector<std::pair<float, int>> order; int people = 0, came = 0; bool mine = false;
        for (const auto &o : f) { people += o.who >= 0; if (o.known || (last && f8.on)) { order.push_back({o.known ? o.total : 900.0f, o.who}); came += o.who >= 0; mine = mine || o.who == sronline::me(); } }
        if (!mine) return;
        if (g_tallyAt == 0.0) g_tallyAt = now();
        if (came < people && !last && now() - g_tallyAt < 15.0) return;
        g_tallied = true; std::stable_sort(order.begin(), order.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
        std::vector<std::pair<std::string, int>> places; int me = -1;
        for (int k = 0; k < int(order.size()); ++k) if (const int who = order[size_t(k)].second; who >= 0 && who < 8) { if (order[size_t(k)].first > 5990.0f) continue; places.push_back({g_names[who].nick, k}); if (who == sronline::me()) me = k; }
        if (people >= 2) { if (places.size() < 2u) places.push_back({"-", 7}); srpeople::raced(srroom::view().race ? srroom::view().race : g_started, places, me); }
    }
    // The clock has run out: whoever still looks at the results goes on by itself, and whoever is back in the room is ready.
    void goesOn()
    {
        static uint32_t went = 0; const srroom::View &v = srroom::view();
        if (!v.in || v.phase != srroom::Phase::Racing || v.nextIn < 0.0f || v.nextIn > 0.05f || went == v.race || !v.race) return;
        went = v.race; if (g_step == Step::Racing || g_step == Step::Loading || g_step == Step::Going) return;
        std::fprintf(stderr, "[lobby] on to the next race\n"); if (g_step == Step::Done) { tally(true); leaveRace(true); } else g_again = true;
    }
    std::string driverOf(const char *car) { int count; const Pilot *const all = pilots(count); for (int i = 0; i < count; ++i) if (all[i].car == car) return all[i].name; return "..."; }
    int faceOf(const char *car) { int count; const Pilot *const all = pilots(count); for (int i = 0; i < count; ++i) if (all[i].car == car) return i; return 0; }
    std::string nameOf(const sronline::Fight::One &c) { return c.who >= 0 && c.who < 8 && !g_names[c.who].nick.empty() ? g_names[c.who].nick : driverOf(c.car); }
    void results()
    {
        static int on = 0; static uint32_t race = 0; static int seen = -1; tally(false); // seen: 0 the race, 1 the championship, -1: first the one, then the other
        if (race != g_started) { race = g_started; seen = -1; on = 0; }
        int count; const Pilot *all = pilots(count); const srroom::View &v = srroom::view(); const auto fight = sronline::fight();
        const bool points = g_raceRound > 0 && !v.table.empty() && (seen < 0 ? now() - g_sceneAt > 6.0 : seen == 1);
        static bool was = false; static double turnedAt = 0.0; if (was != points) { was = points; turnedAt = now(); } const double rowsFrom = std::max(g_sceneAt, turnedAt);
        auto f = sronline::finals();
        const auto rank = [&](int i) { const auto &o = f[size_t(i)]; return fight.on && !o.known ? 1000.0f - 20.0f * float(fight.cars[i].broke) - 10.0f * fight.cars[i].health : o.total; }; // whole ones stand before those who are out
        std::vector<int> order; for (int i = 0; i < 8; ++i) order.push_back(i);
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { const auto &x = f[size_t(a)], &y = f[size_t(b)]; return fight.on ? rank(a) < rank(b) : x.known != y.known ? x.known : x.known && x.total < y.total; });
        veil(static_cast<unsigned char>(140 * in(0))); box(140, 58, 1640, 924, {14, 17, 28, 255}, kNone, 0, 26); /* over the game's own plate from the first picture on */ const Slide all1(0, -60, in(0)); box(170, 70, 1580, 900, {14, 17, 28, 244}, {140, 96, 230, 255}, 2, 26); { const char *const title = points ? T("CAMPEONATO") : fight.on ? T("SOBREVIV\u00CANCIA") : T("RESULTADO"); float cap = 44; while (cap > 20 && srpaint::width(title, cap, Slanted) > 400) cap -= 1; text(230, 134 - cap / 2, title, cap, kWhite, Slanted); }
        int people = 0, done = 0; for (const auto &o : f) { people += o.who >= 0; done += o.known; }
        const Color pale{206, 196, 236, 255};
        if (points && g_raceRound == srroom::kRounds && v.nextIn >= 0.0f) { const auto &r = v.table[0]; star(250, 190, 19, kGold); fit(284, 176, F("{0} \u00E9 o campe\u00E3o!", r.person ? r.nick : r.car >= 0 && r.car < count ? all[r.car].name : std::string("...")), 27, 640, kGold); }
        else if (fight.on && !fight.done) { const int left = int(std::ceil(fight.left)); char t[12]; std::snprintf(t, sizeof t, "%d:%02d", left / 60, left % 60); fit(230, 178, F("Restam {0} carros", fight.alive) + " \u00B7 " + F("acaba em {0}", t), 20, 700, kGold); }
        else if (fight.on) { const auto &c = fight.cars[order[0]]; fit(230, 178, F("{0} venceu!", nameOf(c)) + " \u00B7 " + kTracks[g_raceRules.track % srroom::kTrackKinds] + " \u00B7 " + crowd(people), 20, 700, kGold); }
        else fit(230, 178, (g_raceRound > 0 ? F("Corrida {0} de {1}", g_raceRound, srroom::kRounds) : std::string(T("Corrida r\u00E1pida"))) + " \u00B7 " + kTracks[g_raceRules.track % srroom::kTrackKinds] + " \u00B7 " + crowd(people), 20, 700, pale);
        box(230, 222, 1460, 3, kPurple);
        if (v.in && (v.nextTrack >= 0 || v.phase == srroom::Phase::Waiting || v.rules.next == 1)) // drawn already
        {
            const int t = v.nextTrack >= 0 ? v.nextTrack : v.rules.track % srroom::kTrackKinds, way = v.nextTrack >= 0 ? v.nextRoute : v.rules.route % 6; const float come = since(g_sceneAt, 0.9, 0.35); const Slide drawn(260, 0, come);
            photo(t, 1514, 92, 176, 99); box(1514, 92, 176, 99, kNone, kLilac, 2); text(1492, 100, T("PR\u00D3XIMA PISTA"), 16, kGold, Slanted, 'r'); text(1492, 128, kTracks[t], 28, kWhite, Slanted, 'r'); text(1492, 172, routeOf(t, way), 17, pale, Plain, 'r');
            const float clock = 1492 - std::max({srpaint::width(kTracks[t], 28, Slanted), srpaint::width(T("PR\u00D3XIMA PISTA"), 16, Slanted), srpaint::width(routeOf(t, way), 17)}) - 74; // clear of the longest name
            if (!fight.on || fight.done) rests(clock, 142, clock - 58, 132, 'r');
        }
        const auto colour = [&](int k) { return k == 0 ? kGold : k == 1 ? Color{214, 220, 232, 255} : k == 2 ? Color{222, 146, 88, 255} : kPure; };
        const auto line = [&](int k, bool mine) { box(220, 280 + 72.0f * k, 1480, 64, mine ? Color{90, 38, 172, 255} : k % 2 ? Color{34, 40, 57, 255} : Color{26, 31, 45, 255}); };
        const auto bot = [&](float x, float y) { box(x, y + 18, 58, 28, {82, 92, 116, 255}); text(x + 29, y + 26, T("BOT"), 13, kWhite, Plain, 'c'); };
        text(240, 246, T("POS"), 16, kGrey, Slanted); text(400, 246, T("NOME"), 16, kGrey, Slanted); text(1660, 246, T("PONTOS"), 16, kGrey, Slanted, 'r');
        if (points)
        {
            const std::string me = g_nick; std::vector<int> rows; int mineAt = -1; for (int i = 0; i < int(v.table.size()); ++i) if (v.table[size_t(i)].person && v.table[size_t(i)].nick == me) mineAt = i;
            for (int i = 0; i < std::min(8, int(v.table.size())); ++i) rows.push_back(i); if (mineAt >= 8) rows.back() = mineAt;
            for (int c = 0; c < srroom::kRounds; ++c) { const float x = 960 + 166.0f * c; const int t = v.tracks[c]; const bool known = c < g_raceRound && t >= 0; if (c == g_raceRound - 1) box(x - 142, 238, 156, 8 + 72.0f * float(rows.size()) + 36, {90, 38, 172, 70}); fit(x, 246, known ? std::string(kTracks[t]) : F("Corrida {0}", c + 1), 15, 140, c == g_raceRound - 1 ? kGold : kGrey, 'r'); }
            for (int k = 0; k < int(rows.size()); ++k)
            {
                const Slide moved(700, 0, since(rowsFrom, 0.06 + 0.06 * k, 0.32)); const auto &r = v.table[size_t(rows[size_t(k)])]; const float y = 280 + 72.0f * k; line(k, rows[size_t(k)] == mineAt); if (g_raceRound > 0) box(960 + 166.0f * (g_raceRound - 1) - 142, y, 156, 64, {140, 96, 230, 60});
                text(262, y + 20, number(rows[size_t(k)] + 1), 26, colour(rows[size_t(k)]), Slanted); const bool here = !r.person || std::any_of(std::begin(v.seats), std::end(v.seats), [&](const srroom::Seat &s) { return s.used && s.nick == r.nick; });
                visage(r.person ? looks(r.nick, r.face) : std::max(0, r.car), 326, y + 4, 56); const std::string name = r.person ? r.nick : r.car >= 0 && r.car < count ? all[r.car].name : "..."; float cap = 22; while (cap > 12 && srpaint::width(name, cap, Slanted) > (r.person ? 400.0f : 330.0f)) cap -= 0.5f; const float w = text(400, y + 32 - cap / 2, name, cap, here ? kWhite : kGrey, Slanted);
                if (!r.person) bot(400 + w + 18, y); else if (!here) text(400 + w + 20, y + 25, T("saiu"), 14, kGrey);
                for (int c = 0; c < srroom::kRounds; ++c) text(960 + 166.0f * c, y + 21, c >= g_raceRound ? "" : r.got[c] < 0 ? "--" : number(r.got[c]), 22, r.got[c] == srroom::kGiven[0] ? kGold : r.got[c] < 0 ? kGrey : kWhite, Slanted, 'r');
                text(1660, y + 19, number(r.sum()), 27, kGold, Slanted, 'r');
            }
        }
        else
        {
            if (fight.on) { text(1140, 246, T("DESTRUIU"), 16, kGrey, Slanted, 'r'); text(1430, 246, T("AGUENTOU"), 16, kGrey, Slanted, 'r'); }
            else { text(1140, 246, T("TEMPO"), 16, kGrey, Slanted, 'r'); text(1430, 246, T("MELHOR VOLTA"), 16, kGrey, Slanted, 'r'); }
            for (int k = 0; k < 8; ++k)
            {
                const Slide moved(700, 0, since(rowsFrom, 0.16 + 0.07 * k, 0.32));
                const int at = order[size_t(k)]; const auto &o = f[size_t(at)]; const auto &c8 = fight.cars[at]; const float y = 280 + 72.0f * k; const bool mine = o.who == sronline::me() && o.who >= 0, whole = fight.on && !c8.out; line(k, mine);
                int pilot = -1; for (int i = 0; i < count; ++i) if (all[i].car == o.car) pilot = i;
                text(262, y + 20, o.known || fight.on ? number(k + 1) : "-", 26, !o.known && !fight.on ? kGrey : colour(k), Slanted);
                const bool person = o.who >= 0 && o.who < 8;
                visage(person ? looks(g_names[o.who].nick, g_names[o.who].face) : pilot, 326, y + 4, 56, fight.on && c8.out ? 0.55f : 1.0f);
                const float w = text(400, y + 21, person ? g_names[o.who].nick : pilot >= 0 ? all[pilot].name : "...", 22, fight.on && c8.out ? Color{170, 176, 196, 255} : kWhite, Slanted);
                if (!person) bot(400 + w + 18, y); else if (pilot >= 0) text(400 + w + 24, y + 25, all[pilot].model, 15, {200, 190, 230, 255});
                const bool never = o.known && o.total > 5990.0f; const std::string got = o.known && !never ? "+" + number(srroom::kGiven[k]) : "--";
                if (fight.on)
                {
                    text(1140, y + 21, number(c8.broke) + " KO", 22, c8.broke ? kGold : kGrey, Slanted, 'r');
                    if (whole && !fight.done) { box(1290, y + 24, 140, 16, {12, 15, 25, 255}, {90, 98, 124, 255}, 1.5f); const float h = std::clamp(c8.health, 0.0f, 1.0f); if (h > 0.02f) box(1292, y + 26, 136 * h, 12, h > 0.5f ? kGreen : h > 0.25f ? kGold : kBad); }
                    else if (whole) text(1430, y + 21, T("Inteiro"), 22, kGreen, Slanted, 'r');
                    else { const int s = int(c8.life); char t[12]; std::snprintf(t, sizeof t, "%d:%02d", s / 60, s % 60); text(1430, y + 21, t, 22, kWhite, Slanted, 'r'); }
                }
                else { text(1140, y + 21, never ? T("N\u00E3o chegou") : o.known ? clock(o.total) : T("Correndo"), 22, o.known && !never ? kWhite : kGrey, o.known && !never ? Slanted : Plain, 'r'); text(1430, y + 21, o.known ? clock(o.best) : "--", 22, kWhite, Slanted, 'r'); }
                text(1660, y + 21, got, 22, kGold, Slanted, 'r');
            }
        }
        const char *const names[] = {g_raceRound > 0 && g_raceRound < srroom::kRounds ? T("Estou pronto") : T("Jogar de novo"), T("Trocar piloto"), T("Sair")};
        if (hit(Left)) on = (on + 2) % 3;
        if (hit(Right)) on = (on + 1) % 3;
        float room = 1700 - button(1700, 890, T("Confirmar"), Ok, 'r') - 230; float x = 230, cap = 31;
        if (g_raceRound > 0 && !v.table.empty()) { room -= 24 + button(230 + room - 24, 890, points ? T("Ver a corrida") : T("Ver os pontos"), Square, 'r'); if (hit(Square)) seen = points ? 0 : 1; }
        const auto all3 = [&] { float w = 116 + 60; for (const char *const n : names) w += srpaint::width(n, cap) + 62; return w; }; while (cap > 17 && all3() > room) cap -= 0.5f;
        for (int k = 0; k < 3; ++k) x += item(x, 884, names[k], k == on, kPurple, cap, 58) + (k == on ? 116.0f : 30.0f);
        if (!hit(Ok)) return;
        tally(true); const int what = on; on = 0;
        if (what == 0) leaveRace(true);
        else if (what == 1) { leaveRace(false); openPilots(false); g_again = true; } // chosen: ready for the next one
        else { srroom::leave(); g_car = -1; leaveRace(false); to(Screen::Modes); }
    }
    void raceMenu()
    {
        static int on = 0;
        dim(110); const Pop window; popup(660, 330, 600, 420, T("CORRIDA ONLINE"), kRed); text(960, 426, T("Os outros continuam correndo"), 17, kGrey, Plain, 'c');
        const char *const names[] = {T("Continuar"), T("Sair da corrida")};
        if (hit(Up) || hit(Down)) on = 1 - on;
        for (int k = 0; k < 2; ++k) item(730, 480 + 84.0f * k, names[k], k == on, kRed, 34, 66);
        button(1220, 684, T("Confirmar"), Ok, 'r');
        if (hit(Back) || hit(Start) || (hit(Ok) && on == 0)) { on = 0; g_raceMenu = false; g_release = true; }
        else if (hit(Ok)) { on = 0; g_raceMenu = false; leaveRace(false); g_fromRace = true; }
    }
    // --- the people: who is online, my friends, the ranking
    std::string standing(const srpeople::Person &p)
    {
        if (p.id == srpeople::me().id) return T("Voc\u00EA");
        if (srroom::id() && p.room == srroom::id()) return T("Na sua sala");
        switch (p.state)
        {
        case srpeople::Menus: return T("No menu");
        case srpeople::Alone: return T("Correndo sozinho");
        case srpeople::InRoom: return p.open == 0 ? T("Partida privada") : p.open == 2 ? T("Sala com senha") : std::string(T("Na sala")) + " \u00B7 " + number(p.people) + "/8";
        case srpeople::Racing: return p.open == 0 ? T("Partida privada") : std::string(T("Correndo")) + " \u00B7 " + kTracks[p.track % srroom::kTrackKinds];
        default: return T("Fora do ar");
        }
    }
    Color standingColor(const srpeople::Person &p)
    {
        return !p.here() ? Color{120, 130, 152, 255} : p.in() && p.open == 0 ? kGrey : p.in() && p.open == 2 ? kGold : p.state == srpeople::Racing || p.state == srpeople::Alone ? Color{150, 190, 255, 255} : kGreen;
    }
    bool calledNow(uint64_t id) { for (const auto &c : g_called) if (c.first == id && now() - c.second < 12.0) return true; return false; }
    void callPerson(const srpeople::Person &p) { std::erase_if(g_called, [&](const auto &c) { return c.first == p.id; }); g_called.push_back({p.id, now()}); srpeople::invite(p.id); note(F("Chamei {0} para a sala", p.nick)); }
    void enterRoom(const srpeople::Person &p, const std::string &code)
    {
        srroom::Found f; f.at = p.keeper; f.id = p.room; f.name = p.name; f.host = p.nick; f.rules.track = p.track; f.rules.open = p.open; f.people = p.people; f.racing = p.state == srpeople::Racing; f.locked = p.open == 2; g_target = f;
        if (code.empty() && f.locked) { g_what = What::JoinPass; g_word.clear(); pick(Screen::Word) = 0; while (GetCharPressed() > 0) {} to(Screen::Word); return; }
        g_car = -1; g_ready = false; g_quick = false; if (code.empty()) srroom::enter(f, {}, self()); else srroom::accept(f, code, self());
        g_searching = now(); to(Screen::Search);
    }
    void peopleScreen()
    {
        srpeople::look(true); static int top = 0; static double turned = -10.0; int &on = pick(Screen::People);
        if (g_home == Screen::Room && !srroom::view().in) { g_home = Screen::Modes; g_inviting = false; }
        if (!g_inviting || g_tab > 1) { if (hit(Left)) { g_tab = (g_tab + 2) % 3; on = 0; g_whom = 0; turned = now(); } if (hit(Right)) { g_tab = (g_tab + 1) % 3; on = 0; g_whom = 0; turned = now(); } }
        else if (hit(Left) || hit(Right)) { g_tab ^= 1; on = 0; g_whom = 0; turned = now(); }
        const std::vector<srpeople::Person> &all = g_tab == 0 ? srpeople::around() : g_tab == 1 ? srpeople::friends() : srpeople::ranking(); const int n = int(all.size()); const bool rank = g_tab == 2;
        if (g_whom) for (int k = 0; k < n; ++k) if (all[size_t(k)].id == g_whom) on = k;
        if (n) { if (hit(Up)) on = (on + n - 1) % n; if (hit(Down)) on = (on + 1) % n; }
        on = std::clamp(on, 0, std::max(0, n - 1)); g_whom = n ? all[size_t(on)].id : 0; const int skip = rank ? 3 : 0, seen = rank ? 6 : 8; // the three best stand above the list
        top = std::clamp(top, std::max(skip, on - seen + 1), std::max(skip, on)); top = std::max(skip, std::min(top, std::max(skip, n - seen)));
        dotMe(); dotsOf(all, 7, g_whom, rank); stage(sight(rank ? VRank : g_tab ? VFriends : VOnline), g_whom);
        const char *const titles[] = {T("CORREDORES ONLINE"), T("AMIGOS"), T("RANK MUNDIAL")}, *const tabs[] = {T("Online"), T("Amigos"), T("Rank")}; int here = 0; for (const auto &p : srpeople::friends()) here += p.here();
        banner(g_inviting ? T("CHAMAR PARA A SALA") : titles[g_tab], {}, g_tab == 0 ? number(srpeople::online()) : g_tab == 1 ? number(here) : std::string());
        {
            const Slide s(-420, 0, in(0)); const int shown = g_inviting ? 2 : 3; float x = 252; for (int k = 0; k < shown; ++k) { const std::string t = std::string(tabs[k]) + (k < 2 ? " \u00B7 " + number(k ? here : srpeople::online()) : ""); const float w = srpaint::width(t, 14.5f) + 46; const bool this1 = k == g_tab; plate(x, 136, w, 38, this1 ? kV1 : kD0, this1 ? kVl : kLn, 0.38f, false); text(x + w / 2 + 7, 148, t, 14.5f, this1 ? kWhite : kPale, Plain, 'c'); x += w + 12; }
        }
        corner(rank ? T("OS MELHORES DO MUNDO") : g_tab ? T("SEUS AMIGOS NO MAPA") : T("QUEM EST\u00C1 ONLINE"), srpeople::world() ? T("O planeta gira at\u00E9 a pessoa escolhida") : srpeople::waiting() && srfar::net() == srfar::Net::Off ? T("Sem conex\u00E3o com o servi\u00E7o") : rank ? T("Quem voc\u00EA j\u00E1 encontrou") : srfar::net() != srfar::Net::Off ? T("Na internet e na sua rede") : T("Pessoas da sua rede"));
        const auto unread = [&](const srpeople::Person &p, float x, float y) { if (const int m = srpeople::unread(p.id)) { disc(x, y, 13, kRed, kPure, 2); text(x, y - 6, m > 9 ? "9+" : number(m), 12, kPure, Plain, 'c'); } };
        const auto fresh_ = [&](const srpeople::Person &p, int k) { return std::min(in(1 + k), std::min(fresh("pessoa " + std::to_string(g_tab) + std::to_string(p.id), 0.30), since(turned, 0.02 * k, 0.24))); };
        if (rank)
        {
            static const struct { int k; float x, h; Color c; } steps[] = {{1, 116, 150, {190, 200, 220, 255}}, {0, 330, 204, {255, 196, 60, 255}}, {2, 544, 126, {214, 130, 70, 255}}}; constexpr float base = 516;
            for (const auto &o : steps)
            {
                const auto deep = [](unsigned char v) { return static_cast<unsigned char>(float(v) * 0.42f); }; const bool there = o.k < n, this1 = there && o.k == on; const Slide s(0, 160, in(1 + o.k)); const float y = base - o.h;
                if (this1) shape({{o.x - 4, base}, {o.x + 10, y}, {o.x + 190, y}, {o.x + 204, base}}, {150, 70, 255, 230}, kNone, 0, 20); shape({{o.x - 4, base}, {o.x + 10, y}, {o.x + 190, y}, {o.x + 204, base}}, this1 ? kV0 : Color{deep(o.c.r), deep(o.c.g), deep(o.c.b), 255}, this1 ? kVl : o.c, this1 ? 3.0f : 2.4f); text(o.x + 100, y + 16, number(o.k + 1), 40, there ? kWhite : Color{255, 255, 255, 110}, Slanted, 'c', true); if (!there) continue;
                const srpeople::Person &p = all[size_t(o.k)]; const bool me = p.id == srpeople::me().id; visage(looks(p.nick, p.face), o.x + 56, y - 98, 88, p.here() || me ? 1.0f : 0.72f); fitted(o.x + 100, base - 60, p.nick, 16.5f, 172, me ? kSun : kWhite, Slanted, 'c'); fitted(o.x + 100, base - 30, F(p.points == 1 ? "{0} ponto" : "{0} pontos", p.points), 14, 176, kBright, Plain, 'c');
            }
        }
        for (int k = 0; k < seen; ++k)
        {
            const int i = top + k; if (i >= n) break; const float h = rank ? 64.0f : 82.0f, y = rank ? 534 + 73.0f * float(k) : 200 + 94.0f * float(k), w = wideAt(y, h), r = X0 + w - 6; const srpeople::Person &p = all[size_t(i)]; const bool this1 = i == on, me = p.id == srpeople::me().id, there = p.here() || me; const Slide s(-500, 0, fresh_(p, k));
            if (this1) slab(X0, y, w, h, true); else if (there) srpaint::slat(X0, y, w, h, kD0, me ? Color{66, 38, 128, 255} : kD1, me ? kSun : kLn); else srpaint::slat(X0, y, w, h, kEmpty0, kEmpty1, kEmptyLine);
            const std::string land = srlands::name(me ? myLand() : p.land); const Color name = me ? kSun : there ? kWhite : Color{176, 166, 212, 255};
            if (rank)
            {
                text(X0 + 62, y + 22, p.place > 0 ? number(p.place) : number(i + 1), p.place > 99 ? 16.0f : 21.0f, kSun, Slanted, 'c'); visage(looks(p.nick, p.face), X0 + 96, y + 8, 48, there ? 1.0f : 0.6f); const float z = fitted(X0 + 160, y + 24, p.nick, 17, 250, name, Slanted); const float q = text(r - 4, y + 23, number(int(p.points)), 17, kWhite, Plain, 'r'); if (const float space = r - q - 24 - (X0 + 178 + z); !land.empty() && space > 50) fitted(X0 + 178 + z, y + 27, land, 12.5f, space, this1 ? kBright : kPale); continue;
            }
            visage(looks(p.nick, p.face), X0 + 30, y + 12, 58, there ? 1.0f : 0.55f); unread(p, X0 + 88, y + 20); const bool closed = p.in() && p.open != 1 && !(srroom::id() && p.room == srroom::id());
            float right = r; if (p.ping >= 0) { const Color b = bars(r - 86, y + h / 2 - 11, p.ping, 20); text(r - 4, y + h / 2 - 6, number(p.ping), 13.5f, b, Plain, 'r'); right = r - 104; }
            const std::string state = g_inviting && calledNow(p.id) ? std::string(T("Chamei, esperando...")) : p.asked && g_tab == 1 ? std::string(T("Pedido enviado")) : standing(p); const Color c = !there ? kFaint : p.in() && p.open == 0 ? kPale : p.in() && p.open == 2 ? kSun : p.state == srpeople::Racing || p.state == srpeople::Alone ? kSky : kLime;
            const float z = fitted(X0 + 108, y + 20, p.nick, 18, 236, name, Slanted); if (p.friendly && g_tab != 1) star(X0 + 108 + z + 20, y + 29, 9); const float b = pill(right, y + h / 2 - 14, state, c, 'r', 12.5f, std::max(100.0f, right - X0 - 108 - z - 44)); if (closed) lock(right - b - 32, y + h / 2 - 14, 27);
            fitted(X0 + 100, y + 51, land.empty() ? F(p.points == 1 ? "{0} ponto" : "{0} pontos", p.points) : land, 13, right - b - (closed ? 40 : 8) - X0 - 104, this1 ? kBright : there ? kPale : kFaint);
        }
        if (!n)
        {
            const Slide s(0, 40, in(5)); const float cx = X0 + (rank ? 350.0f : wideAt(450, 60) / 2 + 20), y = rank ? 610.0f : 420.0f; if (!rank) globe(cx, y, 70, kFine, 7);
            fitted(cx, y + (rank ? 0 : 116), g_tab == 0 ? T("Ningu\u00E9m online por enquanto") : g_tab == 1 ? T("Voc\u00EA ainda n\u00E3o tem amigos aqui") : T("Ningu\u00E9m no rank ainda"), 26, 640, kWhite, Plain, 'c'); fitted(cx, y + (rank ? 50 : 166), g_tab == 0 ? T("Quando algu\u00E9m abrir o Online, aparece aqui.") : g_tab == 1 ? T("Adicione pelo nome, ou pela lista de corredores online.") : T("Corra com outra pessoa para marcar pontos."), 18, 620, kPale, Plain, 'c');
        }
        else
        {
            const srpeople::Person &p = all[size_t(on)]; const bool me = p.id == srpeople::me().id, mine = srroom::id() && p.room == srroom::id(); const Slide s(0, 200, in(4)); const float x = card(880, 166, rank ? kSun : g_tab ? kLime : Color{255, 190, 60, 255}), t = chosen(0.22); push(30 * (1.0f - t), 0, t);
            visage(looks(p.nick, p.face), x, 902, 122); const float z = fitted(x + 144, 902, p.nick, 24, 330, me ? kSun : kWhite, Slanted); { const std::string land = srlands::name(me ? myLand() : p.land); if (!land.empty()) fitted(x + 144 + z + 24, 907, land, 15, 1840 - x - 168 - z, kPale); }
            fitted(x + 136, 942, standing(p), 16, 320, me ? kSun : !p.here() ? kFaint : kLime); 
            const char *a = "", *b = ""; if (me) { a = T("Esse \u00E9 voc\u00EA."); b = T("Corridas com 2 pessoas ou mais contam."); } else if (mine) a = T("J\u00E1 est\u00E1 na sala com voc\u00EA."); else if (!p.here()) { a = T("N\u00E3o est\u00E1 jogando agora."); } else if (p.in() && p.open == 0) { a = T("A partida \u00E9 privada:"); b = T("s\u00F3 entra quem for chamado."); } else if (p.enters()) { a = p.open == 2 ? T("A sala pede senha.") : p.state == srpeople::Racing ? T("Partida p\u00FAblica: d\u00E1 para entrar") : T("Partida p\u00FAblica: pode entrar!"); b = p.open == 2 ? "" : p.state == srpeople::Racing ? T("no lugar de um bot.") : ""; } else if (p.in()) { a = p.people >= 8 ? T("A sala est\u00E1 cheia.") : T("Agora n\u00E3o d\u00E1 para entrar:"); b = p.people >= 8 ? "" : T("a corrida est\u00E1 come\u00E7ando ou acabando."); } else { a = T("Voc\u00EA pode chamar"); b = T("para a sua partida."); }
            fitted(x + 144, 972, std::string(a) + (*b ? std::string(" ") + b : std::string()), 15.5f, 1840 - x - 144, kWhite);
            const std::pair<const char *, std::string> facts[] = {{T("Pontos"), number(int(p.points))}, {T("Vit\u00F3rias"), number(int(p.wins))}, {T("Corridas"), number(int(p.races))}, {T("Lugar no rank"), p.place > 0 ? number(p.place) : "-"}}; float q = x + 144; for (const auto &f : facts) { const float cap = 14, w = srpaint::width(f.first, cap); text(q, 1008, f.first, cap, kPale); q += w + 9; q += text(q, 1006.5f, f.second, 16, kSun) + 26; }
            pop();
        }
        const srpeople::Person *const p = n ? &all[size_t(on)] : nullptr; const bool other = p && p->id != srpeople::me().id;
        { const Slide s(0, 110, in(7)); float x = 56; x += button(x, 988, T("Voltar"), Back) + 14; if (other) x += button(x, 988, g_inviting ? T("Chamar") : T("Op\u00E7\u00F5es"), Ok) + 14; button(x, 988, T("Adicionar pelo nome"), Square); }
        if (hit(Back)) { const Screen back = g_home; g_inviting = false; g_home = Screen::Modes; to(back); }
        else if (hit(Square)) { g_what = What::Friend; g_word.clear(); pick(Screen::Word) = 0; while (GetCharPressed() > 0) {} to(Screen::Word); }
        else if (hit(Ok) && other)
        {
            if (!g_inviting) { pick(Screen::Act) = 0; to(Screen::Act); }
            else if (!p->here()) note(F("{0} n\u00E3o est\u00E1 online agora", p->nick));
            else if (p->room && p->room == srroom::id()) note(F("{0} j\u00E1 est\u00E1 na sala", p->nick));
            else if (calledNow(p->id)) note(F("J\u00E1 chamei {0}", p->nick));
            else callPerson(*p);
        }
    }
    void actScreen()
    {
        const srpeople::Person *const found = srpeople::find(g_whom); if (!found) { to(Screen::People); return; }
        const srpeople::Person p = *found; const bool room = srroom::view().in, same = room && p.room && p.room == srroom::id(); int &on = pick(Screen::Act);
        still(peopleScreen); if (g_screen != Screen::Act) return; dim(150); const Pop window; popup(560, 150, 860, 800, T("OP\u00C7\u00D5ES DO CORREDOR"));
        visage(looks(p.nick, p.face), 608, 240, 110); text(744, 256, p.nick, 34, kWhite, Slanted); text(744, 314, standing(p), 19, standingColor(p));
        const char *whyNot = same ? T("J\u00E1 est\u00E1 na sua sala") : !p.here() ? T("Fora do ar") : !p.in() ? T("N\u00E3o est\u00E1 numa partida") : p.open == 0 ? T("Partida privada") : p.people >= 8 ? T("Sala cheia") : T("Tente j\u00E1 j\u00E1");
        struct Choice { std::string name, why; bool can; };
        const Choice all[] = {{p.in() && p.open == 2 ? T("Entrar com a senha") : T("Entrar na partida"), whyNot, p.enters() && !same}, {room ? T("Chamar para a sala") : T("Criar sala e chamar"), same ? T("J\u00E1 est\u00E1 na sua sala") : T("Fora do ar"), p.here() && !same && !p.blocked}, {T("Mandar mensagem"), p.blocked ? T("Bloqueado") : T("Fora do ar"), !p.blocked && (p.here() || srpeople::world())}, {p.friendly ? T("Tirar dos amigos") : p.asked ? T("Cancelar o pedido") : T("Adicionar como amigo"), p.blocked ? T("Bloqueado") : T("Fora do ar"), p.friendly || p.asked || (!p.blocked && (p.here() || srpeople::world()))}, {p.blocked ? T("Desbloquear") : T("Bloquear"), "", true}};
        if (hit(Up)) on = (on + 4) % 5;
        if (hit(Down)) on = (on + 1) % 5;
        for (int k = 0; k < 5; ++k)
        {
            const float y = 386 + 82.0f * k; const bool this1 = k == on; plate(608, y, 740, 66, this1 ? kPurple : kSoft, this1 ? kLilac : kEdge, 0.3f);
            text(654, y + 22, all[k].name, 22, all[k].can ? kWhite : Color{130, 140, 164, 255}); if (!all[k].can) text(1312, y + 25, all[k].why, 16, {150, 160, 184, 255}, Plain, 'r'); else if (this1) chevron(1306, y + 33, 12);
        }
        text(608, 812, on == 4 ? (p.blocked ? T("Volta a receber mensagens e convites.") : T("N\u00E3o recebe mais mensagens nem convites dessa pessoa.")) : on == 1 && !room ? T("Abre uma sala sua, p\u00FAblica, e manda o convite.") : "", 17, kGrey);
        { const float w = button(1370, 874, T("Confirmar"), Ok, 'r'); button(1370 - w - 30, 874, T("Voltar"), Back, 'r'); }
        if (hit(Back)) { to(Screen::People); return; }
        if (!hit(Ok)) return;
        if (!all[on].can) { note(all[on].why); return; }
        switch (on)
        {
        case 0: enterRoom(p, {}); break;
        case 1: if (room) { callPerson(p); to(Screen::People); } else { srroom::Rules r = g_rules; if (r.open == 2 && g_roomPass.size() < 3u) r.open = 1; g_car = -1; g_ready = false; g_quick = false; srroom::create(r, g_roomName, g_roomPass, self()); g_callAfter = p.id; if (srroom::view().in) { pick(Screen::Room) = -1; to(Screen::Room); } } break;
        case 2: srpeople::read(p.id); g_pick[26] = 0; while (GetCharPressed() > 0) {} to(Screen::Talk); break;
        case 3: if (p.friendly || p.asked) { srpeople::unfriend(p.id); note(p.friendly ? F("{0} saiu dos seus amigos", p.nick) : std::string(T("Pedido cancelado"))); } else { srpeople::ask(p.id); note(F("Pedido enviado para {0}", p.nick)); } to(Screen::People); break;
        default: srpeople::block(p.id, !p.blocked); note(F(p.blocked ? "{0} desbloqueado" : "{0} bloqueado", p.nick)); to(Screen::People); break;
        }
    }
    void talkScreen()
    {
        const char *const phrases[] = {T("Bora correr?"), T("J\u00E1 vou!"), T("Agora n\u00E3o d\u00E1"), T("Boa corrida!")}; int &on = g_pick[26];
        const srpeople::Person *const found = srpeople::find(g_whom); if (!found) { to(Screen::People); return; }
        const srpeople::Person p = *found; srpeople::read(p.id); const std::vector<srpeople::Line> &lines = srpeople::talk(p.id);
        for (int c = GetCharPressed(); c > 0; c = GetCharPressed())
            if (writes(c) && srpaint::count(g_typed) < 60) { g_byKeys = 1; if (c < 128) g_typed += char(c); else { g_typed += char(0xC0 | (c >> 6)); g_typed += char(0x80 | (c & 63)); } }
        if ((IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) && !g_typed.empty()) { while (g_typed.size() > 1 && (static_cast<unsigned char>(g_typed.back()) & 0xC0) == 0x80) g_typed.pop_back(); g_typed.pop_back(); }
        const std::string typed = g_typed; still(peopleScreen); g_typed = typed; if (g_screen != Screen::Talk) return; dim(150); const Pop window; popup(530, 90, 900, 900, T("MENSAGENS"));
        visage(looks(p.nick, p.face), 576, 176, 84); text(680, 190, p.nick, 28, kWhite, Slanted); text(680, 234, standing(p), 16, standingColor(p));
        box(576, 278, 808, 404, {12, 15, 25, 255}, {66, 76, 100, 255}, 1.5f);
        if (lines.empty()) text(980, 470, T("Nenhuma mensagem ainda. Mande a primeira!"), 18, kGrey, Plain, 'c');
        constexpr int seen = 7; const int from = std::max(0, int(lines.size()) - seen);
        for (int i = from; i < int(lines.size()); ++i)
        {
            const srpeople::Line &l = lines[size_t(i)]; const std::string said = srwords::phrase(l.words); const float y = 292 + 55.0f * float(i - from); float cap = 18; while (cap > 10 && srpaint::width(said, cap) > 660) cap -= 0.5f;
            const float w = srpaint::width(said, cap) + 36, x = l.mine ? 1366 - w : 594; const Slide s(l.mine ? 80.0f : -80.0f, 0, fresh("fala " + std::to_string(p.id) + (l.mine ? "m" + std::to_string(l.number) : "d" + std::to_string(i) + l.words), 0.24));
            box(x, y, w, 45, l.mine ? kPurple : Color{44, 52, 74, 255}, l.mine ? kLilac : Color{82, 94, 122, 255}, 1.5f, 8); text(x + 18, y + 23 - cap / 2, said, cap);
            if (l.mine) { if (l.state == 1) tick(x - 20, y + 23, 9); else text(x - 12, y + 16, l.state == 0 ? "..." : l.state == 2 ? T("recebe depois") : T("n\u00E3o chegou"), 13, l.state == 3 ? kBad : kGrey, Plain, 'r'); }
        }
        box(576, 698, 808, 54, {12, 15, 25, 255}, g_typed.empty() ? kPurple : kLilac, 2.4f); float cap = 19; while (cap > 11 && srpaint::width(g_typed, cap) > 740) cap -= 0.5f;
        const float w = g_typed.empty() ? 0.0f : text(598, 725 - cap / 2, g_typed, cap); if (g_typed.empty()) text(612, 716, T("Escreva, ou escolha uma frase"), 17, {110, 120, 144, 255}); if (std::fmod(now(), 1.0) < 0.6) box(598 + (w > 0.0f ? w + 7 : 0.0f), 710, 3, 30, kPure);
        for (int k = 0; k < 4; ++k) { const float x = 576 + 410.0f * (k % 2), y = 768 + 58.0f * (k / 2); const bool this1 = g_typed.empty() && k == on; box(x, y, 398, 48, this1 ? kPurple : Color{38, 45, 64, 255}, this1 ? kLilac : Color{66, 76, 100, 255}, 1.5f); text(x + 199, y + 15, phrases[k], 18, kWhite, Plain, 'c'); }
        if (hit(Up) || hit(Down)) on ^= 2;
        if (hit(Left) || hit(Right)) on ^= 1;
        { const float w2 = button(1384, 908, T("Enviar"), Ok, 'r'); button(1384 - w2 - 30, 908, T("Voltar"), Back, 'r'); }
        if (hit(Back)) to(Screen::People);
        else if (hit(Ok)) { srpeople::say(p.id, g_typed.empty() ? phrases[on & 3] : g_typed); g_typed.clear(); }
    }
    // Somebody calls me to a race, or asks to be a friend.
    void callScreen()
    {
        if (g_calls.empty()) { to(g_before); return; }
        const srpeople::Event e = g_calls.front(); const bool race = e.what == srpeople::Invite; static int on = 0; if (now() - g_popAt < 0.05) on = 0;
        still(g_before == Screen::Room ? roomScreen : g_before == Screen::List ? listScreen : g_before == Screen::People ? peopleScreen : modesScreen); if (g_screen != Screen::Call) return;
        dim(150); const Pop window; popup(540, 300, 840, 440, race ? T("CONVITE") : T("PEDIDO DE AMIZADE"), race ? kRed : kPurple);
        const float beat = race ? 1.0f + 0.03f * float(std::sin(now() * 5.0)) : 1.0f; push(0, 0, 1.0f, beat, 660, 456); visage(looks(e.who.nick, e.who.face), 590, 386, 140); pop();
        float cap = 34; while (cap > 18 && srpaint::width(e.who.nick, cap, Slanted) > 560) cap -= 1; text(764, 396, e.who.nick, cap, kWhite, Slanted); text(764, 450, race ? T("te chamou para a partida!") : T("quer ser seu amigo."), 23, kWhite);
        const int left = std::max(0, int(60.0 - (now() - e.at)));
        if (race) { const std::string sala = roomName(e.who.name, e.who.nick); text(764, 494, sala + " \u00B7 " + kTracks[e.who.track % srroom::kTrackKinds] + " \u00B7 " + number(e.who.people) + "/8", 16, {206, 196, 236, 255}); text(960, 676, srroom::view().in ? T("Se aceitar, voc\u00EA sai da sala em que est\u00E1.") : F("O convite vale por mais {0} s", left), 15, kGrey, Plain, 'c'); }
        const bool early = now() - g_popAt < 0.6; // what was about to be pressed for the screen behind is not an answer
        if (!early && (hit(Left) || hit(Right) || hit(Up) || hit(Down))) on ^= 1;
        const char *const names[] = {T("Aceitar"), T("Agora n\u00E3o")}; for (int k = 0; k < 2; ++k) { const float x = 590 + 380.0f * k; const bool this1 = k == on; plate(x, 566, 350, 72, this1 ? (k ? kPurple : Color{30, 132, 70, 255}) : kSoft, this1 ? kPure : kEdge, 0.3f); text(x + 182, 591, names[k], 24, kWhite, Plain, 'c'); }
        if (early || !(hit(Ok) || hit(Back))) return;
        const bool yes = hit(Ok) && on == 0; g_calls.erase(g_calls.begin()); srpeople::answer(e, yes); to(g_before);
        if (!yes) return;
        if (race) enterRoom(e.who, e.who.code.empty() ? "-" : e.who.code); else note(F("{0} agora \u00E9 seu amigo", e.who.nick));
    }
    // What the others see of me, and what comes from them.
    void meet()
    {
        const srroom::View &v = srroom::view(); const Step s = g_step; srpeople::Self me; me.nick = g_nick; me.face = g_face; if (g_land) me.land = srlands::mine();
        if (v.in)
        {
            const bool racing = v.phase == srroom::Phase::Racing; me.state = racing && (v.racers & (1u << v.me)) ? srpeople::Racing : srpeople::InRoom; me.open = v.rules.open % 3; me.track = v.rules.track % srroom::kTrackKinds; for (const auto &one : v.seats) me.people += one.used;
            me.free = !racing || v.open != 0; me.room = srroom::id(); me.keeper = srroom::keeper(); me.name = v.in && v.name.empty() && !v.host ? F("Sala de {0}", v.seats[v.keeper].nick) : v.name; me.code = v.code;
        }
        else me.state = s == Step::Off && srRacing() ? srpeople::Alone : srpeople::Menus;
        srpeople::tick(me, s != Step::Off || v.in);
        if (g_callAfter && v.in) { if (const srpeople::Person *const p = srpeople::find(g_callAfter)) { const srpeople::Person q = *p; callPerson(q); } g_callAfter = 0; }
        if (srpeople::taken() && s == Step::Menu && !v.in) { g_nickTaken = true; g_after = Screen::Modes; g_screen = Screen::Name; }
        for (srpeople::Event e; srpeople::next(e);)
        {
            const std::string &who = e.who.nick;
            if (const Mute *const m = muteOf(who); m && m->chat && e.what == srpeople::Say) { srpeople::read(e.who.id); continue; }
            switch (e.what)
            {
            case srpeople::Say: if (g_screen != Screen::Talk || g_whom != e.who.id || s != Step::Menu) tell(looks(e.who.nick, e.who.face), F("{0} te mandou uma mensagem", who), srwords::phrase(e.words), false); break;
            case srpeople::Invite: std::erase_if(g_calls, [&](const auto &c) { return c.what == e.what && c.who.id == e.who.id; }); g_calls.push_back(e); tell(looks(e.who.nick, e.who.face), F("{0} te chamou para a partida", who), s == Step::Off ? T("Abra o Online para responder") : s == Step::Racing ? T("Responda quando a corrida acabar") : roomName(e.who.name, e.who.nick), false); break;
            case srpeople::Ask: std::erase_if(g_calls, [&](const auto &c) { return c.what == e.what && c.who.id == e.who.id; }); g_calls.push_back(e); tell(looks(e.who.nick, e.who.face), F("{0} quer ser seu amigo", who), s == Step::Off ? T("Abra o Online para responder") : T("Pedido de amizade"), false); break;
            case srpeople::Yes: tell(looks(e.who.nick, e.who.face), F("{0} agora \u00E9 seu amigo", who), T("Est\u00E1 na sua lista de amigos"), false); break;
            case srpeople::No: tell(looks(e.who.nick, e.who.face), F(e.words.empty() ? "{0} n\u00E3o aceitou o pedido" : "{0} n\u00E3o pode ir agora", who), e.words.empty() ? T("Pedido de amizade") : T("Convite para a sala"), false); std::erase_if(g_called, [&](const auto &c) { return c.first == e.who.id; }); break;
            default: break;
            }
        }
        std::erase_if(g_calls, [&](const auto &c) { return c.what == srpeople::Invite && now() - c.at > 60.0; });
        const bool calm = g_screen == Screen::Modes || g_screen == Screen::List || g_screen == Screen::People || (g_screen == Screen::Room && v.in && v.phase != srroom::Phase::Counting && !g_ready && !g_talking);
        if (s == Step::Menu && calm && !g_calls.empty()) { g_before = g_screen; g_screen = Screen::Call; }
    }
    // The nick over the car of each person.
    void tags(int width, int height)
    {
        srweather::Tag all[8]; const int n = srweather::tags(all); std::sort(all, all + n, [](const auto &a, const auto &b) { return a.far > b.far; });
        const float W = float(width), H = float(height), aspect = srcfg::get().shape == srcfg::Shape::Stretch ? W / std::max(1.0f, H) : srcfg::gameAspect(), w = std::min(W, H * aspect), h = std::min(H, W / aspect), scale = std::min(W / 1920.0f, H / 1080.0f);
        // The nearest keeps its place, the others go up until they are free of it; drawn from the farthest on.
        struct Put { float x, y, w, h; } put[8] = {};
        for (int turn = 0; turn < 2; ++turn) for (int j = 0; j < n; ++j)
        {
            const int i = turn ? j : n - 1 - j;
            const int who = sronline::whoDrives(all[i].car); if (who < 0 || who > 7 || who == sronline::me() || g_names[who].nick.empty()) continue;
            const float strong = std::clamp((150.0f - all[i].far) / 40.0f, 0.0f, 1.0f) * std::clamp((all[i].far - 3.0f) / 3.0f, 0.0f, 1.0f); if (strong <= 0.02f) continue;
            const float x = 960.0f + ((W - w) * 0.5f + all[i].x * w - W * 0.5f) / scale, y = 540.0f + ((H - h) * 0.5f + all[i].y * h - H * 0.5f) / scale;
            const float cap = std::clamp(28.0f - all[i].far * 0.14f, 14.0f, 25.0f), k = cap / 23.0f, tw = srpaint::width(g_names[who].nick, cap, Slanted), wide = tw + 78.0f * k, high = 40.0f * k, x0 = x - wide * 0.5f; float y0 = y - high - 14.0f * k;
            if (!turn)
            {
                for (int o = n - 1; o > i; --o) if (put[o].w > 0.0f && x0 < put[o].x + put[o].w && put[o].x < x0 + wide && y0 < put[o].y + put[o].h && put[o].y < y0 + high + 4.0f) y0 = put[o].y - high - 5.0f;
                put[i] = {x0, y0, wide, high}; continue;
            }
            y0 = put[i].y;
            const auto a = [&](Color c) { c.a = static_cast<unsigned char>(float(c.a) * strong); return c; };
            shape({{x - 10.0f * k, y0 + high}, {x + 10.0f * k, y0 + high}, {x, y0 + high + 11.0f * k}}, a({124, 72, 226, 255})); box(x0, y0, wide, high, a({18, 21, 36, 220}), a({124, 72, 226, 255}), 1.8f);
            text(x0 + 15.0f * k, y0 + (high - cap) * 0.5f, g_names[who].nick, cap, a(kWhite), Slanted); if (strong > 0.6f) bars(x0 + 15.0f * k + tw + 12.0f * k, y0 + high * 0.5f - 11.0f * k, sronline::ping(who), 21.0f * k);
        }
    }
    void hud()
    {
        int sum = 0, n = 0; for (int i = 0; i < 8; ++i) if (const int p = sronline::ping(i); p >= 0) { sum += p; ++n; }
        const int ping = n ? sum / n : -1; const float x = rightEdge() - 226, y = 252;
        box(x, y, 172, 46, {18, 22, 34, 205}, {110, 120, 142, 255}, 1.5f); const Color c = bars(x + 16, y + 11, ping, 24); text(x + 62, y + 15, ping < 0 ? T("sozinho") : number(ping) + " ms", 17, c);
    }
    // The survival: how many are left, how long it still goes, how many I have broken.
    void whole()
    {
        const auto f = sronline::fight(); if (!f.on) return;
        const float x = rightEdge() - 226, y = 306; box(x, y, 172, 122, {18, 22, 34, 215}, {222, 28, 32, 255}, 1.8f, 12);
        text(x + 86, y + 12, T("RESTAM"), 15, {255, 96, 92, 255}, Slanted, 'c'); static int seen = 8; static double at = -9.0; if (seen != f.alive) { seen = f.alive; at = now(); }
        const float beat = 1.0f + 0.35f * (1.0f - since(at, 0.0, 0.4)); push(0, 0, 1.0f, beat, x + 86, y + 52); { const float w = srpaint::width(number(f.alive), 38, Slanted) + srpaint::width("/8", 22, Slanted) + 4; const float n = text(x + 86 - w / 2, y + 34, number(f.alive), 38, kWhite, Slanted); text(x + 86 - w / 2 + n + 4, y + 48, "/8", 22, {190, 180, 220, 255}, Slanted); } pop();
        box(x + 14, y + 82, 144, 2, {90, 98, 124, 255}); text(x + 86, y + 93, number(f.mine >= 0 ? f.cars[f.mine].broke : 0) + " KO", 18, {255, 170, 40, 255}, Slanted, 'c');
    }
    // Round the black hole: what is about to happen to my car.
    bool holeSpeaks() { return srspace::pulled() > 0.02f || srspace::raining() || srspace::floating(); }
    void hole()
    {
        static double rainAt = -99.0, floatAt = -99.0; static bool rained = false, floated = false; const bool rains = srspace::raining(), floats = srspace::floating(); const float pull = srspace::pulled();
        if (rains && !rained) rainAt = now(); rained = rains; if (floats && !floated) floatAt = now(); floated = floats;
        const auto sign_ = [&](const char *big, const char *more, Color c, float seen, float beat) { const float w = std::max(srpaint::width(big, 34, Slanted), srpaint::width(more, 19)) + 110; const auto a = [&](Color k) { k.a = static_cast<unsigned char>(float(k.a) * seen); return k; }; box(960 - w / 2, 236, w, 98, a({14, 11, 26, 225}), a(c), 2.4f, 14); push(0, 0, 1.0f, beat, 960, 270); text(960, 250, big, 34, a(c), Slanted, 'c'); pop(); text(960, 297, more, 19, a(kWhite), Plain, 'c'); };
        if (pull > 0.02f) { if (pull < 1.0f) sign_(T("O BURACO NEGRO EST\u00C1 TE PUXANDO"), T("Acelere para escapar!"), {255, 84, 60, 255}, std::min(1.0f, pull * 6.0f), 1.0f + (0.03f + 0.05f * pull) * float(std::sin(now() * (8.0 + 10.0 * pull)))); return; }
        if (const double t = now() - rainAt; rains && t < 4.2) { sign_(T("CHUVA DE ASTEROIDES"), T("Desvie dos c\u00EDrculos vermelhos na pista"), {255, 150, 40, 255}, float(std::clamp(std::min(t * 5.0, (4.2 - t) * 3.0), 0.0, 1.0)), 1.0f); return; }
        if (const double t = now() - floatAt; floats && t < 3.4) sign_(T("SEM GRAVIDADE"), T("Passe por dentro dos aros para ganhar velocidade"), {96, 206, 255, 255}, float(std::clamp(std::min(t * 5.0, (3.4 - t) * 3.0), 0.0, 1.0)), 1.0f);
    }
    void notes()
    {
        const double t = now() - g_noteAt;
        if (t > 3.0 || g_note.empty()) return;
        const Slide s(0, -90, since(g_noteAt, 0.0, 0.18)); const float w = srpaint::width(g_note, 20) + 80; const unsigned char a = static_cast<unsigned char>(255.0 * std::min(1.0, (3.0 - t) * 3.0));
        const bool corner = g_screen == Screen::Pilot && g_step == Step::Menu; /* in the white corner, not over the saved cars */ const float y = corner ? 172.0f : 36.0f, x = corner ? std::max(56.0f, 500.0f - w / 2) + w / 2 : g_screen == Screen::Garage ? 1130.0f : 960.0f; /* its title is long */ box(x - w / 2, y, w, 60, {18, 22, 34, a}, {kGold.r, kGold.g, kGold.b, a}, 2, 12); text(x, y + 20, g_note, 20, {245, 247, 252, a}, Plain, 'c');
    }

    // In the race, at the top: who comes in and who leaves.
    struct News { int face; std::string words, more; double at; bool big; };
    std::vector<News> g_news; uint8_t g_there = 0, g_driving = 0; bool g_taking = false;
    void tell(int who, const std::string &words, const std::string &more, bool big) { if (g_news.size() > 4u) g_news.erase(g_news.begin()); g_news.push_back({who, words, more, 0.0, big}); std::fprintf(stderr, "[lobby] news: %s | %s\n", words.c_str(), more.c_str()); }
    // A new version came out while the game is open: the launcher, which looks for it, leaves its number in a file.
    // It is told once, and once more each time a race is over and the menus are back.
    constexpr int kUpdate = -7; std::atomic<bool> g_menuSeen{false};
    bool newer(const std::string &a, const std::string &b) // 2.10 is newer than 2.9
    {
        int x[4] = {}, y[4] = {}; if (std::sscanf(a.c_str(), "%d.%d.%d.%d", x, x + 1, x + 2, x + 3) < 2 || std::sscanf(b.c_str(), "%d.%d.%d.%d", y, y + 1, y + 2, y + 3) < 2) return false;
        return std::lexicographical_compare(y, y + 4, x, x + 4);
    }
    void versions()
    {
        static double look = 0.0; static std::string mine, latest, told; static double drives = 0.0; static bool raced = false, again = false, stood = false; // stood: the car of this race has stood at the line (before that the speed is still the one of the last race)
        const bool racing = g_step == Step::Racing || g_step == Step::Loading || (g_step == Step::Off && srRacing());
        if (!g_menuSeen) return;
        if (raced && !racing) again = true;
        if (!racing || !raced) stood = false; else if (srSpeed() < 1.0f) stood = true;
        if (!racing || !stood || srSpeed() < 8.0f) drives = now(); // since when it really drives: a car that is put on the track shakes for a moment
        raced = racing;
        if (now() > look)
        {
            look = now() + 10.0; std::error_code no; const auto file = srcfg::beside(L"cache/versao-nova.txt");
            if (mine.empty()) { std::ifstream in(srcfg::beside(L"atualizar.txt")); for (std::string line; std::getline(in, line);) if (line.rfind("Versao = ", 0) == 0) mine = line.substr(9); if (mine.empty()) mine = "?"; }
            latest.clear(); if (std::filesystem::exists(file, no)) { std::ifstream in(file); std::getline(in, latest); while (!latest.empty() && (latest.back() == '\r' || latest.back() == ' ')) latest.pop_back(); if (latest.size() > 12u || !newer(latest, mine)) latest.clear(); }
        }
        if (latest.empty() || (latest == told && !again) || (racing && now() - drives < 4.0)) return;
        if (const srroom::View &v = srroom::view(); !racing && ((g_step != Step::Off && g_step != Step::Menu) || (v.in && (g_again || g_ready || v.phase != srroom::Phase::Waiting)))) return; // not over the results, nor on the way to the next race: it is told there, once the car drives
        told = latest; again = false; tell(kUpdate, F("Nova atualiza\u00E7\u00E3o dispon\u00EDvel: vers\u00E3o {0}", latest), T("Feche o jogo e clique em Atualizar agora no launcher"), false);
    }
    void news()
    {
        if (g_step == Step::Done) { g_news.erase(std::remove_if(g_news.begin(), g_news.end(), [](const News &n) { return n.face != kUpdate; }), g_news.end()); for (News &n : g_news) n.at = 0.0; } // the results stay free
        if (g_news.empty() || g_step == Step::Done) return;
        News &n = g_news.front(); if (n.at == 0.0) n.at = now();
        const bool racing = g_step == Step::Racing || (g_step == Step::Off && srRacing()); push(0, racing ? 0.0f : -136.0f, 1.0f); struct Popped { ~Popped() { pop(); } } popped; // in the menus: at the very top
        const double t = now() - n.at, lasts = n.big ? 4.5 : n.face == kUpdate ? 8.0 : g_news.size() > 1 ? 2.2 : 4.0;
        if (t > lasts) { g_news.erase(g_news.begin()); return; }
        const float come = since(n.at, 0.0, 0.26), go = float(std::clamp((t - lasts + 0.25) / 0.25, 0.0, 1.0)); const Slide s(0, -300, come * (1.0f - go)); // below the words of the drivers, which the game shows at the top
        if (n.big)
        {
            const size_t cut = n.more.find('|'); float big = 32; while (big > 18 && srpaint::width(n.words, big, Slanted) > 640) big -= 1; const float w = std::max(srpaint::width(n.words, big, Slanted), srpaint::width(n.more.substr(0, cut), 19)) + 90;
            box(960 - w / 2, 160, w, 150, {18, 21, 36, 238}, {120, 84, 214, 255}, 2, 18); text(960, 180, n.words, big, kWhite, Slanted, 'c', true); text(960, 234, n.more.substr(0, cut), 19, kWhite, Plain, 'c'); if (cut != std::string::npos) text(960, 270, n.more.substr(cut + 1), 17, {206, 196, 236, 255}, Plain, 'c');
            return;
        }
        const float w = std::max(srpaint::width(n.words, 22), srpaint::width(n.more, 15)) + 132, x = 960 - w / 2;
        box(x, 160, w, 78, {18, 21, 36, 238}, {120, 84, 214, 255}, 2, 12);
        if (n.face == kUpdate) { const float cx = x + 44, y = 199 + 2.0f * std::sin(float(t) * 5.0f); disc(cx, 199, 29, {28, 116, 62, 255}, {150, 240, 170, 255}); shape({{cx - 6, y - 15}, {cx + 6, y - 15}, {cx + 6, y - 1}, {cx - 6, y - 1}}, kPure); shape({{cx - 16, y - 2}, {cx + 16, y - 2}, {cx, y + 15}}, kPure); }
        else visage(n.face, x + 14, 169, 60);
        text(x + 90, 176, n.words, 22, kWhite, Plain); text(x + 90, 210, n.more, 15, {206, 196, 236, 255});
    }
    // The race has somebody new, or somebody less.
    void follow()
    {
        const srroom::View &v = srroom::view(); const Step s = g_step;
        int count; const Pilot *all = pilots(count);
        if (v.in && v.host) // how it stands, for those who want to come in
        {
            int cars[8]; uint8_t open = 0; const auto f = sronline::field(); const bool there = s == Step::Racing;
            for (int i = 0; i < 8; ++i) { cars[i] = -1; for (int k = 0; k < count; ++k) if (all[k].car == f[size_t(i)].car) cars[i] = k; if (there && f[size_t(i)].free && cars[i] >= 0) open |= uint8_t(1u << i); }
            srroom::field(cars, open);
        }
        if (v.in && !(v.racers & (1u << v.me)) && s == Step::Menu) g_started = 0; // out of it: I may come in again
        if (!v.in || v.race != g_started || v.phase != srroom::Phase::Racing || (s != Step::Racing && s != Step::Loading && s != Step::Done)) return;
        const auto others = srroom::others();
        for (int i = 0; i < 8; ++i)
        {
            const uint8_t bit = uint8_t(1u << i); if (i == v.me) continue;
            const std::string nick = v.seats[i].used ? v.seats[i].nick : g_names[i].nick;
            if ((v.racers & bit) && !(g_there & bit))
            {
                g_names[i] = {v.seats[i].nick, v.seats[i].face};
                sronline::joins(i, others[size_t(i)], v.places[i]); g_driving &= uint8_t(~bit);
                const int car = std::clamp(v.seats[i].car, 0, count - 1); tell(looks(v.seats[i].nick, v.seats[i].face), F("{0} est\u00E1 se juntando \u00E0 partida", nick), F("Vai assumir o carro do bot {0}", all[car].name) + " \u00B7 " + all[car].model);
            }
            else if (!(v.racers & bit) && (g_there & bit)) { sronline::leaves(i); g_driving &= uint8_t(~bit); if (s == Step::Racing && !sronline::over(i)) tell(looks(g_names[i].nick, g_names[i].face), F("{0} saiu da corrida", nick), T("Um bot assumiu o carro")); }
            else if ((v.racers & bit) && !(g_driving & bit) && sronline::drives(i)) { g_driving |= bit; if (s == Step::Racing) tell(looks(g_names[i].nick, g_names[i].face), F("{0} entrou na corrida", nick), T("J\u00E1 est\u00E1 com o carro na m\u00E3o")); }
        }
        g_there = v.racers;
        if (s != Step::Racing) return;
        const bool taking = sronline::taking();
        if (g_taking && !taking)
        {
            int people = 0; for (int i = 0; i < 8; ++i) people += (v.racers >> i) & 1;
            g_news.clear(); tell(myLooks(), T("VOC\u00CA ENTROU NA CORRIDA"), std::string(T("No lugar de um bot, com o carro que voc\u00EA escolheu")) + "|" + F("Volta {0} de {1}", sronline::lap(), g_raceRules.laps + 1) + " \u00B7 " + crowd(people), true);
        }
        g_taking = taking;
        if (sronline::tooLate()) { g_fromRace = true; g_raceMenu = false; g_again = false; g_ready = false; g_step = Step::Leaving; to(Screen::Room); note(T("A corrida acabou antes de voc\u00EA entrar: voc\u00EA corre na pr\u00F3xima")); }
    }

    void opens() // what this race is about, while everybody stands at the line
    {
        if (sronline::taking()) return;
        if (g_raceRules.mode == srroom::kSurvival) tell(myLooks(), T("SOBREVIV\u00CANCIA"), std::string(T("Quem explode est\u00E1 fora. O \u00FAltimo carro inteiro vence.")) + "|" + T("As batidas machucam mais a cada minuto"), true);
        else if (g_raceRound == srroom::kRounds) tell(myLooks(), T("\u00DALTIMA CORRIDA DO CAMPEONATO"), std::string(T("O total das quatro corridas decide o campe\u00E3o")) + "|" + championship(srroom::view()), true);
        else if (g_raceRound > 0) tell(myLooks(), F("CAMPEONATO: CORRIDA {0} DE {1}", g_raceRound, srroom::kRounds), std::string(T("Pontos por chegada: 14, 10, 7, 5, 4, 2, 1 e 0.")) + "|" + std::string(kTracks[g_raceRules.track % srroom::kTrackKinds]) + " \u00B7 " + routeOf(g_raceRules.track, g_raceRules.route), true);
    }
    // Who breaks whom.
    void fighting()
    {
        const auto f = sronline::fight(); if (!f.on || sronline::taking()) return;
        for (int i = 0; i < 8; ++i)
        {
            const auto &c = f.cars[i]; const uint8_t bit = uint8_t(1u << i); if (!c.out || (g_fell & bit)) continue;
            g_fell |= bit; const std::string who = nameOf(c), by = c.killer >= 0 ? nameOf(f.cars[c.killer]) : std::string();
            if (c.ago > 8.0f) continue; // before I came
            if (i == f.mine) { g_news.clear(); int before = 0; for (const auto &o : f.cars) before += !o.out || o.life > c.life; tell(myLooks(), T("SEU CARRO EXPLODIU"), (by.empty() ? std::string(T("Voc\u00EA est\u00E1 fora")) : F("{0} te destruiu", by)) + "|" + F("Voc\u00EA ficou em {0}\u00BA de 8", before + 1), true); }
            else { const int face = c.killer < 0 ? (c.who >= 0 ? looks(g_names[c.who].nick, g_names[c.who].face) : faceOf(c.car)) : f.cars[c.killer].who >= 0 ? looks(g_names[f.cars[c.killer].who].nick, g_names[f.cars[c.killer].who].face) : faceOf(f.cars[c.killer].car); tell(face, by.empty() ? F("{0} explodiu", who) : c.killer == f.mine ? F("Voc\u00EA destruiu {0}", who) : F("{0} destruiu {1}", by, who), f.alive == 1 ? T("Sobrou s\u00F3 um carro") : F("Restam {0} carros", f.alive), false); }
        }
        static uint32_t told = 0; if (!f.done || told == g_started || f.mine < 0) return;
        told = g_started; if (f.cars[f.mine].out) return;
        const auto all = sronline::finals(); int before = 0; for (const auto &o : all) before += o.known && o.total < all[size_t(f.mine)].total;
        if (!all[size_t(f.mine)].known) { told = 0; return; }
        g_news.clear(); tell(myLooks(), before ? T("ACABOU O TEMPO") : T("VOC\u00CA VENCEU!"), (f.alive > 1 ? std::string(T("Ganha quem destruiu mais carros")) : std::string(T("Foi o \u00FAltimo carro inteiro"))) + "|" + F("Voc\u00EA ficou em {0}\u00BA de 8", before + 1), true);
    }
    bool fought() { const auto f = sronline::fight(); return f.on && f.mine >= 0 && !sronline::taking() && ((f.done && f.ago > 3.6f) || (f.cars[f.mine].out && f.cars[f.mine].ago > 3.6f)); } // its results may come

    void names() // of the people, in the race's own list
    {
        std::vector<std::pair<std::string, std::string>> wanted; const Step s = g_step;
        if (s == Step::Going || s == Step::Loading || s == Step::Racing || s == Step::Done)
        {
            std::string cars[8]; int count; const Pilot *all = pilots(count); const srroom::View &v = srroom::view();
            for (int i = 0; i < 8; ++i) if ((g_there & (1u << i)) && v.seats[i].used && v.seats[i].car >= 0 && v.seats[i].car < count) cars[i] = all[v.seats[i].car].car; // before the race knows them
            for (const auto &p : sronline::field()) if (s != Step::Going && p.who >= 0 && p.who < 8 && p.car[0]) cars[p.who] = p.car;
            for (int i = 0; i < 8; ++i)
                if (std::string t = g_names[i].nick; !cars[i].empty() && !t.empty())
                {
                    for (size_t k = 1; k < t.size(); ++k) if (t[k] >= 'A' && t[k] <= 'Z') t[k] = char(t[k] + 32); // capitals as in the names of the game
                    std::replace(t.begin(), t.end(), '_', ' '); wanted.push_back({cars[i], t});
                }
        }
        srDriverNames(wanted);
    }

    void sign(float t) // of the line ONLINE in the game's own menu
    {
        const float x = 1451 + 420 * (1 - t) * (1 - t) * (1 - t);
        globe(x, 408, 125, kPure, 9); text(x, 600, "ONLINE", 76, kPure, Slanted, 'c', true, 1.25f); box(x - 270, 690, 540, 14, kPure); text(x, 740, T("Corra contra at\u00E9 7 pessoas"), 22, kWhite, Plain, 'c', true);
    }
    // From one scene to the next: the old picture goes away behind a band.
    double g_wipeAt = -10.0; bool g_wipeRed = false; Color g_wipeInk = kNone;
    void leaves(int width, int height, Scene next) { srpaint::keep(width, height); g_wipeAt = g_sceneAt = now(); g_wipeRed = next == SPilot || next == SNone; g_wipeInk = kNone; g_seenAt.clear(); }
    void wiping() { if (const double t = (now() - g_wipeAt) / 0.36; t >= 0.0 && t < 1.0) wipe(float(t), g_wipeInk.a ? g_wipeInk : g_wipeRed ? kRed : kPurple); }
#include "sr_lobby_menus.inl"
#include "sr_lobby_fresh.inl"
    int g_drawn = -1, g_drawnWho = -1; bool g_drawnNew = false; // the car of the loading screen, and whose (-1: of the game's own driver); that driver has the other version of it, there and in the race
    void draw() // by the room's own dice: the same for everybody
    {
        const srroom::View &v = srroom::view(); int count; const Pilot *const all = pilots(count);
        g_drawn = g_drawnWho = -1; uint32_t dice = v.dice * 2654435761u + v.race * 40503u; dice ^= dice >> 15;
        std::vector<int> people, free;
        for (int i = 0; i < 8; ++i) if ((v.racers & (1u << i)) && v.seats[i].car >= 0 && v.seats[i].car < count) people.push_back(i);
        for (int c = 0; c < count; ++c) { bool taken = false; for (const int i : people) taken = taken || v.seats[i].car == c; if (!taken) free.push_back(c); }
        if (v.rules.mode == srroom::kChampionship && v.round > 1) { std::vector<int> same; for (const auto &r : v.table) if (!r.person && std::find(free.begin(), free.end(), r.car) != free.end()) same.push_back(r.car); if (!same.empty()) free = same; } // only those who do race
        static const bool mine = std::getenv("SR_LOADMINE") != nullptr; // tests
        if (const size_t n = mine ? 0u : dice % 8u; n < people.size()) { g_drawnWho = people[n]; g_drawn = v.seats[g_drawnWho].car; } // one of the eight places: a person's, or a bot's
        else if (!free.empty()) g_drawn = free[(dice >> 8) % free.size()];
        g_drawnNew = g_drawnWho < 0 && g_drawn >= 0 && srgarage::versions(g_drawn) && (dice >> 20 & 1u) != 0;
        sronline::shows(g_drawnWho < 0 && g_drawn >= 0 ? all[g_drawn].car : std::string());
        std::fprintf(stderr, "[lobby] loading shows %s, %s%s\n", g_drawn >= 0 ? all[g_drawn].model.c_str() : "-", g_drawnWho >= 0 ? "of a person" : "of a bot", g_drawnNew ? ", new" : "");
    }
    void prepare() // the race of the room begins
    {
        const srroom::View &v = srroom::view();
        std::array<int, 8> places; std::copy(std::begin(v.places), std::end(v.places), places.begin());
        const bool late = v.cars[std::clamp(v.places[v.me], 0, 7)] == v.seats[v.me].car && v.cars[0] >= 0; // the race already runs
        g_there = v.racers; g_driving = late ? 0xFFu : v.racers; g_news.clear(); g_taking = false;
        draw(); g_started = v.race; g_ready = false; g_tallied = false; g_tallyAt = 0.0; g_inviting = false; g_home = Screen::Modes; g_talking = false; g_raceRules = v.rules;
        for (int i = 0; i < 8; ++i) g_names[i] = {v.seats[i].nick, v.seats[i].face};
        int count; const Pilot *all = pilots(count);
        g_raceRound = v.rules.mode == srroom::kChampionship ? std::clamp(v.round, 1, srroom::kRounds) : 0; g_fell = 0; sronline::survival(v.rules.mode == srroom::kSurvival);
        { std::vector<std::string> same; for (const auto &r : v.table) if (g_raceRound > 1 && !r.person && r.car >= 0 && r.car < count) same.push_back(all[r.car].car); if (const char *t = std::getenv("SR_TESTBOTS")) { std::string one; for (const char *c = t;; ++c) if (*c == ',' || !*c) { if (!one.empty()) same.push_back(one); one.clear(); if (!*c) break; } else one += *c; } sronline::bots(same); } // the drivers of the championship stay
        const int car = v.seats[v.me].car;
        static const char *const ways[] = {"short", "medium", "long"};
        char text[200]; // (SRG is made by the menu's own line, see online/item.py)
        std::snprintf(text, sizeof text, "SRG(%d,%d,'t%02d','%s','%s','%s');",
                      v.rules.level % 4 + 1, v.rules.mode == srroom::kSurvival ? 5 : v.rules.laps % 5 + 1, v.rules.track % srroom::kTrackKinds + 1, ways[v.rules.route % 3], v.rules.route % 6 >= 3 ? "reverse" : "forward", all[std::clamp(car, 0, count - 1)].car.c_str());
        { uint32_t dice = v.dice * 2246822519u + v.race * 3266489917u; dice ^= dice >> 13; srsongs::race(v.rules.music == 1 ? 1 + int(dice % uint32_t(srsongs::kSongs)) : std::max(0, int(v.rules.music) - 1)); } // the same for all of the room
        g_original = v.rules.physics != 0; srmods::physics(!g_original);
        { std::lock_guard<std::mutex> hold(g_lock); g_go = text; g_weather = v.rules.track >= kFirstSpace ? kAirIds[airOf(v.rules.weather)] : kWeatherIds[skyOf(v.rules.weather)]; }
        sronline::race(v.me, srroom::others(), v.race, v.dice, late ? &places : nullptr);
        { std::array<std::string, 8> cars; for (int i = 0; i < 8; ++i) if ((v.racers & (1u << i)) && v.seats[i].car >= 0 && v.seats[i].car < count) cars[size_t(i)] = all[v.seats[i].car].car; sronline::chosen(cars); }
        g_step = Step::Going;
    }
}

namespace srlobby
{
bool covers() { const Step s = g_step; return s == Step::Menu || s == Step::Going || s == Step::Done || s == Step::Leaving || s == Step::Returning || g_raceMenu || g_versions || g_fresh; }
bool racing() { const Step s = g_step; return s == Step::Racing || s == Step::Loading; }
bool finished() { const Step s = g_step; return s == Step::Done || s == Step::Leaving || s == Step::Returning; }
int step() { return static_cast<int>(g_step.load()); }
bool closed() { return g_release.exchange(false); }
bool idle() { return g_step != Step::Off; }
std::string weather(const std::string &own) { if (g_step == Step::Off || g_step == Step::Menu) return own; std::lock_guard<std::mutex> hold(g_lock); return g_weather.empty() ? own : g_weather; }
bool better(bool own) { const Step s = g_step; return s == Step::Off || s == Step::Menu ? own : !g_original; }
unsigned press()
{
    const Step s = g_step;
    if (std::fmod(now(), 0.8) > 0.16) return 0u;
    if (s == Step::Going || (s == Step::Loading && sronline::loaded() && !sronline::begun())) return 0x4000u;
    if (s == Step::Leaving) return g_fromRace ? 0x0008u : 0x4000u;
    return 0u;
}
void advice(uint8_t *rdram, uint32_t window, uint32_t words, bool more) { const char *const t = reinterpret_cast<const char *>(rdram + (words & 0x7FFFFFFu)); g_adviser = window & 0x7FFFFFFu; if (!more) g_adviceDrawn = false; else if (std::strstr(t, "Image=") || std::strstr(t, "Animation=")) g_adviceDrawn = true; if (std::getenv("SR_SCRIPTS")) std::fprintf(stderr, "[advice] %x %d %.200s\n", window, int(more), t); }
void told(uint8_t *rdram, uint32_t where) { const char *const t = reinterpret_cast<const char *>(rdram + (where & 0x7FFFFFFu)); if (std::strncmp(t, "--SR", 4) == 0) hears(std::string_view(t + 2, strnlen(t + 2, 4000))); }
void demo() { std::lock_guard<std::mutex> hold(g_placeLock); g_place.window.clear(); } // the game shows itself: its own pictures
void script(uint8_t *rdram, uint32_t where)
{
    srwords::memory(rdram);
    char *text = reinterpret_cast<char *>(rdram + (where & 0x7FFFFFFu));
    const size_t size = strnlen(text, 6000);
    const std::string_view given(text, size);
    const auto has = [&](const char *t) { return given.find(t) != std::string_view::npos; };
    static const bool told = std::getenv("SR_SCRIPTS") != nullptr;
    if (told) std::fprintf(stderr, "[script] %x %zu %.2100s\n", where, size, text);
    const auto instead = [&](const std::string &t) // the text is a copy made for this one time
    {
        if (t.size() > size) { std::fprintf(stderr, "[lobby] no room for the script: %zu of %zu\n", size, t.size()); return false; }
        std::memset(text, ' ', size); std::memcpy(text, t.data(), t.size());
        std::fprintf(stderr, "[lobby] script: %.200s\n", t.c_str());
        return true;
    };
    overhears(given);
    if (given.find("--[[@") != std::string_view::npos)
    {
        // The window is gone: what stands there now is something else.
        const uint32_t w = g_adviser; const uint8_t *const s = rdram + w + 132; uint32_t far; std::memcpy(&far, s + 8, 4); const char *const id = reinterpret_cast<const char *>(s[0] & 1 ? rdram + (far & 0x7FFFFFFu) : s + 1);
        bool good = w && id[0] == '[' && strnlen(id, 150) < 150; for (size_t i = 0; good && id[i]; ++i) good = id[i] >= 32 && id[i] < 127; if (!good) { std::memset(text, ' ', size); return; }
    }
    if (const uint32_t w = g_adviser) for (int k = 0; k < 4; ++k) // the words the window with advice was given take the places kept for them
    {
        const char mark[] = {'-', '-', '[', '[', '@', char('0' + k), 0}; const size_t at = given.find(mark), end = at == std::string_view::npos ? at : given.find("]]", at); if (end == std::string_view::npos) continue;
        static const uint32_t place[] = {372, 388, 404, 132}; const uint8_t *const s = rdram + w + place[k]; uint32_t far; std::memcpy(&far, s + 8, 4); const char *const id = reinterpret_cast<const char *>(s[0] & 1 ? rdram + (far & 0x7FFFFFFu) : s + 1);
        const std::string word = "'" + std::string(id, strnlen(id, 150)) + "'"; std::memset(text + at, ' ', end + 2 - at); if (word.size() <= end + 2 - at && word.find('\'', 1) == word.size() - 1) std::memcpy(text + at, word.data(), word.size()); else std::memcpy(text + at, "''", 2);
    }
    // The flags of the first screen: the one used last (or chosen in the launcher) is the one in the middle.
    if (const size_t at = given.find("--[[SRFLAG"), end = at == std::string_view::npos ? at : given.find("]]", at); end != std::string_view::npos)
    {
        const std::string pick = std::string("UIListBoxSelectItem('Languages','") + srwords::flag() + "');";
        if (pick.size() <= end + 2 - at) { std::memset(text + at, ' ', end + 2 - at); std::memcpy(text + at, pick.data(), pick.size()); }
    }
    const Step step = g_step;
    const bool click = has("Menu/Menu_Select"), ours = has("SRONLINE");
    if (step == Step::Off) { if (has("SRPICKED")) g_picked = true; else if (click || (has("SelectionBoxPreview") && has("button_id"))) g_picked = false; }
    if (step == Step::Off && ours) { g_opened = true; g_step = Step::Menu; }
    else if (step == Step::Going && click)
    {
        std::string go; { std::lock_guard<std::mutex> hold(g_lock); go = g_go; }
        g_loadBy = now() + 90.0;
        if (instead(go)) g_step = Step::Loading;
    }
    else if (step == Step::Leaving && (click || has("\"Attract\""))) { if (instead("GAExitGame();")) g_step = Step::Returning; }
    else if (step == Step::Off && has("MAIN_MENU_ENTER_ATTRACT_INSTANTLY")) { g_menuSeen = true; std::fprintf(stderr, "[lobby] mainmenu\n"); }
    else if (step == Step::Returning && has("MAIN_MENU_ENTER_ATTRACT_INSTANTLY")) { g_step = Step::Menu; if (!srroom::view().in) { sronline::alone(); srmods::physics(srcfg::get().physics); } std::fprintf(stderr, "[lobby] back at the main menu\n"); }
}
// While the race loads: one car of the room, drawn by the room's own dice, so that everybody sees the same one.
static void preparing(bool waits = false)
{
    const srroom::View &v = srroom::view();
    static uint32_t race = 0xFFFFFFFFu; static double since_ = 0.0, there = 0.0;
    int count; const Pilot *const all = pilots(count); const int car = g_drawn, who = g_drawnWho;
    if (race != g_started) { race = g_started; since_ = now(); there = 0.0; }
    const double t = now() - since_;
    hall(t);
    const uint32_t coat = !srgarage::ready() ? 0u : who >= 0 ? v.seats[who].paint : g_drawnNew ? srgarage::kV2 : 0u; const auto shown = [&](float x, float y, float w, float a) { return coat ? srgarage::show(16, car, coat, srgarage::Front, 0, x - w / 2, y - w * 0.28125f, w, w * 0.5625f, a, false, 1600.0f) : front(car, x, y, w, a); };
    const bool got = shown(0, 0, 1920, 0.0f);
    if (got && there == 0.0) there = now();
    const float s = got ? float(std::clamp((now() - there) / 0.38, 0.0, 1.0)) : 0.0f, in = 1.0f - (1.0f - s) * (1.0f - s) * (1.0f - s), stay = got ? float(std::min(now() - there, 14.0)) : 0.0f;
    if (got)
    {
        const float shake = 1.6f * float(std::sin(t * 31.0) * std::sin(t * 7.3)), size = 1560.0f * (0.90f + 0.10f * in) * (1.0f + 0.016f * stay);
        shown(1070.0f + 420.0f * (1.0f - in) - 6.0f * stay, 640.0f + shake + 3.0f * stay, size, in);
    }
    if (car >= 0)
    {
        const float a = float(std::clamp((t - 0.05) / 0.25, 0.0, 1.0)), out = (1.0f - a) * (1.0f - a) * -520.0f;
        push(out, 0, a);
        static const P panel[] = {{136, 92}, {1064, 92}, {1064, 392}, {1028, 428}, {112, 428}, {112, 116}};
        shape(panel, 6, {25, 26, 46, 238}, {9, 10, 22, 238}, {86, 92, 122, 255}, 1.6f);
        helmet(who >= 0 ? v.seats[who].face : car, 162, 124, 385, a);
        text(462, 150, T("CARRO"), 23, kWhite, Slanted); const std::string model = all[car].model + ((coat & srgarage::kV2) != 0u && srgarage::versions(car) ? " V2" : ""); float cap = 40; while (cap > 20 && srpaint::width(model, cap, Slanted) > 560) cap -= 1; text(462, 188, model, cap, kPure, Slanted);
        const std::string driver = who >= 0 ? v.seats[who].nick : all[car].name; text(424, 282, T("PILOTO"), 23, kWhite, Slanted); cap = 40; while (cap > 20 && srpaint::width(driver, cap, Slanted) > 590) cap -= 1; text(424, 320, driver, cap, who >= 0 ? kGold : kPure, Slanted);
        pop();
        const float b = float(std::clamp((t - 0.18) / 0.25, 0.0, 1.0)); push(420.0f * (1.0f - b) * (1.0f - b), 0, b); team(car, 1486, 96, 292, b); pop();
    }
    // Who is still on the way, by name, so that nobody thinks the game stopped.
    std::string line = waits ? T("ESPERANDO TODO MUNDO") : T("CARREGANDO A CORRIDA");
    if (waits)
    {
        std::string names; int n = 0; const unsigned missing = sronline::missing();
        for (int i = 0; i < 8; ++i) if ((missing & (1u << i)) && i != v.me && v.seats[i].used) { names += (n ? ", " : "") + v.seats[i].nick; ++n; }
        if (n > 0 && n <= 3) line = F("ESPERANDO {0}", names);
    }
    const float w = srpaint::width(line, 26, Slanted), x = 1808.0f - w; shape({{x - 84, 962}, {std::max(1920.0f, rightEdge()) + 2, 962}, {std::max(1920.0f, rightEdge()) + 2, 1032}, {x - 112, 1032}}, {12, 10, 20, 214}, {222, 28, 32, 255}, 2.0f); text(x, 984, line, 26, kWhite, Slanted, 'l', true);
    for (int i = 0; i < 12; ++i) { const float on = float(std::fmod(t * 1.1 - i / 12.0 + 4.0, 1.0)), g = 6.28318f * float(i) / 12.0f; disc(x - 46 + 19 * std::cos(g), 997 + 19 * std::sin(g), 3.6f, {255, 255, 255, static_cast<unsigned char>(40 + 215 * (1.0f - on) * (1.0f - on))}); }
}
void bye() { srroom::leave(); }
bool menus() { if (g_dressed) return true; if (g_step != Step::Off || !g_told || !srcfg::get().modern) return false; const Place p = place(); return !p.help.empty() || !p.notice.empty() || (!p.window.empty() && !p.left && p.window != "LoadingScreen"); }
bool masks() { return g_dressed || covers(); }
// Everybody's paint, on the cars of the race. While one runs none goes away: a driver of the game keeps the car of whoever left as it was.
static void coats()
{
    static std::array<uint32_t, srgarage::kCars> last{}; const srroom::View &v = srroom::view(); const Step s = g_step; std::array<uint32_t, srgarage::kCars> now_{};
    if (static bool read = false; !read) { read = true; readProfile(); } // the saved cars are worn outside of the online too
    if (s == Step::Off || (s == Step::Menu && !v.in))
    {
        // Playing alone: the person's own car wears what was saved for it, and no driver of the game does. In the menus every saved car does.
        static unsigned race = 0; static bool racing = false, seen = false; static double from = 0.0; const auto a = sronline::solo(); int count = 0; const Pilot *const all = pilots(count);
        if (a.race != race) { race = a.race; racing = true; seen = false; from = now(); }
        if (srRaceOn()) seen = true; else if (racing && (seen || now() - from > 60.0)) racing = false;
        for (int k = 2; k >= 0; --k)
            if (const Saved &o = g_saved[k]; o.used && o.car >= 0 && o.car < std::min(count, srgarage::kCars))
            {
                const auto drives = [&](int n) { return !a.cars[n].empty() && _stricmp(a.cars[n].c_str(), all[o.car].car.c_str()) == 0; };
                if (!racing || drives(0) || (srPlayers() >= 2 && drives(1))) now_[size_t(o.car)] = o.paint;
            }
        if (g_last >= 0 && g_last < srgarage::kCars && now_[size_t(g_last)]) for (const Saved &o : g_saved) if (o.used && o.car == g_last && o.paint == g_coat && g_coat) now_[size_t(g_last)] = g_coat; // of two for the same car, the one worn last
        const auto mine = [&](int n, int car) { return !a.cars[n].empty() && _stricmp(a.cars[n].c_str(), all[car].car.c_str()) == 0; };
        for (int i = 0; i < std::min(count, srgarage::kCars); ++i) if (uint32_t &p = now_[size_t(i)]; srgarage::versions(i)) { if (racing) p = srmods::newer(i) && (mine(0, i) || (srPlayers() >= 2 && mine(1, i))) ? p | srgarage::kV2 : p & ~srgarage::kV2; else p = dressed(i, p); }
        uint32_t near_ = 0; for (int i = 0; i < std::min(count, srgarage::kCars); ++i) if (!racing || mine(0, i) || (srPlayers() >= 2 && mine(1, i))) near_ |= 1u << i;
        last = {}; srgarage::wear(now_, near_); return;
    }
    if (v.in && s != Step::Off) for (const auto &o : v.seats) if (o.used && o.car >= 0 && o.car < srgarage::kCars) now_[size_t(o.car)] = o.paint;
    if (v.in && g_drawnNew && g_drawn >= 0 && g_drawn < srgarage::kCars && (s == Step::Going || s == Step::Loading) && !now_[size_t(g_drawn)]) now_[size_t(g_drawn)] = srgarage::kV2;
    static Step before = Step::Off; if (s == Step::Loading && before != Step::Loading) last = {}; before = s; // the next race begins with those who are there
    if (s == Step::Racing || s == Step::Loading || s == Step::Done || s == Step::Leaving) for (size_t i = 0; i < now_.size(); ++i) if (!now_[i]) now_[i] = last[i];
    uint32_t newer = 0; const bool races = s == Step::Racing || s == Step::Done || s == Step::Leaving;
    for (int i = 0; i < srgarage::kCars; ++i) if (uint32_t &p = now_[size_t(i)]; srgarage::versions(i)) { if (races) p = srmods::newer(i) ? p | srgarage::kV2 : p & ~srgarage::kV2; else if (p & srgarage::kV2) newer |= 1u << i; } // the race has the version its driver had as it was loaded
    if (!races) g_newerRaces = newer;
    const int own_ = v.me >= 0 && v.me < srroom::kSeats ? v.seats[v.me].car : -1; if (!races && own_ >= 0) g_ownRaces = own_; last = now_; srgarage::wear(now_, own_ >= 0 && own_ < srgarage::kCars ? 1u << own_ : 0u);
}
void draw(int width, int height)
{
    // SR_PACE=1: which part of it held a picture up.
    static const bool told_ = std::getenv("SR_PACE") != nullptr; auto last_ = std::chrono::steady_clock::now();
    const auto part = [&](const char *what) { if (!told_) return; const auto n = std::chrono::steady_clock::now(); if (const float ms = std::chrono::duration<float, std::milli>(n - last_).count(); ms > 4.0f) std::fprintf(stderr, "[pace] lobby: %s %.1f ms\n", what, ms); last_ = n; };
    srwords::keep(); part("words"); srgarage::work(); part("garage"); coats(); part("coats");
    Step step = g_step;
    voices(step != Step::Menu && step != Step::Off);
    if (step == Step::Off)
    {
        // The game's own menu with its line ONLINE chosen: the big sign at the right.
        static bool shown = false; const bool picked = g_picked && !srRaceOn(); // (not over the race the game shows when nobody touches the menu)
        if (picked && !shown) g_pickedAt = now();
        shown = picked;
        if (!ready()) return;
        if (static bool told = false; !told) { told = true; srmods::asks([](int car) -> int { const Step at = g_step; static const bool all8 = std::getenv("SR_ALLV2") != nullptr; /* tests: the cars of the machine too */ if (at != Step::Off && at != Step::Menu) return !all8 && (g_newerRaces.load() >> car & 1u) == 0 ? 0 : car == g_ownRaces.load() ? 1 : 2; int count = 0; const Pilot *const all = pilots(count); if (car >= count) return 0; const auto a = sronline::solo(); const bool two = srPlayers() >= 2; for (int n = 0; n < (two ? 2 : 1); ++n) if (_stricmp(a.cars[n].c_str(), all[car].car.c_str()) == 0) return !newerOf(car) ? 0 : two ? 2 : 1; /* each half of a divided screen shows both cars, at half the height: the lighter form, or the pictures come late */ return 0; }); }
        if (freshKeys()) g_versions = false;
        else if (g_skin == KCars && srcfg::get().modern) { const int by = g_byKeys; feel(false, false); g_byKeys = by; for (const Key k : {Left, Right}) if (g_versions && hit(k)) g_selAt = now(); if (!versionKeys() && hit(Version)) { const int car = castOf()[size_t(castAt(g_skinPlace.driver))]; if (srgarage::versions(car)) openVersions(car); } }
        else { g_versions = false; g_hands = {}; }
        part("before the skins"); const bool dressed_ = skins(width, height); part("skins"); if (g_fresh) { begin(width, height); freshPanel(); end(); }
        if (now() - g_wipeAt < 0.36) { begin(width, height); wiping(); end(); }
        if (g_people) meet(); // after the first visit people may still write and call
        versions(); if (!g_news.empty()) { begin(width, height); news(); end(); } if (holeSpeaks()) { begin(width, height); hole(); end(); }
        if (!picked || dressed_) return;
        begin(width, height); sign(float(std::clamp((now() - g_pickedAt) / 0.28, 0.0, 1.0)));
        end();
        return;
    }
    if (!ready()) { g_step = Step::Off; return; }
    if (!g_opened) { g_skin = KNone; g_dressed = false; }
    versions(); goesOn();
    if (g_opened.exchange(false))
    {
        begin(width, height); if (g_skin != KNone) paintSkin(g_skin, g_skinPlace); else sign(1.0f); end(); g_skin = KNone; g_dressed = false; leaves(width, height, SModes); g_quick = false; srroom::browse(false);
        readProfile(); { std::filesystem::path p = file(); p.replace_filename(p.stem().wstring() + L"-amigos.ini"); srpeople::profile(p); srfar::book(p.replace_filename(L"vizinhos.bin")); } reachOut(); g_people = srroom::open(); g_hands = {}; g_screen = Screen::Modes; pick(Screen::Modes) = 0; g_ready = false; g_car = -1; g_talking = false; g_note.clear();
        if (g_nick.empty()) { g_after = Screen::Modes; g_screen = Screen::Name; }
        if (g_internet < 0) { g_after = Screen::Modes; pick(Screen::Net) = 0; g_screen = Screen::Net; }
        std::fprintf(stderr, "[lobby] open, %s\n", g_nick.empty() ? "no nick yet" : g_nick.c_str());
    }
    part("before the room"); srroom::tick(self()); part("room"); meetPhotos(srroom::view()); part("photos"); meet(); part("meet");
    follow(); names(); step = g_step; part("follow");
    // How the race goes on.
    if (step == Step::Racing) fighting();
    if (step == Step::Racing && (sronline::stage() >= 8 || fought())) { g_step = step = Step::Done; g_raceMenu = false; g_hands = {}; g_sceneAt = now(); std::fprintf(stderr, "[lobby] results\n"); }
    if (step == Step::Menu && srroom::view().in && srroom::view().phase == srroom::Phase::Racing && srroom::view().race != g_started && (srroom::view().racers & (1u << srroom::view().me))) { prepare(); step = Step::Going; }
    const bool typing = g_typing = g_screen == Screen::Name || g_screen == Screen::Code || g_screen == Screen::Word || g_screen == Screen::Talk || g_talking;
    feel(typing && step != Step::Racing && step != Step::Done, step == Step::Racing && !g_raceMenu);
    if (!typing) while (GetCharPressed() > 0) {}
    for (const Key k : {Up, Down, Left, Right}) if (hit(k)) { g_selAt = now(); g_way = k == Left || k == Up ? -1 : 1; }
    const Scene was = scene(); const Screen shown = g_screen;
    if (was != SList) srroom::browse(false);
    srpeople::look(false);
    switch (const srroom::Trouble why = srroom::trouble(); why)
    {
    case srroom::Trouble::NotFound: trouble(F("N\u00E3o achei nenhuma sala com o c\u00F3digo {0}.", g_code), Screen::Code); break;
    case srroom::Trouble::Full: trouble(T("Essa sala j\u00E1 tem 8 pessoas."), Screen::Modes); break;
    case srroom::Trouble::NickTaken: g_nickTaken = true; g_after = Screen::Modes; g_screen = Screen::Name; break;
    case srroom::Trouble::Closed: trouble(T("O dono fechou a sala."), Screen::Modes); if (step != Step::Menu) g_lost = g_message; break;
    case srroom::Trouble::Lost: trouble(T("A conex\u00E3o com a sala caiu."), Screen::Modes); if (step != Step::Menu) g_lost = g_message; break;
    case srroom::Trouble::NoDoor: trouble(T("O Windows n\u00E3o deixou o jogo usar a rede."), Screen::Modes); break;
    case srroom::Trouble::Expelled: trouble(T("O dono da sala tirou voc\u00EA dela."), Screen::Modes); if (step != Step::Menu) g_lost = g_message; break;
    case srroom::Trouble::Password: trouble(T("Essa n\u00E3o \u00E9 a senha da sala."), Screen::List); break;
    case srroom::Trouble::Version: trouble(T("A outra pessoa tem outra vers\u00E3o do jogo."), Screen::Modes); break;
    default: break;
    }
    if (step == Step::Loading)
    {
        // The game's main menu, its tips and its view of the track stay behind: from the room straight to 3, 2, 1.
        begin(width, height); preparing(sronline::begun() && (g_there & (g_there - 1u)) != 0u); talkers(1880, 40); end();
        if (sronline::gone() || now() > g_loadBy) { g_step = Step::Racing; rest(); leaves(width, height, SModes); opens(); }
        return;
    }
    part("before the screen"); begin(width, height); part("begin");
    if (step == Step::Racing) { if (!g_raceMenu && sronline::stage() < 6) tags(width, height); part("tags"); hud(); part("hud"); whole(); part("whole"); talkers(rightEdge() - 54, sronline::fight().on ? 438.0f : 308.0f); if (holeSpeaks()) hole(); news(); part("news"); if (sronline::taking()) { box(690, 960, 540, 54, {18, 21, 36, 225}, {120, 84, 214, 255}, 2, 10); text(960, 976, T("Um bot dirige at\u00E9 voc\u00EA assumir o carro"), 20, kWhite, Plain, 'c'); } if (srfall::still() > 12.0f) { dim(110); const Pop window; popup(560, 400, 800, 200, T("CORRIDA ONLINE"), kRed); text(960, 480, T("O jogo parou neste PC"), 30, kWhite, Plain, 'c'); text(960, 532, T("Feche e abra de novo. O registro ficou guardado."), 20, kGrey, Plain, 'c'); } else if (g_raceMenu) raceMenu(); else if (hit(Start)) { g_raceMenu = true; g_popAt = g_selAt = now(); } }
    else if (step == Step::Done) { results(); talkers(1880, 40); }
    else if (step == Step::Going) { preparing(); talkers(1880, 40); }
    else
        switch (g_screen)
        {
        case Screen::Modes: modesScreen(); break;
        case Screen::Name: nameScreen(); break;
        case Screen::Net: netScreen(); break;
        case Screen::Mode: modeScreen(); break;
        case Screen::Garage: garageScreen(); break;
        case Screen::Profile: profileScreen(); break;
        case Screen::Faces: facesScreen(); break;
        case Screen::Photo: photoScreen(); break;
        case Screen::Title: titleScreen(); break;
        case Screen::Create: createScreen(); break;
        case Screen::Code: codeScreen(); break;
        case Screen::Search: searchScreen(); break;
        case Screen::Room: roomScreen(); break;
        case Screen::List: listScreen(); break;
        case Screen::Word: wordScreen(); break;
        case Screen::Pilot: pilotScreen(); talkers(300, 268); break;
        case Screen::Person: personScreen(); break;
        case Screen::Phone: phoneScreen(); break;
        case Screen::Sure: sureScreen(); break;
        case Screen::Expel: expelScreen(); break;
        case Screen::Trouble: troubleScreen(); break;
        case Screen::People: peopleScreen(); break;
        case Screen::Act: actScreen(); break;
        case Screen::Talk: talkScreen(); break;
        case Screen::Call: callScreen(); break;
        default: g_screen = Screen::Modes; break;
        }
    wiping();
    notes(); if (step != Step::Racing) news();
    end();
    if (g_screen != shown) g_popAt = g_selAt = now();
    if (static bool pointer = false; pointer != (g_screen == Screen::Photo && g_step == Step::Menu)) { static bool hidden = false; pointer = !pointer; if (pointer) { hidden = IsCursorHidden(); ShowCursor(); } else if (hidden) HideCursor(); }
    if (const Scene next = scene(); next != was && next != SRace) leaves(width, height, next);
}
}
