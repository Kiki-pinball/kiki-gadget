"""Compile the reviewed public data into offline seeds and an opt-in artwork index."""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re
from urllib.parse import unquote


# These exports use the artwork code in place of the cabinet's profile
# family. Only the bundled catalogue changes names. Keep the original badge
# keys so explicit downloads and existing local images are still found.
PROFILE_FAMILIES = {
    "JPP": "JURASSIC_PARK_THE_PIN",
    "MET": "METALLICA_REMASTERED",
    "SWH": "STAR_WARS_ELG",
}


def checked(value, pattern, subject):
    if not isinstance(value, str) or not re.fullmatch(pattern, value):
        raise ValueError(f"Invalid {subject}")
    return value


def unique(items):
    obj = dict(items)
    if len(items) != len(obj):
        raise ValueError("Duplicate JSON field in catalog")
    return obj


def validate(data):
    if set(data) != {"schema", "games", "badges", "avatars"} or data["schema"] != 1:
        raise ValueError("Unknown catalog format")
    expected, families = set(), set()
    for game in data["games"]:
        if set(game) != {"schema_version", "game_id", "game_name", "stern_game_code", "achievements"}:
            raise ValueError("Unexpected catalog fields")
        family = checked(game["game_id"], r"[A-Z0-9_]{1,64}", "game family")
        if family in families or game["schema_version"] != 1 or not 0 < len(game["achievements"]) <= 512:
            raise ValueError(f"Invalid or duplicate game {family}")
        families.add(family)
        keys = set()
        for entry in game["achievements"]:
            if set(entry) != {"key", "title", "description", "category", "points", "objective",
                              "property", "progress_max", "image"} or set(entry["image"]) != {"file"}:
                raise ValueError(f"Unexpected fields in {family}")
            key = checked(entry["key"], r"[a-zA-Z0-9_][a-zA-Z0-9_.-]{0,127}", "key")
            if key in keys or entry["category"].endswith(" Experiments"):
                raise ValueError(f"Duplicate or experimental entry in {family}")
            keys.add(key)
            name = checked(entry["image"]["file"], r"reference-[a-f0-9]{1,32}\.png", "badge reference")
            expected.add(f"{family}/{name}")
    if not families or set(data["badges"]) != expected or not data["avatars"]:
        raise ValueError("Missing or unrelated artwork")
    # The verified reference name is also the shared cache key. Require a
    # one-to-one mapping even for icons used by more than one game.
    files, objects = {}, {}
    for key, obj in data["badges"].items():
        name = key.split("/")[1]
        checked(obj, r"(?:[a-zA-Z0-9_-]|%[89A-F][0-9A-F]){1,180}\.(?:png|webp)", "Stern badge filename")
        unquote(obj, errors="strict")
        if files.setdefault(name, obj) != obj or objects.setdefault(obj, name) != name:
            raise ValueError("Ambiguous shared badge filename")
    for key, obj in data["avatars"].items():
        checked(key, r"[a-zA-Z0-9_-]{1,64}", "avatar name")
        if obj != key + ".png" or key.lower().startswith("kiki-"):
            raise ValueError("Unrecognized avatar object")


def write(path, text):
    payload = text.encode()
    if not path.is_file() or path.read_bytes() != payload:
        path.write_bytes(payload)


def prepare(catalog: Path, defaults: Path, out: Path):
    data = json.loads(catalog.read_text(encoding="utf-8"), object_pairs_hook=unique)
    validate(data)
    aliases = {}
    families = {game["game_id"] for game in data["games"]}
    for game in data["games"]:
        source = game["game_id"]
        if source in PROFILE_FAMILIES:
            family = PROFILE_FAMILIES[source]
            if game["stern_game_code"] != source or family in families:
                raise ValueError(f"Ambiguous achievement family for {source}")
            aliases[family] = source
            game["game_id"] = family
    out.mkdir(exist_ok=True, parents=True)
    seed_rows = []
    resources = ["#include <windows.h>"]
    for index, game in enumerate(data["games"]):
        family = game["game_id"]
        path = out / (family + ".json")
        write(path, json.dumps(game, ensure_ascii=False, separators=(",", ":")) + "\n")
        key = f"KIKI_ACHIEVEMENT_{9400 + index}"
        resources.append(f'{key} RCDATA "{path.resolve().as_posix()}"')
        seed_rows.append(f'    {{L"{family}/achievements.json", L"{key}"}},')
    badge_rows = []
    digest = hashlib.sha256()
    for i, file in enumerate(sorted(defaults.glob("*.png"))):
        png = file.read_bytes()
        if not png.startswith(b"\x89PNG\r\n\x1a\n") or len(png) > 2**21:
            raise ValueError("Invalid default badge")
        digest.update(png)
        key = f"KIKI_DEFAULT_BADGE_{i}"
        resources.append(f'{key} RCDATA "{file.resolve().as_posix()}"')
        badge_rows.append(f'    L"{key}",')
    if not badge_rows:
        raise ValueError("No default badges")
    write(out / "AchievementSeeds.rc", "\n".join(resources) + "\n")
    write(out / "AchievementSeeds.h", "\n".join([
        "#pragma once",
        "#include <string>",
        "inline std::string achievementBadgeFamily(const std::string &family) {",
        *(f'    if (family == "{family}") return "{code}";' for family, code in sorted(aliases.items())),
        "    return family;",
        "}",
        "struct AchievementSeedResource { const wchar_t *path; const wchar_t *id; };",
        "inline constexpr AchievementSeedResource kAchievementSeeds[] = {", *seed_rows, "};",
        "inline constexpr const wchar_t *kAchievementDefaultBadges[] = {", *badge_rows, "};",
        f'inline constexpr const char kBadgeRevision[] = "{digest.hexdigest()}";', ""]))
    # Only filename leaves enter the generated index. The host and both URL
    # prefixes are fixed by Gadget. Equal object names share one cached PNG.
    for kind, symbol in (("badges", "kBadges"), ("avatars", "kAvatars")):
        rows = []
        for key, obj in sorted(data[kind].items()):
            cached = key.split("/")[1] if kind == "badges" else obj
            rows.append(f'    {{"{key}", "{obj}", "{cached}"}},')
        write(out / f"Insider{kind.title()}Index.h", "\n".join([
            "#pragma once", '#include "modules/launchpad/artwork/InsiderArtwork.h"',
            "namespace kiki::native::insider_artwork {",
            f"inline constexpr Asset {symbol}[] = {{", *rows, "};", "}", ""]))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("catalog", type=Path)
    parser.add_argument("defaults", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    prepare(args.catalog, args.defaults, args.output)
