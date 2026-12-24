"""Cache verified Stern manuals and reproduce the optional Kiki playfield PNGs."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import sys
import tempfile
import urllib.request
import zlib


def data_root():
    if os.name == "nt":
        return Path(os.environ["LOCALAPPDATA"]) / "Kiki/KikiData"
    return Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local/share") / "Kiki/KikiData"


def verify(data, expected, name, *, legacy=()):
    actual = hashlib.sha256(data).hexdigest()
    if actual != expected and actual not in legacy:
        raise ValueError(f"{name}: expected SHA-256 {expected}, got {actual}")
    return data


def publish(path, data):
    # Never replace another download, an existing manual or a user edit.
    path.parent.mkdir(parents=True, exist_ok=True)
    temp = tempfile.NamedTemporaryFile(dir=path.parent, delete=False)
    staging = Path(temp.name)
    try:
        with temp:
            temp.write(data)
        try:
            if os.name == "nt":
                staging.rename(path)  # Windows rename fails if the target exists.
            else:
                os.link(staging, path)
        except FileExistsError:
            if path.read_bytes() != data:
                raise
    finally:
        staging.unlink(missing_ok=True)


def manual(source, root, offline):
    url = source["manual_url"]
    if not re.fullmatch(r"https://wp\.sternpinball\.com/wp-content/uploads/\d{4}/\d{2}/[\w.-]+\.pdf", url):
        raise ValueError("Unexpected manual URL")
    path = root / "manuals" / url.rsplit("/", 1)[1]
    size = source["manual_bytes"]
    digest = source["manual_sha256"]
    if not re.fullmatch("[0-9a-f]{64}", digest):
        raise ValueError("Invalid manual digest")
    # A newer owner's manual can have the same filename as the PDF used to
    # calibrate the playfield. Never apply byte offsets to a different edition.
    alternate = path.parent / "verified" / digest / path.name
    for candidate in (path, alternate):
        if candidate.is_file() and candidate.stat().st_size == size:
            data = candidate.read_bytes()
            if hashlib.sha256(data).hexdigest() == digest:
                return data
    if path.exists():
        path = alternate
    if path.exists():
        raise ValueError(f"{path}: conflicting cached manual preserved")
    if offline:
        raise FileNotFoundError(path)
    request = urllib.request.Request(url, headers={"User-Agent": "Kiki-Gadget/1.0"})
    with urllib.request.urlopen(request, timeout=45) as response:
        data = response.read(size + 1)
    if len(data) != size:
        raise ValueError(f"{path}: unexpected manual size")
    verify(data, digest, path)
    publish(path, data)
    return data


def windows_jpeg(data, width, height):
    """Decode one verified JPEG in memory using the Windows GDI+ codec."""
    import ctypes as c

    class StartupInput(c.Structure):
        _fields_ = [("version", c.c_uint), ("callback", c.c_void_p),
                    ("no_thread", c.c_int), ("no_codecs", c.c_int)]

    class BitmapData(c.Structure):
        _fields_ = [("width", c.c_uint), ("height", c.c_uint), ("stride", c.c_int),
                    ("format", c.c_int), ("pixels", c.c_void_p), ("reserved", c.c_size_t)]

    def check(status):
        if status:
            raise ValueError(f"Windows JPEG decoder error {status}")

    gdip = c.WinDLL("gdiplus")
    shell = c.WinDLL("shlwapi")
    shell.SHCreateMemStream.restype = c.c_void_p
    shell.SHCreateMemStream.argtypes = (c.c_char_p, c.c_uint)
    stream = c.c_void_p(shell.SHCreateMemStream(data, len(data)))
    if not stream:
        raise MemoryError()
    token, image = c.c_size_t(), c.c_void_p()
    try:
        check(gdip.GdiplusStartup(c.byref(token), c.byref(StartupInput(1, None, 0, 1)), None))
        check(gdip.GdipCreateBitmapFromStream(stream, c.byref(image)))
        bitmap = BitmapData()
        # ImageLockModeRead, PixelFormat24bppRGB. Rows are stored in BGR order.
        check(gdip.GdipBitmapLockBits(image, None, 1, 0x21808, c.byref(bitmap)))
        try:
            if (bitmap.width, bitmap.height) != (width, height):
                raise ValueError("Unexpected JPEG dimensions")
            bgr = b"".join(c.string_at(bitmap.pixels + y * bitmap.stride, width * 3)
                           for y in range(height))
            return bgr[2::3], bgr[1::3], bgr[::3]
        finally:
            gdip.GdipBitmapUnlockBits(image, c.byref(bitmap))
    finally:
        if image:
            gdip.GdipDisposeImage(image)
        if token:
            gdip.GdiplusShutdown(token)
        # IUnknown::Release on the IStream, after disposing the image it backs.
        vtable = c.cast(stream, c.POINTER(c.POINTER(c.c_void_p)))[0]
        c.WINFUNCTYPE(c.c_ulong, c.c_void_p)(vtable[2])(stream)


def portable_jpeg(data, width, height):
    # Only the standalone non-Windows CLI needs an external JPEG decoder.
    import io
    from PIL import Image

    with Image.open(io.BytesIO(data), formats=["JPEG"]) as image:
        if image.size != (width, height):
            raise ValueError("Unexpected JPEG dimensions")
        return tuple(channel.tobytes() for channel in image.convert("RGB").split())


def luminance(red, green, blue):
    return bytes((299 * r + 587 * g + 114 * b + 500) // 1000
                 for r, g, b in zip(red, green, blue))


def stream(data, location):
    offset, length = location
    if offset < 0 or length <= 0 or offset + length > len(data):
        raise ValueError("Invalid manual image range")
    return data[offset:offset + length]


def decode(data, size, channels):
    width, height = size
    if data.startswith(b"\xff\xd8"):
        jpeg = windows_jpeg if os.name == "nt" else portable_jpeg
        return luminance(*jpeg(data, width, height))
    expected = width * height * channels
    decoder = zlib.decompressobj()
    pixels = decoder.decompress(data, expected + 1)
    if len(pixels) != expected or not decoder.eof or decoder.unused_data:
        raise ValueError("Unexpected manual image size")
    if channels == 3:
        return luminance(pixels[::3], pixels[1::3], pixels[2::3])
    return pixels


def resize(pixels, size, target, *, mask=False):
    """Bilinear scaling. Masks align at pixel centers, sheets at their origin."""
    def transpose_rows(src, width, height, new_width):
        if width == new_width:
            return b"".join(src[x::width] for x in range(width))
        rows = range(0, width * height, width)
        result = bytearray()
        denominator = 2 * new_width
        for x in range(new_width):
            position = 2 * x * width + (width - new_width if mask else 0)
            left, weight = divmod(max(0, position), denominator)
            right = min(left + 1, width - 1)
            result.extend((src[y + left] * (denominator - weight) +
                           src[y + right] * weight + new_width) // denominator for y in rows)
        return bytes(result)

    if size == target:
        return pixels
    width, height = size
    new_width, new_height = target
    columns = transpose_rows(pixels, width, height, new_width)
    return transpose_rows(columns, height, new_width, new_height)


def png(pixels, width, height):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    header = struct.pack(">IIBBBBB", width, height, 8, 0, 0, 0, 0)
    rows = b"".join(b"\0" + pixels[i:i + width] for i in range(0, len(pixels), width))
    # Stored DEFLATE blocks keep the pinned PNG hash independent of zlib versions.
    payload = bytearray(b"\x78\x01")
    for i in range(0, len(rows), 65535):
        block = rows[i:i + 65535]
        payload.extend(struct.pack("<BHH", i + len(block) == len(rows), len(block), 65535 - len(block)))
        payload.extend(block)
    payload.extend(struct.pack(">I", zlib.adler32(rows)))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) +
            chunk(b"IDAT", bytes(payload)) + chunk(b"IEND", b""))


def render(data, spec):
    # Offsets refer only to the exact manual checked by manual(). The recipes
    # select the raster, grayscale palette and optional transparency mask.
    size = spec["input"]
    pixels = decode(stream(data, spec["pixels"]), size,
                    1 if "palette" in spec or spec.get("grayscale") else 3)
    if "palette" in spec:
        palette = stream(data, spec["palette"])
        if len(palette) % 3 or max(pixels) >= len(palette) // 3:
            raise ValueError("Invalid image palette")
        pixels = pixels.translate(palette[::3].ljust(256, b"\0"))
    if "alpha" in spec:
        mask_size = spec["mask_size"]
        alpha = decode(stream(data, spec["alpha"]), mask_size, 1)
        alpha = resize(alpha, mask_size, size, mask=True)
        pixels = bytes(255 - ((255 - v) * a + 127) // 255 for v, a in zip(pixels, alpha))
    if spec.get("rotation") == -90:
        pixels = b"".join(pixels[x::size[0]] for x in reversed(range(size[0])))
        size = size[::-1]
    elif spec.get("rotation") == 90:
        pixels = b"".join(pixels[x::size[0]][::-1] for x in range(size[0]))
        size = size[::-1]
    sheet = spec.get("sheet", size)
    pixels = resize(pixels, size, sheet)
    left, top = spec.get("left", 0), spec.get("top", 0)
    width, height = spec["width"], spec["height"]
    if spec.get("pad"):
        # Place the cropped diagram on the same canvas as the firmware service
        # image. Preserve normalized positions even when its margins differ.
        x0, y0 = max(0, left), max(0, top)
        x1, y1 = min(sheet[0], left + width), min(sheet[1], top + height)
        if x0 >= x1 or y0 >= y1 or width * height > 8 * 1024 * 1024:
            raise ValueError("Invalid drawing viewport")
        canvas = bytearray(b"\xff" * (width * height))
        for y in range(y0, y1):
            start = (y - top) * width + (x0 - left)
            offset = y * sheet[0] + x0
            canvas[start:start + x1 - x0] = pixels[offset:offset + x1 - x0]
        return png(bytes(canvas), width, height)
    if left < 0 or top < 0 or left + width > sheet[0] or top + height > sheet[1]:
        raise ValueError("Drawing crop outside sheet")
    start = top * sheet[0] + left
    cropped = b"".join(pixels[i:i + width] for i in range(start, start + height * sheet[0], sheet[0]))
    return png(cropped, width, height)


def prepare(source, root, offline=False):
    model = source["game_id"]
    if not re.fullmatch("[A-Z0-9_]+", model):
        raise ValueError("Invalid model")
    data = None
    pending = {}
    for name, spec in source["drawings"].items():
        if name not in ("playfield.png", "upper.png"):
            raise ValueError("Invalid drawing name")
        path = root / "playfield-diagrams" / model / "artwork" / name
        digest = spec["sha256"]
        if not re.fullmatch("[0-9a-f]{64}", digest):
            raise ValueError("Invalid drawing digest")
        alternate = path.parent / "verified" / (digest + ".png")
        accepted = (digest, *spec.get("legacy_sha256", ()))
        if any(p.is_file() and p.stat().st_size <= 8 * 1024 * 1024 and
               hashlib.sha256(p.read_bytes()).hexdigest() in accepted for p in (path, alternate)):
            continue
        # Preserve the conflicting drawing and recover alongside it.
        if path.exists():
            path = alternate
        if path.exists():
            raise ValueError(f"{path}: conflicting cached drawing preserved")
        if data is None:
            data = manual(source, root, offline)
        pending[path] = verify(render(data, spec), spec["sha256"], path)
    for path, png in pending.items():
        publish(path, png)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--game", action="append", help="exact model ID, repeatable")
    group.add_argument("--all", action="store_true")
    parser.add_argument("--offline", action="store_true", help="only use cached manuals")
    parser.add_argument("--data-root", type=Path, default=data_root())
    args = parser.parse_args()
    defaults = Path(__file__).resolve().parents[1] / "src/app/resources/playfield_defaults"
    sources = {p.parent.name: p for p in defaults.glob("*/source.json")}
    games = args.game or sorted(sources)
    for game in games:
        if game not in sources:
            parser.error(f"Unknown model {game}")
    failed = False
    for game in games:
        try:
            prepare(json.loads(sources[game].read_text(encoding="utf-8")), args.data_root, args.offline)
            print(f"{game}: verified", flush=True)
        except Exception as exc:
            print(f"{game}: {exc}", file=sys.stderr)
            failed = True
    return int(failed)


if __name__ == "__main__":
    # Windows passes one trusted resource, never a URL from the web view.
    if sys.argv[1:2] == ["--embedded"]:
        try:
            os.environ["PATH"] = str(Path(os.environ["SystemRoot"]) / "System32")
            prepare(json.loads(sys.argv[2]), Path(sys.argv[3]))
        except ImportError:
            sys.exit(10)
        except FileNotFoundError:
            sys.exit(11)
        except (ValueError, zlib.error):
            sys.exit(12)
    else:
        sys.exit(main())
