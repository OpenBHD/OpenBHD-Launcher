#pragma once
#include <functional>
#include <memory>
#include <string>

namespace ob {
class Desktop {
    struct Bus;
    std::unique_ptr<Bus> bus;

  public:
    Desktop();
    ~Desktop();
    bool secondary() const;
    bool tray() const;
    bool browse();
    int fd() const;
    short events() const;
    int timeout() const;
    void dispatch();
    std::function<void()> restore, quit, changed, fallback;
    std::function<void(std::string)> selected;
};

void installDesktop(bool remove);
} // namespace ob
