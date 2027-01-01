#pragma once

// Companion applications are only resolved relative to the launcher and
// explicitly configured roots. Never search the selected game or mod folder.
namespace tools {
inline path setting(const wchar_t *key) {
    wchar_t value[32768]{};
    auto n = GetEnvironmentVariableW(key, value, 32768);
    return n && n < 32768 && path(value).is_absolute() ? path(value) : path{};
}
inline path companion(bool server, bool editor) {
    if (editor) {
        path configured = setting(L"OPENBHD_EDITOR");
        if (!configured.empty())
            return configured;
        auto managed = updates::installed(updates::MissionEditor);
        return managed.location.empty() ? self.parent_path().parent_path() / L"OpenBHD-Editor"
                                        : managed.location;
    }
    path configured = setting(server ? L"OPENBHD_SERVER" : L"OPENBHD_ROOT");
    if (!configured.empty())
        return configured;
    auto managed = updates::installed(server ? updates::Server : updates::Engine);
    if (!managed.location.empty())
        return managed.location;
    return self.parent_path().parent_path() / (server ? L"OpenBHD-Server" : L"OpenBHD");
}
inline void process(const path &exe, const wstring &args, const path &working) {
    auto line = L"\"" + exe.wstring() + L"\" " + args;
    PROCESS_INFORMATION child{};
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    check(CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr,
                         working.c_str(), &startup, &child),
          L"Could not start " + exe.wstring() + L". Check the program and its dependencies.");
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
}
inline void start(int id) {
    bool server = id == Dedicated;
    path game = selection();
    try {
        bool hasGame = game.is_absolute() && existsFile(game / L"dfbhd.exe");
        if (!server)
            check(hasGame,
                  L"Select the original dfbhd.exe first.");
        auto root = companion(server, id == Editor);
        auto bridge = setting(L"OPENBHD_BRIDGE");
        bool play = id == Classic || id == Enhanced;
        // Only route a game request to Linux when the wrapper has found
        // an executable client in its configured companion directory.
        if (!bridge.empty() && (!play || !setting(L"OPENBHD_LINUX_CLIENT").empty())) {
            auto temp = bridge.parent_path() / L"pending";
            string request = play ? (id == Enhanced ? "enhanced" : "classic")
                                  : (server ? "server" : "editor");
            if (hasGame)
                request += "\n" + game.u8string();
            writeFile(temp, request);
            fs::rename(temp, bridge);
            setStatus(play ? L"Starting Linux client." :
                      server ? L"Starting dedicated server console." : L"Starting mission editor.");
            return;
        }
        if (id == Classic || id == Enhanced) {
            auto exe = root / L"dist/native/BHD64.exe";
            check(existsFile(exe), L"Build the client first. Expected " + exe.wstring());
            process(exe, (id == Enhanced ? L"--enhanced \"" : L"\"") + game.wstring() + L"\"",
                    exe.parent_path());
        } else if (id == Editor) {
            auto exe = root / L"dist/OpenBHD-Editor.exe";
            check(existsFile(exe), L"Mission editor missing. Expected " + exe.wstring());
            process(exe, L"\"" + game.wstring() + L"\" BH01", exe.parent_path());
        } else {
            auto script = root / L"server.py";
            check(existsFile(script), L"Companion missing. Expected " + script.wstring());
            auto py = setting(L"OPENBHD_PY");
            if (py.empty()) {
                py = setting(L"SystemRoot") / L"py.exe";
                if (!existsFile(py))
                    py = setting(L"LOCALAPPDATA") / L"Programs/Python/Launcher/py.exe";
            }
            check(py.is_absolute() && existsFile(py),
                  L"Install the Python launcher or set OPENBHD_PY to python.exe.");
            auto args = wstring(_wcsicmp(py.filename().c_str(), L"py.exe") ? L"" : L"-3 ");
            args += L"\"" + script.wstring() + L"\"";
            if (hasGame && server)
                args += L" --game";
            if (hasGame)
                args += L" \"" + game.wstring() + L"\"";
            process(py, args, root);
        }
        setStatus(L"Started " + root.filename().wstring() + L".");
    } catch (const wstring &e) {
        setStatus(e, true);
    } catch (...) {
        setStatus(L"Cannot start the selected tool. Check the installation paths.", true);
    }
}
} // namespace tools
