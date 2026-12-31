"""Fixed logical menu coordinates follow the Win32 client area at 96 DPI."""
from pathlib import Path
from gi.repository import Gtk, Gdk, GLib, Gio, Pango

HERE = Path(__file__).resolve().parent
TITLES = {
    'BH00': 'Weapons Range South',
    'BH01': 'Marka Breakdown',
    'BH02': "Bandit's Crossing",
    'BH03': 'River Raid',
    'BH04': 'Gasoline Alley',
    'BH06': 'Besieged',
    'BH08': 'Radio Aidid',
    'BH10': 'Russian Underground',
    'BH11': 'Shattered Palace',
    'BH13': 'Diplomatic Immunity',
    'BH14': 'Shore Patrol',
    'BH15': 'Irene',
    'BH16': 'Lost Convoy',
    'BH17': 'Valiant Soldiers',
    'BH18': 'Last Stand',
    'BH19': 'Mogadishu Mile',
    'BH20': 'Aidid Takedown',
    'TS01': 'Drug Smuggling Harbor',
    'TS02': 'Jungle Airfield Takedown',
    'TS03': 'Jungle Raid',
    'TS04': 'Attempted Arrest',
    'TS05': 'Island Villa Assault',
    'TS06': 'Kharq Island Infiltration',
    'TS07': 'Kharq Island Oil Terminal',
    'TS08': 'Doroud Oil Drilling Platform',
    'TS09': 'Coastal Pipeline Pump Station',
    'TS10': 'Gachsaran Oil Field',
    'TS11': 'Rebel Mountain Stronghold',
}
SIZES = ["1280x720", "1600x900", "1920x1080", "2560x1440", "3440x1440", "3840x2160", "Desktop"]


def style(widget, *names):
    for name in names:
        widget.get_style_context().add_class(name)
    return widget


def apply_theme():
    css = Gtk.CssProvider()
    css.load_from_path(str(HERE / 'menu.css'))
    Gtk.StyleContext.add_provider_for_screen(Gdk.Screen.get_default(), css, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION)


def layout(win, button, label, choice, data):
    win.set_name('launcher')
    win.set_resizable(False)
    canvas = Gtk.Fixed()
    canvas.set_name('canvas')
    canvas.set_size_request(952, 610)
    canvas.put(Gtk.Image.new_from_file(str(HERE / "menu.png")), 0, 0)
    monitor = win.get_display().get_primary_monitor() or win.get_display().get_monitor(0)
    area = monitor.get_workarea()
    if area.width < 952 or area.height < 660:
        viewport = Gtk.ScrolledWindow()
        viewport.set_size_request(min(952, area.width), min(610, area.height - 52))
        viewport.add(canvas)
        win.add(viewport)
    else:
        win.add(canvas)

    def place(widget, x, y, w, h):
        widget.set_size_request(w, h)
        canvas.put(widget, x, y)
        return widget

    def text(value, x, y, w, h, *classes):
        return place(style(label(value), *classes), x, y, w, h)

    def rule(x, y, w, h=1):
        place(Gtk.Separator(), x, y, w, h)

    def play(action):
        return lambda: win.start(action)

    text("DELTA FORCE", 32, 21, 108, 23, "tag", "small")
    text("BLACK HAWK DOWN", 150, 21, 280, 23, "small", "heading")
    text("OPENBHD", 30, 44, 350, 57, "title")
    rule(0, 118, 952)
    rule(700, 119, 1, 491)
    rule(0, 530, 952)
    win.path = place(Gtk.Entry(placeholder_text="Choose the folder containing dfbhd.exe"), 32, 134, 514, 38)
    win.path.set_placeholder_text("Choose the folder containing dfbhd.exe")
    place(button("_BROWSE...", win.browse), 556, 134, 112, 38)
    win.tabs = []
    for i, (name, x, w) in enumerate([("_MISSIONS", 32, 132), ("M_ODS", 174, 112), ("_LAN SERVERS", 296, 150)]):
        win.tabs.append(place(button(name, lambda n=i: win.select(n)), x, 186, w, 36))
    place(button("_REFRESH", win.refresh), 548, 186, 120, 36)
    win.header = text("", 32, 230, 300, 24, "heading", "small")
    win.detail = text("", 416, 230, 250, 24, "heading", "small")
    scroll = place(Gtk.ScrolledWindow(), 32, 255, 636, 138)
    scroll.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
    win.rows = Gtk.ListBox()
    win.rows.set_activate_on_single_click(False)
    win.rows.connect("row-activated", win.activate_row)
    win.rows.connect("row-selected", win.select_row)
    scroll.add(win.rows)
    win.status = text("", 32, 397, 636, 48, "hint")
    win.status.set_line_wrap(True)
    win.status.set_max_width_chars(65)
    win.status.set_ellipsize(Pango.EllipsizeMode.END)
    win.status.set_lines(2)
    rule(32, 450, 636)
    win.commands = place(Gtk.Box(spacing=10), 32, 468, 636, 43)
    win.count = choice(["2", "3", "4"], data.get("players", "2"))
    host = data.get('host', '127.0.0.1')
    win.host = Gtk.Entry(text=host if isinstance(host, str) else "", width_chars=14)
    win.host.set_tooltip_text("OpenBHD host IPv4 address")
    win.host.connect("activate", lambda _: win.start("join"))
    text("OPENBHD   64-BIT", 728, 134, 195, 28, "heading")
    rule(728, 166, 195)
    place(button("PLAY _CLASSIC", play("classic")), 728, 181, 195, 40)
    place(button("PLAY _ENHANCED", play("enhanced")), 728, 229, 195, 40)
    win.current = text("", 728, 278, 195, 22, "hint")
    win.current.set_ellipsize(Pango.EllipsizeMode.END)
    win.current.set_max_width_chars(18)
    win.mute = place(Gtk.CheckButton(label="Mute game"), 728, 303, 195, 25)
    win.mute.set_active(bool(data.get("mute", False)))
    text("TOOLS", 728, 339, 195, 28, "heading")
    rule(728, 371, 195)
    place(button("MISSION E_DITOR", play("editor")), 728, 386, 195, 40)
    place(button("DEDICATED _SERVER", play("server")), 728, 434, 195, 40)
    place(button("RETAIL OPTIONS", play("retail")), 728, 482, 195, 34).set_tooltip_text("Windows launcher and retail settings in Wine")
    def manual():
        try:
            Gio.AppInfo.launch_default_for_uri("https://openbhd.github.io/docs.html", None)
        except GLib.Error as error:
            win.status.set_text(str(error))
    place(button("DOCS", manual), 32, 548, 102, 40)
    text("RESOLUTION", 157, 548, 110, 20, "heading", "small")
    text("OpenBHD", 157, 569, 110, 20, "small")
    win.size_choice = place(choice(SIZES, data.get('size', SIZES[0])), 264, 548, 180, 40)
    win.hide_button = place(button("HIDE TO TRAY", win.hide), 495, 548, 144, 40)
    win.hide_button.set_sensitive(False)
    place(button("MINIMI_ZE", win.iconify), 650, 548, 136, 40)
    place(style(button("E_XIT", win.close), "exit"), 797, 548, 126, 40)
