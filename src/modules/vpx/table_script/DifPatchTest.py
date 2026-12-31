"""Exercise the Windows patch worker with the shipped vpxtool and no game assets."""
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path


def main(worker, archive):
    with tempfile.TemporaryDirectory(prefix="DIF test ") as temp:
        root = Path(temp)
        with zipfile.ZipFile(archive) as bundle:
            tool = bundle.extract("vpxtool.exe", root)
        source = root / "Test & original.vpx"
        patch = root / "Update.DIF"
        target = root / "Test (patched).vpx"
        subprocess.run([tool, "new", source], check=True)
        table = source.read_bytes()
        # JojoDiff EQL, four-byte big-endian length. Discard a trailing sector.
        source.write_bytes(table + bytes(512))
        patch.write_bytes(b"\xa7\xa3\xfe" + len(table).to_bytes(4, "big"))

        def run(mode="apply"):
            result = subprocess.run([worker, tool, source, patch, target, mode])
            assert source.read_bytes() == table + bytes(512)
            assert not list(root.glob(".kiki-dif-*"))
            return result.returncode

        assert run("cancel") == 1 and not target.exists()
        assert run() == 0 and target.read_bytes() == table
        shared = root / (root.name + ".ini")
        shared.write_bytes(b"[Player]\r\nWidth = 1234\r\n[Plugin.VPMU]\r\nEnable = 0\r\n")
        original = shared.read_bytes()
        subprocess.run([worker, tool, target, shared, target, "enable"], check=True)
        assert shared.read_bytes() == original
        assert target.with_suffix(".ini").read_bytes() == original.replace(b"Enable = 0", b"Enable = 1")
        target.write_bytes(b"existing")
        assert run() == 1 and target.read_bytes() == b"existing"
        target.unlink()
        patch.write_bytes(b"invalid")
        assert run() == 1 and not target.exists()
        patch.write_bytes(b"")
        assert run() == 1 and not target.exists()


if __name__ == "__main__":
    main(*sys.argv[1:])
