#pragma once
#include "window.hpp"
#include <string_view>
namespace ob {
constexpr uint32_t gold = 0xf0ba59, cream = 0xfff1c3, muted = 0xd1cbb0;
struct Canvas {
    struct Fonts;
    std::unique_ptr<Fonts> fonts;
    Image bg, pixels;
    Canvas();
    ~Canvas();
    void begin();
    void box(int x, int y, int w, int h, uint32_t color);
    void frame(int x, int y, int w, int h, uint32_t color);
    int text(int x, int y, int width, std::string_view s, int px = 15, uint32_t color = cream,
             bool bold = false, bool center = false);
    int measure(std::string_view s, int px = 15, bool bold = false);
    void button(int x, int y, int w, int h, std::string_view label, bool focus, bool active = false,
                bool enabled = true, bool exit = false);
};
} // namespace ob
