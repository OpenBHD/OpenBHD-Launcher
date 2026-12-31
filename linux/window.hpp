#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ob {
constexpr int W = 952, H = 610;
using Image = std::vector<uint32_t>; // opaque ARGB8888, W by H
enum class Key {
    Text,
    Back,
    Delete,
    Left,
    Right,
    Up,
    Down,
    Home,
    End,
    PageUp,
    PageDown,
    Tab,
    Enter,
    Escape,
    Space,
    F5,
    SelectAll,
    Paste
};
struct UI {
    virtual void click(int x, int y) = 0; // on left press
    virtual void wheel(int steps) = 0;    // positive down
    virtual void key(Key key, const std::string &utf8 = {}) = 0;
    virtual void quit() = 0;
    virtual ~UI() = default;
};
struct Window {
    virtual int fd() const = 0;
    virtual void dispatch() = 0; // nonblocking, drain events and flush before next poll
    virtual void draw(const Image &image) = 0;
    virtual void minimize() = 0;
    virtual void hide() = 0;
    virtual void show() = 0;
    virtual ~Window() = default;
};
std::unique_ptr<Window> x11(UI &);
std::unique_ptr<Window> wayland(UI &);
} // namespace ob
