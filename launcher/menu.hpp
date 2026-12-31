// Original widescreen menu artwork. Draw once at double resolution.
#include <cmath>
#include <random>
static HBITMAP backdrop(HDC screen) {
    constexpr int width = 1904, height = 1220;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    DWORD *bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, (void **)&bits, nullptr, 0);
    if (!bitmap)
        return nullptr;
    HDC dc = CreateCompatibleDC(screen);
    auto old = SelectObject(dc, bitmap);
    std::mt19937 random(47);
    auto rgb = [](int r, int g, int b) {
        return DWORD(RGB(std::clamp(b, 0, 255), std::clamp(g, 0, 255), std::clamp(r, 0, 255)));
    };
    for (int j = 0; j < height; j++)
        for (int i = 0; i < width; i++) {
            double x = i * .5, y = j * .5;
            double wave =
                sin(x * .014 + y * .08) * 4 + cos(x * .037 - y * .09) * 2 + sin(x * .004 - y * .16) * 3;
            double light = exp(-pow((x - 785) / 200, 2) - pow((y - 84) / 105, 2));
            double band = std::clamp((y - 300) / 100., 0., 1.);
            int v = wave + 9 * cos((x + y) * .009) + band * 11;
            if (y < 119) {
                double haze = std::clamp((x - 170) / 280., 0., 1.) * (y / 119.);
                bits[j * width + i] =
                    rgb(52 + light * 169 + haze * 64 + v, 58 + light * 90 + haze * 55 + v,
                        26 + light * 27 + haze * 13 + v);
            } else {
                int base = y > 362 ? 13 : 0;
                bits[j * width + i] = rgb(45 + v - base, 49 + v - base, 22 + v * .55 - base / 2);
            }
        }
    SelectObject(dc, GetStockObject(NULL_PEN));
    SelectObject(dc, GetStockObject(DC_BRUSH));
    auto color = [&](COLORREF c) { SetDCBrushColor(dc, c); };
    auto rect = [&](int x, int y, int w, int h) {
        Rectangle(dc, 2 * x, 2 * y, 2 * (x + w), 2 * (y + h));
    };
    color(RGB(255, 220, 126));
    Ellipse(dc, 1518, 88, 1612, 182);
    int saved = SaveDC(dc);
    IntersectClipRect(dc, 0, 0, width, 238);
    for (int layer = 0; layer < 3; layer++) {
        color(layer == 0 ? RGB(132, 107, 53) : layer == 1 ? RGB(86, 76, 39) : RGB(41, 43, 22));
        for (int x = 292; x < 960;) {
            int w = 6 + random() % 27;
            int y = 84 + layer * 10 + random() % 16;
            rect(x, y, w, 38);
            if (random() % 3 == 0)
                rect(x + 2, y - 4, w / 2, 5);
            if (random() % 6 == 0)
                rect(x + 4, y - 13, 1, 16);
            if (random() % 3 == 0)
                rect(x - 1, y, w + 2, 2);
            x += w - 1;
        }
    }
    auto silhouette = [&](double x, double y, double scale, double angle) {
        double u = cos(angle) * scale * 2, v = sin(angle) * scale * 2;
        return [=](double a, double b) {
            return POINT{LONG(x * 2 + a * u - b * v), LONG(y * 2 + a * v + b * u)};
        };
    };
    using Coord = std::pair<double, double>;
    auto shape = [&](auto map, std::initializer_list<Coord> list) {
        vector<POINT> pts;
        for (auto p : list)
            pts.push_back(map(p.first, p.second));
        Polygon(dc, pts.data(), int(pts.size()));
    };
    auto palm = [&](double x, double y, double s, double lean) {
        auto p = silhouette(x, y, s, lean);
        shape(p, {{-3, 82}, {-1, 25}, {0, 0}, {2, 0}, {2, 27}, {5, 82}});
        for (int k = 0; k < 11; k++) {
            double a = k * .57, span = 19 + random() % 16;
            double dx = cos(a) * span, dy = sin(a) * span * .66 - 10;
            auto leaf = [&](double t, double b) { return p(dx * t, dy * t + 18 * t * t + b); };
            shape(leaf, {{0, 0},
                         {.33, -2},
                         {.68, -2},
                         {.88, 0},
                         {1, 3},
                         {.76, 1},
                         {.69, 4},
                         {.69, 1},
                         {.52, 5},
                         {.53, 1},
                         {.37, 4},
                         {.39, 2},
                         {0, 1}});
        }
    };
    color(RGB(48, 47, 21));
    palm(352, 80, .54, .12);
    palm(440, 72, .6, -.08);
    palm(542, 53, .93, -.18);
    color(RGB(23, 26, 13));
    palm(491, 32, 1.28, .09);
    palm(466, 59, .85, -.12);
    palm(331, 98, .48, -.11);
    // Coordinates follow the Army UH-60A three-view, side elevation.
    // Datum is the main rotor hub at (361,232) on the 574 x 385 sheet.
    auto hawk = [&](double x, double y, double s, double bank) {
        auto plane = silhouette(x, y, s, bank);
        auto p = [&](double u, double v) { return plane(u - 361, v - 232); };
        const auto black = RGB(18, 22, 12);
        color(black);
        // Glazed cockpit, flat cabin floor and taper to the tail gearbox.
        shape(p, {{287, 275}, {289, 271}, {293, 268}, {298, 267}, {309, 256}, {316, 253},
                  {339, 253}, {347, 251}, {367, 249}, {406, 249}, {414, 254}, {432, 257},
                  {489, 264}, {502, 257}, {511, 268}, {496, 274}, {471, 277}, {421, 280},
                  {403, 281}, {325, 282}, {312, 283}, {296, 282}, {290, 280}});
        // Engine fairings, exhaust and transmission.
        shape(p, {{313, 254},
                  {328, 249},
                  {349, 244},
                  {373, 244},
                  {397, 242},
                  {406, 244},
                  {414, 250},
                  {428, 256},
                  {417, 257},
                  {398, 254},
                  {378, 256},
                  {324, 256}});
        shape(p, {{354, 247},
                  {355, 238},
                  {358, 237},
                  {358, 231},
                  {364, 231},
                  {364, 237},
                  {368, 238},
                  {368, 246}});
        shape(p, {{350, 233}, {354, 229}, {369, 228}, {372, 232}, {364, 235}, {355, 235}});
        // Tail pylon rises from the end of the boom. Stabilator sits below the rotor.
        shape(p, {{485, 266},
                  {493, 263},
                  {524, 225},
                  {539, 224},
                  {530, 248},
                  {519, 250},
                  {508, 266},
                  {497, 271}});
        shape(p, {{506, 261}, {517, 262}, {528, 272}, {509, 268}});
        for (int k = 0; k < 4; k++) {
            double a = -.45 + k * 1.57079633;
            auto blade = [&](double u, double v) {
                return p(527 + u * cos(a) - v * sin(a), 228 + u * sin(a) + v * cos(a));
            };
            shape(blade,
                  {{0, -1.5}, {9, -1.5}, {10, -2.4}, {28, -2.4}, {29, 1.4}, {10, 1.4}, {8, 1}, {0, 1}});
        }
        // Slight obliquity separates the four blades in the side view.
        shape(p, {{235, 239},
                  {352, 231},
                  {370, 230},
                  {489, 223},
                  {489, 225},
                  {367, 233},
                  {352, 234},
                  {235, 241}});
        shape(p, {{282, 228}, {357, 230}, {441, 234}, {441, 236}, {359, 233}, {282, 230}});
        shape(p, {{318, 281}, {324, 279}, {340, 285}, {341, 289}});
        shape(p, {{333, 278}, {340, 277}, {343, 287}, {338, 289}});
        shape(p, {{470, 275}, {475, 274}, {486, 285}, {484, 287}});
        shape(p, {{478, 275}, {483, 275}, {486, 284}});
        shape(p, {{374, 280}, {377, 280}, {378, 286}});
        for (auto [u, v, r] :
             {std::tuple{340, 287, 7}, std::tuple{487, 286, 3}, std::tuple{528, 227, 4}}) {
            POINT q = p(u, v);
            int rr = int(2 * r * s);
            Ellipse(dc, q.x - rr, q.y - rr, q.x + rr, q.y + rr);
        }
        color(RGB(172, 127, 54));
        shape(p, {{300, 267}, {310, 256}, {313, 256}, {307, 268}});
        shape(p, {{309, 269}, {315, 257}, {322, 257}, {322, 270}});
        shape(p, {{326, 258}, {339, 258}, {339, 273}, {326, 273}});
        shape(p, {{348, 258}, {359, 258}, {359, 271}, {348, 271}});
        shape(p, {{362, 258}, {374, 258}, {374, 271}, {362, 271}});
        color(RGB(72, 65, 35));
        shape(p, {{383, 254}, {402, 252}, {412, 255}, {401, 255}});
        shape(p, {{387, 247}, {397, 244}, {404, 248}, {398, 251}, {389, 251}});
        shape(p, {{330, 258}, {332, 258}, {332, 274}, {330, 274}});
        shape(p, {{425, 259}, {484, 265}, {486, 267}, {429, 261}});
        shape(p, {{376, 257}, {378, 257}, {378, 279}, {376, 279}});
    };
    hawk(679, 41, .85, -.035);
    RestoreDC(dc, saved);
    GdiFlush();
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++) {
            auto &b = bits[y * width + x];
            int noise = int(random() % 23) - 11 - (y % 6 == 0 ? 9 : 0);
            b = rgb(GetBValue(b) + noise, GetGValue(b) + noise, GetRValue(b) + noise);
        }
    SelectObject(dc, old);
    DeleteDC(dc);
    return bitmap;
}
