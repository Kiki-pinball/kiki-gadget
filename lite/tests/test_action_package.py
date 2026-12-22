"""Offline checks for the package boundary between the plugin and Lite."""
import hashlib
import io
import json
import os
import sys
import tarfile
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import action_package as package

SHA = "a" * 40
PIN = "b" * 40
SOURCES = {"kiki": PIN}
WINDOWS = "windows-mingw-x64"


def digest(value):
    return hashlib.sha256(value).hexdigest()


def archive(repository="kiki", **changes):
    header = digest(b"header")

    def binary(component, commit):
        return (f"schema=1\ncomponent={component}\nrevision={commit}\ndirty=no\n"
                f"api_header_sha256={header}\n").encode()

    dll = binary("kiki", PIN)
    meta = dict(runtime_abi=4, plugin_revision=SHA, sources=SOURCES, channel="public",
                systems=["spike2"], build_id="a"*64, kiki_revision=PIN, header_sha256=header,
                frontends="A32", dynarmic_revision="b88658cd0888531ccad9a7cd5ea9835c332c3f69",
                files={"kiki_runtime.dll": digest(dll)}, unstripped_sha256=digest(b"debug"))
    meta.update(changes)
    files = {"kiki-plugin.dll": binary("kiki-vpx-plugin", SHA), "kiki_runtime.dll": dll,
             "KIKI_CHANNEL": b"public", "VPX_VERSION": b"10.9", "libEGL.dll": b"egl", "libGLESv2.dll": b"gles",
             "runtime-source.json": json.dumps(meta).encode()}
    data = io.BytesIO()
    with zipfile.ZipFile(data, "w") as z:
        z.writestr("docs/KIKI-SOURCE.txt",
                   f"repository=https://github.com/Kiki-pinball/{repository}.git\ncommit=" + PIN)
        for name, value in files.items():
            z.writestr("kiki/" + name, value)
        z.writestr("kiki/SHA256SUMS", "".join(f"{digest(v)}  {n}\n" for n, v in files.items()))
    return data.getvalue()


class Distribution(unittest.TestCase):
    def test_selects_release_only(self):
        run = dict(head_sha=SHA, head_branch="main", head_repository={"full_name": package.REPO},
                   conclusion="success", event="push")
        valid = dict(name="kiki-vpx-plugin-windows-mingw-x64-0.1.0-15-aaaaaaa.zip", expired=False)
        debug = dict(name="kiki-runtime-symbols-windows-x64-" + PIN, expired=False)
        self.assertEqual(package.choose(run, WINDOWS, [valid, debug]), valid)
        for items in ([debug], [valid, valid], [dict(valid, expired=True)]):
            with self.assertRaises(ValueError):
                package.choose(run, WINDOWS, items)
        for change in (dict(conclusion="failure"), dict(head_sha=PIN), dict(event="pull_request")):
            with self.assertRaises(ValueError):
                package.choose(dict(run, **change), WINDOWS, [valid])

    def test_linux_job_must_match_run_revision_and_attempt(self):
        run = dict(head_sha=SHA, head_branch="main", head_repository={"full_name": package.REPO},
                   conclusion="failure", event="push", id=81, run_attempt=2)
        linux = dict(name="linux-x64", run_id=81, run_attempt=2, head_sha=SHA, conclusion="success")
        artifact = dict(name="kiki-vpx-plugin-linux-x64-0.1.0-31-aaaaaaa.tar.gz", expired=False)
        self.assertEqual(package.choose(run, "linux-x64", [artifact], [linux]), artifact)
        for change in (dict(name=WINDOWS), dict(run_id=80), dict(run_attempt=1),
                       dict(head_sha=PIN), dict(conclusion="failure")):
            with self.assertRaises(ValueError):
                package.choose(run, "linux-x64", [artifact], [dict(linux, **change)])

    def test_checks_provenance(self):
        package.verify(archive(), WINDOWS, PIN, SHA)
        for change in (dict(frontends="A32,A64"), dict(dynarmic_revision=SHA),
                       dict(local_inventory_sha256=digest(b"fixture")),
                       dict(local_preview=True), dict(runtime_abi=9), dict(sources={}), dict(channel="wrong"), dict(files={}),
                       dict(kiki_revision=SHA), dict(unstripped_sha256=""),
                       # A package built from separate engine checkouts is not the consolidated source.
                       dict(sources={**SOURCES, "kiki-runtime": PIN}), dict(sources={"kiki": SHA}),
                       dict(repository="kiki-runtime")):
            with self.assertRaises(ValueError):
                package.verify(archive(**change), WINDOWS, PIN, SHA)

    def test_newer_build_against_another_kiki_does_not_hide_the_approved_one(self):
        other = "c" * 40
        packages = {1: archive(kiki_revision=other, sources={"kiki": other}), 2: archive()}
        run = dict(head_sha=SHA, head_branch="main", head_repository={"full_name": package.REPO},
                   conclusion="success", event="push")
        name = "kiki-vpx-plugin-windows-mingw-x64-0.1.0-15-aaaaaaa.zip"

        def api(path, raw=False):
            if path == f"commits/{SHA}":
                return {"sha": SHA}
            if path.startswith("actions/workflows/build.yml/runs"):
                # Newest first: run 11 built this plugin commit against another Kiki.
                return {"workflow_runs": [dict(run, id=11), dict(run, id=10)]}
            if path.endswith("/artifacts"):
                number = 1 if path == "actions/runs/11/artifacts" else 2
                return {"artifacts": [dict(name=name, expired=False, id=number,
                                           digest="sha256:" + digest(packages[number]))]}
            self.assertTrue(raw)
            return packages[int(path.split("/")[2])]

        with tempfile.TemporaryDirectory() as folder, patch.object(package, "api", side_effect=api), \
                patch.dict(os.environ, {"GITHUB_OUTPUT": str(Path(folder) / "out")}), \
                patch("sys.stdout", io.StringIO()):
            cwd = os.getcwd()
            os.chdir(folder)
            try:
                package.main(WINDOWS, SHA, PIN)
                self.assertEqual((Path(folder) / "build/inputs/plugin.zip").read_bytes(), packages[2])
                # Neither run verifies against a third revision.
                with self.assertRaisesRegex(ValueError, "verifies against Kiki"):
                    package.main(WINDOWS, SHA, "d" * 40)
            finally:
                os.chdir(cwd)

    def test_unavailable_newer_artifact_does_not_hide_the_approved_one(self):
        import subprocess
        run = dict(head_sha=SHA, head_branch="main", head_repository={"full_name": package.REPO},
                   conclusion="success", event="push")
        name = "kiki-vpx-plugin-windows-mingw-x64-0.1.0-15-aaaaaaa.zip"
        valid = archive()
        wrapped = io.BytesIO()
        with zipfile.ZipFile(wrapped, "w") as outer:
            outer.writestr(name, valid)
        broken = {
            "expired": (dict(expired=True), valid),
            "download error": (dict(), subprocess.CalledProcessError(1, ["gh"])),
            "not an archive": (dict(), b"not a zip"),
            "wrapped package": (dict(), wrapped.getvalue()),
        }
        for case, (change, newer) in broken.items():
            def api(path, raw=False):
                if path == f"commits/{SHA}":
                    return {"sha": SHA}
                if path.startswith("actions/workflows/build.yml/runs"):
                    return {"workflow_runs": [dict(run, id=11), dict(run, id=10)]}
                if path.endswith("/artifacts"):
                    number = 1 if path == "actions/runs/11/artifacts" else 2
                    data = valid if number == 2 or isinstance(newer, Exception) else newer
                    return {"artifacts": [dict(dict(name=name, expired=False, id=number,
                                                    digest="sha256:" + digest(data)), **(change if number == 1 else {}))]}
                self.assertTrue(raw)
                if path == "actions/artifacts/1/zip":
                    if isinstance(newer, Exception):
                        raise newer
                    return newer
                return valid

            with self.subTest(case), tempfile.TemporaryDirectory() as folder, \
                    patch.object(package, "api", side_effect=api), \
                    patch.dict(os.environ, {"GITHUB_OUTPUT": str(Path(folder) / "out")}), \
                    patch("sys.stdout", io.StringIO()):
                cwd = os.getcwd()
                os.chdir(folder)
                try:
                    package.main(WINDOWS, SHA, PIN)
                    self.assertEqual((Path(folder) / "build/inputs/plugin.zip").read_bytes(), valid)
                finally:
                    os.chdir(cwd)

    def test_truncated_linux_artifact_does_not_hide_the_approved_one(self):
        elf = b"\x7fELF\x02\x01" + b"\0" * 12 + b"\x3e\x00" + b"\0" * 44
        meta = dict(runtime_abi=4, plugin_revision=SHA, sources=SOURCES, channel="public",
                    systems=["spike2"], build_id="a" * 64, kiki_revision=PIN, frontends="A32")
        files = {"kiki-plugin.so": elf, "kiki_runtime.so": elf + b"runtime", "plugin.cfg": b"cfg",
                 "assets/kikicontroller.vbs": b"vbs", "KIKI_CHANNEL": b"public", "VPX_VERSION": b"10.9",
                 "runtime-source.json": json.dumps(meta).encode()}
        files["SHA256SUMS"] = "".join(f"{digest(v)}  {n}\n" for n, v in files.items()).encode()
        data = io.BytesIO()
        with tarfile.open(fileobj=data, mode="w:gz") as tar:
            entries = {"docs/KIKI-SOURCE.txt": f"repository=https://github.com/Kiki-pinball/kiki.git\ncommit={PIN}".encode(),
                       **{"kiki/" + n: v for n, v in files.items()}}
            for name, value in entries.items():
                info = tarfile.TarInfo(name)
                info.size = len(value)
                tar.addfile(info, io.BytesIO(value))
        valid = data.getvalue()
        package.verify(valid, "linux-x64", PIN, SHA)
        truncated = valid[:len(valid) // 2]
        with self.assertRaises(EOFError):
            package.verify(truncated, "linux-x64", PIN, SHA)
        packages = {1: truncated, 2: valid}
        run = dict(head_sha=SHA, head_branch="main", head_repository={"full_name": package.REPO},
                   conclusion="success", event="push")
        name = "kiki-vpx-plugin-linux-x64-0.1.0-15-aaaaaaa.tar.gz"

        def api(path, raw=False):
            if path == f"commits/{SHA}":
                return {"sha": SHA}
            if path.startswith("actions/workflows/build.yml/runs"):
                return {"workflow_runs": [dict(run, id=11), dict(run, id=10)]}
            if path.endswith("/artifacts"):
                number = 1 if path == "actions/runs/11/artifacts" else 2
                return {"artifacts": [dict(name=name, expired=False, id=number,
                                           digest="sha256:" + digest(packages[number]))]}
            self.assertTrue(raw)
            return packages[int(path.split("/")[2])]

        with tempfile.TemporaryDirectory() as folder, patch.object(package, "api", side_effect=api), \
                patch.dict(os.environ, {"GITHUB_OUTPUT": str(Path(folder) / "out")}), \
                patch("sys.stdout", io.StringIO()):
            cwd = os.getcwd()
            os.chdir(folder)
            try:
                package.main("linux-x64", SHA, PIN)
                self.assertEqual((Path(folder) / "build/inputs/plugin.tar.gz").read_bytes(), valid)
            finally:
                os.chdir(cwd)

    def test_requires_an_explicit_reviewed_plugin_revision(self):
        def offline(*args, **kwargs):
            raise AssertionError("No request before the revision is validated")

        original = package.api
        package.api = offline
        try:
            for platform, sha, pin in ((WINDOWS, "main", PIN), (WINDOWS, SHA[:12], PIN), (WINDOWS, SHA.upper(), PIN),
                                       ("other", SHA, PIN), (WINDOWS, SHA, "main")):
                with self.subTest(platform=platform, sha=sha, pin=pin), \
                        self.assertRaisesRegex(ValueError, "reviewed plugin"):
                    package.main(platform, sha, pin)
        finally:
            package.api = original


if __name__ == "__main__":
    unittest.main()
