// Run only with an isolated desktop and no existing launcher.
#include "tray.hpp"
#include <cassert>
#include <cstdio>
#include <windows.h>
#include <shellapi.h>

static PROCESS_INFORMATION start() {
    STARTUPINFOW info{};
    info.cb = sizeof(info);
    PROCESS_INFORMATION process{};
    assert(CreateProcessW(L".\\OpenBHD.exe", nullptr, nullptr, nullptr, FALSE, 0, nullptr, nullptr,
                          &info, &process));
    CloseHandle(process.hThread);
    return process;
}

// Wine can enter its first idle state before ShowWindow, including while
// registering shell callbacks. Wait for the actual launcher and its controls.
static HWND waitForLauncher(const PROCESS_INFORMATION &process) {
    auto deadline = GetTickCount64() + 15000;
    do {
        auto w = FindWindowW(L"OpenBHDLauncher", nullptr);
        DWORD owner = 0;
        if (w && GetWindowThreadProcessId(w, &owner) && owner == process.dwProcessId &&
            IsWindowVisible(w) && GetDlgItem(w, 29))
            return w;
        if (WaitForSingleObject(process.hProcess, 25) != WAIT_TIMEOUT) {
            DWORD code = 0;
            GetExitCodeProcess(process.hProcess, &code);
            std::fprintf(stderr, "Launcher exited before its window was ready (code %lu).\n", code);
            return nullptr;
        }
    } while (GetTickCount64() < deadline);
    std::fprintf(stderr, "Timed out waiting for the launcher window and tray button.\n");
    return nullptr;
}

int main() {
    assert(!FindWindowW(L"OpenBHDLauncher", nullptr));
    auto first = start();
    auto w = waitForLauncher(first);
    assert(w && IsWindowVisible(w));
    auto hide = [&] {
        SendMessageW(GetDlgItem(w, 29), BM_CLICK, 0, 0);
        assert(!IsWindowVisible(w));
    };
    auto event = [&](UINT msg) {
        // Exercise both notification layouts in case the shell uses a legacy callback.
        SendMessageW(w, LauncherTray::callback, 1, MAKELPARAM(msg, 1));
        if (!IsWindowVisible(w))
            SendMessageW(w, LauncherTray::callback, 1, msg);
    };
    hide();
    SendMessageW(w, RegisterWindowMessageW(L"TaskbarCreated"), 0, 0);
    assert(!IsWindowVisible(w));
    event(NIN_KEYSELECT);
    assert(IsWindowVisible(w));
    hide();
    event(WM_LBUTTONUP);
    assert(IsWindowVisible(w));
    hide();
    auto second = start();
    assert(WaitForSingleObject(second.hProcess, 10000) == WAIT_OBJECT_0);
    CloseHandle(second.hProcess);
    assert(IsWindowVisible(w));
    hide();
    SendMessageW(w, WM_CLOSE, 0, 0);
    assert(WaitForSingleObject(first.hProcess, 10000) == WAIT_OBJECT_0);
    CloseHandle(first.hProcess);
    std::puts("Tray hide, shell restart, keyboard and mouse callbacks, second launch and exit passed.");
}
