"""Only synthetic packet fixtures and IPv4 loopback sockets are used."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import re
import socket
from struct import pack_into
import unittest
from unittest.mock import patch

import lan_browser as lan


HOST = "127.0.0.1"


def reply(limit=4, players=2, name=b"Marka", mode=2):
    data = bytearray(288)
    data[4:8] = b"\x11\x10\x1d\x01"
    pack_into("<II", data, 36, limit, players)
    data[44:44 + len(name)] = name
    pack_into("<I", data, 268, mode)
    return bytes(data)


class Browser(unittest.TestCase):
    def test_windows_query(self):
        source = Path(__file__).with_name("launcher").joinpath("sessions.hpp").read_text()
        values = re.search(r"query\[28\]\s*=\s*\{([^}]+)\}", source)[1]
        self.assertEqual(lan.QUERY, bytes(int(n.strip(), 0) for n in values.split(",")))

    def test_fields(self):
        self.assertEqual(lan.parse(reply(), HOST, 42), lan.Session(HOST, "Marka", 2, 4, 42))
        self.assertTrue(lan.parse(reply(players=4), HOST, 0).full)
        for packet in [reply()[:-1], reply() + b"x", bytes(8) + reply()[8:],
                       reply(limit=0, players=0), reply(limit=257), reply(players=5),
                       reply(name=b""), reply(name=b"bad\n"), reply(mode=1)]:
            self.assertIsNone(lan.parse(packet, HOST, 0))

    def test_invalid_args(self):
        for target in ("localhost", "::1", "300.0.0.1"):
            self.assertRaises(ValueError, lan.search, target)
        for timeout in (0, -1, float("nan"), float("inf"), 6):
            self.assertRaises(ValueError, lan.search, HOST, timeout)

    def test_loopback(self):
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as server:
            server.bind((HOST, 0))
            server.settimeout(2)
            with patch.object(lan, "PORT", server.getsockname()[1]), ThreadPoolExecutor(1) as pool:
                pending = pool.submit(lan.search, HOST)
                query, peer = server.recvfrom(512)
                self.assertEqual(query, lan.QUERY)
                with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as other:
                    other.sendto(reply(name=b"Wrong port"), peer)
                server.sendto(reply() + b"extra", peer)
                server.sendto(reply(name=b"Right port"), peer)
                self.assertEqual([r.name for r in pending.result(2)], ["Right port"])
                self.assertEqual(lan.search(HOST, .05), [])


if __name__ == "__main__":
    unittest.main()
