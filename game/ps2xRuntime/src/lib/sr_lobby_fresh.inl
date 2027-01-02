    // sr_lobby_fresh.inl, a part of sr_lobby.cpp: what is new. The first time the main menu comes after an update, a window tells what changed, in the
    // language of the game. novidades.txt goes with every version (fazversao.py writes it); novidade-vista.txt keeps which one this person has seen.
    struct Fresh { std::string version; std::vector<std::string> lines[7]; } g_freshNews; std::atomic<bool> g_fresh{false}; double g_freshAt = 0.0;
    std::filesystem::path freshSeen() { if (const wchar_t *const other = _wgetenv(L"SR_NEWSSEEN")) return other; return srcfg::beside(L"novidade-vista.txt"); }
    void readFresh()
    {
        static const char *const codes[7] = {"pt", "en", "fr", "nl", "de", "it", "es"}; const wchar_t *const other = _wgetenv(L"SR_NEWSFILE"); std::ifstream in(other ? std::filesystem::path(other) : srcfg::beside(L"novidades.txt"));
        const auto clean = [](std::string t) { for (size_t at; (at = t.find("\xE2\x80\x99")) != std::string::npos;) t.replace(at, 3, "'"); while (!t.empty() && (t.back() == '\r' || t.back() == ' ')) t.pop_back(); const size_t a = t.find_first_not_of(' '); return a == std::string::npos ? std::string() : t.substr(a); }; // the letters have no curly one
        for (std::string line; std::getline(in, line);)
        {
            const size_t at = line.find(" = "); if (at == std::string::npos) continue; const std::string key = line.substr(0, at), all = clean(line.substr(at + 3));
            if (key == "Versao") g_freshNews.version = all.substr(0, 12);
            for (int k = 0; k < 7; ++k) if (key == codes[k]) for (size_t i = 0; i <= all.size();) { size_t e = all.find('|', i); if (e == std::string::npos) e = all.size(); if (const std::string one = clean(all.substr(i, e - i)); !one.empty() && g_freshNews.lines[k].size() < 12u) g_freshNews.lines[k].push_back(one); i = e + 1; }
        }
        std::string seen; if (std::ifstream was(freshSeen()); was) std::getline(was, seen); if (clean(seen) == g_freshNews.version) g_freshNews.version.clear();
    }
    // Looks whether it is time, and takes what is pressed while it is open.
    bool freshKeys()
    {
        static bool read = false; if (!read) { read = true; readFresh(); } if (g_freshNews.version.empty()) return false;
        // (The classic menus do not say which one is open: there it is the first time the main one came.)
        static double here = 0.0; const Place p = place(); const bool stands = (srcfg::get().modern ? g_told && p.window == "MainMenuWindow" && !p.left && p.notice.empty() : g_menuSeen.load()) && !srRacing() && !srRaceOn(); if (!stands) here = now();
        if (!g_fresh) { if (now() - here < 0.7) return false; g_fresh = true; g_freshAt = now(); g_hands = {}; std::fprintf(stderr, "[menu] tells what is new in %s\n", g_freshNews.version.c_str()); }
        const int by = g_byKeys; feel(false, false); g_byKeys = by;
        if ((now() - g_freshAt > 0.4 && (hit(Ok) || hit(Back) || hit(Start))) || !stands)
        {
            if (stands) { std::ofstream(freshSeen(), std::ios::trunc) << g_freshNews.version << "\n"; g_freshNews.version.clear(); std::fprintf(stderr, "[menu] read\n"); } // closed by the person, once and for all
            g_fresh = false; g_release = true; // what is still held is not for the game
        }
        return true;
    }
    void freshPanel()
    {
        if (!g_fresh) return; const auto &mine = g_freshNews.lines[std::clamp(srwords::language(), 0, 6)]; const auto &all = mine.empty() ? g_freshNews.lines[1] : mine; const Theme &t = kThRed; const float q = since(g_freshAt, 0.0, 0.22);
        constexpr float w = 1180, d = 26, wide = 960; float cap = 26, high = 0; std::vector<std::vector<std::string>> rows;
        for (;; cap -= 1) { rows.clear(); high = 0; for (const std::string &one : all) { rows.push_back(broken(one, cap, wide)); high += cap * 1.62f * float(rows.back().size()) + cap * 0.72f; } if (high <= 640 || cap <= 14) break; }
        const float h = 190 + high + 92, x = 960 - w / 2, y = 540 - h / 2; srpaint::veil(static_cast<unsigned char>(186 * q)); push(0, 46 * (1 - q), q, 0.95f + 0.05f * q, 960, 540);
        const P panel[] = {{x + d, y}, {x + w + d, y}, {x + w - d, y + h}, {x - d, y + h}}, band[] = {{x + d, y}, {x + w + d, y}, {x + w + d - 0.4f, y + 9}, {x + d - 0.4f, y + 9}};
        srpaint::shape(panel, 4, {0, 0, 0, 200}, {0, 0, 0, 200}, kNone, 0, 50); srpaint::shape(panel, 4, {28, 30, 52, 254}, {11, 12, 24, 254}, mixed(t.v1, 50, 0.45f), 2); srpaint::shape(band, 4, faded(t.gl, 0.9f), faded(t.gl, 0.9f), kNone, 0, 16); srpaint::shape(band, 4, t.v1, t.v1);
        P r[40]; const float cx = x + 110, cy = y + 96; for (int i = 0; i < 40; ++i) { const float a = 6.2831853f * float(i) / 40.0f; r[i] = {cx + 42 * std::cos(a), cy + 42 * std::sin(a)}; } const Theme *const keep = g_th; g_th = &t; glass(r, 40, t.v1, 80); text(cx, cy - 21, "!", 42, kWhite, Plain, 'c');
        fitted(x + 180, y + 58, T("O QUE MUDOU"), 40, 900, kWhite, Slanted, 'l', true); fitted(x + 174, y + 118, F("Vers\u00E3o {0}", g_freshNews.version), 21, 900, {222, 228, 244, 255});
        float at = y + 176; for (size_t k = 0; k < rows.size(); ++k)
        {
            const float come = since(g_freshAt, 0.10 + 0.05 * double(k), 0.26), X = x + 112 + 34 * (1 - come); push(0, 0, come); const float m = at + cap * 0.5f; srpaint::shape({{X - 34, m - 8}, {X - 14, m - 8}, {X - 20, m + 8}, {X - 40, m + 8}}, t.v1);
            for (const std::string &one : rows[k]) { text(X, at, one, cap, {232, 236, 248, 255}); at += cap * 1.62f; } at += cap * 0.72f; pop();
        }
        button(x + w - 44, y + h - 70, T("Continuar"), Ok, 'r', Color{206, 28, 40, 255}); g_th = keep; pop();
    }
