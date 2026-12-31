#pragma once
#include <map>
#include <set>
#include "install.hpp"
#include "vulkan.hpp"

namespace mods {
struct Item {
    wstring name;
    bool enabled;
    bool embedded = false;
};
using List = vector<Item>;
inline bool useVulkan(const List &list) {
    return std::any_of(list.begin(), list.end(),
                       [](auto &m) { return m.name == vulkan::title && m.enabled; });
}
inline wstring lower(wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), ::towlower);
    return s;
}
inline void ordinary(const path &file) {
    auto a = GetFileAttributesW(file.c_str());
    check(a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_REPARSE_POINT),
          L"Links are not supported in mod folders. Check " + file.filename().wstring());
}
inline path folder(const path &game) { return game / L"BHDMods" / L"Mods"; }
inline void make(const path &dir) {
    fs::create_directory(dir);
    ordinary(dir);
}
inline List catalog(const path &game) {
    List out = {{L"Campaign Co-op", true}};
    out.push_back({vulkan::title, vulkan::available()});
    auto builtins = out.size();
    for (auto &data : bundled)
        if (out.back().name != data.mod)
            out.push_back({data.mod, false, true});
    auto home = game / L"BHDMods";
    if (!fs::exists(home))
        return out;
    ordinary(home);
    if (fs::is_directory(folder(game))) {
        ordinary(folder(game));
        for (auto &entry : fs::directory_iterator(folder(game))) {
            if (!entry.is_directory())
                continue;
            ordinary(entry.path());
            if (!fs::is_directory(entry.path() / L"Files"))
                continue;
            auto name = entry.path().filename().wstring();
            check(lower(name) != L"campaign co-op",
                  L"Campaign Co-op is reserved. Rename that mod.");
            check(lower(name) != lower(vulkan::title), L"Vulkan Renderer is reserved. Rename that mod.");

            // An existing local copy takes priority over a bundled mod of the same name.
            auto prior = std::find_if(out.begin(), out.end(),
                                      [&](auto &item) { return lower(item.name) == lower(name); });
            if (prior == out.end())
                out.push_back({name, false});
            else
                *prior = {name, false};
        }
    }
    std::sort(out.begin() + builtins, out.end(), [](auto &a, auto &b) { return a.name < b.name; });
    if (fs::exists(home / L"enabled.txt")) {
        string saved = readFile(home / L"enabled.txt");
        for (auto &item : out)
            item.enabled = saved.find("\n" + path(item.name).u8string() + "\n") != string::npos;
        for (auto &item : out) if (item.name == vulkan::title && !vulkan::available()) item.enabled = false;
    }
    return out;
}
inline void save(const path &game, const List &mods) {
    auto home = game / L"BHDMods";
    make(home);
    string enabled = "BHD Mods 1\n";
    for (auto &item : mods)
        if (item.enabled)
            enabled += path(item.name).u8string() + "\n";
    auto temp = home / L"enabled.new";
    check(!fs::exists(temp), L"Check BHDMods for an unfinished enabled.new file.");
    writeFile(temp, enabled);
    if (!MoveFileExW(temp.c_str(), (home / L"enabled.txt").c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        fs::remove(temp);
        throw wstring(L"Cannot save the enabled mods.");
    }
}
struct Source {
    path file;
    int resource;
};
using Overlay = std::map<wstring, Source>;
inline Overlay plan(const path &game, const List &list) {
    Overlay files;
    static const std::set<wstring> extensions = {
        L".pff", L".sbf",   L".bms", L".mis", L".wac", L".bin", L".ain", L".dbf", L".lwf",
        L".pcx", L".til",   L".end", L".tga", L".dds", L".bmp", L".wav", L".3di", L".def",
        L".txt", L".scrpt", L".adm", L".trn", L".raw", L".pal", L".env"};
    for (size_t i = 1; i < list.size(); i++) {
        if (!list[i].enabled || list[i].name == vulkan::title)
            continue;
        auto dir = folder(game) / list[i].name / L"Files";
        auto count = files.size();
        auto add = [&](const path &file, int resource) {
            auto name = lower(file.filename().wstring());
            check(extensions.count(lower(file.extension().wstring())) &&
                      name.find(L':') == wstring::npos,
                  L"Unsupported mod file: " + name);
            check(!list[0].enabled || (name.find(L"ccbh") != 0 && name.find(L"ccts") != 0),
                  L"Campaign Co-op already uses " + name);
            check(!useVulkan(list) || name != lower(vulkan::license),
                  L"Vulkan Renderer already supplies " + name);
            if (files.count(name))
                throw wstring(L"Both " +
                              files.at(name).file.parent_path().parent_path().filename().wstring() +
                              L" and " + list[i].name + L" supply " + name + L". Disable one.");
            files.emplace(name, Source{file, resource});
        };
        if (list[i].embedded) {
            for (auto &data : bundled)
                if (list[i].name == data.mod)
                    add(dir / data.file, data.id);
        } else {
            ordinary(folder(game));
            ordinary(dir.parent_path());
            ordinary(dir);
            for (auto &entry : fs::directory_iterator(dir)) {
                ordinary(entry.path());
                check(entry.is_regular_file(), L"Only loose files are supported.");
                add(entry.path(), 0);
            }
        }
        check(files.size() > count, list[i].name + L" has no files.");
    }
    return files;
}

inline void sessionCopy(const path &source, const path &dest) {
    fs::copy_file(source, dest);
    // Windows refuses to delete a read-only DLL when the session ends.
    DWORD attrs = GetFileAttributesW(dest.c_str());
    check(attrs != INVALID_FILE_ATTRIBUTES, L"Cannot inspect " + dest.wstring());
    if (attrs & FILE_ATTRIBUTE_READONLY) {
        attrs &= ~FILE_ATTRIBUTE_READONLY;
        check(SetFileAttributesW(dest.c_str(), attrs ? attrs : FILE_ATTRIBUTE_NORMAL),
              L"Cannot clear read-only flag on " + dest.wstring());
    }
}

// Only a fresh, launcher-owned working directory receives mod data.
// Keep the original and installed LAN folders separate from loose overrides.
template <class Run, class Report>
void play(const path &game, const List &list, int role, Run run, Report report) {
    bool coop = list.at(0).enabled;
    auto base = coop ? game / L"CampaignCoop/LAN" : game;
    auto overrides = plan(game, list);
    if (coop)
        prepare(base, role);
    bool vk = useVulkan(list);
    if (vk)
        check(fs::space(game).available >= 3000ull * 1024 * 1024,
              L"Allow 3 GB of free space for the selected mods.");
    if (overrides.empty() && !vk) {
        run(base);
        return;
    }
    auto home = game / L"BHDMods";
    make(home);
    auto profile = home / (coop ? L"CoopProfile" : L"GameProfile");
    make(profile);
    auto temp = home / (L"Run-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                        std::to_wstring(GetTickCount64()));
    check(fs::create_directory(temp), L"Cannot create a mod session folder.");
    bool launched = false;
    try {
        report(58, L"Preparing a separate game folder for the selected mods");
        for (auto &file : fs::directory_iterator(base)) {
            auto name = lower(file.path().filename().wstring());
            if (vk && (name == L"d3d8.dll" || name == L"d3d9.dll" || name == L"bhdrender64.dll"))
                continue;
            if (!file.is_regular_file() || overrides.count(name))
                continue;
            bool user = name == L"dfv.cfg" || lower(file.path().extension().wstring()) == L".sav";
            if (!includeFile(file.path()) && name != L"dfbhd.exe" && !user &&
                !(coop && (name.find(L"ccbh") == 0 || name.find(L"ccts") == 0)))
                continue;
            auto src = user && fs::is_regular_file(profile / name) ? profile / name : file.path();
            sessionCopy(src, temp / file.path().filename());
        }
        // A new campaign save may exist only in the isolated profile.
        for (auto &file : fs::directory_iterator(profile)) {
            auto name = lower(file.path().filename().wstring());
            if (file.is_regular_file() && lower(file.path().extension().wstring()) == L".sav" &&
                !fs::exists(temp / name)) {
                ordinary(file.path());
                sessionCopy(file.path(), temp / name);
            }
        }
        for (auto &[name, src] : overrides)
            if (src.resource)
                unpack(temp / src.file.filename(), src.resource);
            else
                sessionCopy(src.file, temp / src.file.filename());
        if (vk) {
            report(59, L"Preparing Vulkan Renderer");
            vulkan::install(temp);
        }
        if (coop && role == 1)
            writeFile(temp / L"dfv.cfg", settings(readFile(temp / L"dfv.cfg"), false));
        launched = true;
        run(temp);
        for (auto &file : fs::directory_iterator(temp)) {
            auto name = lower(file.path().filename().wstring());
            if ((name == L"dfv.cfg" || lower(file.path().extension().wstring()) == L".sav") &&
                file.is_regular_file()) {
                ordinary(file.path());
                if (fs::exists(profile / name))
                    ordinary(profile / name);
                auto pending = profile / (name + L".new");
                check(CopyFileW(file.path().c_str(), pending.c_str(), TRUE),
                      L"Could not stage your profile. Check " + pending.wstring());
                if (!MoveFileExW(pending.c_str(), (profile / name).c_str(),
                                 MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                    DeleteFileW(pending.c_str());
                    throw wstring(L"Could not update " + name);
                }
            }
        }
        // Wine can retain an image mapping or a working directory handle
        // briefly after the process signals exit. Profiles are committed above.
        for (unsigned attempt = 0; ; ++attempt) {
            std::error_code ec;
            fs::remove_all(temp, ec);
            if (!ec)
                break;
            const auto code = ec.value();
            if (attempt == 10 || (code != ERROR_SHARING_VIOLATION && code != ERROR_ACCESS_DENIED &&
                                  code != ERROR_DIR_NOT_EMPTY && code != ERROR_LOCK_VIOLATION &&
                                  ec != std::errc::permission_denied && ec != std::errc::device_or_resource_busy &&
                                  ec != std::errc::directory_not_empty))
                throw fs::filesystem_error("remove mod session", temp, ec);
            Sleep(50 * (attempt + 1));
        }
    } catch (...) {
        if (!launched) {
            std::error_code ec;
            fs::remove_all(temp, ec);
        }
        throw;
    }
}
} // namespace mods
