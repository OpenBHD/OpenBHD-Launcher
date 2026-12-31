"""Retail mod interoperability tests with disposable game directories."""
from pathlib import Path
import os
import subprocess
from tempfile import TemporaryDirectory
from unittest import TestCase, skipUnless
from unittest.mock import patch

import retail_mods as mods


class Retail(TestCase):
    def setUp(self):
        tmp = TemporaryDirectory(prefix="Test game ")
        self.addCleanup(tmp.cleanup)
        self.game = Path(tmp.name)
        (self.game/'dfbhd.exe').touch()
        self.root = mods.mod_folder(self.game)
        self.file = self.root.parent/'enabled.txt'
        self.file.write_bytes(b'BHD Mods 1\n')
        self.files = self.root/'Desert'/'Files'
        self.files.mkdir(parents=True)
        (self.files/'shade.txt').write_text('sand')

    def test_toggle(self):
        items = mods.toggle(self.game, 'Desert')
        self.assertTrue(items[-1].enabled)
        self.assertEqual(self.file.read_bytes(), b'BHD Mods 1\nDesert\n')
        self.assertFalse(mods.toggle(self.game, 'Desert')[-1].enabled)
        self.assertRaises(ValueError, mods.toggle, self.game, 'Desert\nOther')
        mods.set_resolution(self.game, '1920x1080')
        self.assertEqual(mods.get_resolution(self.game), '1920x1080')
        self.assertRaises(ValueError, mods.set_resolution, self.game, '100x100')

    def test_reject_links(self):
        self.file.unlink()
        self.file.symlink_to(self.game/'dfbhd.exe')
        self.assertRaises(ValueError, mods.catalog, self.game)
        self.file.unlink()
        (self.files/'hidden.txt').symlink_to(self.game/'dfbhd.exe')
        self.assertRaises(ValueError, mods.toggle, self.game, 'Desert')

    def test_reject_executable_and_conflict(self):
        blocked = self.files/'hack.dll'
        blocked.touch()
        self.assertRaises(ValueError, mods.toggle, self.game, 'Desert')
        blocked.unlink()
        mods.toggle(self.game, 'Desert')
        second = self.root/'Jungle'/'Files'
        second.mkdir(parents=True)
        (second/'SHADE.TXT').touch()
        self.assertRaises(ValueError, mods.toggle, self.game, 'Jungle')
        self.assertEqual(self.file.read_bytes(), b'BHD Mods 1\nDesert\n')

    def test_bridge(self):
        with patch.object(mods, 'BRIDGE', self.game/'dfbhd.exe'):
            self.assertEqual(mods.command(self.game, 'play')[-2:], ['play', str(self.game)])
            self.assertRaises(ValueError, mods.command, self.game, 'join')
            self.assertRaises(ValueError, mods.command, self.game, 'invalid')

    @skipUnless(os.environ.get("OPENBHD_WINE_TEST") == "1", "requires MinGW and Wine")
    def test_overlay(self):
        # The stub saves what it saw in the isolated session.
        (self.game/'shade.txt').write_text('stock')
        subprocess.run(['x86_64-w64-mingw32-g++', '-static', '-xc++', '-o',
                        str(self.game/'dfbhd.exe'), '-'], check=True, text=True,
                       input='#include <fstream>\nint main(){std::ofstream("probe.sav") << std::ifstream("shade.txt").rdbuf();}')
        mods.toggle(self.game, 'Desert')
        subprocess.run(mods.command(self.game, 'play'), check=True, timeout=60)
        self.assertEqual((self.game/'shade.txt').read_text(), 'stock')
        self.assertEqual((self.root.parent/'GameProfile/probe.sav').read_text(), 'sand')
        self.assertFalse(list(self.root.parent.glob('Run-*')))
