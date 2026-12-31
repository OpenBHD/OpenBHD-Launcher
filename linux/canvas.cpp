#include "canvas.hpp"
#include "core.hpp"
#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <png.h>
namespace ob {
struct Canvas::Fonts {
    FT_Library lib{};
    FT_Face faces[2]{};
    Fonts() {
        if (FT_Init_FreeType(&lib))
            throw runtime_error("Cannot start FreeType");
        for (int i = 0; i < 2; i++) {
            auto pattern = FcNameParse(reinterpret_cast<const FcChar8 *>(
                i ? "Liberation Sans:weight=bold" : "Liberation Sans"));
            FcConfigSubstitute(nullptr, pattern, FcMatchPattern);
            FcDefaultSubstitute(pattern);
            FcResult result;
            auto face = FcFontMatch(nullptr, pattern, &result);
            FcPatternDestroy(pattern);
            FcChar8 *path = nullptr;
            if (!face || FcPatternGetString(face, FC_FILE, 0, &path) != FcResultMatch ||
                FT_New_Face(lib, reinterpret_cast<const char *>(path), 0, &faces[i]))
                throw runtime_error("Install a TrueType sans serif font");
            FcPatternDestroy(face);
        }
    }
    ~Fonts() {
        for (auto f : faces)
            FT_Done_Face(f);
        FT_Done_FreeType(lib);
    }
    FT_Face use(int px, bool bold) {
        auto f = faces[bold];
        FT_Set_Pixel_Sizes(f, 0, px);
        return f;
    }
};
Canvas::~Canvas() = default;
Canvas::Canvas() : fonts(make_unique<Fonts>()), bg(W * H) {
    png_image png{};
    png.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_file(&png, (here() / "menu.png").c_str()) || png.width != W ||
        png.height != H)
        throw runtime_error("Missing or invalid menu.png");
    png.format = PNG_FORMAT_BGRA;
    if (!png_image_finish_read(&png, nullptr, bg.data(), 0, nullptr))
        throw runtime_error("Cannot decode menu.png");
    png_image_free(&png);
    pixels = bg;
    box(32, 21, 108, 23, 0x0b0c04);
    text(32, 21, 108, "DELTA FORCE", 14, cream, true, true);
    text(150, 21, 330, "BLACK HAWK DOWN", 14, gold, true);
    text(32, 52, 450, "OPENBHD", 42, 0x080900, true);
    text(30, 49, 450, "OPENBHD", 42, cream, true);
    box(0, 118, W, 1, 0x8e7539);
    box(700, 119, 1, 411, 0x907538);
    box(0, 530, W, 1, 0x907538);
    box(32, 450, 636, 1, 0x907538);
    for (int y : {166, 371})
        box(728, y, 195, 1, 0x907538);
    text(728, 138, 195, "OPENBHD   64-BIT", 15, gold, true);
    text(728, 343, 195, "TOOLS", 15, gold, true);
    bg = pixels;
}
void Canvas::begin() { pixels = bg; }
void Canvas::box(int x, int y, int w, int h, uint32_t color) {
    int a = max(0, x), b = min(W, x + w);
    if (a >= b)
        return;
    for (int j = max(0, y); j < min(H, y + h); j++)
        fill_n(pixels.begin() + j * W + a, b - a, color | 0xff000000u);
}
void Canvas::frame(int x, int y, int w, int h, uint32_t c) {
    box(x, y, w, 1, c);
    box(x, y + h - 1, w, 1, c);
    box(x, y, 1, h, c);
    box(x + w - 1, y, 1, h, c);
}
static unsigned nextChar(string_view &s) {
    unsigned c = (unsigned char)s.front();
    s.remove_prefix(1);
    if (c < 128)
        return c;
    int n = c < 194 || c > 244 ? 0 : c < 224 ? 1 : c < 240 ? 2 : 3;
    if (!n)
        return 0xfffd;
    c &= 127u >> (n + 1);
    while (n--) {
        if (s.empty() || (s.front() & 192) != 128)
            return 0xfffd;
        c = (c << 6) | (s.front() & 63);
        s.remove_prefix(1);
    }
    return c;
}
int Canvas::measure(string_view s, int px, bool bold) {
    auto f = fonts->use(px, bold);
    int width = 0;
    while (!s.empty())
        if (!FT_Load_Char(f, nextChar(s), FT_LOAD_DEFAULT))
            width += f->glyph->advance.x >> 6;
    return width;
}
int Canvas::text(int x, int y, int width, string_view s, int px, uint32_t color, bool bold,
                 bool center) {
    auto f = fonts->use(px, bold);
    int left = x, right = x + width;
    if (center)
        x += max(0, (width - measure(s, px, bold)) / 2);
    int baseline = y + px;
    while (!s.empty() && x < right) {
        if (FT_Load_Char(f, nextChar(s), FT_LOAD_RENDER))
            continue;
        auto g = f->glyph;
        auto &b = g->bitmap;
        int gx = x + g->bitmap_left, gy = baseline - g->bitmap_top;
        for (int j = 0; j < int(b.rows); j++) {
            int yy = gy + j;
            if (yy < 0 || yy >= H)
                continue;
            for (int i = 0; i < int(b.width); i++) {
                int xx = gx + i;
                if (xx < max(left, 0) || xx >= min(right, W))
                    continue;
                unsigned a = b.buffer[j * b.pitch + i];
                if (!a)
                    continue;
                auto &d = pixels[yy * W + xx];
                auto mix = [&](unsigned mask) {
                    return (((d & mask) * (255 - a) + (color & mask) * a + mask) >> 8) & mask;
                };
                d = 0xff000000u | mix(0xff00ff) | mix(0xff00);
            }
        }
        x += g->advance.x >> 6;
    }
    return x;
}
void Canvas::button(int x, int y, int w, int h, string_view s, bool focus, bool active, bool enabled,
                    bool exit) {
    auto rim = enabled ? 0x9b8144 : 0x645934;
    frame(x, y, w, h, focus || active ? 0xffca68 : rim);
    frame(x + 1, y + 1, w - 2, h - 2, focus ? 0xffca68 : rim);
    box(x + 2, y + 2, w - 4, h - 4, 0x201d0e);
    box(x + 2, y + 2, w - 5, 3, exit ? 0xb76239 : 0xb8a464);
    box(x + 2, y + 2, 2, h - 6, 0x91804c);
    for (int i = 5; i < h - 5; i++)
        box(x + 4, y + i, w - 9, 1,
            (exit     ? 0x992f10
             : active ? 0xa35512
                      : 0x5c5722) -
                (i / 3) * 0x010101);
    text(x, y + (h - 18) / 2, w, s, 14, enabled ? cream : 0xb0a77d, false, true);
}
} // namespace ob
