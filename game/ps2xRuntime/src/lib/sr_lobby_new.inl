    // sr_lobby_new.inl, a part of sr_lobby.cpp: the look of the online menus. A dark slanted side with the lines to choose; beside it the planet that turns,
    // with the people who really are online at the country they are in, and the roads that lead to them. Roads without a name are only there for the look.
    constexpr Color kD0{30, 32, 58, 255}, kD1{44, 44, 84, 255}, kLn{104, 104, 160, 255}, kV0{98, 34, 206, 255}, kV1{168, 64, 255, 255}, kVl{240, 228, 255, 255}, kPale{196, 176, 240, 255}, kBright{236, 226, 255, 255}, kSky{90, 206, 255, 255}, kSun{255, 196, 60, 255},
        kHot{255, 84, 92, 255}, kLime{96, 224, 120, 255}, kFine{92, 66, 160, 255}, kFaint{150, 134, 200, 255}, kSoftWords{224, 210, 255, 255}, kEmpty0{20, 18, 44, 255}, kEmpty1{26, 22, 58, 255}, kEmptyLine{84, 74, 140, 255};
    constexpr float X0 = 60.0f;
    using srglobe::edge;
    float wideAt(float y, float h) { return edge(y + h) - X0 - 34; } // how wide a line may be there
    float smaller(const std::string &t, float cap, float wide, Letters kind = Plain) { while (cap > 9 && srpaint::width(t, cap, kind) > wide) cap -= 0.25f; return cap; }
    float fitted(float x, float y, const std::string &t, float cap, float wide, Color c, Letters kind = Plain, char at = 'l', bool dark = false) { const float s = smaller(t, cap, wide, kind); return text(x, y + (cap - s) / 2, t, s, c, kind, at, dark); }
    // In one line, or in two when it would get too small; y: the middle.
    void folded(float x, float y, const std::string &t, float cap, float wide, Color c, char at = 'l')
    {
        const size_t gap = t.find(' '); if (gap == std::string::npos || srpaint::width(t, cap * 0.86f) <= wide) { const float s = smaller(t, cap, wide); text(x, y - s / 2, t, s, c, Plain, at); return; }
        size_t best = gap; for (size_t i = gap; i != std::string::npos; i = t.find(' ', i + 1)) if (std::abs(int(2 * i) - int(t.size())) < std::abs(int(2 * best) - int(t.size()))) best = i;
        const std::string a = t.substr(0, best), b = t.substr(best + 1); const float s = std::min(smaller(a, cap * 0.92f, wide), smaller(b, cap * 0.92f, wide)); const float lean = at == 'l' ? s * 0.76f : 0.0f; text(x + lean, y - s * 1.36f, a, s, c, Plain, at); text(x - lean, y + s * 0.42f, b, s, c, Plain, at);
    }
    void slab(float x, float y, float w, float h, bool on = false) { const float beat = 0.72f + 0.28f * float(std::sin(now() * 4.2)); srpaint::slat(x, y, w, h, on ? kV0 : kD0, on ? kV1 : kD1, on ? kVl : kLn, on ? 3.0f : 2.0f, on ? Color{150, 70, 255, static_cast<unsigned char>(235 * beat)} : kNone); }
    float pill(float x, float y, const std::string &t, Color c, char at = 'r', float cap = 12.5f, float most = 240)
    {
        cap = smaller(t, cap, most - 24); const float b = srpaint::width(t, cap) + 24, X = at == 'r' ? x - b : at == 'c' ? x - b / 2 : x; const auto deep = [](unsigned char v) { return static_cast<unsigned char>(float(v) * 0.30f); }; const auto pale = [](unsigned char v) { return static_cast<unsigned char>(std::min(255.0f, float(v) * 0.6f + 110.0f)); };
        box(X, y, b, 28, {deep(c.r), deep(c.g), deep(c.b), 255}, c, 1.5f, 6); text(X + b / 2, y + 14 - cap / 2, t, cap, {pale(c.r), pale(c.g), pale(c.b), 255}, Plain, 'c'); return b;
    }
    enum Icon { IBolt, IHeart, ICup, ILens, IPlus, IKeys, IMan, IPair, ISteps };
    void icon(Icon k, float x, float y, float r, Color c)
    {
        const auto man = [](float X, float Y, float q, Color d) { disc(X, Y - q * 0.42f, q * 0.36f, d); shape({{X - q * 0.7f, Y + q * 0.8f}, {X - q * 0.62f, Y + q * 0.3f}, {X - q * 0.3f, Y + 0.06f * q}, {X + q * 0.3f, Y + 0.06f * q}, {X + q * 0.62f, Y + q * 0.3f}, {X + q * 0.7f, Y + q * 0.8f}}, d); };
        const Color low{static_cast<unsigned char>(c.r * 0.6f), static_cast<unsigned char>(c.g * 0.6f), static_cast<unsigned char>(c.b * 0.6f), c.a};
        switch (k)
        {
        case IBolt: shape({{x + r * 0.25f, y - r}, {x - r * 0.62f, y + r * 0.16f}, {x - r * 0.06f, y + r * 0.16f}, {x + r * 0.04f, y - r * 0.26f}}, c); shape({{x + r * 0.04f, y - r * 0.26f}, {x - r * 0.06f, y + r * 0.16f}, {x - r * 0.3f, y + r}, {x + r * 0.62f, y - r * 0.26f}}, c); break;
        case IHeart: { P p[48]; for (int i = 0; i < 48; ++i) { const float a = 6.2831853f * float(i) / 48.0f; p[i] = {x + r * std::pow(std::sin(a), 3.0f), y - r * (13 * std::cos(a) - 5 * std::cos(2 * a) - 2 * std::cos(3 * a) - std::cos(4 * a)) / 16}; } shape(p, 48, c, c); break; }
        case ICup: for (const float e : {-1.0f, 1.0f}) shape({{x + e * r * 0.6f, y - r * 0.6f}, {x + e * r * 0.98f, y - r * 0.6f}, {x + e * r * 0.9f, y - r * 0.12f}, {x + e * r * 0.46f, y + r * 0.12f}}, kNone, c, 3); shape({{x - r * 0.62f, y - r * 0.8f}, {x + r * 0.62f, y - r * 0.8f}, {x + r * 0.5f, y - 0.02f * r}, {x + r * 0.16f, y + r * 0.32f}, {x - r * 0.16f, y + r * 0.32f}, {x - r * 0.5f, y - 0.02f * r}}, c); box(x - r * 0.16f, y + r * 0.28f, r * 0.32f, r * 0.34f, c); box(x - r * 0.5f, y + r * 0.6f, r, r * 0.26f, c); break;
        case ILens: disc(x - r * 0.18f, y - r * 0.18f, r * 0.58f, kNone, c, 3.4f); shape({{x + r * 0.18f, y + r * 0.34f}, {x + r * 0.34f, y + r * 0.18f}, {x + r * 0.92f, y + r * 0.76f}, {x + r * 0.76f, y + r * 0.92f}}, c); break;
        case IPlus: box(x - r * 0.16f, y - r * 0.8f, r * 0.32f, r * 1.6f, c); box(x - r * 0.8f, y - r * 0.16f, r * 1.6f, r * 0.32f, c); break;
        case IKeys: for (int i = 0; i < 4; ++i) box(x - r + float(i) * r * 0.54f, y - r * 0.34f, r * 0.4f, r * 0.68f, kNone, c, 2); break;
        case IMan: man(x, y, r, c); break;
        case IPair: man(x + r * 0.42f, y - 0.12f * r, r * 0.72f, low); man(x - r * 0.3f, y + 0.06f * r, r * 0.86f, c); break;
        case ISteps: for (int i = 0; i < 3; ++i) { const float h = r * (i == 0 ? 0.9f : i == 1 ? 1.5f : 0.6f); box(x - r * 0.9f + float(i) * r * 0.62f, y + r * 0.8f - h, r * 0.54f, h, c); } break;
        }
    }
    Icon modeIcon(int mode) { return mode == srroom::kSurvival ? IHeart : mode == srroom::kChampionship ? ICup : IBolt; }
    Color modeLight(int mode) { return mode == srroom::kSurvival ? kHot : mode == srroom::kChampionship ? kSun : kSky; }
    void group(float y, const std::string &t) { const float w = text(X0 + 10, y, t, 15, {214, 170, 255, 255}, Slanted); box(X0 + 24 + w, y + 6, edge(y) - X0 - w - 64, 2, kFine); }
    void banner(const std::string &t, const std::string &sub = {}, const std::string &n = {}, Color subColour = kPale)
    {
        const Slide s(-240, 0, in(0)); logo(56, 24, 176); globe(286, 54, 15, kPale, 2.2f); text(312, 45, "ONLINE", 17, kPale, Slanted);
        const float w = fitted(268, 86, t, 38, edge(126) - 268 - (n.empty() ? 56.0f : 128.0f), kWhite, Slanted, 'l', true);
        if (!sub.empty()) fitted(252, 140, sub, 16, edge(160) - 292, subColour);
        if (!n.empty()) { const float b = srpaint::width(n, 15) + 34; box(268 + w + 34, 92, b, 32, {38, 176, 96, 255}, kNone, 0, 6); text(268 + w + 34 + b / 2, 101, n, 15, kPure, Plain, 'c'); }
    }
    void corner(const std::string &t, const std::string &sub, bool red = false, Color subColour = kSoftWords) // at the top, right
    {
        const Slide s(240, 0, in(0)); const float w = fitted(1862, 38, t, 30, 700, kWhite, Slanted, 'r', true); if (!sub.empty()) fitted(1862, 86, sub, 15, 700, subColour, Plain, 'r', true);
        if (red) { const float beat = 0.6f + 0.4f * float(std::sin(now() * 3.2)); disc(1862 - w - 28, 54, 9 + 5 * beat, {255, 60, 64, static_cast<unsigned char>(70 * beat)}); disc(1862 - w - 28, 54, 9, {255, 60, 64, 255}, {255, 190, 190, 255}, 2); }
    }
    std::string reachedWords(Color &c)
    {
        const srfar::Net n = reached(); c = n == srfar::Net::Open ? kSoftWords : n == srfar::Net::Silent || n == srfar::Net::Hard ? kSun : kSoftWords; const int k = srpeople::online() + 1;
        return n == srfar::Net::Open ? F(k == 1 ? "{0} corredor agora" : "{0} corredores agora", k) : n == srfar::Net::Off ? std::string(T("S\u00F3 na minha rede")) : n == srfar::Net::Starting ? std::string(T("Ligando na internet...")) : n == srfar::Net::Silent ? std::string(T("A internet n\u00E3o respondeu")) : std::string(T("Internet ligada, mas fechada: nem todos conseguem entrar"));
    }
    void live() { Color c; const std::string t = reachedWords(c); corner(T("AO VIVO"), t, true, c); }
    float card(float y = 918, float h = 128, Color c = {150, 64, 255, 255}, float x = 1000, float w = 862) // gives back where its words begin
    {
        box(x, y, w, h, {16, 15, 40, 236}, {150, 110, 240, 255}, 2, 20); shape({{x + 1, y + 21}, {x + 20, y + 1}, {x + 28, y + 1}, {x + 28, y + h - 1}, {x + 1, y + h - 1}}, c); return x + 50;
    }
    void meHere(float y) // in the card, at its right
    {
        box(1596, y - 6, 2, 84, kFine); visage(myLooks(), 1616, y, 72); fitted(1702, y + (srroom::view().in || srpeople::world() ? 8.0f : 26.0f), g_nick, 18, 146, kWhite, Slanted);
        const srroom::View &v = srroom::view(); const int ping = v.in && !v.host && v.me >= 0 ? v.seats[v.me].ping : -1; const auto &p = srpeople::me();
        if (ping >= 0) { const Color c = bars(1702, y + 40, ping, 20); text(1748, y + 44, number(ping) + " ms", 14, c); } else if (srpeople::world()) { star(1712, y + 50, 9); fitted(1730, y + 44, F(p.points == 1 ? "{0} ponto" : "{0} pontos", p.points), 14, 118, kPale); }
    }

    // --- the planet and who is on it
    struct Dot { uint64_t id = 0; std::string nick; int who = -1; float lon = 0, lat = 0; int ping = -1; bool mine = false, chip = true; std::string more; }; // more: of a room, what stands at its end
    std::vector<Dot> g_dots;
    void dot(Dot d, const std::string &land) { if (srlands::place(land, d.id, d.lon, d.lat)) g_dots.push_back(d); }
    std::string myLand() { return srlands::mine(); }
    void dotMe() { Dot d; d.id = srpeople::me().id; d.nick = T("VOC\u00CA"); d.mine = true; dot(d, myLand()); }
    void dotsOf(const std::vector<srpeople::Person> &all, int most, uint64_t first = 0, bool away = false) // first: this one in any case
    {
        for (const bool only : {true, false}) for (const auto &p : all) { if (int(g_dots.size()) > most) return; if ((p.id == first) != only || p.id == srpeople::me().id || (!p.here() && !away) || p.land.empty()) continue; Dot d; d.id = p.id; d.nick = p.nick; d.who = looks(p.nick, p.face); d.ping = p.ping; dot(d, p.land); }
    }
    enum View { VMenu, VOnline, VSearch, VList, VRoom, VFriends, VRank, VCar, VProfile };
    srglobe::Look sight(View k)
    {
        constexpr Color fire{255, 140, 31, 255}, gold{255, 219, 77, 255}, rose{255, 102, 191, 255}, blue{89, 191, 255, 255}, leaf{89, 255, 115, 255};
        static const struct { float lit; int n; srglobe::Runner cars[4]; } all[] = {
            {37, 3, {{-150, 0.5f, 2, 0.74f, -20, fire}, {-104, 0.4f, 0, 1.06f, -12, gold}, {-52, 0.56f, 19, 0.9f, 6, rose}}}, {37, 3, {{-163, 0.5f, 18, 0.7f, -26, blue}, {-122, 0.42f, 2, 0.92f, -14, fire}, {-70, 0.45f, 0, 1.04f, -2, gold}}},
            {36, 3, {{-140, 0.5f, 20, 0.8f, -18, leaf}, {-84, 0.42f, 0, 1.06f, -6, gold}, {-34, 0.55f, 19, 0.8f, 14, rose}}}, {42, 2, {{-128, 0.45f, 0, 1.04f, -16, gold}, {-60, 0.55f, 20, 0.88f, 4, leaf}}},
            {48, 4, {{-158, 0.5f, 18, 0.7f, -24, blue}, {-122, 0.42f, 2, 0.9f, -14, fire}, {-84, 0.45f, 0, 1.04f, -6, gold}, {-44, 0.55f, 19, 0.84f, 10, rose}}}, {37, 2, {{-134, 0.45f, 24, 0.86f, -18, blue}, {-90, 0.42f, 0, 1.06f, -7, gold}}},
            {48, 2, {{-120, 0.45f, 16, 0.94f, -14, leaf}, {-68, 0.42f, 0, 1.04f, -2, gold}}}, {37, 0, {}}, {37, 1, {{-128, 0.45f, 2, 0.9f, -14, fire}}}};
        srglobe::Look l; const auto &o = all[k]; l.lit = o.lit; l.count = o.n; for (int i = 0; i < o.n; ++i) l.cars[i] = o.cars[i]; if (k == VCar || k == VProfile) { l.x = 1540; l.y = k == VCar ? 408.0f : 392.0f; l.r = 196; } if (k == VRoom) { l.y = 497; l.r = 284; }
        // In a room it is their cars that drive there; elsewhere mine is among them.
        const srroom::View &v = srroom::view(); std::vector<int> mine; if (v.in) for (const auto &s : v.seats) if (s.used && s.car >= 0 && mine.size() < 4u) mine.push_back(s.car);
        if (k == VRoom && !mine.empty()) { if (v.me >= 0 && v.seats[v.me].car >= 0) for (size_t i = 1; i < mine.size(); ++i) if (mine[i] == v.seats[v.me].car) std::swap(mine[0], mine[i]); static const int order[] = {2, 1, 3, 0}; static const srglobe::Runner *const p = all[VRoom].cars; l.count = int(mine.size()); for (size_t i = 0; i < mine.size(); ++i) { l.cars[i] = p[order[i]]; l.cars[i].car = mine[i]; } }
        else if (const int own = g_car >= 0 ? g_car : g_last; own > 0) { int at = -1; for (int i = 0; i < l.count; ++i) if (l.cars[i].car == own) at = i; if (at < 0) for (int i = 0; i < l.count; ++i) if (l.cars[i].car == 0) l.cars[i].car = own; }
        return l;
    }
    void chip(const Dot &d, P from, P at, float w, float seen, bool chosenOne)
    {
        push(0, 0, seen); const Color c = d.mine || chosenOne ? Color{255, 190, 60, 255} : Color{120, 130, 190, 255};
        { const P end{std::clamp(from.x, at.x + 14, at.x + w - 14), at.y + (from.y > at.y + 20 ? 38.0f : 0.0f)}; const float dx = end.x - from.x, dy = end.y - from.y, l = std::max(1.0f, std::sqrt(dx * dx + dy * dy)), nx = -dy / l * 0.9f, ny = dx / l * 0.9f; if (l > 12) shape({{from.x + nx, from.y + ny}, {end.x + nx, end.y + ny}, {end.x - nx, end.y - ny}, {from.x - nx, from.y - ny}}, chosenOne ? Color{255, 214, 80, 255} : Color{200, 210, 255, 220}); }
        if (d.mine) { box(at.x, at.y, w, 38, {16, 14, 34, 240}, c, 2.4f, 9); text(at.x + w / 2, at.y + 11, d.nick, 16.5f, {255, 196, 70, 255}, Slanted, 'c'); }
        else
        {
            box(at.x, at.y, w, 38, {16, 16, 40, 236}, c, chosenOne ? 2.4f : 1.6f, 8); const float t = d.who >= 0 ? 46.0f : 18.0f; if (d.who >= 0) visage(d.who, at.x - 14, at.y - 7, 52);
            const float n = text(at.x + t, at.y + 12, d.nick, 14.5f, kWhite, d.who >= 0 ? Slanted : Plain); if (!d.more.empty()) text(at.x + w - 12, at.y + 12, d.more, 14, kSun, Plain, 'r'); else if (d.ping >= 0) { const Color b = bars(at.x + t + 10 + n, at.y + 10, d.ping, 17); text(at.x + w - 8, at.y + 14, number(d.ping), 12, b, Plain, 'r'); }
        }
        pop();
    }
    void stage(const srglobe::Look &look, uint64_t whom = 0)
    {
        struct Was { uint64_t id; P at; float seen; double t; }; static std::vector<Was> was; static double before = 0.0; const double t = now(); const float dt = float(std::clamp(t - before, 0.0, 0.1)), k = 1.0f - std::exp(-dt * 7.0f); before = t;
        srglobe::want(look); const Dot *mine = nullptr, *that = nullptr; for (const Dot &d : g_dots) { if (d.mine) mine = &d; if (whom && d.id == whom) that = &d; } if (that) srglobe::turnTo(that->lon);
        std::vector<srglobe::Road> roads; const auto apart = [](float a, float b, float c, float d) { const float r = 0.0174533f; return std::acos(std::clamp(std::sin(b * r) * std::sin(d * r) + std::cos(b * r) * std::cos(d * r) * std::cos((a - c) * r), -1.0f, 1.0f)) / r; };
        int others = 0; if (mine) for (const Dot &d : g_dots) if (!d.mine) { ++others; const float far_ = apart(d.lon, d.lat, mine->lon, mine->lat); roads.push_back({d.lon, d.lat, mine->lon, mine->lat, &d == that ? 23.0f : 18.0f, far_ < 25 ? 0.95f : far_ < 50 ? 0.62f : 0.40f, float(d.id % 97u) / 97.0f, 1.0f}); }
        // The rest of the world: thin roads without a name.
        static const float places[][2] = {{-80.2f, 25.8f}, {-9.1f, 38.7f}, {55.3f, 25.2f}, {72.8f, 19.0f}, {139.7f, 35.7f}, {151.2f, -33.9f}, {37.6f, 55.7f}, {116.4f, 39.9f}, {-99.1f, 19.4f}, {18.4f, -33.9f}, {106.8f, -6.2f}, {-74.0f, 40.7f}, {3.4f, 6.5f}, {-58.4f, -34.6f}, {-0.1f, 51.5f}, {-122.4f, 37.8f}};
        static const struct { int a, b; float lift, phase; } lines[] = {{0, 1, 0.32f, 0.60f}, {1, 2, 0.45f, 0.10f}, {2, 3, 0.60f, 0.30f}, {3, 4, 0.45f, 0.20f}, {4, 5, 0.42f, 0.35f}, {6, 7, 0.45f, 0.12f}, {5, 8, 0.30f, 0.40f}, {9, 3, 0.42f, 0.22f}, {10, 9, 0.36f, 0.05f}, {11, 14, 0.36f, 0.50f}, {12, 13, 0.40f, 0.70f}, {15, 4, 0.30f, 0.15f}};
        for (const auto &l : lines) roads.push_back({places[l.a][0], places[l.a][1], places[l.b][0], places[l.b][1], 13.0f, l.lift, l.phase, 0.62f});
        if (mine && others < 3) for (const int c : {1, 0, 12}) roads.push_back({places[c][0], places[c][1], mine->lon, mine->lat, 15.0f, 0.42f, 0.05f + 0.13f * float(c), 0.8f});
        srglobe::draw(roads); std::erase_if(was, [&](const Was &w) { return std::none_of(g_dots.begin(), g_dots.end(), [&](const Dot &d) { return d.id == w.id; }); });
        struct Put { const Dot *d; P from, at; float w, seen; }; std::vector<Put> put;
        for (const Dot &d : g_dots)
        {
            P p; float s; const bool there = srglobe::at(d.lon, d.lat, 1.0f, p, s); srglobe::mark(d.lon, d.lat, d.mine, 1.0f); if (!there || !d.chip) continue;
            if (&d == that && s > 0.3f) for (int i = 0; i < 3; ++i) { const float r = 24.0f + 15.0f * float(std::fmod(t * 0.7 + i / 3.0, 1.0)) + 9.0f * float(i); disc(p.x, p.y, r, kNone, {255, 214, 80, static_cast<unsigned char>(210 - 60 * i)}, 2.4f - 0.5f * float(i)); }
            const float w = d.mine ? srpaint::width(d.nick, 16.5f, Slanted) + 40 : d.who >= 0 ? srpaint::width(d.nick, 14.5f, Slanted) + (d.ping >= 0 ? 46 + 10 + 34 + 44.0f : 66.0f) : srpaint::width(d.nick, 14.5f) + 44 + srpaint::width(d.more, 14);
            const float side = d.mine ? 1.0f : p.x < look.x ? -1.0f : 1.0f; Put q{&d, p, {side < 0 ? p.x - 46 - w : p.x + 34, p.y - (d.mine ? 20.0f : 62.0f)}, w, std::clamp((s - 0.35f) / 0.4f, 0.0f, 1.0f)}; put.push_back(q);
        }
        // They keep clear of the dark side, of the edges and of each other; and glide there.
        std::sort(put.begin(), put.end(), [](const Put &a, const Put &b) { return a.at.y < b.at.y; }); const float right = std::min(1900.0f, rightEdge() - 12.0f);
        for (size_t i = 0; i < put.size(); ++i)
        {
            Put &q = put[i]; const auto inside = [&] { q.at.y = std::clamp(q.at.y, 132.0f, 850.0f); q.at.x = std::clamp(q.at.x, edge(q.at.y) + 62.0f, right - q.w); }; inside();
            for (int turn = 0; turn < 8; ++turn) { bool hit_ = false; for (size_t j = 0; j < i; ++j) if (const Put &o = put[j]; o.seen > 0.02f && q.at.x < o.at.x + o.w + 26 && o.at.x < q.at.x + q.w + 26 && q.at.y < o.at.y + 50 && o.at.y < q.at.y + 50) { q.at.y = o.at.y + 51; hit_ = true; } if (!hit_) break; inside(); }
        }
        for (Put &q : put)
        {
            Was *w = nullptr; for (Was &o : was) if (o.id == q.d->id) w = &o; if (!w) { was.push_back({q.d->id, q.at, 0.0f, t}); w = &was.back(); }
            if (t - w->t > 0.3 || w->seen < 0.02f) w->at = q.at; w->t = t; w->at.x += (q.at.x - w->at.x) * k; w->at.y += (q.at.y - w->at.y) * k; w->seen += (q.seen - w->seen) * k; if (w->seen > 0.02f && q.d != that) chip(*q.d, q.from, w->at, q.w, w->seen * in(4), false);
        }
        for (const Put &q : put) if (q.d == that) for (const Was &w : was) if (w.id == q.d->id && w.seen > 0.02f) chip(*q.d, q.from, w.at, q.w, w.seen, true);
        g_dots.clear();
    }
    void dotsOfRoom() // those who sit in it, as far as they show their country
    {
        const srroom::View &v = srroom::view(); if (!v.in) return;
        for (int i = 0; i < srroom::kSeats; ++i) if (const auto &s = v.seats[i]; s.used && i != v.me) for (const auto &p : srpeople::around()) if (p.nick == s.nick && !p.land.empty() && (p.room == srroom::id() || !p.room)) { Dot d; d.id = p.id; d.nick = s.nick; d.who = looks(s.nick, s.face); d.ping = i == v.keeper ? v.seats[v.me].ping : s.ping; dot(d, p.land); break; }
    }
    float aside(float x, float y, const std::string &words, float cap, float wide, float step, Color color) // in as many lines as it takes, from the left
    {
        std::string line; size_t at = 0;
        while (at <= words.size()) { size_t end = words.find(' ', at); if (end == std::string::npos) end = words.size(); const std::string word = words.substr(at, end - at), more = line.empty() ? word : line + " " + word; if (!line.empty() && srpaint::width(more, cap) > wide) { text(x, y, line, cap, color); y += step; line = word; } else line = more; at = end + 1; }
        if (!line.empty()) { text(x, y, line, cap, color); y += step; } return y;
    }
