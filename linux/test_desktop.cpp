// Run with dbus-run-session and a temporary XDG_DATA_HOME only.
#include "desktop.hpp"
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <poll.h>
#include <systemd/sd-bus.h>
namespace {
constexpr auto service = "org.openbhd.Launcher";
constexpr auto menu = "com.canonical.dbusmenu";
constexpr auto portal = "org.freedesktop.portal.Desktop";
constexpr auto watcher = "org.kde.StatusNotifierWatcher";
bool layoutReceived = false, available = true;
int hostAvailable(sd_bus *, const char *, const char *, const char *, sd_bus_message *msg, void *,
                  sd_bus_error *) {
    return sd_bus_message_append(msg, "b", int(available));
}
const char *uri = "file:///tmp/BHD%20folder%2B1";
int registered(sd_bus_message *msg, void *, sd_bus_error *) {
    const char *path;
    assert(sd_bus_message_read(msg, "s", &path) > 0 && !strcmp(path, "/StatusNotifierItem"));
    return sd_bus_reply_method_return(msg, "");
}
int picker(sd_bus_message *msg, void *, sd_bus_error *) {
    const char *key, *token;
    assert(sd_bus_message_skip(msg, "ss") > 0);
    assert(sd_bus_message_enter_container(msg, 'a', "{sv}") > 0);
    assert(sd_bus_message_skip(msg, "{sv}") > 0);
    assert(sd_bus_message_read(msg, "{sv}", &key, "s", &token) > 0);
    assert(!strcmp(key, "handle_token"));
    std::string sender = sd_bus_message_get_sender(msg) + 1;
    sender.at(sender.find('.')) = '_';
    auto path = "/org/freedesktop/portal/desktop/request/" + sender + "/" + token;
    int result = sd_bus_reply_method_return(msg, "o", path.c_str());
    assert(result > 0);
    auto bus = sd_bus_message_get_bus(msg);
    assert(sd_bus_emit_signal(bus, path.c_str(), "org.freedesktop.portal.Request", "Response", "ua{sv}",
                              0u, 1, "uris", "as", 1, uri) > 0);
    return result;
}
int gotLayout(sd_bus_message *msg, void *, sd_bus_error *) {
    assert(!sd_bus_message_is_method_error(msg, nullptr));
    assert(sd_bus_message_has_signature(msg, "u(ia{sv}av)"));
    assert(sd_bus_message_skip(msg, "u") > 0);
    assert(sd_bus_message_enter_container(msg, 'r', "ia{sv}av") > 0);
    assert(sd_bus_message_skip(msg, "ia{sv}") > 0);
    assert(sd_bus_message_enter_container(msg, 'a', "v") > 0);
    for (int index : {1, 2}) {
        assert(sd_bus_message_enter_container(msg, 'v', "(ia{sv}av)") > 0);
        int id;
        assert(sd_bus_message_enter_container(msg, 'r', "ia{sv}av") > 0);
        assert(sd_bus_message_read(msg, "i", &id) > 0 && id == index);
        assert(sd_bus_message_skip(msg, "a{sv}av") > 0);
        assert(sd_bus_message_exit_container(msg) > 0);
        assert(sd_bus_message_exit_container(msg) > 0);
    }
    layoutReceived = true;
    return 1;
}
} // namespace
int main() {
    assert(getenv("DBUS_SESSION_BUS_ADDRESS"));
    sd_bus *host = nullptr;
    assert(sd_bus_open_user(&host) >= 0);
    static const sd_bus_vtable watchMethods[] = {
        SD_BUS_VTABLE_START(0),
        SD_BUS_PROPERTY("IsStatusNotifierHostRegistered", "b", hostAvailable, 0, 0),
        SD_BUS_METHOD("RegisterStatusNotifierItem", "s", "", registered, SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_VTABLE_END};
    static const sd_bus_vtable portalMethods[] = {
        SD_BUS_VTABLE_START(0),
        SD_BUS_METHOD("OpenFile", "ssa{sv}", "o", picker, SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_VTABLE_END};
    assert(sd_bus_add_object_vtable(host, nullptr, "/StatusNotifierWatcher", watcher, watchMethods,
                                    nullptr) >= 0);
    assert(sd_bus_add_object_vtable(host, nullptr, "/org/freedesktop/portal/desktop",
                                    "org.freedesktop.portal.FileChooser", portalMethods, nullptr) >= 0);
    assert(sd_bus_request_name(host, watcher, 0) > 0);
    assert(sd_bus_request_name(host, portal, 0) > 0);
    ob::Desktop desktop;
    assert(desktop.fd() >= 0 && !desktop.secondary());
    int activated = 0, changed = 0, quit = 0, fallback = 0;
    std::string selected;
    desktop.restore = [&] { ++activated; };
    desktop.changed = [&] { ++changed; };
    desktop.quit = [&] { ++quit; };
    desktop.selected = [&](std::string path) { selected = path; };
    desktop.fallback = [&] { ++fallback; };
    auto until = [&](auto done) {
        auto end = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        for (;;) {
            int rc;
            do {
                rc = sd_bus_process(host, nullptr);
            } while (rc > 0);
            assert(rc == 0);
            desktop.dispatch();
            if (done())
                break;
            assert(std::chrono::steady_clock::now() < end);
            pollfd fds[] = {{desktop.fd(), desktop.events(), 0},
                            {sd_bus_get_fd(host), short(sd_bus_get_events(host)), 0}};
            poll(fds, 2, 50);
        }
    };
    until([&] { return desktop.tray(); });
    assert(changed == 1);
    {
        ob::Desktop other;
        assert(other.secondary());
    }
    until([&] { return activated == 1; });
    assert(sd_bus_call_method_async(host, nullptr, service, "/Menu", menu, "GetLayout", gotLayout,
                                    nullptr, "iias", 0, -1, 0) >= 0);
    until([&] { return layoutReceived; });
    for (int id : {1, 2})
        assert(sd_bus_call_method_async(host, nullptr, service, "/Menu", menu, "Event", nullptr, nullptr,
                                        "isvu", id, "clicked", "s", "", 0u) >= 0);
    until([&] { return activated == 2 && quit == 1; });
    assert(desktop.browse());
    until([&] { return !selected.empty() || fallback; });
    assert(selected == "/tmp/BHD folder+1");
    available = false;
    assert(sd_bus_emit_signal(host, "/StatusNotifierWatcher", watcher, "StatusNotifierHostUnregistered",
                              "") > 0);
    until([&] { return !desktop.tray(); });
    available = true;
    assert(sd_bus_emit_signal(host, "/StatusNotifierWatcher", watcher, "StatusNotifierHostRegistered",
                              "") > 0);
    until([&] { return desktop.tray(); });
    assert(sd_bus_release_name(host, watcher) >= 0);
    until([&] { return !desktop.tray(); });
    assert(changed == 4);
    uri = "file:///tmp/dir%00tail";
    assert(desktop.browse());
    until([&] { return fallback == 1; });
    assert(selected == "/tmp/BHD folder+1");
    assert(desktop.timeout() == -1);
    host = sd_bus_close_unref(host);
    unsetenv("DBUS_SESSION_BUS_ADDRESS");
    setenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/dev/null", 1);
    ob::Desktop offline;
    assert(!offline.tray() && !offline.secondary() && offline.fd() < 0 && !offline.browse());
    std::cout << "Desktop integration passed\n";
}
