#pragma once
#include "zip.hpp"
#include <chrono>
#include <cstdlib>
#ifdef _WIN32
#include <shlobj.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#endif

namespace updates {
#ifdef _WIN32
inline path known(int id) {
    wchar_t buffer[MAX_PATH]{};
    insist(SUCCEEDED(SHGetFolderPathW(nullptr, id, nullptr, SHGFP_TYPE_CURRENT, buffer)),
           "Windows application directory is unavailable.");
    return buffer;
}
inline path base() { return known(CSIDL_LOCAL_APPDATA) / L"OpenBHD/releases"; }
inline path cli() { return known(CSIDL_PROGRAM_FILES) / L"GitHub CLI/gh.exe"; }
inline bool run(const path &program, const path &dir, const Args &args, const path &log) {
    // No shell, user PATH, GH_HOST, GH_TOKEN or custom trust roots.
    std::wstring env;
    for (auto key : {L"APPDATA", L"LOCALAPPDATA", L"ProgramData", L"ProgramFiles", L"SystemRoot",
                     L"TEMP", L"TMP", L"USERPROFILE"}) {
        if (auto s = _wgetenv(key))
            env += std::wstring(key) + L"=" + s + wchar_t{};
    }
    for (auto item : {L"GH_HOST=github.com", L"GH_PROMPT_DISABLED=1", L"GH_NO_UPDATE_NOTIFIER=1",
                      L"GH_NO_EXTENSION_UPDATE_NOTIFIER=1", L"NO_COLOR=1", L"GH_PAGER=cat"})
        env += std::wstring(item) + wchar_t{};
    std::wstring line = L"\"" + program.wstring() + L"\"";
    for (const auto &arg : args) {
        insist(arg.find_first_of("\"\r\n") == string::npos);
        line += L" \"" + fs::u8path(arg).wstring() + L"\"";
    }
    SECURITY_ATTRIBUTES attrs{sizeof(attrs), nullptr, TRUE};
    HANDLE output =
        CreateFileW(log.c_str(), GENERIC_WRITE, 0, &attrs, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (output == INVALID_HANDLE_VALUE)
        return false;
    HANDLE null = CreateFileW(L"NUL", GENERIC_WRITE | GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              &attrs, OPEN_EXISTING, 0, nullptr);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdOutput = output;
    startup.hStdInput = startup.hStdError = null;
    PROCESS_INFORMATION child{};
    BOOL started = CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, TRUE,
                                  CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT, env.data(), dir.c_str(),
                                  &startup, &child);
    CloseHandle(output);
    if (null != INVALID_HANDLE_VALUE)
        CloseHandle(null);
    if (!started)
        return false;
    CloseHandle(child.hThread);
    DWORD code = 1;
    if (WaitForSingleObject(child.hProcess, 180000) == WAIT_OBJECT_0)
        GetExitCodeProcess(child.hProcess, &code);
    else {
        TerminateProcess(child.hProcess, 1);
        WaitForSingleObject(child.hProcess, 5000);
    }
    CloseHandle(child.hProcess);
    return code == 0;
}
#else
inline path base() {
    const char *home = std::getenv("HOME");
    const char *data = std::getenv("XDG_DATA_HOME");
    path p = data && *data == '/' ? path(data) : path(home ? home : "") / ".local/share";
    insist(p.is_absolute(), "Cannot find the user data directory.");
    return p / "openbhd/releases";
}
inline path cli() { return fs::is_regular_file("/usr/bin/gh") ? "/usr/bin/gh" : "/usr/local/bin/gh"; }
inline bool run(const path &program, const path &dir, const Args &args, const path &log) {
    Args env{"PATH=/usr/bin:/bin",
             "GH_HOST=github.com",
             "GH_PROMPT_DISABLED=1",
             "GH_NO_UPDATE_NOTIFIER=1",
             "GH_NO_EXTENSION_UPDATE_NOTIFIER=1",
             "NO_COLOR=1",
             "GH_PAGER=cat"};
    for (auto key : {"HOME", "XDG_CONFIG_HOME", "XDG_RUNTIME_DIR", "DBUS_SESSION_BUS_ADDRESS"})
        if (auto s = std::getenv(key))
            env.emplace_back(string(key) + "=" + s);
    auto pointers = [](Args &list) {
        std::vector<char *> ptr;
        for (auto &item : list)
            ptr.push_back(item.data());
        ptr.push_back(nullptr);
        return ptr;
    };
    Args command{program.string()};
    command.insert(command.end(), args.begin(), args.end());
    auto argv = pointers(command), envp = pointers(env);
    posix_spawn_file_actions_t actions;
    if (posix_spawn_file_actions_init(&actions))
        return false;
    pid_t pid = -1;
    int error = posix_spawn_file_actions_addchdir_np(&actions, dir.c_str()) ||
                posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0) ||
                posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0) ||
                posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, log.c_str(),
                                                 O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600) ||
                posix_spawn(&pid, program.c_str(), &actions, nullptr, argv.data(), envp.data());
    posix_spawn_file_actions_destroy(&actions);
    if (error)
        return false;
    auto limit = std::chrono::steady_clock::now() + std::chrono::minutes(3);
    for (;;) {
        int status = 0;
        auto got = waitpid(pid, &status, WNOHANG);
        if (got == pid)
            return WIFEXITED(status) && WEXITSTATUS(status) == 0;
        if (got < 0 && errno != EINTR)
            return false;
        if (std::chrono::steady_clock::now() > limit) {
            kill(pid, SIGKILL);
            while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {
            }
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
    }
}
#endif

struct GitHub {
    string operator()(const path &work, Args args, const char *failure) const {
        auto program = cli();
        insist(fs::is_regular_file(program), "Install GitHub CLI and run gh auth login first.");
        auto log = work / "result.txt";
        insist(run(program, work, args, log), failure);
        ordinary(log, false);
        insist(fs::file_size(log) <= 8192, "Unexpected GitHub response.");
        std::ifstream input(log);
        string result((std::istreambuf_iterator<char>(input)), {});
        input.close();
        fs::remove(log);
        return result;
    }
};
} // namespace updates
