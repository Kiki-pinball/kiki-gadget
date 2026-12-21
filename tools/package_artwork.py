"""Build reproducible artwork packs and their compiled download contract."""
from __future__ import annotations

import argparse
import csv
import hashlib
import json
from pathlib import Path
import zipfile


def build_pack(kind: str, files: list[tuple[str, Path]], output: Path) -> dict:
    records = []
    fingerprint = hashlib.sha256(b"kiki-artwork-zip-stored-v1")
    for name, path in sorted(files):
        data = path.read_bytes()
        if kind == "dnd_topper":
            if not data.startswith(b"\xff\xd8\xff") or not data.endswith(b"\xff\xd9"):
                raise ValueError(f"Not a JPEG: {path}")
        elif not data.startswith(b"\x89PNG\r\n\x1a\n"):
            raise ValueError(f"Not a PNG: {path}")
        record = {"path": name, "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}
        records.append(record)
        fingerprint.update(json.dumps(record, sort_keys=True).encode("utf-8"))
    revision = fingerprint.hexdigest()
    name = f"kiki-artwork-{kind}-{revision[:16]}.zip"
    archive = output / name
    output.mkdir(parents=True, exist_ok=True)
    if not archive.exists():
        with zipfile.ZipFile(archive, "w", compression=zipfile.ZIP_STORED) as packed:
            for relative, path in sorted(files):
                info = zipfile.ZipInfo(relative, (2026, 1, 1, 0, 0, 0))
                info.compress_type = zipfile.ZIP_STORED
                info.external_attr = 0o100644 << 16
                packed.writestr(info, path.read_bytes())
    payload = archive.read_bytes()
    return {"id": kind, "filename": name, "revision": revision,
            "sha256": hashlib.sha256(payload).hexdigest(), "bytes": len(payload),
            "expanded_bytes": sum(item["bytes"] for item in records), "files": records}


def generate(root: Path, output: Path, header: Path) -> None:
    resources = root / "src/app/resources"
    achievements = resources / "achievement_library"
    files = [(path.relative_to(achievements).as_posix(), path)
             for path in achievements.rglob("*.png")]
    packs = [build_pack("achievements", files, output)]
    playfields = resources / "playfields"
    presentation = playfields / "DUNGEONS_AND_DRAGONS_LE/topper-presentation"
    files = [(path.relative_to(playfields).as_posix(), path)
             for path in (presentation / f"{pose}-original.jpg"
                          for pose in ("closed", "mimic", "treasure"))]
    packs.append(build_pack("dnd_topper", files, output))
    (output / "artwork-manifest.json").write_bytes(
        (json.dumps({"schema": 1, "packs": packs}, indent=2) + "\n").encode("utf-8"))
    pins = [public_pin(pack) for pack in packs]
    (output / "pack-index.json").write_bytes((json.dumps(pins, indent=2) + "\n").encode())
    write_header(pins, header)


def public_pin(pack: dict) -> dict:
    files = pack["files"]
    manifest = "".join(f"{item['path']}\t{item['bytes']}\n"
                       for item in sorted(files, key=lambda item: item["path"]))
    return {**{k: v for k, v in pack.items() if k != "files"},
            "count": len(files), "inventory": hashlib.sha256(manifest.encode()).hexdigest()}


def write_header(packs: list[dict], header: Path, fixtures: bool = False) -> None:
    lines = ["#pragma once", "#include <cstdint>", "namespace kiki::native::artwork {",
             "struct File { const wchar_t *path; std::uint64_t bytes; };",
             "struct Pack { const wchar_t *id; const wchar_t *filename; const char *revision; const char *sha256; std::uint64_t bytes; std::uint64_t expandedBytes; const File *files; unsigned count; const char *inventory = nullptr; };"]
    if fixtures:
        lines = ["#pragma once", "namespace kiki::native::artwork::fixtures {"]
    for pack in packs:
        if fixtures:
            lines.append(f'inline constexpr char {pack["id"]}Inventory[] = "{public_pin(pack)["inventory"]}";')
        if "files" not in pack:
            lines.append(f'inline constexpr Pack {pack["id"]} = {{L"{pack["id"]}", L"{pack["filename"]}", "{pack["revision"]}", "{pack["sha256"]}", {pack["bytes"]}ULL, {pack["expanded_bytes"]}ULL, nullptr, {pack["count"]}, "{pack["inventory"]}" }};')
            continue
        lines.append(f"inline constexpr File {pack['id']}Files[] = {{")
        for item in pack["files"]:
            lines.append(f'{{L"{item["path"]}", {item["bytes"]}ULL}},')
        lines.append("};")
        lines.append(f'inline constexpr Pack {pack["id"]} = {{L"{pack["id"]}", L"{pack["filename"]}", "{pack["revision"]}", "{pack["sha256"]}", {pack["bytes"]}ULL, {pack["expanded_bytes"]}ULL, {pack["id"]}Files, {len(pack["files"])} }};')
    lines.append("}")
    header.parent.mkdir(parents=True, exist_ok=True)
    data = ("\n".join(lines) + "\n").encode("utf-8")
    if not header.exists() or header.read_bytes() != data:
        header.write_bytes(data)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--root", type=Path)
    source.add_argument("--index", type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--header", type=Path, required=True)
    args = parser.parse_args()
    if args.index:
        write_header(json.loads(args.index.read_bytes()), args.header)
    elif args.output:
        generate(args.root, args.output, args.header)
    else:
        parser.error("--root requires --output")
