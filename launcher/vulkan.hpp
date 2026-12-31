#pragma once
#include "install.hpp"
#include <memory>

namespace vulkan {
inline bool available() { return FindResourceW(nullptr, MAKEINTRESOURCEW(105), RT_RCDATA) != nullptr; }
constexpr wchar_t title[] = L"Vulkan Renderer";
constexpr wchar_t license[] = L"DXVK-LICENSE.txt";

struct Size {
    int width = 0, height = 0;
    bool valid() const {
        return width >= 1024 && height >= 720 && width <= 5120 && height <= 2160 &&
               width >= height && width <= height * 4;
    }
    string key() const { return std::to_string(width) + "x" + std::to_string(height); }
    wstring text() const { return std::to_wstring(width) + L" x " + std::to_wstring(height); }
};
inline Size desktop() { return {GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)}; }
struct Mode {
    string key;
    wstring label;
    Size size;
};
inline vector<Mode> modes(Size display) {
    vector<Mode> out = {{"game", L"Game setting", {}}};
    if (!display.valid())
        return out;
    out.insert(out.begin(), {"desktop", L"Desktop " + display.text(), display});
    constexpr Size presets[] = {{1280, 720}, {1600, 900}, {1920, 1080}, {2560, 1440},
                                {3840, 2160}, {2560, 1080}, {3440, 1440}, {3840, 1600}, {5120, 1440}};
    for (auto size : presets)
        if (size.width <= display.width && size.height <= display.height &&
            (size.width != display.width || size.height != display.height))
            out.push_back({size.key(), size.text(), size});
    return out;
}
inline Mode mode(const vector<Mode> &available, const string &key) {
    for (auto &entry : available)
        if (entry.key == key)
            return entry;
    return available.front();
}

inline void install(const path &session) {
    unpack(session / L"d3d8.dll", 105);
    unpack(session / L"d3d9.dll", 106);
    unpack(session / license, 107);
    unpack(session / L"BHDRender64.exe", 108);
    unpack(session / L"BHDRender64.dll", 109);
    writeFile(session / L"dxvk.conf", "d3d9.samplerAnisotropy = 16\r\n");
}

// Preserve unrelated Wine overrides, even if they share a group with D3D.
inline wstring overrides(const wstring &old) {
    wstring result = L"d3d8,d3d9=n";
    for (size_t i = 0; i < old.size();) {
        auto end = old.find(L';', i);
        auto rule = old.substr(i, end - i);
        i = end == wstring::npos ? old.size() : end + 1;
        auto eq = rule.find(L'=');
        if (eq == wstring::npos)
            continue;
        wstring names;
        for (size_t j = 0; j < eq;) {
            auto stop = std::min(eq, rule.find_first_of(L", \t", j));
            auto name = rule.substr(j, stop - j);
            j = stop + 1;
            if (name.empty() || !_wcsicmp(name.c_str(), L"d3d8") ||
                !_wcsicmp(name.c_str(), L"d3d9") || !_wcsicmp(name.c_str(), L"d3d8.dll") ||
                !_wcsicmp(name.c_str(), L"d3d9.dll"))
                continue;
            if (!names.empty())
                names += L',';
            names += name;
        }
        if (!names.empty())
            result += L";" + names + rule.substr(eq);
    }
    return result;
}

// Build a private Unicode environment for the game. Never mutate the launcher
// or the Wine prefix, including when two installations use different renderers.
inline vector<wchar_t> environment(Size size = {}) {
    std::unique_ptr<wchar_t, decltype(&FreeEnvironmentStringsW)> source(
        GetEnvironmentStringsW(), FreeEnvironmentStringsW);
    check(bool(source), L"Could not read the game environment.");
    vector<wstring> vars;
    wstring wine;
    for (auto p = source.get(); *p; p += wcslen(p) + 1) {
        wstring entry(p);
        auto split = entry.find(L'=', 1); // Keep drive entries such as =C:.
        auto key = entry.substr(0, split);
        if (!_wcsicmp(key.c_str(), L"WINEDLLOVERRIDES"))
            wine = entry.substr(split + 1);
        else if (_wcsicmp(key.c_str(), L"BHD_WIDTH") && _wcsicmp(key.c_str(), L"BHD_HEIGHT") &&
                 _wcsicmp(key.c_str(), L"DXVK_CONFIG_FILE") &&
                 _wcsicmp(key.c_str(), L"DXVK_CONFIG") && _wcsicmp(key.c_str(), L"DXVK_HUD"))
            vars.push_back(entry);
    }
    vars.push_back(L"WINEDLLOVERRIDES=" + overrides(wine));
    vars.push_back(L"DXVK_CONFIG_FILE=dxvk.conf");
    if (size.valid()) {
        vars.push_back(L"BHD_WIDTH=" + std::to_wstring(size.width));
        vars.push_back(L"BHD_HEIGHT=" + std::to_wstring(size.height));
    }
    std::sort(vars.begin(), vars.end(),
              [](auto &a, auto &b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
    vector<wchar_t> block;
    for (auto &entry : vars)
        block.insert(block.end(), entry.c_str(), entry.c_str() + entry.size() + 1);
    block.push_back(0);
    return block;
}
} // namespace vulkan
