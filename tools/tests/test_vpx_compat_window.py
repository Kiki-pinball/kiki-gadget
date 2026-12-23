"""Asset-free tests of the optional desktop adapter."""
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import vpx_compat_window as window


class ReviewCopy(unittest.TestCase):
    def setUp(self):
        root = tempfile.TemporaryDirectory()
        self.addCleanup(root.cleanup)
        self.parent = Path(root.name)
        self.table = self.parent / "original.vpx"
        self.table.touch()
        self.profiles = {"example": dict(id="example", drivers=[((1, 2), 5)], lamps=[],
            switches=[(3, 4)], roles=[], names=[], eos=[], colors=[], motors=[], gi=[7])}

    def test_round_trip(self):
        copy = window.decode(json.loads(json.dumps(self.profiles["example"])))
        self.assertEqual(copy.drivers[(1, 2)], 5)
        self.assertEqual(copy.switches[3], 4)
        self.assertEqual(copy.gi, {7})

    def test_review_is_default(self):
        with patch.object(window, "stage") as stage:
            window.prepare(self.profiles, self.table, "example", self.parent)
            self.assertTrue(stage.call_args.kwargs["prepare_only"])
            self.assertIsNone(stage.call_args.args[3])
            self.assertEqual(stage.call_args.args[1], self.parent / "original - Kiki")
            window.prepare(self.profiles, self.table, "example", self.parent, "map.json", "images")
            self.assertFalse(stage.call_args.kwargs["prepare_only"])
            self.assertEqual(stage.call_args.args[3:], (Path("images"), Path("map.json")))

    def test_guards(self):
        with self.assertRaisesRegex(ValueError, "matching"):
            window.prepare(self.profiles, self.table, "", self.parent)
        (self.parent / "original - Kiki").mkdir()
        with self.assertRaisesRegex(ValueError, "already exists"):
            window.prepare(self.profiles, self.table, "example", self.parent)
