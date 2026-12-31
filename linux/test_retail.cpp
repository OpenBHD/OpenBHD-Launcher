#include "retail.hpp"
#include <arpa/inet.h>
#include <cassert>
#include <cmath>
#include <fstream>
#include <future>
#include <iostream>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace ob::retail;
using std::string;
template <class F> static void reject(F fn) {
    try {
        fn();
    } catch (const std::exception &) {
        return;
    }
    throw std::runtime_error("Expected invalid input to be rejected.");
}

static void mods(const fs::path &game) {
    std::ofstream(game / "dfbhd.exe") << "stub";
    assert(get_resolution(game) == "desktop");
    assert(!fs::exists(game / "BHDMods"));
    auto external = game / "external";
    fs::create_directory(external);
    std::ofstream(external / "resolution.txt") << "desktop";
    fs::create_directory_symlink(external, game / "BHDMods");
    reject([&] { get_resolution(game); });
    reject([&] { set_resolution(game, "1920x1080"); });
    fs::remove(game / "BHDMods");
    fs::create_directory(game / "BHDMods");
    auto link = game / "BHDMods" / "resolution.txt";
    fs::create_symlink(external / "resolution.txt", link);
    reject([&] { get_resolution(game); });
    reject([&] { set_resolution(game, "1920x1080"); });
    assert(fs::is_symlink(link) && fs::file_size(external / "resolution.txt") == 7);
    fs::remove(link);
    auto root = mod_folder(game), config = root.parent_path() / "enabled.txt",
         files = root / "Desert" / "Files";
    auto saved = [&] {
        std::ifstream in(config);
        return string(std::istreambuf_iterator<char>(in), {});
    };
    fs::create_directories(files);
    std::ofstream(files / "shade.txt") << "sand";
    std::ofstream(config) << "BHD Mods 1\n";
    assert(toggle(game, "Desert").back().enabled);
    assert(saved() == "BHD Mods 1\nDesert\n");
    assert(!toggle(game, "Desert").back().enabled);
    reject([&] { toggle(game, "Desert\nOther"); });
    set_resolution(game, "1920x1080");
    assert(get_resolution(game) == "1920x1080");
    reject([&] { set_resolution(game, "100x100"); });
    fs::remove(config);
    fs::create_symlink(game / "dfbhd.exe", config);
    reject([&] { catalog(game); });
    fs::remove(config);
    std::ofstream(config) << string(65537, 'a');
    reject([&] { catalog(game); });
    std::ofstream(config) << "BHD Mods 1\n";
    fs::create_symlink(game / "dfbhd.exe", files / "hidden.txt");
    reject([&] { toggle(game, "Desert"); });
    fs::remove(files / "hidden.txt");
    std::ofstream(files / "invalid.dll") << "x";
    reject([&] { toggle(game, "Desert"); });
    fs::remove(files / "invalid.dll");
    toggle(game, "Desert");
    auto second = root / "Jungle" / "Files";
    fs::create_directories(second);
    std::ofstream(second / "SHADE.TXT") << "trees";
    reject([&] { toggle(game, "Jungle"); });
    assert(saved() == "BHD Mods 1\nDesert\n");
    reject([&] { command(game, "join"); });
    reject([&] { command(game, "invalid"); });
    reject([&] { command(game, "spectator"); });
    fs::create_directories(game / "CampaignCoop" / "spectator");
    std::ofstream(game / "CampaignCoop" / "spectator" / "Spectator.html") << "ok";
    assert(command(game, "spectator").front() == "xdg-open");
    if (auto stub = std::getenv("OPENBHD_WINE_STUB")) {
        fs::copy_file(stub, game / "dfbhd.exe", fs::copy_options::overwrite_existing);
        std::ofstream(game / "shade.txt") << "stock";
        auto cmd = command(game, "play");
        assert(cmd.at(3) == "play");
        pid_t pid = fork();
        assert(pid >= 0);
        if (!pid) {
            execlp("wine", "wine", cmd[1].c_str(), cmd[2].c_str(), cmd[3].c_str(), cmd[4].c_str(),
                   nullptr);
            _exit(127);
        }
        int status;
        assert(waitpid(pid, &status, 0) == pid && status == 0);
        string original, seen;
        std::ifstream(game / "shade.txt") >> original;
        std::ifstream(root.parent_path() / "GameProfile" / "probe.sav") >> seen;
        assert(original == "stock" && seen == "sand");
        for (auto &entry : fs::directory_iterator(root.parent_path()))
            assert(entry.path().filename().string().rfind("Run-", 0) != 0);
    }
}

static void lan() {
    const string host = "127.0.0.1";
    string reply(288, '\0');
    reply.replace(4, 4, "\x11\x10\x1d\x01");
    reply[36] = 4;
    reply[40] = 2;
    reply[268] = 2;
    reply.replace(44, 5, "Marka");
    auto s = parse(reply, host, 42);
    assert(s && s->address == host && s->name == "Marka" && s->players == 2 && s->limit == 4 &&
           !s->full() && s->ping == 42);
    auto full = reply;
    full[40] = 4;
    assert(parse(full, host, 0)->full());
    assert(!parse(reply + "x", host, 0) && !parse(reply.substr(1), host, 0));
    for (auto [at, value] : {std::pair{4, 0}, {36, 0}, {37, 1}, {40, 5}, {44, 0}, {46, 10}, {268, 1}}) {
        auto bad = reply;
        bad[at] = char(value);
        assert(!parse(bad, host, 0));
    }
    for (auto name : {"localhost", "::1", "300.0.0.1"})
        reject([&] { search(name); });
    for (double timeout : {0., -1., double(NAN), double(INFINITY), 6.})
        reject([&] { search(host, timeout); });
    int server = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in local{};
    local.sin_family = AF_INET;
    local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    assert(bind(server, reinterpret_cast<sockaddr *>(&local), sizeof local) == 0);
    socklen_t len = sizeof local;
    assert(getsockname(server, reinterpret_cast<sockaddr *>(&local), &len) == 0);
    auto port = ntohs(local.sin_port);
    auto pending = std::async(std::launch::async, [&] { return search(host, 1.3, port); });
    pollfd p{server, POLLIN, 0};
    assert(poll(&p, 1, 2000) == 1);
    sockaddr_in peer{};
    auto to = reinterpret_cast<sockaddr *>(&peer);
    char request[512];
    assert(recvfrom(server, request, sizeof request, 0, to, &len) == 28);
    assert(string(request, 28) ==
           string("\xa0\xf1\x88\xce\x10\x10\x18\0", 8) + string(16, 0) + string("\4\0\1\0", 4));
    int other = socket(AF_INET, SOCK_DGRAM, 0);
    sendto(other, full.data(), full.size(), 0, to, len);
    close(other);
    sendto(server, full.c_str(), full.size() + 1, 0, to, len);
    sendto(server, reply.data(), reply.size(), 0, to, len);
    auto result = pending.get();
    assert(result.size() == 1 && result[0].name == "Marka" && !result[0].full());
    assert(search(host, .05, port).empty());
    close(server);
}

int main() {
    char tmp[] = "/tmp/OpenBHD retail.XXXXXX";
    if (!mkdtemp(tmp))
        return 1;
    struct Scratch {
        fs::path dir;
        ~Scratch() { fs::remove_all(dir); }
    } scratch{tmp};
    mods(tmp);
    lan();
    std::cout << "Retail mod and LAN tests passed\n";
}
