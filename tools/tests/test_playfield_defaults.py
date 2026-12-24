"""Check device maps and manual extraction metadata offline, without any game files."""
import json
from pathlib import Path
import unittest


DEFAULTS = Path(__file__).resolve().parents[2] / "src/app/resources/playfield_defaults"
GROUPS = ("lamps", "switches", "drivers")


def read(path):
    def unique(pairs):
        result = dict(pairs)
        if len(result) != len(pairs):
            raise ValueError(f"Duplicate key in {path}")
        return result
    return json.loads(path.read_bytes(), object_pairs_hook=unique)


class PlayfieldDefaults(unittest.TestCase):
    def check_bundle(self, folder):
        source = read(folder / "source.json")
        self.assertEqual(source["game_id"], folder.name)
        self.assertTrue(source["title"].strip())
        if source.get("profile_id"):
            self.assertEqual(source["profile_id"].split("/")[0], folder.name)
        layout = read(folder / "layout.json")
        overlays = layout["overlays"]
        inventory = read(folder / "inventory.json")
        marker = layout.get("extends_default_sha256")
        if marker is not None:
            self.assertRegex(marker, r"^[0-9a-f]{64}$")
        self.assertIn(source["device_keys"], ("address", "manual"))
        field = "address" if source["device_keys"] == "address" else "id"
        for group in GROUPS:
            keys = [str(row[field]) for row in inventory[group]]
            self.assertNotIn("", keys)
            self.assertEqual(len(keys), len(set(keys)), group)
            self.assertTrue(overlays[0]["devices"][group])
            for overlay in overlays:
                placed = overlay["devices"].get(group, {})
                self.assertFalse(set(placed) - set(keys), group)
                for key, points in placed.items():
                    # A single device can appear at several physical positions.
                    self.assertTrue(points, key)
                    for x, y in points if isinstance(points[0], list) else [points]:
                        self.assertTrue(0 <= x <= 1 and 0 <= y <= 1, (group, key, x, y))

        main = overlays[0]["image"]
        # Full trough rows must have six separate positions. Other mechanisms
        # such as the Munsters lower playfield have their own numbering.
        switches = {r.get("name", "").casefold(): str(r[field]) for r in inventory["switches"]}
        trough = [f"trough {i}" for i in range(1, 7)]
        if all(name in switches for name in trough):
            points = overlays[0]["devices"]["switches"]
            positions = [tuple(points[switches[name]]) for name in trough]
            self.assertEqual(len(set(positions)), 6)
            self.assertTrue(all(a[0] > b[0] for a, b in zip(positions, positions[1:])))
            if "trough jam" in switches:
                self.assertNotIn(tuple(points[switches["trough jam"]]), positions)
        self.assertIn(main, source["artwork"])
        for panel in overlays[1:]:
            image = panel["image"]
            self.assertIn(image, source["artwork"])
            if image != "upper.png":
                self.assertTrue(source["surface_labels"][image].strip())
        for image in source["artwork"].values():
            if image.startswith("firmware:"):
                self.assertRegex(image, r"^firmware:assets/nuk/images/[\w./ -]+\.png$")
                self.assertNotIn("..", image)
        if "drawings" not in source:
            self.assertTrue(source["artwork"][main].startswith("firmware:"))
            return
        self.assertTrue(source["manual_url"].startswith("https://"))
        self.assertRegex(source["manual_sha256"], r"^[\da-f]{64}$")
        self.assertGreater(source["manual_pages"]["artwork"], 0)
        self.assertIn("playfield.png", source["drawings"])
        self.assertEqual(source["drawings"]["playfield.png"].get("image", "playfield.png"), main)
        for name, drawing in source["drawings"].items():
            self.assertIn(name, ("playfield.png", "upper.png"))
            self.assertIn(drawing.get("image", name), source["artwork"])
            self.assertRegex(drawing["sha256"], r"^[\da-f]{64}$")
            self.assertGreater(min(drawing["width"], drawing["height"]), 0)
            for stream in ("pixels", "alpha", "palette"):
                if stream == "pixels" or stream in drawing:
                    offset, size = drawing[stream]
                    self.assertGreaterEqual(offset, 0)
                    self.assertGreater(size, 0)
                    self.assertLessEqual(offset + size, source["manual_bytes"])

    def test_defaults(self):
        folders = sorted(p for p in DEFAULTS.iterdir() if p.is_dir())
        self.assertTrue(folders)
        for folder in folders:
            with self.subTest(model=folder.name):
                self.check_bundle(folder)

    def test_aerosmith_cabinet_and_upper_surface(self):
        folder = DEFAULTS / "AEROSMITH_LE"
        main, upper = read(folder / "layout.json")["overlays"]
        self.assertEqual(upper["image"], "upper.png")
        self.assertEqual(read(folder / "source.json")["manual_pages"]["upper_artwork"], 12)
        lamps = main["devices"]["lamps"]
        switches = main["devices"]["switches"]
        coins = [switches[f"1-SW-{i}"] for i in range(16, 22)]
        self.assertEqual(lamps["1-LP-0"], coins)
        self.assertEqual(len(set(y for x, y in coins)), 1)
        self.assertEqual(len(set(x for x, y in coins)), 6)
        self.assertEqual(switches["1-SW-11"], lamps["1-LP-2"])
        self.assertEqual(switches["1-SW-12"], lamps["1-LP-3"])
        for i in (4, 5, 7):
            self.assertEqual(switches["1-SW-2"], lamps[f"1-LP-{i}"])
        self.assertEqual(switches["8-SW-25"], switches["8-SW-27"])
        self.assertIn("10-SW-12", switches)
        self.assertNotIn("8-SW-7", switches)
        self.assertIn("8-SW-7", upper["devices"]["switches"])
        self.assertEqual(set(upper["devices"]["drivers"]), {"8-DR-7", "10-DR-0"})
        self.assertEqual(len(upper["devices"]["lamps"]), 25)
        row = [switches[f"8-SW-{i}"] for i in range(32, 38)]
        for left, middle, right in zip(row, row[1:], row[2:]):
            for axis in (0, 1):
                self.assertAlmostEqual(2 * middle[axis], left[axis] + right[axis])
        self.assertLess(switches["8-SW-38"][1], row[-1][1])
        self.assertNotIn("upper.png", read(DEFAULTS / "AEROSMITH_PRO/source.json")["artwork"])

    def test_no_embedded_drawings(self):
        for path in DEFAULTS.rglob("*"):
            if path.is_file() and path != DEFAULTS / "README.md":
                self.assertEqual(path.suffix, ".json", path)
                read(path)


if __name__ == "__main__":
    unittest.main()
