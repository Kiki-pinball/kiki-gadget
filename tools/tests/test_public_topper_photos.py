"""Offline consistency checks. Set KIKI_TEST_PHOTO_SOURCES=1 for anonymous HTTPS verification."""
import hashlib
import json
import os
from pathlib import Path
import re
import unittest
import urllib.request


ROOT = Path(__file__).resolve().parents[2] / "src"
ART = ROOT / "modules/launchpad/artwork"
LAYOUT = ROOT / "app/resources/playfield_defaults/DUNGEONS_AND_DRAGONS_LE/topper-presentation"
PINS = re.findall(r'L"([^"]+\.jpg)",\s+L"(https://[^"]+)",\s+(\d+), "([a-f0-9]{64})"',
                  (ART / "ArtworkDownload.cpp").read_text(encoding="utf-8"))


class PublicTopperPhotos(unittest.TestCase):
    def test_dnd_inventory_and_revision(self):
        pack, = [p for p in json.loads((ART / "pack-index.json").read_bytes()) if p["id"] == "dnd_topper"]
        digest = hashlib.sha256(b"kiki-artwork-zip-stored-v1")
        inventory = ""
        for name, _, size, sha in sorted(PINS):
            if not name.endswith("-original.jpg"):
                continue
            path = f"DUNGEONS_AND_DRAGONS_LE/topper-presentation/{name}"
            record = {"path": path, "bytes": int(size), "sha256": sha}
            digest.update(json.dumps(record, sort_keys=True).encode())
            inventory += f"{path}\t{size}\n"
        self.assertEqual(digest.hexdigest(), pack["revision"])
        self.assertEqual(hashlib.sha256(inventory.encode()).hexdigest(), pack["inventory"])

    def test_scene(self):
        scene = json.loads((LAYOUT / "topper-layout.json").read_bytes())
        self.assertEqual(scene["closedSwitch"], "T3")
        self.assertEqual([s["switch"] for s in scene["states"]], ["T1", "T2"])
        poses = [scene["image"]] + [s["image"] for s in scene["states"]]
        self.assertEqual(poses + ["Venom04.jpg"], [p[0] for p in PINS])
        self.assertFalse(list(LAYOUT.glob("*.jpg")))
        for light in scene["lights"] + scene["letters"]:
            for channel in light.get("rgb", [light.get("lamp")]):
                self.assertIn(channel, range(1024))
            self.assertEqual(len(light["rect"]), 4)

    @unittest.skipUnless(os.environ.get("KIKI_TEST_PHOTO_SOURCES") == "1", "network opt-in")
    def test_anonymous_sources(self):
        self.assertEqual(len(PINS), 4)
        for name, url, size, expected in PINS:
            with self.subTest(name=name), urllib.request.urlopen(url, timeout=30) as response:
                self.assertTrue(response.geturl().startswith("https://"))
                data = response.read(int(size) + 1)
                self.assertEqual(len(data), int(size))
                self.assertEqual(hashlib.sha256(data).hexdigest(), expected)


if __name__ == "__main__":
    unittest.main()
