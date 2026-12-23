"""Run with unittest. Set KIKI_COMPAT_CASES for the private three-patcher test."""
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import vpx_compat as compat


class Compatibility(unittest.TestCase):
    def test_flasher_links(self):
        for source, target in [(0, 1), (1, 3)]:
            item = struct.pack("<II4sI", 20, 32, b"LINK", 24) + f"ctrl://VPMU/display?id={source}".encode()
            changed, _, _ = compat.display_link(item)
            self.assertEqual(changed, item[:16] + f"ctrl://kiki/display?id={target}".encode())
            self.assertIsNone(compat.display_link(changed))
            for broken in (item[:-1] + b"2", item.replace(b"LINK", b"NAME"), item + item[4:]):
                with self.assertRaises(ValueError):
                    compat.display_link(broken)

    def test_forwarded_poll_timer(self):
        script = "Sub Heartbeat_Timer : PinMAMETimer_Timer : End Sub\nHeartbeat.Enabled = True"
        self.assertEqual(compat.poll_timer(script, {"heartbeat"}), "heartbeat")
        for objects in (set(), {"heartbeat", "kikitimer"}, {"heartbeat", "pinmametimer"}):
            with self.assertRaises(ValueError):
                compat.poll_timer(script, objects)

    def test_rotary_detection(self):
        script = "Const LiftWindow = 10.8\nLiftPlaces = Array(0,120,240,360)\np = Controller.GetMech(0)"
        profile = type("Profile", (), {"motors": {8: [45, 56, 42]}, "native_motion": False})
        out, report, _, _ = compat.mechanism(script, profile)
        self.assertIn("Controller.Servo(8)", out)
        self.assertEqual(report["contacts"], [45, 56, 42])
        for broken in (script.replace("240", "270"), script.replace("Mech(0)", "Mech(1)"),
                       script + "\nx = Controller.GetMech(1)"):
            with self.assertRaises(ValueError):
                compat.mechanism(broken, profile)
        profile.native_motion = True
        with self.assertRaises(ValueError):
            compat.mechanism(script, profile)

    @unittest.skipUnless(shutil.which("cscript"), "Needs Windows Script Host")
    def test_controller(self):
        # Run only generated helpers and a synthetic controller, never a downloaded script.
        fixture = Path(__file__).with_name("vpx_compat_controller.vbs").read_text()
        script = "Const ForkWindow = 10.8\nForkPlaces = Array(0,120,240,360)\np = Controller.GetMech(0)"
        profile = type("Profile", (), {"motors": {1: [61, 62, 63]}, "native_motion": False})
        out, _, tick, reset = compat.mechanism(script, profile)
        helpers = out[out.index("Dim CompatAngle"):] + compat.direct_helpers(
            [15, 38], [2, 188], {188}, compat.game_permission(3, "GameOnChanged"), tick, reset)
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "test.vbs"
            path.write_text(fixture.replace("Option Explicit", "Option Explicit\n" + helpers, 1))
            result = subprocess.run(["cscript", "//nologo", str(path)], capture_output=True, timeout=10)
            self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
            self.assertEqual(result.stdout.strip(), b"ok", result.stderr)

    @unittest.skipUnless(os.environ.get("KIKI_VPMU_TABLE"), "Needs a private Star Wars LE table")
    def test_direct_table(self):
        profile = compat.Profile(Path(compat.__file__).resolve().parents[2], "STAR_WARS_LE/1.31.0")
        displays = {}
        data, objects, _ = compat.read_table(Path(os.environ["KIKI_VPMU_TABLE"]), displays)
        out, report = compat.convert(data.decode("latin1"), objects, profile)
        self.assertEqual(set(link[2][-1] for link in displays.values()), {"1", "3"})
        self.assertEqual(report["mechanism"]["contacts"], [61, 62, 63])
        self.assertEqual(report["mechanism"]["signed_drive"], 1)
        self.assertEqual(report["flippers"], {3: "LeftFlipper", 4: "RightFlipper"})
        self.assertEqual(len(report["drivers"]), 16)
        self.assertNotIn(33, report["drivers"])
        self.assertEqual(out.count("Controller.ChangedLamps"), 1)
        self.assertEqual(out.count("Controller.ChangedGIStrings"), 1)
        self.assertIn("CompatPulse switch", out)
        self.assertIn("CompatHold switchid, True", out)
        self.assertNotIn("Controller.GetMech(", out)
        self.assertIn("PlaceFork ForkRotAt(p)", out)
        with self.assertRaises(ValueError):
            compat.convert(data.decode("latin1"), objects - {"timer1"}, profile)

    def test_literals(self):
        line = '''a = "controller.switch(1024)" : b = 1 ' owner'''
        self.assertEqual(compat.code_only(line, str.upper),
                         '''A = "controller.switch(1024)" : B = 1 ' owner''')

    def test_ambiguous_loader(self):
        with self.assertRaisesRegex(ValueError, "Ambiguous"):
            compat.convert('ExecuteGlobal GetTextFile("UnSpike.vbs")\n' * 2, set(), None)

    def test_wrong_edition(self):
        profile = type("Profile", (), {"rom": "godzilla_116h"})
        with self.assertRaisesRegex(ValueError, "edition"):
            compat.convert('ExecuteGlobal GetTextFile("controller.vbs")\n'
                           'Const cGameName = "godzilla_116"', set(), profile)

    def test_custom_feedback(self):
        with self.assertRaisesRegex(ValueError, "Custom feedback"):
            compat.generated_feedback(["Sub PadStartSwitches\nEnd Sub\nSub CustomMotor\nEnd Sub"])

    @unittest.skipUnless(os.environ.get("KIKI_COMPAT_CASES"), "Needs locally prepared tables")
    def test_patcher_outputs(self):
        cases = Path(os.environ["KIKI_COMPAT_CASES"])
        profile = compat.Profile(Path(compat.__file__).resolve().parents[2], "GODZILLA_LE/1.16.0")
        reports = []
        for family, filename in (("spike2-vpx", "pad.json"), ("unspike", "un.json"), ("vpmu", None)):
            source, = (cases / "inputs" / family).glob("*.vpx")
            data, objects, origin = compat.read_table(source)
            self.assertEqual(origin, "embedded")
            mapping = json.loads((cases / "reference" / filename).read_bytes()) if filename else None
            text, report = compat.convert(data.decode("latin1"), objects, profile, mapping)
            self.assertEqual(family, report["family"])
            self.assertIn("InitSw 0,20,19,18,17,16,15,21", text)
            self.assertIn("InitSaucer K9, 35,", text)
            self.assertIn('Controller.PulseSwitch 53', text)
            self.assertEqual(text.count("KikiAddFlipperEos "), 3)
            self.assertEqual(text.count("Controller.ChangedLamps"), 1)
            self.assertNotIn("Controller.GetMech(", text)
            self.assertNotIn("Controller.Switch(0)", text)
            self.assertNotIn("FileSystemObject", text)
            self.assertEqual(set(report["drivers"].values()), {1, 2, 3, 4, 8, 10, 13, 16, 17})
            self.assertEqual(len(report["switches"]), 38)
            self.assertEqual(len(report["lights"]), 92)
            reports.append((set(report["switches"].values()), report["flippers"], report["lights"]))
            with self.assertRaises(ValueError):
                compat.convert(data.decode("latin1"), objects - {"leftflipper"}, profile, mapping)
            with tempfile.TemporaryDirectory() as folder:
                dest = Path(folder)
                game = dest / "godzilla_le-1.16.0/games/godzilla_le/game"
                game.parent.mkdir(parents=True)
                game.touch()
                with self.assertRaises(FileExistsError):
                    compat.stage(source, dest, profile, dest,
                                 cases / "reference" / filename if filename else None)
        self.assertEqual(reports[0], reports[1])
        self.assertEqual(reports[1], reports[2])


if __name__ == "__main__":
    unittest.main()
