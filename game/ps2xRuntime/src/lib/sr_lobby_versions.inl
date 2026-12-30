    // sr_lobby_versions.inl, a part of sr_lobby.cpp: a car that can be had in two versions, the one of the game and a more modern one.
    // One key opens the two side by side; what is chosen stays, for the races alone and for those with others.
    int g_versionRow = 0, g_versionCar = 0; double g_versionAt = -9.0;
    bool versionKeyFree() { for (const int k : srcfg::get().keys) if (k == KEY_V) return false; return true; }
    std::string modelOf(int car, uint32_t paint) { int count; const Pilot *const all = pilots(count); return all[car].model + ((paint & srgarage::kV2) && srgarage::versions(car) ? " V2" : ""); }
    void openVersions(int car) { if (!srgarage::versions(car)) return; g_versions = true; g_versionCar = car; g_versionRow = int(newerOf(car)); g_versionAt = g_selAt = now(); }
    void closeVersions() { g_versions = false; g_release = true; } // what is still held is not for the game
    // true: the panel took what was pressed.
    bool versionKeys()
    {
        if (!g_versions) return false;
        if (hit(Left) || hit(Up)) { g_versionRow = 0; g_selAt = now(); } else if (hit(Right) || hit(Down)) { g_versionRow = 1; g_selAt = now(); }
        else if (hit(Ok)) { if (newerOf(g_versionCar) != (g_versionRow == 1)) { g_newer ^= 1u << g_versionCar; keepProfile(); std::fprintf(stderr, "[lobby] car %d: version %d chosen\n", g_versionCar, 1 + g_versionRow); } closeVersions(); }
        else if (hit(Back) || hit(Version)) closeVersions();
        for (bool &h : g_hands.hit) h = false; return true;
    }
    void versionPanel(int car, uint32_t paint)
    {
        if (!g_versions) return; const float t = since(g_versionAt, 0.0, 0.22); srpaint::veil(static_cast<unsigned char>(190 * t)); push(0, 40 * (1 - t), t, 0.94f + 0.06f * t, 960, 540);
        constexpr float x = 170, y = 170, w = 1580, h = 740, d = 26; const P all[] = {{x + d, y}, {x + w + d, y}, {x + w - d, y + h}, {x - d, y + h}}, band[] = {{x + d, y}, {x + w + d, y}, {x + w + d - 0.4f, y + 9}, {x + d - 0.4f, y + 9}};
        srpaint::shape(all, 4, {0, 0, 0, 200}, {0, 0, 0, 200}, kNone, 0, 50); srpaint::shape(all, 4, {28, 30, 52, 254}, {11, 12, 24, 254}, {150, 40, 56, 255}, 2); srpaint::shape(band, 4, {236, 34, 46, 255}, {236, 34, 46, 255});
        int count; const Pilot *const pilots_ = pilots(count); text(x + 76, y + 46, T("VERS\u00D5ES"), 40, kWhite, Slanted, 'l', true); fitted(x + 72, y + 104, F("{0}: escolha com qual carro voc\u00EA corre", pilots_[car].model), 20, 900, kPale);
        static const char *const heads[] = {"Original", "V2"}, *const says[] = {"O carro do jogo", "Futurista, com LEDs"};
        for (int k = 0; k < 2; ++k)
        {
            const bool this1 = k == g_versionRow, worn_ = int(newerOf(car)) == k; const float X = x + 58 + 744.0f * float(k), Y = y + 156, W = 716, H = 474, grow = this1 ? 8.0f * chosen(0.18) : 0.0f;
            const P card_[] = {{X + 16 - grow, Y - grow}, {X + W + 16 + grow, Y - grow}, {X + W - 16 + grow, Y + H + grow}, {X - 16 - grow, Y + H + grow}};
            if (this1) srpaint::shape(card_, 4, {255, 46, 58, 110}, {255, 46, 58, 110}, kNone, 0, 34); srpaint::shape(card_, 4, this1 ? Color{74, 24, 40, 255} : Color{30, 32, 54, 255}, this1 ? Color{26, 14, 30, 255} : Color{16, 17, 32, 255}, this1 ? Color{255, 74, 84, 255} : Color{70, 74, 104, 255}, this1 ? 4.0f : 2.0f);
            srpaint::glow(X + W / 2, Y + 220, 300, 150, k ? Color{255, 50, 60, this1 ? static_cast<unsigned char>(90) : static_cast<unsigned char>(50)} : Color{120, 150, 255, this1 ? static_cast<unsigned char>(80) : static_cast<unsigned char>(44)});
            if (!srgarage::show(46 + k, car, k ? paint | srgarage::kV2 : paint & ~srgarage::kV2, srgarage::Low, 0, X + 18, Y + 6, W - 36, (W - 36) * 0.5625f, this1 ? 1.0f : 0.82f)) waitsAt(X + W / 2, Y + 200, 16);
            fitted(X + 44, Y + H - 82, T(heads[k]), 34, 300, kWhite, Slanted, 'l', true); fitted(X + 42, Y + H - 36, T(says[k]), 18, 420, this1 ? kBright : kPale); if (worn_) { tick(X + W - 218, Y + H - 50, 13, {120, 240, 120, 255}); fitted(X + W - 192, Y + H - 59, T("Em uso"), 18, 160, {150, 246, 150, 255}); }
        }
        button(x + 60, y + h - 70, T("Voltar"), Back); button(x + w - 60, y + h - 70, T("Escolher"), Ok, 'r', Color{206, 28, 40, 255}); pop();
    }
