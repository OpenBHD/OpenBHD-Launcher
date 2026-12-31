#include "window.hpp"
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <algorithm>
#include <cstdlib>
#include <stdexcept>

namespace ob {
// Both display servers use XKB keysyms.
bool sendKey(UI &ui, unsigned long sym, bool ctrl, const std::string &text) {
    if (ctrl) {
        if (sym == XK_a || sym == XK_A)
            ui.key(Key::SelectAll);
        return sym == XK_v || sym == XK_V;
    }
    switch (sym) {
    case XK_BackSpace:
        ui.key(Key::Back);
        break;
    case XK_Delete:
        ui.key(Key::Delete);
        break;
    case XK_Left:
        ui.key(Key::Left);
        break;
    case XK_Right:
        ui.key(Key::Right);
        break;
    case XK_Up:
        ui.key(Key::Up);
        break;
    case XK_Down:
        ui.key(Key::Down);
        break;
    case XK_Page_Up:
        ui.key(Key::PageUp);
        break;
    case XK_Page_Down:
        ui.key(Key::PageDown);
        break;
    case XK_Home:
        ui.key(Key::Home);
        break;
    case XK_End:
        ui.key(Key::End);
        break;
    case XK_Tab:
        ui.key(Key::Tab);
        break;
    case XK_Return:
    case XK_KP_Enter:
        ui.key(Key::Enter);
        break;
    case XK_Escape:
        ui.key(Key::Escape);
        break;
    case XK_space:
        ui.key(Key::Space, " ");
        break;
    case XK_F5:
        ui.key(Key::F5);
        break;
    default:
        if (!text.empty() && static_cast<unsigned char>(text.front()) >= 32)
            ui.key(Key::Text, text);
    }
    return false;
}

namespace {
struct X11 final : Window {
    UI &ui;
    Display *d = nullptr;
    ::Window win{};
    Atom closeAtom{}, clipboard{}, utf8{}, property{};
    XIM im{};
    XIC ic{};
    int w = W, h = H;
    Image pixels;
    XImage *frame = nullptr;
    explicit X11(UI &u) : ui(u) {}
    void start() {
        d = XOpenDisplay(nullptr);
        if (!d)
            throw std::runtime_error("Cannot open the X11 display");
        int screen = DefaultScreen(d);
        win = XCreateSimpleWindow(d, RootWindow(d, screen), 0, 0, W, H, 0, 0, 0);
        XStoreName(d, win, "OpenBHD Launcher");
        char id[] = "org.openbhd.Launcher";
        XClassHint app{id, id};
        XSetClassHint(d, win, &app);
        XSizeHints hints{};
        hints.flags = PMinSize | PMaxSize;
        hints.min_width = hints.max_width = W;
        hints.min_height = hints.max_height = H;
        XSetWMNormalHints(d, win, &hints);
        closeAtom = XInternAtom(d, "WM_DELETE_WINDOW", False);
        XSetWMProtocols(d, win, &closeAtom, 1);
        clipboard = XInternAtom(d, "CLIPBOARD", False);
        utf8 = XInternAtom(d, "UTF8_STRING", False);
        property = XInternAtom(d, "OPENBHD_SELECTION", False);
        XSelectInput(d, win,
                     ExposureMask | StructureNotifyMask | FocusChangeMask | KeyPressMask | ButtonPressMask);
        im = XOpenIM(d, nullptr, nullptr, nullptr);
        if (im)
            ic = XCreateIC(im, XNInputStyle, XIMPreeditNothing | XIMStatusNothing, XNClientWindow, win,
                           nullptr);
        show();
    }
    void releaseFrame() {
        if (!frame)
            return;
        if (frame->data == reinterpret_cast<char *>(pixels.data()))
            frame->data = nullptr;
        XDestroyImage(frame);
        frame = nullptr;
    }
    ~X11() {
        releaseFrame();
        if (ic)
            XDestroyIC(ic);
        if (im)
            XCloseIM(im);
        if (win)
            XDestroyWindow(d, win);
        if (d)
            XCloseDisplay(d);
    }
    int fd() const override { return ConnectionNumber(d); }
    void hide() override {
        XUnmapWindow(d, win);
        XFlush(d);
    }
    void show() override {
        XMapRaised(d, win);
        XFlush(d);
    }
    void minimize() override {
        XIconifyWindow(d, win, DefaultScreen(d));
        XFlush(d);
    }
    void upload() {
        if (pixels.empty())
            return;
        if (!frame || frame->width != w || frame->height != h) {
            releaseFrame();
            int s = DefaultScreen(d);
            frame =
                XCreateImage(d, DefaultVisual(d, s), DefaultDepth(d, s), ZPixmap, 0, nullptr, w, h, 32, 0);
            if (!frame)
                throw std::runtime_error("Cannot create X11 image");
            // At native size Xlib can read the retained image directly.
            if (w == W && h == H && frame->bits_per_pixel == 32 && frame->bytes_per_line == W * 4)
                frame->data = reinterpret_cast<char *>(pixels.data());
            else
                frame->data = static_cast<char *>(calloc(h, frame->bytes_per_line));
            if (!frame->data)
                throw std::bad_alloc();
        }
        if (frame->data != reinterpret_cast<char *>(pixels.data()))
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    auto p = pixels[(y * H / h) * W + x * W / w];
                    if (frame->bits_per_pixel == 16)
                        p = ((p >> 8) & 0xf800) | ((p >> 5) & 0x7e0) | ((p >> 3) & 31);
                    XPutPixel(frame, x, y, p);
                }
    }
    void present() {
        if (frame)
            XPutImage(d, win, DefaultGC(d, DefaultScreen(d)), frame, 0, 0, 0, 0, w, h);
        XFlush(d);
    }
    void draw(const Image &src) override {
        if (src.size() != W * H)
            throw std::runtime_error("Invalid frame");
        if (pixels.empty())
            pixels.resize(W * H);
        std::copy(src.begin(), src.end(), pixels.begin());
        upload();
        present();
    }
    void paste() {
        Atom type;
        int format;
        unsigned long count, left;
        unsigned char *value = nullptr;
        int result =
            XGetWindowProperty(d, win, property, 0, 4096, True, utf8, &type, &format, &count, &left, &value);
        if (result == Success && value && !left && type == utf8 && format == 8 && count)
            ui.key(Key::Paste, std::string(reinterpret_cast<char *>(value), count));
        if (value)
            XFree(value);
    }
    void dispatch() override {
        bool redraw = false;
        while (XPending(d)) {
            XEvent e;
            XNextEvent(d, &e);
            if (XFilterEvent(&e, None))
                continue;
            switch (e.type) {
            case FocusIn:
                if (ic)
                    XSetICFocus(ic);
                break;
            case FocusOut:
                if (ic)
                    XUnsetICFocus(ic);
                break;
            case ConfigureNotify:
                if (w != e.xconfigure.width || h != e.xconfigure.height) {
                    w = e.xconfigure.width;
                    h = e.xconfigure.height;
                    if (w < 1 || h < 1 || w > 8192 || h > 8192)
                        throw std::runtime_error("Invalid window size");
                    upload();
                    redraw = true;
                }
                break;
            case Expose:
                redraw = true;
                break;
            case ClientMessage:
                if (Atom(e.xclient.data.l[0]) == closeAtom)
                    ui.quit();
                break;
            case SelectionNotify:
                if (e.xselection.property == property)
                    paste();
                break;
            case ButtonPress:
                if (e.xbutton.button == 1)
                    ui.click(e.xbutton.x * W / w, e.xbutton.y * H / h);
                if (e.xbutton.button == 4 || e.xbutton.button == 5)
                    ui.wheel(e.xbutton.button == 4 ? -1 : 1);
                break;
            case KeyPress: {
                KeySym sym = 0;
                char bytes[128];
                Status status{};
                int n = ic ? Xutf8LookupString(ic, &e.xkey, bytes, sizeof(bytes), &sym, &status)
                           : XLookupString(&e.xkey, bytes, sizeof(bytes), &sym, nullptr);
                if (n >= 0 && n <= int(sizeof(bytes)) &&
                    sendKey(ui, sym, e.xkey.state & ControlMask, std::string(bytes, n)))
                    XConvertSelection(d, clipboard, utf8, property, win, e.xkey.time);
                break;
            }
            }
        }
        if (redraw)
            present();
        XFlush(d);
    }
};
} // namespace
std::unique_ptr<Window> x11(UI &ui) {
    auto x = std::make_unique<X11>(ui);
    x->start();
    return x;
}
} // namespace ob
