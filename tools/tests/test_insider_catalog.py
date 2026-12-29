"""Exercise the bundled achievement resources without a cabinet or an account."""
import copy
import json
from pathlib import Path
import sys
import tempfile
import unittest


TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))
import prepare_insider_catalog as catalog


RESOURCES = TOOLS.parent / "src/app/resources"
SOURCE = RESOURCES / "achievement_library/catalog.json"
MEDALS = RESOURCES / "insider_artwork/badges"


class InsiderCatalog(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.folder = Path(directory.name)
        self.out = self.folder / "insider"
        self.data = json.loads(SOURCE.read_text(encoding="utf-8"))

    def prepare_copy(self):
        path = self.folder / "input.json"
        path.write_text(json.dumps(self.data), encoding="utf-8")
        catalog.prepare(path, MEDALS, self.out)

    def test_bundled_profiles_keep_their_own_rules_keys_and_badges(self):
        catalog.prepare(SOURCE, MEDALS, self.out)
        families = {
            "JPP": "JURASSIC_PARK_THE_PIN",
            "SWH": "STAR_WARS_ELG",
            "MET": "METALLICA_REMASTERED",
        }
        header = (self.out / "AchievementSeeds.h").read_text(encoding="utf-8")
        badges = (self.out / "InsiderBadgesIndex.h").read_text(encoding="utf-8")
        games = {game["game_id"]: game for game in self.data["games"]}
        self.assertTrue(families.keys() <= games.keys())
        self.assertEqual(len(list(self.out.glob("*.json"))), len(games))
        for source, game in games.items():
            family = families.get(source, source)
            with self.subTest(family=family):
                bundled = json.loads((self.out / (family + ".json")).read_text(encoding="utf-8"))
                self.assertEqual(bundled, dict(game, game_id=family))
                self.assertEqual(header.count(f'L"{family}/achievements.json"'), 1)
                if source in families:
                    self.assertNotIn(f'L"{source}/achievements.json"', header)
                    self.assertIn(f'if (family == "{family}") return "{source}";', header)
                for name in {row["image"]["file"] for row in game["achievements"]}:
                    self.assertIn(f'"{source}/{name}"', badges)
        self.assertEqual(json.loads(SOURCE.read_text(encoding="utf-8")), self.data)

    def test_similar_family_names_do_not_match(self):
        sample = copy.deepcopy(next(g for g in self.data["games"] if g["game_id"] == "SWH"))
        sample["game_id"] = "SWH_EXTRA"
        self.data["games"].append(sample)
        self.data["badges"].update({key.replace("SWH/", "SWH_EXTRA/"): value
                                    for key, value in self.data["badges"].items() if key.startswith("SWH/")})
        self.prepare_copy()
        self.assertEqual(json.loads((self.out / "SWH_EXTRA.json").read_text(encoding="utf-8")), sample)

    def test_colliding_profile_families_fail_before_writing(self):
        sample = copy.deepcopy(next(g for g in self.data["games"] if g["game_id"] == "MET"))
        sample["game_id"] = "METALLICA_REMASTERED"
        self.data["games"].append(sample)
        self.data["badges"].update({key.replace("MET/", "METALLICA_REMASTERED/"): value
                                    for key, value in self.data["badges"].items() if key.startswith("MET/")})
        with self.assertRaisesRegex(ValueError, "Ambiguous achievement family for MET"):
            self.prepare_copy()
        self.assertFalse(self.out.exists())

    def test_conflicting_manufacturer_code_does_not_silently_reassign_a_game(self):
        game = next(g for g in self.data["games"] if g["game_id"] == "JPP")
        game["stern_game_code"] = "OTHER"
        with self.assertRaisesRegex(ValueError, "Ambiguous achievement family for JPP"):
            self.prepare_copy()
        self.assertFalse(self.out.exists())


if __name__ == "__main__":
    unittest.main()
