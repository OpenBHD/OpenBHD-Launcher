#include "app.hpp"
#include "../launcher/update/menu.hpp"
#include "crash.hpp"
#include <sys/eventfd.h>
#include <sys/wait.h>
#include <unistd.h>

namespace ob {
void App::asyncJob(function<Task()> job) {
    if (result.valid())
        throw runtime_error("Please wait for the current search or launch.");
    result = async(launch::async, [this, job = move(job)] {
        Task done;
        try {
            done = job();
        } catch (const exception &e) {
            done = [this, msg = string(e.what())] { message = msg; };
        }
        eventfd_write(wake, 1);
        return done;
    });
}
void App::complete() {
    eventfd_t v;
    if (eventfd_read(wake, &v) == 0 && result.valid()) {
        auto fn = result.get();
        dirty = true;
        try {
            fn();
        } catch (const exception &e) {
            message = e.what();
        }
    }
}
void App::launch(const string &id, Args args, Env changes) {
    if (children.count(id))
        throw runtime_error("Already running: " + id);
    pid_t p = spawn(move(args), changes, id == "game" ? fs::path{} : here());
    children[id] = p;
    message = "Started " + id + "  (PID " + to_string(p) + ")";
    save();
}
void App::updateChildren() {
    for (auto it = children.begin(); it != children.end();) {
        int status{};
        if (waitpid(it->second, &status, WNOHANG) != it->second) {
            ++it;
            continue;
        }
        if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
            message = "Could not run " + it->first + ". Check the installation and dependencies.";
            restore();
        } else if (message.find("PID " + to_string(it->second) + ")") != string::npos)
            message = "Closed " + it->first + ".";
        dirty = true;
        it = children.erase(it);
    }
}
void App::restore() {
    hidden = false;
    window->show();
    dirty = true;
}
void App::save() {
    if (!changed)
        return;
    try {
        cfg.save();
        changed = false;
    } catch (const exception &e) {
        message = e.what();
    }
}
int App::count() const {
    return page == 0 ? missions.size() : page == 1 ? mods.size() : sessions.size();
}
void App::select(int row) {
    if (!count()) {
        offset = selected = 0;
        return;
    }
    selected = clamp(row, 0, count() - 1);
    if (page == 0 && cfg.mission != selected) {
        cfg.mission = selected;
        changed = true;
    }
    offset = clamp(offset, max(0, selected - 3), selected);
    offset = min(offset, max(0, count() - 4));
    dirty = true;
}
void App::pageTo(int next) {
    page = next;
    generation++;
    selected = offset = 0;
    lastRow = -1;
    dirty = true;
    focus = "list";
    if (page == 0) {
        select(cfg.mission);
        message = "Select a mission to play or host. Enter a host address to join an OpenBHD game.";
        return;
    }
    if (page == 1) {
        mods.clear();
        mods = retail::catalog(cfg.folder());
        message = "Double-click a mod to toggle it. Retail games run through Wine.";
        return;
    }
    sessions.clear();
    asyncJob([this, id = generation] {
        auto rows = retail::search();
        return [this, id, rows = move(rows)] {
            if (page != 2 || generation != id)
                return;
            sessions = rows;
            message = sessions.empty() ? "No retail games found. Use Missions to join an OpenBHD host."
                                       : "Select a retail server.";
        };
    });
    message = "Searching for retail LAN games...";
}
void App::setGame(const string &path) {
    if (path.empty())
        return;
    cfg.game = path;
    changed = true;
    popup.clear();
    pageTo(page);
    save();
}
void App::browse(fs::path path) {
    if (!path.is_absolute() || !fs::is_directory(path))
        path = env("HOME");
    if (!path.is_absolute())
        path = "/";
    vector<fs::path> entries;
    for (auto &e : fs::directory_iterator(path, fs::directory_options::skip_permission_denied)) {
        error_code ec;
        if (e.is_directory(ec))
            entries.push_back(e.path());
        if (entries.size() == 8192)
            break;
    }
    sort(entries.begin(), entries.end());
    folders = move(entries);
    directory = path;
    firstDir = dirRow = 0;
    popup = "browse";
    dirty = true;
}
void App::retailAction(const string &id) {
    if (children.count("retail"))
        throw runtime_error("Close the running retail game first.");
    auto folder = cfg.folder();
    if (id == "install" && popup != "confirm") {
        popup = "confirm";
        return;
    }
    popup.clear();
    optional<retail::Session> session;
    if (id == "join") {
        if (!count() || sessions.at(selected).full())
            throw runtime_error("Choose a server with a free slot.");
        session = sessions.at(selected);
    }
    if (page == 2 && id == "play" && !retail::catalog(folder).at(0).enabled)
        throw runtime_error("Enable Campaign Co-op before hosting.");
    asyncJob([this, session, folder, id, gen = generation, row = selected] {
        if (session) {
            auto list = retail::search(session->address);
            if (none_of(list.begin(), list.end(), [&](auto &s) {
                    return s.name == session->name && s.address == session->address && !s.full();
                }))
                throw runtime_error("Server unavailable or full. Refresh to try again.");
        }
        auto args = retail::command(folder, id);
        return [this, gen, row, args = move(args), session] {
            if (gen != generation || (session && row != selected))
                return;
            launch("retail", args, options(cfg, false));
            if (session)
                message = "Select " + session->name + " in the retail LAN menu.";
        };
    });
    message = session ? "Verifying the selected server..." : "Starting retail tools...";
}
void App::drop(const string &id, Args items, string current) {
    popup = id;
    choices = move(items);
    auto it = find(choices.begin(), choices.end(), current);
    choice = it == choices.end() ? 0 : int(it - choices.begin());
}
void App::choose() {
    auto id = popup;
    popup.clear();
    dirty = true;
    if (id == "updates" || id == "repair") {
        if (choice == 4) {
            drop("repair", {"Launcher", "Game", "Dedicated server", "Mission editor"}, "");
            return;
        }
        auto product = updates::Product(choice);
        asyncJob([this, product, repair = id == "repair", game = cfg.game] {
            auto result = updates::update(product, repair, game);
            return [this, result] { message = result; };
        });
        message = "Checking GitHub for a verified release...";
        focus = "updates";
        return;
    }
    if (id == "size")
        cfg.size = choices.at(choice);
    else if (id == "players")
        cfg.players = choices.at(choice);
    else if (id == "retailSize") {
        retail::set_resolution(cfg.folder(), choices.at(choice));
        return;
    }
    changed = true;
    save();
}
void App::act(string id) {
    dirty = true;
    try {
        if (popup == "crash") {
            if (id == "send") {
                asyncJob([this] {
                    bool sent = crash::send();
                    return [this, sent] {
                        message = sent ? "Crash report sent to Sentry."
                                       : "Could not send the crash report. Review it next time.";
                    };
                });
                message = "Sending crash report to Sentry...";
            } else if (id == "discard") {
                crash::discard();
                message = "Crash report discarded.";
            } else if (id != "later")
                return;
            popup.clear();
            hits.clear();
            focus = "list";
            return;
        }
        if (id == "exit")
            return quit();
        if (id == "min")
            return window->minimize();
        if (id == "tray" && desktop.tray()) {
            hidden = true;
            window->hide();
            return;
        }
        if (id == "cancel") {
            popup.clear();
            return;
        }
        if (id == "accept") {
            setGame(directory);
            return;
        }
        if (id == "parent") {
            browse(directory.parent_path());
            return;
        }
        if (id == "folder") {
            if (!desktop.browse())
                browse(cfg.game);
            return;
        }
        if (id == "updates") {
            drop("updates", {updates::label(updates::Launcher), updates::label(updates::Engine),
                             updates::label(updates::Server), updates::label(updates::MissionEditor),
                             "Reinstall latest release..."}, "");
            return;
        }
        if (id == "docs") {
            launch("docs", {"xdg-open", "https://openbhd.github.io/docs.html"});
            return;
        }
        if (id == "direct") {
            cfg.direct = !cfg.direct;
            changed = true;
            save();
            return;
        }
        if (id == "mission") {
            auto quick = cfg;
            quick.direct = true;
            launch("game", command("classic", quick), options(cfg, true));
            return;
        }
        if (id == "mute") {
            cfg.mute = !cfg.mute;
            changed = true;
            save();
            return;
        }
        if (id == "refresh") {
            pageTo(page);
            return;
        }
        if (id == "missions" || id == "mods" || id == "servers") {
            pageTo(id == "missions" ? 0 : id == "mods" ? 1 : 2);
            return;
        }
        if (id == "size") {
            if (page)
                drop("retailSize", retail::modes, retail::get_resolution(cfg.folder()));
            else
                drop("size", sizes, cfg.size);
            return;
        }
        if (id == "players") {
            drop("players", {"2", "3", "4"}, cfg.players);
            return;
        }
        if (id == "toggle") {
            if (children.count("retail") || result.valid())
                throw runtime_error("Wait until the retail operation finishes.");
            if (!count())
                throw runtime_error("Select a mod first.");
            mods = retail::toggle(cfg.folder(), mods.at(selected).name);
            select(selected);
            message = "Mod settings saved.";
            return;
        }
        if (id == "modfolder") {
            launch("mod folder", {"xdg-open", retail::mod_folder(cfg.folder()).string()});
            return;
        }
        if (id == "spectator" || id == "play" || id == "install" || id == "retailJoin") {
            retailAction(id == "retailJoin" ? "join" : id);
            return;
        }
        if (id == "options") {
            launch("retail", {here() / "OpenBHD", "--wine", (cfg.folder() / "dfbhd.exe").string()},
                   options(cfg, false));
            return;
        }
        if (id == "classic" || id == "enhanced" || id == "host" || id == "join" || id == "editor" ||
            id == "server") {
            bool game = id != "editor" && id != "server";
            launch(game ? "game" : id, command(id, cfg), options(cfg, game));
            return;
        }
    } catch (const exception &e) {
        message = e.what();
    }
}
} // namespace ob
