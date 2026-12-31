#pragma once
#include <algorithm>
#include <filesystem>
#include <map>
#include <stdexcept>
#include <string>
#include <sys/types.h>
#include <vector>
namespace ob {
namespace fs = std::filesystem;
using namespace std;
using Args = vector<string>;
using Env = map<string, string>;
struct Mission {
    string code, title;
};
extern const vector<Mission> missions;
inline const Args sizes = {"1280x720",  "1600x900",  "1920x1080", "2560x1440",
                           "3440x1440", "3840x2160", "Desktop"};
inline fs::path here() { return fs::read_symlink("/proc/self/exe").parent_path(); }
inline string env(const char *key) {
    auto s = getenv(key);
    return s ? s : "";
}
struct Config {
    string game, host = "127.0.0.1", size = sizes.front(), players = "2";
    int mission = 1;
    bool mute = false, direct = false;
    void load();
    void save() const;
    fs::path folder() const;
};
fs::path project(bool server = false);
Args command(const string &action, const Config &cfg);
Env options(const Config &cfg, bool game);
pid_t spawn(Args args, const Env &changes = {}, fs::path cwd = {});
int wineUI(const string &game);
} // namespace ob
