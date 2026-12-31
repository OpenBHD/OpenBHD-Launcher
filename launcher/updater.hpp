#pragma once

inline void updateMenu() {
    if (busy)
        return;
    auto menu = CreatePopupMenu();
    if (!menu)
        return;
    try {
        AppendMenuW(menu, MF_STRING | MF_DISABLED, 0, L"Install or update from GitHub");
        for (int i = 0; i < 3; ++i) {
            auto product = updates::Product(i);
            auto caption = updates::wide(updates::label(product));
            AppendMenuW(menu, MF_STRING, i + 1, caption.c_str());
        }
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, 4, L"Reinstall current release...");
    } catch (...) {
        DestroyMenu(menu);
        setStatus(L"Check permissions and links in the OpenBHD releases folder.", true);
        return;
    }
    RECT box{};
    GetWindowRect(GetDlgItem(window, Releases), &box);
    int id = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_BOTTOMALIGN | TPM_LEFTALIGN, box.left, box.top, 0,
                            window, nullptr);
    DestroyMenu(menu);
    bool reinstall = id == 4;
    if (reinstall) {
        menu = CreatePopupMenu();
        if (!menu)
            return;
        for (int i = 0; i < 3; ++i)
            AppendMenuW(menu, MF_STRING, i + 1, updates::wide(updates::packages[i].label).c_str());
        id = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_BOTTOMALIGN | TPM_LEFTALIGN, box.left, box.top, 0,
                            window, nullptr);
        DestroyMenu(menu);
    }
    if (id < 1 || id > 3)
        return;
    auto target = updates::Product(id - 1);
    if (reinstall && MessageBoxW(window, L"Install a fresh copy of the latest verified release?",
                                 L"OpenBHD", MB_YESNO | MB_DEFBUTTON2) != IDYES)
        return;
    setStatus(L"Checking GitHub for a verified release...");
    busy = true;
    percent = 0;
    controls();
    try {
        std::thread([target, reinstall, game = selection()] {
            try {
                notify(-3, updates::wide(updates::update(target, reinstall, game)));
            } catch (const std::exception &error) {
                notify(-2, updates::wide(error.what()));
            } catch (...) {
                notify(-2, L"Update failed. Previous version retained.");
            }
        }).detach();
    } catch (...) {
        busy = false;
        controls();
        setStatus(L"Could not start update.", true);
    }
}
