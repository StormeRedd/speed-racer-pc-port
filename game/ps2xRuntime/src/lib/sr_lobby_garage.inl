    // sr_lobby_garage.inl, a part of sr_lobby.cpp: the person paints a car. From the menu, with all the time there is, for one of the
    // three saved cars; and from the choice of the pilot, before the time to choose is over.
    enum GarageRow { RSaved, RCar, RBody, RStripe, RFinish, RNumber, RDraw1, RDraw2, RTint, RSize, GarageRows };
    int g_dropping = -1; // which of the three the person is asked about, before it is thrown away
    Saved &edited() { return g_slot < 0 ? g_try : g_work[g_slot]; }
    std::string savedName(int k) { return g_work[k].name.empty() ? F("Carro {0}", k + 1) : g_work[k].name; }
    bool changed(int k) { return !(g_work[k] == g_saved[k]); }
    void openGarage(bool race, int car, uint32_t paint)
    {
        g_atRace = race; for (int k = 0; k < 3; ++k) g_work[k] = g_saved[k];
        for (int k = 0; k < 3; ++k) if (!g_work[k].used) g_work[k].car = g_saved[k].car = std::clamp(car >= 0 ? car : g_last, 0, 24);
        if (race) { g_try = {}; g_try.car = car; g_try.paint = paint; g_try.used = true; if (!(g_slot >= 0 && g_saved[g_slot].used && g_saved[g_slot].car == car && g_saved[g_slot].paint == paint)) g_slot = -1; } else g_slot = std::clamp(g_slot, 0, 2);
        pick(Screen::Garage) = race ? RBody : RSaved; g_turnBy = 0.0f; g_turnedAt = -99.0; g_leaving = false; g_dropping = -1; to(Screen::Garage);
    }
    float turning() // it sways by itself; whoever turns it by hand has it stand still for a while
    {
        static double before = 0.0; const double t = now(); const float step = float(std::clamp(t - before, 0.0, 0.05)); before = t; float by = 0.0f;
        const srcfg::Settings &set = srcfg::get(); by += float(g_hands.now[R1] && device() != std::string("teclado")) - float(g_hands.now[L1] && device() != std::string("teclado"));
        if (!g_typing) by += float((set.keys[srcfg::LRight] && IsKeyDown(set.keys[srcfg::LRight])) - (set.keys[srcfg::LLeft] && IsKeyDown(set.keys[srcfg::LLeft])));
        static const bool none = std::getenv("SR_NOPADS") != nullptr;
        if (!none && srpads::on() && IsWindowFocused()) for (int n = 0; n < srpads::count(); ++n) { const float v = srpads::value(n, set.buttons[srcfg::RRight]) - srpads::value(n, set.buttons[srcfg::RLeft]); if (std::abs(v) > 0.2f) by += v; }
        if (by != 0.0f) { if (t - g_turnedAt > 6.0) g_turnBy += 26.0f * float(std::sin((t - g_sceneAt) * 0.38)); g_turnBy = std::fmod(g_turnBy + std::clamp(by, -1.0f, 1.0f) * 130.0f * step, 360.0f); g_turnedAt = t; return g_turnBy; }
        const float own = 26.0f * float(std::sin((t - g_sceneAt) * 0.38)), back = float(std::clamp((t - g_turnedAt - 6.0) / 1.6, 0.0, 1.0)); if (back >= 1.0f) { g_turnBy = 0.0f; return own; }
        const float eased = back * back * (3.0f - 2.0f * back), rest = g_turnBy > 180.0f ? g_turnBy - 360.0f : g_turnBy < -180.0f ? g_turnBy + 360.0f : g_turnBy; return rest + (own - rest) * eased;
    }
    void waitsAt(float x, float y, float r = 19.0f) { const double t = now(); for (int i = 0; i < 12; ++i) { const float on = float(std::fmod(t * 1.1 - i / 12.0 + 4.0, 1.0)), g = 6.28318f * float(i) / 12.0f; disc(x + r * std::cos(g), y + r * std::sin(g), r * 0.19f, {255, 255, 255, static_cast<unsigned char>(40 + 215 * (1.0f - on) * (1.0f - on))}); } }
    void swatches(float y, int on, bool own, Color accent, float right = 1826.0f, float step = 39.5f, float r = 16.5f) // own: the first one is the colour the car came with
    {
        for (int k = own ? -1 : 0; k < srgarage::kColours; ++k)
        {
            const float x = right - step * float(srgarage::kColours - 1 - k); const bool here = k == on; const Color c = k < 0 ? Color{70, 78, 100, 255} : srgarage::kColour[k];
            if (here) disc(x, y, r + 5.0f, kNone, kPure, 3.0f);
            disc(x, y, r, c, k == 1 ? Color{96, 104, 124, 255} : k < 0 ? Color{140, 150, 176, 255} : kNone, 1.5f); if (k < 0) text(x, y - 7.5f, "O", 15, here ? kPure : Color{206, 214, 232, 255}, Plain, 'c');
            if (here && k >= 0) tick(x, y, 10.0f, k == 0 || k == 4 ? kDark : kPure);
        }
        (void)accent;
    }
    void chooseCar(int car, uint32_t paint) { g_car = g_last = car; g_coat = paint; g_carAt = now(); g_ready = g_readyAfter; keepProfile(); rest(); srgarage::rest(); pick(Screen::Room) = -1; to(Screen::Room); }
    // One of the three goes away: its place is empty again. Who wore it from the menu gets the car as it came; in a room the choice that was made stands.
    bool holds(int k) { return k >= 0 && k < 3 && (g_work[k].used || changed(k)); }
    void dropSlot(int k)
    {
        const Saved gone = g_work[k], old = g_saved[k]; Saved none; none.car = gone.car; g_work[k] = g_saved[k] = none;
        if (g_atRace) { if (g_try.car == gone.car && (g_try.paint == gone.paint || (old.used && g_try.paint == old.paint))) g_try.paint = 0; g_slot = -1; }
        else if (old.used && old.car == g_last && old.paint == g_coat) { bool other = false; for (const Saved &o : g_saved) other = other || (o.used && o.car == g_last && o.paint == g_coat); if (!other) g_coat = 0; }
        keepProfile();
    }
    void keepSlot(int k) { g_work[k].used = true; g_saved[k] = g_work[k]; keepProfile(); }
    void useCar(bool late) // from the choice of the pilot: it goes to the race, and stays saved
    {
        Saved &e = edited(); const std::string who = takenBy(e.car);
        if (!who.empty()) { note(F("{0} j\u00E1 escolheu esse carro", who)); return; }
        if (late && !isFree(e.car)) { note(T("Esse carro n\u00E3o est\u00E1 livre nesta corrida")); return; }
        if (g_slot >= 0) { if (changed(g_slot)) { keepSlot(g_slot); note(F("{0}: salvo", savedName(g_slot))); } }
        else if (e.paint) for (int k = 0; k < 3; ++k) if (!g_saved[k].used) { g_work[k] = e; g_work[k].name.clear(); keepSlot(k); g_slot = k; note(F("{0}: salvo", savedName(k))); break; }
        chooseCar(e.car, e.paint);
    }
    void garageScreen()
    {
        const bool race = g_atRace, late = race && joining(), asking = g_leaving || g_dropping >= 0; const Hands keep = g_hands; if (asking) for (bool &h : g_hands.hit) h = false;
        int &row = pick(Screen::Garage); int count; const Pilot *const all = pilots(count); const Color accent = race ? kRed : kPurple, light = race ? Color{255, 200, 200, 255} : kLilac; const double left = std::max(0.0, g_chooseBy - now());
        // What is pressed.
        bool first = false;
        if (hit(Up) || hit(Down))
        {
            // The two lines of drawings are one stop: up and down go past them and never change the drawing, only from "none" the arrow down takes the one below.
            const int by = hit(Down) ? 1 : -1, d = srgarage::unpack(edited().paint).drawing; const bool in = row == RDraw1 || row == RDraw2;
            if (in && by > 0 && !d) first = true, row = RDraw2;
            else
            {
                if (in) row = by > 0 ? RDraw2 : RDraw1;
                do row = (row + by + GarageRows) % GarageRows; while ((row == RCar && race) || ((row == RTint || row == RSize) && !d));
                if (row == RDraw1 || row == RDraw2) row = RDraw1 + d / 4;
            }
        }
        srgarage::Paint p = srgarage::unpack(edited().paint); const int by = hit(Left) ? -1 : hit(Right) ? 1 : 0; const auto round = [](int v, int low, int high) { return v < low ? high : v > high ? low : v; };
        if (first) { p.drawing = 4; p.tint = srgarage::tintOf(4, p.body); edited().paint = srgarage::pack(p); }
        if (by)
            switch (row)
            {
            case RSaved: g_slot = round(g_slot + by, race ? -1 : 0, 2); break;
            case RCar: edited().car = round(edited().car + by, 0, count - 1); srgarage::near(round(edited().car + by, 0, count - 1)); break;
            case RBody: p.body = round(p.body + by, -1, srgarage::kColours - 1); break;
            case RStripe: p.stripe = round(p.stripe + by, -1, srgarage::kColours - 1); break;
            case RFinish: p.finish = round(p.finish + by, 0, srgarage::kFinishes - 1); break;
            case RNumber: { const int far_ = now() - g_hands.since[by < 0 ? Left : Right] > 1.4 ? 5 : 1; p.number = far_ > 1 ? std::clamp(p.number + by * far_, -1, srgarage::kNumbers - 1) : round(p.number + by, -1, srgarage::kNumbers - 1); break; } // held: faster
            case RDraw1: case RDraw2: p.drawing = round(p.drawing + by, 0, 7); p.tint = srgarage::tintOf(p.drawing, p.body); row = RDraw1 + p.drawing / 4; break; // walking over them shows them, from one line on to the other
            case RTint: p.tint = round(p.tint + by, 0, srgarage::kColours - 1); break;
            case RSize: p.size = std::clamp(p.size + by, 0, srgarage::kSizes - 1); break;
            default: break;
            }
        if (row == RNumber) // or typed
        {
            static double typed = -9.0; const srcfg::Settings &set = srcfg::get();
            for (int d = 0; d < 10; ++d)
            {
                bool used = false; for (const int k : set.keys) used = used || k == KEY_ZERO + d; if (!IsKeyPressed(KEY_KP_0 + d) && (used || !IsKeyPressed(KEY_ZERO + d))) continue;
                p.number = now() - typed < 1.6 && p.number > 0 && p.number < 10 ? p.number * 10 + d : d; typed = now(); edited().paint = srgarage::pack(p);
            }
        }
        if (by && row != RSaved && row != RCar) edited().paint = srgarage::pack(p);
        if (hit(Square) && edited().paint) { edited().paint = 0; note(T("O carro voltou ao original")); }
        Saved &e = edited(); p = srgarage::unpack(e.paint); if ((row == RTint || row == RSize) && !p.drawing) row = RDraw1;
        // The picture.
        if (!race)
        {
            // From the menu: what is chosen at the left, the car on its ring of light at the right, the planet behind it.
            dotMe(); srglobe::Look look = sight(VCar); stage(look); banner(T("PERSONALIZAR CARRO"), T("Sem limite de tempo"), {}, kLime); const auto wait = [&](float x, float y, float r) { waitsAt(x, y, r); };
            {
                const Slide s(-420, 0, in(0)); group(180, T("SEUS CARROS SALVOS")); constexpr float y = 206, h = 106; const float w = (edge(y + h) - X0 - 34 - 24) / 3;
                for (int k = 0; k < 3; ++k)
                {
                    const float x = X0 + float(k) * (w + 12); const Saved &o = g_work[k]; const bool on = k == g_slot, focus = on && row == RSaved, empty = !o.used && !changed(k); if (on) srpaint::slat(x, y, w, h, kV0, kV1, focus ? kPure : kVl, focus ? 3.0f : 2.0f, focus ? Color{150, 70, 255, 235} : kNone); else slab(x, y, w, h);
                    if (!srgarage::show(9 + k, o.car, dressed(o.car, o.paint), srgarage::Small, 0, x + w - 152, y - 2, 166, 93, empty ? 0.4f : 1.0f)) wait(x + w - 60, y + 46, 12); text(x + 46, y + 16, number(k + 1), 24, kSun, Slanted, 'l', true); fitted(x + 22, y + 62, savedName(k), 15.5f, w - 110, kWhite); fitted(x + 14, y + 85, changed(k) ? std::string(T("Falta salvar")) : empty ? std::string(T("Vazio")) : all[o.car].model, 12.5f, w - 40, changed(k) ? kSun : on ? kBright : kPale);
                }
            }
            const auto line = [&](int r, float y, const char *what, bool off = false) { constexpr float h = 47; const float w = wideAt(y, h); const bool on = row == r; if (off) srpaint::slat(X0, y, w, h, kEmpty0, kEmpty1, kEmptyLine); else slab(X0, y, w, h, on); fitted(X0 + 38, y + h / 2 - 8.5f, what, 17, 176, off ? kFaint : on ? kWhite : kBright); return X0 + w; };
            const float n = 2.5f * float(std::sin(now() * 6.0));
            { const Slide s(-420, 0, in(1)); const float r = line(RCar, 326, T("Carro")), q = r - 190, m = 349.5f, d = row == RCar ? n : 0.0f; fitted(q, m - 9, all[e.car].model + " \u00B7 " + all[e.car].name, 17, 300, kWhite, Plain, 'c'); chevron(q - 168 - d, m, 8, kPure, true); chevron(q + 168 + d, m, 8); }
            { const Slide s(-420, 0, in(2)); const float r = line(RBody, 380, T("Cor do carro")); swatches(403.5f, p.body, true, accent, r - 24, 37.5f, 14.5f); }
            { const Slide s(-420, 0, in(2)); const float r = line(RStripe, 434, T("Cor das faixas")); swatches(457.5f, p.stripe, true, accent, r - 24, 37.5f, 14.5f); }
            { const Slide s(-420, 0, in(3)); const float r = line(RFinish, 488, T("Acabamento")); const char *const names[] = {T("Brilhante"), T("Met\u00E1lico"), T("Fosco")}; for (int k = 0; k < 3; ++k) { const float x = r - 420 + 134.0f * float(k); const bool on = k == p.finish; plate(x, 494, 126, 35, on ? (row == RFinish ? Color{60, 16, 140, 255} : kV1) : Color{46, 48, 84, 255}, on ? kPure : kLn, 0.38f, false, on && row == RFinish ? 2.6f : 1.6f); fitted(x + 70, 504, names[k], 14.5f, 104, on ? kWhite : kPale, Plain, 'c'); } }
            { const Slide s(-420, 0, in(3)); const float r = line(RNumber, 542, T("N\u00FAmero")), q = r - 92, m = 565.5f, d = row == RNumber ? n : 0.0f; chevron(q - 66 - d, m, 8, kPure, true); chevron(q + 66 + d, m, 8); if (p.number < 0) fitted(q, m - 8.5f, T("Original"), 17, 104, kWhite, Plain, 'c'); else text(q, m - 13, number(p.number), 26, kSun, Slanted, 'c', true); fitted(q - 96, m - 7, T("Nos dois lados"), 14, 190, row == RNumber ? kBright : kPale, Plain, 'r'); }
            {
                const Slide s(-420, 0, in(4)); group(604, T("DESENHOS")); const char *const names[] = {T("Nenhum"), T("Chamas"), T("Raios"), T("Listras"), T("Tribal"), T("Xadrez"), T("Estrelas"), T("Digital")};
                for (int k = 0; k < 8; ++k)
                {
                    constexpr float h = 102; const float y = 630 + 111.0f * float(k / 4), w = (edge(y + h) - X0 - 34 - 30) / 4, x = X0 + float(k % 4) * (w + 10); const bool on = k == p.drawing, focus = on && row == RDraw1 + k / 4; srgarage::Paint q = p; q.drawing = k; if (k != p.drawing) q.tint = srgarage::tintOf(k, p.body), q.size = 5;
                    if (on) srpaint::slat(x, y, w, h, kV0, kV1, focus ? kPure : kVl, focus ? 3.0f : 2.0f, focus ? Color{150, 70, 255, 235} : kNone); else slab(x, y, w, h); const float iw = std::min(w - 6, 138.0f); if (!srgarage::show(1 + k, e.car, dressed(e.car, srgarage::pack(q)), srgarage::Small, 0, x + w / 2 - iw / 2 + 22, y + 2, iw, iw * 0.56f)) wait(x + w / 2 + 16, y + 42, 11); fitted(x + w / 2 + 6, y + 82, names[k], 13.5f, w - 30, kWhite, Plain, 'c');
                }
            }
            { const Slide s(-420, 0, in(5)); const float r = line(RTint, 856, T("Cor do desenho"), !p.drawing); if (p.drawing) swatches(879.5f, p.tint, false, accent, r - 24, 37.5f, 14.5f); }
            { const Slide s(-420, 0, in(5)); const float r = line(RSize, 910, T("Tamanho"), !p.drawing); if (p.drawing) { const float w = 330, x = r - w - 40, k = w * float(p.size) / float(srgarage::kSizes - 1); box(x, 927, w, 13, {12, 12, 30, 255}, kLn, 1.5f); if (k > 2) box(x + 1.5f, 928.5f, k, 10, kSun); disc(x + k, 933.5f, row == RSize ? 14.0f : 11.5f, kPure); } }
            {
                const Slide s(300, 0, in(2)); constexpr float cx = 1356, cy = 846; for (const auto &[rx, ry, c, a, soft] : {std::tuple{500.0f, 116.0f, Color{70, 20, 170, 255}, 150, 40.0f}, std::tuple{452.0f, 100.0f, Color{255, 90, 190, 255}, 74, 0.0f}}) { P r[72]; for (int i = 0; i < 72; ++i) { const float g = 6.2831853f * float(i) / 72; r[i] = {cx + rx * std::cos(g), cy + ry * std::sin(g)}; } Color c0 = c, c1 = c; c0.a = static_cast<unsigned char>(a); c1.a = static_cast<unsigned char>(a / 2); shape(r, 72, c0, c1, soft > 0 ? kNone : Color{255, 214, 240, 255}, soft > 0 ? 0.0f : 2.6f, soft); }
                { const float run = float(now()) * 0.9f; for (int m = 0; m < 2; ++m) for (int i = 0; i < 16; ++i) { const float g = run + 3.14159f * float(m) - 0.045f * float(i); disc(cx + 452 * std::cos(g), cy + 100 * std::sin(g), 5.2f - 0.26f * float(i), {255, 240, 200, static_cast<unsigned char>(235 * (1.0f - float(i) / 16.0f))}); } }
                if (!srgarage::show(0, e.car, dressed(e.car, e.paint), srgarage::Turning, turning(), 846, 446, 1020, 484)) wait(cx, 700, 26);
            }
            corner(savedName(g_slot), all[e.car].model + " \u00B7 " + all[e.car].name, false, kSun);
            { const Slide s(240, 0, in(1)); fitted(1862, 116, T("Todos na partida veem a sua pintura"), 14.5f, 620, kSoftWords, Plain, 'r', true); fitted(1862, 142, std::string(T("Na escolha do piloto aparecem")) + " " + T("os mesmos 3 carros"), 14.5f, 620, kSoftWords, Plain, 'r', true); }
            {
                const Slide s(0, 110, in(6)); float x = 56; x += button(x, 988, T("Voltar"), Back) + 18; x += button(x, 988, T("Carro original"), Square, 'l', e.paint ? kDark : Color{60, 62, 72, 255}) + 18; x += button(x, 988, T("Mudar nome"), Start) + 18; x += button(x, 988, T("Apagar carro"), L2, 'l', holds(g_slot) ? kDark : Color{60, 62, 72, 255}) + 18;
                const float w = button(1860, 988, T("Salvar carro"), Ok, 'r', accent); const bool keys = !std::strcmp(device(), "teclado"); const srcfg::Settings &set = srcfg::get(); const std::string one = keyName(set.keys[srcfg::LLeft]), other = keyName(set.keys[srcfg::LRight]);
                const float n1 = keys ? keyWide(one, 34) : 50.0f, n2 = keys ? keyWide(other, 34) : 50.0f, nw = n1 + n2 + 8, tw = srpaint::width(T("Girar carro"), 17) + 58 + nw, tx = 1860 - w - 26 - tw; if (tx > x) { plate(tx, 988, tw, 46); text(tx + 26, 1002, T("Girar carro"), 17); turning(tx + tw - nw - 13, 994, keys, one, other, n1, n2); }
            }
        }
        else
        {
        if (race) backdropRed(); else backdrop();
        lights(race);
        { const Slide s(-240, 0, in(0)); globe(112, 60, 30, race ? kWhite : Color{74, 78, 90, 255}, 4); if (race) text(158, 44, T("PINTAR CARRO"), 32, kWhite, Slanted, 'l', true); else { text(158, 30, "ONLINE", 18, {74, 78, 90, 255}, Slanted); text(158, 56, T("PERSONALIZAR CARRO"), 31, {52, 56, 70, 255}, Slanted); } }
        if (race) { const Slide s(240, 0, in(0)); fit(1640, 52, T("Tempo para escolher"), 22, 420, kWhite, 'r'); ring(1790, 60, 44, 10, 0, 1, {70, 24, 30, 255}, 30); ring(1790, 60, 44, 10, 0, float(std::min(1.0, left / kChooseFor)), kPure, 30); text(1790, 47, number(int(std::ceil(left))), 26, left < 10.0 ? kGold : kWhite, Slanted, 'c', true); }
        else { const Slide s(240, 0, in(0)); fit(1856, 34, T("Sem limite de tempo"), 23, 420, kGreen, 'r'); fit(1856, 68, T("Mexa com calma"), 20, 420, kWhite, 'r'); }
        const Color panel{17, 20, 32, 242}, edge{104, 114, 138, 255}; const float tall = race ? 560.0f : 476.0f;
        {
            const Slide s(-300, 0, in(1)); box(60, 117, 1092, tall, panel, edge, 1.5f, 20);
            const bool there = srgarage::show(0, e.car, dressed(e.car, e.paint), srgarage::Turning, turning(), 66, 150, 1080, tall - 40); if (!there) waitsAt(606, 117 + tall / 2, 26);
            const std::string title = g_slot < 0 ? all[e.car].model : savedName(g_slot); float cap = 33; while (cap > 18 && srpaint::width(title, cap, Slanted) > 640) cap -= 1; text(97, 144, title, cap, kGold, Slanted, 'l', true);
            fit(97, 190, g_slot < 0 ? all[e.car].name : all[e.car].model + " \u00B7 " + all[e.car].name, 20, 640, kWhite);
            const bool keys = !std::strcmp(device(), "teclado"); const srcfg::Settings &set = srcfg::get(); const std::string one = keyName(set.keys[srcfg::LLeft]), other = keyName(set.keys[srcfg::LRight]);
            const float n1 = keys ? keyWide(one, 34) : 50.0f, n2 = keys ? keyWide(other, 34) : 50.0f, nw = n1 + n2 + 8, w = srpaint::width(T("Girar carro"), 17) + 58 + nw, y = 117 + tall - 62; plate(1128 - w, y, w, 46); text(1128 - w + 26, y + 14, T("Girar carro"), 17); turning(1128 - nw - 13, y + 6, keys, one, other, n1, n2);
        }
        {
            const Slide s(-300, 0, in(2)); const float y0 = 117 + tall + 15, h = race ? 254.0f : 252.0f; box(60, y0, 1092, h, panel, edge, 1.5f, 18);
            text(87, y0 + 18, T("SEUS CARROS SALVOS"), 19, kWhite, Slanted); fit(1124, y0 + 19, T("Escolha um para usar ou para mexer"), 17, 560, {176, 186, 206, 255}, 'r');
            const int first = race ? -1 : 0, many = 3 - first; const float w = (1046.0f - 9.0f * float(many - 1)) / float(many);
            for (int k = first; k < 3; ++k)
            {
                const float x = 83 + (w + 9) * float(k - first), y = y0 + 50; const bool on = k == g_slot, focus = on && row == RSaved; const Saved &o = k < 0 ? g_try : g_work[k]; const std::string who = race ? takenBy(o.car) : std::string();
                box(x, y, w, 188, on ? (race ? Color{120, 16, 22, 255} : Color{74, 32, 140, 255}) : Color{34, 40, 58, 255}, focus ? kPure : on ? light : Color{70, 80, 104, 255}, focus ? 3.0f : 1.6f, 12);
                const bool empty = k >= 0 && !o.used && !changed(k); const float cw = std::min(w - 24, 236.0f); if (!srgarage::show(9 + k - first, o.car, dressed(o.car, o.paint), srgarage::Small, 0, x + (w - cw) / 2 + 12, y + 6, cw, cw * 0.56f, empty ? 0.45f : 1.0f, !who.empty())) waitsAt(x + w / 2, y + 66, 13);
                if (k >= 0) text(x + 16, y + 14, number(k + 1), 25, kGold, Slanted, 'l', true); else star(x + 26, y + 28, 13);
                if (!who.empty()) lock(x + w - 40, y + 12, 28);
                fit(x + 17, y + 137, k < 0 ? std::string(T("Este carro")) : savedName(k), 18, w - 34, kWhite);
                fit(x + 17, y + 164, !who.empty() ? F("Com {0}", who) : k < 0 ? all[o.car].model : changed(k) ? std::string(T("Falta salvar")) : empty ? std::string(T("Vazio")) : all[o.car].model, 14, w - 34, changed(std::max(0, k)) && k >= 0 && who.empty() ? kGold : Color{176, 186, 206, 255});
            }
            if (!race)
            {
                const float y = y0 + h + 13; box(60, y, 1092, 83, panel, edge, 1.5f, 14); fit(86, y + 17, T("Na escolha do piloto aparecem"), 17, 420, {176, 186, 206, 255}); fit(86, y + 45, T("os mesmos 3 carros"), 21, 420, kWhite);
                ring(590, y + 41, 29, 7, 0, 1, kPure, 24); text(590, y + 32, "50", 18, kWhite, Slanted, 'c'); fit(640, y + 17, T("L\u00E1 tem 50 segundos"), 21, 480, kWhite); fit(640, y + 47, T("para escolher ou mexer"), 17, 480, {176, 186, 206, 255});
            }
        }
        const auto line = [&](int r, float y, const char *what, bool dim_ = false) { const bool on = row == r; if (on) { box(1184, y - 24, 664, 48, {accent.r, accent.g, accent.b, 96}, light, 1.5f, 8); } fit(1198, y - 9.5f, what, 19.5f, 202.0f, dim_ ? Color{110, 118, 140, 255} : kWhite); return on; };
        {
            const Slide s(300, 0, in(2)); box(1170, 117, 692, 321, panel, edge, 1.5f, 20); text(1198, 138, "1", 28, kGold, Slanted); text(1229, 138, T("PINTURA"), 28, kWhite, Slanted, 'l', true); box(1198, 178, 634, 3, accent);
            { const float y = 207; const bool on = line(RCar, y, T("Carro"), race); if (!race) { plate(1420, y - 21, 424, 42, on ? accent : kSoft, on ? light : kEdge); const float n = on ? 2.5f * float(std::sin(now() * 6.0)) : 0.0f; chevron(1454 - n, y, 7.5f, kPure, true); chevron(1806 + n, y, 7.5f); } fit(race ? 1826.0f : 1630.0f, y - 9.5f, all[e.car].model, 19.5f, 300, race ? kGrey : kWhite, race ? 'r' : 'c'); }
            line(RBody, 257, T("Cor do carro")); swatches(257, p.body, true, accent); line(RStripe, 307, T("Cor das faixas")); swatches(307, p.stripe, true, accent);
            { const bool on = line(RFinish, 357, T("Acabamento")); const char *const names[] = {T("Brilhante"), T("Met\u00E1lico"), T("Fosco")}; for (int k = 0; k < 3; ++k) { const float x = 1418 + 142.0f * k; plate(x, 336, 146, 42, k == p.finish ? accent : kSoft, k == p.finish ? (on ? kPure : light) : kEdge, 0.3f, true, k == p.finish && on ? 2.6f : 1.6f); fit(x + 73, 349, names[k], 17, 112, kWhite, 'c'); } }
            { const bool on = line(RNumber, 407, T("N\u00FAmero")); plate(1420, 386, 206, 42, on ? accent : kSoft, on ? light : kEdge); const float n = on ? 2.5f * float(std::sin(now() * 6.0)) : 0.0f; chevron(1454 - n, 407, 7.5f, kPure, true); chevron(1588 + n, 407, 7.5f); if (p.number < 0) fit(1523, 397.5f, T("Original"), 19, 100, kWhite, 'c'); else text(1523, 394, number(p.number), 27, kGold, Slanted, 'c', true); fit(1826, 398, T("Nos dois lados"), 16, 184, {176, 186, 206, 255}, 'r'); }
        }
        {
            const Slide s(300, 0, in(3)); box(1170, 455, 692, 499, panel, edge, 1.5f, 20); text(1198, 476, "2", 28, kGold, Slanted); text(1236, 476, T("DESENHOS"), 28, kWhite, Slanted, 'l', true); box(1198, 516, 634, 3, accent);
            const char *const names[] = {T("Nenhum"), T("Chamas"), T("Raios"), T("Listras"), T("Tribal"), T("Xadrez"), T("Estrelas"), T("Digital")};
            for (int k = 0; k < 8; ++k)
            {
                const float x = 1196 + 161.0f * (k % 4), y = 534 + 146.0f * (k / 4); const bool on = k == p.drawing, focus = on && row == RDraw1 + k / 4; srgarage::Paint q = p; q.drawing = k; if (k != p.drawing) q.tint = srgarage::tintOf(k, p.body), q.size = 5;
                box(x, y, 153, 137, on ? (race ? Color{120, 16, 22, 255} : Color{74, 32, 140, 255}) : Color{34, 40, 58, 255}, focus ? kPure : on ? light : Color{70, 80, 104, 255}, focus ? 3.0f : 1.6f, 9);
                if (!srgarage::show(1 + k, e.car, dressed(e.car, srgarage::pack(q)), srgarage::Small, 0, x + 6, y + 14, 141, 79)) waitsAt(x + 76, y + 54, 11);
                fit(x + 76, y + 109, names[k], 18, 136, kWhite, 'c'); if (on) { disc(x + 135, y + 18, 14, {14, 18, 26, 255}, kGreen, 2); tick(x + 135, y + 18, 8); }
            }
            line(RTint, 855, T("Cor do desenho"), !p.drawing); if (p.drawing) swatches(855, p.tint, false, accent);
            const bool on = line(RSize, 914, T("Tamanho"), !p.drawing);
            if (p.drawing) { const float x = 1432, w = 394, k = w * float(p.size) / float(srgarage::kSizes - 1); box(x, 907, w, 14, {12, 15, 25, 255}, {120, 130, 152, 255}, 1.5f); if (k > 2) box(x + 1.5f, 908.5f, k, 11, accent); disc(x + k, 914, on ? 15.0f : 12.5f, kPure); }
        }
        {
            const Slide s(0, 110, in(6)); float x = 60; x += button(x, 990, T("Voltar"), Back) + 44; x += button(x, 990, T("Carro original"), Square, 'l', e.paint ? kDark : Color{60, 62, 72, 255}) + 44; if (race) button(x, 990, T("Apagar carro"), L2, 'l', holds(g_slot) ? kDark : Color{60, 62, 72, 255}); else button(x, 990, T("Mudar nome"), Start);
            const float w = button(1860, 990, race ? T("Usar pintura") : T("Salvar carro"), Ok, 'r', accent); fit(1860 - w - 30, 1004, race ? T("Todos na partida veem a sua pintura") : T("Vale no online e jogando sozinho"), 18, 560, kWhite, 'r');
        }
        }
        if (static const char *const sheet = std::getenv("SR_GARAGESHEET"); sheet) // tests: all the cars at once, with the paint that is written in that file
        {
            static uint32_t which = 0; static int from = 0, one = -1; if (std::ifstream in(sheet); in) { one = -1; in >> which >> from; if (!(in >> one)) one = -1; } box(0, 0, 1920, 1080, {40, 44, 58, 255});
            static int step = 0; if (hit(Right)) ++step; if (one >= 0) one += step; static const bool same = std::getenv("SR_GARAGECAM") != nullptr; if (same && one >= 0) { srgarage::show(18, one, which, srgarage::Photo, 0.0f, 0.0f, 0.0f, 1858.9f, 1080.0f); return; } if (one >= 0) { text(20, 20, number(one), 20, kGold); for (int k = 0; k < 4; ++k) srgarage::show(18 + k, one, which, srgarage::Turning, std::array<float, 4>{-14.0f, 65.0f, 205.0f, -128.0f}[size_t(k)], 960.0f * float(k % 2), 540.0f * float(k / 2), 960, 540); return; } // one car, large, from four sides
            for (int k = 0; k < 25; ++k) { const float x = 384.0f * float(k % 5), y = 216.0f * float(k / 5); srgarage::show(18 + k, k, which, from ? srgarage::Turning : srgarage::Beside, float(from), x + 12, y + 2, 360, 211); text(x + 10, y + 8, number(k), 14, kGold); }
            return;
        }
        // What the big buttons do.
        if (race && left <= 0.0) g_dropping = -1; // the time is over: nothing is thrown away
        if (g_dropping >= 0)
        {
            g_hands = keep; dim(160); static int on = 1; if (g_leavingNew) on = 1, g_leavingNew = false; g_message = F("{0} vai sair dos seus carros salvos.", savedName(g_dropping)); message(T("APAGAR O CARRO?"), {T("Apagar"), T("Cancelar")}, on);
            if (hit(Back)) g_dropping = -1; else if (hit(Ok)) { if (on == 0) { const std::string name = savedName(g_dropping); dropSlot(g_dropping); row = race ? RBody : RSaved; note(F("{0}: apagado", name)); } g_dropping = -1; }
            return;
        }
        if (asking && g_leaving)
        {
            g_hands = keep; dim(160); static int on = 0; if (g_leavingNew) on = 0, g_leavingNew = false; g_message = T("Voc\u00EA mudou o carro e ainda n\u00E3o salvou."); message(T("SALVAR O CARRO?"), {T("Salvar"), T("N\u00E3o salvar")}, on);
            if (hit(Back)) g_leaving = false; else if (hit(Ok)) { if (on == 0) for (int k = 0; k < 3; ++k) if (changed(k)) keepSlot(k); g_leaving = false; srgarage::rest(); to(Screen::Modes); }
            return;
        }
        if (race && left <= 0.0) { if (!takenBy(e.car).empty() || (late && !isFree(e.car))) { to(Screen::Pilot); return; } g_readyAfter = g_readyAfter && g_quick; useCar(late); note(T("O tempo acabou: ficou com a pintura que estava na tela")); return; }
        if (hit(Back)) { if (race) { to(Screen::Pilot); return; } bool any = false; for (int k = 0; k < 3; ++k) any = any || changed(k); if (any) { g_leaving = g_leavingNew = true; g_popAt = now(); } else { srgarage::rest(); to(Screen::Modes); } }
        else if (hit(L2)) { if (holds(g_slot)) { g_dropping = g_slot; g_leavingNew = true; g_popAt = now(); } else note(race && g_slot < 0 ? T("Escolha um dos carros salvos para apagar") : T("Esse lugar j\u00E1 est\u00E1 vazio")); }
        else if (hit(Start) && !race) { g_what = What::CarName; g_word = g_work[g_slot].name; pick(Screen::Word) = 0; to(Screen::Word); }
        else if (hit(Ok)) { if (race) useCar(late); else { keepSlot(g_slot); note(F("{0}: salvo", savedName(g_slot))); } }
    }
    // The three saved cars beside the pilots, big enough to be seen at once, below the button that goes to them (the arrow up does it too).
    void savedCards(int on, bool late)
    {
        constexpr float X = 982, Y = 298, W = 202, H = 142; const float beat = 0.5f + 0.5f * float(std::sin(now() * 5.0));
        button(X + 66, 240, T("Meus carros"), L2, 'l', on >= 0 ? kRed : kPurple);
        for (int pass = 0; pass < 2; ++pass) // the chosen one last: it stands out over its neighbours
            for (int k = 0; k < 3; ++k)
            {
                if ((k == on) != (pass == 1)) continue;
                const Saved &o = g_saved[k]; const bool here = k == on; const float grow = here ? 9.0f : 0.0f, x = X + (W + 10) * float(k) - grow, y = Y - grow, w = W + 2 * grow, h = H + 2 * grow; const std::string who = o.used ? takenBy(o.car) : std::string(); const bool shut = !who.empty() || (late && o.used && !isFree(o.car));
                if (here) box(x - 7, y - 7, w + 14, h + 14, {255, 255, 255, static_cast<unsigned char>(40 + 70 * beat)}, kNone, 0, 18);
                box(x, y, w, h, here ? Color{150, 18, 26, 250} : Color{18, 22, 34, 232}, here ? kPure : Color{150, 80, 86, 255}, here ? 4.0f : 1.6f, 12);
                if (o.used) { const float cw = w - 26; if (!srgarage::show(13 + k, o.car, dressed(o.car, o.paint), srgarage::Small, 0, x + 13, y + 6, cw, cw * 0.56f, 1.0f, shut)) waitsAt(x + w / 2, y + 56, 13); if (shut) lock(x + w - 42, y + 10, 30); } else fit(x + w / 2, y + 50, T("Vazio"), 19, w - 30, {190, 160, 164, 255}, 'c');
                text(x + 14, y + 12, number(k + 1), 24, kGold, Slanted, 'l', true); if (here && !shut) { disc(x + w - 24, y + h - 26, 15, {14, 18, 26, 255}, kGreen, 2.4f); tick(x + w - 24, y + h - 26, 9); }
                fit(x + (here && !shut ? w / 2 - 12 : w / 2), y + h - 33, !who.empty() ? F("Com {0}", who) : o.name.empty() ? F("Carro {0}", k + 1) : o.name, 17, w - (here && !shut ? 72.0f : 26.0f), kWhite, 'c');
            }
    }
