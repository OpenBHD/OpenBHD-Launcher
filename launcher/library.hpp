#pragma once
HWND library, servers, manage, reload, rows, sizeButton;
vulkan::Mode resolution;
mods::List choices = {{L"Campaign Co-op", true}};
vector<sessions::Session> hosts;
bool online = false, valid = false, outdated = false;

int selected() { return int(SendMessageW(rows, LB_GETCURSEL, 0, 0)); }
void listRows(int select = 0) {
    SendMessageW(rows, LB_RESETCONTENT, 0, 0);
    int count = online ? int(hosts.size()) : int(choices.size());
    for (int i = 0; i < count; i++)
        SendMessageW(rows, LB_ADDSTRING, 0, i);
    if (count)
        SendMessageW(rows, LB_SETCURSEL, std::clamp(select, 0, count - 1), 0);
    InvalidateRect(rows, nullptr, TRUE);
}
bool showResolution() { return valid && !online && mods::useVulkan(choices); }
void controls() {
    SetWindowTextW(sizeButton, resolution.label.c_str());
    ShowWindow(sizeButton, showResolution() ? SW_SHOWNA : SW_HIDE);
    EnableWindow(sizeButton, !busy);
    bool coop = choices[0].enabled;
    bool canPlay = valid && !busy;
    int i = selected();
    bool match = online && i >= 0 && i < int(hosts.size());
    for (HWND h : {edit, browse, rows, library, servers, reload})
        EnableWindow(h, !busy);
    EnableWindow(manage, !busy && (online ? match : valid));
    EnableWindow(install, canPlay);
    EnableWindow(viewer, installed);
    EnableWindow(host, canPlay && (!coop || installed));
    EnableWindow(join, canPlay && installed && coop && (!online || (match && !hosts[i].full())));
    SetWindowTextW(host, coop ? L"HOST" : L"PLAY");
    SetWindowTextW(manage, online ? L"COPY IP" : L"MOD FOLDER");
    SetWindowTextW(install, outdated ? L"UPDATE CO-OP" : installed ? L"CHECK CO-OP" : L"INSTALL CO-OP");
    for (HWND h : {library, servers, host, join, manage, install})
        InvalidateRect(h, nullptr, FALSE);
    InvalidateRect(window, nullptr, FALSE);
}
void refresh() {
    if (busy)
        return;
    int i = selected();
    auto game = selection();
    valid = game.is_absolute() && existsFile(game / L"dfbhd.exe");
    installed = valid && existsFile(game / L"CampaignCoop/LAN/dfbhd.exe");
    outdated = installed && !currentCampaign(game / L"CampaignCoop");
    percent = installed ? 100 : 0;
    failed = false;
    choices = {{L"Campaign Co-op", true}};
    try {
        if (valid) {
            choices = mods::catalog(game);
            auto file = game / L"BHDMods/resolution.txt";
            string key;
            if (existsFile(file)) {
                mods::ordinary(file);
                std::ifstream input(file);
                input >> key;
            }
            resolution = vulkan::mode(vulkan::modes(vulkan::desktop()), key);
        }
    } catch (...) {
        valid = false;
        failed = true;
    }
    listRows(i);
    status = failed   ? L"Cannot load the mod list. Check BHDMods for links or invalid folders."
             : !valid ? L"Browse to the original dfbhd.exe in your game folder."
             : !choices[0].enabled
                 ? L"Campaign Co-op is off. Play starts the game with your selected mods."
             : outdated ? L"Update Co-op to use the campaign included with this launcher."
             : installed ? L"Choose Host or Join to play. Click a mod to turn it on or off."
                         : L"Close the game, then install Campaign Co-op. Allow 2 GB of disk space.";
    controls();
}
void setStatus(const wstring &message, bool error = false) {
    status = message;
    failed = error;
    InvalidateRect(window, nullptr, FALSE);
}
void chooseResolution() {
    if (!showResolution())
        return;
    auto modes = vulkan::modes(vulkan::desktop());
    HMENU popup = CreatePopupMenu();
    if (!popup)
        return;
    for (UINT i = 0; i < modes.size(); ++i) {
        AppendMenuW(popup, MF_STRING, i + 1, modes[i].label.c_str());
        if (modes[i].key == resolution.key)
            CheckMenuRadioItem(popup, 1, i + 1, i + 1, MF_BYCOMMAND);
    }
    RECT area;
    GetWindowRect(sizeButton, &area);
    UINT choice = TrackPopupMenu(popup, TPM_RETURNCMD | TPM_BOTTOMALIGN | TPM_NONOTIFY,
                                 area.left, area.top, 0, window, nullptr);
    DestroyMenu(popup);
    if (!choice || choice > modes.size())
        return;
    try {
        auto file = selection() / L"BHDMods/resolution.txt";
        mods::make(file.parent_path());
        if (fs::exists(file))
            mods::ordinary(file);
        writeFile(file, modes[choice-1].key + "\n");
        resolution = modes[choice-1];
        controls();
        setStatus(L"Vulkan resolution set to " + resolution.label + L".");
    } catch (...) {
        setStatus(L"Could not save the resolution. Check folder permissions.", true);
    }
}
void toggle() {
    int i = selected();
    if (busy || !valid || online || i < 0 || i >= int(choices.size()))
        return;
    if (choices[i].name == vulkan::title && !vulkan::available()) {
        setStatus(L"This build has no renderer bundle. Rebuild with BHD_DXVK to use Vulkan.", true);
        return;
    }
    choices[i].enabled = !choices[i].enabled;
    try {
        mods::save(selection(), choices);
        InvalidateRect(rows, nullptr, TRUE);
        controls();
        setStatus(choices[i].name + (choices[i].enabled ? L" enabled." : L" disabled."));
        mods::plan(selection(), choices);
        if (choices[i].name == vulkan::title)
            setStatus(choices[i].enabled ? L"Vulkan x64 selected. Allow 3 GB of free space."
                                         : L"DirectX 8 selected.");
    } catch (const wstring &e) {
        refresh();
        setStatus(e, true);
    } catch (...) {
        refresh();
        setStatus(L"Could not save mods. Check the folder permissions.", true);
    }
}
void drawRow(const DRAWITEMSTRUCT &b) {
    int i = int(b.itemID);
    if (i < 0)
        return;
    RECT r = b.rcItem;
    bool current = b.itemState & ODS_SELECTED;
    fill(b.hDC, r, current ? RGB(93, 81, 35) : i % 2 ? RGB(45, 48, 24) : panel);
    auto label = [&](int x, int width, const wstring &s, COLORREF color, HFONT font) {
        text(b.hDC, {px(x), r.top, px(x + width), r.bottom}, s, font, color);
    };
    if (online && i < int(hosts.size())) {
        auto &h = hosts[i];
        label(12, 240, h.name, white, bold);
        label(260, 157, h.address, dim, body);
        label(425, 92, std::to_wstring(h.players) + L" of " + std::to_wstring(h.limit),
              h.full() ? accent : white, body);
        label(535, 78, std::to_wstring(h.ping) + L" ms", accent, body);
    } else if (!online && i < int(choices.size())) {
        auto &m = choices[i];
        RECT tick{px(13), r.top + px(8), px(31), r.top + px(26)};
        fill(b.hDC, tick, edge);
        InflateRect(&tick, -px(1), -px(1));
        fill(b.hDC, tick, panel);
        if (m.enabled) {
            InflateRect(&tick, -px(3), -px(3));
            fill(b.hDC, tick, accent);
        }
        label(44, 330, m.name, m.enabled ? white : dim, bold);
        label(386, 220,
              !i && !installed ? L"Install required"
              : m.name == vulkan::title ? (m.enabled ? L"Vulkan x64" : L"DirectX 8")
              : m.enabled      ? L"Enabled"
                               : L"Disabled",
              m.enabled ? accent : dim, body);
    }
    if (b.itemState & ODS_FOCUS)
        DrawFocusRect(b.hDC, &r);
}
void copyServer() {
    int i = selected();
    if (i < 0 || i >= int(hosts.size()))
        return;
    auto &ip = hosts[i].address;
    size_t bytes = (ip.size() + 1) * sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    auto data = mem ? GlobalLock(mem) : nullptr;
    if (!data) {
        if (mem)
            GlobalFree(mem);
        return;
    }
    memcpy(data, ip.c_str(), bytes);
    GlobalUnlock(mem);
    if (OpenClipboard(window)) {
        EmptyClipboard();
        bool ok = SetClipboardData(CF_UNICODETEXT, mem) != nullptr;
        CloseClipboard();
        if (ok) {
            setStatus(L"Copied " + ip);
            return;
        }
    }
    GlobalFree(mem);
    setStatus(L"Could not copy the server address.", true);
}
constexpr UINT Found = WM_APP + 2;
void searchLAN() {
    hosts.clear();
    listRows();
    busy = true;
    controls();
    setStatus(L"Looking for co-op sessions on your LAN...");
    std::thread([] {
        try {
            auto result = new vector<sessions::Session>(sessions::search());
            if (!PostMessageW(window, Found, 0, (LPARAM)result))
                delete result;
        } catch (...) {
            PostMessageW(window, Found, 0, 0);
        }
    }).detach();
}
