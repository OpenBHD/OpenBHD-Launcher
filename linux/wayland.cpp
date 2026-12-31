#include "viewporter.h"
#include "window.hpp"
#include "xdg-shell.h"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <stdexcept>
#include <sys/epoll.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include <wayland-cursor.h>
#include <xkbcommon/xkbcommon.h>

namespace ob {
bool sendKey(UI &, unsigned long, bool, const std::string &);
namespace {
template <class T> T *need(T *p) {
    if (!p)
        throw std::runtime_error("Missing Wayland interface");
    return p;
}
struct Wayland final : Window {
    UI &ui;
    wl_display *d{};
    wl_compositor *compositor{};
    wl_shm *shm{};
    wl_seat *seat{};
    wl_pointer *pointer{};
    wl_keyboard *keyboard{};
    wl_surface *surface{}, *cursorSurface{};
    wl_cursor_theme *theme{};
    xdg_wm_base *shell{};
    xdg_surface *role{};
    xdg_toplevel *top{};
    wp_viewporter *viewporter{};
    wp_viewport *viewport{};
    xkb_context *context{};
    xkb_state *keys{};
    int queue = -1, clipboard = -1;
    wl_data_device_manager *manager{};
    wl_data_device *device{};
    struct Offer {
        wl_data_offer *obj{};
        const char *mime{};
        void reset() {
            if (obj)
                wl_data_offer_destroy(obj);
            obj = nullptr;
            mime = nullptr;
        }
    } incoming, selection;
    std::string paste;
    int w = W, h = H, x = 0, y = 0;
    bool configured = false, visible = false, dirty = false;
    static constexpr size_t bytes = W * H * 4;
    struct Buffer {
        wl_buffer *obj{};
        void *pixels = MAP_FAILED;
        bool busy = false;
        void init(wl_shm *poolSource) {
            int file = memfd_create("OpenBHD", MFD_CLOEXEC);
            if (file < 0)
                throw std::runtime_error("Cannot allocate window");
            if (ftruncate(file, bytes) == 0)
                pixels = mmap(nullptr, bytes, PROT_WRITE | PROT_READ, MAP_SHARED, file, 0);
            wl_shm_pool *pool = pixels != MAP_FAILED ? wl_shm_create_pool(poolSource, file, bytes) : nullptr;
            close(file);
            obj = wl_shm_pool_create_buffer(need(pool), 0, W, H, W * 4, WL_SHM_FORMAT_XRGB8888);
            wl_shm_pool_destroy(pool);
            static const wl_buffer_listener listener{
                [](void *data, wl_buffer *) { static_cast<Buffer *>(data)->busy = false; }};
            wl_buffer_add_listener(need(obj), &listener, this);
        }
    } buffers[2];
    Image pixels;
    static Wayland &self(void *p) { return *static_cast<Wayland *>(p); }
    explicit Wayland(UI &u) : ui(u) {}
    static void global(void *p, wl_registry *r, uint32_t id, const char *iface, uint32_t version) {
        auto &a = self(p);
        auto bind = [&](auto *&slot, const wl_interface &type) {
            if (!slot && !strcmp(type.name, iface))
                slot = static_cast<std::remove_reference_t<decltype(slot)>>(
                    wl_registry_bind(r, id, &type, std::min(version, 1u)));
        };
        bind(a.compositor, wl_compositor_interface);
        bind(a.seat, wl_seat_interface);
        bind(a.shm, wl_shm_interface);
        bind(a.shell, xdg_wm_base_interface);
        bind(a.manager, wl_data_device_manager_interface);
        bind(a.viewporter, wp_viewporter_interface);
    }
    void watch(int file, int op, uint32_t mask) {
        epoll_event event{};
        event.events = mask;
        event.data.fd = file;
        if (epoll_ctl(queue, op, file, &event) < 0)
            throw std::runtime_error("Cannot watch Wayland descriptor");
    }
    void watchSelection() {
        if (!manager)
            return;
        device = wl_data_device_manager_get_data_device(manager, seat);
        static const auto listener = [] {
            wl_data_device_listener l{};
            l.data_offer = [](void *p, wl_data_device *, wl_data_offer *offer) {
                auto &o = self(p).incoming;
                o.reset();
                o.obj = offer;
                static const auto mime = [] {
                    wl_data_offer_listener m{};
                    m.offer = [](void *q, wl_data_offer *, const char *name) {
                        auto &o = *static_cast<Offer *>(q);
                        if (!strcmp(name, "text/plain;charset=utf-8"))
                            o.mime = "text/plain;charset=utf-8";
                        if (!o.mime && !strcmp(name, "text/plain"))
                            o.mime = "text/plain";
                    };
                    return m;
                }();
                wl_data_offer_add_listener(offer, &mime, &o);
            };
            l.selection = [](void *p, wl_data_device *, wl_data_offer *off) {
                auto &a = self(p);
                a.selection.reset();
                if (off && off == a.incoming.obj) {
                    a.selection = a.incoming;
                    a.incoming = {};
                }
            };
            l.enter = [](void *, wl_data_device *, uint32_t, wl_surface *, wl_fixed_t, wl_fixed_t,
                         wl_data_offer *) {};
            l.leave = [](void *, wl_data_device *) {};
            l.motion = [](void *, wl_data_device *, uint32_t, wl_fixed_t, wl_fixed_t) {};
            l.drop = [](void *, wl_data_device *) {};
            return l;
        }();
        wl_data_device_add_listener(need(device), &listener, this);
    }
    void requestPaste() {
        if (!selection.mime || clipboard >= 0)
            return;
        int fds[2];
        if (pipe2(fds, O_CLOEXEC) < 0)
            return;
        if (fcntl(fds[0], F_SETFL, O_NONBLOCK) < 0) {
            close(fds[0]);
            close(fds[1]);
            return;
        }
        wl_data_offer_receive(selection.obj, selection.mime, fds[1]);
        close(fds[1]);
        clipboard = fds[0];
        paste.clear();
        watch(clipboard, EPOLL_CTL_ADD, EPOLLIN);
    }
    void receive() {
        char buf[4096];
        while (clipboard >= 0) {
            auto n = read(clipboard, buf, sizeof(buf));
            if (n < 0 && errno == EINTR)
                continue;
            if (n < 0 && errno == EAGAIN)
                break;
            if (n > 0 && paste.size() + n <= 16384) {
                paste.append(buf, n);
                continue;
            }
            close(clipboard);
            clipboard = -1;
            if (!n && !paste.empty())
                ui.key(Key::Paste, paste);
        }
    }
    static void keymap(void *p, wl_keyboard *, uint32_t fmt, int32_t file, uint32_t length) {
        auto &a = self(p);
        xkb_state_unref(a.keys);
        a.keys = nullptr;
        if (fmt == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 && length && length <= 16 * 1024 * 1024) {
            auto bytes = static_cast<char *>(mmap(nullptr, length, PROT_READ, MAP_PRIVATE, file, 0));
            if (bytes != MAP_FAILED) {
                auto map = xkb_keymap_new_from_buffer(a.context, bytes, length - 1, XKB_KEYMAP_FORMAT_TEXT_V1,
                                                      XKB_KEYMAP_COMPILE_NO_FLAGS);
                if (map) {
                    a.keys = xkb_state_new(map);
                    xkb_keymap_unref(map);
                }
                munmap(bytes, length);
            }
        }
        close(file);
    }
    static void key(void *p, wl_keyboard *, uint32_t, uint32_t, uint32_t code, uint32_t state) {
        auto &a = self(p);
        if (!a.keys || state != WL_KEYBOARD_KEY_STATE_PRESSED)
            return;
        auto sym = xkb_state_key_get_one_sym(a.keys, code + 8);
        bool ctrl = xkb_state_mod_name_is_active(a.keys, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0;
        char bytes[128] = {};
        xkb_state_key_get_utf8(a.keys, code + 8, bytes, sizeof(bytes));
        if (sendKey(a.ui, sym, ctrl, bytes))
            a.requestPaste();
    }
    static void movePointer(void *p, wl_pointer *, uint32_t, wl_fixed_t x, wl_fixed_t y) {
        auto &a = self(p);
        a.x = wl_fixed_to_int(x) * W / a.w;
        a.y = wl_fixed_to_int(y) * H / a.h;
    }
    static void enter(void *p, wl_pointer *ptr, uint32_t serial, wl_surface *, wl_fixed_t x, wl_fixed_t y) {
        movePointer(p, ptr, 0, x, y);
        auto &a = self(p);
        if (!a.theme)
            return;
        auto cursor = wl_cursor_theme_get_cursor(a.theme, "left_ptr");
        if (!cursor || !cursor->image_count)
            return;
        auto img = cursor->images[0];
        wl_pointer_set_cursor(ptr, serial, a.cursorSurface, img->hotspot_x, img->hotspot_y);
        wl_surface_attach(a.cursorSurface, wl_cursor_image_get_buffer(img), 0, 0);
        wl_surface_damage(a.cursorSurface, 0, 0, img->width, img->height);
        wl_surface_commit(a.cursorSurface);
    }
    static void caps(void *p, wl_seat *seat, uint32_t caps) {
        auto &a = self(p);
        static const auto kl = [] {
            wl_keyboard_listener l{};
            l.keymap = keymap;
            l.key = key;
            l.enter = [](void *, wl_keyboard *, uint32_t, wl_surface *, wl_array *) {};
            l.leave = [](void *, wl_keyboard *, uint32_t, wl_surface *) {};
            l.modifiers = [](void *q, wl_keyboard *, uint32_t, uint32_t d, uint32_t l, uint32_t k,
                             uint32_t g) {
                auto &b = self(q);
                if (b.keys)
                    xkb_state_update_mask(b.keys, d, l, k, 0, 0, g);
            };
            return l;
        }();
        static const auto pl = [] {
            wl_pointer_listener l{};
            l.enter = enter;
            l.motion = movePointer;
            l.leave = [](void *, wl_pointer *, uint32_t, wl_surface *) {};
            l.button = [](void *q, wl_pointer *, uint32_t serial, uint32_t, uint32_t button, uint32_t state) {
                auto &b = self(q);
                if (state != WL_POINTER_BUTTON_STATE_PRESSED || button != BTN_LEFT)
                    return;
                if (b.y < 112)
                    xdg_toplevel_move(b.top, b.seat, serial);
                else
                    b.ui.click(b.x, b.y);
            };
            l.axis = [](void *q, wl_pointer *, uint32_t, uint32_t axis, wl_fixed_t delta) {
                if (!axis && delta)
                    self(q).ui.wheel(delta > 0 ? 1 : -1);
            };
            return l;
        }();
        if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !a.keyboard) {
            a.keyboard = wl_seat_get_keyboard(seat);
            wl_keyboard_add_listener(need(a.keyboard), &kl, p);
        }
        if ((caps & WL_SEAT_CAPABILITY_POINTER) && !a.pointer) {
            a.pointer = wl_seat_get_pointer(seat);
            wl_pointer_add_listener(need(a.pointer), &pl, p);
        }
        if (!(caps & WL_SEAT_CAPABILITY_POINTER) && a.pointer) {
            wl_pointer_destroy(a.pointer);
            a.pointer = nullptr;
        }
        if (!(caps & WL_SEAT_CAPABILITY_KEYBOARD) && a.keyboard) {
            wl_keyboard_destroy(a.keyboard);
            a.keyboard = nullptr;
        }
    }
    void start() {
        context = need(xkb_context_new(XKB_CONTEXT_NO_FLAGS));
        d = need(wl_display_connect(nullptr));
        queue = epoll_create1(EPOLL_CLOEXEC);
        watch(wl_display_get_fd(d), EPOLL_CTL_ADD, EPOLLIN);
        auto reg = need(wl_display_get_registry(d));
        static const wl_registry_listener rl{global, [](void *, wl_registry *, uint32_t) {}};
        wl_registry_add_listener(reg, &rl, this);
        if (wl_display_roundtrip(d) < 0)
            throw std::runtime_error("Cannot connect to Wayland compositor");
        wl_registry_destroy(reg);
        static const xdg_wm_base_listener ping{
            [](void *, xdg_wm_base *s, uint32_t serial) { xdg_wm_base_pong(s, serial); }};
        xdg_wm_base_add_listener(need(shell), &ping, this);
        static const wl_seat_listener events{caps, [](void *, wl_seat *, const char *) {}};
        wl_seat_add_listener(need(seat), &events, this);
        surface = need(wl_compositor_create_surface(need(compositor)));
        cursorSurface = need(wl_compositor_create_surface(compositor));
        theme = wl_cursor_theme_load(nullptr, 24, need(shm));
        if (viewporter)
            viewport = wp_viewporter_get_viewport(viewporter, surface);
        for (auto &b : buffers)
            b.init(shm);
        role = need(xdg_wm_base_get_xdg_surface(shell, surface));
        static const xdg_surface_listener config{[](void *p, xdg_surface *r, uint32_t serial) {
            auto &a = self(p);
            xdg_surface_ack_configure(r, serial);
            a.configured = a.visible;
            a.dirty = true;
        }};
        xdg_surface_add_listener(role, &config, this);
        top = need(xdg_surface_get_toplevel(role));
        static const auto tl = [] {
            xdg_toplevel_listener l{};
            l.configure = [](void *p, xdg_toplevel *, int32_t w, int32_t h, wl_array *) {
                auto &a = self(p);
                if (a.viewport) {
                    a.w = w > 0 ? w : W;
                    a.h = h > 0 ? h : H;
                }
            };
            l.close = [](void *p, xdg_toplevel *) { self(p).ui.quit(); };
            return l;
        }();
        xdg_toplevel_add_listener(top, &tl, this);
        watchSelection();
        show();
    }
    ~Wayland() {
        if (clipboard >= 0)
            close(clipboard);
        if (queue >= 0)
            close(queue);
        selection.reset();
        incoming.reset();
        if (device)
            wl_data_device_destroy(device);
        if (manager)
            wl_data_device_manager_destroy(manager);
        if (keyboard)
            wl_keyboard_destroy(keyboard);
        if (pointer)
            wl_pointer_destroy(pointer);
        if (seat)
            wl_seat_destroy(seat);
        if (top)
            xdg_toplevel_destroy(top);
        if (role)
            xdg_surface_destroy(role);
        if (viewport)
            wp_viewport_destroy(viewport);
        if (viewporter)
            wp_viewporter_destroy(viewporter);
        if (surface)
            wl_surface_destroy(surface);
        if (cursorSurface)
            wl_surface_destroy(cursorSurface);
        if (theme)
            wl_cursor_theme_destroy(theme);
        for (auto &b : buffers) {
            if (b.obj)
                wl_buffer_destroy(b.obj);
            if (b.pixels != MAP_FAILED)
                munmap(b.pixels, bytes);
        }
        if (shell)
            xdg_wm_base_destroy(shell);
        if (compositor)
            wl_compositor_destroy(compositor);
        if (shm)
            wl_shm_destroy(shm);
        if (d)
            wl_display_disconnect(d);
        xkb_state_unref(keys);
        xkb_context_unref(context);
    }
    int fd() const override { return queue; }
    void flush() {
        bool wait = wl_display_flush(d) < 0;
        if (wait && errno != EAGAIN)
            throw std::runtime_error("Wayland connection lost");
        watch(wl_display_get_fd(d), EPOLL_CTL_MOD, wait ? EPOLLIN | EPOLLOUT : EPOLLIN);
    }
    void hide() override {
        if (!visible)
            return;
        visible = configured = false;
        wl_surface_attach(surface, nullptr, 0, 0);
        wl_surface_commit(surface);
        flush();
    }
    void show() override {
        if (visible)
            hide();
        visible = true;
        xdg_toplevel_set_title(top, "OpenBHD Launcher");
        xdg_toplevel_set_app_id(top, "org.openbhd.Launcher");
        xdg_toplevel_set_min_size(top, W, H);
        xdg_toplevel_set_max_size(top, W, H);
        wl_surface_commit(surface);
        flush();
    }
    void minimize() override {
        xdg_toplevel_set_minimized(top);
        flush();
    }
    void present() {
        if (!configured || !dirty || pixels.empty())
            return;
        for (auto &b : buffers) {
            if (b.busy)
                continue;
            memcpy(b.pixels, pixels.data(), bytes);
            b.busy = true;
            dirty = false;
            if (viewport)
                wp_viewport_set_destination(viewport, w, h);
            wl_surface_attach(surface, b.obj, 0, 0);
            wl_surface_damage(surface, 0, 0, w, h);
            wl_surface_commit(surface);
            break;
        }
    }
    void draw(const Image &src) override {
        if (src.size() != W * H)
            throw std::runtime_error("Invalid frame");
        pixels = src;
        dirty = true;
        present();
        flush();
    }
    void dispatch() override {
        if (wl_display_dispatch_pending(d) < 0)
            throw std::runtime_error("Wayland connection lost");
        epoll_event events[2];
        int n = epoll_wait(queue, events, 2, 0);
        for (int i = 0; i < n; i++) {
            if (events[i].data.fd == clipboard)
                receive();
            else if (events[i].events & (EPOLLIN | EPOLLERR | EPOLLHUP)) {
                if (wl_display_dispatch(d) < 0)
                    throw std::runtime_error("Wayland connection lost");
            }
        }
        present();
        flush();
    }
};
} // namespace
std::unique_ptr<Window> wayland(UI &ui) {
    auto wl = std::make_unique<Wayland>(ui);
    wl->start();
    return wl;
}
} // namespace ob
