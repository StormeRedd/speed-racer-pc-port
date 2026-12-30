    // sr_lobby_keys.inl, a part of sr_lobby.cpp: the keys and the buttons of the controllers as light on dark glass, with the letters, the signs and the colours everybody knows.
    constexpr Color kKeyLight{196, 208, 236, 255};
    Color blend(Color a, Color b, float t) { const auto one = [t](unsigned char u, unsigned char v) { return static_cast<unsigned char>(float(u) * (1.0f - t) + float(v) * t); }; return {one(a.r, b.r), one(a.g, b.g), one(a.b, b.b), a.a}; }
    Color thin(Color c, float a) { c.a = static_cast<unsigned char>(float(c.a) * a); return c; }
    void glass(const P *p, int n, Color c, float h)
    {
        srpaint::shape(p, n, thin(c, 0.62f), thin(c, 0.62f), kNone, 0.0f, std::max(5.0f, h * 0.20f));
        srpaint::shape(p, n, blend({22, 24, 40, 255}, c, 0.30f), blend({10, 11, 22, 255}, c, 0.10f), blend(c, kPure, 0.20f), std::max(1.7f, h * 0.05f));
    }
    int rounded(P (&p)[24], float x, float y, float w, float h, float r, float lean) // it leans about its middle
    {
        const float cx[4] = {x + w - r, x + w - r, x + r, x + r}, cy[4] = {y + r, y + h - r, y + h - r, y + r}; int n = 0;
        for (int k = 0; k < 4; ++k) for (int i = 0; i < 6; ++i) { const float a = (-90.0f + 90.0f * float(k) + 18.0f * float(i)) * 0.0174533f, X = cx[k] + r * std::cos(a), Y = cy[k] + r * std::sin(a); p[n++] = {X + (y + h / 2 - Y) * lean, Y}; }
        return n;
    }
    bool isArrow(const std::string &n) { return n.size() == 1 && std::strchr("<>^v", n[0]); }
    float keyWide(const std::string &n, float h) { return isArrow(n) || srpaint::count(n) == 1 ? h * 1.12f : srpaint::width(n, h * 0.40f) + h * 0.70f + (n == "Enter" ? h * 0.66f : 0.0f); }
    void keycap(float x, float y, float w, float h, const std::string &n, Color c = kKeyLight)
    {
        P p[24]; glass(p, rounded(p, x, y, w, h, std::min(9.0f, h * 0.20f), 0.17f), c, h); const float m = y + h / 2, low = y + h, d = -h * 0.17f * 0.46f;
        srpaint::shape({{x + d + w * 0.25f, low - h * 0.10f}, {x + d + w * 0.75f, low - h * 0.10f}, {x + d + w * 0.75f, low - h * 0.035f}, {x + d + w * 0.25f, low - h * 0.035f}}, blend(c, kPure, 0.6f));
        if (isArrow(n))
        {
            const float r = h * 0.22f, cx = x + w / 2, dx = n[0] == '<' ? -1.0f : n[0] == '>' ? 1.0f : 0.0f, dy = n[0] == '^' ? -1.0f : n[0] == 'v' ? 1.0f : 0.0f; const auto at = [&](float u, float v) { return P{cx + (dx * u - dy * v) * r, m + (dy * u + dx * v) * r}; };
            shape({at(1.0f, 0), at(-0.05f, 0.95f), at(-0.05f, -0.95f)}, kWhite); shape({at(0.0f, 0.34f), at(-0.95f, 0.34f), at(-0.95f, -0.34f), at(0.0f, -0.34f)}, kWhite); return;
        }
        if (n == "Enter") // its sign, as on the key
        {
            const float cap = h * 0.36f, k = h * 0.20f, all = k * 2.6f + h * 0.20f + srpaint::width(n, cap), X = x + (w - all) / 2 + k * 1.4f, t = k * 0.20f;
            shape({{X + k * 1.0f, m - k}, {X + k * 1.0f + 2 * t, m - k}, {X + k * 1.0f + 2 * t, m + k * 0.3f + t}, {X + k * 1.0f, m + k * 0.3f + t}}, kWhite); shape({{X - k * 0.4f, m + k * 0.3f - t}, {X + k * 1.0f + 2 * t, m + k * 0.3f - t}, {X + k * 1.0f + 2 * t, m + k * 0.3f + t}, {X - k * 0.4f, m + k * 0.3f + t}}, kWhite);
            shape({{X - k * 1.4f, m + k * 0.3f}, {X - k * 0.35f, m - k * 0.42f}, {X - k * 0.35f, m + k * 1.02f}}, kWhite); text(X + k * 1.2f + h * 0.22f, m - cap / 2, n, cap); return;
        }
        float cap = h * (srpaint::count(n) == 1 ? 0.46f : 0.40f); while (cap > 7 && srpaint::width(n, cap) > w - h * 0.24f) cap -= 0.25f; text(x + w / 2, m - cap / 2, n, cap, kWhite, Plain, 'c');
    }
    constexpr int kCircle = 100, kSelect = 101;
    void roundkey(float x, float y, float r, bool xbox, int k)
    {
        const Color c = k == Ok ? (xbox ? Color{98, 222, 86, 255} : Color{108, 160, 255, 255}) : k == Back ? (xbox ? Color{255, 206, 50, 255} : Color{70, 226, 170, 255}) : k == Square ? (xbox ? Color{64, 150, 255, 255} : Color{255, 120, 205, 255}) : k == kCircle ? (xbox ? Color{255, 72, 70, 255} : Color{255, 84, 92, 255}) : kKeyLight, ink = blend(c, kPure, 0.80f);
        P p[40]; for (int i = 0; i < 40; ++i) { const float a = 6.2831853f * float(i) / 40.0f; p[i] = {x + r * std::cos(a), y + r * std::sin(a)}; } glass(p, 40, c, r * 1.7f); if (r > 23.0f) srpaint::arc(x, y, r * 0.80f, std::max(0.8f, r * 0.03f), 0.0f, 360.0f, thin(c, 0.45f)); const float e = r * 0.36f, t = r * 0.095f;
        if (k == Start) { for (const float v : {-1.0f, 0.0f, 1.0f}) box(x - r * 0.38f, y + v * r * 0.27f - r * 0.055f, r * 0.76f, r * 0.11f, ink); return; }
        if (k == kSelect) { if (xbox) { box(x - r * 0.40f, y - r * 0.36f, r * 0.48f, r * 0.44f, kNone, ink, t * 1.4f); box(x - r * 0.08f, y - r * 0.08f, r * 0.48f, r * 0.44f, kNone, ink, t * 1.4f); } else for (const float v : {-1.0f, 0.0f, 1.0f}) shape({{x + v * r * 0.42f - t * 0.8f, y - r * 0.32f}, {x + v * r * 0.42f + t * 0.8f, y - r * 0.32f}, {x + v * r * 0.26f + t * 0.8f, y + r * 0.32f}, {x + v * r * 0.26f - t * 0.8f, y + r * 0.32f}}, ink); return; }
        if (xbox) { const float cap = r * 0.84f; text(x, y - cap / 2, k == Ok ? "A" : k == Back ? "Y" : k == kCircle ? "B" : "X", cap, ink, Plain, 'c'); return; }
        if (k == Ok) for (const float s : {1.0f, -1.0f}) shape({{x - e - t, y - s * e + t * s}, {x - e + t, y - s * e - t * s}, {x + e + t, y + s * e - t * s}, {x + e - t, y + s * e + t * s}}, ink);
        else if (k == kCircle) { P c2[32]; for (int i = 0; i < 32; ++i) { const float a = 6.2831853f * float(i) / 32.0f; c2[i] = {x + r * 0.42f * std::cos(a), y + r * 0.42f * std::sin(a)}; } srpaint::shape(c2, 32, kNone, kNone, ink, t * 1.9f); }
        else if (k == Square) box(x - e, y - e, 2 * e, 2 * e, kNone, ink, t * 1.9f);
        else shape({{x, y - r * 0.50f}, {x + r * 0.46f, y + r * 0.30f}, {x - r * 0.46f, y + r * 0.30f}}, kNone, ink, t * 1.9f);
    }
    void padcap(float x, float y, float w, float h, const std::string &n, bool left) { P p[24]; glass(p, rounded(p, x, y, w, h, h * 0.30f, left ? 0.16f : -0.16f), kKeyLight, h); const float cap = h * 0.42f; text(x + w / 2, y + (h - cap) / 2, n, cap, kWhite, Plain, 'c'); }
    // A plate with what to press for it, as the person's own device shows it. Gives back its width.
    float button(float x, float y, const std::string &t, Key k, char side = 'l', Color color = kDark)
    {
        const std::string kind = device(); const bool keys = kind == "teclado", xbox = kind == "xbox", round = !keys && (k == Ok || k == Back || k == Square || k == Start);
        static const int inputs[Keys] = {srcfg::Up, srcfg::Down, srcfg::Left, srcfg::Right, srcfg::Cross, srcfg::Triangle, srcfg::Square, srcfg::Start, srcfg::L1, srcfg::L2, srcfg::R1, srcfg::R1};
        std::string name;
        if (keys) name = k == Ok ? "Enter" : k == Back ? "Esc" : k == Start ? "R" : k == L1 ? "T" : k == Version && versionKeyFree() ? "V" : keyName(srcfg::get().keys[inputs[k]]);
        else if (!round) name = k == L1 ? (xbox ? "LB" : "L1") : k == L2 ? (xbox ? "LT" : "L2") : k == R1 || k == Version ? (xbox ? "RB" : "R1") : "?";
        const float cap = 17, nw = round ? 36.0f : keys ? keyWide(name, 34) : 50.0f, w = srpaint::width(t, cap) + 58.0f + nw;
        if (side == 'r') x -= w;
        plate(x, y, w, 46, color); text(x + 26, y + 14, t, cap);
        if (round) roundkey(x + w - 32, y + 23, 18, xbox, k); else if (keys) keycap(x + w - nw - 13, y + 6, nw, 34, name); else padcap(x + w - nw - 14, y + 7, nw, 32, name, k != R1 && k != Version);
        return w;
    }
