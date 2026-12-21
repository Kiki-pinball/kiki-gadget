# Achievement catalogue

Both editions use the launch data export in `catalog.json`. It contains
game definitions and the filenames needed for optional downloads. The
maintainers review and export changes in a private repository. Keep the games, badge references and logo list in sync. Run `python -B tools/tests/test_insider_catalog.py`
from the Gadget repository root. No private checkout or network access
is needed to build or run Gadget.

CMake generates one `<game_family>/achievements.json` resource per game.
Original Kiki images work offline. A confirmed download requests only the
selected game's missing badges or the shared set of missing avatars.
Gadget stores them under `KikiData/assets/insider/`. It reuses existing
badge packs and preserves explicitly configured libraries. The catalog
contains no player records, saved progress, image files or review history.

## Credits

Original catalog contributions © 2026 Kiki Project contributors
([GPL-3.0-or-later](../../../../COPYING)). Game names, characters and third-party
materials remain the property of their respective owners.

## Definition fields

| Field | Meaning |
| --- | --- |
| `key` | Stable identity used to match saved progress |
| `title`, `description`, `category` | Viewer text |
| `points` | Points shown in the viewer |
| `image.file` | Reference filename under the game's `images/` directory |
| `objective` and `property` | Reviewed gameplay mappings, empty when unknown |
| `progress_max` | Completion threshold for an event or a counter |

Game-level fields identify the schema, game family, display name, and snapshot
service code where available. One catalogue serves every model and software
version of that game. PNG files must be at most 2 MiB.

An objective definition can look like this.

```json
{
  "key": "example_switch",
  "title": "Switch Test",
  "description": "Close the example switch.",
  "category": "Examples",
  "points": 1,
  "objective": "EXAMPLE_SWITCH",
  "property": "",
  "progress_max": 1,
  "image": { "file": "badge.png" }
}
```

Use the actual reference filename in the export. An entry
without `objective` or `property` remains visible, but is omitted from the
endpoint response. Never infer a game event from a display title.
