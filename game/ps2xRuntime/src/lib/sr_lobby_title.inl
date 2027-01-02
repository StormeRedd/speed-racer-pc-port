    // sr_lobby_title.inl, a part of sr_lobby.cpp: the title of a player, which stands under the nick in the rooms, and how it is written. All of it fits in one
    // number, which goes along with the nick: 6 bits which one (0 none), 4 the style, 5 the first colour, 5 the second.
    constexpr int kTitles = 20; const char *const kTitleOf[kTitles + 1] = {"Sem t\u00EDtulo", "Rei da Velocidade", "P\u00E9 de Chumbo", "Turbo Insano", "Fantasma da Pista", "Lenda das Quatro Rodas", "Driftador Nato", "Mestre do Mach 6", "Perigo sobre Rodas", "Asfalto \u00E9 Meu", "Ultrapassagem Mortal",
        "Piloto de Outro Mundo", "Lorde do Nitro", "Cora\u00E7\u00E3o de Motor", "Ca\u00E7ador de P\u00F3dios", "Rei do Retrovisor", "Asfalto Selvagem", "O \u00DAltimo na Freada", "Rel\u00E2mpago sobre Rodas", "Lenda do Corredor X", "Sem Freio, Sem Medo"};
    const char *const kFlairOf[srpaint::kFlairs] = {"Liso", "Neon", "Degrad\u00EA", "Metal", "Fogo", "Gelo", "Arco-\u00EDris", "Brilho", "Neon duplo", "Neon vazado", "Letreiro", "Neon el\u00E9trico", "Ouro", "Holograma", "Quadrinhos", "Velocidade"};
    static_assert(srpaint::kFlairs <= 16); // four bits
    constexpr int kTones = 16; constexpr Color kTone[kTones] = {{245, 247, 252, 255}, {255, 206, 64, 255}, {255, 146, 38, 255}, {255, 74, 56, 255}, {255, 92, 158, 255}, {236, 84, 240, 255}, {166, 104, 255, 255}, {98, 122, 255, 255}, {58, 168, 255, 255}, {64, 226, 255, 255}, {52, 232, 186, 255}, {92, 228, 96, 255}, {186, 240, 62, 255}, {255, 238, 96, 255}, {184, 196, 218, 255}, {224, 154, 96, 255}};
    struct Title { int which = 0, style = 1, one = 9, two = 6; };
    uint32_t packed(const Title &t) { return t.which <= 0 ? 0u : uint32_t(t.which) | uint32_t(t.style) << 6 | uint32_t(t.one) << 10 | uint32_t(t.two) << 15; }
    Title opened(uint32_t v) { Title t; if (const int w = int(v & 63u); w >= 1 && w <= kTitles) { t.which = w; t.style = int(v >> 6 & 15u) % srpaint::kFlairs; t.one = int(v >> 10 & 31u) % kTones; t.two = int(v >> 15 & 31u) % kTones; } return t; } // (whatever another computer says)
    bool coloured(int style) { return style != srpaint::Fire && style != srpaint::Ice && style != srpaint::Rainbow && style != srpaint::Gold; }
    bool twoColoured(int style) { return style == srpaint::Blend || style == srpaint::Twin || style == srpaint::Holo || style == srpaint::Comic || style == srpaint::Rush; }
    // Writes it, no wider than that; how wide it got. y: the top of the capitals.
    float titled(float x, float y, uint32_t v, float cap, float wide, char at = 'l')
    {
        const Title t = opened(v); if (!t.which) return 0.0f; const std::string words = T(kTitleOf[t.which]); const float s = smaller(words, cap, wide, Slanted);
        return srpaint::flair(x, y + (cap - s) / 2, words, s, t.style, kTone[t.one], kTone[t.two], now(), at);
    }
    Title g_trying; int g_titleRow = 0; // 0 the titles, 1 the style, 2 and 3 the colours
    void titleScreen()
    {
        Title &t = g_trying; int &row = g_titleRow; const int rows = !t.which ? 1 : !coloured(t.style) ? 2 : twoColoured(t.style) ? 4 : 3; row = std::min(row, rows - 1); constexpr int across = 3, down = 7;
        if (row == 0)
        {
            int c = t.which % across, r = t.which / across;
            if (hit(Left)) c = (c + across - 1) % across;
            if (hit(Right)) c = (c + 1) % across;
            if (hit(Up)) { if (r > 0) --r; else if (rows > 1) row = rows - 1; }
            if (hit(Down)) { if (r + 1 < down) ++r; else if (rows > 1) row = 1; }
            t.which = r * across + c;
        }
        else
        {
            if (hit(Up)) { if (row == 1 && t.style >= 8) t.style -= 8; else --row; } else if (hit(Down)) { if (row == 1 && t.style < 8) t.style += 8; else row = (row + 1) % rows; } // (the styles stand in two lines)
            int &value = row == 1 ? t.style : row == 2 ? t.one : t.two; const int most = row == 1 ? int(srpaint::kFlairs) : kTones;
            if (row > 0) { if (hit(Left)) value = (value + most - 1) % most; if (hit(Right)) value = (value + 1) % most; }
        }
        behind(kProfile); dim(150); const Pop window; constexpr float L = 240, W = 1440; popup(L, 66, W, 950, T("T\u00CDTULO DE JOGADOR"));
        { // as the others will see it
            constexpr float y = 156, h = 104; srpaint::slat(L + 60, y, W - 160, h, kD0, {66, 38, 128, 255}, kSun, 3); visage(myLooks(), L + 118, y + 14, 76);
            const uint32_t v = packed(t); fitted(L + 226, y + (v ? 20.0f : 40.0f), g_nick, 25, 560, kWhite, Slanted); titled(L + 218, y + 60, v, 23, 640); fitted(L + W - 118, y + 44, T("\u00C9 assim que te veem na sala"), 15, 420, kPale, Plain, 'r');
        }
        for (int k = 0; k <= kTitles; ++k)
        {
            constexpr float w = 420, h = 45; const float x = L + 48 + 446.0f * float(k % across), y = 280 + 52.0f * float(k / across); const bool here = k == t.which;
            if (here) slab(x, y, w, h, row == 0); else srpaint::slat(x, y, w, h, kEmpty0, kEmpty1, kEmptyLine, 1.5f);
            Title as = t; as.which = k; if (here && k) titled(x + w / 2 + 10, y + 14, packed(as), 17, w - 60, 'c'); else fitted(x + w / 2 + 10, y + 14.5f, T(kTitleOf[k]), 16, w - 60, here ? kWhite : k ? kSoftWords : kFaint, k ? Slanted : Plain, 'c');
        }
        const auto line = [&](int which, float y, const char *name, bool can, float tall = 58) { if (row == which) slab(L + 40, y, W - 96, tall, true); fitted(L + 76, y + tall * 0.5f - 8, name, 16.5f, 250, !can ? kFaint : row == which ? kWhite : kSoftWords); };
        line(1, 660, T("Estilo"), t.which > 0, 114); line(2, 782, T("Cor"), rows > 2); line(3, 848, T("Segunda cor"), rows > 3);
        for (int k = 0; k < srpaint::kFlairs; ++k)
        {
            const float x = L + 340 + 128.0f * float(k % 8), y = 668 + 51.0f * float(k / 8); const bool here = t.which && k == t.style; if (here) box(x, y, 122, 46, {90, 38, 172, 255}, kLilac, 2.5f, 8); else box(x, y, 122, 46, {16, 15, 40, 220}, kFine, 1.5f, 8);
            if (t.which) srpaint::flair(x + 61, y + 16, T(kFlairOf[k]), smaller(T(kFlairOf[k]), 14, 100, Slanted), k, kTone[t.one], kTone[t.two], now(), 'c'); else fitted(x + 61, y + 16, T(kFlairOf[k]), 14, 100, kFaint, Slanted, 'c');
        }
        for (int l = 2; l < 4; ++l) if (l < rows) for (int k = 0; k < kTones; ++k)
        {
            const float x = L + 366 + 64.0f * float(k), y = l == 2 ? 811.0f : 877.0f; const bool here = k == (l == 2 ? t.one : t.two); if (here) disc(x, y, 23, kNone, kPure, 3.0f); disc(x, y, 17.5f, kTone[k], kNone, 1.5f); if (here) tick(x, y, 10.0f, kDark);
        }
        else fitted(L + 348, l == 2 ? 803.0f : 869.0f, !t.which ? "" : !coloured(t.style) ? (l == 2 ? T("Este estilo j\u00E1 tem as cores dele") : "") : T("Este estilo usa uma cor s\u00F3"), 15, 760, kFaint);
        two(L + W - 60, 934, T("Voltar"), T("Usar este"), 230);
        if (hit(Back)) to(Screen::Profile); else if (hit(Ok)) { g_title = packed(t); keepProfile(); note(g_title ? T("T\u00EDtulo salvo. Ele aparece nas salas") : T("Voc\u00EA ficou sem t\u00EDtulo")); to(Screen::Profile); }
    }
