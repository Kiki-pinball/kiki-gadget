"""build.sh consumes one explicit SDK and refuses previews where candidates are built."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

SCRIPT = Path(__file__).resolve().parents[2] / "build.sh"


class BuildScriptTests(unittest.TestCase):
    def run_build(self, *args, **env):
        bash = shutil.which("bash")
        if not bash or any(part in bash.lower() for part in ("system32", "windowsapps")):
            self.skipTest("bash is not available")
        clean = {k: v for k, v in os.environ.items()
                 if k not in ("CI", "GITHUB_ACTIONS", "PROJECT_HOME", "KIKI_LOCAL_PREVIEW")}
        clean.update(env)
        # Every case here stops before configuring anything.
        return subprocess.run([bash, SCRIPT.as_posix(), *args], env=clean, capture_output=True,
                              text=True, timeout=60)

    def expect(self, message, *args, **env):
        result = self.run_build(*args, **env)
        self.assertEqual(result.returncode, 2, result.stderr)
        self.assertIn(message, result.stderr)

    def test_requires_one_explicit_sdk(self):
        for args in ((), ("--local",), ("--sdk",), ("--sdk", "a", "--sdk", "b"), ("--local", "--local", "--sdk", "a"),
                     ("--with-gadget",)):
            with self.subTest(args=args):
                self.expect("Usage", *args)

    def test_update_modes_require_local_and_are_mutually_exclusive(self):
        for option in ("--public-preview", "--github-rehearsal"):
            self.expect("Usage", option, "--sdk", "sdk")
            self.expect("forbidden in CI", "--local", option, "--sdk", "sdk", CI="true")
        self.expect("Usage", "--local", "--public-preview", "--github-rehearsal", "--sdk", "sdk")

    def test_preview_rules(self):
        self.expect("forbidden in CI", "--local", "--sdk", "sdk", CI="true")
        # The SDK's own check validates the revision and refuses a preview SDK when
        # CMake configures; the script only requires that a candidate names a revision.
        self.expect("PROJECT_HOME", "--sdk", "sdk", PROJECT_HOME="")

    @unittest.skipUnless(os.name == "nt", "build.sh only reaches its temporary-folder check on Windows with MSYS2")
    def test_scratch_needs_a_windows_temporary_folder(self):
        # A login shell started from another shell may lack LOCALAPPDATA; with no
        # TEMP or TMP either, the build stops with a clear message before configuring.
        with tempfile.TemporaryDirectory() as sdk:
            Path(sdk, "SHA256SUMS").write_text("")
            saved = {name: os.environ.pop(name) for name in ("LOCALAPPDATA", "TEMP", "TMP") if name in os.environ}
            try:
                self.expect("Set LOCALAPPDATA, TEMP or TMP", "--local", "--sdk", Path(sdk).as_posix(), MSYSTEM="UCRT64")
            finally:
                os.environ.update(saved)

    def test_no_engine_lookup(self):
        text = SCRIPT.read_text(encoding="utf-8")
        for name in ("KIKI_COMPOSITION_ROOT", "kiki-runtime", "kiki-spike-common", "config.sh"):
            self.assertNotIn(name, text)


if __name__ == "__main__":
    unittest.main()
