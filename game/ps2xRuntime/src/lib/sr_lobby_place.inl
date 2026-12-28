    // sr_lobby_place.inl, a part of sr_lobby.cpp: where the person is in the game's own menus. The changed screens (telas.dat, see marca.py) tell it as they run.
    struct Place { std::string window, facts, name, notice; std::string help; std::vector<std::string> ask; int answer = 0; std::string advice[4], advisor; bool picture = false; bool tip = false, left = false, going = false; int item = 0, turn = 0; std::string flag = "pr", track = "T01", length = "short", way = "forward", driver = "mach_6"; }; // item: from 1 on; turn: counts each window that opened; notice: the game's own small window that lies over it
    Place g_place; std::mutex g_placeLock; std::atomic<bool> g_told{false};
    Place place() { std::lock_guard<std::mutex> hold(g_placeLock); return g_place; }
    std::string between(std::string_view t, const char *a, const char *b, size_t from = 0) { const size_t i = t.find(a, from); if (i == std::string_view::npos) return {}; const size_t s = i + std::strlen(a), e = t.find(b, s); return e == std::string_view::npos ? std::string() : std::string(t.substr(s, e - s)); }
    std::atomic<uint32_t> g_adviser{0}; std::atomic<bool> g_adviceDrawn{false}; // the game's window with advice, in its memory
    std::string known(const std::string &t, bool lines = false) // the game's own letters, one byte each
    {
        std::string o; for (size_t i = 0; i < t.size(); ++i) { const unsigned char c = static_cast<unsigned char>(t[i]); if (c == '\\' && i + 1 < t.size() && t[i + 1] == 'n') { o += lines ? '\n' : ' '; ++i; } else if (c == '<' && t.compare(i, 6, "<NBSP>") == 0) { o += "\u00A0"; i += 5; } else if (c == 0xDF) o += "ss"; else if (c < 0x80) o += c < 32 ? (lines && c == 10 ? '\n' : ' ') : char(c); else if (c >= 0xA0) { o += char(0xC0 | (c >> 6)); o += char(0x80 | (c & 63)); } else o += c == 0x91 || c == 0x92 ? "'" : c == 0x93 || c == 0x94 ? "\"" : c == 0x85 ? "..." : c == 0x96 || c == 0x97 ? "-" : ""; }
        return o;
    }
    void hears(std::string_view t) // what the screens say on purpose
    {
        static const bool log = std::getenv("SR_SCRIPTS") != nullptr; if (log) std::fprintf(stderr, "[place] %.*s\n", int(std::min<size_t>(t.size(), 300u)), t.data());
        std::lock_guard<std::mutex> hold(g_placeLock); const std::string kind(t.substr(0, 3)), rest(t.size() > 4 ? t.substr(4) : std::string_view()); const size_t bar = rest.find('|'); const std::string a = rest.substr(0, bar), b = bar == std::string::npos ? std::string() : rest.substr(bar + 1);
        if (kind == "SRW") { g_told = true; ++g_place.turn; g_place.window = a; g_place.facts = known(b); g_place.notice.clear(); g_place.tip = g_place.left = false; if (a.find("PauseMenuWindow") == std::string::npos) g_place.going = false; g_place.item = 0; g_place.name.clear(); }
        else if (kind == "SRL") { if (a == g_place.window) g_place.left = true; }
        else if (kind == "SRH") { if (b == "1") g_place.help = a; else if (g_place.help == a) g_place.help.clear(); if (b != "1" && g_place.advisor == a) g_place.advisor.clear(); }
        else if (kind == "SRI") { g_place.item = std::atoi(a.c_str()) + 1; g_place.name = b; }
        else if (kind == "SRQ") { g_place.ask.clear(); const std::string all = known(rest); for (size_t at = 0; at <= all.size();) { size_t e = all.find('|', at); if (e == std::string::npos) e = all.size(); g_place.ask.push_back(all.substr(at, e - at)); at = e + 1; } }
        else if (kind == "SRT") { const std::string all = known(rest, true); size_t at = 0; for (int k = -1; k < 4; ++k) { size_t e = k == 3 ? all.size() : all.find('|', at); if (e == std::string::npos) e = all.size(); (k < 0 ? g_place.advisor : g_place.advice[k]) = all.substr(at, e - at); at = std::min(all.size(), e + 1); } g_place.picture = g_adviceDrawn; if (g_place.advisor == "TipHelp" && g_place.window == "LoadingScreen") g_place.tip = true; }
        else if (kind == "SRB") g_place.answer = std::atoi(a.c_str());
        else if (kind == "SRV") g_place.facts = rest;
        else if (kind == "SRP") { if (b == "1") g_place.notice = a; else if (g_place.notice == a) g_place.notice.clear(); }
    }
    void overhears(std::string_view t) // and what they do anyway
    {
        if (!g_told) return;
        std::lock_guard<std::mutex> hold(g_placeLock);
        if (const std::string box = between(t, "listbox = 'RootMenuWindow/", "'"); !box.empty())
        {
            const size_t bar = box.find('/'), last = box.rfind('/'); if (bar != std::string::npos && box.compare(0, bar, g_place.window) == 0) g_place.item = std::atoi(box.c_str() + last + 1);
        }
        else if (t.size() < 400u)
        {
            const bool moved = t.find("Menu/Menu_Move") != std::string_view::npos;
            if (const std::string f = between(t, "OnLanguageItemFocus('", "'"); moved && !f.empty()) g_place.flag = f;
            if (const std::string f = between(t, "OnTrackEnvironmentFocus('", "'"); moved && !f.empty()) g_place.track = f;
            if (const std::string f = between(t, "OnCharacterFocus('", "'"); moved && !f.empty()) g_place.driver = f;
            if (const std::string f = between(t, "OnTrackTypeFocus('[ID_", "]'"); moved && !f.empty()) { g_place.length = f; g_place.way = t.find("COUNTER") != std::string_view::npos || t.find("ANTI") != std::string_view::npos ? "reverse" : "forward"; }
        }
        if (!g_place.tip && g_place.window == "LoadingScreen" && t.find("timer_event == \"popup_loading_tip_flash\"") != std::string_view::npos) g_place.tip = true; // its page of advice is up
        if (t.size() < 400u && (t.find("GAExitGame();") != std::string_view::npos || t.find("GALoadNextTutorial();") != std::string_view::npos) && t.find("function") == std::string_view::npos && t.find("\"Attract\"") == std::string_view::npos) g_place.going = true; // out of the race
        if (t.find("GAEnterGame();") != std::string_view::npos && t.find("function") == std::string_view::npos && t.find("SRONLINE") == std::string_view::npos) { g_place.window.clear(); g_place.notice.clear(); }
    }
