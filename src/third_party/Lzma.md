# LZMA SDK

`lzma/` holds the unmodified C decoder subset of Igor Pavlov's LZMA SDK
26.03, downloaded from
https://github.com/ip7z/7zip/releases/download/26.03/lzma2603.7z on
2026-09-11 (the current release linked from https://7-zip.org/sdk.html).

Archive SHA-256:
`86c213f752520ab5325c310f50bef63ec344b56dd1c80b0246d06dc6cec953b2`.

The files are the SDK's `C/` sources that its own `Util/7z/7zDec` sample
builds (7z container parsing, LZMA, LZMA2, PPMd, BCJ/BCJ2/branch/Delta
filters, CRC, file and stream helpers) plus the headers they include and
`DOC/lzma-sdk.txt`, the SDK's licence and contents note. No encoder,
multithreading, XZ, or AES source is included: an encrypted 7z is refused,
not decrypted.

Gadget compiles them as the `kiki_lzma` static library in `Lzma.cmake` with
the sample's `Z7_PPMD_SUPPORT` and `Z7_EXTRACT_ONLY` definitions. It ships
no 7-Zip DLL or executable. `lzma-sdk.txt` is embedded in Gadget as
`KIKI_LZMA_LICENSE`.

The wrapper in `modules/game_import/archive/sevenzip/` uses this library
only for reading 7z archives. It lists members, skips links, refuses
encrypted or unsupported coders, decodes one member into memory (the SDK
verifies the member's CRC), and writes it to a caller-created file. The SDK
never chooses an extraction destination. Checksum, write, and size failures
remove the partial output before the backglass installer can activate it.

LZMA SDK is written and placed in the public domain by Igor Pavlov. Some
code in LZMA SDK is based on public domain code from another developers:
PPMd var.H (2001) by Dmitry Shkarin and SHA-256 by Wei Dai (Crypto++
library). Anyone is free to copy, modify, publish, use, compile, sell, or
distribute the original LZMA SDK code, either in source code form or as a
compiled binary, for any purpose, commercial or non-commercial, and by any
means.
