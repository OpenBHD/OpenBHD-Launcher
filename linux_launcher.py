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
from threading import Thread
import lan_browser
import retail_mods
import panel

ENGINE = Path(os.getenv("OPENBHD_ROOT", HERE.parent / "OpenBHD")).resolve()
SERVER = Path(os.getenv("OPENBHD_SERVER", HERE.parent / "OpenBHD-Server")).resolve()
CONFIG = Path(os.getenv("XDG_CONFIG_HOME") or Path.home()/".config")/"openbhd/launcher.json"
ICON = HERE / "openbhd.svg"
MISSIONS = list(panel.TITLES)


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
        self.children_running = {}
        try:
            data = json.loads(CONFIG.read_text())
            if not isinstance(data, dict):
                data = {}
        except (OSError, ValueError):
            data = {}
        self.mission = data.get('mission')
        if self.mission not in MISSIONS:
            self.mission = "BH01"
        self.generation = 0
        panel.layout(self, button, label, choice, data)
        self.path.set_text(str(initial or data.get("game", "")))
        self.path.connect("changed", lambda _: self.select(0))
        self.connect("delete-event", self.save)
        self.indicator = tray(self)
        self.select(0)
        self.tabs[0].grab_focus()

    def select(self, page):
        self.page = page
        for n, tab in enumerate(self.tabs):
            ctx = tab.get_style_context()
            (ctx.add_class if page == n else ctx.remove_class)("selected")
        self.refresh()

    def add_row(self, key, title, detail, enabled=None):
        row = Gtk.ListBoxRow()
        row.key = key
        line = Gtk.Box()
        name = label(title)
        if enabled is not None:
            toggle = Gtk.CheckButton()
            toggle.set_active(enabled)
            toggle.set_size_request(32, 34)
            toggle.get_accessible().set_name(title)
            toggle.connect("clicked", self.check_mod, row)
            line.pack_start(toggle, False, False, 0)
        name.set_size_request(372 if enabled is None else 340, 34)
        name.set_ellipsize(panel.Pango.EllipsizeMode.END)
        name.set_max_width_chars(36)
        line.pack_start(name, False, False, 0)
        line.pack_start(panel.style(label(detail), "heading"), True, True, 0)
        row.add(line)
        self.rows.add(row)
        if key == self.mission or (self.page != 0 and not self.rows.get_selected_row()):
            self.rows.select_row(row)

    def select_row(self, _, row):
        if row and self.page == 0:
            self.mission = row.key
            self.current.set_text(self.mission + "   " + panel.TITLES[self.mission])
            self.current.set_tooltip_text(panel.TITLES[self.mission])
        elif row and self.page == 2:
            self.status.set_text(f"Retail server at {row.key.address}. Select it in the game's LAN menu.")

    def activate_row(self, _, row):
        if self.page == 0:
            self.start('classic')
        elif self.page == 1:
            self.toggle_mod()
        else:
            self.retail('join')

    def folder(self):
        path = Path(self.path.get_text()).expanduser()
        if not path.is_absolute():
            raise ValueError("Choose your game folder first.")
        return path

    def check_mod(self, widget, row):
        self.rows.select_row(row)
        self.toggle_mod()

    def toggle_mod(self):
        row = self.rows.get_selected_row()
        if row:
            try:
                if 'retail' in self.children_running:
                    raise ValueError("Exit the retail session before changing mods.")
                retail_mods.toggle(self.folder(), row.key)
            except (ValueError, OSError) as error:
                self.refresh()
                self.status.set_text(str(error))
            else:
                self.refresh()
                if row.key in self.mod_names:
                    self.rows.select_row(self.rows.get_row_at_index(self.mod_names.index(row.key)))

    def mod_directory(self):
        try:
            Gio.AppInfo.launch_default_for_uri(retail_mods.mod_folder(self.folder()).as_uri(), None)
        except (ValueError, OSError, GLib.Error) as error:
            self.status.set_text(str(error))

    def refresh(self):
        self.generation += 1
        for widget in self.rows.get_children():
            widget.destroy()
        for widget in self.commands.get_children():
            self.commands.remove(widget)
        self.header.set_text(["MISSION", "RETAIL MOD", "RETAIL CO-OP SERVER"][self.page])
        self.detail.set_text(["CAMPAIGN", "STATUS", "PLAYERS       PING"][self.page])
        if self.page == 0:
            for code, title in panel.TITLES.items():
                self.add_row(code, code + "      " + title, "Team Sabre" if code.startswith("TS") else "Black Hawk Down")
            actions = [label("Players"), self.count, button("_HOST CO-OP", lambda: self.start("host")),
                       self.host, button("_JOIN LAN", lambda: self.start("join"))]
            self.status.set_text("Select a mission to play or host. Enter a host address to join an OpenBHD game.")
            if not native_client(ENGINE):
                self.status.set_text("Linux client not found. Check OPENBHD_ROOT.")
            GLib.idle_add(self.reveal_selection)
        elif self.page == 1:
            actions = [button("_TOGGLE", self.toggle_mod), button("MOD _FOLDER", self.mod_directory),
                       button("_INSTALL CO-OP", lambda: self.retail('install')),
                       button("_PLAY RETAIL", lambda: self.retail('play'))]
            self.status.set_text("Double-click a mod to toggle it. Retail games run through Wine.")
            self.mod_names = []
            try:
                mods = retail_mods.catalog(self.folder())
                self.mod_names = [m.name for m in mods]
                for m in mods:
                    self.add_row(m.name, m.name, m.status, m.enabled)
            except (OSError, ValueError) as error:
                self.status.set_text(str(error))
        else:
            actions = [button("_HOST RETAIL", lambda: self.retail('play')),
                       button("_JOIN RETAIL", lambda: self.retail('join')),
                       button("SPECTATOR", lambda: self.retail('spectator'))]
            self.status.set_text("Searching for retail LAN games...")
            Thread(target=self.search, args=(self.generation,), daemon=True).start()
        for action in actions:
            self.commands.pack_start(action, True, True, 0)
        self.commands.show_all()
        self.rows.show_all()

    def reveal_selection(self):
        row = self.rows.get_selected_row()
        if row:
            adjustment = self.rows.get_parent().get_vadjustment()
            adjustment.set_value(max(0, row.get_index() - 1) * 34)
        return False

    def search(self, generation):
        try:
            results = lan_browser.search()
            message = "Select a retail server." if results else "No retail games found. Use Missions to join an OpenBHD host."
        except (OSError, ValueError) as error:
            results, message = [], str(error)
        GLib.idle_add(self.show_results, generation, results, message)

    def show_results(self, generation, results, message):
        if self.generation == generation and self.get_application():
            self.status.set_text(message)
            for item in results:
                self.add_row(item, item.name + "   " + item.address, f"{item.players} of {item.limit}          {item.ping} ms")
            self.rows.show_all()
        return False

    def verify_join(self, generation, session):
        try:
            matches = lan_browser.search(session.address)
            available = matches and matches[0].name == session.name and not matches[0].full
        except (OSError, ValueError):
            available = False
        GLib.idle_add(self.complete_join, generation, session, bool(available))

    def complete_join(self, generation, session, available):
        row = self.rows.get_selected_row()
        if generation != self.generation or not row or row.key != session or not self.get_application():
            return False
        if available:
            self.retail('join', verified=True)
        else:
            self.status.set_text("The server is unavailable or full. Refresh to check again.")
        return False

    def retail(self, action, verified=False):
        try:
            if 'retail' in self.children_running:
                raise ValueError("Close the running retail game first.")
            if action == 'join' and not verified:
                row = self.rows.get_selected_row()
                if not row or row.key.full:
                    raise ValueError("Select a server with a free slot.")
                self.status.set_text("Checking the selected server...")
                Thread(target=self.verify_join, args=(self.generation, row.key), daemon=True).start()
                return
            if action == "play" and self.page == 2:
                if not retail_mods.catalog(self.folder())[0].enabled:
                    raise ValueError("Enable Campaign Co-op in Mods before hosting a retail session.")
            args = retail_mods.command(self.folder(), action)
            if action == 'install':
                prompt = Gtk.MessageDialog(transient_for=self, modal=True, message_type=Gtk.MessageType.QUESTION,
                                           buttons=Gtk.ButtonsType.OK_CANCEL, text="Install Campaign Co-op?")
                prompt.format_secondary_text("Close the game first. The working copy needs at least 2 GB of disk space.")
                response = prompt.run()
                prompt.destroy()
                if response != Gtk.ResponseType.OK:
                    return
            self.children_running["retail"] = subprocess.Popen(args, cwd=HERE)
            GLib.timeout_add(500, self.poll_child, "retail")
            if action == 'join':
                name = self.rows.get_selected_row().key.name
                self.status.set_text(f"Select {name} in the retail LAN menu to finish joining.")
            else:
                self.status.set_text("Starting retail tools...")
        except (ValueError, OSError) as error:
            self.status.set_text(str(error))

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
        data = dict(game=self.path.get_text(), mission=self.mission,
                    players=self.count.get_active_text(), host=self.host.get_text(),
                    mute=self.mute.get_active(), size=self.size_choice.get_active_text())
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
            args = command(action, Path(self.path.get_text()).expanduser(), self.mission,
                           int(self.count.get_active_text()), self.host.get_text())
            executable = Path(args[1] if args[0] == sys.executable else args[0])
            if not executable.is_file():
                raise ValueError(f"Missing {executable}")
            key = "game" if action in ("classic", "enhanced", "host", "join") else action
            if key in self.children_running:
                raise ValueError(f"The {key} process is already running.")
            env = os.environ.copy()
            if key == 'game':
                size = self.size_choice.get_active_text()
                if size == "Desktop":
                    env["BHD_FULLSCREEN"] = "1"
                else:
                    env["BHD_WINDOW_SIZE"] = size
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
        if key == 'retail' and self.page == 1:
            self.refresh()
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
            panel.apply_theme()
            path = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else None
            window = Launcher(application, path.parent if path and path.is_file() else path)
        window.restore()

    app.connect("activate", activate)
    return app.run([sys.argv[0]])
