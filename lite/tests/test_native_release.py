"""Offline checks of Lite packaging without a compiler, GitHub or installation."""
from pathlib import Path
import sys
import tarfile
import tempfile
import unittest
from unittest.mock import patch
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import native_release as native


class NativeRelease(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.dest = self.root / "dist"

    def test_repository_has_each_platform_source_set(self):
        tag = "v" + (native.GADGET / "VERSION").read_text().strip()
        for target in native.HOSTS:
            with self.subTest(target=target):
                native.preflight(native.GADGET, target, tag)

    def test_rejects_wrong_tag_and_incomplete_sources(self):
        (self.root / "VERSION").write_text("1.2.3")
        with self.assertRaisesRegex(ValueError, "tag"):
            native.preflight(self.root, "linux-x64", "v1.2.4")
        for target in native.HOSTS:
            view = "GtkView.cpp" if target == "linux-x64" else "MacView.mm"
            with self.assertRaisesRegex(ValueError, view):
                native.preflight(self.root, target, "v1.2.3")

    def test_packages_only_the_selected_edition_and_platform(self):
        for private in (False, True):
            app = "kiki-gadget-lite" + ("-private" if private else "")
            for target in native.HOSTS:
                with self.subTest(private=private, target=target):
                    root = self.root / app / target
                    mac = target.startswith("macos")
                    rel = f"{app}.app/Contents/MacOS/{app}" if mac else app
                    exe = root / rel
                    exe.parent.mkdir(parents=True)
                    exe.write_bytes(b"fixture")
                    with patch.object(native, "check_binary") as check:
                        members = self.root if private else None
                        path = native.pack(root, target, "v1.2.3", members, self.dest)
                        check.assert_called_once_with(exe, target, "v1.2.3", members)
                    ext = "zip" if mac else "tar.gz"
                    self.assertEqual(path.name, f"{app}-{target}.{ext}")
                    if mac:
                        with zipfile.ZipFile(path) as archive:
                            self.assertEqual(archive.namelist(), [rel])
                    else:
                        with tarfile.open(path) as archive:
                            self.assertEqual(archive.getnames(), [rel])

    def test_rejects_extra_files_and_edition_mixups(self):
        (self.root / "settings.json").touch()
        with self.assertRaisesRegex(ValueError, "contents"):
            native.pack(self.root, "linux-x64", "v1.2.3", None, self.dest)
        exe = self.root / "app.exe"
        exe.touch(mode=0o755)
        identity = self.root / "hosts/gadget/lite/release-identity.txt"
        identity.parent.mkdir(parents=True)
        identity.write_text("test-edition test_runtime")
        with patch.object(native, "output", side_effect=["x86-64", "", "1.2.3 test-edition test_runtime"]):
            native.check_binary(exe, "linux-x64", "v1.2.3", self.root)
        with patch.object(native, "output", side_effect=["x86-64", "", "1.2.3 public kiki_runtime"]), \
                self.assertRaisesRegex(ValueError, "edition"):
            native.check_binary(exe, "linux-x64", "v1.2.3", self.root)
