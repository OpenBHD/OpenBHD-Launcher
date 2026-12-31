#include "sandbox.hpp"
#include "app.hpp"
#include "../launcher/update/install.hpp"
#include <clocale>
#include <csignal>
#include <iostream>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/signalfd.h>
#include <unistd.h>
namespace ob {
App::App(Desktop &d, string backend, const string &game) : desktop(d) {
    cfg.load();
    if (!game.empty())
        cfg.game = game;
    pageTo(0);
    bool automatic = backend.empty();
    if (automatic)
        backend = env("WAYLAND_DISPLAY").empty() ? "x11" : "wayland";
    if (backend == "wayland") {
        try {
            window = wayland(*this);
        } catch (const runtime_error &) {
            if (!automatic || env("DISPLAY").empty())
                throw;
            window = x11(*this);
        }
    } else if (backend == "x11")
        window = x11(*this);
    else
        throw runtime_error("Unknown display backend");
    sigset_t mask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGCHLD);
    if (sigprocmask(SIG_BLOCK, &mask, nullptr))
        throw runtime_error("Cannot watch child processes");
    signals = signalfd(-1, &mask, SFD_CLOEXEC | SFD_NONBLOCK);
    wake = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (signals < 0 || wake < 0)
        throw runtime_error("Cannot create launcher event queue");
    desktop.quit = [this] { quit(); };
    desktop.restore = [this] { restore(); };
    desktop.changed = [this] {
        dirty = true;
        if (hidden && !desktop.tray())
            restore();
    };
    desktop.selected = [this](string path) {
        try {
            setGame(path);
        } catch (const exception &e) {
            message = e.what();
            dirty = true;
        }
    };
    desktop.fallback = [this] {
        try {
            browse(cfg.game);
        } catch (const exception &e) {
            message = e.what();
            dirty = true;
        }
    };
}
App::~App() {
    if (result.valid())
        result.wait();
    close(wake);
    close(signals);
}
int App::run(bool smoke) {
    const auto until = chrono::steady_clock::now() + chrono::milliseconds(600);
    while (running) {
        window->dispatch();
        desktop.dispatch();
        if (!running)
            break;
        if (dirty && !hidden)
            render();
        pollfd fds[] = {{window->fd(), POLLIN, 0},
                        {desktop.fd(), desktop.events(), 0},
                        {wake, POLLIN, 0},
                        {signals, POLLIN, 0}};
        int timeout = desktop.timeout();
        if (smoke) {
            auto left = chrono::duration_cast<chrono::milliseconds>(until - chrono::steady_clock::now())
                            .count();
            if (left <= 0)
                break;
            timeout = timeout < 0 ? int(left) : min(timeout, int(left));
        }
        int rc = poll(fds, 4, timeout);
        if (rc < 0) {
            if (errno == EINTR)
                continue;
            throw runtime_error("Launcher event queue failed");
        }
        if (fds[0].revents & (POLLHUP | POLLERR | POLLNVAL))
            throw runtime_error("Display connection closed");
        if (fds[2].revents & POLLIN)
            complete();
        if (fds[3].revents & POLLIN) {
            signalfd_siginfo info;
            while (read(signals, &info, sizeof(info)) == sizeof(info)) {
            }
            updateChildren();
        }
    }
    save();
    return 0;
}
} // namespace ob
#include "crash.hpp"
int main(int argc, char **argv) try {
    bool original = argc > 1 && !std::strcmp(argv[1], "--original-launcher");
    if (!original && (argc == 1 || argv[1][0] != '-' || !std::strcmp(argv[1], "--x11") ||
                      !std::strcmp(argv[1], "--wayland"))) {
        try {
            auto target = updates::launcher();
            if (!target.empty() && !std::filesystem::equivalent(target, "/proc/self/exe"))
                execv(target.c_str(), argv);
        } catch (const std::exception &) {
            std::cerr << "Using the original launcher. Check the managed installation.\n";
        }
    }
    crash::start();
    if (argc == 2 && !std::strcmp(argv[1], "--crash-report")) return crash::review();
    using namespace ob;
    obhd::harden(obhd::Role::Launcher);
    setlocale(LC_CTYPE, "");
    string backend, game;
    bool smoke = false, wine = false;
    for (int i = 1; i < argc; i++) {
        string opt = argv[i];
        if (i == 1 && original)
            continue;
        if (opt == "--install" || opt == "--remove") {
            installDesktop(opt == "--remove");
            return 0;
        }
        if (opt == "--wine")
            wine = true;
        else if (opt == "--smoke-test")
            smoke = true;
        else if (opt == "--wayland" || opt == "--x11")
            backend = opt.substr(2);
        else if (opt == "--help") {
            cout
                << "OpenBHD [--x11 | --wayland | --wine] [GAME_FOLDER]\nOpenBHD --install | --remove\n";
            return 0;
        } else if (!opt.empty() && opt.front() != '-' && game.empty()) {
            auto path = fs::absolute(opt);
            game = (!wine && fs::is_regular_file(path) ? path.parent_path() : path).string();
        } else
            throw runtime_error("Invalid option. See OpenBHD --help.");
    }
    if (wine)
        return wineUI(game);
    Desktop desktop;
    if (desktop.secondary())
        return 0;
    return App(desktop, backend, game).run(smoke);
} catch (const std::exception &e) {
    std::cerr << "OpenBHD: " << e.what() << '\n';
    return 1;
}
