# Third-party component inventory (kiki-gadget application)

This register covers only dependencies owned or distributed by Gadget. The Kiki
runtime, ANGLE libraries, decoder, and VPX plugin are separately owned and
packaged by the plugin distribution; Gadget neither builds nor redistributes
them.

The native application does not link Qt, miniaudio, Python, or ANGLE.
The Windows EXE carries separate drawing tools with their own DLLs.
Gadget uses Windows system APIs and late-loads
the separately installed Kiki runtime through the ABI-v9 declarations tracked
under `src/runtime_abi/`.

| Component | Version/source | Integration and distribution | License evidence and package action | Status |
| --- | --- | --- | --- | --- |
| Marked | 18.0.14, official `marked` npm distribution | Embedded offline Markdown renderer for Table Workshop. | MIT; full license embedded as `KIKI_MARKED_LICENSE`; file hashes and source archives in `src/third_party/workshop/provenance.json`. | **Embedded JavaScript** |
| highlight.js | 11.12.0, official `@highlightjs/cdn-assets` distribution | Embedded offline highlighter, common languages plus VBScript. | BSD-3-Clause; full license embedded as `KIKI_HIGHLIGHT_LICENSE`; provenance alongside Marked. | **Embedded JavaScript** |
| Microsoft WebView2 SDK | 1.0.4191.47, official NuGet package | Generated header and embedded, late-loaded x64 loader for the Playfield Tools window. The Evergreen browser runtime is separately installed on Windows. | Unmodified license and notice embedded and installed under `licenses/webview2`; provenance at `src/third_party/webview2/README.md`. | **Embedded loader, separate browser runtime** |
| [RARLAB UnRAR](https://www.rarlab.com/rar_add.htm) | Windows x64 command-line tool 7.30 | Optional download for VPX tables and backglasses. Runs separately. | The vendor's license stays beside `UnRAR.exe` in `KikiData/tools/unrar/`. | Downloaded on request |
| LZMA SDK (Igor Pavlov) | 26.03, the current release on 2026-09-11; the C decoder subset its `7zDec` sample builds | Statically linked as `kiki_lzma` for backglass 7z reading; no external archiver or DLL, no encoder or AES. | Public domain; the SDK's `lzma-sdk.txt` at `src/third_party/lzma/lzma-sdk.txt`, embedded as `KIKI_LZMA_LICENSE`. Source URL and SHA-256 in `src/third_party/Lzma.md`. | **Embedded, source available** |
| MSYS2 UCRT64 GCC language support | The producing compiler is recorded in local build evidence. | `-static -static-libgcc -static-libstdc++` links required support into `kiki-gadget.exe`; no compiler runtime DLL is shipped. | GCC libraries are covered by their upstream licenses and the GCC Runtime Library Exception. | **No app-local runtime DLLs** |
| Stern badges and Insider Connected avatars | Stern-hosted image files | A confirmed user action requests one game’s badges or the shared avatar gallery. The executable includes only original Kiki artwork for these features. | Keep third-party images out of builds and release packages. | Downloaded on request |
| Stern Pinball service manuals and playfield illustrations | [Per-model source URLs, page numbers and hashes](src/app/resources/playfield_defaults/README.md) | Opening a supported playfield fetches its manual directly from Stern and renders locally. | Exclude PDFs and generated PNGs from source and distributions. | Local cache |
| Embedded CPython 3.14.11 | [Credits and upstream sources](src/third_party/playfield/SOURCES.md) and [archive hashes](src/third_party/playfield/windows.json) | Each Windows EXE carries the upstream Python archive. Both editions run the same isolated tools. | Preserve PSF and bundled notices. Before publishing, verify the redistribution terms for all bundled DLLs and provide matching source and build materials with the release. | **Embedded archives** |

Windows SDK libraries listed by the executable import-contract test are
operating-system components and are not copied into the package. Developers
can also use Python and PyYAML to regenerate the scenario manifest. This
workflow is independent of the local playfield renderer.

Optional topper conversion late-loads Windows Media Foundation and uses the
Windows-supplied MPEG-4 Part 2 decoder and H.264 encoder. Gadget does not bundle
FFmpeg, x264, or another encoder/decoder, and does not download paid codec
extensions. Windows components remain subject to Microsoft's Windows terms;
this is not a claim that the H.264 format is patent-free. Availability depends
on the installed Windows media components (Windows N may need the Media Feature
Pack). References: [supported formats](https://learn.microsoft.com/en-us/windows/win32/medfound/supported-media-formats-in-media-foundation)
and [H.264 encoder](https://learn.microsoft.com/en-us/windows/win32/medfound/h-264-video-encoder).

The installer also includes unmodified **vpxtool 0.40.4**, an Apache-2.0-licensed
public release from https://github.com/francisdb/vpxtool/releases/tag/v0.40.4.
Its license ships alongside the tool. The release ZIP and checksum are recorded
in `packaging/vpxtool/README.md`; the same ZIP is embedded in Gadget so signed
app updates can restore their matching tool without a separate download.

## Optional external Radium Viewer

Gadget can launch a user-installed Radium Viewer through its isolated Python
environment. No viewer source, Python interpreter, PySide6, PyOpenGL or Pillow
is embedded, downloaded or distributed by this integration. The supplied
two-file viewer archive did not include license evidence; bundling it would
require a separate provenance and redistribution review.
