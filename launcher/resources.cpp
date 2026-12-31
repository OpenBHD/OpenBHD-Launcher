// Host-side generator. Run inside the private build directory.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <openssl/sha.h>
#include <regex>
#include <set>
#include <vector>

namespace fs = std::filesystem;
using std::string;

static std::ofstream output(const fs::path &path) {
    std::ofstream stream(path, std::ios::binary);
    stream.exceptions(std::ios::badbit | std::ios::failbit);
    return stream;
}
static string readFile(const fs::path &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in)
        throw std::runtime_error("Cannot read " + path.string());
    return string(std::istreambuf_iterator<char>(in), {});
}
static void icon() {
    auto out = output("coop.ico");
    auto word = [&](unsigned n) {
        out.put(char(n));
        out.put(char(n >> 8));
    };
    auto dword = [&](unsigned n) {
        word(n);
        word(n >> 16);
    };
    // Single 32-bit icon with one bottom-up bitmap and an opaque mask.
    word(0);
    word(1);
    word(1);
    word(32 * 256 + 32);
    word(0);
    word(1);
    word(32);
    dword(40 + 4096 + 128);
    dword(22);
    dword(40);
    dword(32);
    dword(64);
    word(1);
    word(32);
    dword(0);
    dword(4096);
    for (int i = 0; i < 4; ++i)
        dword(0);
    for (int y = 31; y >= 0; --y)
        for (int x = 0; x < 32; ++x) {
            double a = std::abs(x - 15.5), b = std::abs(y - 15.5), r = a * a + b * b;
            auto outer = std::max(a, b);
            bool mark =
                (64 < r && r < 100) || (std::min(a, b) < 1 && 6 < outer && outer < 14) || outer < 2;
            dword(mark ? 0xfff3b650 : 0xff202a2a);
        }
    for (int i = 0; i < 32; ++i)
        dword(0);
    out.close();
}

static string digest(const string &data) {
    std::array<unsigned char, SHA256_DIGEST_LENGTH> bytes{};
    if (!SHA256(reinterpret_cast<const unsigned char *>(data.data()), data.size(), bytes.data()))
        throw std::runtime_error("Cannot compute resource revision.");
    return string(reinterpret_cast<const char *>(bytes.data()), bytes.size());
}
static string lower(string name) {
    for (auto &c : name)
        if (c >= 'A' && c <= 'Z')
            c += 32;
    return name;
}
static std::vector<fs::path> sorted(const fs::path &root, bool mods) {
    static const std::regex valid("[A-Za-z0-9_][A-Za-z0-9 _.-]*");
    static const std::regex reserved("con|prn|aux|nul|com[0-9]|lpt[0-9]");
    std::set<string> seen;
    std::vector<fs::path> result;
    for (auto &entry : fs::directory_iterator(root)) {
        const auto &path = entry.path();
        if (mods && !fs::exists(path / "Files"))
            continue;
        auto key = lower(path.filename().string());
        if (entry.is_symlink() || key.size() > 255 || !std::regex_match(key, valid) ||
            key.back() == ' ' || key.back() == '.' ||
            std::regex_match(key.substr(0, key.find('.')), reserved) || !seen.insert(key).second)
            throw std::runtime_error("Unsafe or duplicate name: " + path.string());
        result.push_back(path);
    }
    std::sort(result.begin(), result.end());
    return result;
}
static std::set<string> extensions(const fs::path &header) {
    auto source = readFile(header);
    const string marker = "extensions = {";
    auto start = source.find(marker);
    if (start == string::npos)
        throw std::runtime_error("Missing mod extensions.");
    auto end = source.find("};", start);
    if (end == string::npos)
        throw std::runtime_error("Incomplete mod extensions.");
    const std::regex ext("L\"(\\.[a-zA-Z0-9_]+)\"");
    std::set<string> result;
    for (std::sregex_iterator it(source.begin() + start, source.begin() + end, ext), last; it != last;
         ++it)
        result.insert((*it)[1]);
    if (result.empty())
        throw std::runtime_error("No supported mod extensions.");
    return result;
}
int main(int argc, char **argv) try {
    if (argc != 3)
        throw std::runtime_error("Usage: resources MOD_DIRECTORY MODS_HEADER");
    const char *env = std::getenv("BHD_VERSION");
    string version = env ? env : "development";
    if (version.size() > 32 ||
        !std::regex_match(version, std::regex(R"(development|v\d+\.\d+\.\d+(-[a-zA-Z0-9.]+)?)")))
        throw std::runtime_error("Invalid release version.");
    auto allowed = extensions(argv[2]);
    icon();
    auto header = output("bundle.h"), resources = output("bundle.rc");
    string revision;
    for (auto file : {"recipe.h", "Spectator.html", "spectator.js"})
        revision += digest(readFile(file));
    header << "constexpr wchar_t versionLabel[] = L\"" << version
           << "\";\nconstexpr char campaignRevision[] = \"";
    for (unsigned char c : digest(revision))
        header << std::hex << std::setw(2) << std::setfill('0') << int(c);
    header << std::dec
           << "\";\nstruct Resource { const wchar_t *mod, *file; int id; };\n"
              "static const vector<Resource> bundled = {\n";
    int id = 200;
    for (const auto &mod : sorted(argv[1], true)) {
        auto folder = mod / "Files";
        auto key = lower(mod.filename().string());
        if (key == "campaign co-op" || key == "weapons overhaul" || key == "vulkan renderer" ||
            fs::is_symlink(folder) || !fs::is_directory(folder) || fs::is_empty(folder))
            throw std::runtime_error("Invalid mod: " + mod.string());
        for (const auto &file : sorted(folder, false)) {
            if (!fs::is_regular_file(file) || !allowed.count(lower(file.extension().string())) ||
                id > 65535)
                throw std::runtime_error("Unsupported resource: " + file.string());
            fs::copy_file(file, "data" + std::to_string(id), fs::copy_options::overwrite_existing);
            resources << id << " RCDATA \"data" << id << "\"\n";
            header << "    {L\"" << mod.filename().string() << "\", L\"" << file.filename().string()
                   << "\", " << id << "},\n";
            ++id;
        }
    }
    header << "};\n";
    resources.close();
    header.close();
    return 0;
} catch (const std::exception &ex) {
    std::cerr << ex.what() << '\n';
    return 1;
}
