#include "core.hpp"
#include "retail.hpp"
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <poll.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

namespace ob {
namespace {
struct Handle {
    int fd;
    explicit Handle(int f) : fd(f) {
        if (fd < 0)
            throw runtime_error("Cannot open Wine request channel");
    }
    Handle(const Handle &) = delete;
    ~Handle() { close(fd); }
};

struct Mailbox {
    char dir[64] = "/tmp/openbhd-launcher-XXXXXX";
    Mailbox() {
        if (!mkdtemp(dir))
            throw runtime_error("Cannot reserve Wine request directory");
    }
    ~Mailbox() {
        std::error_code ec;
        fs::remove(fs::path(dir) / "pending", ec);
        fs::remove(fs::path(dir) / "request", ec);
        rmdir(dir);
    }
    string take() const {
        auto path = fs::path(dir) / "request";
        int input = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
        if (input < 0 && errno == ENOENT)
            return {};
        if (unlink(path.c_str()) < 0) {
            if (input >= 0)
                close(input);
            throw runtime_error("Cannot consume Wine request");
        }
        Handle h(input);
        struct stat info{};
        if (fstat(input, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size <= 0 || info.st_size > 65536)
            throw runtime_error("Invalid Wine request size");
        string data(size_t(info.st_size), '\0');
        if (read(input, data.data(), data.size()) != info.st_size)
            throw runtime_error("Incomplete Wine request");
        return data;
    }
};

// The Win32 launcher supplies only an action and a game location. Resolve
// every program from the local project configuration, never from the request.
Args decodeRequest(const string &request) {
    if (request == "server")
        return {"python3", project(true) / "server.py"};
    auto sep = request.find('\n');
    if (sep == string::npos || request.find_first_of("\r\0", 0, 2) != string::npos)
        throw runtime_error("Invalid launcher request");
    auto action = request.substr(0, sep), game = request.substr(sep + 1);
    if ((action != "editor" && action != "server" && action != "classic" && action != "enhanced") ||
        game.size() < 3 || game[1] != ':' || game[2] != '\\' || game.find('\n') != string::npos ||
        !((game[0] >= 'A' && game[0] <= 'Z') || (game[0] >= 'a' && game[0] <= 'z')))
        throw runtime_error("Invalid launcher request");
    Config cfg;
    cfg.game = retail::winepath(game, true);
    if (!fs::path(cfg.game).is_absolute())
        throw runtime_error("Invalid Wine game location");
    auto args = command(action, cfg);
    // Wine play buttons start the default mission picker.
    if (action == "classic" || action == "enhanced")
        args.pop_back();
    return args;
}

int track(pid_t child) {
    auto fd = int(syscall(SYS_pidfd_open, child, 0));
    if (fd < 0)
        throw runtime_error("Cannot monitor the Wine process");
    return fd;
}
} // namespace

int wineUI(const string &game) {
    Mailbox box;
    Handle watch(inotify_init1(IN_CLOEXEC | IN_NONBLOCK));
    if (inotify_add_watch(watch.fd, box.dir, IN_MOVED_TO) < 0)
        throw runtime_error("Cannot watch Wine requests");
    auto engine = project();
    auto client = engine / "dist/native/BHD64";
    auto exe = here() / "OpenBHD.exe";
    if (!fs::is_regular_file(exe))
        throw runtime_error("Build OpenBHD.exe for retail options.");
    Env changes{{"OPENBHD_BRIDGE", retail::winepath(fs::path(box.dir) / "request")},
                {"OPENBHD_ROOT", retail::winepath(engine)},
                {"OPENBHD_LINUX_CLIENT", ""}};
    if (fs::is_regular_file(client) && !access(client.c_str(), X_OK))
        changes["OPENBHD_LINUX_CLIENT"] = retail::winepath(client);
    Args args{"wine", exe};
    if (!game.empty())
        args.push_back(retail::winepath(fs::absolute(game)));
    pid_t wine = spawn(args, changes, here());
    Handle owner(track(wine));
    vector<pollfd> events{{watch.fd, POLLIN, 0}, {owner.fd, POLLIN, 0}};
    map<int, pid_t> children;
    for (;;) {
        int n = poll(events.data(), events.size(), -1);
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0)
            throw runtime_error("Wine request poll failed");
        for (size_t i = events.size(); i-- > 2;) {
            if (!events[i].revents)
                continue;
            int fd = events[i].fd;
            while (waitpid(children.at(fd), nullptr, 0) < 0 && errno == EINTR) {
            }
            close(fd);
            children.erase(fd);
            events.erase(events.begin() + i);
        }
        alignas(inotify_event) char buf[4096];
        while (read(watch.fd, buf, sizeof(buf)) > 0) {
        }
        try {
            auto request = box.take();
            if (!request.empty()) {
                auto child = spawn(decodeRequest(request));
                int fd = track(child);
                children.emplace(fd, child);
                events.push_back({fd, POLLIN, 0});
            }
        } catch (const exception &e) {
            fprintf(stderr, "%s\n", e.what());
        }
        if (events[1].revents) {
            for (const auto &entry : children)
                close(entry.first);
            int status = 0;
            while (waitpid(wine, &status, 0) < 0)
                if (errno != EINTR)
                    throw runtime_error("Cannot wait for Wine");
            return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
        }
    }
}
} // namespace ob
