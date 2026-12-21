#!/usr/bin/env python3
"""Package the original Kiki offline avatars as Windows resources.

Each row maps a name to its resource ID and SHA-256 digest. Optional Stern
images stay in the player's data directory and never enter this build step.
"""

from __future__ import annotations

import argparse
import hashlib
import re
from pathlib import Path


CATALOG_RESOURCE_ID = 6000
FIRST_IMAGE_RESOURCE_ID = 20000
SAFE_NAME = re.compile(r"^[A-Za-z0-9_-]{1,64}$")
PNG_MAGIC = b"\x89PNG\r\n\x1a\n"


def windows_resource_path(path: Path) -> str:
    return path.resolve().as_posix().replace('"', '""')


def generate_resources(source: Path, resource_file: Path,
                       embedded_catalog: Path) -> int:
    source = source.resolve()
    if not source.is_dir():
        raise ValueError(f"Insider avatar gallery is missing: {source}")

    rows: list[tuple[str, Path, str]] = []
    for image_path in sorted(source.glob("*.png"),
                             key=lambda p: p.stem.lower()):
        name = image_path.stem
        if not name.startswith("Kiki-") or not SAFE_NAME.fullmatch(name):
            raise ValueError(f"Expected a Kiki default avatar: {image_path.name}")
        data = image_path.read_bytes()
        if not data.startswith(PNG_MAGIC):
            raise ValueError(f"Insider avatar is not a PNG: {image_path.name}")
        rows.append((name, image_path, hashlib.sha256(data).hexdigest()))
    if not rows:
        raise ValueError("Insider avatar gallery is empty")

    resource_file.parent.mkdir(parents=True, exist_ok=True)
    embedded_catalog.parent.mkdir(parents=True, exist_ok=True)
    with embedded_catalog.open("w", encoding="utf-8", newline="\n") as output:
        output.write("name\tresource\tsha256\n")
        for index, (name, _, digest) in enumerate(rows):
            output.write(f"{name}\t{FIRST_IMAGE_RESOURCE_ID + index}\t{digest}\n")

    lines = [
        f'{CATALOG_RESOURCE_ID} RCDATA "{windows_resource_path(embedded_catalog)}"'
    ]
    for index, (_, image_path, _) in enumerate(rows):
        resource_id = FIRST_IMAGE_RESOURCE_ID + index
        lines.append(
            f'{resource_id} RCDATA "{windows_resource_path(image_path)}"')
    resource_file.write_text("\n".join(lines) + "\n", encoding="utf-8",
                             newline="\n")
    return len(rows)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--resource-file", type=Path, required=True)
    parser.add_argument("--embedded-catalog", type=Path, required=True)
    args = parser.parse_args()
    try:
        count = generate_resources(args.source, args.resource_file,
                                   args.embedded_catalog)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(f"Embedded {count} Insider avatars")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
