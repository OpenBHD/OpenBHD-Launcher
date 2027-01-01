#include "core.hpp"
#include "../launcher/update/install.hpp"
#include <arpa/inet.h>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <json-c/json.h>
#include <memory>
#include <spawn.h>
#include <unistd.h>
namespace ob {
const vector<Mission> missions = {
#include "missions.inc"
};
static fs::path settings() {
    fs::path root = env("XDG_CONFIG_HOME");
    if (!root.is_absolute())
        root = fs::path(env("HOME")) / ".config";
    if (!root.is_absolute())
        throw runtime_error("No configuration directory");
    return root / "openbhd/launcher.json";
}
using Json = unique_ptr<json_object, decltype(&json_object_put)>;
void Config::load() {
    auto p = settings();
    error_code ec;
    if (!fs::is_regular_file(fs::symlink_status(p, ec)) || fs::file_size(p, ec) > 65536)
        return;
    Json obj(json_object_from_file(p.c_str()), json_object_put);
    if (!obj || !json_object_is_type(obj.get(), json_type_object))
        return;
    auto get = [&](const char *name, string def = "") {
        auto v = json_object_object_get(obj.get(), name);
        if (!v || !json_object_is_type(v, json_type_string))
            return def;
        string s = json_object_get_string(v);
        return s.size() <= 4096 && s.find_first_of("\r\n") == string::npos ? s : def;
    };
    game = get("game");
    host = get("host", host);
    auto c = get("mission");
    for (size_t i = 0; i < missions.size(); i++)
        if (missions[i].code == c)
            mission = int(i);
    auto v = get("size");
    if (find(sizes.begin(), sizes.end(), v) != sizes.end())
        size = v;
    v = get("players");
    if (v == "2" || v == "3" || v == "4")
        players = v;
    direct = json_object_get_boolean(json_object_object_get(obj.get(), "direct"));
    mute = json_object_get_boolean(json_object_object_get(obj.get(), "mute"));
}
void Config::save() const {
    auto p = settings();
    fs::create_directories(p.parent_path());
    Json obj(json_object_new_object(), json_object_put);
    auto put = [&](const char *name, const string &s) {
        json_object_object_add(obj.get(), name, json_object_new_string(s.c_str()));
    };
    put("game", game);
    put("mission", missions.at(mission).code);
    put("players", players);
    put("host", host);
    put("size", size);
    json_object_object_add(obj.get(), "direct", json_object_new_boolean(direct));
    json_object_object_add(obj.get(), "mute", json_object_new_boolean(mute));
    auto temp = p.string() + ".XXXXXX";
    int fd = mkostemp(temp.data(), O_CLOEXEC);
    if (fd < 0)
        throw runtime_error("Cannot create launcher settings");
    bool ok = json_object_to_fd(fd, obj.get(), JSON_C_TO_STRING_PLAIN) == 0;
    if (close(fd) != 0 || !ok || rename(temp.c_str(), p.c_str()) != 0) {
        unlink(temp.c_str());
        throw runtime_error("Cannot save launcher settings");
    }
}
fs::path Config::folder() const {
    fs::path p = game;
    if (game.rfind("~/", 0) == 0)
        p = fs::path(env("HOME")) / game.substr(2);
    if (!p.is_absolute() || !fs::is_regular_file(p / "dfbhd.exe"))
        throw runtime_error("Choose a game folder containing dfbhd.exe.");
    return p;
}
fs::path project(bool server) {
    fs::path p = env(server ? "OPENBHD_SERVER" : "OPENBHD_ROOT");
    if (!p.empty() && !p.is_absolute())
        throw runtime_error("Use an absolute path to the companion project.");
    if (!p.empty())
        return p;
    auto managed = updates::installed(server ? updates::Server : updates::Engine);
    if (!managed.location.empty())
        return managed.location;
    if (!server && fs::is_directory(here().parent_path() / "BHD-Reimplementation"))
        return here().parent_path() / "BHD-Reimplementation";
    return here().parent_path() / (server ? "OpenBHD-Server" : "OpenBHD");
}
Args command(const string &action, const Config &c) {
    auto game = c.folder();
    if (action == "server")
        return {"python3", project(true) / "server.py", "--game", game};
    if (action == "editor") {
        fs::path root = env("OPENBHD_EDITOR");
        if (root.empty()) {
            root = updates::installed(updates::MissionEditor).location;
            if (root.empty())
                root = here().parent_path() / "OpenBHD-Editor";
        }
        auto editor = root / "dist/OpenBHD-Editor";
        if (!root.is_absolute() || !fs::is_regular_file(editor) || access(editor.c_str(), X_OK))
            throw runtime_error("Mission editor missing. Check OPENBHD_EDITOR.");
        return {editor, game, missions.at(c.mission).code};
    }
    auto bin = project() / "dist/native/BHD64";
    bool installed = fs::is_regular_file(bin) && !access(bin.c_str(), X_OK);
    if (!installed)
        throw runtime_error("Linux client missing. Check OPENBHD_ROOT.");
    if (action == "join") {
        in_addr addr{};
        if (inet_pton(AF_INET, c.host.c_str(), &addr) != 1)
            throw runtime_error("Enter an IPv4 address.");
        return {bin, "--join", game, c.host};
    }
    if (!c.direct && action == "classic")
        return {bin, game};
    if (!c.direct && action == "enhanced")
        return {bin, "--enhanced", game};
    auto code = missions.at(c.mission).code;
    if (action == "host" && (c.players == "2" || c.players == "3" || c.players == "4"))
        return {bin, "--host", game, code, c.players};
    if (action == "enhanced")
        return {bin, "--enhanced", game, code};
    if (action == "classic")
        return {bin, game, code};
    throw runtime_error("Invalid game action");
}
Env options(const Config &cfg, bool game) {
    Env out;
    if (game) {
        out["BHD_FULLSCREEN"] = cfg.size == "Desktop" ? "1" : "";
        out["BHD_WINDOW_SIZE"] = cfg.size == "Desktop" ? "" : cfg.size;
    }
    if (cfg.mute)
        out["BHD_MUTE"] = "1";
    return out;
}
pid_t spawn(Args args, const Env &changes, fs::path cwd) {
    if (args.empty())
        throw runtime_error("Empty command");
    if (args[0] == "python3") {
        if (args.size() < 2 || !fs::is_regular_file(args[1]))
            throw runtime_error("Companion tool is missing.");
        cwd = fs::path(args[1]).parent_path();
    } else if (cwd.empty() && fs::path(args[0]).is_absolute())
        cwd = fs::path(args[0]).parent_path();
    Args entries;
    for (char **p = environ; *p; p++) {
        string line = *p;
        if (!changes.count(line.substr(0, line.find('='))))
            entries.push_back(line);
    }
    for (auto &[name, val] : changes)
        if (!val.empty())
            entries.push_back(name + "=" + val);
    auto ptrs = [](Args &s) {
        vector<char *> p;
        for (auto &v : s)
            p.push_back(v.data());
        p.push_back(nullptr);
        return p;
    };
    auto argv = ptrs(args), envp = ptrs(entries);
    posix_spawn_file_actions_t files;
    int err = posix_spawn_file_actions_init(&files);
    if (err)
        throw runtime_error(strerror(err));
    if (!cwd.empty())
        err = posix_spawn_file_actions_addchdir_np(&files, cwd.c_str());
    posix_spawnattr_t attr;
    int ret = posix_spawnattr_init(&attr);
    if (ret) {
        posix_spawn_file_actions_destroy(&files);
        throw runtime_error(strerror(ret));
    }
    sigset_t mask;
    sigemptyset(&mask);
    posix_spawnattr_setsigmask(&attr, &mask);
    posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGMASK);
    pid_t pid{};
    if (!err)
        err = posix_spawnp(&pid, argv[0], &files, &attr, argv.data(), envp.data());
    posix_spawnattr_destroy(&attr);
    posix_spawn_file_actions_destroy(&files);
    if (err)
        throw runtime_error("Cannot start " + args[0] + ": " + strerror(err));
    return pid;
}
} // namespace ob
