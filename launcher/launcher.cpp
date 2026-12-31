#include "sessions.hpp"
#include "mods.hpp"
#include "install.hpp"
#include "menu.hpp"
#include "tray.hpp"
#include <commdlg.h>
#include <shellapi.h>
#include <thread>
#include <cstdio>
#include <memory>

constexpr int Browse = 10, Install = 11, Host = 12, Join = 13, Viewer = 14, Location = 15, Quit = 16,
              Minimize = 17, Library = 18, Servers = 19, Manage = 20, Reload = 21, Rows = 22, Releases = 23, Resolution = 24,
              Classic = 25, Enhanced = 26, Editor = 27, Dedicated = 28, HideTray = 29;
constexpr UINT Update = WM_APP + 1;
LauncherTray tray;
constexpr COLORREF bg = RGB(22, 27, 29), panel = RGB(29, 32, 12), edge = RGB(148, 122, 61),
                   accent = RGB(243, 182, 80), white = RGB(242, 245, 237), dim = RGB(225, 215, 177),
                   green = RGB(244, 213, 134);
HWND window, edit, browse, install, host, join, viewer;
HFONT body, heading, small, bold;
HBRUSH field;
path self;
bool busy = false, installed = false, failed = false;
int percent = 0;
wstring status;
int dpi = 96;
int px(int x) { return MulDiv(x, dpi, 96); }
RECT box(int x, int y, int w, int h) { return {px(x), px(y), px(x + w), px(y + h)}; }
void fill(HDC dc, RECT r, COLORREF color) {
    SetDCBrushColor(dc, color);
    FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
}
void text(HDC dc, RECT r, const wstring &value, HFONT font, COLORREF color,
          UINT flags = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS) {
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    auto old = SelectObject(dc, font);
    DrawTextW(dc, value.c_str(), -1, &r, flags | DT_NOPREFIX);
    SelectObject(dc, old);
}
path selection() {
    wchar_t s[4096]{};
    GetWindowTextW(edit, s, 4096);
    wstring str = s;
    if (str.size() >= 2 && str.front() == '"' && str.back() == '"')
        str = str.substr(1, str.size() - 2);
    path p(str);
    if (!_wcsicmp(p.filename().c_str(), L"dfbhd.exe"))
        p = p.parent_path();
    return p;
}
bool existsFile(const path &p) {
    std::error_code ec;
    return fs::is_regular_file(p, ec);
}
#include "library.hpp"
#include "tools.hpp"
struct Notice {
    int value;
    wstring message;
};
void notify(int value, const wstring &message) {
    if (!window) {
        if (value == -2) {
            failed = true;
            std::fwprintf(stderr, L"OpenBHD: %ls\n", message.c_str());
        }
        return;
    }
    auto note = new Notice{value, message};
    if (!PostMessageW(window, Update, 0, (LPARAM)note))
        delete note;
}
void runGame(const path &lan, bool vk, vulkan::Size size) {
    auto exe = lan / L"dfbhd.exe";
    wstring cmd = L"\"" + exe.wstring() + L"\" /d";
    PROCESS_INFORMATION child{};
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    auto env = vk ? vulkan::environment(size) : vector<wchar_t>{};
    check(CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE,
                         vk ? CREATE_UNICODE_ENVIRONMENT : 0, vk ? env.data() : nullptr,
                         lan.c_str(), &startup, &child),
          L"Could not start dfbhd.exe.");
    CloseHandle(child.hThread);
    notify(100, L"Game running. Close it before switching roles.");
    WaitForSingleObject(child.hProcess, INFINITE);
    DWORD exitCode = 0;
    GetExitCodeProcess(child.hProcess, &exitCode);
    CloseHandle(child.hProcess);
    check(!exitCode, vk ? L"Game error. Try DirectX 8 by turning off Vulkan Renderer."
                       : L"The game closed with an error. Check files before starting again.");
}
void work(int action, path game, bool existing, bool upgrade, mods::List list,
          std::optional<sessions::Session> target, vulkan::Size size) {
    try {
        auto lan = game / L"CampaignCoop/LAN";
        if (action == Install && (!existing || upgrade)) {
            installGame(game, self, notify, upgrade);
            notify(-1, L"Installed 27 missions and the Weapons Range. Choose Host or Join.");
        } else {
            notify(45, L"Checking the game and mission files");
            if (action == Install)
                prepare(lan, 0);
            else {
                if (target) {
                    auto found = sessions::search(target->address);
                    check(!found.empty() && found[0].name == target->name,
                          L"Server no longer available. Refresh the list.");
                    check(!found[0].full(), L"The session is full.");
                    notify(55, L"In LAN IP, search for " + target->name);
                }
                mods::play(game, list, action == Host ? 1 : 2,
                           [&](const path &dir) { runGame(dir, mods::useVulkan(list), size); }, notify);
            }
            notify(-1, action == Install
                           ? L"All 28 maps, their scripts and the co-op executable passed."
                           : L"Game closed. Choose Host or Join to play again.");
        }
    } catch (const wstring &e) {
        notify(-2, e);
    } catch (const fs::filesystem_error &e) {
        if (!window)
            std::fprintf(stderr, "Filesystem error %d: %s\n", e.code().value(), e.what());
        notify(-2, L"File error on " + e.path1().filename().wstring() +
                       L". Check permissions, free space and the game folder.");
    } catch (...) {
        notify(-2, L"Operation failed. Check your game files and try again.");
    }
}

void command(int id) {
    if (id >= Classic && id <= Dedicated) {
        tools::start(id);
        return;
    }
    if (id == Releases) {
        constexpr auto url = L"https://github.com/OpenBHD/OpenBHD-Launcher/releases";
        if ((INT_PTR)ShellExecuteW(window, L"open", url, nullptr, nullptr, SW_SHOWNORMAL) <= 32)
            MessageBoxW(window, url, L"Download the latest launcher", MB_OK);
        return;
    }
    if (id == HideTray) {
        if (!tray.hide(window))
            setStatus(L"The notification area is unavailable. Use Minimize instead.", true);
        return;
    }
    if (id == Minimize) {
        ShowWindow(window, SW_MINIMIZE);
        return;
    }
    if (id == Quit) {
        SendMessageW(window, WM_CLOSE, 0, 0);
        return;
    }
    if (busy && id != Viewer)
        return;
    if (id == Library || id == Servers || id == Reload) {
        if (id != Reload)
            online = id == Servers;
        if (online)
            searchLAN();
        else
            refresh();
        return;
    }
    if (id == Resolution) {
        chooseResolution();
        return;
    }
    if (id == Manage) {
        if (online) {
            copyServer();
            return;
        }
        try {
            auto dir = mods::folder(selection());
            mods::make(dir.parent_path());
            mods::make(dir);
            check((INT_PTR)ShellExecuteW(window, L"open", dir.c_str(), nullptr, nullptr,
                                         SW_SHOWNORMAL) > 32,
                  L"Cannot open the mod folder.");
            setStatus(L"Add a folder for each mod with its data in a Files subfolder. Click Refresh.");
        } catch (...) {
            setStatus(L"Could not open the mods folder.", true);
        }
        return;
    }
    if (id == Browse) {
        wchar_t name[4096]{};
        OPENFILENAMEW of{};
        of.lStructSize = sizeof of;
        of.hwndOwner = window;
        of.lpstrFilter = L"Black Hawk Down (dfbhd.exe)\0dfbhd.exe\0Executables\0*.exe\0\0";
        of.lpstrFile = name;
        of.nMaxFile = 4096;
        of.lpstrTitle = L"Choose the original dfbhd.exe";
        of.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
        if (GetOpenFileNameW(&of))
            SetWindowTextW(edit, path(name).parent_path().c_str());
        return;
    }
    auto game = selection();
    if (id == Viewer) {
        auto file = game / L"CampaignCoop/spectator/Spectator.html";
        if (!existsFile(file))
            file = game / L"CampaignCoop/Spectator.html";
        if (!existsFile(file) || (INT_PTR)ShellExecuteW(window, L"open", file.c_str(), nullptr, nullptr,
                                                        SW_SHOWNORMAL) <= 32)
            MessageBoxW(window, L"Open Spectator.html from CampaignCoop in Chromium.", L"SPECTATOR",
                        MB_OK);
        return;
    }
    if (id < Install || id > Join || !game.is_absolute())
        return;
    if (!IsWindowEnabled(GetDlgItem(window, id)))
        return;
    if (id == Install && outdated &&
        MessageBoxW(window, L"Rebuild Campaign Co-op with this launcher? Close the game first. "
                            L"Setup keeps your saves and settings and backs up the old folder "
                            L"beside CampaignCoop. Allow 2 GB of free space.",
                    L"Update Campaign Co-op", MB_OKCANCEL | MB_ICONQUESTION) != IDOK)
        return;
    std::optional<sessions::Session> target;
    if (online && id == Join) {
        if (selected() < 0 || selected() >= int(hosts.size()))
            return;
        target = hosts[selected()];
        wstring confirm = L"Start BHD and select " + target->name +
                          L" in Multiplayer > LAN IP > Search.\n\nHost address: " + target->address;
        if (MessageBoxW(window, confirm.c_str(), L"Join co-op", MB_OKCANCEL) != IDOK)
            return;
    }
    busy = true;
    failed = false;
    controls();
    std::thread(work, id, game, installed, outdated, choices, target, resolution.size).detach();
}

void paint(HDC dc) {
    RECT area;
    GetClientRect(window, &area);
    fill(dc, area, bg);

    static auto art = backdrop(dc);
    if (art) {
        HDC temp = CreateCompatibleDC(dc);
        auto old = SelectObject(temp, art);
        SetStretchBltMode(dc, HALFTONE);
        SetBrushOrgEx(dc, 0, 0, nullptr);
        StretchBlt(dc, 0, 0, px(952), px(610), temp, 0, 0, 1904, 1220, SRCCOPY);
        SelectObject(temp, old);
        DeleteDC(temp);
    }
    fill(dc, box(0, 118, 952, 1), accent);
    fill(dc, box(0, 119, 952, 3), RGB(19, 22, 10));
    fill(dc, box(32, 21, 108, 23), RGB(12, 14, 5));
    text(dc, box(38, 21, 100, 23), L"DELTA FORCE", small, white);
    text(dc, box(149, 21, 330, 23), L"BLACK HAWK DOWN", small, accent);
    text(dc, box(32, 48, 382, 57), L"OPENBHD", heading, RGB(12, 14, 3));
    text(dc, box(30, 45, 382, 57), L"OPENBHD", heading, RGB(248, 239, 198));
    fill(dc, box(700, 122, 1, 488), edge);
    text(dc, box(728, 134, 198, 28), L"OPENBHD   64-BIT", bold, accent);
    fill(dc, box(728, 166, 195, 1), edge);
    text(dc, box(728, 277, 195, 53), L"Uses original game data without retail mods.",
         body, dim, DT_LEFT | DT_WORDBREAK);
    text(dc, box(728, 339, 195, 28), L"TOOLS", bold, accent);
    fill(dc, box(728, 371, 195, 1), edge);
    text(dc, box(728, 486, 195, 26), L"Local server console", body, dim);
    fill(dc, box(31, 134, 516, 38), edge);
    fill(dc, box(32, 135, 514, 36), panel);
    text(dc, box(32, 230, 255, 24), online ? L"CO-OP SERVER" : L"MOD", small, accent);
    if (online) {
        text(dc, box(292, 230, 146, 24), L"ADDRESS", small, accent);
        text(dc, box(457, 230, 100, 24), L"PLAYERS", small, accent);
        text(dc, box(567, 230, 95, 24), L"PING", small, accent);
    } else
        text(dc, box(418, 230, 150, 24), L"STATUS", small, accent);
    fill(dc, box(31, 255, 638, 138), edge);
    text(dc, box(32, 405, 636, 43), status, body, failed ? RGB(255, 158, 140) : dim,
         DT_LEFT | DT_WORDBREAK);
    fill(dc, box(32, 451, 636, 2), edge);
    if (busy)
        fill(dc, box(32, 451, 636 * percent / 100, 2), accent);
    fill(dc, box(0, 530, 952, 1), edge);
    if (showResolution()) {
        text(dc, box(181, 544, 110, 24), L"RESOLUTION", small, accent);
        text(dc, box(181, 568, 110, 24), versionLabel, small, dim);
    } else {
        text(dc, box(181, 544, 335, 24), versionLabel, small, accent);
        text(dc, box(181, 568, 335, 24), L"Retail game and LAN options", body, white);
    }
}
void drawButton(const DRAWITEMSTRUCT &b) {
    bool disabled = b.itemState & ODS_DISABLED;
    bool primary = !disabled && (int(b.CtlID) == (online ? Servers : Library) ||
                                 int(b.CtlID) == (!installed && choices[0].enabled ? Install
                                                  : online                         ? Join
                                                                                   : Host));
    wchar_t title[60]{};
    GetWindowTextW(b.hwndItem, title, 60);
    fill(b.hDC, b.rcItem, disabled ? RGB(95, 88, 48) : primary ? RGB(255, 216, 121) : edge);
    RECT inside = b.rcItem;
    InflateRect(&inside, -px(2), -px(2));
    fill(b.hDC, inside,
         b.CtlID == Quit ? RGB(145, 42, 15)
         : disabled      ? RGB(52, 54, 27)
         : primary       ? RGB(145, 78, 23)
                         : RGB(68, 67, 26));
    InflateRect(&inside, -px(2), -px(2));
    FrameRect(b.hDC, &inside, (HBRUSH)GetStockObject(BLACK_BRUSH));
    RECT r = b.rcItem;
    if (b.itemState & ODS_SELECTED)
        OffsetRect(&r, 0, px(2));
    if (b.CtlID == Resolution) {
        r.right -= px(17);
        int x = r.right, y = (r.top + r.bottom) / 2 - px(2);
        for (int k = 0; k < 5; k++)
            fill(b.hDC, {x - px(5-k), y + px(k), x + px(5-k), y + px(k+1)}, disabled ? dim : accent);
    }
    text(b.hDC, r, title, bold,
         disabled  ? RGB(155, 151, 113)
         : primary ? RGB(255, 228, 151)
                   : white,
         DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    if (b.itemState & ODS_FOCUS) {
        InflateRect(&r, -4, -4);
        DrawFocusRect(b.hDC, &r);
    }
}
LRESULT CALLBACK proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (tray.taskbarCreated && msg == tray.taskbarCreated) {
        tray.restart();
        return 0;
    }
    switch (msg) {
    case LauncherTray::callback:
        tray.event(wp, lp, busy);
        return 0;
    case WM_WINDOWPOSCHANGED:
        // A second launch restores the existing window directly.
        if (reinterpret_cast<const WINDOWPOS *>(lp)->flags & SWP_SHOWWINDOW)
            tray.remove();
        break;
    case WM_NCHITTEST: {
        LRESULT hit = DefWindowProcW(w, msg, wp, lp);
        POINT pt{short(LOWORD(lp)), short(HIWORD(lp))};
        ScreenToClient(w, &pt);
        if (hit == HTCLIENT && pt.y >= 0 && pt.y < px(118))
            return HTCAPTION;
        return hit;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w, &ps);
        paint(dc);
        EndPaint(w, &ps);
        return 0;
    }
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC:
        SetTextColor((HDC)wp, white);
        SetBkColor((HDC)wp, panel);
        return (LRESULT)field;
    case WM_DRAWITEM:
        if (wp == Rows)
            drawRow(*(DRAWITEMSTRUCT *)lp);
        else
            drawButton(*(DRAWITEMSTRUCT *)lp);
        return TRUE;
    case Found: {
        std::unique_ptr<vector<sessions::Session>> result((vector<sessions::Session> *)lp);
        busy = false;
        if (result)
            hosts = *result;
        listRows();
        controls();
        setStatus(!result         ? L"LAN search failed. Check the firewall and network."
                  : hosts.empty() ? L"No co-op games found. Start hosting in BHD, then click Refresh."
                  : !choices[0].enabled ? L"Enable Campaign Co-op in Mods to join."
                  : !installed ? L"Install Campaign Co-op to join."
                               : L"Select a session and click Join. Finish joining in BHD's LAN menu.",
                  !result);
        return 0;
    }
    case WM_DISPLAYCHANGE:
        if (sizeButton && !busy)
            refresh();
        return 0;
    case WM_COMMAND:
        if (LOWORD(wp) == Rows && HIWORD(wp) == LBN_SELCHANGE) {
            controls();
            return 0;
        }
        if (LOWORD(wp) == Location && HIWORD(wp) == EN_CHANGE)
            refresh();
        else if (HIWORD(wp) == BN_CLICKED)
            command(LOWORD(wp));
        return 0;
    case Update: {
        std::unique_ptr<Notice> n((Notice *)lp);
        if (n->value < 0) {
            busy = false;
            refresh();
            failed = n->value == -2;
            if (!failed)
                RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\BHDMods\\CampaignCoop", L"Game", REG_SZ,
                                selection().c_str(),
                                DWORD((selection().native().size() + 1) * sizeof(wchar_t)));
        } else
            percent = n->value;
        status = n->message;
        InvalidateRect(w, nullptr, FALSE);
        return 0;
    }
    case WM_CLOSE:
        if (busy) {
            ShowWindow(window, SW_MINIMIZE);
            return 0;
        }
        DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        tray.remove();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}
HFONT font(int size, int weight) {
    return CreateFontW(-px(size), size >= 36 ? px(20) : 0, 0, 0, weight, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, size >= 36 ? L"Impact" : L"Tahoma");
}
HWND button(int id, const wchar_t *title, int x, int y, int width, int h) {
    return CreateWindowW(L"BUTTON", title, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, px(x),
                         px(y), px(width), px(h), window, (HMENU)(INT_PTR)id, nullptr, nullptr);
}
path findGame() {
    int count = 0;
    auto args = CommandLineToArgvW(GetCommandLineW(), &count);
    path arg;
    if (args && count == 2)
        arg = args[1];
    LocalFree(args);
    if (!arg.empty())
        return fs::absolute(arg);
    wchar_t saved[4096]{};
    DWORD size = sizeof saved;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\BHDMods\\CampaignCoop", L"Game", RRF_RT_REG_SZ, nullptr,
                 saved, &size);
    for (path p : {self.parent_path(), self.parent_path().parent_path(), path(saved),
                   path(L"C:/Program Files (x86)/Steam/steamapps/common/Delta Force Black Hawk Down"),
                   path(L"C:/Program Files (x86)/NovaLogic/Delta Force Black Hawk Down")})
        if (p.is_absolute() && existsFile(p / L"dfbhd.exe"))
            return p;
    return {};
}
// The native desktop uses the same validation, installer and temporary overlay as Win32.
int retail(const wstring &commandName, const path &game) {
    int action = commandName == L"play" ? Host : commandName == L"join" ? Join :
                 commandName == L"install" ? Install : 0;
    if (!action || !game.is_absolute() || !existsFile(game / L"dfbhd.exe"))
        return 2;
    try {
        const auto coop = game / L"CampaignCoop";
        const bool existing = existsFile(coop / L"LAN/dfbhd.exe");
        auto list = mods::catalog(game);
        if (action == Join && !list[0].enabled)
            return 2;
        bool upgrade = action == Install && existing && !currentCampaign(coop);
        if (upgrade && MessageBoxW(nullptr, L"Rebuild Campaign Co-op? Close the game first. "
                                   L"Setup backs up the old folder beside CampaignCoop.",
                                   L"Update Campaign Co-op", MB_OKCANCEL | MB_ICONQUESTION) != IDOK)
            return 3;
        const auto file = game / L"BHDMods/resolution.txt";
        string key;
        if (existsFile(file)) {
            mods::ordinary(file);
            std::ifstream(file) >> key;
        }
        auto size = vulkan::mode(vulkan::modes(vulkan::desktop()), key).size;
        work(action, game, existing, upgrade, list, std::nullopt, size);
        return failed ? 1 : 0;
    } catch (...) {
        return 2;
    }
}

#include "../linux/crash.hpp"
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int show) {
    crash::start();
    crash::prompt();
    int argc = 0;
    auto args = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool bridge = args && argc > 1 && wstring(args[1]) == L"--retail";
    wstring action, directory;
    if (bridge && argc == 4) {
        action = args[2];
        directory = args[3];
    }
    LocalFree(args);
    auto lock = CreateMutexW(nullptr, TRUE, L"Local\\OpenBHDLauncher");
    if (!lock || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (bridge)
            return 4;
        auto other = FindWindowW(L"OpenBHDLauncher", nullptr);
        if (other) {
            ShowWindow(other, SW_RESTORE);
            SetForegroundWindow(other);
        }
        return 0;
    }
    wchar_t location[4096]{};
    GetModuleFileNameW(nullptr, location, 4096);
    self = location;
    if (bridge)
        return retail(action, directory);
    SetProcessDPIAware();
    HDC dc = GetDC(nullptr);
    dpi = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(nullptr, dc);
    RECT work{};
    if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0))
        dpi = std::min({dpi, int((work.right - work.left) * 96 / 952),
                        int((work.bottom - work.top) * 96 / 610)});
    WNDCLASSW wc{};
    wc.lpfnWndProc = proc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    wc.lpszClassName = L"OpenBHDLauncher";
    RegisterClassW(&wc);
    field = CreateSolidBrush(panel);
    body = font(16, 400);
    bold = font(16, 700);
    heading = font(43, 900);
    small = font(13, 700);
    RECT r = box(0, 0, 952, 610);
    DWORD style = WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    AdjustWindowRect(&r, style, FALSE);
    int width = r.right - r.left, height = r.bottom - r.top;
    window =
        CreateWindowW(wc.lpszClassName, L"OpenBHD Launcher", style, (GetSystemMetrics(SM_CXSCREEN) - width) / 2,
                      (GetSystemMetrics(SM_CYSCREEN) - height) / 2, width, height, nullptr, nullptr,
                      instance, nullptr);
    if (!window)
        return 1;
    edit = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_TABSTOP | WS_VISIBLE | ES_AUTOHSCROLL, px(42),
                         px(142), px(494), px(25), window, (HMENU)Location, instance, nullptr);
    SendMessageW(edit, WM_SETFONT, (WPARAM)body, TRUE);
    SendMessageW(edit, EM_SETLIMITTEXT, 4095, 0);
    browse = button(Browse, L"BROWSE...", 556, 134, 112, 38);
    library = button(Library, L"MODS", 32, 186, 130, 36);
    servers = button(Servers, L"LAN SERVERS", 171, 186, 164, 36);
    manage = button(Manage, L"MOD FOLDER", 383, 186, 150, 36);
    reload = button(Reload, L"REFRESH", 542, 186, 126, 36);
    rows = CreateWindowW(L"LISTBOX", nullptr,
                         WS_VISIBLE | WS_CHILD | WS_TABSTOP | WS_VSCROLL | LBS_NOINTEGRALHEIGHT |
                             LBS_OWNERDRAWFIXED | LBS_NOTIFY,
                         px(32), px(256), px(636), 4 * px(34), window, (HMENU)Rows, instance, nullptr);
    SendMessageW(rows, LB_SETITEMHEIGHT, 0, px(34));
    install = button(Install, L"INSTALL CO-OP", 32, 469, 170, 44);
    host = button(Host, L"HOST", 215, 469, 132, 44);
    join = button(Join, L"JOIN", 360, 469, 132, 44);
    viewer = button(Viewer, L"SPECTATOR", 505, 469, 163, 44);
    button(Releases, L"UPDATES", 32, 548, 132, 40);
    sizeButton = button(Resolution, L"", 294, 548, 218, 40);
    button(Classic, L"PLAY CLASSIC", 728, 181, 195, 40);
    button(Enhanced, L"PLAY ENHANCED", 728, 229, 195, 40);
    button(Editor, L"MISSION EDITOR", 728, 386, 195, 40);
    button(Dedicated, L"DEDICATED SERVER", 728, 434, 195, 40);
    button(HideTray, L"HIDE TO TRAY", 526, 548, 142, 40);
    button(Minimize, L"MINIMIZE", 728, 548, 94, 40);
    button(Quit, L"EXIT", 831, 548, 92, 40);
    SetWindowTextW(edit, findGame().c_str());
    int end = GetWindowTextLengthW(edit);
    SendMessageW(edit, EM_SETSEL, end, end);
    SendMessageW(edit, EM_SCROLLCARET, 0, 0);
    refresh();
    ShowWindow(window, show);
    SetFocus(installed ? host : IsWindowEnabled(install) ? install : browse);
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && (msg.wParam == VK_SPACE || msg.wParam == VK_RETURN) &&
            GetFocus() == rows) {
            if (online)
                command(Join);
            else
                toggle();
        } else if (msg.message == WM_LBUTTONDOWN && msg.hwnd == rows && !online) {
            LRESULT hit = SendMessageW(rows, LB_ITEMFROMPOINT, 0, msg.lParam);
            if (!HIWORD(hit)) {
                SetFocus(rows);
                SendMessageW(rows, LB_SETCURSEL, LOWORD(hit), 0);
                toggle();
            }
        } else if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN && GetFocus() != edit)
            SendMessageW(GetFocus(), BM_CLICK, 0, 0);
        else if (!IsDialogMessageW(window, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    CloseHandle(lock);
    return 0;
}
