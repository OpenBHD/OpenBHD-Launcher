#pragma once
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <stdexcept>
#include <sys/random.h>
#include <sys/stat.h>
#include <unistd.h>

namespace ob {
// Resolve a configured root once. Open each component relative to a pinned
// directory, then accept only single component names for operations below it.
class Directory {
    int fd = -1;

    static void validate(const std::string &name) {
        if (name.empty() || name == "." || name == ".." ||
            name.find_first_of("/\0", 0, 2) != std::string::npos)
            throw std::runtime_error("Invalid directory entry");
    }

    static int descend(int parent, const std::string &name, bool create) {
        validate(name);
        constexpr int flags = O_DIRECTORY | O_PATH | O_NOFOLLOW | O_CLOEXEC;
        int child = openat(parent, name.c_str(), flags);
        if (child < 0 && create && errno == ENOENT) {
            if (mkdirat(parent, name.c_str(), 0755) && errno != EEXIST)
                throw std::system_error(errno, std::generic_category(), "Cannot create directory");
            child = openat(parent, name.c_str(), flags);
        }
        if (child < 0 && (create || errno != ENOENT))
            throw std::system_error(errno, std::generic_category(), "Cannot open directory");
        return child;
    }

    explicit Directory(int child) : fd(child) {}

  public:
    Directory(const Directory &) = delete;
    Directory &operator=(const Directory &) = delete;
    ~Directory() {
        if (fd >= 0)
            close(fd);
    }
    explicit Directory(const std::filesystem::path &path, bool create = false) {
        namespace fs = std::filesystem;
        if (!path.is_absolute() || path.native().find('\0') != std::string::npos)
            throw std::runtime_error("Expected an absolute path");
        const auto resolved = fs::weakly_canonical(path);
        if (!resolved.is_absolute() || resolved == resolved.root_path())
            throw std::runtime_error("Choose a dedicated directory");
        Directory current(open("/", O_DIRECTORY | O_PATH | O_CLOEXEC));
        if (current.fd < 0)
            throw std::system_error(errno, std::generic_category());
        for (const auto &part : resolved.relative_path()) {
            if (part.empty())
                continue;
            int next = descend(current.fd, part.string(), create);
            if (next < 0)
                return;
            close(current.fd);
            current.fd = next;
        }
        std::swap(fd, current.fd);
    }

    int get() const { return fd; }
    Directory child(const std::string &name, bool create = false) const {
        return Directory(fd < 0 ? -1 : descend(fd, name, create));
    }
    bool regular(const std::string &name) const {
        validate(name);
        if (fd < 0)
            return false;
        struct stat st{};
        if (fstatat(fd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW)) {
            if (errno == ENOENT)
                return false;
            throw std::system_error(errno, std::generic_category());
        }
        if (!S_ISREG(st.st_mode))
            throw std::runtime_error("Expected a regular file: " + name);
        return true;
    }
    void remove(const std::string &name) const {
        if (regular(name) && unlinkat(fd, name.c_str(), 0))
            throw std::system_error(errno, std::generic_category());
    }
    void publish(const std::string &name, const std::string &data) const {
        regular(name);
        uint64_t suffix = 0;
        if (getrandom(&suffix, sizeof suffix, 0) != sizeof suffix)
            throw std::runtime_error("Cannot reserve temporary file");
        auto temp = ".openbhd-" + std::to_string(suffix);
        int file =
            openat(fd, temp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (file < 0)
            throw std::system_error(errno, std::generic_category());
        size_t pos = 0;
        while (pos < data.size()) {
            auto n = write(file, data.data() + pos, data.size() - pos);
            if (n < 0 && errno == EINTR)
                continue;
            if (n <= 0)
                break;
            pos += size_t(n);
        }
        bool written = pos == data.size() && !fsync(file);
        if (close(file) || !written || renameat(fd, temp.c_str(), fd, name.c_str())) {
            unlinkat(fd, temp.c_str(), 0);
            throw std::runtime_error("Cannot publish " + name);
        }
    }
};
} // namespace ob
