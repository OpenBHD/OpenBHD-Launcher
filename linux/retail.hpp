#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ob::retail {
struct Mod {
    std::string name;
    bool enabled;
    std::string status;
};
struct Session {
    std::string address, name;
    int players, limit, ping;
    bool full() const { return players >= limit; }
};
inline const std::vector<std::string> modes = {"desktop",   "game",      "1280x720",  "1600x900",
                                               "1920x1080", "2560x1440", "3840x2160", "2560x1080",
                                               "3440x1440", "3840x1600", "5120x1440"};
std::filesystem::path mod_folder(const std::filesystem::path &folder);
std::string get_resolution(const std::filesystem::path &folder);
void set_resolution(const std::filesystem::path &folder, const std::string &key);
std::vector<Mod> catalog(const std::filesystem::path &folder);
std::vector<Mod> toggle(const std::filesystem::path &folder, const std::string &name);
std::string winepath(const std::filesystem::path &folder, bool toUnix = false);
std::vector<std::string> command(const std::filesystem::path &folder, const std::string &action);
std::optional<Session> parse(const std::string &packet, const std::string &address, int ping);
std::vector<Session> search(const std::string &target = {}, double timeout = 1.3, uint16_t port = 17479);
} // namespace ob::retail
