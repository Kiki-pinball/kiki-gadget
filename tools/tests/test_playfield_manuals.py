"""Exercise the on-demand/standalone extractor with synthetic pixel data only."""

import hashlib
import importlib.util
import io
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import zlib


module = importlib.util.spec_from_file_location(
    "playfield_manuals", Path(__file__).resolve().parents[1] / "playfield_manuals.py")
manuals = importlib.util.module_from_spec(module)
module.loader.exec_module(manuals)


def digest(data):
    return hashlib.sha256(data).hexdigest()


class ManualDrawingTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.data = b"dummy" + zlib.compress(bytes(range(6)))
        self.image = manuals.png(bytes(range(6)), 3, 2)
        self.spec = dict(input=[3, 2], pixels=[5, len(self.data) - 5], grayscale=True,
                         width=3, height=2, sha256=digest(self.image))
        self.source = dict(game_id="MODEL_LE", manual_bytes=len(self.data),
                           manual_url="https://wp.sternpinball.com/wp-content/uploads/2025/01/Model.pdf",
                           manual_sha256=digest(self.data), drawings={"playfield.png": self.spec})
        self.pdf = self.root / "manuals/Model.pdf"
        self.png = self.root / "playfield-diagrams/MODEL_LE/artwork/playfield.png"
        network = patch.object(manuals.urllib.request, "urlopen", return_value=io.BytesIO(self.data))
        self.open = network.start()
        self.addCleanup(network.stop)

    def test_cache_shared_by_all_versions_can_be_used_offline(self):
        for version in ("0.0.1", "1.16.0", "99.0.1"):
            self.source["profile_id"] = "MODEL_LE/" + version
            manuals.prepare(self.source, self.root, offline=version != "0.0.1")
            self.assertEqual(self.png.read_bytes(), self.image)
            if version == "0.0.1":
                self.png.unlink()  # Regenerate offline with only the PDF.
            elif version == "1.16.0":
                self.pdf.unlink()  # Use the verified image alone.
        self.open.assert_called_once()
        self.assertEqual(self.open.call_args.args[0].full_url, self.source["manual_url"])

    def test_different_edition_does_not_reuse_the_drawing(self):
        manuals.prepare(self.source, self.root)
        self.pdf.unlink()
        self.source["game_id"] = "MODEL_PRO"
        with self.assertRaises(FileNotFoundError):
            manuals.prepare(self.source, self.root, offline=True)
        self.open.assert_called_once()

    def test_changed_pdf_at_same_url_cannot_use_old_offsets(self):
        self.open.return_value = io.BytesIO(b"wrong" + self.data[5:])
        with patch.object(manuals, "render") as render:
            with self.assertRaises(ValueError):
                manuals.prepare(self.source, self.root)
            render.assert_not_called()
        self.assertFalse(self.pdf.exists())
        self.assertFalse(self.png.exists())

    def test_preserve_conflicting_pdf_and_drawing_and_reuse_verified_alternates(self):
        manuals.publish(self.pdf, b"newer" + self.data[5:])
        manuals.publish(self.png, b"local override")
        manuals.prepare(self.source, self.root)
        recovered = self.png.parent / "verified" / (digest(self.image) + ".png")
        pinned = self.pdf.parent / "verified" / digest(self.data) / self.pdf.name
        self.assertEqual(self.pdf.read_bytes(), b"newer" + self.data[5:])
        self.assertEqual(self.png.read_bytes(), b"local override")
        self.assertEqual(pinned.read_bytes(), self.data)
        self.assertEqual(recovered.read_bytes(), self.image)
        self.pdf.unlink()
        recovered.unlink()
        manuals.prepare(self.source, self.root, offline=True)
        self.png.unlink()
        pinned.unlink()
        manuals.prepare(self.source, self.root, offline=True)
        self.open.assert_called_once()

    def test_unverified_secondary_drawing_is_not_published(self):
        self.source["drawings"]["upper.png"] = dict(self.spec, sha256="0" * 64)
        with self.assertRaises(ValueError):
            manuals.prepare(self.source, self.root)
        self.assertFalse(self.png.exists())
        self.assertFalse((self.png.parent / "upper.png").exists())

    def test_rotated_padded_viewport_and_bad_crop(self):
        rotated = dict(self.spec, rotation=90, pad=True, left=-1, top=-1, width=4, height=5)
        white = b"\xff" * 4
        rows = [white, b"\xff\x03\x00\xff", b"\xff\x04\x01\xff", b"\xff\x05\x02\xff", white]
        self.assertEqual(manuals.render(self.data, rotated), manuals.png(b"".join(rows), 4, 5))
        with self.assertRaises(ValueError):
            manuals.render(self.data, dict(rotated, top=10))

    def test_malformed_recipe_cannot_select_a_new_destination_or_url(self):
        for invalid in (dict(game_id="../MODEL"), dict(manual_url="https://example.org/Model.pdf"),
                        dict(manual_sha256="../foo"), dict(drawings={"../other.png": self.spec})):
            with self.subTest(invalid=invalid), self.assertRaises(ValueError):
                manuals.prepare(dict(self.source, **invalid), self.root)
        self.open.assert_not_called()


if __name__ == "__main__":
    unittest.main()
