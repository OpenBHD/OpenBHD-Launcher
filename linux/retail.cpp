#include "retail.hpp"
#include <algorithm>
#include <arpa/inet.h>
#include <array>
#include <cerrno>
#include <chrono>
#include <fcntl.h>
#include <locale>
#include <mutex>
#include <poll.h>
#include <set>
#include <spawn.h>
#include <stdexcept>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace ob::retail {
namespace fs = std::filesystem;
using std::runtime_error;
using std::string;
using std::vector;
namespace {
constexpr char coop[] = "Campaign Co-op";
constexpr char vulkan[] = "Vulkan Renderer";
constexpr char header[] = "BHD Mods 1\n";
constexpr size_t maxSettings = 65536;

struct Fd {
    int value;
    explicit Fd(int fd) : value(fd) {
        if (fd < 0)
            throw std::system_error(errno, std::generic_category());
    }
    Fd(const Fd &) = delete;
    Fd &operator=(const Fd &) = delete;
    ~Fd() { close(value); }
};

bool check(const fs::path &p, bool directory = true) {
    auto st = fs::symlink_status(p);
    if (!fs::exists(st))
        return false;
    if (directory ? !fs::is_directory(st) : !fs::is_regular_file(st))
        throw runtime_error("Unsupported file type or link: " + p.filename().string());
    return true;
}

fs::path home(const fs::path &game) {
    if (!game.is_absolute() || game.native().find('\0') != string::npos ||
        !check(game / "dfbhd.exe", false))
        throw runtime_error("Choose a folder containing dfbhd.exe.");
    check(game / "BHDMods");
    return game / "BHDMods";
}

std::wstring lower(const string &name) {
    static const std::locale locale("C.UTF-8");
    std::wstring text(name.size(), 0);
    std::mbstate_t state{};
    const char *end = nullptr;
    wchar_t *written = nullptr;
    const auto &converter = std::use_facet<std::codecvt<wchar_t, char, std::mbstate_t>>(locale);
    if (converter.in(state, name.data(), name.data() + name.size(), end, text.data(),
                     text.data() + text.size(), written) != std::codecvt_base::ok ||
        end != name.data() + name.size() || !std::mbsinit(&state))
        throw runtime_error("Invalid UTF-8 mod name or settings.");
    text.resize(size_t(written - text.data()));
    if (!text.empty())
        std::use_facet<std::ctype<wchar_t>>(locale).tolower(text.data(), text.data() + text.size());
    return text;
}

void validName(const string &name) {
    if (name.empty() || name.back() == ' ' || name.back() == '.' ||
        name.find_first_of("<>:\"/\\|?*") != string::npos ||
        std::any_of(name.begin(), name.end(), [](unsigned char ch) { return ch < 32; }))
        throw runtime_error("Invalid mod name or filename.");
}

enum class Setting { Resolution, Enabled };
std::optional<string> readSettings(const fs::path &base, Setting kind) {
    const char *name = kind == Setting::Enabled ? "enabled.txt" : "resolution.txt";
    auto file = base / name;
    if (!check(file, false))
        return {};
    Fd dir(open(base.c_str(), O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC | O_RDONLY));
    Fd fd(openat(dir.value, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
    struct stat st{};
    if (fstat(fd.value, &st) || !S_ISREG(st.st_mode))
        throw runtime_error("Invalid mod settings.");
    string data;
    char buffer[4096];
    for (;;) {
        auto n = read(fd.value, buffer, sizeof buffer);
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0)
            throw runtime_error("Cannot read mod settings.");
        if (!n)
            break;
        data.append(buffer, size_t(n));
        if (data.size() > maxSettings)
            throw runtime_error("Mod settings exceed 64 KiB.");
    }
    if (data.find('\0') != string::npos)
        throw runtime_error("Invalid mod settings.");
    lower(data);
    return data;
}

void save(const fs::path &file, const string &data) {
    if (data.size() > maxSettings)
        throw runtime_error("Mod settings exceed 64 KiB.");
    fs::create_directory(file.parent_path());
    Fd dir(open(file.parent_path().c_str(), O_DIRECTORY | O_RDONLY | O_NOFOLLOW | O_CLOEXEC));
    check(file, false);
    uint64_t suffix = 0;
    if (getrandom(&suffix, sizeof suffix, 0) != sizeof suffix)
        throw runtime_error("Cannot reserve a settings file.");
    auto temp = ".openbhd-" + std::to_string(suffix);
    Fd fd(openat(dir.value, temp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
    try {
        for (size_t i = 0; i < data.size();) {
            auto n = write(fd.value, data.data() + i, data.size() - i);
            if (n < 0 && errno == EINTR)
                continue;
            if (n <= 0)
                throw runtime_error("Cannot write mod settings.");
            i += size_t(n);
        }
        if (fsync(fd.value) || renameat(dir.value, temp.c_str(), dir.value, file.filename().c_str()))
            throw runtime_error("Cannot save mod settings.");
    } catch (...) {
        unlinkat(dir.value, temp.c_str(), 0);
        throw;
    }
}

fs::path bridge() { return fs::read_symlink("/proc/self/exe").parent_path() / "OpenBHD.exe"; }

// Only used for display. The Windows launcher verifies its own embedded resources.
bool renderer() {
    auto path = bridge();
    if (!check(path, false))
        return false;
    static std::mutex lock;
    static std::optional<fs::file_time_type> stamp;
    static bool available = false;
    std::lock_guard<std::mutex> guard(lock);
    auto modified = fs::last_write_time(path);
    if (stamp == modified)
        return available;
    Fd fd(open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
    string bytes;
    bool worker = false, d3d = false;
    char buffer[32768];
    while (!worker || !d3d) {
        auto n = read(fd.value, buffer, sizeof buffer);
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0)
            throw runtime_error("Cannot read OpenBHD.exe.");
        if (!n)
            break;
        bytes.append(buffer, size_t(n));
        worker = worker || bytes.find("BhdWorker", 0, sizeof("BhdWorker")) != string::npos;
        d3d = d3d || bytes.find("Direct3DCreate8", 0, sizeof("Direct3DCreate8")) != string::npos;
        if (bytes.size() > 16)
            bytes.erase(0, bytes.size() - 16);
    }
    stamp = modified;
    available = worker && d3d;
    return available;
}

bool installed(const fs::path &game) {
    auto base = game / "CampaignCoop";
    return check(base) && check(base / "LAN") && check(base / "LAN" / "dfbhd.exe", false);
}
void validate(const fs::path &root, const vector<Mod> &mods) {
    static const std::set<std::wstring> extensions{
        L".pff", L".sbf",   L".bms", L".mis", L".wac", L".bin", L".ain", L".dbf", L".lwf",
        L".pcx", L".til",   L".end", L".tga", L".dds", L".bmp", L".wav", L".3di", L".def",
        L".txt", L".scrpt", L".adm", L".trn", L".raw", L".pal", L".env"};
    std::set<std::wstring> used;
    for (size_t i = 2; i < mods.size(); ++i) {
        auto &mod = mods[i];
        if (!mod.enabled)
            continue;
        auto files = root / "Mods" / mod.name / "Files";
        bool found = false;
        for (const auto &entry : fs::directory_iterator(files)) {
            auto &p = entry.path();
            auto name = p.filename().string();
            validName(name);
            auto key = lower(name);
            if (!check(p, false) || !extensions.count(lower(p.extension().string())))
                throw runtime_error("Unsupported mod file: " + name);
            if (!used.insert(key).second ||
                (mods[0].enabled && (key.rfind(L"ccbh", 0) == 0 || key.rfind(L"ccts", 0) == 0)) ||
                (mods[1].enabled && key == L"dxvk-license.txt"))
                throw runtime_error("Conflicting mod file: " + name);
            found = true;
        }
        if (!found)
            throw runtime_error("No files in " + mod.name);
    }
}
} // namespace

fs::path mod_folder(const fs::path &folder) {
    auto root = home(folder);
    for (auto &dir : {root, root / "Mods"}) {
        fs::create_directory(dir);
        check(dir);
    }
    return root / "Mods";
}

string get_resolution(const fs::path &folder) {
    auto key = readSettings(home(folder), Setting::Resolution).value_or("");
    key.erase(0, key.find_first_not_of(" \t\r\n"));
    key.erase(key.find_last_not_of(" \t\r\n") + 1);
    return std::find(modes.begin(), modes.end(), key) == modes.end() ? "desktop" : key;
}
void set_resolution(const fs::path &folder, const string &key) {
    if (std::find(modes.begin(), modes.end(), key) == modes.end())
        throw runtime_error("Unsupported resolution.");
    save(home(folder) / "resolution.txt", key + "\n");
}

vector<Mod> catalog(const fs::path &folder) {
    auto root = home(folder);
    auto text = readSettings(root, Setting::Enabled);
    if (text && text->rfind(header, 0) != 0)
        throw runtime_error("Unknown enabled.txt format.");
    auto enabled = [&](const string &name) {
        return !text ? (name == coop || name == vulkan)
                     : text->find("\n" + name + "\n") != string::npos;
    };
    bool vk = renderer();
    vector<Mod> mods{{coop, enabled(coop), installed(folder) ? "Installed" : "Install required"},
                     {vulkan, vk && enabled(vulkan), vk ? "Vulkan x64" : "Bridge unavailable"}};
    if (!check(root / "Mods"))
        return mods;
    std::set<std::wstring> names{lower(coop), lower(vulkan)};
    for (const auto &entry : fs::directory_iterator(root / "Mods")) {
        if (entry.is_symlink())
            throw runtime_error("Mod folders cannot be links.");
        if (!entry.is_directory() || !check(entry.path() / "Files"))
            continue;
        auto name = entry.path().filename().string();
        validName(name);
        if (!names.insert(lower(name)).second)
            throw runtime_error("Reserved or duplicate mod: " + name);
        mods.push_back({name, enabled(name), "Local files"});
    }
    std::sort(mods.begin() + 2, mods.end(),
              [](const auto &a, const auto &b) { return a.name < b.name; });
    return mods;
}
vector<Mod> toggle(const fs::path &folder, const string &name) {
    auto mods = catalog(folder);
    auto it = std::find_if(mods.begin(), mods.end(), [&](auto &mod) { return mod.name == name; });
    if (it == mods.end())
        throw runtime_error("Refresh the mod list.");
    if (name == vulkan && !renderer())
        throw runtime_error("Use a Windows launcher built with the renderer.");
    it->enabled = !it->enabled;
    auto root = home(folder);
    if (it->enabled)
        validate(root, mods);
    string text = header;
    for (auto &mod : mods)
        if (mod.enabled)
            text += mod.name + "\n";
    save(root / "enabled.txt", text);
    return mods;
}

string winepath(const fs::path &folder, bool toUnix) {
    int ends[2];
    if (pipe2(ends, O_CLOEXEC) != 0)
        throw std::system_error(errno, std::generic_category());
    Fd input(ends[0]);
    pid_t child;
    {
        Fd output(ends[1]);
        posix_spawn_file_actions_t actions;
        if (posix_spawn_file_actions_init(&actions))
            throw runtime_error("Cannot prepare Wine.");
        char program[] = "winepath", flag[] = "-w";
        if (toUnix)
            flag[1] = 'u';
        string arg = folder.string();
        char *args[] = {program, flag, arg.data(), nullptr};
        int result = posix_spawn_file_actions_adddup2(&actions, output.value, STDOUT_FILENO);
        if (!result)
            result = posix_spawnp(&child, program, &actions, nullptr, args, environ);
        posix_spawn_file_actions_destroy(&actions);
        if (result)
            throw runtime_error("Install Wine to launch retail games.");
    }
    string path;
    char data[1024];
    bool invalid = false;
    while (true) {
        auto n = read(input.value, data, sizeof data);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            if (n < 0)
                invalid = true;
            break;
        }
        if (path.size() + size_t(n) > 65536)
            invalid = true;
        if (!invalid)
            path.append(data, size_t(n));
    }
    int status = 0;
    while (waitpid(child, &status, 0) < 0) {
        if (errno != EINTR)
            throw runtime_error("Cannot wait for winepath.");
    }
    while (!path.empty() && (path.back() == '\n' || path.back() == '\r'))
        path.pop_back();
    if (invalid || !WIFEXITED(status) || WEXITSTATUS(status) != 0 || path.size() < 3 ||
        path.find_first_of("\r\n\0", 0, 3) != string::npos)
        throw runtime_error("Wine could not locate the game folder.");
    return path;
}

vector<string> command(const fs::path &folder, const string &action) {
    auto root = home(folder);
    if (action == "spectator") {
        auto base = folder / "CampaignCoop";
        if (check(base)) {
            if (check(base / "spectator") && check(base / "spectator" / "Spectator.html", false))
                return {"xdg-open", (base / "spectator" / "Spectator.html").string()};
            if (check(base / "Spectator.html", false))
                return {"xdg-open", (base / "Spectator.html").string()};
        }
        throw runtime_error("Install Campaign Co-op first.");
    }
    if (action != "play" && action != "join" && action != "install")
        throw runtime_error("Unknown retail action.");
    if (!check(bridge(), false))
        throw runtime_error("Build OpenBHD.exe first.");
    auto mods = catalog(folder);
    if (action != "install") {
        if (action == "join" && !mods[0].enabled)
            throw runtime_error("Enable Campaign Co-op to join.");
        if (mods[0].enabled && !installed(folder))
            throw runtime_error("Install Campaign Co-op first.");
        validate(root, mods);
    }
    return {"wine", bridge().string(), "--retail", action, winepath(folder)};
}

std::optional<Session> parse(const string &packet, const string &address, int ping) {
    if (packet.size() != 288 || packet.compare(4, 4, "\x11\x10\x1d\x01") != 0)
        return {};
    auto field = [&](size_t offset) {
        uint32_t value = 0;
        for (unsigned i = 0; i < 4; ++i)
            value |= uint32_t(static_cast<unsigned char>(packet[offset + i])) << (8 * i);
        return value;
    };
    uint32_t limit = field(36), players = field(40);
    if (!limit || limit > 256 || players > limit || field(268) != 2)
        return {};
    string name;
    for (size_t i = 44; i < 108 && packet[i]; ++i) {
        unsigned char c = packet[i];
        if (c < 32 || (c >= 127 && c <= 160) || c == 173)
            return {};
        if (c < 128)
            name += char(c);
        else {
            name += char(0xc0 | (c >> 6));
            name += char(0x80 | (c & 63));
        }
    }
    if (name.find_first_not_of(' ') == string::npos)
        return {};
    return Session{address, name, int(players), int(limit), ping};
}

vector<Session> search(const string &target, double timeout, uint16_t port) {
    using namespace std::chrono;
    if (!(timeout > 0 && timeout <= 5))
        throw runtime_error("LAN timeout must be positive and at most five seconds.");
    sockaddr_in dest{};
    dest.sin_family = AF_INET;
    dest.sin_port = htons(port);
    dest.sin_addr.s_addr = INADDR_BROADCAST;
    if (!target.empty() &&
        (target.find('\0') != string::npos || inet_pton(AF_INET, target.c_str(), &dest.sin_addr) != 1))
        throw runtime_error("Invalid IPv4 address.");
    Fd sock(socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0));
    int enable = 1;
    if (target.empty() && setsockopt(sock.value, SOL_SOCKET, SO_BROADCAST, &enable, sizeof enable))
        throw runtime_error("Cannot enable LAN broadcast.");
    constexpr unsigned char query[28] = {0xa0, 0xf1, 0x88, 0xce, 0x10, 0x10, 0x18, 0, 0, 0, 0, 0, 0, 0,
                                         0,    0,    0,    0,    0,    0,    0,    0, 0, 0, 4, 0, 1, 0};
    auto start = steady_clock::now();
    auto end = start + duration<double>(timeout);
    if (sendto(sock.value, query, sizeof query, 0, reinterpret_cast<sockaddr *>(&dest), sizeof dest) !=
        sizeof query)
        throw runtime_error("Cannot send LAN query.");
    std::set<uint32_t> seen;
    vector<Session> found;
    pollfd event{sock.value, POLLIN, 0};
    while (found.size() < 128) {
        auto ms = ceil<milliseconds>(end - steady_clock::now()).count();
        if (ms <= 0)
            break;
        auto ready = poll(&event, 1, int(ms));
        if (ready < 0 && errno == EINTR)
            continue;
        if (!ready)
            break;
        if (ready < 0 || !(event.revents & POLLIN))
            throw runtime_error("LAN discovery failed.");
        sockaddr_in peer{};
        socklen_t len = sizeof peer;
        char bytes[289];
        auto n =
            recvfrom(sock.value, bytes, sizeof bytes, 0, reinterpret_cast<sockaddr *>(&peer), &len);
        if (n < 0 && (errno == EINTR || errno == EAGAIN))
            continue;
        if (n < 0)
            throw runtime_error("Cannot receive LAN reply.");
        if (n != 288 || peer.sin_port != dest.sin_port || seen.count(peer.sin_addr.s_addr) ||
            (!target.empty() && peer.sin_addr.s_addr != dest.sin_addr.s_addr))
            continue;
        char address[INET_ADDRSTRLEN];
        if (!inet_ntop(AF_INET, &peer.sin_addr, address, sizeof address))
            continue;
        int ping = int(duration_cast<milliseconds>(steady_clock::now() - start).count());
        auto session = parse(string(bytes, 288), address, ping);
        if (!session)
            continue;
        seen.insert(peer.sin_addr.s_addr);
        found.push_back(*session);
        if (!target.empty())
            break;
    }
    return found;
}
} // namespace ob::retail
