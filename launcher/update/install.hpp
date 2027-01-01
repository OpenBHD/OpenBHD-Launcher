#pragma once
#include "github.hpp"
#include <charconv>
#include <sstream>

#ifndef OPENBHD_VERSION
#define OPENBHD_VERSION "v0.1.0"
#endif
namespace updates {
enum Product { Launcher, Engine, Server, MissionEditor };
struct Package {
    const char *label, *repo, *root, *workflow, *program, *companion;
    string asset() const {
#ifdef _WIN32
        return string(root) + "-Windows-x64.zip";
#else
        return string(root) + "-Linux-x64.zip";
#endif
    }
};
inline constexpr Package packages[] = {
#ifdef _WIN32
    {"Launcher", "OpenBHD/OpenBHD-Launcher", "OpenBHD-Launcher", "nightly.yml", "OpenBHD.exe",
     "Borderless.exe"},
    {"Game", "OpenBHD/OpenBHD", "OpenBHD", "build.yml", "dist/native/BHD64.exe",
     "dist/native/SDL3.dll"},
    {"Dedicated server", "OpenBHD/OpenBHD-Server", "OpenBHD-Server", "nightly.yml",
     "dist/openbhd-host.exe", "server.py"},
    {"Mission editor", "OpenBHD/OpenBHD-Editor", "OpenBHD-Editor", "build.yml",
     "dist/OpenBHD-Editor.exe", "dist/SDL3.dll"},
#else
    {"Launcher", "OpenBHD/OpenBHD-Launcher", "OpenBHD-Launcher", "nightly.yml", "OpenBHD", "menu.png"},
    {"Game", "OpenBHD/OpenBHD", "OpenBHD", "build.yml", "dist/native/BHD64",
     "dist/native/finishes.bin"},
    {"Dedicated server", "OpenBHD/OpenBHD-Server", "OpenBHD-Server", "nightly.yml", "dist/openbhd-host",
     "server.py"},
    {"Mission editor", "OpenBHD/OpenBHD-Editor", "OpenBHD-Editor", "build.yml",
     "dist/OpenBHD-Editor", "LICENSE"},
#endif
};

inline uint64_t number(const string &s) {
    uint64_t n = 0;
    auto end = s.data() + s.size();
    auto parsed = std::from_chars(s.data(), end, n);
    insist(!s.empty() && (s.size() == 1 || s.front() != '0') && parsed.ec == std::errc{} &&
               parsed.ptr == end,
           "Invalid release version or metadata.");
    return n;
}
using Version = std::array<uint64_t, 3>;
inline Version version(const string &s) {
    insist(s.size() >= 6 && s.size() < 32 && s.front() == 'v', "Expected a stable vX.Y.Z release.");
    size_t begin = 1;
    Version parts{};
    for (unsigned i = 0; i < 3; ++i) {
        auto end = s.find('.', begin);
        insist((end == string::npos) == (i == 2), "Invalid release version.");
        parts[i] = number(s.substr(begin, end - begin));
        begin = end + 1;
    }
    return parts;
}
struct Installed {
    path location;
    string tag;
    uint64_t revision = 0;
};
inline void checkDirectory(const path &dir, bool create) {
    insist(dir.is_absolute() && dir.lexically_normal() == dir && dir.has_filename(),
           "Expected an absolute user data directory.");
    auto current = dir.root_path();
    for (const auto &part : dir.relative_path()) {
        current /= part;
        if (create && fs::create_directory(current)) {
#ifndef _WIN32
            insist(chmod(current.c_str(), 0700) == 0, "Cannot protect update folder.");
#endif
        }
        ordinary(current, true);
#ifndef _WIN32
        struct stat info{};
        insist(!lstat(current.c_str(), &info) && (info.st_uid == geteuid() || info.st_uid == 0) &&
                   (!(info.st_mode & 0022) || (info.st_mode & S_ISVTX)),
               "Unsafe permissions on release directory.");
#endif
    }
}
inline void validate(const path &dir, Product product) {
    auto pkg = packages[product];
    for (const auto *name : {pkg.program, pkg.companion}) {
        auto file = dir / name;
        checkDirectory(file.parent_path(), false);
        ordinary(file, false);
        insist(fs::file_size(file), "Required release file is empty.");
    }
#ifndef _WIN32
    insist(!access((dir / pkg.program).c_str(), X_OK), "Program is not executable.");
#endif
}
inline Installed installed(Product product, const path &home = base(), bool checkFiles = true) {
    const path dir = home / packages[product].root;
    Installed best;
    if (fs::symlink_status(dir).type() == fs::file_type::not_found)
        return best;
    checkDirectory(dir, false);
    Version highest{};
    for (const auto &item : fs::directory_iterator(dir)) {
        auto name = item.path().filename().string();
        if (name.empty() || name[0] != 'v')
            continue;
        auto pos = name.rfind('_');
        insist(pos != string::npos, "Invalid installed version.");
        auto tag = name.substr(0, pos);
        auto v = version(tag);
        auto revision = number(name.substr(pos + 1));
        ordinary(item.path(), true);
        if (v > highest || (v == highest && revision > best.revision)) {
            best = {item.path(), tag, revision};
            highest = v;
        }
    }
    if (checkFiles && !best.location.empty())
        validate(best.location, product);
    return best;
}
inline path launcher() {
    auto current = installed(Launcher);
    if (current.location.empty() || version(current.tag) < version(OPENBHD_VERSION))
        return {};
    return current.location / packages[Launcher].program;
}
struct Stage {
    path dir;
    explicit Stage(const path &root) {
        auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
        // checkDirectory has already rejected redirects, including Windows junctions.
        // Wine does not reliably compare directory handles with fs::equivalent.
#ifdef _WIN32
        const auto &parent = root;
#else
        const auto parent = fs::canonical(root);
        insist(parent == root.lexically_normal(), "Update directory changed.");
#endif
        dir = parent / (".stage-" + std::to_string(tick));
#ifdef _WIN32
        insist(fs::create_directory(dir), "Cannot create update staging area.");
#else
        insist(::mkdir(dir.c_str(), 0700) == 0, "Cannot create private update staging area.");
#endif
    }
    Stage(const Stage &) = delete;
    ~Stage() {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
};
struct Release {
    string tag, id;
    uint64_t size = 0;
};
inline Release metadata(const string &text, const string &asset) {
    std::istringstream input(text);
    Release result;
    std::getline(input, result.tag);
    insist(!result.tag.empty(), "No immutable stable release available.");
    version(result.tag);
    string row;
    while (std::getline(input, row)) {
        if (row.rfind(asset + "\t", 0) != 0)
            continue;
        auto pos = row.find('\t', asset.size() + 1);
        insist(pos != string::npos && result.id.empty(), "Invalid asset listing.");
        result.id = row.substr(asset.size() + 1, pos - asset.size() - 1);
        result.size = number(row.substr(pos + 1));
    }
    insist(!result.id.empty() && number(result.id) > 0 && result.size && result.size <= limit,
           "No matching x64 ZIP in this release.");
    return result;
}
template <class Client>
string install(Product product, bool reinstall, const path &home, const path &game, Client &&github) {
    const auto pkg = packages[product];
    const auto root = home / pkg.root;
    for (auto p = root; p.has_filename(); p = p.parent_path())
        insist(!fs::is_regular_file(p / "dfbhd.exe"), "Choose a user data location outside the game.");
    if (!game.empty() && fs::is_directory(game)) {
        auto relative = fs::weakly_canonical(root).lexically_relative(fs::canonical(game));
        if (!relative.empty())
            insist(*relative.begin() == "..", "Update directory must be outside the original game.");
    }
    checkDirectory(root, true);
    Stage staging(root);
    const auto &work = staging.dir;
    string repo = pkg.repo, endpoint = "repos/" + repo, asset = pkg.asset();
    auto response = github(work,
                           {"api", endpoint + "/releases/latest", "--jq",
                            "select(.immutable == true and .draft == false and .prerelease == false) | "
                            ".tag_name, (.assets[] | [.name,.id,.size] | @tsv)"},
                           "No stable release found. Check gh auth login and network.");
    auto release = metadata(response, asset);
    auto next = version(release.tag);
    auto old = installed(product, home, !reinstall);
    insist(next >= version(product == Launcher ? OPENBHD_VERSION : "v0.1.0") &&
               (old.tag.empty() || next >= version(old.tag)),
           "Refusing to install an older version.");
    if (!reinstall &&
        (old.tag == release.tag || (product == Launcher && release.tag == OPENBHD_VERSION)))
        return string(pkg.label) + " " + release.tag + " is up to date.";
    auto commit = github(work, {"api", endpoint + "/commits/" + release.tag, "--jq", ".sha"},
                         "Cannot confirm the release commit.");
    if (!commit.empty() && commit.back() == '\n')
        commit.pop_back();
    insist(commit.size() == 40 && commit.find_first_not_of("abcdef0123456789") == string::npos,
           "Invalid release commit.");
    insist(fs::space(root).available > release.size * 2 + 16 * 1024 * 1024, "Insufficient free space.");
    github(work,
           {"release", "download", release.tag, "--repo", repo, "--pattern", asset, "--output", asset},
           "Release download failed.");
    auto archive = work / asset;
    ordinary(archive, false);
    insist(fs::file_size(archive) == release.size, "Incomplete release download.");
    github(work, {"release", "verify-asset", release.tag, asset, "--repo", repo},
           "Release signature failed. Check your version of GitHub CLI.");
    github(work,
           {"attestation", "verify", asset, "--repo", repo, "--hostname", "github.com",
            "--signer-workflow", repo + "/.github/workflows/" + pkg.workflow, "--source-ref",
            "refs/tags/" + release.tag, "--source-digest", commit, "--deny-self-hosted-runners"},
           "Build provenance could not be verified.");
    auto stage = work / "payload";
    insist(fs::create_directory(stage), "Cannot stage the verified release.");
    Archive(archive).extract(stage, pkg.root);
    validate(stage, product);
    auto latest = installed(product, home, !reinstall);
    insist(latest.location == old.location, "Another update completed. Try again.");
    auto rev = old.tag == release.tag ? old.revision + 1 : 1;
    insist(rev > 0, "Invalid update revision.");
    auto destination = root / (release.tag + "_" + std::to_string(rev));
    insist(!fs::exists(destination), "Target version already exists.");
    fs::rename(stage, destination);
    return string(pkg.label) + " " + release.tag +
           (product == Launcher ? " installed. Restart the launcher." : " installed.");
}
inline string update(Product product, bool reinstall, const path &game) {
    try {
#ifndef _WIN32
        insist(!fs::exists("/.flatpak-info"),
               "Use Flatpak to update this launcher. Install companions outside the sandbox.");
#endif
        return install(product, reinstall, base(), game, GitHub{});
    } catch (const fs::filesystem_error &) {
        throw std::runtime_error("Cannot access update files. Check permissions and free space.");
    }
}
} // namespace updates
