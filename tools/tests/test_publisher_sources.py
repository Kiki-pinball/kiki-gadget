"""The standalone release signer compiles exactly the sources of the application's publisher target."""
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[2]


def block(text, start):
    """Source names of the first parenthesised CMake call that begins with start."""
    body = text[text.index(start) + len(start):]
    body = body[:body.index(")")]
    return {Path(name.strip('"')).name for name in re.findall(r'[^\s]+\.cpp"?', body)}


class PublisherSources(unittest.TestCase):
    def test_standalone_signer_matches_the_application_target(self):
        cmake = ROOT / "src/cmake"
        application = (cmake / "windows/cmake/Application.cmake").read_text(encoding="utf-8")
        bundles = (cmake / "windows/cmake/SourceBundles.cmake").read_text(encoding="utf-8")
        preparation = (cmake / "PreparationSources.cmake").read_text(encoding="utf-8")
        expected = (block(application, "set(KIKI_UPDATE_PUBLISHER_SOURCES")
                    | block(bundles, "kiki_source_bundle(kiki_signed_update")
                    | block(preparation, "set(KIKI_PREP_JSON") | {"PublicEdition.cpp"})
        # The application target links these four groups and nothing else.
        target = application[application.index("add_executable(kiki_update_publisher"):]
        target = target[:target.index(")")]
        self.assertEqual(sorted(set(re.findall(r"\$\{(\w+)\}", target))),
                         ["KIKI_GADGET_EDITION_SOURCE", "KIKI_JSON_OBJECTS", "KIKI_SIGNED_UPDATE_OBJECTS",
                          "KIKI_UPDATE_PUBLISHER_SOURCES"])
        standalone = block((ROOT / "tools/publisher/CMakeLists.txt").read_text(encoding="utf-8"),
                           "add_executable(kiki_update_publisher")
        self.assertEqual(standalone, expected)
        self.assertEqual(len(expected), 16)


if __name__ == "__main__":
    unittest.main()
