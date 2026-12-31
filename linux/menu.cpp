#include "app.hpp"
#include "crash.hpp"
namespace ob {
void App::button(string id, int x, int y, int w, int h, string title, bool active, bool enabled) {
    canvas.button(x, y, w, h, title, focus == id, active, enabled, id == "exit");
    if (id == "players" || id == "size") {
        for (int line = 0; line < 5; ++line)
            canvas.box(x + w - 21 + line, y + h / 2 - 2 + line, 9 - 2 * line, 1, gold);
    }
    if (enabled)
        hits.push_back({id, x, y, w, h});
}
void App::field(string id, int x, int y, int w, const string &s, string hint) {
    bool on = focus == id;
    canvas.box(x, y, w, 39, 0x1a1c0c);
    canvas.frame(x, y, w, 39, on ? gold : 0x907538);
    hits.push_back({id, x, y, w, 39});
    if (s.empty())
        canvas.text(x + 9, y + 10, w - 18, hint, 16, 0x97977f);
    int dx = 0;
    if (on) {
        int caret = canvas.measure(string_view(s).substr(0, cursor), 16);
        dx = max(0, caret - w + 24);
        if (all)
            canvas.box(x + 7, y + 7, w - 14, 25, 0x75521b);
        canvas.box(x + 9 + caret - dx, y + 9, 1, 21, gold);
    }
    if (dx) {
        string_view visible = s;
        while (dx > 0 && !visible.empty()) {
            size_t n = 1;
            while (n < visible.size() && (visible[n] & 192) == 128)
                ++n;
            dx -= canvas.measure(visible.substr(0, n), 16);
            visible.remove_prefix(n);
        }
        canvas.text(x + 9 - dx, y + 10, w - 18 + dx, visible, 16);
    } else
        canvas.text(x + 9, y + 10, w - 18, s, 16);
}
void App::render() {
    if (firstFrame) {
        firstFrame = false;
        if (crash::pending()) {
            crashSummary = crash::preview();
            popup = "crash";
            focus = "later";
        }
    }
    canvas.begin();
    hits.clear();
    auto &c = canvas;
    field("game", 32, 134, 514, cfg.game, "Choose the folder containing dfbhd.exe");
    button("folder", 556, 134, 112, 39, "BROWSE...");
    button("missions", 32, 186, 132, 36, "MISSIONS", page == 0);
    button("mods", 174, 186, 112, 36, "MODS", page == 1);
    button("servers", 296, 186, 150, 36, "LAN SERVERS", page == 2);
    button("updates", 456, 186, 106, 36, "UPDATES", false, !result.valid());
    button("refresh", 572, 186, 96, 36, "REFRESH");
    c.text(32, 232, 370,
           page == 0   ? "MISSION"
           : page == 1 ? "RETAIL MOD"
                       : "RETAIL CO-OP SERVER",
           14, gold, true);
    c.text(416, 232, 244,
           page == 0   ? "CAMPAIGN"
           : page == 1 ? "STATUS"
                       : "PLAYERS      PING",
           14, gold, true);
    c.box(32, 255, 636, 138, 0x191c0d);
    c.frame(32, 255, 636, 138, 0x8e7539);
    hits.push_back({"list", 32, 255, 636, 138});
    for (int i = 0; i < 4 && i + offset < count(); ++i) {
        int j = i + offset, y = 256 + i * 34;
        if (j == selected)
            c.box(33, y, 622, 34, 0x605126);
        else if (i % 2)
            c.box(33, y, 622, 34, 0x252715);
        string primary, detail;
        if (!page) {
            auto &m = missions[j];
            primary = m.title;
            detail = m.code[0] == 'T' ? "Team Sabre" : "Black Hawk Down";
            c.text(45, y + 8, 56, m.code);
        } else if (page == 1) {
            auto &m = mods[j];
            primary = m.name;
            detail = m.status;
            c.frame(45, y + 9, 15, 15, 0xd4ad55);
            if (m.enabled)
                c.box(48, y + 12, 9, 9, gold);
        } else {
            auto &s = sessions[j];
            primary = s.name + "     " + s.address;
            detail = to_string(s.players) + " of " + to_string(s.limit) + "           " +
                     to_string(s.ping) + " ms";
        }
        int x = page == 0 ? 106 : page == 1 ? 72 : 45;
        c.text(x, y + 8, 410 - x, primary);
        c.text(416, y + 8, 231, detail, 15, gold, true);
    }
    if (count() > 4) {
        c.box(655, 256, 12, 136, 0x292918);
        int h = max(14, 136 * 4 / count());
        c.box(657, 256 + (136 - h) * offset / (count() - 4), 8, h, 0xaf904c);
    }
    c.text(32, 411, 636, message, 15, muted);
    if (!page) {
        c.text(32, 479, 88, "Players", 16);
        button("players", 124, 468, 86, 43, cfg.players);
        button("host", 221, 468, 141, 43, "HOST CO-OP");
        field("address", 372, 470, 173, cfg.host, "Host IPv4");
        button("join", 555, 468, 113, 43, "JOIN LAN");
    } else if (page == 1) {
        button("toggle", 32, 468, 126, 43, "TOGGLE");
        button("modfolder", 168, 468, 143, 43, "MOD FOLDER");
        button("install", 321, 468, 175, 43, "INSTALL CO-OP");
        button("play", 506, 468, 162, 43, "PLAY RETAIL");
    } else {
        button("play", 32, 468, 205, 43, "HOST RETAIL");
        button("retailJoin", 247, 468, 205, 43, "JOIN RETAIL");
        button("spectator", 462, 468, 206, 43, "SPECTATOR");
    }
    button("classic", 728, 181, 195, 40, "PLAY CLASSIC");
    button("enhanced", 728, 229, 195, 40, "PLAY ENHANCED");
    c.frame(731, 280, 16, 16, focus == "direct" ? cream : gold);
    if (cfg.direct)
        c.box(734, 283, 10, 10, gold);
    c.text(753, 278, 170, "Start selected mission", 15);
    hits.push_back({"direct", 728, 275, 195, 26});
    c.frame(731, 307, 16, 16, focus == "mute" ? cream : gold);
    if (cfg.mute)
        c.box(734, 310, 10, 10, gold);
    c.text(753, 305, 160, "Mute game", 16);
    hits.push_back({"mute", 728, 303, 175, 26});
    button("editor", 728, 386, 195, 40, "MISSION EDITOR");
    button("server", 728, 434, 195, 40, "DEDICATED SERVER");
    button("options", 728, 482, 195, 34, "RETAIL OPTIONS");
    button("docs", 32, 548, 102, 40, "DOCS");
    c.text(151, 548, 110, "RESOLUTION", 14, gold, true);
    c.text(151, 569, 110, page ? "Retail" : "OpenBHD", 13, cream, true);
    string mode = cfg.size;
    if (page) {
        try {
            mode = retail::get_resolution(cfg.folder());
        } catch (...) {
            mode = "Choose folder";
        }
    }
    button("size", 264, 548, 180, 40, mode);
    button("tray", 495, 548, 144, 40, "HIDE TO TRAY", false, desktop.tray());
    button("min", 650, 548, 136, 40, "MINIMIZE");
    button("exit", 797, 548, 126, 40, "EXIT");
    if (!popup.empty())
        overlay();
    window->draw(c.pixels);
    dirty = false;
}
void App::overlay() {
    auto &c = canvas;
    hits.clear();
    if (popup == "crash") {
        for (auto &pixel : c.pixels)
            pixel = 0xff000000u | ((pixel & 0x00fefefeu) >> 1);
        c.box(95, 174, 760, 268, 0x1b1d10);
        c.frame(95, 174, 760, 268, gold);
        c.text(120, 195, 710, "REVIEW CRASH REPORT", 18, gold, true);
        c.box(120, 232, 710, 40, 0x101206);
        int size = 16;
        while (size > 10 && c.measure(crashSummary, size) > 686)
            --size;
        c.text(132, 242, 686, crashSummary, size);
        c.text(120, 291, 710, "If you send this report, Sentry will receive it and can see your IP address.", 16);
        c.text(120, 323, 710, "Press Esc to keep the report on this computer and review it next time.",
               16, muted);
        button("later", 120, 376, 146, 40, "LATER");
        button("discard", 483, 376, 150, 40, "DISCARD");
        button("send", 649, 376, 181, 40, "SEND REPORT");
    } else if (popup == "browse") {
        c.box(89, 116, 772, 402, 0x1b1d10);
        c.frame(89, 116, 772, 402, gold);
        c.text(110, 133, 637, directory.string(), 16, gold, true);
        button("parent", 753, 128, 84, 32, "UP");
        for (int i = 0; i < 10 && i + firstDir < int(folders.size()); i++) {
            int y = 171 + 27 * i;
            if (i + firstDir == dirRow)
                c.box(109, y, 727, 27, 0x615027);
            c.text(118, y + 4, 697, folders[i + firstDir].filename().string());
            hits.push_back({"dir" + to_string(i), 109, y, 727, 27});
        }
        button("accept", 462, 458, 220, 38, "USE THIS FOLDER");
        button("cancel", 695, 458, 140, 38, "CANCEL");
    } else if (popup == "confirm") {
        c.box(185, 202, 582, 184, 0x1b1d10);
        c.frame(185, 202, 582, 184, gold);
        c.text(207, 222, 530, "INSTALL CAMPAIGN CO-OP?", 17, gold, true);
        c.text(207, 265, 530, "Close the game first. Allow 3 GB for the working copy.");
        button("install", 416, 323, 150, 40, "INSTALL");
        button("cancel", 580, 323, 150, 40, "CANCEL");
    } else {
        if (popup == "updates" || popup == "repair") {
            c.box(352, 224, 316, 50 + int(choices.size()) * 34, 0x1b1d10);
            c.frame(352, 224, 316, 50 + int(choices.size()) * 34, gold);
            c.text(366, 236, 294, popup == "repair" ? "REINSTALL A FRESH COPY" : "INSTALL OR UPDATE", 15, gold, true);
            for (int i = 0; i < int(choices.size()); ++i) {
                int y = 265 + 34 * i;
                button("pick" + to_string(i), 362, y, 296, 32, choices[i], choice == i);
            }
            return;
        }
        int x = popup == "players" ? 124 : 264, w = popup == "players" ? 86 : 180;
        int y = (popup == "players" ? 468 : 548) - int(choices.size()) * 30;
        for (int i = 0; i < int(choices.size()); i++, y += 30) {
            c.box(x, y, w, 30, i == choice ? 0x76511b : 0x21230e);
            c.frame(x, y, w, 30, 0x917738);
            c.text(x + 10, y + 6, w - 16, choices[i]);
            hits.push_back({"pick" + to_string(i), x, y, w, 30});
        }
    }
}
} // namespace ob
