# Bundled vpxtool

Unmodified Windows x64 release 0.40.4 from https://github.com/francisdb/vpxtool/releases/tag/v0.40.4.

Archive SHA-256: 5c8216866fedc3de7414858bf67792c8743d2f3408f9440cf12206a0eee28292

Executable SHA-256: a16f43d074d372795ef1425523f0f45a1cc5f1190695337f7c8170334737c41e

Verified against the upstream release asset digest on 2026-12-07. Defender's
custom scan completed without a detection. Qualification covered embedded
script reads/imports and a lossless 533-file table extract/assemble roundtrip.
This version retains saved Ball support for physical-trough authoring.

The archive is embedded so signed Gadget updates carry their matching tool.
The installer also installs the tool under tools/vpxtool. Gadget can restore it
from its embedded copy when absent or outdated. See LICENSE.txt.
