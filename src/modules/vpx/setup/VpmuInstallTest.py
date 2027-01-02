"""Check table ZIP installation and VPMU setup with synthetic files only."""
import _winapi
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path


def main(worker, archive):
    with tempfile.TemporaryDirectory(prefix="VPMU test ") as temp:
        root = Path(temp)
        with zipfile.ZipFile(archive) as bundle:
            tool = bundle.extract("vpxtool.exe", root)
        original = root / "Table.vpx"
        subprocess.run([tool, "new", original], check=True)
        table = original.read_bytes()
        package = root / "Tables.zip"
        folder = root / "Second version"
        installed = folder / "Table.vpx"

        def make_zip(path, files, method=zipfile.ZIP_STORED):
            with zipfile.ZipFile(path, "w", method) as out:
                for name, data in files.items():
                    out.writestr(name, data)

        # MSYS2 Python may spell paths with "/" while VPX uses native Windows paths.
        def native(value):
            return str(value).replace("/", "\\")

        def run(*args, ok=True):
            result = subprocess.run([worker, *map(native, args)], capture_output=True)
            assert result.returncode == (0 if ok else 1), (args, result.stderr)
            assert not list(root.rglob(".table-*")) and not list(root.rglob(".vpmu-*"))
            return result.stdout

        for files in ({"Bad.vpx": b"invalid"}, {"NUL.vpx": table},
                      {"../Bad.vpx": table}, {"Table.vpx": table, "Table.ini": b"x", "table.INI": b"y"}):
            make_zip(package, files)
            run("table", package, folder, ok=False)
            assert not folder.exists()
        make_zip(package, {"A/Table.vpx": table, "A/table.ini": b"settings", "A/Table.nix": b"nix",
                           "A/Game.B2SPro": b"glass", "A/Table.vbs": b"skip", "A/Other.ini": b"",
                           "A/plugin.dll": b"skip", "B/Table.directb2s": b"skip"}, zipfile.ZIP_DEFLATED)
        run("table", package, folder)
        assert {f.name: f.read_bytes() for f in folder.iterdir()} == {
            "Table.vpx": table, "Table.ini": b"settings", "Table.nix": b"nix", "Table.b2spro": b"glass"}
        run("table", package, folder, ok=False)
        assert installed.read_bytes() == original.read_bytes() == table
        make_zip(package, {"A.vpx": b"bad", "B.vpx": table, "A.ini": b"a", "A.directb2s": b"a"})
        run("table", package, root / "Multiple", "B.vpx")
        assert [p.name for p in (root / "Multiple").iterdir()] == ["B.vpx"]

        script = root / "test.vbs"
        code = ('Const cGameName = "display"\nFlexDMD.GameName = cGameName\n'
                'Public Property Let GameName(v) : R.GameName = v : End Property\n'
                'Const GameSet = "test_123"\nSet machine = CreateObject("VPMU.Controller")\n')
        script.write_text(code + "machine.GameName = GameSet", encoding="utf-8")
        assert run("script", script, "-").strip() == b"test_123"
        script.write_text(code + 'machine.GameName = GameSet\nmachine.GameName = "other"', encoding="utf-8")
        run("script", script, "-", ok=False)
        script.write_text(code + 'If option Then machine.GameName = "other"', encoding="utf-8")
        run("script", script, "-", ok=False)

        player = root / "VPX player.exe"
        assert run("player", player, installed) == native(f'"{player}" -play "{installed}"').encode()
        ini = root / "Preferences" / "VPinballX.ini"
        ini.parent.mkdir()
        ini.touch()
        assert run("player", player, installed) == native(
            f'"{player}" -PrefPath "{ini.parent}" -Ini "{ini}" -play "{installed}"').encode()

        source = root / "test_123.zip"
        shared = root / "Shared games"
        roms = shared / "roms"
        target = roms / source.name
        sidecar = installed.with_suffix(".ini")
        ini.write_text(f'[Plugin.VPMU]\nPinMAMEPath = "{native(shared)}"\n', encoding="utf-8")
        run("folder", installed, roms, player, ini, sidecar)
        builder = root / "VPMU.exe"
        shutil.copyfile(worker, builder)
        run("rom", package, roms, ok=False)
        run("rom", package, roms, builder, ok=False)
        assert not roms.exists()
        for files in ({}, {"notes.txt": b"text"}, {"game": b"file", "Table.vpx": table},
                      {"game": b"file", "../escape": b"bad"}):
            make_zip(source, files)
            run("rom", source, roms, ok=False)
        make_zip(source, {"game": b"data"}, zipfile.ZIP_DEFLATED)
        run("rom", source, roms, ok=False)
        make_zip(source, {"game": b"sample", "boot/zImage": b"kernel"})
        run("cancel", source, roms, ok=False)
        assert not (folder / "pinmame").exists()
        run("rom", source, roms)
        first = target.read_bytes()
        assert first == source.read_bytes()
        run("folder", installed, roms, player, ini, sidecar)
        other = root / "Other ROMs"
        other.mkdir()
        run("paths", f"{other};{roms}", roms)
        run("paths", f'relative; "{other}" ; "{roms}" ', roms)
        run("paths", f"{other};{root / 'Missing'}", other)
        make_zip(source, {"root/opt/game": b"second"})
        run("rom", source, roms, ok=False)
        assert target.read_bytes() == first
        assert not (folder / "pinmame").exists()

        # A table override resolves from VPX, and its roms folder may be a junction.
        base = root / "Override"
        base.mkdir()
        sidecar.write_text("[Plugin.VPMU]\nPinMAMEPath = Override\n", encoding="utf-8")
        junction = base / "roms"
        _winapi.CreateJunction(native(other), native(junction))
        run("folder", installed, junction, player, ini, sidecar)
        run("rom", package, junction, builder, ok=False)
        assert junction.is_dir() and not list(other.iterdir())
        run("rom", source, junction, builder)
        assert (other / source.name).read_bytes() == source.read_bytes()
        assert target.read_bytes() == first
        assert not (folder / "pinmame").exists()

        # VPMU itself uses a pre-existing pinmame/roms directory first.
        local = folder / "pinmame" / "roms"
        local.mkdir(parents=True)
        run("folder", installed, local, player, ini, sidecar)
        run("rom", source, local)
        assert (local / source.name).read_bytes() == source.read_bytes()
        print("VPMU installation tests passed")


if __name__ == "__main__":
    main(*sys.argv[1:])
