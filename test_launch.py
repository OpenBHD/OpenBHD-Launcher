"""Check the Linux bridge without starting the game or its tools."""
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest import TestCase
from unittest.mock import patch
import sys

from launch import dispatch


class RequestTests(TestCase):
    engine = Path("/apps/OpenBHD")
    server = Path("/apps/OpenBHD-Server")

    def test_console(self):
        self.assertEqual(dispatch("server", self.engine, self.server),
                         [sys.executable, str(self.server / "server.py")])

    def test_editor(self):
        with TemporaryDirectory(prefix="game folder ") as tmp:
            request = "editor\nC:\\Game Folder"
            with patch("launch.winepath", return_value=tmp):
                with self.assertRaises(ValueError):
                    dispatch(request, self.engine, self.server)
                (Path(tmp) / "dfbhd.exe").touch()
                self.assertEqual(dispatch(request, self.engine, self.server),
                                 [sys.executable, str(self.engine / "editor/editor.py"), tmp])

                self.assertEqual(dispatch("server\nC:\\Game Folder", self.engine, self.server),
                                 [sys.executable, str(self.server / "server.py"), "--game", tmp])

    def test_reject_unrecognized_actions(self):
        for request in ["server --help", "server\nother", "editor", "editor\nfoo\nbar",
                        "editor\n", "/tmp/other.py"]:
            with self.subTest(request=request), self.assertRaises(ValueError):
                dispatch(request, self.engine, self.server)
