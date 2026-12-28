    // sr_lobby_photo.inl, a part of sr_lobby.cpp: the person's own photo is chosen from the computer and cut to the round that everybody sees.
    enum PhotoRow { PMove, PZoom, PTurn, PLight, PFrame, PGrey, POther, PhotoRows };
    bool g_moving = false; // the arrows move the photo
    // The window of Windows for choosing a file: while it is open the game waits. True: nothing else is to be looked at now.
    bool choosing()
    {
        switch (srphoto::choice())
        {
        case srphoto::Choice::Open: { dim(120); popup(560, 420, 800, 210, T("SUA FOTO")); fit(960, 520, T("Escolha a foto na janela que abriu"), 24, 720, kWhite, 'c'); fit(960, 564, T("Use o mouse. Serve JPG, PNG e outras."), 17, 720, kGrey, 'c'); return true; }
        case srphoto::Choice::Came: pick(Screen::Photo) = PZoom; g_moving = false; to(Screen::Photo); return true;
        case srphoto::Choice::Failed: note(T("N\u00E3o deu para abrir essa imagem. Tente outra.")); return true;
        default: return false;
        }
    }
    void pushPhoto(float dx, float dy, float side) // by so much of the picture on the screen, whose circle is as wide as side
    {
        const Texture2D &t = srphoto::whole(); srphoto::Edit &e = srphoto::edit(); if (!t.id) return;
        const float k = float(std::min(t.width, t.height)) / e.zoom / side, a = float(e.turn) * 3.14159265f / 180.0f, c = std::cos(a), s = std::sin(a);
        e.x -= (dx * c + dy * s) * k / float(t.width); e.y -= (-dx * s + dy * c) * k / float(t.height);
    }
    void photoScreen()
    {
        int &on = pick(Screen::Photo); srphoto::Edit &e = srphoto::edit(); constexpr float X = 446, Y = 222, W = 600, H = 460, D = 400, bx = 1092, bw = 386;
        const auto bye = [&](bool keep) { if (keep) { srphoto::save(); g_own = true; keepProfile(); note(T("Foto salva. \u00C9 assim que te veem agora")); } else srphoto::drop(); g_moving = false; to(Screen::Profile); };
        behind(kProfile); dim(150); const Pop window; popup(400, 120, 1124, 850, T("EDITAR FOTO"));
        if (!srphoto::whole().id) { bye(false); return; }
        if (choosing()) return;
        // By the keys or the pad.
        static double before = 0.0; const double t = now(); const float step = float(std::clamp(t - before, 0.0, 0.05)); before = t;
        if (g_moving) { const float by = 330.0f * step; const float dx = by * float(int(g_hands.now[Right]) - int(g_hands.now[Left])), dy = by * float(int(g_hands.now[Down]) - int(g_hands.now[Up])); if (dx != 0.0f || dy != 0.0f) pushPhoto(dx, dy, D); if (hit(Ok) || hit(Back)) { g_moving = false; for (bool &h : g_hands.hit) h = false; } }
        else
        {
            if (hit(Up)) on = (on + PhotoRows - 1) % PhotoRows;
            if (hit(Down)) on = (on + 1) % PhotoRows;
            if (const int by = hit(Left) ? -1 : hit(Right) ? 1 : 0)
                switch (on)
                {
                case PZoom: e.zoom = std::clamp(e.zoom + 0.1f * float(by), 1.0f, srphoto::kNearest); break;
                case PTurn: e.turn = std::clamp(e.turn + 5 * by, -180, 180); break;
                case PLight: e.light = std::clamp(e.light + 5 * by, 0, 100); break;
                case PFrame: e.frame = (e.frame + by + srphoto::kFrames) % srphoto::kFrames; break;
                case PGrey: e.grey = !e.grey; break;
                default: break;
                }
        }
        // By the mouse, which the person has just used for choosing.
        const float barY[3] = {294, 362, 430}; const P m = mouse(); const auto over = [&](float x, float y, float w, float h) { return m.x >= x && m.x < x + w && m.y >= y && m.y < y + h; };
        static int held = -1; static P last{}; const bool down = IsMouseButtonDown(MOUSE_BUTTON_LEFT), click = IsMouseButtonPressed(MOUSE_BUTTON_LEFT); bool save = false, back = false, other = false;
        if (click)
        {
            held = over(X, Y, W, H) ? 0 : -1; for (int k = 0; k < 3; ++k) if (over(bx - 12, barY[k] - 16, bw + 24, 42)) { held = 1 + k; on = PZoom + k; }
            for (int k = 0; k < srphoto::kFrames; ++k) if (std::hypot(m.x - (bx + 26 + 66.0f * float(k)), m.y - 536) < 30) { e.frame = k; on = PFrame; }
            if (over(bx, 588, bw, 50)) { e.grey = !e.grey; on = PGrey; } if (over(bx, 646, bw, 54)) { on = POther; other = true; }
            if (over(1240, 884, 270, 56)) save = true; else if (over(960, 884, 250, 56)) back = true; last = m;
        }
        if (!down) held = -1;
        if (held == 0) { pushPhoto(m.x - last.x, m.y - last.y, D); last = m; }
        else if (held > 0) { const float f = std::clamp((m.x - bx) / bw, 0.0f, 1.0f); if (held == 1) e.zoom = 1.0f + f * (srphoto::kNearest - 1.0f); else if (held == 2) { e.turn = int(std::lround((f * 360.0f - 180.0f) / 5.0f)) * 5; } else e.light = int(std::lround(f * 100.0f)); }
        if (const float w = GetMouseWheelMove(); w != 0.0f && over(X, Y, W, H)) e.zoom = std::clamp(e.zoom * std::pow(1.12f, w), 1.0f, srphoto::kNearest);
        // The photo: all of it, dark, and in the middle what will be seen.
        const Texture2D *const round = srphoto::preview(); const Texture2D &whole = srphoto::whole(); const float k = D * e.zoom / float(std::min(whole.width, whole.height)), a = float(e.turn) * 3.14159265f / 180.0f, cx = X + W / 2, cy = Y + H / 2;
        box(X, Y, W, H, {8, 10, 20, 255}); only(X, Y, W, H);
        { const float ox = (0.5f - e.x) * float(whole.width) * k, oy = (0.5f - e.y) * float(whole.height) * k; picture(whole, cx + ox * std::cos(a) - oy * std::sin(a), cy + ox * std::sin(a) + oy * std::cos(a), float(whole.width) * k, float(whole.height) * k, 1.0f, float(e.turn), 96); }
        { const float seen = D * float(256) / float(256 - 26); if (round) picture(*round, cx, cy, seen, seen); } // its circle without the frame is as wide as D
        all(); box(X, Y, W, H, kNone, on == PMove ? kLilac : Color{120, 112, 180, 255}, on == PMove ? 3.0f : 2.0f);
        if (g_moving) { const float p = 6.0f + 4.0f * float(std::sin(t * 6.0)); for (int i = 0; i < 4; ++i) { const float g = 1.5707963f * float(i), dx = std::cos(g), dy = std::sin(g), r = D / 2 + 26 + p; shape({{cx + dx * (r + 18), cy + dy * (r + 18)}, {cx + dx * r - dy * 14, cy + dy * r + dx * 14}, {cx + dx * r + dy * 14, cy + dy * r - dx * 14}}, kPure); } }
        fit(cx, Y + H + 18, g_moving ? T("Setas: mover a foto. Confirmar: pronto") : T("Arraste com o mouse. A rodinha aproxima"), 17, W, g_moving ? kLilac : kGrey, 'c');
        // What can be changed.
        plate(bx, 218, bw, 44, on == PMove ? kPurple : kSoft, on == PMove ? kLilac : kEdge, 0.3f); fit(bx + 34, 231, T("Mover a foto"), 19, bw - 90, kWhite); chevron(bx + bw - 48, 240, 8);
        const char *const names[3] = {T("Zoom"), T("Girar"), T("Brilho")}; char zoom[16]; std::snprintf(zoom, sizeof zoom, "%.1fx", double(e.zoom)); const std::string values[3] = {zoom, number(e.turn), number(e.light)}; const float parts[3] = {(e.zoom - 1.0f) / (srphoto::kNearest - 1.0f), (float(e.turn) + 180.0f) / 360.0f, float(e.light) / 100.0f};
        for (int i = 0; i < 3; ++i)
        {
            const bool this1 = on == PZoom + i; const float y = barY[i], f = parts[i];
            fit(bx, y - 14, names[i], 20, 250, this1 ? kLilac : kWhite); text(bx + bw, y - 12, values[i], 18, {200, 208, 230, 255}, Plain, 'r');
            box(bx, y + 18, bw, 11, {12, 15, 25, 255}, this1 ? kLilac : Color{66, 76, 100, 255}, 1.5f); if (f > 0.0f) box(bx, y + 18, bw * f, 11, kPurple); disc(bx + bw * f, y + 23.5f, 12, this1 ? kLilac : kPure);
        }
        fit(bx, 488, T("Cor da borda"), 20, bw, on == PFrame ? kLilac : kWhite);
        for (int i = 0; i < srphoto::kFrames; ++i) { const float x = bx + 26 + 66.0f * float(i); disc(x, 536, 21, srphoto::kFrame[i], i == e.frame ? kPure : kNone, 3.5f); if (i == e.frame && on == PFrame) disc(x, 536, 28, kNone, kLilac, 3); }
        fit(bx, 603, T("Preto e branco"), 20, bw - 90, on == PGrey ? kLilac : kWhite); box(bx + bw - 72, 596, 72, 34, e.grey ? kPurple : Color{38, 46, 66, 255}, on == PGrey ? kLilac : Color{100, 112, 142, 255}, 2, 6); disc(e.grey ? bx + bw - 19 : bx + bw - 53, 613, 12, e.grey ? kPure : Color{160, 170, 194, 255});
        plate(bx, 648, bw, 48, on == POther ? kPurple : kSoft, on == POther ? kLilac : kEdge, 0.3f); fit(bx + 34, 662, T("Escolher outra foto"), 20, bw - 90, kWhite); chevron(bx + bw - 48, 672, 8);
        // As the others will see it.
        text(X, 744, T("Na sala fica assim:"), 17, kGrey); box(X, 774, 1032, 66, {90, 38, 172, 255}, kNone, 0, 8); if (round) picture(*round, X + 46, 807, 58, 58);
        text(X + 92, 797, g_nick, 21, kWhite, Slanted); { int count; const Pilot *const pilot = pilots(count); const int car = std::clamp(g_last, 0, count - 1); srpaint::face(car, X + 470, 782, 50); text(X + 532, 789, pilot[car].model, 18); text(X + 532, 816, pilot[car].name, 12.5f, {200, 200, 224, 255}); } bars(X + 770, 796, 28, 22); text(X + 1010, 799, T("Pronto"), 17, kGreen, Plain, 'r');
        two(1482, 886, T("Voltar"), on == PMove ? (g_moving ? T("Pronto") : T("Mover")) : on == POther ? T("Escolher") : T("Salvar"), 250);
        if (g_moving) return;
        if (hit(Back) || back) bye(false);
        else if (save) bye(true);
        else if ((hit(Ok) && on == POther) || other) srphoto::choose();
        else if (hit(Ok) && on == PMove) g_moving = true;
        else if (hit(Ok)) bye(true);
    }
