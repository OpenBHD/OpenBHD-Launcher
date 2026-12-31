"""Native Linux control panel for OpenBHD."""
import ipaddress
import json
import os
from pathlib import Path
import subprocess
import sys
from tempfile import NamedTemporaryFile

import gi
gi.require_version("Gtk", "3.0")
gi.require_version("Gdk", "3.0")
from gi.repository import Gdk, GLib, Gtk, Gio
from launch import HERE, native_client

ENGINE = Path(os.getenv("OPENBHD_ROOT", HERE.parent / "OpenBHD")).resolve()
SERVER = Path(os.getenv("OPENBHD_SERVER", HERE.parent / "OpenBHD-Server")).resolve()
CONFIG = Path(os.getenv("XDG_CONFIG_HOME") or Path.home()/".config")/"openbhd/launcher.json"
ICON = HERE / "openbhd.svg"
MISSIONS = [f"BH{i:02}" for i in (0, 1, 2, 3, 4, 6, 8, 10, 11, 13, 14, 15, 16, 17, 18, 19, 20)] + [f"TS{i:02}" for i in range(1, 12)]


def command(action, folder, code, count, host):
    if not folder.is_absolute() or not (folder/"dfbhd.exe").is_file():
        raise ValueError("Choose a game folder containing dfbhd.exe.")
    if action == "retail":
        return [sys.executable, str(HERE/"launch.py"), "--wine", str(folder/"dfbhd.exe")]
    if action == "server":
        return [sys.executable, str(SERVER/"server.py"), "--game", str(folder)]
    client = native_client(ENGINE)
    if action == "editor":
        args = ["--client", str(client)] if client else []
        return [sys.executable, str(ENGINE/"editor/editor.py"), str(folder), *args]
    if not client:
        raise ValueError(f"Build the Linux client at {ENGINE}/dist/native/BHD64 first.")
    if action == "join":
        return [str(client), "--join", str(folder), str(ipaddress.IPv4Address(host.strip()))]
    if code not in MISSIONS:
        raise ValueError("Select a mission.")
    if action == "host" and count in (2, 3, 4):
        return [str(client), "--host", str(folder), code, str(count)]
    if action in ("classic", "enhanced"):
        flags = ["--enhanced"] if action == "enhanced" else []
        return [str(client), *flags, str(folder), code]
    raise ValueError("Invalid launch settings.")


def choice(options, selected):
    widget = Gtk.ComboBoxText()
    for item in options:
        widget.append_text(item)
    widget.set_active(options.index(selected) if selected in options else 0)
    return widget


def button(name, callback):
    widget = Gtk.Button.new_with_mnemonic(name)
    widget.connect("clicked", lambda _: callback())
    return widget


def label(text):
    return Gtk.Label(label=text, xalign=0)


def tray(window):
    for module in ("AyatanaAppIndicator3", "AppIndicator3"):
        try:
            gi.require_version(module, "0.1")
            api = getattr(__import__("gi.repository", fromlist=[module]), module)
            break
        except (ImportError, ValueError):
            continue
    else:
        return None
    indicator = api.Indicator.new("openbhd", str(ICON), api.IndicatorCategory.APPLICATION_STATUS)
    menu = Gtk.Menu()
    for title, callback in (("Show OpenBHD", window.restore), ("Mission editor", lambda: window.start("editor")),
                            ("Dedicated server", lambda: window.start("server")), ("Quit launcher", window.close)):
        item = Gtk.MenuItem(label=title)
        item.connect("activate", lambda _, cb=callback: cb())
        menu.append(item)
    menu.show_all()
    indicator.set_menu(menu)
    indicator.connect("connection-changed", lambda _, connected: window.tray_changed(connected))
    indicator.set_status(api.IndicatorStatus.ACTIVE)
    return indicator


class Launcher(Gtk.ApplicationWindow):
    def __init__(self, app, initial):
        super().__init__(title="OpenBHD", application=app)
        try:
            self.set_icon_from_file(str(ICON))
        except GLib.Error:
            self.set_icon_name("applications-games")
        self.set_default_size(610, -1)
        self.set_border_width(16)
        self.children_running = {}
        try:
            data = json.loads(CONFIG.read_text())
            if not isinstance(data, dict):
                data = {}
        except (OSError, ValueError):
            data = {}
        grid = Gtk.Grid(column_spacing=10, row_spacing=10)
        self.add(grid)
        grid.attach(Gtk.Image.new_from_file(str(ICON)), 0, 0, 1, 1)
        title = label("")
        title.set_markup('<span size="x-large" weight="bold">OPENBHD</span>')
        grid.attach(title, 1, 0, 2, 1)
        grid.attach(Gtk.LinkButton.new_with_label("https://openbhd.github.io/docs.html", "Field manual"), 3, 0, 1, 1)
        self.path = Gtk.Entry(hexpand=True, placeholder_text="Game folder")
        self.path.set_text(str(initial or data.get("game", "")))
        grid.attach(label("Game"), 0, 1, 1, 1)
        grid.attach(self.path, 1, 1, 2, 1)
        grid.attach(button("_Browse…", self.browse), 3, 1, 1, 1)
        self.code = choice(MISSIONS, data.get("mission", "BH01"))
        self.count = choice(["2", "3", "4"], data.get("players", "2"))
        self.host = Gtk.Entry(text=str(data.get("host", "127.0.0.1")), width_chars=15)
        self.mute = Gtk.CheckButton(label="Mute game")
        self.mute.set_active(bool(data.get("mute", False)))
        self.hide_button = button("Hide to tray", self.hide)
        self.hide_button.set_sensitive(False)
        grid.attach(label("Mission"), 0, 2, 1, 1)
        grid.attach(self.code, 1, 2, 1, 1)
        grid.attach(self.mute, 2, 2, 2, 1)
        classic = button("Play _Classic", lambda: self.start("classic"))
        enhanced = button("Play _Enhanced", lambda: self.start("enhanced"))
        enhanced.set_name("play")
        grid.attach(classic, 0, 3, 2, 1)
        grid.attach(enhanced, 2, 3, 2, 1)
        for y in (4, 7, 10):
            grid.attach(Gtk.Separator(), 0, y, 4, 1)
        grid.attach(label("Players"), 0, 5, 1, 1)
        grid.attach(self.count, 1, 5, 1, 1)
        grid.attach(button("_Host co-op", lambda: self.start("host")), 2, 5, 2, 1)
        grid.attach(label("Server"), 0, 6, 1, 1)
        grid.attach(self.host, 1, 6, 1, 1)
        grid.attach(button("_Join LAN", lambda: self.start("join")), 2, 6, 2, 1)
        grid.attach(button("Mission e_ditor", lambda: self.start("editor")), 0, 8, 2, 1)
        grid.attach(button("Dedicated _server", lambda: self.start("server")), 2, 8, 2, 1)
        grid.attach(button("Retail game and mods (Wine)", lambda: self.start("retail")), 0, 9, 2, 1)
        grid.attach(button("_Minimize", self.iconify), 2, 9, 1, 1)
        grid.attach(self.hide_button, 3, 9, 1, 1)
        self.status = label("Ready" if native_client(ENGINE) else "Linux client not found. Check OPENBHD_ROOT.")
        self.status.set_line_wrap(True)
        self.status.set_max_width_chars(60)
        self.status.set_selectable(True)
        grid.attach(self.status, 0, 11, 4, 1)
        self.connect("delete-event", self.save)
        self.indicator = tray(self)

    def restore(self):
        self.show_all()
        self.deiconify()
        self.present()

    def tray_changed(self, connected):
        self.hide_button.set_sensitive(connected)
        if not connected and not self.get_visible():
            self.restore()

    def browse(self):
        chooser = Gtk.FileChooserNative.new("Choose the game folder", self,
                                             Gtk.FileChooserAction.SELECT_FOLDER, "Select", "Cancel")
        if chooser.run() == Gtk.ResponseType.ACCEPT:
            self.path.set_text(chooser.get_filename())
        chooser.destroy()

    def save(self, *_):
        data = dict(game=self.path.get_text(), mission=self.code.get_active_text(),
                    players=self.count.get_active_text(), host=self.host.get_text(),
                    mute=self.mute.get_active())
        try:
            CONFIG.parent.mkdir(parents=True, exist_ok=True)
            with NamedTemporaryFile("w", dir=CONFIG.parent, delete=False) as temp:
                json.dump(data, temp)
            os.replace(temp.name, CONFIG)
        except OSError as error:
            self.status.set_text(str(error))
        return False

    def start(self, action):
        try:
            args = command(action, Path(self.path.get_text()).expanduser(), self.code.get_active_text(),
                           int(self.count.get_active_text()), self.host.get_text())
            executable = Path(args[1] if args[0] == sys.executable else args[0])
            if not executable.is_file():
                raise ValueError(f"Missing {executable}")
            key = "game" if action in ("classic", "enhanced", "host", "join") else action
            if key in self.children_running:
                raise ValueError(f"The {key} process is already running.")
            env = os.environ.copy()
            if self.mute.get_active():
                env["BHD_MUTE"] = "1"
            process = subprocess.Popen(args, cwd=executable.parent, env=env)
            self.children_running[key] = process
            self.save()
            self.status.set_text(f"Running {key}  (PID {process.pid})")
            GLib.timeout_add(500, self.poll_child, key)
        except (OSError, ValueError) as error:
            self.restore()
            self.status.set_text(str(error))

    def poll_child(self, key):
        result = self.children_running[key].poll()
        if result is None:
            return True
        del self.children_running[key]
        self.status.set_text(f"{key.capitalize()} closed" if not result else
                             f"{key.capitalize()} exited with status {result}. Check your installation.")
        if result:
            self.restore()
        return False


def run():
    GLib.set_prgname("openbhd")
    GLib.set_application_name("OpenBHD")
    app = Gtk.Application(application_id="org.openbhd.Launcher", flags=Gio.ApplicationFlags.FLAGS_NONE)

    def activate(application):
        window = application.get_active_window()
        if not window:
            settings = Gtk.Settings.get_default()
            settings.set_property("gtk-application-prefer-dark-theme", True)
            css = Gtk.CssProvider()
            css.load_from_data(b"""
                window.background { background: #20241f; color: #f5f2dc; }
                button, entry { border-radius: 2px; }
                button#play { background: #ffbc45; color: #201d14; text-shadow: none; font-weight: bold; }
                button#play:hover { background: #ffd17d; }
            """)
            Gtk.StyleContext.add_provider_for_screen(Gdk.Screen.get_default(), css, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION)
            path = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else None
            window = Launcher(application, path.parent if path and path.is_file() else path)
        window.restore()

    app.connect("activate", activate)
    return app.run([sys.argv[0]])
