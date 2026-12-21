"""Offline checks for focus changes during automatic Toolkit and display opens."""
from pathlib import Path
import unittest


SRC = Path(__file__).resolve().parents[2] / "src"
WORKSPACE = SRC / "app/workspace"
SHELL = SRC / "modules/workspace/shell"


def body(path, signature):
    text = path.read_text(encoding="utf-8")
    if signature not in text:
        raise AssertionError(f"Missing function {signature}")
    return text[text.index(signature):].split("\n}", 1)[0]


class AutomaticWindows(unittest.TestCase):
    def test_companions_use_passive_show(self):
        actions = WORKSPACE / "WorkspaceWindowActions.cpp"
        for name in ("showPalette", "showPinnedPaletteForVpxSession"):
            with self.subTest(name=name):
                method = body(actions, f"void Windows::{name}()")
                self.assertIn("autoOpenToolkit", method)
                self.assertIn("showAutomatically(Kind::Palette", method)
                self.assertNotIn("SetForegroundWindow", method)
                self.assertNotIn("ShowWindow(", method)
        refresh = body(WORKSPACE / "WorkspaceWindowRefresh.cpp", "void Windows::refresh(")
        self.assertIn("showAutomatically(Kind::SecondDisplay)", refresh)
        self.assertIn("secondDisplayAutoShown", refresh)
        self.assertIn("SetForegroundWindow", body(actions, "void Windows::showRom()"))

    def test_creation_and_reuse_leave_the_player_active(self):
        path = WORKSPACE / "WorkspaceWindowLifecycle.cpp"
        auto = body(path, "void Windows::Impl::showAutomatically(")
        self.assertIn("create(kind, Presentation::Deferred)", auto)
        self.assertNotIn("SetForegroundWindow", auto)
        self.assertIn("!IsWindowVisible(window) || IsIconic(window)", auto)
        self.assertIn("!tool->pinPreferenceExplicit", auto)
        self.assertLess(auto.index("setPinned("), auto.index("ShowWindow("))
        self.assertEqual(auto.count("ShowWindow("), 1)
        self.assertIn("ShowWindow(window, SW_SHOWNOACTIVATE)", auto)
        create = body(path, "HWND Windows::Impl::create(")
        self.assertLess(create.index("Presentation::Deferred"), create.index("ShowWindow("))
        self.assertIn("SetForegroundWindow", body(path, "void Windows::Impl::show("))

    def test_restore_cannot_show_a_deferred_window_early(self):
        method = body(WORKSPACE / "WorkspaceWindowLifecycle.cpp",
                      "void Windows::Impl::applyPlacement(")
        self.assertIn("defaults.restoreMaximized = presentation == Presentation::Interactive", method)
        self.assertIn("defaults.restoreMaximized && IsZoomed", method)
        restore = body(SHELL / "ToolWindowPlacement.cpp", "bool restore(")
        self.assertIn("SWP_NOACTIVATE", restore)
        self.assertIn("saved.maximized && defaults.restoreMaximized", restore)


if __name__ == "__main__":
    unittest.main()
