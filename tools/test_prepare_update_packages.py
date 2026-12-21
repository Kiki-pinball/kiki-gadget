import hashlib
from pathlib import Path
import tempfile
import unittest
import zipfile
import json
from prepare_update_packages import A32_DYNARMIC, gadget_version_key, prepare, verify_windows_runtime

class UpdatePackagesTest(unittest.TestCase):
    def test_gadget_version_grammar_and_order(self):
        ordered = ("0.294", "1.0.0-2", "1.0.0-10", "1.0.0-a", "1.0.0-alpha.1", "1.0.0-alpha1",
                   "1.0.0-alpha10", "1.0.0-alpha2", "1.0.0-alpha7", "1.0.0-alpha8", "1.0.0-alpha9",
                   "1.0.0-alpha9.1", "1.0.0-alpha9.2", "1.0.0-beta.1", "1.0.0-beta.9", "1.0.0-beta.10", "1.0.0-beta1", "1.0.0-rc1", "1.0.0", "1.0.1-alpha1")
        for lower, higher in zip(ordered, ordered[1:]):
            with self.subTest(lower=lower, higher=higher):
                self.assertLess(gadget_version_key(lower), gadget_version_key(higher))
        self.assertEqual(gadget_version_key("1.0"), gadget_version_key("1.0.0"))
        self.assertEqual(gadget_version_key("1.0-rc.1"), gadget_version_key("1.0.0-rc.1"))
        self.assertLess(gadget_version_key("1.0.0-alpha"), gadget_version_key("1.0.0-alpha.0"))
        for invalid in ("", "1", "v1.0", "1.0.", "1..0", "1.0.0-", "1.0.0-alpha.", "1.0.0-alpha..1",
                        "1.0.0-01", "1.0.0+build", "1.0.0-alpha+build", "1.0.0-al_pha", "1.0.0-\u00e9",
                        "1.2.3.4.5", "123456789.0", "1.0.0-" + "a" * 27):
            with self.subTest(invalid=invalid), self.assertRaisesRegex(ValueError, "minimum Gadget version"):
                gadget_version_key(invalid)
        gadget_version_key("1.0.0-0a.0.-x")

    def test_runtime_binary_and_library_inventory(self):
        metadata = dict(frontends="A32", dynarmic_revision=A32_DYNARMIC)
        files = {"kiki/" + name: b"fixture" for name in
                 ("kiki-plugin.dll", "kiki_runtime.dll", "libEGL.dll", "libGLESv2.dll")}
        with self.assertRaisesRegex(ValueError, "A32-only"):
            verify_windows_runtime({}, files)
        with self.assertRaisesRegex(ValueError, "library set"):
            verify_windows_runtime(metadata, {**files, "kiki/backup/old.DLL": b"old"})
        for name in ("kiki/kiki_runtime.dll", "kiki/kiki-plugin.dll"):
            header = b"\x7fELF\x02\x01\x01" + b"\n" * 11
            verify_windows_runtime(metadata, {**files, name: header + b"\x3e\x00"})
            with self.assertRaisesRegex(ValueError, "AArch64"):
                verify_windows_runtime(metadata, {**files, name: header + b"\xb7\x00"})

    def test_current_package_is_unchanged_and_no_compatibility_zip_is_created(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            source = root / "matched.zip"
            files = {name: name.encode() for name in ("kiki-plugin.dll", "kiki_runtime.dll", "libEGL.dll", "libGLESv2.dll", "licenses/FFMPEG-COPYING.LGPLv2.1.txt", "assets/kikicontroller.vbs", "plugin.cfg")}
            files["VPX_VERSION"] = b"10.9\n"
            runtime = "kiki_runtime.dll"
            files["KIKI_CHANNEL"] = b"public\n"
            stack = {"channel":"public", "systems":["spike2"], "build_id":"a"*64,
                     "runtime_abi": 3, "kiki_revision": "a" * 40, "header_sha256": "b" * 64,
                     "frontends": "A32", "dynarmic_revision": A32_DYNARMIC,
                     "unstripped_sha256": "c" * 64,
                     "files": {runtime: hashlib.sha256(files[runtime]).hexdigest()}}
            files["runtime-source.json"] = json.dumps(stack).encode()
            for case, changes in (("local preview", {"local_preview": True}), ("hash mismatch", {"files": {}}),
                                  ("channel", {"channel":"other"}), ("invalid runtime", {"runtime_abi":9}),
                                  ("A32-only", {"frontends": "A32,A64"})):
                bad = root / (case + ".zip")
                changed = files.copy()
                changed["runtime-source.json"] = json.dumps(dict(stack, **changes)).encode()
                with zipfile.ZipFile(bad, "w") as archive:
                    for name, data in changed.items():
                        archive.writestr("kiki/" + name, data)
                    archive.writestr("kiki/SHA256SUMS", "".join(
                        hashlib.sha256(data).hexdigest() + "  " + name + "\n" for name, data in changed.items()))
                with self.assertRaisesRegex(ValueError, case):
                    prepare(bad, root / "rejected", "1.0")
                self.assertFalse((root / "rejected").exists())
            with zipfile.ZipFile(source, "w") as archive:
                for name, data in files.items(): archive.writestr("kiki/" + name, data)
                archive.writestr("kiki/SHA256SUMS", "".join(hashlib.sha256(data).hexdigest() + "  " + name + "\n" for name, data in files.items()))
                archive.writestr("docs/table-script.md", "guide")
            original_hash = hashlib.sha256(source.read_bytes()).hexdigest()
            for index, extra in enumerate(({}, {"docs/": b""}, {"docs/empty.md": b""})):
                broken = root / f"no-docs-{index}.zip"
                with zipfile.ZipFile(source) as current, zipfile.ZipFile(broken, "w") as archive:
                    for name in current.namelist():
                        if name.startswith("kiki/"):
                            archive.writestr(name, current.read(name))
                    for name, data in extra.items():
                        archive.writestr(name, data)
                with self.assertRaisesRegex(ValueError, "docs/"):
                    prepare(broken, root / "no-docs", "0.294")
                self.assertFalse((root / "no-docs").exists())
            for minimum in ("0.255", "0.291", "0.293", "0.293.0.0", "0.293-rc1"):
                with self.subTest(minimum=minimum), self.assertRaisesRegex(ValueError, "newer than 0.293"):
                    prepare(source, root / "too-old", minimum)
            self.assertFalse((root / "too-old").exists())
            prepare(source, root / "newer", "0.294")
            prepare(source, root / "pre-release", "1.0.0-alpha1")
            output, metadata = prepare(source, root / "prepared", "1.0")
            with zipfile.ZipFile(output) as archive:
                self.assertIn("kiki/" + runtime, archive.namelist())
                for line in archive.read("kiki/SHA256SUMS").decode().splitlines():
                    digest, name = line.split("  ", 1)
                    self.assertEqual(hashlib.sha256(archive.read("kiki/" + name)).hexdigest(), digest)
            self.assertEqual(output, source)
            self.assertEqual(hashlib.sha256(source.read_bytes()).hexdigest(), original_hash)
            self.assertEqual(list((root / "prepared").glob("*.zip")), [])
            document = json.loads(metadata.read_text())
            self.assertEqual(document["minimum_gadget_version"], "1.0")
            self.assertEqual(document["channel"], "public")
            self.assertEqual(document["systems"], ["spike2"])
            self.assertNotIn("plugin.cfg", [entry["name"] for entry in document["vpx_package_files"]])
            with self.assertRaises(FileExistsError): prepare(source, root / "prepared", "1.0")
            legacy = root / "legacy.zip"
            legacy_files = dict(files, **{"openh264.dll": b"retired decoder"})
            with zipfile.ZipFile(legacy, "w") as archive:
                for name, data in legacy_files.items(): archive.writestr("kiki/" + name, data)
                archive.writestr("kiki/SHA256SUMS", "".join(hashlib.sha256(data).hexdigest() + "  " + name + "\n" for name, data in legacy_files.items()))
            with self.assertRaisesRegex(ValueError, "retired OpenH264"):
                prepare(legacy, root / "legacy-prepared", "0.240")
            with zipfile.ZipFile(source, "a") as archive: archive.writestr("../outside", "bad")
            with self.assertRaises(ValueError): prepare(source, root / "bad", "1.0")

if __name__ == "__main__": unittest.main()
