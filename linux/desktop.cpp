#include "desktop.hpp"
#include <algorithm>
#include <cerrno>
#include <charconv>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <sys/stat.h>
#include <systemd/sd-bus.h>
#include <time.h>
#include <unistd.h>

namespace ob {
namespace {
namespace fs = std::filesystem;
constexpr auto service = "org.openbhd.Launcher";
constexpr auto item = "org.kde.StatusNotifierItem";
constexpr auto watcher = "org.kde.StatusNotifierWatcher";
constexpr auto menu = "com.canonical.dbusmenu";
constexpr auto portal = "org.freedesktop.portal.Desktop";
constexpr auto request = "org.freedesktop.portal.Request";
constexpr auto appPath = "/org/openbhd/Launcher";
constexpr auto itemPath = "/StatusNotifierItem";
constexpr auto menuPath = "/Menu";
constexpr auto flags = SD_BUS_VTABLE_UNPRIVILEGED;
constexpr auto constant = SD_BUS_VTABLE_PROPERTY_CONST;
using Message = std::unique_ptr<sd_bus_message, decltype(&sd_bus_message_unref)>;

fs::path executable() { return fs::read_symlink("/proc/self/exe"); }

std::string directory(std::string_view uri) {
    if (uri.substr(0, 8) != "file:///")
        return {};
    std::string path;
    for (size_t i = 7; i < uri.size(); ++i) {
        unsigned char ch = uri[i];
        if (ch == '%') {
            if (uri.size() - i < 3)
                return {};
            const auto *first = uri.data() + i + 1;
            auto result = std::from_chars(first, first + 2, ch, 16);
            if (result.ec != std::errc{} || result.ptr != first + 2)
                return {};
            i += 2;
        }
        if (!ch || ch == '\r' || ch == '\n')
            return {};
        path += char(ch);
    }
    return path;
}

std::string chosenUri(sd_bus_message *msg) {
    if (sd_bus_message_enter_container(msg, 'a', "{sv}") <= 0)
        return {};
    while (sd_bus_message_enter_container(msg, 'e', "sv") > 0) {
        const char *key;
        if (sd_bus_message_read(msg, "s", &key) <= 0)
            return {};
        if (!strcmp(key, "uris")) {
            const char *uri;
            if (sd_bus_message_enter_container(msg, 'v', "as") > 0 &&
                sd_bus_message_enter_container(msg, 'a', "s") > 0 &&
                sd_bus_message_read(msg, "s", &uri) > 0)
                return directory(uri);
            return {};
        }
        if (sd_bus_message_skip(msg, "v") <= 0 || sd_bus_message_exit_container(msg) < 0)
            return {};
    }
    return {};
}

int layout(sd_bus_message *out, int id, int depth) {
    if (sd_bus_message_open_container(out, 'r', "ia{sv}av") < 0 ||
        sd_bus_message_append(out, "i", id) < 0 ||
        sd_bus_message_append(out, "a{sv}", 1, id ? "label" : "children-display", "s",
                              id == 1   ? "Show OpenBHD"
                              : id == 2 ? "Quit"
                                        : "submenu") < 0 ||
        sd_bus_message_open_container(out, 'a', "v") < 0)
        return -ENOMEM;
    if (!id && depth) {
        for (int child : {1, 2})
            if (sd_bus_message_open_container(out, 'v', "(ia{sv}av)") < 0 ||
                layout(out, child, 0) < 0 || sd_bus_message_close_container(out) < 0)
                return -ENOMEM;
    }
    if (sd_bus_message_close_container(out) < 0)
        return -ENOMEM;
    return sd_bus_message_close_container(out);
}
} // namespace

struct Desktop::Bus {
    Desktop &ui;
    sd_bus *conn = nullptr;
    sd_bus_slot *registration = nullptr, *response = nullptr, *opening = nullptr;
    sd_bus_slot *hostQuery = nullptr;
    bool duplicate = false, registered = false, accepted = false;
    unsigned serial = 0;
    std::string pendingPath;
    std::string theme = executable().parent_path().string();

    static int activate(sd_bus_message *msg, void *ctx, sd_bus_error *) {
        auto &ui = static_cast<Bus *>(ctx)->ui;
        if (ui.restore)
            ui.restore();
        return sd_bus_reply_method_return(msg, "");
    }
    static int event(sd_bus_message *msg, void *ctx, sd_bus_error *) {
        int id;
        const char *action;
        if (sd_bus_message_read(msg, "is", &id, &action) <= 0)
            return -EINVAL;
        auto &ui = static_cast<Bus *>(ctx)->ui;
        if (!strcmp(action, "clicked")) {
            if (id == 1 && ui.restore)
                ui.restore();
            if (id == 2 && ui.quit)
                ui.quit();
        }
        return sd_bus_reply_method_return(msg, "");
    }
    static int show(sd_bus_message *msg, void *, sd_bus_error *) {
        return sd_bus_reply_method_return(msg, "b", 0);
    }
    static int getLayout(sd_bus_message *msg, void *, sd_bus_error *) {
        int id, depth;
        if (sd_bus_message_read(msg, "ii", &id, &depth) <= 0 || id < 0 || id > 2)
            return -EINVAL;
        sd_bus_message *raw = nullptr;
        int rc = sd_bus_message_new_method_return(msg, &raw);
        if (rc < 0)
            return rc;
        Message reply(raw, sd_bus_message_unref);
        if (sd_bus_message_append(raw, "u", 1u) < 0 || layout(raw, id, depth) < 0)
            return -ENOMEM;
        return sd_bus_send(nullptr, raw, nullptr);
    }
    static int property(sd_bus *, const char *, const char *, const char *key, sd_bus_message *out,
                        void *ctx, sd_bus_error *) {
        if (!strcmp(key, "Menu"))
            return sd_bus_message_append(out, "o", menuPath);
        if (!strcmp(key, "ItemIsMenu"))
            return sd_bus_message_append(out, "b", 0);
        if (!strcmp(key, "Version"))
            return sd_bus_message_append(out, "u", 3u);
        const char *value = !strcmp(key, "Category")        ? "ApplicationStatus"
                            : !strcmp(key, "Title")         ? "OpenBHD"
                            : !strcmp(key, "Status")        ? "Active"
                            : !strcmp(key, "IconThemePath") ? static_cast<Bus *>(ctx)->theme.c_str()
                                                            : "openbhd";
        return sd_bus_message_append(out, "s", value);
    }
    void trayReady(bool ok) {
        if (registered == ok)
            return;
        registered = ok;
        if (ui.changed)
            ui.changed();
    }
    // Some environments keep the watcher alive when the last tray disappears.
    static int hostReply(sd_bus_message *msg, void *ctx, sd_bus_error *) {
        auto &self = *static_cast<Bus *>(ctx);
        self.hostQuery = sd_bus_slot_unref(self.hostQuery);
        int available = 0;
        self.trayReady(sd_bus_message_read(msg, "v", "b", &available) > 0 && available);
        return 1;
    }
    void checkHost() {
        hostQuery = sd_bus_slot_unref(hostQuery);
        if (accepted &&
            sd_bus_call_method_async(conn, &hostQuery, watcher, "/StatusNotifierWatcher",
                                     "org.freedesktop.DBus.Properties", "Get", hostReply, this, "ss",
                                     watcher, "IsStatusNotifierHostRegistered") < 0)
            trayReady(false);
    }
    static int hostChanged(sd_bus_message *, void *ctx, sd_bus_error *) {
        static_cast<Bus *>(ctx)->checkHost();
        return 0;
    }
    static int registeredReply(sd_bus_message *msg, void *ctx, sd_bus_error *) {
        auto &self = *static_cast<Bus *>(ctx);
        self.registration = sd_bus_slot_unref(self.registration);
        self.accepted = !sd_bus_message_is_method_error(msg, nullptr);
        self.checkHost();
        return 1;
    }
    void registerTray() {
        sd_bus_call_method_async(conn, &registration, watcher, "/StatusNotifierWatcher", watcher,
                                 "RegisterStatusNotifierItem", registeredReply, this, "s", itemPath);
    }
    static int ownerChanged(sd_bus_message *msg, void *ctx, sd_bus_error *) {
        const char *name, *before, *after;
        if (sd_bus_message_read(msg, "sss", &name, &before, &after) <= 0)
            return 0;
        auto &self = *static_cast<Bus *>(ctx);
        if (!strcmp(name, watcher)) {
            self.registration = sd_bus_slot_unref(self.registration);
            self.hostQuery = sd_bus_slot_unref(self.hostQuery);
            self.accepted = false;
            self.trayReady(false);
            if (*after)
                self.registerTray();
        } else if (!strcmp(name, portal) && *before && self.response)
            self.failed();
        return 0;
    }
    void cancel() {
        response = sd_bus_slot_unref(response);
        opening = sd_bus_slot_unref(opening);
        pendingPath.clear();
    }
    void failed() {
        cancel();
        if (ui.fallback)
            ui.fallback();
    }
    static int opened(sd_bus_message *msg, void *ctx, sd_bus_error *) {
        auto &self = *static_cast<Bus *>(ctx);
        const char *path;
        self.opening = sd_bus_slot_unref(self.opening);
        if (sd_bus_message_is_method_error(msg, nullptr) || sd_bus_message_read(msg, "o", &path) <= 0 ||
            self.pendingPath != path)
            self.failed();
        return 1;
    }
    static int selection(sd_bus_message *msg, void *ctx, sd_bus_error *) {
        auto &self = *static_cast<Bus *>(ctx);
        self.cancel();
        unsigned code = 2;
        if (sd_bus_message_read(msg, "u", &code) > 0 && code == 1)
            return 1;
        auto path = code == 0 ? chosenUri(msg) : std::string{};
        if (!path.empty() && self.ui.selected)
            self.ui.selected(path);
        else
            self.failed();
        return 1;
    }
    bool browse() {
        if (response)
            return true;
        const char *unique;
        if (!conn || sd_bus_get_unique_name(conn, &unique) < 0)
            return false;
        std::string owner(unique + 1);
        std::replace(owner.begin(), owner.end(), '.', '_');
        std::string token = "openbhd" + std::to_string(++serial);
        pendingPath = "/org/freedesktop/portal/desktop/request/" + owner + "/" + token;
        if (sd_bus_match_signal(conn, &response, portal, pendingPath.c_str(), request, "Response",
                                selection, this) < 0 ||
            sd_bus_call_method_async(conn, &opening, portal, "/org/freedesktop/portal/desktop",
                                     "org.freedesktop.portal.FileChooser", "OpenFile", opened, this,
                                     "ssa{sv}", "", "Choose the folder containing dfbhd.exe", 2,
                                     "directory", "b", 1, "handle_token", "s", token.c_str()) < 0) {
            cancel();
            return false;
        }
        return true;
    }
    explicit Bus(Desktop &owner) : ui(owner) {
        static const sd_bus_vtable appMethods[] = {
            SD_BUS_VTABLE_START(0), SD_BUS_METHOD("Activate", "a{sv}", "", activate, flags),
            SD_BUS_VTABLE_END};
        static const sd_bus_vtable trayMethods[] = {
            SD_BUS_VTABLE_START(0),
            SD_BUS_METHOD("Activate", "ii", "", activate, flags),
            SD_BUS_METHOD("SecondaryActivate", "ii", "", activate, flags),
            SD_BUS_PROPERTY("Category", "s", property, 0, constant),
            SD_BUS_PROPERTY("Id", "s", property, 0, constant),
            SD_BUS_PROPERTY("Title", "s", property, 0, constant),
            SD_BUS_PROPERTY("Status", "s", property, 0, constant),
            SD_BUS_PROPERTY("IconName", "s", property, 0, constant),
            SD_BUS_PROPERTY("IconThemePath", "s", property, 0, constant),
            SD_BUS_PROPERTY("ItemIsMenu", "b", property, 0, constant),
            SD_BUS_PROPERTY("Menu", "o", property, 0, constant),
            SD_BUS_VTABLE_END};
        static const sd_bus_vtable menuMethods[] = {
            SD_BUS_VTABLE_START(0),
            SD_BUS_PROPERTY("Version", "u", property, 0, constant),
            SD_BUS_METHOD("GetLayout", "iias", "u(ia{sv}av)", getLayout, flags),
            SD_BUS_METHOD("Event", "isvu", "", event, flags),
            SD_BUS_METHOD("AboutToShow", "i", "b", show, flags),
            SD_BUS_VTABLE_END};
        if (sd_bus_open_user(&conn) < 0)
            return;
        if (sd_bus_add_object_vtable(conn, nullptr, appPath, "org.freedesktop.Application", appMethods,
                                     this) < 0 ||
            sd_bus_add_object_vtable(conn, nullptr, itemPath, item, trayMethods, this) < 0 ||
            sd_bus_add_object_vtable(conn, nullptr, menuPath, menu, menuMethods, this) < 0) {
            closeBus();
            return;
        }
        if (sd_bus_request_name(conn, service, 0) == -EEXIST) {
            sd_bus_message *raw = nullptr;
            if (sd_bus_message_new_method_call(conn, &raw, service, appPath,
                                               "org.freedesktop.Application", "Activate") >= 0) {
                Message msg(raw, sd_bus_message_unref);
                duplicate = sd_bus_message_set_expect_reply(raw, 0) >= 0 &&
                            sd_bus_message_append(raw, "a{sv}", 0) >= 0 &&
                            sd_bus_send(conn, raw, nullptr) >= 0 && sd_bus_flush(conn) >= 0;
            }
            return;
        }
        for (auto name : {watcher, portal}) {
            std::string rule = std::string("type='signal',sender='org.freedesktop.DBus',interface='org."
                                           "freedesktop.DBus',member='NameOwnerChanged',arg0='") +
                               name + "'";
            if (sd_bus_add_match(conn, nullptr, rule.c_str(), ownerChanged, this) < 0)
                return;
        }
        for (auto signal : {"StatusNotifierHostRegistered", "StatusNotifierHostUnregistered"})
            if (sd_bus_match_signal(conn, nullptr, watcher, "/StatusNotifierWatcher", watcher, signal,
                                    hostChanged, this) < 0)
                return;
        registerTray();
    }
    void closeBus() {
        cancel();
        registration = sd_bus_slot_unref(registration);
        hostQuery = sd_bus_slot_unref(hostQuery);
        conn = sd_bus_close_unref(conn);
    }
    ~Bus() { closeBus(); }
};

Desktop::Desktop() : bus(std::make_unique<Bus>(*this)) {}
Desktop::~Desktop() = default;
bool Desktop::secondary() const { return bus->duplicate; }
bool Desktop::tray() const { return bus->registered; }
bool Desktop::browse() { return bus->browse(); }
int Desktop::fd() const { return bus->conn ? sd_bus_get_fd(bus->conn) : -1; }
short Desktop::events() const {
    return bus->conn ? short(std::max(0, sd_bus_get_events(bus->conn))) : 0;
}
int Desktop::timeout() const {
    uint64_t deadline;
    if (!bus->conn || sd_bus_get_timeout(bus->conn, &deadline) < 0 || deadline == UINT64_MAX)
        return -1;
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    uint64_t now = uint64_t(ts.tv_sec) * 1000000 + ts.tv_nsec / 1000;
    return deadline <= now ? 0 : int(std::min<uint64_t>((deadline - now + 999) / 1000, INT_MAX));
}
void Desktop::dispatch() {
    if (!bus->conn)
        return;
    int rc;
    do {
        rc = sd_bus_process(bus->conn, nullptr);
    } while (rc > 0);
    if (rc < 0) {
        bool pending = bus->response;
        bus->closeBus();
        bus->trayReady(false);
        if (pending && fallback)
            fallback();
    }
}

namespace {
std::string quote(const std::string &path) {
    std::string out = "\"";
    for (char ch : path) {
        if (ch == '\n' || ch == '\r')
            throw std::runtime_error("Invalid path for desktop shortcut");
        if (ch == '%')
            out += '%';
        if (ch == '"' || ch == '`' || ch == '$' || ch == '\\')
            out += "\\\\";
        if (ch == '\\')
            out += "\\";
        out += ch;
    }
    return out + "\"";
}
void publish(const fs::path &file, const std::string &contents) {
    fs::create_directories(file.parent_path());
    std::string name = file.string() + ".XXXXXX";
    int fd = mkstemp(name.data());
    if (fd < 0)
        throw std::runtime_error("Cannot create desktop shortcut");
    size_t pos = 0;
    while (pos < contents.size()) {
        auto n = write(fd, contents.data() + pos, contents.size() - pos);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break;
        pos += size_t(n);
    }
    if (close(fd) < 0 || pos != contents.size() || rename(name.c_str(), file.c_str()) < 0) {
        unlink(name.c_str());
        throw std::runtime_error("Cannot write desktop shortcut");
    }
}
} // namespace
void installDesktop(bool remove) {
    fs::path root;
    if (const char *xdg = getenv("XDG_DATA_HOME"); xdg && *xdg == '/')
        root = xdg;
    else if (const char *home = getenv("HOME"); home && *home == '/')
        root = fs::path(home) / ".local/share";
    else
        throw std::runtime_error("Cannot determine desktop application directory");
    auto entry = root / "applications/org.openbhd.Launcher.desktop";
    auto icon = root / "icons/hicolor/scalable/apps/openbhd.svg";
    if (remove) {
        fs::remove(entry);
        fs::remove(icon);
    } else {
        auto exe = executable();
        auto launch = exe;
        if (const auto *image = getenv("APPIMAGE");
            image && *image == '/' && fs::is_regular_file(image) && access(image, X_OK) == 0)
            launch = image;
        auto line = quote(launch.string());
        std::ifstream image(exe.parent_path() / "openbhd.svg");
        std::string svg(std::istreambuf_iterator<char>(image), {});
        if (!image || svg.empty())
            throw std::runtime_error("Missing openbhd.svg");
        publish(icon, svg);
        publish(entry,
                "[Desktop Entry]\nType=Application\nName=OpenBHD\n"
                "Comment=Play Black Hawk Down, build missions and host LAN games\nExec=" +
                    line +
                    "\nIcon=openbhd\nTerminal=false\nCategories=Game;ActionGame;\nStartupWMClass="
                    "org.openbhd.Launcher\n");
    }
    // Only retire entries written by the legacy Python installer.
    int appdir = open((root / "applications").c_str(), O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC | O_RDONLY);
    if (appdir < 0)
        return;
    constexpr char legacy[] = "openbhd.desktop";
    int old = openat(appdir, legacy, O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
    if (old >= 0) {
        struct stat st{}, current{};
        char bytes[8193];
        if (!fstat(old, &st) && S_ISREG(st.st_mode) && st.st_uid == geteuid() && st.st_size > 0 &&
            st.st_size <= 8192 && read(old, bytes, sizeof bytes) == st.st_size) {
            std::string_view text(bytes, size_t(st.st_size));
            if (text.find("\nName=OpenBHD\n") != text.npos && text.find("\nExec=") != text.npos &&
                text.find("/launch.py\"") != text.npos &&
                !fstatat(appdir, legacy, &current, AT_SYMLINK_NOFOLLOW) &&
                current.st_dev == st.st_dev && current.st_ino == st.st_ino)
                unlinkat(appdir, legacy, 0);
        }
        close(old);
    }
    close(appdir);
}
} // namespace ob
