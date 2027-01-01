// Check the distribution with the same decoder used for installation.
#include "../launcher/update/zip.hpp"
#include <iostream>

namespace {
using namespace updates;
void check(const path &zip, const path &stage) {
    string name = zip.filename().string();
    bool linuxBuild = false;
    for (const string suffix : {"-Linux-x64.zip", "-Windows-x64.zip"}) {
        if (name.size() <= suffix.size() || name.compare(name.size() - suffix.size(), suffix.size(), suffix))
            continue;
        linuxBuild = suffix == "-Linux-x64.zip";
        name.resize(name.size() - suffix.size());
        break;
    }
    insist(name != zip.filename().string(), "Expected a platform update ZIP.");
    insist(fs::create_directory(stage));
    Archive(zip).extract(stage, name);
    auto require = [&](const string &file, bool program = false) {
        const auto dest = stage / file;
        ordinary(dest, false);
        insist(fs::file_size(dest), "Empty file in distribution.");
        if (program && linuxBuild)
            insist((fs::status(dest).permissions() & fs::perms::owner_exec) != fs::perms::none,
                   "Missing executable bit.");
    };
    if (name == "OpenBHD-Editor") {
        require(linuxBuild ? "dist/OpenBHD-Editor" : "dist/OpenBHD-Editor.exe", true);
        require(linuxBuild ? "LICENSE" : "dist/SDL3.dll");
    } else if (name == "OpenBHD") {
        require(linuxBuild ? "dist/native/BHD64" : "dist/native/BHD64.exe", true);
        require(linuxBuild ? "dist/native/finishes.bin" : "dist/native/SDL3.dll");
    } else if (name == "OpenBHD-Launcher") {
        require("OpenBHD.exe");
        require("Borderless.exe");
        if (linuxBuild) {
            require("OpenBHD", true);
            require("menu.png");
        }
    } else if (name == "OpenBHD-Server") {
        require("server.py");
        require(linuxBuild ? "dist/openbhd-host" : "dist/openbhd-host.exe", true);
        if (linuxBuild)
            require("systemd/openbhd-server@.service");
    } else {
        throw std::runtime_error("Unexpected package name.");
    }
}
} // namespace

int main(int argc, char **argv) {
    if (argc < 3)
        return 2;
    for (int i = 2; i < argc; ++i) {
        try {
            check(argv[i], std::filesystem::path(argv[1]) / std::to_string(i));
            std::cout << std::filesystem::path(argv[i]).filename() << " passed\n";
        } catch (const std::exception &e) {
            std::cerr << argv[i] << " failed: " << e.what() << '\n';
            return 1;
        }
    }
}
