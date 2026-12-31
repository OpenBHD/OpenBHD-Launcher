#pragma once
#include <winsock2.h>
#include <ws2tcpip.h>
#include <array>
#include <optional>
#include <string>
#include <vector>
#include <algorithm>
#include <stdexcept>

namespace sessions {
using std::wstring;
struct Session {
    wstring address, name;
    int players, limit, ping;
    bool full() const { return players >= limit; }
};
// LAN IP > Search on 1.4.0.20. No NovaWorld or account traffic.
constexpr unsigned char query[28] = {0xa0, 0xf1, 0x88, 0xce, 0x10, 0x10, 0x18, 0, 0, 0, 0, 0, 0, 0,
                                     0,    0,    0,    0,    0,    0,    0,    0, 0, 0, 4, 0, 1, 0};
constexpr int port = 17479;
inline std::optional<Session> parse(const unsigned char *packet, int length, const wstring &address,
                                    int ping) {
    if (length != 288 || packet[4] != 0x11 || packet[5] != 0x10 || packet[6] != 0x1d || packet[7] != 1)
        return {};
    auto field = [&](int i) {
        unsigned val = 0;
        memcpy(&val, packet + i, 4);
        return val;
    };
    if (field(268) != 2 || !field(36) || field(36) > 256 || field(40) > field(36))
        return {};
    wstring name;
    for (int i = 44; i < 108 && packet[i]; i++) {
        if (packet[i] < 32 || packet[i] == 127)
            return {};
        name += wchar_t(packet[i]);
    }
    if (name.empty())
        return {};
    return Session{address, name, int(field(40)), int(field(36)), ping};
}
struct Socket {
    SOCKET handle = INVALID_SOCKET;
    Socket() {
        WSADATA data{};
        if (WSAStartup(MAKEWORD(2, 2), &data))
            throw wstring(L"Windows networking is unavailable.");
        handle = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (handle == INVALID_SOCKET) {
            WSACleanup();
            throw wstring(L"Cannot open a LAN socket.");
        }
    }
    ~Socket() {
        closesocket(handle);
        WSACleanup();
    }
};
inline std::vector<Session> search(const wstring &target = L"") {
    Socket sock;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = INADDR_BROADCAST;
    if (!target.empty() && InetPtonW(AF_INET, target.c_str(), &addr.sin_addr) != 1)
        throw wstring(L"Invalid session address.");
    BOOL enabled = TRUE;
    setsockopt(sock.handle, SOL_SOCKET, SO_BROADCAST, (char *)&enabled, sizeof enabled);
    std::vector<Session> result;
    auto start = GetTickCount64();
    if (sendto(sock.handle, (const char *)query, sizeof query, 0, (sockaddr *)&addr, sizeof addr) ==
        SOCKET_ERROR)
        throw wstring(L"LAN search failed. Check the network and firewall.");
    while (GetTickCount64() - start < 1300 && result.size() < 128) {
        fd_set set;
        FD_ZERO(&set);
        FD_SET(sock.handle, &set);
        timeval timeout{0, 90000};
        int ready = select(0, &set, nullptr, nullptr, &timeout);
        if (ready < 0)
            break;
        if (!ready)
            continue;
        sockaddr_in from{};
        int size = sizeof from;
        unsigned char data[512]{};
        int n = recvfrom(sock.handle, (char *)data, sizeof data, 0, (sockaddr *)&from, &size);
        if (n < 0)
            break;
        wchar_t ip[INET_ADDRSTRLEN]{};
        if (from.sin_port != htons(port) || !InetNtopW(AF_INET, &from.sin_addr, ip, INET_ADDRSTRLEN))
            continue;
        if (!target.empty() && ip != target)
            continue;
        auto s = parse(data, n, ip, int(GetTickCount64() - start));
        if (s && std::none_of(result.begin(), result.end(),
                              [&](auto &item) { return item.address == ip; })) {
            result.push_back(*s);
            if (!target.empty())
                break;
        }
    }
    std::sort(result.begin(), result.end(), [](auto &a, auto &b) { return a.ping < b.ping; });
    return result;
}
} // namespace sessions
