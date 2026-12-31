#pragma once
#include <windows.h>
#include <shellapi.h>

// Own the notification icon only while the main window is hidden.
class LauncherTray {
    NOTIFYICONDATAW icon{};
    bool present = false, modern = false;

    bool add() {
        if (!Shell_NotifyIconW(NIM_ADD, &icon))
            return false;
        present = true;
        icon.uVersion = NOTIFYICON_VERSION_4;
        modern = Shell_NotifyIconW(NIM_SETVERSION, &icon) != FALSE;
        return true;
    }

    void restore() {
        remove();
        ShowWindow(icon.hWnd, SW_RESTORE);
        SetForegroundWindow(icon.hWnd);
    }

    void menu(POINT at, bool busy) {
        auto popup = CreatePopupMenu();
        if (!popup) {
            restore();
            return;
        }
        constexpr UINT Open = 1, Exit = 2;
        AppendMenuW(popup, MF_STRING, Open, L"&Restore OpenBHD");
        SetMenuDefaultItem(popup, Open, FALSE);
        AppendMenuW(popup, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(popup, MF_STRING | (busy ? MF_GRAYED : 0), Exit, L"E&xit");
        SetForegroundWindow(icon.hWnd);
        UINT selected = TrackPopupMenu(popup, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, at.x, at.y,
                                       0, icon.hWnd, nullptr);
        DestroyMenu(popup);
        PostMessageW(icon.hWnd, WM_NULL, 0, 0);
        if (selected == Open)
            restore();
        else if (selected == Exit)
            PostMessageW(icon.hWnd, WM_CLOSE, 0, 0);
        else if (present)
            Shell_NotifyIconW(NIM_SETFOCUS, &icon);
    }

  public:
    static constexpr UINT callback = WM_APP + 3;
    const UINT taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

    bool hide(HWND owner) {
        if (!taskbarCreated)
            return false;
        if (present)
            return true;
        icon = {};
        icon.cbSize = sizeof(icon);
        icon.hWnd = owner;
        icon.uID = 1;
        icon.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
        icon.uCallbackMessage = callback;
        icon.hIcon = reinterpret_cast<HICON>(GetClassLongPtrW(owner, GCLP_HICON));
        lstrcpynW(icon.szTip, L"OpenBHD Launcher", ARRAYSIZE(icon.szTip));
        if (!icon.hIcon || !add())
            return false;
        ShowWindow(owner, SW_HIDE);
        return true;
    }

    void remove() {
        if (present) {
            present = false;
            Shell_NotifyIconW(NIM_DELETE, &icon);
        }
    }

    void restart() {
        if (present) {
            remove();
            if (!add())
                restore();
        }
    }

    void event(WPARAM wp, LPARAM lp, bool busy) {
        if (!present || (modern ? HIWORD(lp) : wp) != icon.uID)
            return;
        const UINT message = LOWORD(lp);
        if (message == NIN_SELECT || message == NIN_KEYSELECT || message == WM_LBUTTONUP)
            restore();
        else if (message == WM_CONTEXTMENU || (!modern && message == WM_RBUTTONUP)) {
            POINT at{short(LOWORD(wp)), short(HIWORD(wp))};
            if (!modern || (at.x == -1 && at.y == -1))
                GetCursorPos(&at);
            menu(at, busy);
        }
    }
};
