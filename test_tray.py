"""Run the launcher against a private StatusNotifierWatcher on a fresh bus."""
import os
from pathlib import Path
import subprocess
import sys
import time


def watcher():
    import dbus
    import dbus.service
    import dbus.mainloop.glib
    from gi.repository import GLib

    dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
    name = "org.kde.StatusNotifierWatcher"

    class Watcher(dbus.service.Object):
        @dbus.service.method("org.freedesktop.DBus.Properties", in_signature="s", out_signature="a{sv}")
        def GetAll(self, iface):
            return {"IsStatusNotifierHostRegistered": dbus.Boolean(True),
                    "ProtocolVersion": dbus.Int32(0),
                    "RegisteredStatusNotifierItems": dbus.Array([], signature="s")}

        @dbus.service.method(name, in_signature="s", out_signature="")
        def RegisterStatusNotifierItem(self, service):
            print("Registered", service, flush=True)

    bus = dbus.SessionBus()
    instance = Watcher(bus, "/StatusNotifierWatcher")
    bus.request_name(name, dbus.bus.NAME_FLAG_DO_NOT_QUEUE)
    print("Ready", flush=True)
    GLib.MainLoop().run()
    instance.remove_from_connection()


def test():
    import linux_launcher as ui

    def until(predicate):
        deadline = time.monotonic() + 6
        while not predicate() and time.monotonic() < deadline:
            ui.GLib.MainContext.default().iteration(False)
            time.sleep(.003)
        assert predicate(), "Timed out waiting for the tray host"

    with subprocess.Popen([sys.executable, "-B", __file__, "watcher"],
                          stdout=subprocess.PIPE, text=True) as host:
        try:
            assert host.stdout.readline().strip() == "Ready"
            app = ui.Gtk.Application()
            app.register()
            window = ui.Launcher(app, None)
            window.restore()
            until(window.hide_button.get_sensitive)
            assert "openbhd" in host.stdout.readline().lower()
            window.hide_button.clicked()
            assert not window.get_visible()
            window.indicator.get_menu().get_children()[0].activate()
            assert window.get_visible()
            window.hide_button.clicked()
        finally:
            host.terminate()
    until(lambda: window.get_visible() and not window.hide_button.get_sensitive())
    window.destroy()
    print("Tray registration, hide, restore and host disconnect passed")


if __name__ == "__main__":
    if sys.argv[1:] == ["watcher"]:
        watcher()
    elif sys.argv[1:] == ["test"]:
        test()
    else:
        subprocess.run(["dbus-run-session", "--", sys.executable, "-B",
                        str(Path(__file__).resolve()), "test"], timeout=25, check=True,
                       env=dict(os.environ, NO_AT_BRIDGE="1"))
