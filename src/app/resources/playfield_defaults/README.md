# Playfield maps and optional drawings

Full and Lite share offline device maps. Each folder names an exact
model, including the edition. A profile such as `AEROSMITH_PRO/1.0` uses
`AEROSMITH_PRO` for every revision. The 2023 Stranger Things Premium
drawing has its own model key and stays separate from the LE.

## Get a drawing

Open a supported playfield in Windows Full or Lite. Windows Full can browse the
maps without a running game. It looks up the game and edition independently of
the firmware revision or availability of a runtime profile. Only the selected
drawing needs preparation. The device grid is ready immediately. On the first
visit, a progress dialog tracks preparation, verification
and display. Choose **Continue in background** to use the grid while Gadget
works. Loading a drawing preserves edits, selection, zoom and pan. If the network is
unavailable, keep using the grid and choose **Retry drawing** later.

Each Windows EXE includes [Python and the extractor](../../../third_party/playfield/SOURCES.md).
On the first missing drawing Gadget silently unpacks Python into
`KikiData/tools/playfield-python/` and verifies the archive and the
extracted files. Full and Lite share this folder, including the licenses and
source links. No installer, system Python, account or PATH change is needed.
The extractor reads the embedded images directly using Python's standard
library and the Windows GDI+ JPEG decoder.

Gadget checks the size and SHA-256 of the exact Stern Pinball service manual
and generates the model's drawings locally. **Manuals** in Full opens that
same PDF offline. If there is no verified copy, Manuals opens the manufacturer's
link. Cached drawings work offline without launching Python.

## Windows packaging

The Windows CMake configuration fetches the CPython ZIP listed
in [windows.json](../../../third_party/playfield/windows.json) into the build
directory and checks its size and SHA-256 hash. For an offline build,
pass `-DKIKI_PLAYFIELD_ARCHIVE_DIR=<absolute directory>` with the ZIP
under its original name. Both editions embed the same 12.7 MB ZIP.
Keep generated drawings and manuals outside the build inputs.

## Command line and other platforms

For standalone generation, use Python 3. On Linux and macOS, install
Pillow with `python -m pip install Pillow` for JPEG images and masks.
Developers can override the Windows managed environment by setting `KIKI_PLAYFIELD_PYTHON`
to the absolute path of their configured interpreter.

From the repository root, use the following commands to generate a single
model, prepare all models or verify an offline cache. Linux and macOS Lite
users can reopen the viewer after running the generator.

```sh
python tools/playfield_manuals.py --game SWORD_OF_RAGE_LE
python tools/playfield_manuals.py --all
python tools/playfield_manuals.py --offline --all
```

On Windows the shared root is `%LOCALAPPDATA%\Kiki\KikiData`. Other systems
use `$XDG_DATA_HOME/Kiki/KikiData`, defaulting to `~/.local/share/Kiki/KikiData`.
The command accepts `--data-root` for an isolated cache. PDFs retain Stern's
filenames under `manuals/`. Drawings go under
`playfield-diagrams/<MODEL>/artwork/`. Existing files with different hashes
are preserved. When a name conflicts, the verified copy goes in
`manuals/verified/<PDF SHA-256>/` or `artwork/verified/<PNG SHA-256>.png`.

## Sources and verification

For a drawing from a Stern Pinball service manual, `source.json` records
the original URL, size, SHA-256 and one-based PDF pages.
Each drawing records `pixels` and, when present, `palette` and `alpha` as
zero-based byte offsets and lengths in that exact PDF. The generator checks
the entire PDF before accessing those ranges. A revised manual needs new
ranges and a fresh comparison with the layout before updating its hash.

`input` and `mask_size` give the source dimensions. The extractor applies
the mask, rotates the image if specified, resizes it to `sheet`, then crops
at `left` and `top`. Some recipes place the result on a padded canvas
to match a firmware drawing's coordinate system. Black Knight LE has
separate upper and main images. Generated PNGs must match `sha256` before
saving. The `legacy_sha256` list applies only to existing cached files.
Keep manuals and images out of Git and release packages.

When an `artwork` value starts with `firmware:`, Windows Full can read the
declared service-menu PNG from the selected extracted game or ROM set.
User artwork and verified cached drawings take priority. If the image is
missing or fails to decode, the viewer can prepare the matching manual
drawing on demand. Check positions for each device group against both
images before adding a fallback. A new firmware version of the same model
uses the existing recipe. Keep game artwork out of this directory and the EXE.

## Device positions

Kiki's first-pass positions use the referenced service pages.
Positions are approximate. A pair gives the fraction across and down the
drawing. A list of pairs represents several locations for one device. The
King Kong maps are different: their manual IDs and normalized positions come
unchanged from the exact `ui_profile_firmware.json` named by `kiki_layout`.

The common cabinet references use the reviewed Aerosmith LE / Premium
positions. Match controls by their names within each model's inventory.
Start, tournament and action lights can share their button's position.
Coin Enable uses the six coin positions. Flipper button contacts share
their cabinet side. Keep mechanical end-of-stroke switches on the mechanism.
The tilt pendulum is an estimate. Keep separate cabinet surfaces intact.

For a missing standard trough, the row runs from switch 6 at the left
to switch 1 at the eject end. The median left point from the stacked
standard maps was `[0.67, 0.88727]`. Where a stack already existed, its own
point anchors switch 6. From switch 6, advance by `[0.02805, -0.00702]`
per switch. The separate jam switch sits 0.012 above switch 1. These
spacings come from the 20 previously separated rows. Preserve those rows
and keep lower-playfield troughs independent.

Aerosmith LE / Premium uses the upper inset on manual page 12. Pages
15 and 19 locate its switches and lights. Switch 13 is the cabinet
button, 14 is the upper end-of-stroke switch and 60 is the exit on the
main diagram. The Pro edition has a separate map.

### Saved copies of early defaults

An additive update can include `extends_default_sha256` in `layout.json`.
Compute it from the exact predecessor as UTF-8, joining the model key,
old layout and inventory with one LF between each. Use compact JSON with
sorted object keys and the original number tokens. Only add this marker
after verifying all previous positions and the inventory are unchanged.
The selected model can then use the additions in memory on an exact match.
Differences in coordinates, removed devices or inventory preserve the whole
user layout. Opening a map never writes to the user directory. Keep the
marker on save so removing the new positions remains an intentional edit.

### Device identities

* **Address maps** use wire addresses from a known profile. The inventory
  supplies the corresponding manual numbers for live diagnostics.
* **Manual maps** use the printed numbers directly, grouped by lamps,
  switches and drivers. When a runtime profile reports the matching model,
  group and number, the viewer can display its activity. Use a known wire
  address to distinguish repeated numbers. Unreported or ambiguous devices
  remain unknown.

Full saves edits in the user's playfield layouts directory. Those edits
take priority over built-in positions. Lite reads the defaults without
enabling editing. The optional catalog can add other models. Keep extracted
game art, ROMs, manuals and generated profiles out of this directory.
