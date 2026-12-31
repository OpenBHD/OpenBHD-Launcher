import os
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest import TestCase
from unittest.mock import patch
import install_desktop
import linux_launcher as ui


class Linux(TestCase):
    def test_window(self):
        with TemporaryDirectory(prefix="OpenBHD Launch ") as tmp:
            root = Path(tmp)
            client = root/"dist/native/BHD64"
            client.parent.mkdir(parents=True)
            client.symlink_to(ui.sys.executable)
            (root/"dfbhd.exe").touch()
            ui.panel.apply_theme()
            app = ui.Gtk.Application()
            app.register()
            with patch.object(ui, "ENGINE", root), patch.object(ui, "CONFIG", root/"config.json"), \
                    patch.dict(os.environ, XDG_DATA_HOME=tmp):
                install_desktop.register()
                self.assertTrue((root/"applications/openbhd.desktop").is_file())
                install_desktop.register(True)
                window = ui.Launcher(app, root)
                self.assertIsNotNone(window.get_icon(), "Install librsvg2-common for SVG icons")
                window.restore()
                self.assertEqual(len(window.rows.get_children()), 28)
                self.assertNotIn("BH05", ui.MISSIONS)
                self.assertIn("BH20", ui.MISSIONS)
                window.rows.select_row(window.rows.get_row_at_index(27))
                self.assertEqual(window.mission, "TS11")
                window.select(1)
                self.assertEqual(len(window.rows.get_children()), 2)
                checkbox = window.rows.get_row_at_index(0).get_child().get_children()[0]
                self.assertTrue(checkbox.get_active())
                checkbox.clicked()
                self.assertFalse(ui.retail_mods.catalog(root)[0].enabled)
                with patch.object(ui, 'Thread'):
                    window.select(2)
                    session = ui.lan_browser.Session("127.0.0.1", "Test", 1, 4, 3)
                    window.show_results(window.generation, [session], "")
                    self.assertEqual(window.rows.get_selected_row().key, session)
                    window.complete_join(window.generation, session, False)
                    self.assertIn("unavailable", window.status.get_text())
                window.select(0)
                self.assertEqual(window.mission, "TS11")
                window.rows.select_row(window.rows.get_row_at_index(1))
                window.size_choice.set_active(2)
                window.iconify()
                window.restore()
                window.tray_changed(True)
                window.hide_button.clicked()
                self.assertFalse(window.get_visible())
                window.tray_changed(False)
                self.assertTrue(window.get_visible())
                self.assertEqual(ui.command("enhanced", root, "BH01", 2, "")[1], "--enhanced")
                self.assertEqual(ui.command("host", root, "BH01", 3, "")[-1], "3")
                self.assertRaises(ValueError, ui.command, "join", root, "BH01", 2, "invalid")
                self.assertIn(str(client), ui.command("editor", root, "BH01", 2, ""))
                window.mute.set_active(True)
                with patch("subprocess.Popen") as spawn:
                    window.start("classic")
                    self.assertEqual(spawn.call_args.args[0], [str(client), tmp, "BH01"])
                    self.assertEqual(spawn.call_args.kwargs["env"]["BHD_MUTE"], "1")
                    self.assertEqual(spawn.call_args.kwargs["env"]["BHD_WINDOW_SIZE"], "1920x1080")
                    window.start("host")
                    spawn.assert_called_once()
                self.assertTrue(ui.CONFIG.is_file())
                print(ui.Gdk.Display.get_default().get_name())
                window.destroy()
