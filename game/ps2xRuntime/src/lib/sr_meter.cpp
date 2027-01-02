#include "sr_window.h"
#include "sr_meter.h"
#include "sr_config.h"
#include "sr_load.h"
#include "sr_words.h"
#include "raylib.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>

namespace
{
    using Clock = std::chrono::steady_clock;
    // The last ten seconds, picture by picture.
    constexpr int kTimes = 2400;
    float g_times[kTimes] = {};
    int g_at = 0, g_have = 0, g_count = 0;
    Clock::time_point g_last = {}, g_since = Clock::now();
    float g_rate = 0.0f, g_average = 0.0f, g_low = 0.0f, g_worst = 0.0f, g_picture = 0.0f;

    struct Letters { Font font = {}; int size = 0; bool own = false; } g_small, g_plain, g_big;
    Texture2D g_disc = {}; // a smooth white circle: every rounded shape is made of it

    constexpr Color kText{255, 255, 255, 255}, kDim{168, 176, 194, 255}, kRed{235, 40, 46, 255}, kGood{74, 222, 128, 255}, kFair{251, 191, 36, 255}, kPoor{248, 90, 80, 255};

    Color fade(Color c, float a) { c.a = static_cast<unsigned char>(static_cast<float>(c.a) * std::clamp(a, 0.0f, 1.0f)); return c; }
    Color health(float rate) { return rate >= 55.0f ? kGood : rate >= 40.0f ? kFair : kPoor; }

    const Font &letters(Letters &l, float height)
    {
        const int size = std::max(12, static_cast<int>(height + 0.5f));
        if (l.size != size)
        {
            if (l.own)
                UnloadFont(l.font);
            int wanted[224];
            for (int i = 0; i < 224; ++i)
                wanted[i] = 32 + i;
            l.font = LoadFontEx(srload::systemFont(), size, wanted, 224);
            l.own = l.font.texture.id != 0 && l.font.texture.id != GetFontDefault().texture.id;
            if (!l.own)
                l.font = GetFontDefault();
            l.size = size;
        }
        return l.font;
    }

    float wide(const Letters &l, const char *text) { return MeasureTextEx(l.font, text, static_cast<float>(l.size), 0.0f).x; }
    // Whole pixels only: letters stay sharp.
    void write(const Letters &l, const char *text, float x, float y, Color color)
    {
        DrawTextEx(l.font, text, Vector2{std::floor(x + 0.5f), std::floor(y + 0.5f)}, static_cast<float>(l.size), 0.0f, color);
    }

    std::string number(const char *format, float value)
    {
        char text[48];
        std::snprintf(text, sizeof(text), format, value);
        for (char *c = text; *c; ++c)
            if (*c == '.')
                *c = ',';
        return text;
    }

    void rounded(float x, float y, float w, float h, float r, Color color)
    {
        constexpr int kDisc = 128;
        if (g_disc.id == 0)
        {
            Image image = GenImageColor(kDisc, kDisc, Color{255, 255, 255, 0});
            auto *pixels = static_cast<Color *>(image.data);
            for (int j = 0; j < kDisc; ++j)
                for (int i = 0; i < kDisc; ++i)
                {
                    const float dx = static_cast<float>(i) + 0.5f - kDisc * 0.5f, dy = static_cast<float>(j) + 0.5f - kDisc * 0.5f;
                    pixels[j * kDisc + i].a = static_cast<unsigned char>(255.0f * std::clamp(kDisc * 0.5f - std::sqrt(dx * dx + dy * dy), 0.0f, 1.0f));
                }
            g_disc = LoadTextureFromImage(image);
            UnloadImage(image);
            GenTextureMipmaps(&g_disc);
            SetTextureFilter(g_disc, TEXTURE_FILTER_TRILINEAR);
        }
        if (w <= 0.0f || h <= 0.0f)
            return;
        x = std::floor(x + 0.5f), y = std::floor(y + 0.5f), w = std::floor(w + 0.5f), h = std::floor(h + 0.5f);
        r = std::floor(std::min(r, std::min(w, h) * 0.5f));
        const float d = kDisc * 0.5f;
        for (int k = 0; k < 4; ++k)
        {
            const float right = (k & 1) ? 1.0f : 0.0f, low = (k & 2) ? 1.0f : 0.0f;
            DrawTexturePro(g_disc, Rectangle{right * d, low * d, d, d}, Rectangle{x + right * (w - r), y + low * (h - r), r, r}, Vector2{}, 0.0f, color);
        }
        DrawRectangleRec(Rectangle{x + r, y, w - 2.0f * r, h}, color);
        DrawRectangleRec(Rectangle{x, y + r, r, h - 2.0f * r}, color);
        DrawRectangleRec(Rectangle{x + w - r, y + r, r, h - 2.0f * r}, color);
    }

    // The time of each picture: flat is smooth, a peak is a stutter. Drawn column by column with soft edges.
    void graph(float x, float y, float w, float h, float thick)
    {
        const int columns = static_cast<int>(w), shown = std::min(g_have, 180);
        if (shown < 2)
            return;
        const float most = 50.0f, half = thick * 0.5f;
        const auto level = [&](float column) // 0 oldest, columns newest
        {
            const float back = (static_cast<float>(columns) - column) * 179.0f / static_cast<float>(columns);
            const int i = static_cast<int>(back);
            if (i + 1 >= shown)
                return -1.0f;
            const float a = g_times[(g_at - 1 - i + kTimes) % kTimes], b = g_times[(g_at - 2 - i + kTimes) % kTimes];
            return y + h - (h - thick) * std::min(a + (b - a) * (back - static_cast<float>(i)), most) / most - half;
        };
        const float normal = y + h - (h - thick) * (1000.0f / 60.0f) / most - half;
        for (float dash = x; dash < x + w; dash += thick * 5.0f)
            DrawRectangleRec(Rectangle{std::floor(dash), std::floor(normal), std::min(thick * 2.5f, x + w - dash), 1.0f}, Color{255, 255, 255, 46});
        for (int i = 0; i < columns; ++i)
        {
            const float a = level(static_cast<float>(i)), b = level(static_cast<float>(i + 1));
            if (a < 0.0f || b < 0.0f)
                continue;
            const float left = std::floor(x) + static_cast<float>(i), top = std::min(a, b) - half, low = std::max(a, b) + half;
            const float ms = (y + h - half - std::min(a, b)) / (h - thick) * most;
            const Color color = ms > 33.0f ? kPoor : ms > 22.0f ? kFair : kGood;
            const float first = std::floor(top), last = std::floor(low);
            if (last < y + h)
                DrawRectangleGradientV(static_cast<int>(left), static_cast<int>(last), 1, static_cast<int>(y + h - last), fade(color, 0.34f), fade(color, 0.02f));
            DrawRectangleRec(Rectangle{left, first, 1.0f, 1.0f}, fade(color, first + 1.0f - top));
            if (last > first + 1.0f)
                DrawRectangleRec(Rectangle{left, first + 1.0f, 1.0f, last - first - 1.0f}, color);
            if (last > first)
                DrawRectangleRec(Rectangle{left, last, 1.0f, 1.0f}, fade(color, low - last));
        }
    }

    void panel()
    {
        const srload::Numbers load = srload::now();
        const float u = std::max(0.75f, static_cast<float>(srwin::height(GetScreenHeight())) / 1080.0f);
        letters(g_small, 15.0f * u);
        letters(g_plain, 18.0f * u);
        letters(g_big, 58.0f * u);
        const float edge = 18.0f * u, width = 292.0f * u, plot = 58.0f * u, meter = 38.0f * u;
        const bool memory = load.cardMemory >= 0.0f || load.memory >= 0.0f;
        const float height = edge * 1.7f + 56.0f * u + 14.0f * u + plot + 14.0f * u + (load.processor >= 0.0f ? meter : 0.0f) + (load.card >= 0.0f ? meter : 0.0f) + (memory ? 22.0f * u : 0.0f);
        // The game writes in the four corners: the free part of the left side.
        const float left = std::floor(18.0f * u), top = std::floor(std::max(14.0f * u, static_cast<float>(srwin::height(GetScreenHeight())) * 0.435f - height * 0.5f));
        const float x = left + edge, right = left + width - edge, line = std::max(1.0f, std::floor(u));
        rounded(left - line, top - line, width + 2.0f * line, height + 2.0f * line, 17.0f * u, Color{255, 255, 255, 34});
        rounded(left, top, width, height, 16.0f * u, Color{10, 12, 20, 214});

        // The number everybody looks for, and beside it the average and the lowest.
        float y = top + edge * 0.7f;
        const std::string rate = number("%.0f", g_rate);
        write(g_big, rate.c_str(), x, y, kText);
        const float after = x + wide(g_big, rate.c_str()) + 8.0f * u;
        write(g_plain, "FPS", after, y + 33.0f * u, kDim);
        rounded(after + 1.0f * u, y + 16.0f * u, 9.0f * u, 9.0f * u, 5.0f * u, health(g_rate));
        const auto pair = [&](const char *name, const std::string &value, float at)
        {
            const float end = right - wide(g_plain, value.c_str());
            write(g_plain, value.c_str(), end, at, kText);
            write(g_small, name, right - 40.0f * u - wide(g_small, name), at + 2.0f * u, kDim);
        };
        pair(T("M\xC3\xA9" "dia"), number("%.0f", g_average), y + 9.0f * u);
        pair(T("M\xC3\xAD" "nimo"), number("%.0f", g_low), y + 33.0f * u);
        y += 56.0f * u + 14.0f * u;

        rounded(x, y, right - x, plot, 8.0f * u, Color{255, 255, 255, 13});
        graph(x, y, right - x, plot, std::max(1.5f, 2.0f * u));
        const std::string time = number("%.1f ms", g_picture);
        write(g_small, time.c_str(), right - wide(g_small, time.c_str()) - 7.0f * u, y + 5.0f * u, kText);
        write(g_small, T("Tempo do quadro"), x + 7.0f * u, y + 5.0f * u, kDim);
        y += plot + 14.0f * u;

        const auto bar = [&](const char *name, float percent, Color color)
        {
            const std::string value = number("%.0f%%", percent);
            write(g_small, name, x, y, kDim);
            write(g_plain, value.c_str(), right - wide(g_plain, value.c_str()), y - 3.0f * u, kText);
            const float thick = std::max(4.0f, 6.0f * u), all = right - x, at = y + 20.0f * u;
            rounded(x, at, all, thick, thick * 0.5f, Color{255, 255, 255, 30});
            rounded(x, at, std::max(thick, all * std::min(percent, 100.0f) / 100.0f), thick, thick * 0.5f, percent > 92.0f ? kPoor : color);
            y += meter;
        };
        if (load.processor >= 0.0f)
            bar(T("Processador"), load.processor, Color{96, 165, 250, 255});
        if (load.card >= 0.0f)
            bar(T("Placa de v\xC3\xAD" "deo"), load.card, kRed);
        if (memory)
        {
            const float middle = (right - x) * 0.5f;
            y += 1.0f * u;
            const auto small = [&](const char *name, float value, float at)
            {
                if (value < 0.0f)
                    return;
                write(g_small, name, at, y, kDim);
                write(g_small, number("%.1f GB", value).c_str(), at + wide(g_small, name) + 7.0f * u, y, kText);
            };
            small(T("V\xC3\xAD" "deo"), load.cardMemory, x);
            small(T("Mem\xC3\xB3" "ria"), load.memory, x + middle);
        }
    }
}

namespace srmeter
{
    void counted()
    {
        ++g_count;
        const auto now = Clock::now();
        const float ms = std::chrono::duration<float, std::milli>(now - g_last).count();
        g_last = now;
        if (srcfg::paused() || ms > 1000.0f)
            g_have = 0; // the pause is not part of the measure
        else
        {
            g_times[g_at] = ms;
            g_at = (g_at + 1) % kTimes;
            g_have = std::min(g_have + 1, kTimes);
        }
        const double seconds = std::chrono::duration<double>(now - g_since).count();
        if (seconds < 0.5)
            return;
        g_rate = static_cast<float>(g_count / seconds);
        g_picture = static_cast<float>(1000.0 * seconds / g_count);
        static float list[kTimes];
        float sum = 0.0f;
        int n = 0;
        while (n < g_have && sum < 10000.0f)
        {
            list[n] = g_times[(g_at - 1 - n + kTimes) % kTimes];
            sum += list[n++];
        }
        if (n > 0)
        {
            // "Lowest" is the usual 1%: one very late picture alone says little.
            const int slow = std::max(1, n / 100);
            std::nth_element(list, list + slow - 1, list + n, [](float a, float b) { return a > b; });
            g_average = 1000.0f * static_cast<float>(n) / sum;
            g_low = 1000.0f / std::max(0.1f, list[slow - 1]);
            g_worst = *std::max_element(list, list + n);
        }
        g_count = 0;
        g_since = now;
    }

    void draw(int mode, float small)
    {
        if (mode == 2 && small == 1.0f)
            return panel();
        const float u = std::max(small < 1.0f ? 0.5f : 0.75f, small * static_cast<float>(srwin::height(GetScreenHeight())) / 1080.0f);
        Letters &font = small < 1.0f ? g_plain : g_big;
        letters(font, 30.0f * u);
        const std::string text = number("%.0f", g_rate) + " FPS";
        const float height = 42.0f * u, dot = 10.0f * u, width = wide(font, text.c_str()) + dot + 36.0f * u, x = 16.0f * u, y = 14.0f * u;
        rounded(x, y, width, height, height * 0.5f, Color{10, 12, 20, 190});
        rounded(x + 14.0f * u, y + (height - dot) * 0.5f, dot, dot, dot * 0.5f, health(g_rate));
        write(font, text.c_str(), x + 14.0f * u + dot + 8.0f * u, y + (height - static_cast<float>(font.size)) * 0.5f, kText);
    }

    void stop()
    {
        srload::stop();
        if (g_disc.id != 0)
            UnloadTexture(g_disc);
        g_disc = {};
        for (Letters *l : {&g_small, &g_plain, &g_big})
        {
            if (l->own)
                UnloadFont(l->font);
            *l = {};
        }
    }
}
