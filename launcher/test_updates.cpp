// Keep the test version fixed independently of production tags.
#ifdef OPENBHD_VERSION
#undef OPENBHD_VERSION
#endif
#include "update/menu.hpp"
#include <cassert>
#include <iostream>

using namespace updates;

static void append(string &s, uint32_t value, int n = 4) {
    for (int i = 0; i < n; ++i)
        s.push_back(char(value >> (8 * i)));
}
static string zip(const Args &names, bool link = false) {
    string local, central;
    for (const auto &file : names) {
        string data = "fixture";
        string shared;
        append(shared, 20, 2);
        shared.append(8, 0);
        append(shared, ~Archive::crc(~0u, data));
        append(shared, data.size());
        append(shared, data.size());
        append(shared, file.size(), 2);
        append(shared, 0, 2);
        append(central, 0x02014b50);
        append(central, 0x0314, 2);
        central += shared;
        central.append(6, 0);
        append(central, link ? 0120777u << 16 : 0100644u << 16);
        append(central, local.size());
        central += file;
        append(local, 0x04034b50);
        local += shared + file + data;
    }
    string footer;
    append(footer, 0x06054b50);
    append(footer, 0);
    append(footer, names.size(), 2);
    append(footer, names.size(), 2);
    append(footer, central.size());
    append(footer, local.size());
    append(footer, 0, 2);
    return local + central + footer;
}
template <class F> void fails(F action) {
    try {
        action();
    } catch (const std::exception &) {
        return;
    }
    throw std::runtime_error("Rejected input unexpectedly accepted");
}
struct Fixture {
    Product product;
    string archive, tag = "v1.2.3";
    int failure = 0;
    int calls = 0;
    explicit Fixture(Product p) : product(p) {
        auto pkg = packages[p];
        string prefix = string(pkg.root) + "/";
        archive = zip({prefix + pkg.program, prefix + pkg.companion});
    }
    string operator()(const path &work, const Args &args, const char *message) {
        auto pkg = packages[product];
        string repo = pkg.repo, asset = pkg.asset();
        auto has = [&](const string &value) {
            return std::find(args.begin(), args.end(), value) != args.end();
        };
        if (++calls == failure)
            throw std::runtime_error(message);
        switch (calls) {
        case 1:
            assert(args.at(1) == "repos/" + repo + "/releases/latest");
            assert(args.back().find(".immutable == true") != string::npos);
            assert(args.back().find(".prerelease == false") != string::npos);
            return tag + "\n" + asset + "\t100\t" + std::to_string(archive.size()) + "\n";
        case 2:
            assert(args.at(1) == "repos/" + repo + "/commits/" + tag);
            return string(40, 'a') + "\n";
        case 3:
            assert(has("release") && has("download") && has(tag) && has(repo) && has(asset));
            std::ofstream(work / asset, std::ios::binary) << archive;
            return {};
        case 4:
            assert(has("release") && has("verify-asset") && has(tag) && has(repo) && has(asset));
            return {};
        case 5:
            assert(has("attestation") && has("verify") && has(asset) && has(repo));
            assert(has("--signer-workflow") && has(repo + "/.github/workflows/" + pkg.workflow));
            assert(has("--source-ref") && has("refs/tags/" + tag));
            assert(has("--source-digest") && has(string(40, 'a')) && has("--deny-self-hosted-runners"));
            return {};
        }
        throw std::runtime_error("Unexpected invocation");
    }
};

static void test(const path &dir) {
    assert(validName("openbhd-server@.service") && validName("openbhd-server-restart@.timer"));
    assert(~Archive::crc(~0u, "123456789") == 0xcbf43926);
    assert(version("v2.10.0") > version("v2.9.99"));
    for (auto tag : {"0.1.0", "v01.1.0", "v1.2", "v1.0.0-rc.1", "v1.0.2/other", "v1.0.1\n"})
        fails([&] { version(tag); });
    for (auto text : {"", "v1.2.3\n", "v1.2.3\na\t1\t1\na\t2\t1", "v1.2.3\na\t1\t9999999999"})
        fails([&] { metadata(text, "a"); });
    auto home = dir / "updates";
    fs::create_directory(dir / "game");
    Fixture current(Launcher);
    current.tag = OPENBHD_VERSION;
    install(Launcher, false, home, {}, current);
    assert(current.calls == 1 && installed(Launcher, home).location.empty());
    for (auto product : {Launcher, Engine, Server, MissionEditor}) {
        auto doUpdate = [&](Fixture &fixture, bool repair = false) {
            fixture.calls = 0;
            return install(product, repair, home, dir / "game", fixture);
        };
        Fixture fixture(product);
        fails([&] { install(product, false, dir / "game/releases", dir / "game", Fixture(fixture)); });
        doUpdate(fixture);
        auto prior = installed(product, home);
        assert(fixture.calls == 5 && prior.tag == "v1.2.3");
        doUpdate(fixture);
        assert(fixture.calls == 1 && installed(product, home).location == prior.location);
        fixture.tag = "v1.2.2";
        fails([&] { doUpdate(fixture, true); });
        fixture.tag = "v1.2.4";
        for (int step = 1; step <= 5; ++step) {
            fixture.failure = step;
            fails([&] { doUpdate(fixture); });
            assert(installed(product, home).location == prior.location);
        }
        fixture.failure = 0;
        doUpdate(fixture);
        auto next = installed(product, home);
        assert(next.tag == fixture.tag && fs::exists(prior.location));
        doUpdate(fixture, true);
        assert(installed(product, home).revision == 2 && fs::exists(next.location));
        fs::remove(installed(product, home).location / packages[product].companion);
        fails([&] { doUpdate(fixture); });
        doUpdate(fixture, true);
        assert(installed(product, home).revision == 3);
    }

    // A pre-existing file must survive even if it appears just before creation.
    {
        auto file = dir / "occupied";
        std::ofstream(file) << "untouched";
        fails([&] { NewFile ignored(file); });
        assert(fs::file_size(file) == 9);
    }
    Fixture bad(Engine);
    bad.tag = "v3.0.0";
    auto reject = [&](string data) {
        bad.archive = std::move(data);
        fails([&] { install(Engine, false, home, {}, Fixture(bad)); });
        assert(installed(Engine, home).tag == "v1.2.4");
        for (const auto &e : fs::directory_iterator(home / "OpenBHD"))
            assert(e.path().filename().string().front() == 'v');
    };
    const auto good = bad.archive;
    string prefix = "OpenBHD/";
    Args required{prefix + packages[Engine].program, prefix + packages[Engine].companion};
    reject(zip({required[0]}));
    reject(zip(required, true));
    for (const auto *entry :
         {"../bad", "a/../../../out", "/tmp/f", "C:/f", "a\\b", "A:stream", "con.txt", "nul", "COM1.txt",
          "dir/", "a//b", "foo.", "x ", ".", ".."}) {
        auto names = required;
        names.emplace_back(prefix + entry);
        reject(zip(names));
    }
    auto duplicate = required;
    duplicate.push_back(required.front());
    duplicate.back()[prefix.size()] = 'D';
    reject(zip(duplicate));
    auto wrong = required;
    wrong.push_back("other/file");
    reject(zip(wrong));
    reject(good.substr(0, good.size() - 1));
    auto corrupt = good;
    corrupt.at(corrupt.find("fixture")) ^= 1;
    reject(corrupt);
    auto alias = good;
    alias.at(30) = 'X';
    reject(alias);
#ifndef _WIN32
    fs::create_directory_symlink(dir / "game", dir / "link");
    fails([&] { install(Server, false, dir / "link", {}, Fixture(Server)); });
    assert(fs::is_empty(dir / "game"));
#endif
}

int main(int argc, char **argv) {
    if (argc == 2 && string(argv[1]) == "--env") {
        if (std::getenv("GH_TOKEN") || std::getenv("GH_CONFIG_DIR") || !std::getenv("GH_HOST") ||
            string(std::getenv("GH_HOST")) != "github.com")
            return 1;
        std::cout << "clean";
        return 0;
    }
    if (argc == 3) {
        Archive(fs::absolute(argv[1])).extract(fs::absolute(argv[2]), "OpenBHD-Launcher");
        return 0;
    }
    Stage work(fs::temp_directory_path());
    test(work.dir);
    auto log = work.dir / "result";
    assert(run(fs::absolute(argv[0]), work.dir, {"--env"}, log));
    string output;
    std::ifstream(log) >> output;
    assert(output == "clean");
    std::cout << "Release policy, atomic installs, safe ZIP extraction and environment checks passed\n";
}
