#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
#include <cerrno>
#endif

namespace updates {
namespace fs = std::filesystem;
using fs::path;
using std::string;
using Args = std::vector<string>;
constexpr uint64_t limit = 512ull * 1024 * 1024;
inline void insist(bool condition, const char *why = "Invalid or unsupported release ZIP.") {
    if (!condition)
        throw std::runtime_error(why);
}
inline void ordinary(const path &p, bool directory) {
    auto type = fs::symlink_status(p).type();
    insist(type == (directory ? fs::file_type::directory : fs::file_type::regular),
           "Update path contains a link or unexpected file.");
#ifdef _WIN32
    auto attrs = GetFileAttributesW(p.c_str());
    insist(attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_REPARSE_POINT),
           "Update path contains a junction.");
#endif
    if (!directory)
        insist(fs::hard_link_count(p) == 1, "Linked file in update directory.");
}

inline bool validName(const string &name) {
    if (name.empty() || name.size() > 120 || name.front() == ' ' || name.back() == '.' ||
        name.back() == ' ')
        return false;
    if (name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._ +@-") !=
        string::npos)
        return false;
    string stem = name.substr(0, name.find('.'));
    for (auto &c : stem)
        if (c >= 'a' && c <= 'z')
            c -= 'a' - 'A';
    if (stem == "CON" || stem == "AUX" || stem == "PRN" || stem == "NUL")
        return false;
    return !(stem.size() == 4 && (stem.substr(0, 3) == "COM" || stem.substr(0, 3) == "LPT") &&
             stem.back() >= '0' && stem.back() <= '9');
}

// Exclusively create each output, even if its name changed since the directory check.
class NewFile {
#ifdef _WIN32
    HANDLE handle = INVALID_HANDLE_VALUE;
#else
    int handle = -1;
#endif
  public:
    explicit NewFile(const path &file) {
#ifdef _WIN32
        handle = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                             FILE_ATTRIBUTE_NORMAL, nullptr);
        insist(handle != INVALID_HANDLE_VALUE, "Cannot create release file.");
#else
        handle = ::open(file.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
        insist(handle >= 0, "Cannot create release file.");
#endif
    }
    NewFile(const NewFile &) = delete;
    NewFile &operator=(const NewFile &) = delete;
    void write(const string &block) {
#ifdef _WIN32
        DWORD n = 0;
        insist(WriteFile(handle, block.data(), DWORD(block.size()), &n, nullptr) && n == block.size(),
               "Cannot write release file.");
#else
        size_t at = 0;
        while (at < block.size()) {
            auto n = ::write(handle, block.data() + at, block.size() - at);
            if (n < 0 && errno == EINTR)
                continue;
            insist(n > 0, "Cannot write release file.");
            at += size_t(n);
        }
#endif
    }
    bool finish() noexcept {
#ifdef _WIN32
        auto old = handle;
        handle = INVALID_HANDLE_VALUE;
        return old == INVALID_HANDLE_VALUE || CloseHandle(old);
#else
        int old = handle;
        handle = -1;
        return old < 0 || ::close(old) == 0;
#endif
    }
    ~NewFile() { finish(); }
};

// ZIP_STORED only. Match every local header to the central directory in order,
// allow no extra records, comments, encryption, links, directories or aliases.
struct Archive {
    std::ifstream input;
    uint64_t length;
    explicit Archive(const path &file) : input(file, std::ios::binary), length(fs::file_size(file)) {
        insist(input && length >= 22 && length <= limit);
    }
    string read(uint64_t offset, size_t n) {
        insist(offset <= length && n <= length - offset);
        input.seekg(offset);
        string data(n, 0);
        insist(bool(input.read(data.data(), n)));
        return data;
    }
    static uint32_t word(const string &b, size_t pos) {
        return uint8_t(b.at(pos)) | (uint32_t(uint8_t(b.at(pos + 1))) << 8);
    }
    static uint32_t dword(const string &b, size_t pos) {
        return word(b, pos) | (word(b, pos + 2) << 16);
    }
    static uint32_t crc(uint32_t value, const string &block) {
        static constexpr auto table = [] {
            std::array<uint32_t, 256> t{};
            for (uint32_t i = 0; i < 256; ++i) {
                uint32_t n = i;
                for (int j = 0; j < 8; ++j)
                    n = (n >> 1) ^ ((n & 1) ? 0xedb88320u : 0);
                t[i] = n;
            }
            return t;
        }();
        for (unsigned char c : block)
            value = (value >> 8) ^ table[(value ^ c) & 255];
        return value;
    }
    static path destination(path root, const string &relative) {
        size_t start = 0;
        for (;;) {
            auto end = relative.find('/', start);
            string part = relative.substr(start, end - start);
            insist(validName(part), "Unsafe path in release ZIP.");
            root /= part;
            if (end == string::npos)
                return root;
            fs::create_directory(root);
            ordinary(root, true);
            start = end + 1;
        }
    }
    void extract(const path &stage, const string &prefix) {
        ordinary(stage, true);
        auto footer = read(length - 22, 22);
        const auto count = word(footer, 10);
        uint64_t index = dword(footer, 16), data = 0;
        const auto boundary = index;
        insist(dword(footer, 0) == 0x06054b50 && !dword(footer, 4) && !word(footer, 20) && count &&
               count <= 4096 && word(footer, 8) == count && index + dword(footer, 12) == length - 22);
        std::set<string> names;
        for (unsigned i = 0; i < count; ++i) {
            auto header = read(index, 46);
            const auto size = dword(header, 24), n = word(header, 28), attr = dword(header, 38);
            const auto mode = attr >> 16;
            insist(dword(header, 0) == 0x02014b50 && !(word(header, 8) & ~0x800u) && !word(header, 10) &&
                   dword(header, 20) == size && n && n <= 240 && !word(header, 30) &&
                   !word(header, 32) && !word(header, 34) && !(attr & 0x418) &&
                   (!(mode & 0170000) || (mode & 0170000) == 0100000) && dword(header, 42) == data);
            string name = read(index + 46, n);
            index += 46 + n;
            auto local = read(data, 30);
            insist(dword(local, 0) == 0x04034b50 && local.substr(4, 24) == header.substr(6, 24) &&
                   !word(local, 28) && read(data + 30, n) == name && name.rfind(prefix + "/", 0) == 0);
            data += 30 + n;
            insist(data + size <= boundary);
            auto relative = name.substr(prefix.size() + 1);
            string key = relative;
            for (auto &c : key)
                if (c >= 'A' && c <= 'Z')
                    c += 'a' - 'A';
            insist(names.insert(key).second);
            path dest = destination(stage, relative);
            insist(fs::symlink_status(dest).type() == fs::file_type::not_found);
            NewFile out(dest);
            uint32_t checksum = ~0u;
            for (size_t left = size; left;) {
                auto block = read(data, std::min<size_t>(65536, left));
                checksum = crc(checksum, block);
                out.write(block);
                left -= block.size();
                data += block.size();
            }
            insist(out.finish() && ~checksum == dword(header, 16), "Release ZIP checksum or write failed.");
            ordinary(dest, false);
#ifndef _WIN32
            bool executable = (mode & 0111) || relative == "OpenBHD" ||
                              relative == "dist/native/BHD64" || relative == "dist/openbhd-host" ||
                              relative == "dist/OpenBHD-Editor";
            insist(chmod(dest.c_str(), executable ? 0700 : 0600) == 0);
#endif
        }
        insist(index == length - 22 && data == boundary);
    }
};
} // namespace updates
