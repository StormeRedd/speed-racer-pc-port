    // sr_lobby_menus.inl, a part of sr_lobby.cpp: the game's own menus in the look of the online ones. The game's menu goes on beneath and does all the work;
    // what it says (sr_lobby_place.inl) is drawn here, over it. A window it does not know is left as the game draws it.
#include "sr_lobby_cups.inl"
    enum Skin { KNone, KFlags, KTitle, KMain, KOne, KTwo, KClass, KCups, KOptions, KSettings, KAudio, KGame, KFilms, KLearn, KLessons, KTracks, KRoutes, KCars, KSure, KLoad, KPause, KStart };
    struct Theme { Color v0, v1, vl, gl; srglobe::Dress dress; };
    Theme theme(float turn, float sat, float val, Color v0, Color v1, Color vl, Color gl) { Theme t{v0, v1, vl, gl, {}}; t.dress.turn = turn; t.dress.sat = sat; t.dress.val = val; t.dress.v0 = v0; t.dress.v1 = v1; t.dress.vl = vl; t.dress.gl = gl; return t; }
    const Theme kThRed = theme(82, 1.05f, 1.0f, {150, 14, 26, 255}, {240, 44, 50, 255}, {255, 226, 220, 255}, {255, 70, 60, 255}), kThBlue = theme(-66, 1.0f, 1.08f, {12, 74, 190, 255}, {40, 164, 255, 255}, {222, 244, 255, 255}, {50, 150, 255, 255}),
        kThGreen = theme(-178, 0.95f, 0.9f, {44, 112, 16, 255}, {150, 206, 30, 255}, {240, 255, 206, 255}, {150, 230, 40, 255}), kThOrange = theme(112, 1.0f, 1.0f, {190, 66, 4, 255}, {255, 148, 28, 255}, {255, 240, 214, 255}, {255, 140, 30, 255}), kThTeal = theme(-98, 1.0f, 0.95f, {4, 104, 118, 255}, {28, 204, 190, 255}, {214, 255, 248, 255}, {30, 220, 200, 255});
    const Theme *g_th = &kThRed;
    Color mixed(Color c, float base, float k) { const auto one = [&](unsigned char v) { return static_cast<unsigned char>(std::clamp(base + k * float(v), 0.0f, 255.0f)); }; return {one(c.r), one(c.g), one(c.b), c.a}; }
    Color faded(Color c, float a) { c.a = static_cast<unsigned char>(float(c.a) * std::clamp(a, 0.0f, 1.0f)); return c; }
    Color soft() { return mixed(g_th->v1, 180, 0.24f); }
    void backOf(const Theme &t, float dim_ = 1.0f, bool side = true) { g_th = &t; srglobe::Dress d = t.dress; d.dim = dim_; d.side = side; srglobe::dress(d); }
    void plank(float x, float y, float w, float h, bool on) { const Theme &t = *g_th; const float beat = 0.72f + 0.28f * float(std::sin(now() * 4.2)); srpaint::slat(x, y, w, h, on ? t.v0 : kD0, on ? t.v1 : mixed(t.v1, 40, 0.10f), on ? t.vl : mixed(t.v1, 84, 0.24f), on ? 3.0f : 2.0f, on ? faded(t.gl, 0.92f * beat) : kNone); }
    void arrows(float x, float y, float w, float h, bool on = true)
    {
        const Theme &t = *g_th; srpaint::slat(x, y, w, h, on ? t.v1 : kD1, on ? mixed(t.v1, 20, 1.15f) : kD1, t.vl, 3); const float e = h * 0.21f;
        for (int k = 0; k < 3; ++k) { const float X = x + 18 + 19.0f * float(k) + h * 0.19f - 10, lit = on ? 0.30f + 0.70f * std::max(0.0f, float(std::sin(now() * 6.0 - 1.1 * k))) : 0.3f, m = y + h / 2; const Color c{255, 255, 255, static_cast<unsigned char>(255 * lit)}; shape({{X - 9, m - e}, {X + 3, m - e}, {X + 17, m}, {X + 5, m}}, c); shape({{X + 5, m}, {X + 17, m}, {X + 3, m + e}, {X - 9, m + e}}, c); }
    }
    void bright(int n, int seed, float x0, float x1, float y0, float y1, Color c) // thin lights that fly past
    {
        for (int i = 0; i < n; ++i)
        {
            const auto dice = [&](int k) { const float v = float(std::sin(double(seed * 131 + i * 17 + k * 71) * 12.9898) * 43758.5453); return v - std::floor(v); };
            const float speed = 0.10f + 0.22f * dice(1), len = 90 + 270 * dice(2), y = y0 + (y1 - y0) * dice(3), p = float(std::fmod(now() * speed + dice(4), 1.0)), x = x0 - len + (x1 - x0 + 2 * len) * p, l = std::max(x0, x), r = std::min(x1, x + len); if (r <= l) continue;
            const Color a = faded(c, (0.45f + 0.4f * dice(5)) * std::min(1.0f, (r - l) / len + 0.1f)), b = faded(c, 0.0f); srpaint::shape({{l, y - 0.3f}, {(l + r) / 2, y - 1.4f}, {r, y - 0.3f}, {r, y + 0.3f}, {(l + r) / 2, y + 1.4f}, {l, y + 0.3f}}, a, b, 0.0f, 1.2f);
        }
    }
    void ground(float y0, float from = -9999.0f, float k = 1.0f) // the shining floor; from: only right of the dark side
    {
        const float l = leftEdge() - 2, r = rightEdge() + 2, low = 1082 - topEdge(); const Theme &t = *g_th; const Color up = faded(mixed(t.v0, 0, 0.35f), 0.80f * k), end{4, 4, 10, static_cast<unsigned char>(236 * k)}; const float a = from > -9000 ? edge(y0) : l, b = from > -9000 ? edge(low) : l;
        srpaint::ramp({a, y0}, {r, y0}, {r, low}, {b, low}, up, end); srpaint::shape({{a, y0 - 1.4f}, {r, y0 - 1.4f}, {r, y0 + 1.4f}, {a, y0 + 1.4f}}, faded(t.vl, 0.55f), kNone, 0, 1.0f);
    }
    void ringLight(float x, float y, float rx, float ry)
    {
        const Theme &t = *g_th; srpaint::glow(x, y, rx * 1.35f, ry * 1.9f, faded(t.v1, 0.40f)); P p[72], q[72]; for (int i = 0; i < 72; ++i) { const float a = 6.2831853f * float(i) / 72.0f; p[i] = {x + rx * std::cos(a), y + ry * std::sin(a)}; q[i] = {x + rx * 0.86f * std::cos(a), y + ry * 0.84f * std::sin(a)}; }
        srpaint::shape(p, 72, faded(t.v1, 0.18f), faded(t.v1, 0.18f), t.vl, 3); srpaint::shape(q, 72, kNone, kNone, faded(t.v1, 0.8f), 1.6f);
    }
    void named(const std::string &t, const std::string &sub, float most = 900) { const Slide s(-240, 0, in(0)); logo(56, 20, 170); fitted(262, 52, t, 44, most - 262, kWhite, Slanted, 'l', true); if (!sub.empty()) fitted(246, 116, sub, 17.5f, most - 246, soft(), Plain, 'l', true); }
    void keysOf(const std::string &back, const std::string &ok, float y = 1002) { const Slide s(0, 110, in(7)); float x = 56; if (!back.empty()) x += button(x, y, back, Back) + 34; if (!ok.empty()) button(x, y, ok, Ok); }
    void keysOf(float y = 1002) { keysOf(T("Voltar"), T("Confirmar"), y); }
    float plankWide(float y, float h, bool on) { return edge(y + h) - X0 - 34 - (on ? h * 0.38f + 44 : 0.0f); }
    bool lockedAt(const std::string &facts, int n) { return n >= 0 && n < int(facts.size()) && facts[size_t(n)] == '0'; }
    std::vector<std::string> split(const std::string &t, char by = ',') { std::vector<std::string> o; size_t at = 0; while (at <= t.size()) { size_t e = t.find(by, at); if (e == std::string::npos) e = t.size(); o.push_back(t.substr(at, e - at)); at = e + 1; } return o; }
    float ease(float &v, float to, float speed) { const float k = std::clamp(GetFrameTime(), 0.0f, 0.1f); v += (to - v) * (1.0f - std::exp(-k * speed)); return v; }
    // The lines of a menu at the left; first: the uppermost one that is seen.
    struct Line { std::string words, sub; bool locked = false; };
    void linesOf(const std::vector<Line> &all, int on, float y0, float h, float step, int most, const std::function<void(int, float, float, float, bool)> &mark)
    {
        static const void *whose = nullptr; static float first = 0.0f; static size_t many = 0; const int n = int(all.size()); int want = std::clamp(on - most / 2, 0, std::max(0, n - most)); if (whose != g_th || many != all.size()) { whose = g_th; many = all.size(); first = float(want); } ease(first, float(want), 12.0f); if (std::abs(first - float(want)) < 0.01f) first = float(want);
        for (int k = 0; k < n; ++k)
        {
            const float at = float(k) - first; if (at < -0.99f || at > float(most) - 0.01f) continue; const float seen = std::clamp(1.0f + at, 0.0f, 1.0f) * std::clamp(float(most) - at, 0.0f, 1.0f), y = y0 + step * at; const bool this1 = k == on; const Slide s(-420, 0, in(1 + std::min(5, std::max(0, int(at))))); push(0, 0, seen);
            const float w = plankWide(y, h, this1), d = h * 0.38f; plank(X0, y, w, h, this1); const Line &l = all[size_t(k)]; mark(k, X0, y, w, this1); const float x = X0 + h * 0.38f + (h > 120 ? 134.0f : 86.0f), cap = std::min(31.0f, h * 0.27f), room = w + d - (x - X0) - 40 - (l.locked ? 50.0f : 0.0f); const Color c = l.locked ? Color{150, 152, 170, 255} : kWhite;
            if (l.sub.empty()) fitted(x, y + h / 2 - cap / 2, l.words, cap, room, c); else { fitted(x, y + h * 0.25f, l.words, cap, room, c); fitted(x - cap * 0.42f, y + h * 0.63f, l.sub, std::max(15.0f, h * 0.125f), room, this1 ? g_th->vl : soft()); }
            if (l.locked) lock(X0 + w + d * 0.5f - 46, y + h / 2 - 17, 34); if (this1) arrows(X0 + w + 14, y, 66, h, !l.locked);
            pop();
        }
        if (n > most) { const float x = X0 + 6, high = step * float(most) - (step - h), a = high * float(most) / float(n), y = y0 + (high - a) * first / float(std::max(1, n - most)); push(0, 0, in(5)); box(x - 26, y0, 6, high, {40, 40, 62, 255}, kNone, 0, 3); box(x - 26, y, 6, a, g_th->v1, kNone, 0, 3); pop(); }
    }

    // --- the flags
    void flagsMenu(const Place &p)
    {
        static const struct { const char *code, *name; int sheet; } kFlag[] = {{"us", "English", 0}, {"fc", "Fran\u00E7ais", 1}, {"nl", "Nederlands", 2}, {"de", "Deutsch", 3}, {"it", "Italiano", 4}, {"pr", "Portugu\u00EAs", 5}, {"su", "Espa\u00F1ol", 6}};
        int on = 5; for (int i = 0; i < 7; ++i) if (p.flag == kFlag[i].code) on = i;
        static float at = -1.0f; if (at < 0) at = float(on); { float d = std::remainder(float(on) - at, 7.0f), z = 0.0f; ease(z, d, 11.0f); at += z; at = std::fmod(at + 7.0f, 7.0f); }
        backOf(kThRed, 0.52f, false); srglobe::Look l; l.x = 1360; l.y = 470; l.r = 300; srglobe::want(l); srglobe::draw({});
        ground(820); bright(14, 4, leftEdge(), rightEdge(), 330, 800, {255, 170, 150, 200});
        {
            // The band above, slanted; its rays go round slowly.
            const float a = leftEdge() - 4, b = rightEdge() + 4, top = topEdge() - 4; const auto low = [](float x, float d) { return P{x, 250.0f - 0.075f * x + d}; }; const Slide s(0, -260, in(0));
            srpaint::shape({{a, top - 300}, {b, top - 300}, low(b, 0), low(a, 0)}, {17, 14, 34, 255}); 
            for (int i = 0; i < 26; ++i) { const float g0 = 6.2831853f * (float(i) + 0.02f * float(std::sin(now() * 0.3))) / 26.0f, g1 = g0 + 0.115f; if (std::sin(g0 + 0.06f) < 0.08f) continue; const P o{960, -140}; const auto hit_ = [&](float g) { const float dx = std::cos(g), dy = std::sin(g), k = (250.0f - 0.075f * o.x - o.y) / (dy + 0.075f * dx); const float m = dy + 0.075f * dx <= 0.02f ? 4000.0f : std::min(4000.0f, k); return P{o.x + dx * m, o.y + dy * m}; }; const P u = hit_(g0), v = hit_(g1); srpaint::shape({o, u, v}, {39, 22, 50, 255}); }
            srpaint::glow(960, topEdge() + 40, 900, 190, {110, 12, 32, 150});
            srpaint::shape({low(a, -4), low(b, -4), low(b, 30), low(a, 30)}, faded(kThRed.gl, 0.55f), kNone, 0, 14); srpaint::shape({low(a, 0), low(b, 0), low(b, 11), low(a, 11)}, kPure); srpaint::shape({low(a, 16), low(b, 16), low(b, 22), low(a, 22)}, kThRed.v1); srpaint::shape({low(a, 26), low(b, 26), low(b, 28.6f), low(a, 28.6f)}, kThRed.vl);
            logo(70, 14, 196); fitted(960, 56, T("ESCOLHA O IDIOMA"), 46, 1000, kWhite, Slanted, 'c', true); fitted(960, 124, T("O jogo inteiro muda junto: menus, corrida e online"), 17.5f, 1100, soft(), Plain, 'c', true);
        }
        ringLight(960, 858, 360, 46);
        // Seven of them, in a circle: the chosen one in the middle, the others smaller to both sides.
        static const float X[] = {0, 420, 614, 764, 900}, W[] = {520, 270, 212, 166, 90}, K[] = {0, 0.36f, 0.6f, 0.8f, 0.9f}, L[] = {1, 0.94f, 0.82f, 0.72f, 0.4f}; const auto on_ = [](const float *t, float d) { const int i = std::clamp(int(d), 0, 3); const float k = d - float(i); return t[i] + (t[i + 1] - t[i]) * k; };
        std::array<int, 7> order; for (int i = 0; i < 7; ++i) order[size_t(i)] = i; const auto far_ = [&](int i) { return std::remainder(float(i) - at, 7.0f); }; std::sort(order.begin(), order.end(), [&](int a, int b) { return std::abs(far_(a)) > std::abs(far_(b)); });
        for (const int i : order)
        {
            const float d = far_(i), a = std::abs(d), e = d < 0 ? -1.0f : 1.0f, x = 960 + e * on_(X, a), w = on_(W, a), seen = std::clamp((3.62f - a) / 0.3f, 0.0f, 1.0f), y = 560 - 14 * std::max(0.0f, 1.0f - a); push(0, 0, seen * in(2 + int(a)), 0.86f + 0.14f * in(2 + int(a)), x, y);
            const float near_ = std::max(0.0f, 1.0f - a); srpaint::flag(kFlag[i].sheet, x, y, w, -e * on_(K, a), on_(L, a), near_ > 0.5f ? kPure : Color{214, 206, 220, 255}, 2.6f + 2.6f * near_, near_ > 0.02f ? Color{255, 214, 90, static_cast<unsigned char>(230 * near_)} : kNone);
            if (near_ < 0.6f) text(x, y + w * 0.36f + 24, kFlag[i].name, a < 1.5f ? 18.0f : 15.0f, faded({236, 226, 232, 255}, 1.0f - near_ / 0.6f), Plain, 'c', true); pop();
        }
        { const Slide s(0, 60, in(4)); for (const float e : {-1.0f, 1.0f}) { const float x = 960 + e * 884, m = 3.0f * float(std::sin(now() * 6.0)); srpaint::slat(x - 34, 530, 60, 60, g_th->v0, g_th->v1, g_th->vl, 2.4f); chevron(x + (e < 0 ? 12.0f : -6.0f) + e * m, 560, 12, kPure, e < 0); }
          srpaint::slat(710, 812, 470, 86, g_th->v0, g_th->v1, g_th->vl, 3, faded(g_th->gl, 0.8f)); const float t = chosen(0.2); push(0, 0, t); std::string name = kFlag[on].name; for (size_t i = 0; i + 1 < name.size(); ++i) if (static_cast<unsigned char>(name[i]) == 0xC3 && static_cast<unsigned char>(name[i + 1]) >= 0xA0) name[i + 1] = char(name[i + 1] - 32); fitted(961, 836, name, 38, 430, kWhite, Slanted, 'c', true); pop(); }
        keysOf(std::string(), T("Confirmar"));
    }

    // --- the opening
    float glyph(float x, float y, Key k, float h) // what to press, big; gives back its width
    {
        const std::string kind = device(); if (kind == "teclado") { const std::string n = keyName(srcfg::get().keys[srcfg::Cross]); const float w = keyWide(n, h); keycap(x, y, w, h, n); return w; }
        roundkey(x + h / 2, y + h / 2, h / 2, kind == "xbox", k); return h;
    }
    void titleMenu(const Place &p, bool ready_)
    {
        backOf(kThRed); srglobe::Look l; l.x = 1470; l.y = 420; l.r = 300; srglobe::want(l); srglobe::draw({}); bright(16, 2, edge(500) + 60, rightEdge(), 120, 840, {255, 190, 170, 200}); ground(872, 0);
        srglobe::side(); const float a = in(1), b = in(2), t = float(std::sin(now() * 1.7)); ringLight(1560, 962, 440, 58);
        srpaint::glow(1560, 640, 520, 430, {255, 70, 50, 84}); srpaint::stand(72, 1570 + 300 * (1 - b), 992, 760, false, b, 0.20f); srpaint::glow(1070, 560, 300, 520, {60, 120, 255, 90}); srpaint::stand(0, 1070 + 160 * (1 - a), 1006 + 1.5f * t, 402, false, a, 0.16f);
        { const float s = in(0), beat = 1.0f + 0.006f * float(std::sin(now() * 2.1)); push(-300 * (1 - s), 0, s, beat, 415, 390); logo(70, 96, 690); pop(); }
        const Slide s(0, 160, in(3)); const float x = 330, y = 906, w = 840, h = 96; plank(x, y, w, h, true); arrows(x + w + 14, y, 72, h);
        if (ready_)
        {
            const std::string t1 = T("Pressione"), t2 = T("para iniciar"); float cap = 31; const auto wide = [&](float c) { return srpaint::width(t1, c) + srpaint::width(t2, c) + 44 + (std::string(device()) == "teclado" ? keyWide(keyName(srcfg::get().keys[srcfg::Cross]), 52) : 56.0f); }; while (cap > 14 && wide(cap) > w - 60) cap -= 0.5f;
            float X = x + 20 + (w - wide(cap)) / 2; X += text(X, y + 48 - cap / 2, t1, cap) + 22; X += glyph(X, y + 22, Ok, 52) + 22; text(X, y + 48 - cap / 2, t2, cap);
        }
        else
        {
            const std::string say = p.notice == "SystemSaving" ? T("Guardando o seu jogo...") : T("Carregando..."); const float n = srpaint::width(say, 29), X = x + 20 + (w - n) / 2; text(X + 24, y + 34, say, 29);
            for (int i = 0; i < 12; ++i) { const float on = float(std::fmod(now() * 1.1 - i / 12.0 + 4.0, 1.0)), g = 6.28318f * float(i) / 12.0f; disc(X - 26 + 18 * std::cos(g), y + 48 + 18 * std::sin(g), 3.4f, {255, 255, 255, static_cast<unsigned char>(40 + 215 * (1.0f - on) * (1.0f - on))}); }
        }
    }

    // --- the main menu
    void mainMenu(const Place &p)
    {
        const bool online = p.item == 8; static float gone = 0.0f; ease(gone, online ? 1.0f : 0.0f, 9.0f);
        backOf(kThRed); srglobe::Look l; l.x = 1420; l.y = 452; l.r = 276; if (online) { constexpr Color fire{255, 140, 31, 255}, gold{255, 219, 77, 255}, rose{255, 102, 191, 255}, sky{89, 191, 255, 255}; static const srglobe::Runner cars[] = {{-158, 0.5f, 18, 0.72f, -24, sky}, {-118, 0.42f, 2, 0.92f, -13, fire}, {-76, 0.45f, 0, 1.05f, -4, gold}, {-36, 0.55f, 19, 0.84f, 12, rose}}; l.x = 1415; l.y = 475; l.r = 303; l.lit = 46; l.count = 4; for (int i = 0; i < 4; ++i) l.cars[i] = cars[i]; }
        srglobe::want(l); std::vector<srglobe::Road> roads; if (gone > 0.02f) { static const float at[][4] = {{-80.2f, 25.8f, -46.6f, -23.5f}, {-9.1f, 38.7f, -46.6f, -23.5f}, {55.3f, 25.2f, -9.1f, 38.7f}, {139.7f, 35.7f, 55.3f, 25.2f}, {151.2f, -33.9f, 139.7f, 35.7f}, {18.4f, -33.9f, -46.6f, -23.5f}, {37.6f, 55.7f, 116.4f, 39.9f}, {-99.1f, 19.4f, 151.2f, -33.9f}}; for (int i = 0; i < 8; ++i) roads.push_back({at[i][0], at[i][1], at[i][2], at[i][3], 16.0f, 0.42f, 0.13f * float(i), gone}); }
        srglobe::draw(roads); bright(14, 6, edge(500) + 60, rightEdge(), 120, 820, {255, 190, 170, 200}); if (gone < 0.98f) { push(0, 0, 1 - gone); ground(842, 0); pop(); srglobe::side(); }
        if (gone < 0.98f)
        {
            const float a = in(1) * (1 - gone), b = in(2) * (1 - gone), t = float(std::sin(now() * 1.7)); push(260 * gone, 0, 1 - gone); ringLight(1500, 874, 390, 50); srpaint::glow(1540, 700, 460, 300, {255, 70, 50, 74}); srpaint::stand(32, 1540 + 260 * (1 - b), 908, 640, false, b, 0.18f); srpaint::glow(1140, 540, 260, 460, {60, 120, 255, 90}); srpaint::stand(0, 1140 + 140 * (1 - a), 912 + 1.5f * t, 352, false, a, 0.16f); pop();
        }
        { const Slide s(-240, 0, in(0)); logo(66, 16, 300); } corner(T("MENU PRINCIPAL"), T("Escolha como voc\u00EA quer correr"));
        struct Row { int item; const char *words, *sub; }; static const Row rows[] = {{1, "Um jogador", "Campeonato, uma corrida ou contra o rel\u00F3gio"}, {2, "V\u00E1rios jogadores", "Duas pessoas na mesma tela"}, {8, "Online", "Corra com gente do mundo todo"}, {3, "Op\u00E7\u00F5es", "Som, jogo, c\u00F3digos e filmes"}, {5, "Tutorial", "Aprenda a correr e a usar o turbo"}};
        int on = -1; float y = 348; constexpr float h = 112;
        for (int k = 0; k < 5; ++k, y += 124)
        {
            const Slide s(-420, 0, in(1 + k)); const bool this1 = rows[k].item == p.item, shut = k == 1 && p.facts == "0"; if (this1) on = k; const float w = plankWide(y, h, this1), cx = X0 + 88, cy = y + h / 2; plank(X0, y, w, h, this1);
            switch (k) { case 0: icon(IMan, cx, cy, 36, kWhite); break; case 1: icon(IPair, cx, cy, 36, this1 ? kWhite : Color{150, 220, 60, 255}); break; case 2: globe(cx, cy, 30, this1 ? kWhite : Color{190, 130, 255, 255}, 3.4f); break; case 3: srpaint::emblem(srpaint::Box, cx, cy, 34, this1 ? kWhite : Color{255, 160, 50, 255}); break; default: srpaint::emblem(srpaint::Cones, cx, cy, 36, kPure); }
            const float room = w - 170; fitted(X0 + 160, y + 28, T(rows[k].words), 31, room, shut ? Color{150, 152, 170, 255} : kWhite); fitted(X0 + 148, y + 75, shut ? T("Ligue o segundo controle para abrir") : T(rows[k].sub), 15, room + 6, this1 ? g_th->vl : soft()); if (this1) arrows(X0 + w + 14, y, 66, h);
        }
        keysOf(std::string(), T("Confirmar"), 988); if (on < 0) return;
        const Slide low(0, 160, in(6)); const float x = card(918, 128, g_th->v1), t = chosen(0.22); push(30 * (1.0f - t), 0, t); const float cx = x + 34, cy = 982; const float room = g_nick.empty() ? 740.0f : 446.0f;
        const auto say = [&](const char *a, const char *b) { fitted(x + 86, 952, T(a), 25, room, kWhite); fitted(x + 86, 996, T(b), 16, room, soft()); };
        switch (on) { case 0: icon(IMan, cx, cy, 38, kWhite); say("Um jogador", "Voc\u00EA contra os outros pilotos"); break; case 1: icon(IPair, cx, cy, 38, {150, 220, 60, 255}); say("V\u00E1rios jogadores", "Um contra o outro, no mesmo computador"); break; case 2: globe(cx, cy, 34, {190, 130, 255, 255}, 3.6f); say("Online", "Corra contra at\u00E9 7 pessoas"); break; case 3: srpaint::emblem(srpaint::Box, cx, cy, 36, {255, 160, 50, 255}); say("Op\u00E7\u00F5es", "Imagem, clima e controles ficam no F1"); break; default: srpaint::emblem(srpaint::Cones, cx, cy, 38, kPure); say("Tutorial", "Li\u00E7\u00F5es curtas, uma de cada vez"); }
        pop(); if (!g_nick.empty()) { box(1596, 940, 2, 84, kFine); visage(myLooks(), 1616, 946, 72); fitted(1702, 972, g_nick, 18, 146, kWhite, Slanted); }
    }

    // --- one player: three windows
    void oneMenu(const Place &p)
    {
        const int on = std::clamp(p.item, 1, 3) - 1; backOf(kThBlue, 0.50f, false); srglobe::Look l; l.x = 1330; l.y = 480; l.r = 320; srglobe::want(l); srglobe::draw({}); bright(22, 9, leftEdge(), rightEdge(), 60, 1000, {150, 215, 255, 190}); named(T("UM JOGADOR"), T("Voc\u00EA contra os outros pilotos"), 1500);
        static float big_[3] = {1, 0, 0}; constexpr float y = 196, h = 720, sl = 0.17f, d = h * sl; float x = 40; const Theme &t = *g_th;
        static const struct { const char *name, *a, *b; int track; } what[] = {{"Campeonato", "V\u00E1rias corridas seguidas:", "quem somar mais \u00E9 o campe\u00E3o", 1}, {"Uma corrida", "Escolha a pista e o piloto", "e corra uma vez", 4}, {"Tomada de tempo", "S\u00F3 voc\u00EA e o rel\u00F3gio:", "bata o seu recorde", 5}};
        for (int k = 0; k < 3; ++k) ease(big_[k], k == on ? 1.0f : 0.0f, 12.0f);
        for (int k = 0; k < 3; ++k)
        {
            const float q = big_[k], w = 500 + 160 * q, m = x + w / 2 + d * 0.40f, in_ = in(1 + k); const bool this1 = k == on; push(0, 240 * (1 - in_), in_);
            if (q > 0.02f) srpaint::shape({{x + d - 6, y - 6}, {x + w + d + 6, y - 6}, {x + w + 6, y + h + 6}, {x - 6, y + h + 6}}, faded(t.gl, 0.94f * q * (0.8f + 0.2f * float(std::sin(now() * 4.2)))), kNone, 0, 34); else srpaint::shape({{x + d + 6, y + 10}, {x + w + d + 6, y + 10}, {x + w + 6, y + h + 10}, {x + 6, y + h + 10}}, {0, 0, 0, 150}, kNone, 0, 14);
            const auto lit = [&](float a, float b) { return static_cast<unsigned char>(a + (b - a) * q); }; srpaint::window(what[k].track, x, y, w, h, sl, {lit(104, 255), lit(134, 255), lit(172, 255), 255}, mixed(t.v0, 0, 0.24f + 0.34f * q)); srpaint::shape({{x + d, y}, {x + w + d, y}, {x + w, y + h}, {x, y + h}}, kNone, this1 ? t.vl : mixed(t.v1, 84, 0.24f), 2 + 2 * q);
            const float go = float(std::sin(now() * 1.9 + k)) * 5 * q, big1 = 0.86f + 0.14f * q;
            if (k == 0) { srpaint::emblem(srpaint::Laurel, m + 20, y + 200, 128 * big1, kPure); srpaint::stand(32, m - 10 + go, y + 562, 600 * big1, false, 0.80f + 0.20f * q); }
            else if (k == 1) { srpaint::emblem(srpaint::Flags, m + 30, y + 160, 96 * big1, kPure); srpaint::stand(51, m + 84 - go, y + 446, 290 * big1, false, 0.80f + 0.20f * q); srpaint::stand(34, m - 36 + go, y + 548, 420 * big1, false, 0.80f + 0.20f * q); }
            else { srpaint::stand(32, m - 78 + go, y + 520, 330 * big1, false, 0.28f); srpaint::stand(32, m + 6 + go, y + 566, 400 * big1, false, 0.80f + 0.20f * q); srpaint::emblem(srpaint::Watch, m + 30, y + 214, 104 * big1, kPure); }
            const auto say = [&](float yy, const std::string &words, float cap, Letters kind, Color c) { fitted(x + w / 2 + (y + h - yy) * sl, yy, words, cap, w - 60, c, kind, 'c', true); };
            std::string name = T(what[k].name); say(y + h - 128, name, 30 + 10 * q, Slanted, kWhite); say(y + h - 72, T(what[k].a), 17, Plain, this1 ? t.vl : soft()); say(y + h - 44, T(what[k].b), 17, Plain, this1 ? t.vl : soft());
            if (this1) { const std::string e = T("ENTRAR"); const float n = std::max(150.0f, srpaint::width(e, 19, Slanted) + 60); push(0, 0, chosen(0.25)); srpaint::slat(x + w / 2 - n / 2, y + h - 14, n, 46, t.v0, t.v1, t.vl, 2.6f); text(x + w / 2 + 8, y + h - 1, e, 19, kWhite, Slanted, 'c'); pop(); }
            pop(); x += w + 22;
        }
        keysOf(); { const Slide s(0, 110, in(7)); fitted(1862, 1016, on == 0 ? T("A categoria e o campeonato v\u00EAm na pr\u00F3xima tela") : T("A pista e o piloto v\u00EAm na pr\u00F3xima tela"), 16, 1000, soft(), Plain, 'r', true); }
    }

    // --- two players: one against the other
    void twoMenu(const Place &p)
    {
        const int on = std::clamp(p.item, 1, 2) - 1; backOf(kThGreen); srglobe::Look l; l.x = 1430; l.y = 478; l.r = 276; srglobe::want(l); { srglobe::Dress a = kThRed.dress, b = kThBlue.dress; a.dim = 0.80f; b.dim = 0.84f; srglobe::halves(a, b, 1130, 980); }
        const float top = topEdge() - 4, low = 1084 - topEdge(), el = leftEdge(), er = rightEdge(); const auto at = [](float y) { return 1130.0f - 0.38f * y; };
        bright(12, 3, el, 700, 200, 760, {255, 180, 160, 200}); bright(12, 5, 1100, er, 200, 760, {150, 215, 255, 200});
        srpaint::ramp({el - 2, 800}, {er + 2, 800}, {er + 2, low}, {el - 2, low}, {10, 10, 24, 150}, {4, 4, 10, 240}); srpaint::shape({{el - 2, 798.6f}, {er + 2, 798.6f}, {er + 2, 801.4f}, {el - 2, 801.4f}}, {240, 244, 255, 120}, kNone, 0, 1);
        const auto stripe = [&](float a, float b, Color c, float soft_ = 0) { srpaint::shape({{at(top) + a, top}, {at(top) + b, top}, {at(low) + b, low}, {at(low) + a, low}}, c, kNone, 0, soft_); }; stripe(-22, 34, {255, 255, 200, 110}, 20); stripe(-6, 10, kPure); stripe(-18, -12, {240, 44, 50, 255}); stripe(16, 22, {40, 164, 255, 255});
        const float a = in(1), b = in(2), t = float(std::sin(now() * 1.7)), go = 5 * float(std::sin(now() * 2.3));
        srpaint::glow(560, 700, 420, 250, {255, 70, 50, 84}); srpaint::stand(32, 560 - 300 * (1 - b) + go, 846, 560, true, b, 0.18f); srpaint::glow(246, 540, 230, 430, {255, 90, 60, 84}); srpaint::stand(0, 246 - 200 * (1 - a), 854 + 1.4f * t, 322, false, a, 0.16f);
        srpaint::glow(1400, 700, 420, 250, {60, 150, 255, 84}); srpaint::stand(51, 1400 + 300 * (1 - b) - go, 846, 560, false, b, 0.18f); srpaint::glow(1716, 540, 230, 430, {60, 150, 255, 84}); srpaint::stand(19, 1716 + 200 * (1 - a), 854 - 1.4f * t, 212, false, a, 0.16f);
        named(T("V\u00C1RIOS JOGADORES"), T("Duas pessoas no mesmo computador"), 1080);
        const auto who = [&](float x, int n, const char *name, const Theme &c, float s) { push(s < 1 ? (n == 1 ? -200.0f : 200.0f) * (1 - s) : 0, 0, s); srpaint::slat(x, 226, 350, 78, c.v0, c.v1, kPure, 2.4f); text(x + 34, 248, "P" + number(n), 34, kWhite, Slanted, 'l', true); fitted(x + 128, 244, name, 20, 226, kWhite, Slanted); fitted(x + 120, 274, T("Teclado ou controle"), 14.5f, 224, {244, 240, 250, 255}); pop(); };
        who(392, 1, "SPEED RACER", kThRed, in(3)); who(1240, 2, "TRIXIE", kThBlue, in(3));
        { const float s = in(4), turn = float(now() * 0.25); P r[24]; for (int i = 0; i < 24; ++i) { const float q = (i % 2 ? 150.0f : 106.0f), g = 6.2831853f * float(i) / 24.0f + turn; r[i] = {954 + q * std::cos(g), 452 + q * std::sin(g)}; } push(0, 0, s, 1.6f - 0.6f * s, 954, 452); srpaint::shape(r, 24, {255, 214, 60, 255}, {255, 180, 40, 255}, kPure, 4); disc(954, 452, 98, {18, 14, 34, 255}, kPure, 4); text(954, 416, "VS", 74, kWhite, Slanted, 'c', true); pop(); }
        static const struct { const char *name, *sub; } what[] = {{"Campeonato", "V\u00E1rias corridas, os pontos somam"}, {"Uma corrida", "Escolha a pista e corra uma vez"}};
        for (int k = 0; k < 2; ++k) { const Slide s(0, 160, in(4 + k)); constexpr float w = 560, h = 100, y = 870; const float x = 370 + float(k) * (w + 44); plank(x, y, w, h, k == on); if (k == 0) icon(ICup, x + 86, y + h / 2, 34, kWhite); else srpaint::emblem(srpaint::Flags, x + 86, y + h / 2, 36, kWhite); fitted(x + 150, y + 24, T(what[k].name), 28, w - 170, kWhite); fitted(x + 138, y + 66, T(what[k].sub), 15, w - 150, k == on ? g_th->vl : soft()); }
        keysOf(); { const Slide s(0, 110, in(7)); fitted(1862, 1016, T("A tela divide em duas na corrida"), 16, 1000, {230, 240, 255, 255}, Plain, 'r', true); }
    }

    // --- the class of speed: a big dial
    void classMenu(const Place &p)
    {
        const int on = std::clamp(p.item, 1, 4) - 1; backOf(kThGreen, 0.60f); srglobe::Look l; l.x = 1400; l.y = 520; l.r = 330; srglobe::want(l); srglobe::draw({}); bright(20, 19, edge(500) + 60, rightEdge(), 60, 1000, {220, 255, 130, 200}); srglobe::side(); named(T("CATEGORIA"), T("A velocidade da corrida"));
        static float needle = 0.0f; ease(needle, float(on) + 1.0f, 6.0f); const float cx = 1400, cy = 545, R = 330, a0 = 150, a1 = 390, shake = 0.004f * float(std::sin(now() * 23.0)) * needle; const Theme &t = *g_th;
        {
            const float s = in(1); push(0, 0, s, 0.8f + 0.2f * s, cx, cy); srpaint::glow(cx, cy, R * 1.5f, R * 1.5f, faded(t.gl, 0.34f)); disc(cx, cy, R + 34, {10, 16, 12, 255}, mixed(t.v1, 84, 0.24f), 3);
            for (int k = 0; k < 40; ++k)
            {
                const float a = (a0 + (a1 - a0) * (float(k) + 0.5f) / 40) , lit = std::clamp((needle / 4.0f + shake) * 40 - float(k), 0.0f, 1.0f), f = std::clamp((float(k) - 14) / 24, 0.0f, 1.0f), r0 = R - 74 - float(k) * 0.7f; const auto one = [&](float c, float d, float e) { return static_cast<unsigned char>(e + (c * (1 - f) + d * f - e) * lit); }; const Color c{one(t.v1.r, 255, 44), one(t.v1.g, 70, 56), one(t.v1.b, 40, 40), 255};
                const auto on_ = [&](float g, float q) { const float v = g * 0.0174533f; return P{cx + q * std::cos(v), cy + q * std::sin(v)}; }; srpaint::shape({on_(a - 2.3f, R), on_(a + 2.3f, R), on_(a + 2.3f, r0), on_(a - 2.3f, r0)}, c);
            }
            for (int k = 0; k < 4; ++k) { const float a = (a0 + (a1 - a0) * (float(k) + 0.5f) / 4) * 0.0174533f; text(cx + (R - 128) * std::cos(a), cy + (R - 128) * std::sin(a) - 15, number(k + 1), 30, k == on ? kWhite : Color{130, 150, 120, 255}, Slanted, 'c'); }
            const float a = (a0 + (a1 - a0) * (needle / 4.0f + shake)) * 0.0174533f, c = std::cos(a), s_ = std::sin(a); srpaint::shape({{cx - s_ * 13, cy + c * 13}, {cx + c * (R - 60), cy + s_ * (R - 60)}, {cx + s_ * 13, cy - c * 13}, {cx - c * 26, cy - s_ * 26}}, {255, 70, 50, 255}); disc(cx, cy, 30, {240, 244, 236, 255}, {255, 70, 50, 255}, 5); const float q = chosen(0.2); push(0, 0, q, 1.3f - 0.3f * q, cx, cy + 106); text(cx, cy + 62, "0" + number(on + 1), 88, kWhite, Slanted, 'c', true); pop(); pop();
        }
        { static const int cars[] = {2, 19, 18, 0}; const float s = std::min(in(2), chosen(0.35)); srpaint::glow(1420, 900, 330, 130, faded(t.gl, 0.42f)); for (const int c : cars) if (c != cars[on]) srpaint::stand(32 + c, 0, 0, 10, false, 0.0f); srpaint::stand(32 + cars[on], 1420 + 380 * (1 - s), 972, 460, false, s); }
        static const struct { const char *name, *sub; } what[] = {{"Categoria 1", "Para come\u00E7ar: d\u00E1 tempo de fazer cada curva"}, {"Categoria 2", "Mais r\u00E1pida, os rivais apertam"}, {"Categoria 3", "Muito r\u00E1pida: use bem o turbo"}, {"Categoria 4 (espelho)", "A mais dif\u00EDcil, com as pistas espelhadas"}};
        std::vector<Line> lines; for (int k = 0; k < 4; ++k) lines.push_back({T(what[k].name), lockedAt(p.facts, k) ? T("Ven\u00E7a a categoria anterior para abrir") : T(what[k].sub), lockedAt(p.facts, k)});
        linesOf(lines, on, 220, 150, 168, 4, [&](int k, float x, float y, float w, bool this1) { text(x + 118, y + 42, number(k + 1), 66, this1 ? t.vl : t.v1, Slanted, 'c'); for (int j = 0; j < 4; ++j) { const float a = x + w - 130 + 28.0f * float(j), b = y + 122; srpaint::shape({{a, b}, {a + 22, b}, {a + 18, b + 12}, {a - 4, b + 12}}, j <= k ? (this1 ? t.vl : t.v1) : Color{60, 66, 72, 255}); } });
        keysOf();
    }

    // --- the championships of a class, with the races of the chosen one
    void cupsMenu(const Place &p)
    {
        const auto facts = split(p.facts); const int level = std::clamp(std::atoi(facts[0].c_str()), 1, 4) - 1; const auto &cups = kCups[level]; const int n = int(cups.size()), on = std::clamp(p.item, 1, n) - 1; const Theme &t = kThBlue; const std::string open = facts.size() > 2 ? facts[2] : std::string();
        backOf(kThBlue, 0.62f); srglobe::Look l; l.x = 1420; l.y = 520; l.r = 330; srglobe::want(l); srglobe::draw({}); bright(20, 23, edge(500) + 60, rightEdge(), 60, 1000, {150, 215, 255, 200}); srglobe::side(); named(T("CAMPEONATOS"), F("Categoria {0}", level + 1));
        std::vector<Line> lines; for (int k = 0; k < n; ++k) lines.push_back({T(cups[size_t(k)].name), lockedAt(open, k) ? std::string(T("Ven\u00E7a o campeonato anterior para abrir")) : F("{0} corridas", cups[size_t(k)].n), lockedAt(open, k)});
        const int most = std::min(n, 6); linesOf(lines, on, 210, 116, 128, most, [&](int k, float x, float y, float, bool this1) { text(x + 82, y + 38, number(k + 1), 42, this1 ? t.vl : t.v1, Slanted, 'c'); });
        const Cup &c = cups[size_t(on)]; const float h = std::min(196.0f, (720.0f - 14.0f * float(c.n - 1)) / float(c.n)), step = h + 14; static const char *const kLen[] = {"Curto", "M\u00E9dio", "Longo"};
        { const Slide s(240, 0, in(1)); emblem(srpaint::Laurel, 1800, 112, 62); fitted(1716, 78, T(c.name), 34, 640, kWhite, Slanted, 'r', true); fitted(1716, 128, level == 3 ? T("As pistas espelhadas") : T("As corridas, na ordem"), 16, 640, soft(), Plain, 'r', true); }
        for (int k = 0; k < c.n; ++k)
        {
            const float s = std::min(in(2 + k), since(g_selAt, 0.05 * k, 0.24)), y = 206 + step * float(k), w = 700, x = 1862 - w - h * 0.38f - (float(k) * 0.0f), X = std::max(edge(y + h) + 60, x) + 220 * (1 - s); const int track_ = c.races[k][0]; push(0, 0, s);
            srpaint::shape({{X + h * 0.38f + 5, y + 8}, {X + w + h * 0.38f + 5, y + 8}, {X + w + 5, y + h + 8}, {X + 5, y + h + 8}}, {0, 0, 0, 140}, kNone, 0, 12); srpaint::window(track_, X, y, w, h, 0.38f, {214, 222, 236, 255}, mixed(t.v0, 0, 0.30f)); srpaint::shape({{X + h * 0.38f, y}, {X + w + h * 0.38f, y}, {X + w, y + h}, {X, y + h}}, kNone, mixed(t.v1, 84, 0.5f), 2.4f);
            const float m = std::min(96.0f, h * 0.62f); track(track_, X + w - m - 26, y + h / 2 - m / 2, m); disc(X + h * 0.19f + 58, y + h / 2, 30, {10, 20, 46, 255}, t.vl, 3); text(X + h * 0.19f + 58, y + h / 2 - 14, number(k + 1), 28, kWhite, Slanted, 'c'); const float a = X + h * 0.19f + 112; fitted(a, y + h / 2 - 26, kTracks[track_], 26, w - m - 190, kWhite, Slanted, 'l', true); fitted(a - 12, y + h / 2 + 14, T(kLen[c.races[k][1]]), 17, w - m - 190, t.vl, Plain, 'l', true); pop();
        }
        keysOf();
    }

    // --- options: the workshop, with the drawing of the car
    void workshop()
    {
        backOf(kThOrange, 1.0f, false); g_th = &kThOrange; const float l = leftEdge() - 2, r = rightEdge() + 2, top = topEdge() - 2, low = 1082 - topEdge(); srpaint::shape({{l, top}, {r, top}, {r, low}, {l, low}}, {36, 17, 8, 255}); srpaint::glow(1400, 520, 1180, 980, {196, 88, 12, 190});
        const float go = float(std::fmod(now() * 8.0, 150.0)); for (float x = 15 + 30 * std::floor(edge(low) / 30) - go; x < r; x += 30) { const bool big1 = std::abs(std::remainder(x + go - 75, 150.0f)) < 1; srpaint::shape({{x - 0.7f, top}, {x + 0.7f, top}, {x + 0.7f, low}, {x - 0.7f, low}}, {255, 170, 70, static_cast<unsigned char>(big1 ? 96 : 40)}); } for (float y = 15 - 30 * std::ceil(-top / 30); y < low; y += 30) { const bool big1 = std::abs(std::remainder(y - 75, 150.0f)) < 1; const unsigned char a = big1 ? 96 : 40; srpaint::shape({{edge(low), y - 0.7f}, {r, y - 0.7f}, {r, y + 0.7f}, {edge(low), y + 0.7f}}, {255, 170, 70, a}); }
        { const float s = in(1); sheet(2, 940 + 200 * (1 - s), 202, 990, 660, s); }
        static const struct { float ax, ay, bx, by; const char *name; } tags[] = {{1209, 520, 1140, 206, "\u00C1udio"}, {1522, 417, 1440, 186, "Jogo"}, {1748, 477, 1712, 232, "V\u00EDdeo"}, {1626, 623, 1650, 836, "Controles"}};
        for (int k = 0; k < 4; ++k) { const auto &o = tags[k]; const float s = in(3 + k), beat = 0.5f + 0.5f * float(std::sin(now() * 3.0 + k)); push(0, 0, s); const float dx = o.bx - o.ax, dy = o.by - o.ay, n = std::sqrt(dx * dx + dy * dy); srpaint::shape({{o.ax - dy / n * 1.2f, o.ay + dx / n * 1.2f}, {o.bx - dy / n * 1.2f, o.by + dx / n * 1.2f}, {o.bx + dy / n * 1.2f, o.by - dx / n * 1.2f}, {o.ax + dy / n * 1.2f, o.ay - dx / n * 1.2f}}, {255, 220, 160, 255}); disc(o.ax, o.ay, 9 + 7 * beat, {255, 150, 40, static_cast<unsigned char>(90 * (1 - beat))}); disc(o.ax, o.ay, 8, {255, 150, 40, 255}, kPure, 2.4f); const std::string t = T(o.name); const float w = srpaint::width(t, 17) + 44; box(o.bx - w / 2, o.by - 20, w, 42, {30, 16, 10, 240}, g_th->v1, 2, 9); text(o.bx, o.by - 7, t, 17, kWhite, Plain, 'c'); pop(); }
        srglobe::side(); const Slide s(0, 160, in(6)); const float x = card(906, 124, g_th->v1, 960, 902) - 46; keycap(x + 50, 942, 70, 52, "F1"); fitted(x + 146, 942, T("Imagem, clima, controles e volumes"), 20, 730, kWhite); fitted(x + 146, 978, T("Aperte F1 a qualquer hora, at\u00E9 no meio da corrida"), 15.5f, 730, soft());
    }
    void optionsMenu(const Place &p)
    {
        workshop(); named(T("OP\u00C7\u00D5ES"), T("A oficina do jogo")); constexpr float h = 306; const Theme &t = *g_th;
        static const struct { const char *name, *a, *b; int sign; } what[] = {{"Configura\u00E7\u00F5es", "\u00C1udio e jogo", "", srpaint::Box}, {"C\u00F3digos", "Digite um c\u00F3digo", "e libere surpresas", srpaint::Codes}, {"Filmes", "Veja de novo as", "cenas do jogo", srpaint::Film}, {"Cr\u00E9ditos", "Quem fez", "o jogo", srpaint::Star}};
        for (int k = 0; k < 4; ++k) // one below the other, then beside
        {
            const float y = 212 + float(k % 2) * (h + 26), w = (edge(y + h) - X0 - 34 - 18) / 2, x = X0 + float(k / 2) * (w + 18), mid = x + w / 2 + h * 0.19f; const bool on = p.item == k + 1; const Slide s(-420, 0, in(1 + k)); plank(x, y, w, h, on); const float beat = on ? 1.0f + 0.03f * float(std::sin(now() * 4.0)) : 1.0f; emblem(what[k].sign, mid + 8, y + 106, 66 * beat, on ? kWhite : t.v1);
            const auto say = [&](float yy, const std::string &words, float cap, Color c) { fitted(x + w / 2 + (y + h - yy) * 0.38f - 8, yy, words, cap, w - 46, c, Plain, 'c'); }; say(y + 202, T(what[k].name), 25, kWhite); say(y + 242, T(what[k].a), 15, on ? t.vl : soft()); if (what[k].b[0]) say(y + 266, T(what[k].b), 15, on ? t.vl : soft());
        }
        keysOf(988);
    }
    void settingsMenu(const Place &p)
    {
        workshop(); named(T("CONFIGURA\u00C7\u00D5ES"), T("O que voc\u00EA quer ajustar?")); const int on = p.item == 3 ? 1 : 0;
        linesOf({{T("\u00C1udio"), T("Efeitos, m\u00FAsica e vozes")}, {T("Jogo"), T("Tela da corrida, vibra\u00E7\u00E3o e gravar sozinho")}}, on, 250, 170, 194, 2, [&](int k, float x, float y, float, bool this1) { const Color c = this1 ? kWhite : g_th->v1; if (k == 0) for (int j = 0; j < 5; ++j) { static const float high[] = {34, 66, 88, 54, 28}; const float z = high[j] * (this1 ? 0.72f + 0.28f * float(std::sin(now() * 7.0 + 1.9 * j)) : 0.85f), X = x + 88 + 17.0f * float(j); box(X, y + 85 - z / 2, 9, z, c, kNone, 0, 4.5f); } else emblem(srpaint::Box, x + 124, y + 82, 46, c); });
        keysOf(988);
    }
    void audioMenu(const Place &p)
    {
        workshop(); named(T("\u00C1UDIO"), T("Setas para os lados: mais ou menos volume")); const auto v = split(p.facts); static const char *const names_[] = {"Efeitos", "M\u00FAsica", "Vozes"}; const Theme &t = *g_th;
        for (int k = 0; k < 3; ++k)
        {
            const Slide s(-420, 0, in(1 + k)); constexpr float h = 160; const float y = 230 + 184.0f * float(k), w = edge(y + h) - X0 - 34; const bool on = p.item == k + 1; plank(X0, y, w, h, on); const int level = k < int(v.size()) ? std::clamp(std::atoi(v[size_t(k)].c_str()), 0, 7) : 0; fitted(X0 + 100, y + 30, T(names_[k]), 29, 340, kWhite); static float shown[3] = {}; ease(shown[k], float(level), 16.0f);
            for (int j = 0; j < 7; ++j) { const float high = 26 + 7.0f * float(j), x = X0 + 92 + 50.0f * float(j), b = y + h - 18, lit = std::clamp(shown[k] - float(j) , 0.0f, 1.0f); srpaint::shape({{x + high * 0.38f, b - high}, {x + 40 + high * 0.38f, b - high}, {x + 40, b}, {x, b}}, {58, 52, 66, 255}); if (lit > 0.02f) srpaint::shape({{x + high * 0.38f, b - high}, {x + 40 + high * 0.38f, b - high}, {x + 40, b}, {x, b}}, faded(on ? kPure : t.v1, lit)); }
            const float x = X0 + w - 116; if (on) { const float m = 3.0f * float(std::sin(now() * 6.0)); chevron(x - 54 - m, y + h / 2 + 8, 13, level > 1 ? kPure : faded(kPure, 0.3f), true); chevron(x + 62 + m, y + h / 2 + 8, 13, level < 7 ? kPure : faded(kPure, 0.3f)); } text(x + 4, y + h / 2 - 12, number(level), 40, on ? kPure : soft(), Slanted, 'c');
        }
        keysOf(T("Cancelar"), T("Aceitar"), 988);
    }
    void gameMenu(const Place &p)
    {
        workshop(); named(T("JOGO"), T("Setas para os lados: mudar")); const auto v = split(p.facts); const auto on_ = [&](size_t k) { return k < v.size() && v[k] == "1"; }; const Theme &t = *g_th;
        const struct { const char *name; std::string is; bool lit; int most, at; } rows[] = {{"Dados na tela da corrida", on_(0) ? T("Ligado") : T("Desligado"), on_(0), 2, on_(0)}, {"Rosto dos pilotos falando", !on_(1) ? T("Desligado") : on_(2) ? T("Com legenda") : T("Sem legenda"), on_(1), 3, !on_(1) ? 0 : on_(2) ? 2 : 1}, {"Velocidade", on_(3) ? "MPH" : "KM/H", true, 2, on_(3)}, {"Vibra\u00E7\u00E3o do controle", on_(4) ? T("Ligado") : T("Desligado"), on_(4), 2, on_(4)}, {"Gravar sozinho", on_(5) ? T("Ligado") : T("Desligado"), on_(5), 2, on_(5)}};
        for (int k = 0; k < 5; ++k)
        {
            const Slide s(-420, 0, in(1 + k)); constexpr float h = 112; const float y = 224 + 126.0f * float(k), w = edge(y + h) - X0 - 34, d = h * 0.38f; const bool on = p.item == k + 1; plank(X0, y, w, h, on); const auto &r = rows[k]; fitted(X0 + d + 40, y + h / 2 - 10, T(r.name), 21, w - 384 - (on ? 14.0f : 0.0f), kWhite); const float x = X0 + w - 160 + d / 2; if (on) { const float m = 3.0f * float(std::sin(now() * 6.0)); chevron(x - 130 - m, y + h / 2, 11, r.at > 0 ? kPure : faded(kPure, 0.3f), true); chevron(x + 128 + m, y + h / 2, 11, r.at + 1 < r.most ? kPure : faded(kPure, 0.3f)); }
            const float a = on ? chosen(0.15) : 1.0f; (void)a; srpaint::slat(x - 108, y + 30, 200, 52, r.lit ? (on ? mixed(t.v0, 0, 0.6f) : Color{96, 50, 22, 255}) : Color{30, 28, 44, 255}, r.lit ? (on ? mixed(t.v0, 0, 0.8f) : Color{140, 74, 26, 255}) : Color{40, 38, 56, 255}, r.lit ? t.vl : Color{110, 110, 134, 255}, 2); fitted(x + 2, y + 47, r.is, 18, 176, r.lit ? kWhite : kGrey, Plain, 'c');
        }
        keysOf(T("Cancelar"), T("Aceitar"), 988);
    }
    void filmsMenu(const Place &p)
    {
        workshop(); named(T("FILMES"), T("Veja de novo as cenas do jogo")); std::vector<Line> lines{{T("Abertura do jogo"), T("O filme que passa quando o jogo come\u00E7a")}, {T("Trailer do filme 1"), ""}, {T("Trailer do filme 2"), ""}, {T("Desenhos do jogo"), T("As artes de quem criou o jogo")}}; for (int k = 1; k < 4; ++k) { lines[size_t(k)].locked = lockedAt(p.facts, k - 1); if (lines[size_t(k)].locked) lines[size_t(k)].sub = T("Ainda fechado: abre quando voc\u00EA avan\u00E7a no jogo"); else if (k < 3) lines[size_t(k)].sub = T("Speed Racer no cinema"); }
        linesOf(lines, std::clamp(p.item, 1, 4) - 1, 224, 140, 158, 4, [&](int k, float x, float y, float, bool this1) { emblem(k == 3 ? srpaint::Star : srpaint::Film, x + 106, y + 68, 40, this1 ? kWhite : g_th->v1); }); keysOf(988);
    }

    // --- the lessons: a track with stops
    void learnMenu(const Place &p)
    {
        const int on = std::clamp(p.item, 1, 2) - 1; backOf(kThTeal, 0.58f, false); srglobe::Look l; l.x = 1390; l.y = 480; l.r = 310; srglobe::want(l); srglobe::draw({}); bright(14, 29, leftEdge(), rightEdge(), 100, 500, {160, 255, 240, 190}); sheet(1, -480, 0, 2880, 1080, in(0)); named(T("TUTORIAL"), T("Aprenda correndo, uma parada de cada vez"), 1300); const Theme &t = *g_th;
        static float at = 0.0f; ease(at, on ? 1.0f : 0.0f, 3.2f); { static const P way[] = {{250, 944}, {430, 936}, {560, 872}, {618, 740}, {700, 610}, {820, 560}, {960, 566}, {1070, 640}, {1160, 760}, {1290, 832}}; const float f = in(1) * 0.0f + at * 9.0f; const int i = std::clamp(int(f), 0, 8); const float k = f - float(i); const P c{way[i].x + (way[i + 1].x - way[i].x) * k, way[i].y + (way[i + 1].y - way[i].y) * k}; srpaint::stand(32, c.x, c.y, 330 - 90 * (1.0f - std::clamp((c.y - 540) / 400, 0.0f, 1.0f)), true, in(1)); }
        const auto stop = [&](float x, int n, const char *name, const char *a, const char *b, const char *c, P to_, float s) { constexpr float y = 236, w = 560, h = 214, d = h * 0.38f; const bool this1 = n == on + 1; push(0, -160 * (1 - s), s); srpaint::shape({{to_.x - 3, to_.y}, {to_.x + 3, to_.y}, {x + w / 2 + 3, y + h - 4}, {x + w / 2 - 3, y + h - 4}}, t.vl); disc(to_.x, to_.y, 15, t.v1, kPure, 4); plank(x, y, w, h, this1); disc(x + d + 44, y + h / 2 - 6, 46, {12, 30, 40, 255}, this1 ? t.vl : t.v1, 4); text(x + d + 44, y + h / 2 - 30, number(n), 48, kWhite, Slanted, 'c'); fitted(x + d + 112, y + 34, T(name), 32, w - d - 40, kWhite, Slanted); int j = 0; for (const char *const o : {a, b, c}) { const float Y = y + 88 + 34.0f * float(j), X = x + d + 122 - 12.0f * float(j); tick(X, Y + 7, 9, this1 ? Color{120, 240, 120, 255} : Color{120, 136, 150, 255}); fitted(X + 22, Y, T(o), 16, x + w - d * (Y + 10 - y) / h - X - 40, this1 ? Color{230, 255, 250, 255} : soft()); ++j; } pop(); };
        stop(300, 1, "B\u00C1SICO", "Acelerar, frear e virar", "Encher e soltar o turbo", "Andar de lado na curva", {742, 540}, in(2)); stop(980, 2, "AVAN\u00C7ADO", "Saltar e girar no ar", "Empurrar os rivais", "Os 4 turbos de uma vez", {1340, 790}, in(3));
        { const float s = in(3); srpaint::glow(1790, 720, 200, 340, {60, 150, 255, 84}); srpaint::stand(0, 1790 + 160 * (1 - s), 972 + 1.4f * float(std::sin(now() * 1.7)), 262, false, s); } keysOf();
    }
    void lessonsMenu(const Place &p)
    {
        const bool high = p.window == "TutorialAdvancedMenuWindow"; const int n = high ? int(std::size(kHigher)) : int(std::size(kBasic)), on = std::clamp(p.item, 1, n) - 1; const Theme &t = kThTeal; backOf(kThTeal, 0.62f); srglobe::Look l; l.x = 1420; l.y = 440; l.r = 300; srglobe::want(l); srglobe::draw({}); bright(18, 31, edge(500) + 60, rightEdge(), 60, 820, {160, 255, 240, 190}); ground(842, 0); srglobe::side(); named(high ? T("AVAN\u00C7ADO") : T("B\u00C1SICO"), F("{0} li\u00E7\u00F5es", n));
        static const char *const basic[] = {"Segure o acelerador e veja o carro ganhar velocidade.", "Acerte a hora de acelerar na largada e saia na frente.", "Freie para parar e continue segurando para dar r\u00E9.", "Fa\u00E7a as curvas sem encostar na lateral da pista.", "Solte e aperte o acelerador na curva para o carro andar de lado.", "Aponte para a frente e acelere para o carro voltar ao normal.", "Corra r\u00E1pido e sem bater para encher o turbo, e depois solte.", "Guarde mais de um turbo e solte dois ou tr\u00EAs juntos."}, *const higher[] = {"Bata de lado para jogar os rivais para fora da pista.", "Gire o carro para acertar quem est\u00E1 perto.", "Salte por cima dos carros que est\u00E3o na sua frente.", "Role e d\u00EA cambalhotas no ar.", "Caia em cima do rival para acabar com ele.", "Encha os 4 turbos e solte todos de uma vez."};
        std::vector<Line> lines; for (int k = 0; k < n; ++k) lines.push_back({T(high ? kHigher[k] : kBasic[k]), "", lockedAt(p.facts, k)}); linesOf(lines, on, 212, 88, 98, 8, [&](int k, float x, float y, float, bool this1) { text(x + 66, y + 27, number(k + 1), 34, this1 ? t.vl : t.v1, Slanted, 'c'); });
        const float s = in(1), q = std::min(in(2), chosen(0.3)); { const float a = in(2); ringLight(1450, 850, 430, 54); srpaint::glow(1450, 700, 470, 300, faded(t.gl, 0.30f)); srpaint::stand(32, 1450 + 300 * (1 - a) + 4 * float(std::sin(now() * 2.0)), 892, 640, false, a, 0.18f); }
        push(0, 0, q); text(1862, 60, F("LI\u00C7\u00C3O {0}", on + 1), 30, t.vl, Slanted, 'r', true); fitted(1862, 108, lines[size_t(on)].words, 44, 760, kWhite, Slanted, 'r', true); pop(); const Slide up(0, 160 * s * 0 + 160, in(6)); const float x = card(918, 128, t.v1); push(30 * (1 - q), 0, q); emblem(srpaint::Cones, x + 34, 980, 40); const std::string say = lines[size_t(on)].locked ? T("Passe na li\u00E7\u00E3o anterior para abrir esta.") : T(high ? higher[on] : basic[on]); float cap = 20; while (cap > 13 && srpaint::width(say, cap) > 1380) cap -= 0.5f; aside(x + 92, srpaint::width(say, cap) > 690 ? 954 : 972, say, cap, 690, cap * 1.7f, kWhite); pop(); keysOf();
    }

    // --- before the race: the track, its route, the driver, and whether all is right
    std::string modeName(const std::string &m) { return T(m == "Championship" ? "Campeonato" : m == "TimeTrial" ? "Tomada de tempo" : "Uma corrida"); }
    int trackAt(const Place &p) { return p.track.size() == 3 ? std::clamp(std::atoi(p.track.c_str() + 1) - 1, 0, srroom::kTrackKinds - 1) : 0; }
    void sideArrows(float y = 520, float far_ = 884) { const Slide s(0, 60, in(4)); for (const float e : {-1.0f, 1.0f}) { const float x = 960 + e * far_, m = 3.0f * float(std::sin(now() * 6.0)); srpaint::slat(x - 34, y - 30, 60, 60, g_th->v0, g_th->v1, g_th->vl, 2.4f); chevron(x + (e < 0 ? 12.0f : -6.0f) + e * m, y, 12, kPure, e < 0); } }
    void tracksMenu(const Place &p)
    {
        static const char *const about[] = {"Pista met\u00E1lica e iluminada, com rampas que se cruzam no alto.", "Deserto colorido com esfinge, palmeiras e uma volta enorme no ar.", "Montanhas de neve e gelo, com curvas largas.", "Est\u00E1dio coberto por uma c\u00FApula: l\u00E1 dentro n\u00E3o chove nem neva.", "Cidade cheia de letreiros e luzes, com a torcida dos dois lados.", "Base de foguetes no meio das rochas, com uma volta completa no ar."}; constexpr int N = srroom::kTrackKinds; static_assert(std::size(about) == size_t(kFirstSpace)); constexpr float Nf = float(N);
        const auto facts = split(p.facts); const int on = trackAt(p); const std::string open = facts.size() > 2 ? facts[2] : std::string(); const Theme &t = kThBlue; backOf(kThBlue, 0.46f, false); srglobe::Look l; l.x = 1360; l.y = 470; l.r = 310; srglobe::want(l); srglobe::draw({}); ground(810); bright(18, 41, leftEdge(), rightEdge(), 180, 800, {150, 215, 255, 200});
        static float at = -1.0f; if (at < 0) at = float(on); { const float d = std::remainder(float(on) - at, Nf); float z = 0.0f; ease(z, d, 11.0f); at = std::fmod(at + z + Nf, Nf); }
        named(T("ESCOLHA A PISTA"), F("{0}, categoria {1}", modeName(facts.size() > 1 ? facts[1] : std::string()), std::max(1, std::atoi(facts[0].c_str()))), 1500); ringLight(960, 832, 430, 46);
        static const float X[] = {0, 610, 850, 1010}, W[] = {860, 400, 250, 120}, H[] = {480, 330, 230, 120}; const auto on_ = [](const float *q, float d) { const int i = std::clamp(int(d), 0, 2); const float k = std::min(1.0f, d - float(i)); return q[i] + (q[i + 1] - q[i]) * k; };
        std::array<int, size_t(N)> order; for (int i = 0; i < N; ++i) order[size_t(i)] = i; const auto far_ = [&](int i) { return std::remainder(float(i) - at, Nf); }; std::sort(order.begin(), order.end(), [&](int a, int b) { return std::abs(far_(a)) > std::abs(far_(b)); });
        for (const int i : order)
        {
            const float d = far_(i), a = std::abs(d), near_ = std::max(0.0f, 1.0f - a), w = on_(W, a), h = on_(H, a), sl = 0.19f, x = 960 + (d < 0 ? -1.0f : 1.0f) * on_(X, a) - (w + h * sl) / 2, y = 500 - h / 2, seen = std::clamp((2.95f - a) / 0.35f, 0.0f, 1.0f); push(0, 0, seen * in(1 + int(a)), 0.9f + 0.1f * in(1 + int(a)), 960, 500);
            const float e = h * sl; if (near_ > 0.02f) srpaint::shape({{x + e - 6, y - 6}, {x + w + e + 6, y - 6}, {x + w + 6, y + h + 6}, {x - 6, y + h + 6}}, faded(t.gl, 0.94f * near_ * (0.8f + 0.2f * float(std::sin(now() * 4.2)))), kNone, 0, 34); else srpaint::shape({{x + e + 6, y + 12}, {x + w + e + 6, y + 12}, {x + w + 6, y + h + 12}, {x + 6, y + h + 12}}, {0, 0, 0, 150}, kNone, 0, 16);
            const auto lit = [&](float q) { return static_cast<unsigned char>(q + (255 - q) * near_); }; const bool shut = lockedAt(open, i); srpaint::window(i, x, y, w, h, sl, shut ? Color{70, 74, 92, 255} : Color{lit(120), lit(146), lit(180), 255}, mixed(t.v0, 0, 0.30f)); srpaint::shape({{x + e, y}, {x + w + e, y}, {x + w, y + h}, {x, y + h}}, kNone, near_ > 0.5f ? t.vl : mixed(t.v1, 84, 0.24f), 2 + 2.4f * near_);
            const float m = h * (0.46f - 0.06f * near_); track(i, x + w / 2 + e * 0.35f - m / 2 - (w * 0.5f - m * 0.62f) * near_, y + h - m * (0.92f + 0.10f * near_), m); if (shut) lock(x + w / 2 + e / 2 - 24, y + h / 2 - 34, 48); pop();
        }
        sideArrows(823, 336); { const Slide s(0, 60, in(4)); srpaint::slat(690, 780, 510, 86, t.v0, t.v1, t.vl, 3, faded(t.gl, 0.8f)); push(0, 0, chosen(0.2)); fitted(961, 804, kTracks[on], 38, 470, kWhite, Slanted, 'c', true); const bool far_ = on >= kFirstSpace && !lockedAt(open, on); if (far_) { std::string size = longSpace(on); size = size.substr(0, size.find(',')); fitted(960, 899, size, 26, 900, t.vl, Slanted, 'c', true); } fitted(960, far_ ? 944.0f : 918.0f, lockedAt(open, on) ? std::string(T("Ainda fechada: abre quando voc\u00EA avan\u00E7a nos campeonatos")) : std::string(on < kFirstSpace ? T(about[on]) : aboutSpace(on)), 21, 1300, kWhite, Plain, 'c', true); pop(); }
        keysOf(); { const Slide s(0, 110, in(7)); fitted(1862, 1016, T(on >= kFirstSpace ? "O sentido da pista vem na pr\u00F3xima tela" : "O tamanho da pista vem na pr\u00F3xima tela"), 16, 700, soft(), Plain, 'r', true); }
    }
    void routesMenu(const Place &p)
    {
        static const char *const about[] = {"A volta mais curta da pista: corrida r\u00E1pida e disputada.", "O meio-termo: nem curta, nem longa.", "A volta mais comprida da pista: a corrida demora mais."}, *const names_[] = {"Curto", "M\u00E9dio", "Longo"};
        const auto facts = split(p.facts); const int which = trackAt(p), len = p.length.empty() ? 0 : std::tolower(p.length[0]) == 'm' ? 1 : std::tolower(p.length[0]) == 'l' ? 2 : 0, row = p.way == "reverse", on = len + 3 * row; const std::string open = facts.size() > 2 ? facts[2] : std::string(); const Theme &t = kThBlue;
        backOf(kThBlue, 0.55f); srglobe::Look l; l.x = 1420; l.y = 500; l.r = 320; srglobe::want(l); srglobe::draw({}); bright(18, 43, edge(500) + 60, rightEdge(), 60, 1000, {150, 215, 255, 200});
        {
            const float s = in(1); push(260 * (1 - s), 0, s); constexpr float x = 860, y = 170, w = 900, h = 560, sl = 0.19f, e = h * sl; srpaint::shape({{x + e - 6, y - 6}, {x + w + e + 6, y - 6}, {x + w + 6, y + h + 6}, {x - 6, y + h + 6}}, faded(t.gl, 0.7f), kNone, 0, 34); srpaint::window(which, x, y, w, h, sl, kPure, mixed(t.v0, 0, 0.30f)); srpaint::shape({{x + e, y}, {x + w + e, y}, {x + w, y + h}, {x, y + h}}, kNone, t.vl, 4); track(which, x + 60, y + h - 250, 230); fitted(x + 310, y + h - 124, kTracks[which], 46, 540, kWhite, Slanted, 'l', true); fitted(x + 296, y + h - 62, which >= kFirstSpace ? std::string(routeOf(which, on)) : std::string(T(names_[len])) + (row ? std::string(", ") + T("ao contr\u00E1rio") : std::string()), 22, 540, t.vl, Plain, 'l', true);
            for (int k = 0; k < 6; ++k) { const float g = row ? float(5 - k) : float(k), a = 0.18f + 0.82f * std::max(0.0f, float(std::sin(now() * 5.0 - 0.8 * g))); chevron(1540 + 44.0f * float(k), y + 66, 17, faded(kPure, a), row != 0); } pop();
        }
        srglobe::side(); const bool single = which >= kFirstSpace; named(T(single ? "SENTIDO DA PISTA" : "TAMANHO DA PISTA"), T(single ? "Para que lado voc\u00EA corre" : "E para que lado voc\u00EA corre"));
        for (int r = 0; r < 2; ++r)
        {
            const float y0 = 228 + 330.0f * float(r); { const Slide s(-420, 0, in(1 + 2 * r)); text(X0 + 60, y0, r ? T("AO CONTR\u00C1RIO") : T("SENTIDO NORMAL"), 20, t.vl, Slanted, 'l', true); }
            for (int k = 0; k < (single ? 1 : 3); ++k)
            {
                constexpr float h = 220; const float y = y0 + 40, w = (edge(y + h) - X0 - 34 - (single ? 0.0f : 28.0f)) / (single ? 1.0f : 3.0f), x = X0 + float(k) * (w + 14), e = h * 0.38f; const bool this1 = single ? row == r : on == k + 3 * r, shut = lockedAt(open, k + 3 * r); const Slide s(-420, 0, in(1 + 2 * r + k)); plank(x, y, w, h, this1); const Color c = shut ? Color{130, 132, 150, 255} : this1 ? kPure : t.v1;
                const float cx = x + w / 2 + e * 0.62f, cy = y + 82, R = single ? 40.0f : 24.0f + 11.0f * float(k); srpaint::arc(cx, cy, R, 9, r ? -40.0f : 220.0f, r ? 230.0f : -50.0f, c); 
                { const float g = (r ? 230.0f : -50.0f) * 0.0174533f; const float ax = cx + (R - 4.5f) * std::cos(g), ay = cy + (R - 4.5f) * std::sin(g), q = r ? -1.0f : 1.0f; shape({{ax - q * 14, ay - 13}, {ax + q * 11, ay + 1}, {ax - q * 9, ay + 17}}, c); }
                fitted(x + w / 2 + (h - 170) * 0.38f - 6, y + 158, single ? routeOf(which, 3 * r) : T(names_[k]), 23, w - 24, shut ? Color{150, 152, 170, 255} : kWhite, Plain, 'c'); if (shut) lock(x + w / 2 + 10, y + 186, 22);
            }
        }
        { const Slide low(0, 160, in(6)); const float x = card(898, 132, t.v1); push(30 * (1 - chosen(0.22)), 0, chosen(0.22)); srpaint::emblem(srpaint::Flags, x + 34, 962, 36); const bool shut = lockedAt(open, on); fitted(x + 96, 936, shut ? T("Ainda fechado") : single ? longSpace(which) : T(about[len]), 20, 660, kWhite); fitted(x + 96, 978, shut ? T("Abre quando voc\u00EA avan\u00E7a nos campeonatos") : row ? T("Todos correm no sentido contr\u00E1rio.") : T("Todos correm no sentido normal da pista."), 16, 660, soft()); pop(); }
        keysOf();
    }
    // The drivers in the order in which the game shows them.
    const std::vector<int> &castOf()
    {
        static const char *const ids[] = {"mach_6", "shooting_star", "grx", "thorn_3000", "rattler", "fantome", "yong", "hyperion", "gigerbon", "matryoshka", "brane", "surge_box", "fera_1", "mjolnir", "fox_5", "ooh_rah", "siren", "i2", "redliner", "d_barrel", "seppuku", "nukeshot", "acid_drop", "banana_mobile", "mach_7"};
        static const std::vector<int> cast = [] { std::vector<int> o; int count; const Pilot *const all = pilots(count); for (const char *const id : ids) { int n = 0; for (int i = 0; i < count; ++i) if (all[i].car == id) n = i; o.push_back(n); } return o; }(); return cast;
    }
    int castAt(const std::string &id) { int count; const Pilot *const all = pilots(count); const auto &cast = castOf(); for (size_t i = 0; i < cast.size(); ++i) if (cast[i] < count && all[cast[i]].car == id) return int(i); return 0; }
    uint32_t coatOf(int car) { if (!srgarage::ready()) return 0; uint32_t c = 0; for (int k = 2; k >= 0; --k) if (g_saved[k].used && g_saved[k].car == car) c = g_saved[k].paint; if (g_coat) for (const Saved &o : g_saved) if (o.used && o.car == g_last && o.car == car && o.paint == g_coat) c = g_coat; return c; }
    uint32_t standsIn(int n, bool newer) { return !srgarage::ready() ? 0u : newer && srgarage::versions(n) ? coatOf(n) | srgarage::kV2 : dressed(n, coatOf(n)); }
    void standing(int spot, int n, float x, float low, float w, float seen, float mirror, bool newer = false, bool plain = false) // a car, with the person's own paint if it has one; newer: its other version, whatever the person chose
    {
        const uint32_t coat = plain ? 0u : standsIn(n, newer); if (!coat) { srpaint::stand(32 + n, x, low, w, false, seen, mirror); return; }
        const float k = w / 1222.0f; srgarage::show(spot, n, coat, srgarage::Beside, 0, x - 650 * k, low - 708 * k, 1300 * k, 761 * k, seen, false, 1300.0f);
    }
    void rates(const Pilot &a, float x, float y, float step, float wide)
    {
        const char *const names_[] = {"Velocidade", "Acelera\u00E7\u00E3o", "Manejo", "For\u00E7a"}; const float full = 5.0f * std::min(since(g_selAt, 0.02, 0.40), since(g_sceneAt, 0.25, 0.45));
        for (int k = 0; k < 4; ++k) { const float Y = y + step * float(k), X = x - step * 0.38f * float(k); fitted(X, Y, T(names_[k]), 19, wide, kWhite, Plain, 'l', true); for (int i = 0; i < 5; ++i) { const float bx = X + wide + 14 + 46.0f * float(i), lit = i < a.rate[k] ? std::clamp(full - float(i), 0.0f, 1.0f) : 0.0f; shape({{bx + 9, Y - 4}, {bx + 47, Y - 4}, {bx + 38, Y + 20}, {bx, Y + 20}}, {50, 48, 70, 255}); if (lit > 0.02f) shape({{bx + 9, Y - 4}, {bx + 47, Y - 4}, {bx + 38, Y + 20}, {bx, Y + 20}}, faded(mixed(g_th->v1, 14.0f * float(i), 1.0f), lit)); } }
    }
    void who(const Pilot &a, int n, bool shut)
    {
        const Slide s(-260, 0, std::min(in(2), chosen(0.24))); fitted(X0 + 40, 226, a.name, 46, edge(280) - X0 - 90, kWhite, Slanted, 'l', true); fitted(X0 + 18, 296, modelOf(n, dressed(n, 0)), 26, edge(330) - X0 - 90, g_th->vl, Slanted, 'l', true); team(n, X0 + 12, 356, 210); if (shut) { lock(X0 + 296, 392, 44); aside(X0 + 262, 460, T("Ainda fechado: abre quando voc\u00EA avan\u00E7a no jogo"), 18, 380, 30, kWhite); }
    }
    std::string g_takes[2]; // whom each of the two has under their hand
    void carsMenu(const Place &p)
    {
        const auto facts = split(p.facts); const int player = std::max(1, std::atoi(facts[0].c_str())); const bool two = facts.size() > 2 && facts[2] == "1"; const std::string open = facts.size() > 3 ? facts[3] : std::string(); const auto &cast = castOf(); const int many = int(cast.size()), on = castAt(p.driver), n = cast[size_t(on)]; int count; const Pilot *const all = pilots(count); const bool shut = lockedAt(open, on); const Theme &t = two && player == 2 ? kThBlue : kThRed; g_takes[player == 2] = p.driver;
        backOf(t, 0.86f); srglobe::Look l; l.x = 1430; l.y = 440; l.r = 290; srglobe::want(l); srglobe::draw({}); bright(16, 47, edge(500) + 60, rightEdge(), 60, 820, {255, 220, 210, 190}); ground(842, 0); for (const int k : {-2, -1, 1, 2}) srpaint::near(cast[size_t((on + k + many) % many)]);
        { const float s = std::min(in(1), chosen(0.30)), s2 = std::min(in(2), since(g_selAt, 0.05, 0.32)), way = float(g_way), w = float(all[n].width) / 820.0f * 700.0f; ringLight(1500, 874, 390, 50); srpaint::glow(1540, 700, 460, 300, faded(t.gl, 0.30f)); standing(44, n, 1545 + way * 240 * (1 - s2), 908, 640, s2 * (shut ? 0.35f : 1.0f), 0.18f); srpaint::glow(1130, 540, 260, 460, {80, 130, 255, 80}); srpaint::stand(n, 1130 + way * 160 * (1 - s), 912 + 1.5f * float(std::sin(now() * 1.7)), w, false, s * (shut ? 0.35f : 1.0f), 0.16f); if (shut) lock(1320, 520, 110); }
        srglobe::side(); named(two ? F("JOGADOR {0}: ESCOLHA O PILOTO", player) : std::string(T("ESCOLHA O PILOTO")), F("{0} pilotos, cada um com o seu carro", many), 968); who(all[n], n, shut); if (!shut) { const Slide s(-320, 0, in(3)); rates(all[n], X0 + 100, 626, 62, 190); }
        if (coatOf(n)) { const Slide s(-320, 0, in(4)); tick(X0 + 262, 474, 12, {120, 240, 120, 255}); aside(X0 + 290, 466, T("Com a sua pintura"), 18, 300, 30, kWhite); }
        {
            // Everybody's face, the chosen one in the middle.
            const Slide s(0, 160, in(5)); static float at = -1.0f; if (at < 0) at = float(on); { const float d = std::remainder(float(on) - at, float(many)); float z = 0.0f; ease(z, d, 13.0f); at = std::fmod(at + z + float(many), float(many)); } srpaint::slat(1000 - 14, 942, 862 - 26, 104, kD0, kD1, mixed(t.v1, 84, 0.24f), 2);
            for (int pass = 0; pass < 2; ++pass) for (int i = 0; i < many; ++i) { const float d = std::remainder(float(i) - at, float(many)), a = std::abs(d); if (a > 4.4f || (a < 0.5f) != (pass == 1)) continue; const float near_ = std::max(0.0f, 1.0f - a), size = 68 + 40 * near_, x = 1420 + 86.0f * d + (d > 0 ? 1.0f : d < 0 ? -1.0f : 0.0f) * 14.0f * std::min(1.0f, a), seen = std::clamp(4.4f - a, 0.0f, 1.0f); if (near_ > 0.4f) disc(x, 994, size / 2 + 7, t.v1, kPure, 3); visage(cast[size_t(i)], x - size / 2, 994 - size / 2, size, seen * (lockedAt(open, i) ? 0.35f : 0.55f + 0.45f * near_)); if (lockedAt(open, i)) lock(x - 11, 980, 22); }
            const float m = 3.0f * float(std::sin(now() * 6.0)); chevron(1008 - m, 994, 13, kPure, true); chevron(1822 + m, 994, 13);
        }
        { const Slide s(0, 110, in(7)); float x = 56; x += button(x, 1002, T("Voltar"), Back) + 26; x += button(x, 1002, T("Confirmar"), Ok) + 26; if (srgarage::versions(n)) button(x, 1002, T("Vers\u00F5es"), Version, 'l', kPurple); }
        versionPanel(n, coatOf(n));
    }
    void sureMenu(const Place &p)
    {
        const auto facts = split(p.facts); const int player = std::max(1, std::atoi(facts[0].c_str())), n = castOf()[size_t(castAt(g_takes[player == 2].empty() ? p.driver : g_takes[player == 2]))]; const bool two = facts.size() > 2 && facts[2] == "1", first = two && player == 1; int count; const Pilot *const all = pilots(count); const Theme &t = two && player == 2 ? kThBlue : kThRed; backOf(t); srglobe::Look l; l.x = 1450; l.y = 430; l.r = 300; srglobe::want(l); srglobe::draw({}); bright(26, 53, edge(500) + 60, rightEdge(), 60, 860, {255, 220, 210, 210}); ground(872, 0); srglobe::side();
        const float a = in(1), b = in(2); ringLight(1500, 962, 460, 58); srpaint::glow(1500, 660, 540, 420, faded(t.gl, 0.34f)); const uint32_t coat = srgarage::ready() ? dressed(n, coatOf(n)) : 0u; const float w = 860, x = 1520 + 300 * (1 - b); if (coat) { const float k = w / 1140.0f; srgarage::show(45, n, coat, srgarage::Front, 0, x - 800 * k, 992 - 900 * k, 1600 * k, 900 * k, b, false, 1600.0f); } else srpaint::stand(72 + n, x, 992, w * 0.92f, false, b, 0.18f);
        const float tall = 760, wide = float(all[n].width) / 820.0f * tall; srpaint::glow(1010, 560, 290, 500, {80, 130, 255, 90}); srpaint::stand(n, 1010 - 180 * (1 - a), 1000 + 1.5f * float(std::sin(now() * 1.7)), wide, false, a, 0.14f);
        named(two ? F("JOGADOR {0}: TUDO CERTO?", player) : std::string(T("TUDO CERTO?")), T("\u00C9 com este piloto que voc\u00EA vai correr"), 968); who(all[n], n, false); { const Slide s(-320, 0, in(3)); rates(all[n], X0 + 96, 626, 58, 190); }
        const Slide s(0, 160, in(4)); plank(X0 + 30, 884, 470, 84, true); fitted(X0 + 281, 910, first ? T("AGORA O JOGADOR 2") : T("CORRER"), 32, 430, kWhite, Slanted, 'c', true); arrows(X0 + 514, 884, 66, 84); keysOf(T("Trocar piloto"), T("Confirmar"), 1006);
    }

    // The page of advice while the game loads, and the help of the lessons: the game's own words on our panel, with the keys of the person's own device among them.
    float padWide(int input, float h) { return input == srcfg::Cross || input == srcfg::Circle || input == srcfg::Square || input == srcfg::Triangle || input == srcfg::Start || input == srcfg::Select ? h : h * 1.5f; }
    float inputWide(int input, float h) { return std::string(device()) == "teclado" ? keyWide(keyName(srcfg::get().keys[input]), h) : padWide(input, h); }
    void inputIcon(float x, float y, float h, int input) // y: the middle
    {
        const std::string kind = device(); const bool xbox = kind == "xbox"; const float w = inputWide(input, h); if (kind == "teclado") { keycap(x, y - h / 2, w, h, keyName(srcfg::get().keys[input])); return; }
        const int round = input == srcfg::Cross ? int(Ok) : input == srcfg::Triangle ? int(Back) : input == srcfg::Square ? int(Square) : input == srcfg::Circle ? kCircle : input == srcfg::Start ? int(Start) : input == srcfg::Select ? kSelect : -1; if (round >= 0) { roundkey(x + h / 2, y, h / 2, xbox, round); return; }
        const char *n = input == srcfg::L1 ? (xbox ? "LB" : "L1") : input == srcfg::R1 ? (xbox ? "RB" : "R1") : input == srcfg::L2 ? (xbox ? "LT" : "L2") : input == srcfg::R2 ? (xbox ? "RT" : "R2") : input == srcfg::L3 ? (xbox ? "LS" : "L3") : input == srcfg::R3 ? (xbox ? "RS" : "R3") : "?"; padcap(x, y - h / 2, w, h, n, n[0] == 'L');
    }
    struct Bit { std::string word; int input = -1; bool glued = false, fresh = false; }; // a word or a key; glued: right after the one before; fresh: begins a paragraph
    constexpr int kDegree = 1000;
    std::vector<Bit> bitsOf(std::string t)
    {
        if (static const char *const from = std::getenv("SR_TESTTIP"); from) // tests: the lines of a file, one after the other
        {
            static const auto lines = [] { std::vector<std::string> o; if (FILE *f = std::fopen(from, "rb")) { char b[2048]; while (std::fgets(b, sizeof(b), f)) { std::string l = b; while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back(); for (size_t at; (at = l.find("\\n")) != std::string::npos;) l.replace(at, 2, "\n"); o.push_back(l); } std::fclose(f); } return o; }();
            static double since0 = now(); if (!lines.empty()) t = lines[size_t((now() - since0) / 1.5) % lines.size()];
        }
        for (size_t at; (at = t.find("DUALSHOCK")) != std::string::npos;) { const size_t a = t.rfind('(', at), b = t.find(')', at); if (a == std::string::npos || b == std::string::npos) break; size_t from = a > 0 && t[a - 1] == ' ' ? a - 1 : a; t.erase(from, b + 1 - from);
            for (const char *n : {" no comando anal\u00F3gico", " sobre o comando anal\u00F3gico", " on the analog controller", " on the Analog Controller", " de la manette analogique", " sur la manette analogique", " van de analoge controller", " op de analoge controller", " des Analog Controllers", " des Analog Controller", " am Analog Controller", " auf dem Analog Controller", " del Controller Analogico", " sul Controller Analogico", " en el control anal\u00F3gico", " en la control anal\u00F3gico", " del control anal\u00F3gico", " de la Manette Analogique", " sur la Manette Analogique", " en el Mando Anal\u00F3gico", " en la Mando Anal\u00F3gico", " del Mando Anal\u00F3gico"}) if (const size_t l = std::strlen(n); from >= l && t.compare(from - l, l, n) == 0) { t.erase(from - l, l); break; }
        } // it is not the only one that works here
        if (std::string(device()) == "teclado") // who plays on the keyboard has no sticks: their own keys
        {
            static const char *const lefts[] = {"o man\u00EDpulo anal\u00F3gico esquerdo", "the left analog stick", "le joystick analogique gauche", "de linker analoge joystick", "den linken Analog-Stick", "la levetta analogica sinistra", "el joystick anal\u00F3gico izquierdo"};
            for (const char *n : lefts) if (const size_t at = t.find(n); at != std::string::npos) t.replace(at, std::strlen(n), "[(SR_LLEFT)] [(SR_LRIGHT)]");
            static const std::pair<const char *, const char *> rights[] = {{"Mova o man\u00EDpulo anal\u00F3gico direito", "Aperte [(SR_RLEFT)] [(SR_RRIGHT)] para rolar para os lados, [(SR_RUP)] para dar uma cambalhota para a frente ou [(SR_RDOWN)] para dar uma cambalhota para tr\u00E1s."},
                {"Move the right analog stick", "Press [(SR_RLEFT)] [(SR_RRIGHT)] to jump sideways, [(SR_RUP)] to do a forwards flip, or [(SR_RDOWN)] to do a backwards flip."},
                {"D\u00E9placez le joystick analogique droit", "Appuie sur [(SR_RLEFT)] [(SR_RRIGHT)] pour sauter sur le c\u00F4t\u00E9, [(SR_RUP)] pour faire un salto avant ou [(SR_RDOWN)] pour faire un salto arri\u00E8re."},
                {"Beweeg de rechter analoge joystick", "Druk op [(SR_RLEFT)] [(SR_RRIGHT)] om zijwaarts te rollen, [(SR_RUP)] voor een voorwaartse salto of [(SR_RDOWN)] voor een achterwaartse salto."},
                {"Bewege den rechten Analog-Stick", "Dr\u00FCcke [(SR_RLEFT)] [(SR_RRIGHT)], um seitw\u00E4rts zu springen, [(SR_RUP)] f\u00FCr einen Vorw\u00E4rtssalto oder [(SR_RDOWN)] f\u00FCr einen R\u00FCckw\u00E4rtssalto."},
                {"Spostare il diritto levetta analogica", "Premi [(SR_RLEFT)] [(SR_RRIGHT)] per saltare di lato, [(SR_RUP)] per una capriola in avanti o [(SR_RDOWN)] per una capriola all'indietro."},
                {"Mover el joystick anal\u00F3gico derecha", "Pulsa [(SR_RLEFT)] [(SR_RRIGHT)] para saltar hacia los lados, [(SR_RUP)] para dar una voltereta hacia delante o [(SR_RDOWN)] para darla hacia atr\u00E1s."}};
            for (const auto &[n, ours] : rights) if (const size_t at = t.find(n); at != std::string::npos) t.replace(at, std::min(t.find('\n', at), t.size()) - at, ours);
        }
        static const std::pair<const char *, int> all[] = {{"SR_LIFESUPPORT", srcfg::L1}, {"SR_ACCEL", srcfg::R2}, {"SR_BRAKE", srcfg::R1}, {"SR_STRAFE_LEFT", srcfg::Square}, {"SR_STRAFE_RIGHT", srcfg::Circle}, {"SR_HAND_BRAKE", srcfg::Triangle}, {"SR_BOOST", srcfg::L2}, {"SR_SPIN", srcfg::Cross}, {"SR_LLEFT", srcfg::LLeft}, {"SR_LRIGHT", srcfg::LRight}, {"SR_RLEFT", srcfg::RLeft}, {"SR_RRIGHT", srcfg::RRight}, {"SR_RUP", srcfg::RUp}, {"SR_RDOWN", srcfg::RDown}};
        std::vector<Bit> o; bool fresh = true, glued = false; std::string word; const auto done = [&] { if (!word.empty()) { Bit b; b.word = word; b.glued = glued; b.fresh = fresh; if (word.compare(0, 2, "R3") == 0 && (word.size() == 2 || !std::isalnum(static_cast<unsigned char>(word[2])))) { b.input = srcfg::R3; o.push_back(b); b = Bit(); b.word = word.substr(2); b.glued = true; } else if (word.compare(0, 6, "SELECT") == 0) { b.input = srcfg::Select; o.push_back(b); b = Bit(); b.word = word.substr(6); b.glued = true; } if (b.input >= 0 || !b.word.empty()) o.push_back(b); word.clear(); fresh = false; } };
        for (size_t i = 0; i < t.size(); ++i)
        {
            if (t[i] == '\n') { done(); if (!o.empty()) fresh = true; glued = false; }
            else if (t[i] == ' ') { done(); glued = false; }
            else if (t.compare(i, 8, "<PAGE=18") == 0) // the letter of a button in the game's own font
            {
                static const std::pair<char, int> signs[] = {{'O', srcfg::Select}, {'M', srcfg::L3}, {'N', srcfg::R3}, {'G', srcfg::Start}, {'U', srcfg::Up}, {'R', srcfg::Right}, {'D', srcfg::Down}, {'L', srcfg::Left}, {'I', srcfg::L2}, {'K', srcfg::R2}, {'H', srcfg::L1}, {'J', srcfg::R1}, {'T', srcfg::Triangle}, {'C', srcfg::Circle}, {'X', srcfg::Cross}, {'S', srcfg::Square}};
                const size_t s = t.find('>', i), e = t.find("</PAGE>", i); if (s == std::string::npos || e == std::string::npos) break; const bool stuck = !word.empty(); done(); for (const auto &[sign, input] : signs) if (t[s + 1] == sign) { Bit b; b.input = input; b.glued = stuck; b.fresh = fresh; fresh = false; o.push_back(b); } glued = true; i = e + 6;
            }
            else if (t[i] == '<') { const size_t e = t.find('>', i); if (e == std::string::npos) { word += t[i]; continue; } if (t.compare(i, e - i, "<NBSP") == 0) word += "\u00A0"; i = e; } // a colour
            else if (t[i] == '[') { const size_t e = t.find(']', i); if (e == std::string::npos) { word += t[i]; continue; } const std::string what = t.substr(i, e - i); const bool stuck = !word.empty(); done(); for (const auto &[name, input] : all) if (what.find(std::string("(") + name + ")") != std::string::npos) { Bit b; b.input = input; b.glued = stuck; b.fresh = fresh; fresh = false; o.push_back(b); } glued = true; i = e; }
            else if (t.compare(i, 2, "\u00B0") == 0) { const bool stuck = !word.empty(); done(); Bit b; b.input = kDegree; b.glued = stuck; b.fresh = fresh; fresh = false; o.push_back(b); glued = true; ++i; } // the letters have no sign for it
            else word += t[i];
        }
        done(); return o;
    }
    float laid(const std::vector<Bit> &all, float cap, float x, float y, float wide, bool draws) // gives back how high it is
    {
        const float step = cap * 1.78f, gap = cap * 0.46f, h = cap * 1.62f; float X = 0, Y = 0; const auto wideOf = [&](const Bit &b) { return b.input == kDegree ? cap * 0.44f : b.input >= 0 ? inputWide(b.input, h) : srpaint::width(b.word, cap); };
        for (size_t i = 0; i < all.size(); ++i)
        {
            const Bit &b = all[i]; float w = wideOf(b); for (size_t j = i + 1; j < all.size() && all[j].glued; ++j) w += wideOf(all[j]);
            if (b.fresh && i) { X = 0; Y += step + cap * 0.75f; } else if (!b.glued && X > 0) { if (X + gap + w > wide) { X = 0; Y += step; } else X += gap; }
            if (draws) { if (b.input == kDegree) { P r[20]; const float q = cap * 0.13f; for (int k = 0; k < 20; ++k) { const float a = 6.2831853f * float(k) / 20.0f; r[k] = {x + X + cap * 0.22f + q * std::cos(a), y + Y + cap * 0.16f + q * std::sin(a)}; } srpaint::shape(r, 20, kNone, kNone, {226, 231, 246, 255}, cap * 0.085f); } else if (b.input >= 0) inputIcon(x + X, y + Y + cap / 2, h, b.input); else text(x + X, y + Y, b.word, cap, {226, 231, 246, 255}); }
            X += wideOf(b);
        }
        return Y + cap;
    }
    constexpr float kPicture[4] = {321.0f, 248.0f, 238.0f, 179.0f}, kTaught[4] = {321.0f, 168.0f, 238.0f, 179.0f}; // and the picture that belongs to one of them
    void adviceBox(const Place &p, float x, float y, float w, float h, bool pages, float q) // q: how far its words have come
    {
        const Theme &t = *g_th; const float d = 24; static std::string seen; static double fresh = 0.0; if (seen != p.advice[2] + p.advice[3]) { seen = p.advice[2] + p.advice[3]; fresh = now(); } q *= float(since(fresh, 0.0, 0.22));
        const P all[] = {{x + d, y}, {x + w + d, y}, {x + w - d, y + h}, {x - d, y + h}}, band[] = {{x + d, y}, {x + w + d, y}, {x + w + d - 0.4f, y + 8}, {x + d - 0.4f, y + 8}};
        srpaint::shape(all, 4, {0, 0, 0, 190}, {0, 0, 0, 190}, kNone, 0, 46); srpaint::shape(all, 4, {28, 30, 52, 255}, {11, 12, 24, 255}, mixed(t.v1, 50, 0.45f), 2); srpaint::shape(band, 4, faded(t.gl, 0.9f), faded(t.gl, 0.9f), kNone, 0, 16); srpaint::shape(band, 4, t.v1, t.v1);
        P r[40]; const float cx = x + 84, cy = y + 84; for (int i = 0; i < 40; ++i) { const float a = 6.2831853f * float(i) / 40.0f; r[i] = {cx + 38 * std::cos(a), cy + 38 * std::sin(a)}; } glass(r, 40, t.v1, 64); disc(cx, cy - 15, 5, kWhite); box(cx - 4.5f, cy - 5, 9, 25, kWhite);
        fitted(x + 146, y + 44, p.advice[0], 21, w * 0.5f, t.vl, Slanted); fitted(x + w - 34, y + 44, p.advice[1], 21, w * 0.34f, soft(), Slanted, 'r'); push(26 * (1 - q), 0, q); fitted(x + 140, y + 82, p.advice[2], 34, w - 190, kWhite); pop();
        srpaint::shape({{x + 52, y + 142}, {x + w - 40, y + 142}, {x + w - 40.4f, y + 144.5f}, {x + 51.6f, y + 144.5f}}, mixed(t.v1, 40, 0.5f));
        const float top = y + 176, low = y + h - 108, wide = p.picture ? w * 0.52f : w - 110; const auto bits = bitsOf(p.advice[3]); float cap = pages ? p.picture ? 23.0f : 26.0f : p.picture ? 30.0f : 36.0f, high; while ((high = laid(bits, cap, 0, 0, wide, false)) > low - top && cap > 13) cap -= 0.5f; push(40 * (1 - q), 0, q); laid(bits, cap, x + 48, pages ? top : top + (low - top - high) * 0.42f, wide, true); pop();
        if (p.picture) { const float W = std::min(w * 0.42f, (low - top + 24) * kPicture[2] / kPicture[3] * 4.0f / 3.0f), H = W * kPicture[3] / kPicture[2] * 0.75f, X = x + w - 30 - W, Y = top + (low - top - H) / 2 - 4; srpaint::lifted(X, Y, W, q); }
        const float by = y + h - 84, bh = 58; const std::string go = T("Continuar"); const bool keys = std::string(device()) == "teclado"; const float kw = keys ? keyWide("Enter", 36) : 38.0f, bw = srpaint::width(go, 23) + kw + 104, bx = x + w - 126 - bw; plank(bx, by, bw, bh, true); text(bx + 42, by + bh / 2 - 11.5f, go, 23); if (keys) keycap(bx + bw - kw - 28, by + 11, kw, 36, "Enter"); else roundkey(bx + bw - 46, by + bh / 2, 19, std::string(device()) == "xbox", Ok); arrows(bx + bw + 12, by, 48, bh);
        if (!pages) return; float X = x + 36; const float most = (bx - X - 44) / 2 - 104, both = std::min(smaller(T("Pr\u00F3ximo"), 17, most), smaller(T("Anterior"), 17, most));
        for (int k = 0; k < 2; ++k) { const std::string n = T(k ? "Pr\u00F3ximo" : "Anterior"); const float c = both, tw = srpaint::width(n, c), W = tw + 100; plate(X, by + 6, W, 46); keycap(k ? X + W - 55 : X + 20, by + 12, 38, 34, k ? ">" : "<"); text(k ? X + 28 : X + 70, by + 29 - c / 2, n, c); X += W + 14; }
    }
    // --- which of them stands now
    int g_loadCar = -1, g_loadTrack = -1; std::string g_loadHow; unsigned g_loadsWere = 0; bool g_tipped = false, g_loadNew = false, g_loadPlain = false, g_loadCup = false, g_learning = false; // the page while the game loads
    // Out of a race any car stands there, once its new version, once as it came. That page is short: the car is chosen before it, and made ready while the race is paused.
    int g_nextCar = -1; bool g_nextNew = false;
    void foresee() { static bool turn = true; if (g_nextCar >= 0) return; g_nextCar = int(unsigned(now() * 1000.0) % 25u); g_nextNew = turn; turn = !turn; }
    void loadMenu(const Place &p)
    {
        const bool race = g_loadTrack >= 0; const Theme &t = race ? kThBlue : g_learning ? kThTeal : kThRed; const float a = in(1), b = in(2);
        if (race) { backOf(t, 0.4f, false); const float x = leftEdge(), y = topEdge(), w = rightEdge() - x, h = 1080 - 2 * y; srpaint::window(g_loadTrack, x - 20 * float(since(g_sceneAt, 0, 9)), y, w + 40, h, 0, {150, 164, 190, 255}, mixed(t.v0, 0, 0.7f)); srpaint::ramp({x, y}, {x + w, y}, {x + w, 420}, {x, 420}, {6, 10, 26, 226}, {6, 10, 26, 0}); srpaint::ramp({x, 560}, {x + w, 560}, {x + w, y + h}, {x, y + h}, {6, 10, 26, 0}, {6, 10, 26, 250}); }
        else { backOf(t, 0.62f, false); srglobe::Look l; l.x = g_tipped ? 470.0f : 960.0f; l.y = 500; l.r = 330; srglobe::want(l); srglobe::draw({}); ground(850); }
        bright(26, 77, leftEdge(), rightEdge(), 300, 940, {190, 225, 255, 210});
        const float cx = g_tipped ? 470.0f : 960.0f; static float at = 960.0f; if (since(g_sceneAt, 0, 0.05) < 1) at = 960.0f; ease(at, cx, 7.0f); const float w = g_tipped ? 760.0f : 980.0f; static float wide = 980.0f; if (since(g_sceneAt, 0, 0.05) < 1) wide = 980.0f; ease(wide, w, 7.0f);
        ringLight(at, 868, wide * 0.52f, wide * 0.066f); srpaint::glow(at, 680, wide * 0.6f, 300, faded(t.gl, 0.34f)); standing(44, g_loadCar, at + 420 * (1 - b) + 3.0f * float(std::sin(now() * 7.0)), 908 + 1.5f * float(std::sin(now() * 23.0)), wide, b, 0.2f, g_loadNew, g_loadPlain);
        named(race ? std::string(kTracks[g_loadTrack]) : std::string(T(g_loadCup ? "Campeonato" : g_learning ? "Tutorial" : "Carregando...")), race ? g_loadHow : std::string(), 1500); if (race) { const Slide s(320, 0, a); track(g_loadTrack, 1640, 40, 230); }
        {
            // The load itself, whose length nobody knows: lights that run.
            const Slide s(0, 120, in(3)); const float x = at - 260; if ((race || g_loadCup || g_learning) && !g_tipped) text(at, 958, T("Carregando..."), 22, kWhite, Plain, 'c', true); if (!g_tipped) for (int k = 0; k < 13; ++k) { const float q = 0.16f + 0.84f * std::pow(std::max(0.0f, float(std::sin(now() * 4.4 - 0.46 * k))), 2.0f), X = x + 40.0f * float(k); srpaint::shape({{X + 9, 1006}, {X + 39, 1006}, {X + 30, 1030}, {X, 1030}}, faded(t.vl, q)); }
        }
        if (g_tipped) { const float s = float(since(g_selAt, 0.02, 0.34)), X = 868 + 420 * (1 - s); if (!p.advice[3].empty()) { push(420 * (1 - s), 0, s); adviceBox(p, 888, 356, 940, 620, true, float(since(g_selAt, 0.12, 0.3))); pop(); } else srpaint::held(X, 392, 980, 0.0745f, 0.086f, 0.042f, 0.072f, s); }
    }
    // The pause: over the game's own panel at the left; the race stands still beside it.
    bool pausing(const Place &p) { return p.window == "PauseMenuWindow" || p.window == "TimeTrialPauseMenuWindow" || p.window == "TutorialPauseMenuWindow"; }
    void pauseMenu(const Place &p)
    {
        const auto facts = split(p.facts); const std::string mode = facts[0], open = facts.size() > 2 ? facts[2] : std::string(); const bool learns = p.window[1] == 'u', two = facts.size() > 1 && facts[1] == "1"; const Theme &t = learns ? kThTeal : two ? kThGreen : kThBlue; g_th = &t;
        const float R = p.window[1] == 'i' ? 1220.0f : 1262.0f; const auto rim = [R](float y) { return R - 0.3546f * y; }; // the times of the time trial stand close by
        const float l = leftEdge() - 4, top = topEdge() - 4, low = 1084 - topEdge(), go = in(0); push(-1300 * (1 - go), 0, 1);
        srpaint::shape({{l, top}, {rim(top) + 30, top}, {rim(low) + 30, low}, {l, low}}, {0, 0, 0, 120}, kNone, 0, 40); srpaint::shape({{l, top}, {rim(top), top}, {rim(low), low}, {l, low}}, mixed(t.v0, 0, 0.20f)); srpaint::ramp({l, top}, {rim(top), top}, {rim(low), low}, {l, low}, faded(mixed(t.v0, 20, 0.34f), 1.0f), {8, 9, 20, 255});
        for (int k = 0; k < 7; ++k) { const float x = -500.0f + 300.0f * float(k) + float(std::fmod(now() * 22.0, 300.0)), w = 120, a = std::min(rim(top), x + 0.3546f * (low - top) + w), b = std::min(rim(low), x + w); if (x > rim(low)) continue; srpaint::shape({{std::min(rim(top), x + 0.3546f * (low - top)), top}, {a, top}, {b, low}, {x, low}}, {255, 255, 255, 7}); }
        srpaint::shape({{rim(top) - 5, top}, {rim(top) + 9, top}, {rim(low) + 9, low}, {rim(low) - 5, low}}, kPure); srpaint::shape({{rim(top) + 15, top}, {rim(top) + 23, top}, {rim(low) + 23, low}, {rim(low) + 15, low}}, t.v1); pop();
        named(T("PAUSA"), learns ? std::string(T("Tutorial")) : modeName(mode), 1100);
        static const char *const race[] = {"Continuar", "Continuar o campeonato", "Recome\u00E7ar", "Sair", ""}, *const lesson[] = {"Continuar", "Recome\u00E7ar", "Pr\u00F3xima li\u00E7\u00E3o", "Sair"}, *const why[] = {"Volta para a corrida", "Mostra os pontos e segue adiante", "A corrida come\u00E7a de novo", "Volta para o menu principal", ""}, *const whyLesson[] = {"Volta para a li\u00E7\u00E3o", "A li\u00E7\u00E3o come\u00E7a de novo", "Passa para a li\u00E7\u00E3o seguinte", "Volta para o menu do tutorial"};
        int row = 0; constexpr float h = 118, step = 138; for (int k = 0; k < (learns ? 4 : 4); ++k)
        {
            if (lockedAt(open, k)) continue; const bool this1 = p.item == k + 1; const float y = 262 + step * float(row), d = h * 0.38f, w = std::min(860.0f, rim(y + h) - X0 - 60 - (this1 ? d + 44 : 0.0f)); const Slide s(-420, 0, in(1 + row)); plank(X0, y, w, h, this1); push(this1 ? 12 * (1 - chosen(0.2)) : 0, 0, 1);
            const float cx = X0 + d + 52, cy = y + h / 2; const Color c = this1 ? kWhite : t.v1; const int sign = learns ? (k == 1 ? 2 : k == 2 ? 1 : k) : k; // go on, onward, again, out
            if (sign == 0) shape({{cx - 14, cy - 22}, {cx + 22, cy}, {cx - 14, cy + 22}}, c); else if (sign == 1) { shape({{cx - 24, cy - 20}, {cx + 2, cy}, {cx - 24, cy + 20}}, c); shape({{cx + 2, cy - 20}, {cx + 28, cy}, {cx + 2, cy + 20}}, c); }
            else if (sign == 2) { srpaint::arc(cx, cy, 23, 8, -40.0f, 230.0f, c); const float g = 230.0f * 0.0174533f, ax = cx + 19 * std::cos(g), ay = cy + 19 * std::sin(g); shape({{ax + 13, ay - 12}, {ax - 11, ay + 1}, {ax + 9, ay + 16}}, c); }
            else { box(cx - 22, cy - 24, 26, 48, kNone, c, 5, 3); shape({{cx - 6, cy - 5}, {cx + 12, cy - 5}, {cx + 12, cy + 5}, {cx - 6, cy + 5}}, c); shape({{cx + 10, cy - 15}, {cx + 28, cy}, {cx + 10, cy + 15}}, c); }
            const float x = X0 + d + 108, room = w + d - (x - X0) - 44; fitted(x, y + 28, T(learns ? lesson[k] : race[k]), 32, room, kWhite); fitted(x - 13, y + 76, T(learns ? whyLesson[k] : why[k]), 16.5f, room, this1 ? t.vl : soft()); pop(); if (this1) arrows(X0 + w + 14, y, 66, h); ++row;
        }
        { const Slide s(0, 160, in(5)); const float y = 872; keycap(X0 + 32, y, 62, 46, "F1"); fitted(X0 + 116, y + 2, T("Imagem, clima, controles e volumes"), 19, 640, kWhite); fitted(X0 + 116, y + 34, T("Aperte F1 a qualquer hora, at\u00E9 no meio da corrida"), 15.5f, 640, soft()); }
        keysOf(learns && lockedAt(open, 0) ? "" : T("Continuar"), T("Confirmar"));
    }
    // The page before the race: the track goes by behind it.
    void startMenu(const Place &p)
    {
        auto f = split(p.facts, '|'); f.resize(10); const bool cup = p.window[0] == 'C', two = f[1] == "1"; const Theme &t = two ? kThGreen : cup ? kThRed : kThBlue; g_th = &t; const float l = leftEdge() - 4, r = rightEdge() + 4, top = topEdge() - 4, low = 1084 - topEdge();
        srpaint::ramp({l, top}, {r, top}, {r, 250}, {l, 250}, {5, 7, 18, 216}, {5, 7, 18, 0}); srpaint::ramp({l, 600}, {r, 600}, {r, low}, {l, low}, {5, 7, 18, 0}, {5, 7, 18, 244});
        const int n = f[2].empty() ? 0 : [&] { size_t k = f[2].size(); while (k > 0 && f[2][k - 1] >= '0' && f[2][k - 1] <= '9') --k; return std::clamp(std::atoi(f[2].c_str() + k) - 1, 0, srroom::kTrackKinds - 1); }(); if (n > kFirstSpace && std::atoi(f[5].c_str()) > 1) f[5] = "1"; /* the long ones in space: one lap */ std::string mirror; if (const size_t at = f[7].find(" ("); at != std::string::npos) { mirror = f[7].substr(at + 2); if (const size_t e = mirror.find(')'); e != std::string::npos) mirror.erase(e); f[7].erase(at); } /* the class says "4 (mirror)": too long for its box, so it stands up there */
        named(f[3].empty() || n >= kFirstSpace ? std::string(kTracks[n]) : f[3], cup ? f[8] + (f[9].empty() ? "" : " \u00B7 " + F("Corrida {0}", f[9])) : modeName(f[0]) + (g_loadHow.empty() ? "" : " \u00B7 " + g_loadHow) + (mirror.empty() ? "" : " \u00B7 " + mirror), 1100);
        const bool ally = cup && !two, alone = f[0] == "TimeTrial"; const char *const what[] = {"Come\u00E7ar corrida", "Alian\u00E7as"}, *const why[] = {"Todos na largada", "Combine ajuda com outro piloto"}; const int on = std::clamp(p.item, 1, ally ? 2 : 1) - 1;
        for (int k = 0; k < (ally ? 2 : 1); ++k)
        {
            const bool this1 = k == on; const float h = 112, y = (ally ? 716.0f : 846.0f) + 130.0f * float(k), w = this1 ? 640.0f : 600.0f, d = h * 0.38f; const Slide s(-520, 0, in(1 + k)); plank(X0, y, w, h, this1); push(this1 ? 12 * (1 - chosen(0.2)) : 0, 0, 1); const float cx = X0 + d + 58, cy = y + h / 2; const Color c = this1 ? kWhite : t.v1;
            if (k == 0) srpaint::emblem(srpaint::Flags, cx, cy, 33, c); else icon(IPair, cx, cy, 30, c);
            fitted(X0 + d + 116, y + 27, T(what[k]), 32, w - 190, kWhite); fitted(X0 + d + 103, y + 73, T(alone ? "S\u00F3 voc\u00EA e o rel\u00F3gio" : why[k]), 16.5f, w - 190, this1 ? t.vl : soft()); pop(); if (this1) arrows(X0 + w + 14, y, 66, h);
        }
        // What the track is like.
        std::string laps = f[5]; while (laps.size() > 1 && laps[0] == '0') laps.erase(0, 1); if (laps.empty() || laps[0] == '-') laps = "-"; const double best = std::atof(f[6].c_str()); std::string record = "-"; if (best > 0) { char b[40]; std::snprintf(b, sizeof(b), "%d'%05.2f", int(best / 60), std::fmod(best, 60.0)); record = b; }
        const std::pair<const char *, std::string> all[] = {{"Comprimento", f[4]}, {"Voltas", laps}, {"Recorde", record}, {"Categoria", f[7]}}; const Slide s(0, 190, in(3)); track(n, alone ? 1056.0f : 860.0f, 858, 176);
        for (int k = alone ? 1 : 0; k < 4; ++k) { const auto &[head, value] = all[alone && k == 1 ? 0 : k]; const float w = 176, h = 96, x = 1056 + 196.0f * float(k), y = 906; srpaint::slat(x, y, w, h, {16, 18, 34, 226}, {26, 29, 50, 226}, mixed(t.v1, 60, 0.5f), 1.8f); srpaint::shape({{x + h * 0.38f + 14, y + 1}, {x + h * 0.38f + 74, y + 1}, {x + h * 0.38f + 72, y + 6}, {x + h * 0.38f + 12, y + 6}}, t.v1); const float m = x + w / 2 + h * 0.19f; fitted(m + 8, y + 23, T(head), 14.5f, w - 26, soft(), Plain, 'c'); fitted(m - 9, y + 53, value, 25, w - 28, kWhite, Slanted, 'c'); }
        keysOf("", T("Confirmar"));
    }
    // A question of the game's own: its words, its answers. q: how far it has come.
    std::vector<std::string> broken(const std::string &t, float cap, float wide)
    {
        std::vector<std::string> o; std::string line; for (size_t at = 0; at < t.size();) { size_t e = t.find(' ', at); if (e == std::string::npos) e = t.size(); const std::string word = t.substr(at, e - at), next = line.empty() ? word : line + " " + word; if (!word.empty()) { if (!line.empty() && srpaint::width(next, cap) > wide) { o.push_back(line); line = word; } else line = next; } at = e + 1; } if (!line.empty()) o.push_back(line); return o;
    }
    void question(const Place &p, float q)
    {
        const Theme &t = p.ask[0].find("Continue") != std::string::npos ? kThBlue : kThRed; const Theme *const keep = g_th; g_th = &t; const int n = std::max(1, int(p.ask.size()) - 3), on = std::clamp(p.answer, 0, n - 1); const auto lines = broken(p.ask[2], 23, 700); const float w = 1010, bh = 84, step = 100, h = 186 + 40.0f * float(lines.size()) + step * float(n) + 92, x = 960 - w / 2, y = 540 - h / 2, d = 26;
        static int seen = -1; static double moved = 0.0; if (seen != on) { seen = on; moved = now(); } srpaint::veil(static_cast<unsigned char>(176 * q)); push(0, 46 * (1 - q), q, 0.95f + 0.05f * q, 960, 540); const P all[] = {{x + d, y}, {x + w + d, y}, {x + w - d, y + h}, {x - d, y + h}}, band[] = {{x + d, y}, {x + w + d, y}, {x + w + d - 0.4f, y + 8}, {x + d - 0.4f, y + 8}};
        srpaint::shape(all, 4, {0, 0, 0, 190}, {0, 0, 0, 190}, kNone, 0, 46); srpaint::shape(all, 4, {28, 30, 52, 252}, {11, 12, 24, 252}, mixed(t.v1, 50, 0.45f), 2); srpaint::shape(band, 4, faded(t.gl, 0.9f), faded(t.gl, 0.9f), kNone, 0, 16); srpaint::shape(band, 4, t.v1, t.v1);
        P r[40]; const float cx = x + 122, cy = y + 114; for (int i = 0; i < 40; ++i) { const float a = 6.2831853f * float(i) / 40.0f; r[i] = {cx + 50 * std::cos(a), cy + 50 * std::sin(a)}; } glass(r, 40, t.v1, 80); text(cx, cy - 24, "?", 48, kWhite, Plain, 'c');
        fitted(x + 206, y + 62, p.ask[1], 34, 740, kWhite, Slanted); for (size_t k = 0; k < lines.size(); ++k) text(x + 200, y + 124 + 40.0f * float(k), lines[k], 23, {222, 228, 244, 255});
        const float y0 = y + 158 + 40.0f * float(lines.size()); for (int k = 0; k < n; ++k) { const bool this1 = k == on; const float Y = y0 + step * float(k), X = x + 186 - 5.0f * float(k), W = this1 ? 610.0f : 570.0f; plank(X, Y, W, bh, this1); fitted(X + bh * 0.38f + 44 + (this1 ? 10 * float(std::clamp((now() - moved) / 0.14, 0.0, 1.0)) : 0.0f), Y + bh / 2 - 15, k + 3 < int(p.ask.size()) ? p.ask[size_t(k + 3)] : std::string(T("Confirmar")), 30, W - 90, kWhite); if (this1) arrows(X + W + 14, Y, 62, bh); }
        const float b = button(x + w - 44, y + h - 68, T("Confirmar"), Ok, 'r'); if (n > 1) button(x + w - 44 - b - 26, y + h - 68, T("Voltar"), Back, 'r'); pop(); g_th = keep;
    }
    Skin skinOf(const Place &p, Skin before)
    {
        if ((p.window == "GameGloryCamPanWindow" || p.window == "ChampionshipGlorycamWindow") && !p.left && g_told && srcfg::get().modern) return KStart;
        if (pausing(p) && g_told && srcfg::get().modern)
        {
            // It goes when the race does; out of the race the page of the load comes at once.
            static double gone = 0.0; if (!p.going) gone = now(); if (p.going && now() - gone < 8.0) return KLoad; return !p.left || !p.notice.empty() ? KPause : KNone;
        }
        if (p.window == "LoadingScreen" && before != KTitle && g_told && srcfg::get().modern)
        {
            // The first load ends with its page of advice, which waits for the person; the second when that is closed. Without the page there is only a moment more, should no other window say so.
            static int turn = -1; static double over = 0.0; if (turn != p.turn) { turn = p.turn; g_loadsWere = srLoadsOver(); over = 0.0; } const unsigned n = srLoadsOver() - g_loadsWere; if (n == 0 || (n == 1 && p.tip)) { over = now(); return KLoad; }
            return now() - over < (n == 1 ? 1.6 : 0.4) ? KLoad : KNone;
        }
        if (!g_told || !srcfg::get().modern || p.window.empty() || srRacing() || srRaceOn()) return KNone;
        static const struct { const char *window; Skin skin; } all[] = {{"LanguageSelectWindow", KFlags}, {"LoadProfileWindow", KTitle}, {"PressStartWindow", KTitle}, {"MainMenuWindow", KMain}, {"SinglePlayerMenuWindow", KOne}, {"MultiPlayerMenuWindow", KTwo}, {"SpeedSelectionMenuWindow", KClass}, {"ChampionshipSelectionMenuWindow", KCups}, {"OptionsMenuWindow", KOptions}, {"OptionsSettingsMenuWindow", KSettings}, {"OptionsAudioMenuWindow", KAudio}, {"OptionsGameMenuWindow", KGame}, {"OptionsMoviesMenuWindow", KFilms}, {"TutorialModeMenuWindow", KLearn}, {"TutorialMenuWindow", KLessons}, {"TutorialAdvancedMenuWindow", KLessons}, {"TrackSelectionMenuWindow", KTracks}, {"TrackSelectionPage2MenuWindow", KRoutes}, {"CarSelectionMenuWindow", KCars}, {"ConfirmCharacterWindow", KSure}};
        for (const auto &a : all) if (p.window == a.window) return a.skin;
        return p.window == "LoadingScreen" && before == KTitle ? KTitle : KNone;
    }
    void paintSkin(Skin s, const Place &p)
    {
        switch (s)
        {
        case KFlags: flagsMenu(p); break; case KTitle: titleMenu(p, p.window == "PressStartWindow"); break; case KMain: mainMenu(p); break; case KOne: oneMenu(p); break; case KTwo: twoMenu(p); break; case KClass: classMenu(p); break; case KCups: cupsMenu(p); break;
        case KOptions: optionsMenu(p); break; case KSettings: settingsMenu(p); break; case KAudio: audioMenu(p); break; case KGame: gameMenu(p); break; case KFilms: filmsMenu(p); break; case KLearn: learnMenu(p); break; case KLessons: lessonsMenu(p); break; case KTracks: tracksMenu(p); break; case KRoutes: routesMenu(p); break; case KCars: carsMenu(p); break; case KSure: sureMenu(p); break; case KLoad: loadMenu(p); break; case KPause: pauseMenu(p); break; case KStart: startMenu(p); break; default: break;
        }
        srglobe::dress({}); 
    }
    void copyOf(const float (&at)[4], int height) // a wide picture has its panels closer to the middle
    {
        float r[4]; srview::where(r); const float in = std::min(1.0f, (srcfg::wideLayout() ? 16.0f / 9.0f : 4.0f / 3.0f) / srcfg::gameAspect()), k = r[2] / 640.0f * in, q = r[3] / 480.0f;
        srpaint::hold(int(r[0] + r[2] * 0.5f + (at[0] - 320.0f) * k), int(r[1] + at[1] * q), int(at[2] * k), int(at[3] * q), height);
    }
    constexpr float kTips[4] = {75.6f, 172.6f, 489.2f, 293.4f}; // where its page of advice lies
    constexpr float kNotice[4] = {75.6f, 92.6f, 489.2f, 293.4f}; // where the game's small windows lie in its picture of 640 x 480
    Skin g_skin = KNone; Place g_skinPlace; std::atomic<bool> g_dressed{false};
    Color inkOf(Skin s) { switch (s) { case KOne: case KCups: case KTracks: case KRoutes: return kThBlue.v0; case KClass: case KTwo: return kThGreen.v0; case KOptions: case KSettings: case KAudio: case KGame: case KFilms: return kThOrange.v0; case KLearn: case KLessons: return kThTeal.v0; default: return kThRed.v0; } }
    // Over the game's own menu; gives back whether it did.
    bool skins(int width, int height)
    {
        static const bool raw = std::getenv("SR_RAWMENU") != nullptr; if (raw) return false; // for the tests: the game's own picture
        const Place p = place(); Skin s = skinOf(p, g_skin); const bool own = srcfg::get().modern && p.notice == "SystemBasic" && p.ask.size() > 2; if (s != KNone && !srglobe::ready()) s = KNone; g_byKeys = -1; srpaint::measure(width, height);
        // A small window of the game's own (a question, a notice) is taken from the game's picture as it is and laid over ours.
        const bool asks = !own && s != KNone && !p.notice.empty() && p.notice != "SystemSaving"; if (asks) copyOf(kNotice, height);
        const bool tips = s == KLoad && p.tip; if (tips) copyOf(p.advice[3].empty() ? kTips : kPicture, height); const bool taught = s == KNone && srcfg::get().modern && p.help == "TutorialHelp" && p.advisor == p.help && !p.advice[3].empty(); if (taught && !own) copyOf(kTaught, height);
        if (s != KNone && s != KLoad) g_learning = s == KLessons || (s == KPause && p.window[1] == 'u');
        if (s == KLoad && g_skin != KLoad)
        {
            const auto facts = split(g_skinPlace.facts); const bool goes = g_skin == KSure; g_loadCup = goes && facts.size() > 1 && facts[1] == "Championship"; g_loadTrack = goes && facts.size() > 1 && facts[1] != "Championship" ? trackAt(p) : -1; g_loadCar = goes ? castOf()[size_t(castAt(g_takes[0].empty() ? p.driver : g_takes[0]))] : g_learning ? 0 : -1; g_loadNew = g_loadPlain = false;
            if (g_loadCar < 0) { foresee(); g_loadCar = g_nextCar; g_loadNew = g_nextNew; g_nextCar = -1; const uint32_t c_ = standsIn(g_loadCar, g_loadNew); g_loadPlain = c_ && !srgarage::there(44, g_loadCar, c_); if (g_loadPlain) g_loadNew = false; std::fprintf(stderr, "[menu] loading shows %d%s%s\n", g_loadCar, g_loadNew ? ", new" : "", g_loadPlain ? ", its picture" : ""); } // not ready: its picture, which always is
            const char c = p.length.empty() ? 's' : char(std::tolower(p.length[0])); g_loadHow = trackAt(p) >= kFirstSpace ? std::string(routeOf(trackAt(p), p.way == "reverse" ? 3 : 0)) : std::string(T(c == 'm' ? "M\u00E9dio" : c == 'l' ? "Longo" : "Curto")) + (p.way == "reverse" ? std::string(", ") + T("ao contr\u00E1rio") : std::string());
        }
        if (tips && !g_tipped) g_selAt = now(); g_tipped = tips;
        const bool other = s != g_skin || (s != KNone && (p.window != g_skinPlace.window) && s != KTitle && s != KLoad);
        if (other)
        {
            std::fprintf(stderr, "[menu] %s\n", s == KNone ? "of the game" : p.window.c_str());
            if (g_skin != KNone && g_skin != KPause && g_skin != KStart) { srpaint::begin(width, height); paintSkin(g_skin, g_skinPlace); srpaint::end(); leaves(width, height, SModes); g_wipeInk = inkOf(s == KNone ? g_skin : s); } else g_sceneAt = now();
            if (s == KNone) rest(); g_selAt = now(); g_skin = s;
        }
        else if (p.item != g_skinPlace.item || p.flag != g_skinPlace.flag || p.track != g_skinPlace.track || p.length != g_skinPlace.length || p.way != g_skinPlace.way || p.driver != g_skinPlace.driver) { g_selAt = now(); if (p.driver != g_skinPlace.driver) { const float d = std::remainder(float(castAt(p.driver) - castAt(g_skinPlace.driver)), 25.0f); g_way = d < 0 ? -1 : 1; } }
        static double opened = 0.0; static bool open = false; if (own != open) { open = own; opened = now(); }
        g_skinPlace = p; g_dressed = s != KNone; static double learnt = 0.0; static bool learns = false; if (taught != learns) { learns = taught; learnt = now(); }
        if (s == KNone) { if (!own && !taught) return false; srpaint::begin(width, height); if (taught) { g_th = &kThTeal; adviceBox(p, 200, 196, 1520, 690, false, float(since(learnt, 0.0, 0.25))); } if (own) question(p, float(since(opened, 0.0, 0.16))); srpaint::end(); return true; }
        srpaint::begin(width, height); if (s != KTitle) srpaint::near(0); paintSkin(s, p); if (s == KPause) { foresee(); standing(44, g_nextCar, 9000, 9000, 980, 1, 0, g_nextNew); }
        static double asked = 0.0; static bool was = false; if (asks != was) { was = asks; asked = now(); }
        if (asks) { const float q = float(since(asked, 0.0, 0.16)); veil(static_cast<unsigned char>(168 * q)); srpaint::held(0, 60 * (1 - q), 0, 0.0745f, 0.086f, 0.042f, 0.072f, q); }
        if (own) question(p, float(since(opened, 0.0, 0.16)));
        srpaint::end(); return true;
    }
