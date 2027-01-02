"""Exercise indexed card reads with synthetic ZIPs and a tiny FAT partition."""
import os
from pathlib import Path
import random
import struct
import subprocess
import sys
import tempfile
import zipfile


def main(worker):
    with tempfile.TemporaryDirectory(prefix="card stream ") as temp:
        root = Path(temp)
        raw = root / "card.raw"
        archive = root / "card.zip"
        data = bytearray(512 * 65)
        struct.pack_into("<B3xII", data, 450, 6, 1, 64)
        data[510:512] = data[1022:1024] = b"\x55\xaa"
        struct.pack_into("<HBHBHHBH", data, 523, 512, 1, 1, 1, 16, 64, 248, 1)
        data[1024:1029] = b"\xf8\xff\xff\xff\x0f"
        data[1536:1547] = b"ZIMAGE     "
        struct.pack_into("<HI", data, 1562, 2, 4)
        data[2048:2052] = b"test"
        rng = random.Random(17)
        # Incompressible, repeated and zero regions cross multiple seek points.
        data.extend(rng.randbytes(4300000))
        data.extend(rng.randbytes(24001) * 210)
        data.extend(bytes(5000000))
        raw.write_bytes(data)

        def run(mode):
            subprocess.run([worker, archive, raw, mode], check=True)
            assert set(os.listdir(root)) == {raw.name, archive.name}

        for method in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED):
            with zipfile.ZipFile(archive, "w", method) as z:
                with z.open("nested/card.raw", "w", force_zip64=True) as out:
                    out.write(data)
            run("stored" if method == zipfile.ZIP_STORED else "indexed")
            run("cancel")
            damaged = bytearray(archive.read_bytes())
            damaged[damaged.rindex(b"PK\x01\x02") + 16] ^= 1
            archive.write_bytes(damaged)
            # A stale central-directory CRC must not block a usable card.
            run("read")
            central = damaged.rindex(b"PK\x01\x02")
            struct.pack_into("<I", damaged, central + 24, len(data) + 1)
            archive.write_bytes(damaged)
            run("reject")
        with zipfile.ZipFile(archive, "w") as z:
            z.writestr("a.raw", data[:512])
            z.writestr("b.iso", data[:512])
        run("reject")
        print("Stored and deflated ZIP card tests passed")


if __name__ == "__main__":
    main(sys.argv[1])
