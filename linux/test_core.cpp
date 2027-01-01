#include "core.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
#include <sys/wait.h>
#include <unistd.h>
using namespace ob;
template <class Fn> void rejects(Fn fn) {
    try {
        fn();
    } catch (const exception &) {
        return;
    }
    throw runtime_error("Unexpected success");
}
int main() {
    auto scratch = (fs::temp_directory_path() / "launcher.XXXXXX").string();
    if (!mkdtemp(scratch.data()))
        return 1;
    fs::path base = scratch;
    setenv("XDG_CONFIG_HOME", scratch.c_str(), 1);
    setenv("OPENBHD_ROOT", scratch.c_str(), 1);
    setenv("OPENBHD_SERVER", scratch.c_str(), 1);
    Config cfg;
    cfg.game = base / "My Game";
    rejects([&] { command("classic", cfg); });
    fs::create_directories(cfg.game);
    ofstream(fs::path(cfg.game) / "dfbhd.exe") << "fixture";
    auto bin = base / "dist/native/BHD64";
    fs::create_directories(bin.parent_path());
    ofstream(bin) << "fixture";
    rejects([&] { command("classic", cfg); });
    fs::permissions(bin, fs::perms::owner_all);
    assert(command("classic", cfg) == Args({bin, cfg.game}));
    assert(command("enhanced", cfg) == Args({bin, "--enhanced", cfg.game}));
    cfg.direct = true;
    assert(missions.size() == 28);
    for (size_t i = 0; i < missions.size(); i++) {
        cfg.mission = int(i);
        assert(command("classic", cfg) == Args({bin, cfg.game, missions[i].code}));
        assert(command("enhanced", cfg) == Args({bin, "--enhanced", cfg.game, missions[i].code}));
        for (int n = 2; n <= 4; n++) {
            cfg.players = to_string(n);
            assert(command("host", cfg) ==
                   Args({bin, "--host", cfg.game, missions[i].code, cfg.players}));
        }
    }
    setenv("OPENBHD_EDITOR", base.c_str(), 1);
    auto editor = base / "dist/OpenBHD-Editor";
    rejects([&] { command("editor", cfg); });
    ofstream(editor) << "fixture";
    fs::permissions(editor, fs::perms::owner_all);
    assert(command("editor", cfg) == Args({editor, cfg.game, missions.at(cfg.mission).code}));
    assert(command("server", cfg).back() == cfg.game);
    cfg.host = "127.0.0.1 --flag";
    rejects([&] { command("join", cfg); });
    cfg.host = "192.168.0.2";
    assert(command("join", cfg).back() == cfg.host);
    cfg.mute = true;
    cfg.size = "Desktop";
    assert(options(cfg, true).at("BHD_FULLSCREEN") == "1");
    cfg.save();
    Config copy;
    copy.load();
    assert(copy.game == cfg.game && copy.direct && copy.mission == 27 && copy.players == "4" &&
           copy.mute && copy.host == cfg.host && copy.size == "Desktop");
    auto file = base / "openbhd/launcher.json";
    assert((fs::status(file).permissions() & (fs::perms::others_all | fs::perms::group_all)) ==
           fs::perms::none);
    ofstream(file) << R"({"size":"unknown","players":"0","mission":"no"})";
    Config fresh;
    fresh.load();
    assert(fresh.players == "2" && fresh.size == "1280x720" && fresh.mission == 1);
    pid_t pid = spawn({"/bin/true"});
    int status;
    assert(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    // Desktop launches use the newest managed copy. Explicit project roots take precedence.
    setenv("XDG_DATA_HOME", scratch.c_str(), 1);
    auto releases = base / "openbhd/releases";
    auto server = releases / "OpenBHD-Server/v0.1.0_1";
    auto engine = releases / "OpenBHD/v0.1.0_1";
    auto tools = releases / "OpenBHD-Editor/v0.1.0_1";
    auto state = base / ".openbhd-server/bans.txt";
    fs::create_directories(state.parent_path());
    ofstream(state) << "preserved";
    for (auto f : {server / "dist/openbhd-host", server / "server.py", engine / "dist/native/BHD64",
                   engine / "dist/native/finishes.bin", tools / "dist/OpenBHD-Editor", tools / "LICENSE"}) {
        fs::create_directories(f.parent_path());
        ofstream(f) << "fixture";
        fs::permissions(f, fs::perms::owner_all);
    }
    assert(project() == base && project(true) == base);
    unsetenv("OPENBHD_ROOT");
    unsetenv("OPENBHD_EDITOR");
    unsetenv("OPENBHD_SERVER");
    assert(command("classic", copy).front() == engine / "dist/native/BHD64");
    assert(command("editor", copy).front() == tools / "dist/OpenBHD-Editor");
    assert(command("server", copy).at(1) == server / "server.py");
    auto reinstall = server.parent_path() / "v0.1.0_2";
    fs::copy(server, reinstall, fs::copy_options::recursive);
    assert(command("server", copy).at(1) == reinstall / "server.py");
    string saved;
    ifstream(state) >> saved;
    assert(saved == "preserved");
    fs::remove_all(base);
    cout << "Native settings and launch commands passed\n";
}
