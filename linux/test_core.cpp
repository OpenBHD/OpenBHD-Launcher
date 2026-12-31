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
    assert(command("editor", cfg).back() == bin);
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
    fs::remove_all(base);
    cout << "Native settings and launch commands passed\n";
}
