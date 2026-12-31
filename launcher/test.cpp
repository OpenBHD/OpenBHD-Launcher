#include "sessions.hpp"
#include "mods.hpp"
#include <cassert>
#include <iostream>

template <typename F> void rejects(F action) {
    try {
        action();
    } catch (const wstring &) {
        return;
    }
    throw std::logic_error("Invalid package accepted");
}

void packets() {
    unsigned char data[288]{};
    data[4] = 17;
    data[5] = 16;
    data[6] = 29;
    data[7] = 1;
    data[268] = 2;
    data[36] = 4;
    data[40] = 1;
    memcpy(data + 44, "Campaign Co-op", 14);
    auto parse = [&](int bytes = 288) { return sessions::parse(data, bytes, L"127.0.0.1", 42); };
    for (int len = 0; len < 288; len++)
        assert(!parse(len));
    auto s = parse();
    assert(s && s->players == 1 && s->limit == 4 && s->name == L"Campaign Co-op" && !s->full());
    data[40] = 4;
    assert(parse()->full());
    data[40] = 5;
    assert(!parse());
    data[40] = 2;
    data[268] = 4;
    assert(!parse());
    data[268] = 2;
    data[44] = 0;
    assert(!parse());
}
void renderer(const path &game) {
    auto modes = vulkan::modes({3440, 1440});
    assert(vulkan::mode(modes, "desktop").size.width == 3440);
    assert(vulkan::mode(modes, "1920x1080").size.width == 1920);
    assert(vulkan::mode(modes, "3840x2160").key == "desktop");
    assert(vulkan::mode(modes, "game").size.width == 0);
    assert(vulkan::modes({0, 0}).front().key == "game");
    assert(vulkan::modes({1080, 1920}).front().key == "game");
    assert(vulkan::modes({3840, 2160}).front().size.height == 2160);
    assert(SetEnvironmentVariableW(L"BHD_WIDTH", L"bad"));
    auto wide = vulkan::environment({3440, 1440});
    int dimensions = 0;
    for (auto p = wide.data(); *p; p += wcslen(p) + 1)
        dimensions += !wcscmp(p, L"BHD_WIDTH=3440") || !wcscmp(p, L"BHD_HEIGHT=1440");
    assert(dimensions == 2);
    assert(vulkan::overrides(L"") == L"d3d8,d3d9=n");
    assert(vulkan::overrides(L"mscoree,mshtml=;D3D8,dsound,d3d9.dll=b,n;dxgi=n") ==
           L"d3d8,d3d9=n;mscoree,mshtml=;dsound=b,n;dxgi=n");
    auto env = vulkan::environment();
    assert(env.size() > 1 && !env.back() && !env[env.size()-2]);
    int config = 0, native = 0;
    for (auto p = env.data(); *p; p += wcslen(p) + 1) {
        config += !wcscmp(p, L"DXVK_CONFIG_FILE=dxvk.conf");
        native += wstring(p).find(L"WINEDLLOVERRIDES=d3d8,d3d9=n") == 0;
        assert(_wcsnicmp(p, L"DXVK_HUD=", 9));
        assert(_wcsnicmp(p, L"BHD_WIDTH=", 10) && _wcsnicmp(p, L"BHD_HEIGHT=", 11));
    }
    assert(config == 1 && native == 1);

    fs::create_directory(game);
    assert(mods::useVulkan(mods::catalog(game)));
    writeFile(game / L"D3D8.DLL", "existing wrapper");
    writeFile(game / L"d3d9.dll", "existing runtime");
    auto reserved = mods::folder(game) / L"vulkan renderer";
    fs::create_directories(reserved / L"Files");
    rejects([&] { mods::catalog(game); });
    fs::remove_all(reserved);
    auto items = mods::catalog(game);
    assert(items.at(1).name == vulkan::title && mods::useVulkan(items));
    items[1].enabled = false;
    mods::save(game, items);
    assert(!mods::useVulkan(mods::catalog(game)));
    items[1].enabled = true;
    for (bool coop : {false, true})
        {
            items[0].enabled = coop;
            mods::save(game, items);
            auto restored = mods::catalog(game);
            assert(mods::useVulkan(restored) && restored[0].enabled == coop);
            assert(mods::plan(game, restored).empty());
        }
    items[0].enabled = false;
    auto report = [](int, const wstring &) {};
    path work;
    mods::play(game, items, 1, [&](path p) {
        work = p;
        assert(p != game && readFile(p / L"d3d8.dll").substr(0, 2) == "MZ");
        assert(readFile(p / L"d3d9.dll").substr(0, 2) == "MZ");
        assert(!readFile(p / vulkan::license).empty());
        assert(readFile(p / L"BHDRender64.exe").substr(0, 2) == "MZ");
        assert(readFile(p / L"BHDRender64.dll").substr(0, 2) == "MZ");
        assert(readFile(p / L"dxvk.conf").find("samplerAnisotropy = 16") != string::npos);
        assert(!fs::exists(p / L"bopt.dll"));
    }, report);
    assert(!fs::exists(work) && !fs::exists(game / L"dxvk.conf"));
    assert(readFile(game / L"D3D8.DLL") == "existing wrapper");
    assert(readFile(game / L"d3d9.dll") == "existing runtime");
    items[1].enabled = false;
    mods::play(game, items, 1, [&](path p) { assert(p == game); }, report);
}
void packages(const path &game) {
    auto root = mods::folder(game);
    auto first = root / L"Briefings" / L"Files", second = root / L"Terrain" / L"Files";
    fs::create_directories(first);
    fs::create_directories(second);
    writeFile(game / L"dfv.cfg", "local settings");
    auto readonlyDll = game / L"readonly.dll";
    writeFile(readonlyDll, "runtime");
    assert(SetFileAttributesW(readonlyDll.c_str(), FILE_ATTRIBUTE_READONLY));
    writeFile(game / L"base.pff", "original");
    writeFile(first / L"test.txt", "briefing");
    writeFile(second / L"TEST.txt", "collision");
    auto items = mods::catalog(game);
    items.erase(items.begin() + 1, items.begin() + 2);
    assert(items.size() == 4 && items[2].embedded && !items[2].enabled);
    items[0].enabled = false;
    items[2].enabled = true;
    mods::play(
        game, items, 1, [](path dir) {
            assert(readFile(dir / L"briefing.txt") == "embedded");
            assert(!(GetFileAttributesW((dir / L"readonly.dll").c_str()) & FILE_ATTRIBUTE_READONLY));
        },
        [](int, wstring) {});
    items.erase(items.begin() + 2);
    items[0].enabled = true;
    assert(items.size() == 3 && items[0].enabled && !items[1].enabled && !items[2].enabled);
    items[1].enabled = items[2].enabled = true;
    rejects([&] { mods::plan(game, items); });
    fs::remove(second / L"TEST.txt");
    writeFile(second / L"bad.exe", "reject");
    rejects([&] { mods::plan(game, items); });
    fs::remove(second / L"bad.exe");
    writeFile(second / L"ccbh01.bms", "reserved");
    rejects([&] { mods::plan(game, items); });
    fs::remove(second / L"ccbh01.bms");
    writeFile(second / L"base.pff", "replacement");
    items[0].enabled = false;
    mods::save(game, items);
    auto restored = mods::catalog(game);
    restored.erase(restored.begin() + 1, restored.begin() + 2);
    assert(!restored[2].enabled);
    restored.erase(restored.begin() + 2);
    assert(!restored[0].enabled && restored[1].enabled && restored[2].enabled);
    auto report = [](int, const wstring &) {};
    path work;
    mods::play(
        game, restored, 1,
        [&](path p) {
            work = p;
            assert(readFile(p / L"base.pff") == "replacement" &&
                   readFile(p / L"test.txt") == "briefing");
            writeFile(p / L"dfv.cfg", "custom settings");
            writeFile(p / L"new.SAV", "checkpoint");
        },
        report);
    assert(!fs::exists(work));
    assert(readFile(game / L"base.pff") == "original" &&
           readFile(game / L"dfv.cfg") == "local settings");
    restored[2].enabled = false;
    mods::play(
        game, restored, 1,
        [](path p) {
            assert(readFile(p / L"new.sav") == "checkpoint");
            assert(readFile(p / L"base.pff") == "original" &&
                   readFile(p / L"dfv.cfg") == "custom settings");
        },
        report);
    assert(GetFileAttributesW(readonlyDll.c_str()) & FILE_ATTRIBUTE_READONLY);
    assert(SetFileAttributesW(readonlyDll.c_str(), FILE_ATTRIBUTE_NORMAL));
    restored[1].enabled = false;
    mods::play(game, restored, 1, [&](path p) { assert(p == game); }, report);
}
int main() {
    auto dir = fs::temp_directory_path() / (L"bhd-check-" + std::to_wstring(GetCurrentProcessId()) +
                                            L"-" + std::to_wstring(GetTickCount64()));
    if (!fs::create_directory(dir))
        return 1;
    try {
        auto target = dir / L"CampaignCoop";
        fs::create_directory(target);
        writeFile(target / L"revision.txt", "old");
        assert(!currentCampaign(target));
        auto stage = dir / L"stage";
        try {
            activate(stage, target, true);
            assert(false);
        } catch (const fs::filesystem_error &) {
            assert(readFile(target / L"revision.txt") == "old");
        }
        fs::create_directory(stage);
        writeFile(stage / L"revision.txt", campaignRevision);
        activate(stage, target, true);
        assert(currentCampaign(target));
        packets();
        renderer(dir / L"renderer");
        packages(dir);
    } catch (const wstring &e) {
        std::wcerr << e;
        return 1;
    } catch (const std::exception &e) {
        std::cerr << e.what();
        return 1;
    }
    fs::remove_all(dir);
    std::cout << "PASS: Vulkan isolation, upgrade rollback, embedded mods, session "
                 "parsing, toggles, conflicts, isolated files and profiles\n";
}
