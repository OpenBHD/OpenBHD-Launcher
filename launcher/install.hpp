#pragma once
#include <windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using fs::path;
using std::string;
using std::vector;
using std::wstring;
struct Start {
    unsigned short id;
    int x, y;
};
struct Asset {
    const char *archive, *name;
    unsigned offset, size;
    const char *sourceHash, *resultHash;
    unsigned marker;
    vector<Start> starts;
    vector<unsigned> triggers;
};
#include "recipe.h"
#include "bundle.h"

static void check(bool ok, const wstring &message) {
    if (!ok)
        throw message;
}

static string readFile(const path &file, unsigned offset = 0, unsigned size = 0) {
    std::ifstream in(file, std::ios::binary);
    check(bool(in), L"Cannot open " + file.filename().wstring() + L". Check the game folder.");
    if (!size) {
        auto len = fs::file_size(file);
        check(len > 0 && len < 64000000, L"Unexpected file size for " + file.filename().wstring());
        size = unsigned(len);
    }
    string data(size, 0);
    in.seekg(offset);
    in.read(data.data(), size);
    check(bool(in), L"Could not read " + file.filename().wstring());
    return data;
}

static void writeFile(const path &file, const string &data) {
    std::ofstream out(file, std::ios::binary);
    out.write(data.data(), data.size());
    out.close();
    check(bool(out),
          L"Could not write " + file.filename().wstring() + L". Check permissions and space.");
}

static void hashCheck(const string &data, const char *expected, const wstring &message) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    check(BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0,
          L"Windows SHA-256 is unavailable.");
    BYTE hash[32];
    auto status =
        BCryptHash(alg, nullptr, 0, (PUCHAR)data.data(), ULONG(data.size()), hash, sizeof hash);
    BCryptCloseAlgorithmProvider(alg, 0);
    char hex[65]{};
    check(status == 0, L"File check failed.");
    for (int i = 0; i < 32; ++i)
        sprintf(hex + 2 * i, "%02x", hash[i]);
    check(strcmp(hex, expected) == 0, message);
}

static string convertAsset(const path &game, const Asset &a) {
    string data = readFile(game / a.archive, a.offset, a.size);
    wstring name = path(a.name).wstring();
    hashCheck(data, a.sourceHash,
              L"Different game data for " + name + L". Use the supported Team Sabre installation.");
    if (a.marker) {
        string code = string(a.name).substr(2, 4);
        code[0] = char(toupper(code[0]));
        code[1] = char(toupper(code[1]));
        string title = code + " " + string(data.substr(4, 32).c_str());
        title.resize(31, 0);
        title.push_back(0);
        data.replace(4, 32, title);
        data[139] = 1;
        for (unsigned pos : a.triggers) {
            int group[3] = {1, 10, 1};
            memcpy(&data.at(pos + 4), group, sizeof group);
        }
        unsigned count;
        memcpy(&count, &data[172], 4);
        count += unsigned(a.starts.size());
        memcpy(&data[172], &count, 4);
        string extra;
        for (auto start : a.starts) {
            string copy = data.substr(a.marker, 176);
            memcpy(&copy[8], &start.id, 2);
            memcpy(&copy[16], &start.x, 4);
            memcpy(&copy[20], &start.y, 4);
            extra += copy;
        }
        data.insert(a.marker + 176, extra);
    } else if (name == L"ccbh01.wac") {
        data += convoy;
    }
    hashCheck(data, a.resultHash, L"Conversion failed for " + name);
    return data;
}

static string settings(string cfg, bool fresh) {
    vector<std::pair<string, string>> values = {
        {"mp_service", "2"}, {"mp_gametype", "2"}, {"replay", "1"}};
    if (fresh)
        values.insert(values.end(),
                      {{"maxplayers", "4"},
                       {"startdelay", "3"},
                       {"time_limit", "90"},
                       {"game_name", "\"Campaign Co-op\""},
                       {"servermsg", "\"Blue team | Stay together at vehicles and objectives\""}});
    for (auto &[key, value] : values) {
        int found = 0;
        for (size_t i = 0; i < cfg.size();) {
            if (!cfg.compare(i, key.size(), key)) {
                auto equals = cfg.find_first_not_of(" \t", i + key.size());
                if (equals != string::npos && cfg[equals] == '=') {
                    auto start = cfg.find_first_not_of(" \t", equals + 1);
                    check(start != string::npos, L"Incomplete dfv.cfg.");
                    cfg.replace(start, cfg.find_first_of("\r\n", start) - start, value);
                    found++;
                }
            }
            auto end = cfg.find('\n', i);
            if (end == string::npos)
                break;
            i = end + 1;
        }
        check(found == 1, L"Unexpected dfv.cfg. Start the original game once, then close it.");
    }
    return cfg;
}

static bool includeFile(const path &file) {
    auto name = file.filename().wstring();
    std::transform(name.begin(), name.end(), name.begin(), ::towlower);
    auto ext = path(name).extension();
    if (ext == L".pff" || ext == L".dll" || ext == L".sbf")
        return true;
    for (auto item : {L"assets.cd", L"dfbhd.cmd", L"version.txt", L"startup.htm", L"startup.png",
                      L"ibrowse.cfg", L"earlyerr.txt"})
        if (name == item)
            return true;
    return false;
}

static void unpack(const path &dest, int id) {
    auto res = FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA);
    check(res != nullptr, L"Missing bundled files.");
    auto p = LockResource(LoadResource(nullptr, res));
    check(p != nullptr, L"Could not load bundled files.");
    writeFile(dest, string(static_cast<const char *>(p), SizeofResource(nullptr, res)));
}

static bool currentCampaign(const path &root) {
    std::ifstream file(root / L"revision.txt");
    string revision;
    return bool(file >> revision) && revision == campaignRevision;
}

static void activate(const path &stage, const path &target, bool upgrade) {
    if (!upgrade) {
        fs::rename(stage, target);
        return;
    }
    auto backup = target;
    backup += L".backup-" + std::to_wstring(GetTickCount64());
    fs::rename(target, backup);
    try {
        fs::rename(stage, target);
    } catch (...) {
        std::error_code error;
        fs::rename(backup, target, error);
        check(!error, L"Restore your previous installation from " + backup.wstring());
        throw;
    }
}

template <class Progress>
void installGame(const path &game, const path &self, Progress progress, bool upgrade = false) {
    auto target = game / L"CampaignCoop";
    check(upgrade == fs::exists(target), L"CampaignCoop changed. Refresh and try again.");
    auto previous = target / L"LAN";
    if (upgrade) {
        for (auto &dir : {target, previous})
            check(!(GetFileAttributesW(dir.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT),
                  L"Cannot update a linked campaign folder.");
        check(fs::is_regular_file(previous / L"dfbhd.exe"), L"Missing co-op installation.");
    }
    progress(4, L"Checking Team Sabre 1.4.0.20");
    string exe = readFile(game / L"dfbhd.exe");
    hashCheck(exe, original, L"Unsupported dfbhd.exe. Select the original Team Sabre 1.4.0.20 folder.");
    patchExe(exe);
    hashCheck(exe, converted, L"Co-op executable check failed.");
    string cfg = settings(readFile((upgrade ? previous : game) / L"dfv.cfg"), !upgrade);
    vector<path> files;
    uintmax_t required = 100 * 1024 * 1024;
    for (const auto &entry : fs::directory_iterator(game)) {
        if (includeFile(entry.path()) && entry.is_regular_file()) {
            files.push_back(entry.path());
            required += entry.file_size();
        }
    }
    check(fs::space(game).available >= required,
          L"Free at least 2 GB on the game drive and try again.");
    path stage = game / (L".coop-install-" + std::to_wstring(GetCurrentProcessId()));
    check(fs::create_directory(stage), L"Cannot create the setup folder. Check write permissions.");
    try {
        auto lan = stage / L"LAN";
        fs::create_directory(lan);
        int n = 0;
        for (auto &a : assets) {
            writeFile(lan / a.name, convertAsset(game, a));
            if (++n % 12 == 0)
                progress(6 + 29 * n / std::size(assets), L"Building co-op missions");
        }
        n = 0;
        for (auto &file : files) {
            progress(35 + 60 * n++ / files.size(), L"Copying " + file.filename().wstring());
            fs::copy_file(file, lan / file.filename());
        }
        writeFile(lan / L"dfv.cfg", cfg);
        writeFile(lan / L"dfbhd.exe", exe);
        fs::create_directory(stage / L"spectator");
        unpack(stage / L"spectator/Spectator.html", 101);
        unpack(stage / L"spectator/spectator.js", 102);
        fs::copy_file(self, stage / L"BHDMods.exe");
        writeFile(stage / L"revision.txt", campaignRevision);
        if (upgrade)
            for (auto &entry : fs::directory_iterator(previous))
                if (!_wcsicmp(entry.path().extension().c_str(), L".sav") && entry.is_regular_file() &&
                    !(GetFileAttributesW(entry.path().c_str()) & FILE_ATTRIBUTE_REPARSE_POINT))
                    fs::copy_file(entry.path(), lan / entry.path().filename());
        activate(stage, target, upgrade);
    } catch (...) {
        std::error_code ec;
        fs::remove_all(stage, ec);
        throw;
    }
}

static void prepare(const path &lan, int role) {
    hashCheck(readFile(lan / L"dfbhd.exe"), converted,
              L"Unexpected LAN executable. Back up CampaignCoop and reinstall.");
    vector<std::pair<path, path>> moves;
    auto store = lan / L"HostScripts";
    for (auto &a : assets) {
        path active = lan / a.name, file = active;
        if (active.extension() == L".wac") {
            auto parked = store / a.name;
            check(fs::exists(active) != fs::exists(parked),
                  L"Missing or duplicate script " + active.filename().wstring());
            if (fs::exists(parked))
                file = parked;
            path dest = role == 1 ? active : parked;
            if (role && file != dest)
                moves.emplace_back(file, dest);
        }
        hashCheck(readFile(file), a.resultHash, L"Changed map file " + file.filename().wstring());
    }
    if (!role)
        return;
    fs::create_directories(store);
    path cfg = lan / L"dfv.cfg";
    auto old = readFile(cfg);
    auto next = role == 1 ? settings(old, false) : old;
    size_t done = 0;
    try {
        for (auto &[src, dst] : moves) {
            fs::rename(src, dst);
            done++;
        }
        if (old != next) {
            path temp = lan / L"dfv.cfg.coop-new";
            check(!fs::exists(temp), L"Found a pending dfv.cfg.coop-new. Check the LAN folder.");
            writeFile(temp, next);
            check(MoveFileExW(temp.c_str(), cfg.c_str(),
                              MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH),
                  L"Could not update dfv.cfg. Close the game and try again.");
        }
    } catch (...) {
        while (done) {
            auto &[src, dst] = moves[--done];
            std::error_code ec;
            fs::rename(dst, src, ec);
        }
        throw;
    }
}
