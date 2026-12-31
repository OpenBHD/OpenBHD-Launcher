// External window helper. Only change a single visible, windowed game.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cwchar>
#include <iostream>
#include <string>
#include <vector>

struct Window {
    HWND handle;
    DWORD process;
    LONG style{};
    WINDOWPLACEMENT placement{};

    bool valid() const {
        DWORD actual = 0;
        return GetWindowThreadProcessId(handle, &actual) && actual == process;
    }
    bool restore() const {
        if (!valid()) return false;
        SetLastError(0);
        if (!SetWindowLongW(handle, GWL_STYLE, style) && GetLastError()) return false;
        return SetWindowPlacement(handle, &placement) &&
            SetWindowPos(handle, nullptr, 0, 0, 0, 0,
                SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSIZE | SWP_NOMOVE);
    }
    bool apply() {
        if (!valid() || IsIconic(handle)) return false;
        style = GetWindowLongW(handle, GWL_STYLE);
        if (!(style & WS_CAPTION)) return false;
        placement.length = sizeof(placement);
        MONITORINFO monitor{};
        monitor.cbSize = sizeof(monitor);
        if (!GetWindowPlacement(handle, &placement) ||
            !GetMonitorInfoW(MonitorFromWindow(handle, MONITOR_DEFAULTTONEAREST), &monitor))
            return false;
        RECT r = monitor.rcMonitor;
        if (IsZoomed(handle)) ShowWindow(handle, SW_RESTORE);
        SetLastError(0);
        LONG borderless = (style & ~(WS_OVERLAPPEDWINDOW | WS_MAXIMIZE)) | WS_POPUP;
        if ((!SetWindowLongW(handle, GWL_STYLE, borderless) && GetLastError()) ||
            !SetWindowPos(handle, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top,
                          SWP_FRAMECHANGED | SWP_NOACTIVATE | SWP_NOZORDER)) {
            restore();
            return false;
        }
        return true;
    }
};

bool supported(const std::wstring &path) {
    auto name = path.substr(path.find_last_of(L"\\/") + 1);
    for (auto file : {L"dflw.exe", L"dftfd.exe", L"dfbhd.exe"})
        if (!_wcsicmp(name.c_str(), file)) return true;
    return false;
}

BOOL CALLBACK collect(HWND h, LPARAM param) {
    if (!IsWindowVisible(h) || GetWindow(h, GW_OWNER) || !(GetWindowLongW(h, GWL_STYLE) & WS_CAPTION))
        return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (p) {
        wchar_t path[32768];
        DWORD size = 32768;
        bool allowed = QueryFullProcessImageNameW(p, 0, path, &size) && supported(path);
        CloseHandle(p);
        if (allowed) reinterpret_cast<std::vector<Window> *>(param)->push_back({h, pid});
    }
    return TRUE;
}

int selftest() {
    if (!supported(L"C:\\Games\\DFBHD.EXE") || !supported(L"dflw.exe") ||
        !supported(L"dftfd.exe") || supported(L"other.exe")) return 1;
    HWND h = CreateWindowW(L"STATIC", L"Window test", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                           75, 80, 410, 290, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!h) return 2;
    RECT before{}, after{};
    GetWindowRect(h, &before);
    Window target{h, GetCurrentProcessId()};
    if (!target.apply() || (GetWindowLongW(h, GWL_STYLE) & WS_CAPTION)) return 3;
    if (!target.restore() || !GetWindowRect(h, &after) || !EqualRect(&before, &after)) return 4;
    DestroyWindow(h);
    return target.valid() ? 5 : 0;
}

int main(int argc, char **argv) {
    SetProcessDPIAware();
    if (argc == 2 && std::string(argv[1]) == "--test") return selftest();
    std::vector<Window> candidates;
    EnumWindows(collect, reinterpret_cast<LPARAM>(&candidates));
    if (candidates.size() != 1 || !candidates.front().apply()) {
        std::cerr << "Start one windowed, non-minimized LW, TFD or BHD game first.\n";
        return 1;
    }
    std::cout << "Borderless mode active. Press Enter here to restore the window.\n";
    std::cin.get();
    auto &game = candidates.front();
    return game.valid() && !game.restore() ? 2 : 0;
}
