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

int main() {
    assert(!FindWindowW(L"OpenBHDLauncher", nullptr));
    auto first = start();
    assert(WaitForInputIdle(first.hProcess, 15000) == 0);
    auto w = FindWindowW(L"OpenBHDLauncher", nullptr);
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
