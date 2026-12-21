# Playfield drawing tools for Windows x64

Windows Full and Lite each embed the original CPython ZIP, Kiki's
generator and the license notices. Both editions share the same extracted
files. No Python installer or package manager runs. Only a missing service
manual is fetched when preparing a drawing.

| Component | License and credits | Source and build instructions |
| --- | --- | --- |
| [Embedded CPython 3.14.11](https://www.python.org/downloads/release/python-31411/) | Python Software Foundation and contributors. See `python/LICENSE.txt` for the PSF license and bundled notices. | [CPython source](https://www.python.org/ftp/python/3.14.11/Python-3.14.11.tar.xz), including PCbuild and Tools/msi |

Original Gadget code and the drawing generator are Kiki Project contributions
under GPL-3.0-or-later. See the [Gadget source](https://github.com/Kiki-pinball/kiki-gadget),
including `tools/playfield_manuals.py` and `src/modules/workspace/tooling/PlayfieldPython.h`.
`src/third_party/playfield/windows.json` records the original distribution
URL, archive size and SHA-256 digests of the ZIP and extracted files.
All upstream components retain their own terms.

Stern Pinball's manuals and illustrations are obtained from the manual URLs
listed under `src/app/resources/playfield_defaults`. They are separate from
these software licenses. The manual and drawing caches are for local use.
