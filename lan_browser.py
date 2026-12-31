"""Black Hawk Down 1.4.0.20 retail LAN co-op discovery. See launcher/sessions.hpp."""
from dataclasses import dataclass
from ipaddress import IPv4Address
import socket
from struct import unpack_from
from time import monotonic


PORT = 17479
QUERY = bytes.fromhex("a0 f1 88 ce 10 10 18 00") + bytes(16) + bytes.fromhex("04 00 01 00")


@dataclass(frozen=True)
class Session:
    address: str
    name: str
    players: int
    limit: int
    ping: int

    @property
    def full(self):
        return self.players >= self.limit


def parse(packet: bytes, address: str, ping: int) -> Session | None:
    if len(packet) != 288 or packet[4:8] != b"\x11\x10\x1d\x01":
        return None
    limit, players = unpack_from("<II", packet, 36)
    if not 1 <= limit <= 256 or players > limit or unpack_from("<I", packet, 268)[0] != 2:
        return None
    name = packet[44:108].partition(b"\0")[0].decode("latin-1")
    if not name.strip() or not name.isprintable():
        return None
    return Session(address, name, players, limit, ping)


def search(target: str = "", timeout: float = 1.3) -> list[Session]:
    """Send one query. Call off the UI thread. Empty target means LAN broadcast."""
    if not 0 < timeout <= 5:
        raise ValueError("LAN timeout must be positive and at most five seconds.")
    destination = str(IPv4Address(target)) if target else "255.255.255.255"
    found = {}
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        if not target:
            sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        sock.settimeout(timeout)
        start = monotonic()
        sock.sendto(QUERY, (destination, PORT))
        while len(found) < 128:
            remaining = start + timeout - monotonic()
            if remaining <= 0:
                break
            sock.settimeout(remaining)
            try:
                # A larger buffer prevents accepting a truncated oversized packet.
                packet, (address, port) = sock.recvfrom(65535)
            except TimeoutError:
                break
            if port != PORT or (target and address != destination) or address in found:
                continue
            session = parse(packet, address, int(1000 * (monotonic() - start)))
            if session:
                found[address] = session
                if target:
                    break
    return sorted(found.values(), key=lambda item: item.ping)
