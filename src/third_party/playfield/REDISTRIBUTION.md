# Windows playfield tools redistribution review

**December 18, 2026 · Hold external distribution of these binaries.**

This review covers the Windows x64 CPython ZIP pinned in [windows.json](windows.json)
and the drawing generator in Full and Lite. It covers free beta downloads too.
Local development can proceed. This is an engineering review of distribution
materials, not a legal opinion or a review of unrelated Gadget dependencies.

## Findings

| Component | Verified in the pinned files | Remaining release work |
| --- | --- | --- |
| CPython 3.14.11 | The original embedded ZIP contains 37 files, including `LICENSE.txt` with the PSF license and third-party notices. It includes `vcruntime140.dll` and `vcruntime140_1.dll`. | Keep the complete notice. Review its Microsoft Distributable Code section with the applicable [Microsoft redistribution terms](https://learn.microsoft.com/en-us/cpp/windows/redistributing-visual-cpp-files). Document the redistribution grant and how users and downstream distributors receive and agree to the applicable terms. |
| Stern manuals and drawings | Model metadata records URLs, pages and expected hashes. The tools load the selected PDF from Stern or local storage. | Keep PDFs, generated images and populated caches out of source exports, installers, sample data and binary packages. [Public availability](https://wp.sternpinball.com/manuals/) alone does not establish permission to redistribute illustrations. Review the proposed local extraction use separately. |

The Windows generator uses the standard library and Windows GDI+ to
decode images from verified byte ranges. No third-party PDF engine or
Python package ships with the interpreter. The standalone Linux and macOS
command uses a user-installed copy of Pillow for JPEG decoding.

## Source delivery

Original Gadget code uses [GPLv3 or later](../../../COPYING).

For downloads, publish the version-matched source, build scripts, patches and
notices alongside both EXEs at no additional charge. Cover the generator and
the complete applicable Gadget source. Keep the source available with the
downloads and test access without a private account.
Never publish private development inputs as a shortcut. If the required
material cannot be distributed, change the build inputs or obtain appropriate
licenses before release.

## Source archive evidence

These are SHA-256 digests observed after downloading and opening the
[upstream sources](SOURCES.md). They identify the reviewed files. They do
not prove which patches or flags produced third-party binaries.

| File | SHA-256 |
| --- | --- |
| Python-3.14.11.tar.xz | `700b6544c39dab58dcde2d9358e77a3408995aa1bf9fa6eb51105432fe4e6335` |
