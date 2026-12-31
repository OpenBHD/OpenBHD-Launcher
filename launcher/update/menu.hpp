#pragma once
#include "install.hpp"

namespace updates {
inline string label(Product product) {
    auto found = installed(product, base(), false);
    auto version = found.tag.empty() ? string("Not installed") : found.tag;
    if (product == Launcher &&
        (found.tag.empty() || updates::version(found.tag) < updates::version(OPENBHD_VERSION)))
        version = OPENBHD_VERSION;
    return string(packages[product].label) + "    " + version;
}
#ifdef _WIN32
inline std::wstring wide(const string &text) { return std::wstring(text.begin(), text.end()); }

// Hand off before acquiring the single-instance mutex. Never overwrite a running executable.
inline bool handoff() {
    try {
        auto target = launcher();
        wchar_t current[32768]{};
        if (target.empty() || !GetModuleFileNameW(nullptr, current, 32768) ||
            fs::equivalent(current, target))
            return false;
        PROCESS_INFORMATION child{};
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        std::wstring line = GetCommandLineW();
        if (CreateProcessW(target.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr,
                           &startup, &child)) {
            CloseHandle(child.hThread);
            CloseHandle(child.hProcess);
            return true;
        }
    } catch (...) {
        // A moved or damaged managed installation must not lock out the original launcher.
    }
    return false;
}
#endif
} // namespace updates
