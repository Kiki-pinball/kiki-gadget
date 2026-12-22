"""Verify the current package and prepare signed-feed metadata. Update Gadget first."""
import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
import zipfile


HOST_ABI = 4
A32_DYNARMIC = "c46734c341471234e2f247e6153b27e6b2f4769b"


def verify_windows_runtime(source, records):
    """Check the same Windows release boundary for the feed and Lite bundle."""
    if (not isinstance(source, dict) or source.get("local_preview")
            or any(key in source for key in ("local_inventory_sha256", "local_changes_sha256", "local_changes"))):
        raise ValueError("local preview runtime cannot enter a release")
    if source.get("frontends") != "A32" or source.get("dynarmic_revision") != A32_DYNARMIC:
        raise ValueError("expected the approved A32-only runtime")
    libraries = {"kiki/" + name for name in ("kiki-plugin.dll", "kiki_runtime.dll", "libEGL.dll", "libGLESv2.dll")}
    if {name for name in records if name.lower().endswith(".dll")} != libraries:
        raise ValueError("unexpected Windows runtime library set")
    # A stale or relabelled mixed build still contains AArch64 guest ELFs.
    # Host strings for legacy CPU options are also present in A32 builds.
    for name in ("kiki/kiki_runtime.dll", "kiki/kiki-plugin.dll"):
        if re.search(rb"\x7fELF\x02\x01\x01.{11}\xb7\x00", records[name], re.S):
            raise ValueError("unexpected AArch64 guest image in " + name)


GADGET_VERSION = re.compile(
    r"([0-9]{1,8}(?:\.[0-9]{1,8}){1,3})(?:-((?:0|[1-9][0-9]*|[0-9]*[A-Za-z-][0-9A-Za-z-]*)"
    r"(?:\.(?:0|[1-9][0-9]*|[0-9]*[A-Za-z-][0-9A-Za-z-]*))*))?", re.ASCII)


def gadget_version_key(version):
    """Sort key in the Gadget's release order (ReleaseVersion.h): numeric core, then the pre-release."""
    match = GADGET_VERSION.fullmatch(version)
    if not match or len(version) > 32:
        raise ValueError("minimum Gadget version must be numeric, optionally with a -pre-release")
    core = tuple(map(int, match.group(1).split(".")))
    if max(core) > 65535:
        raise ValueError("Gadget version components must not exceed 65535")
    core += (0,) * (4 - len(core))
    if match.group(2) is None:
        return core, (1,)
    # Numeric identifiers sort before alphanumeric ones; a shorter list that matches so far is lower.
    return core, (0, tuple((0, int(part), "") if part.isdigit() else (1, 0, part)
                           for part in match.group(2).split(".")))


def prepare(package, destination, minimum):
    minimum_key = gadget_version_key(minimum)
    with zipfile.ZipFile(package) as archive:
        records = {}
        seen = set()
        for info in archive.infolist():
            path = PurePosixPath(info.filename)
            if path.is_absolute() or ".." in path.parts or "\\" in info.filename or ":" in info.filename:
                raise ValueError("unsafe package member")
            if not path.parts or path.parts[0] not in {"kiki", "docs"}:
                raise ValueError("unexpected package root")
            if info.is_dir():
                continue
            if info.filename.lower() in seen:
                raise ValueError("duplicate package member")
            seen.add(info.filename.lower())
            records[info.filename] = archive.read(info)
    manifest = {}
    for line in records["kiki/SHA256SUMS"].decode("utf-8").splitlines():
        digest, name = line.split("  ", 1)
        if not re.fullmatch(r"[0-9a-f]{64}", digest) or name in manifest:
            raise ValueError("invalid package manifest")
        if hashlib.sha256(records["kiki/" + name]).hexdigest() != digest:
            raise ValueError("package checksum mismatch: " + name)
        manifest[name] = digest
    for required in ("kiki-plugin.dll", "kiki_runtime.dll", "runtime-source.json", "libEGL.dll", "libGLESv2.dll", "licenses/FFMPEG-COPYING.LGPLv2.1.txt", "assets/kikicontroller.vbs"):
        if required not in manifest:
            raise ValueError("missing required manifest entry: " + required)
    for name in records:
        if name.startswith("kiki/") and name != "kiki/SHA256SUMS" and name[5:] not in manifest:
            raise ValueError("unverified package member: " + name)
    if seen.intersection({"kiki/kiki_machine_dispatcher.dll", "kiki/kiki_emulator.dll",
                          "kiki/libkiki_runtime_v9_kiki.dll", "kiki/kiki_recomp.dll", "kiki/machine-stack.json"}):
        raise ValueError("legacy runtime files cannot enter the direct runtime package")
    if "kiki/openh264.dll" in seen:
        raise ValueError("retired OpenH264 sidecar is not part of the current FFmpeg package")
    if "VPX_VERSION" not in manifest or records["kiki/VPX_VERSION"].strip() != b"10.9":
        raise ValueError("the signed plugin package must declare VPX_VERSION 10.9")
    source = json.loads(records["kiki/runtime-source.json"])
    verify_windows_runtime(source, records)
    if (source.get("channel") != "public" or records.get("kiki/KIKI_CHANNEL",b"").strip() != b"public" or
            source.get("systems") != ["spike2"] or not re.fullmatch(r"[0-9a-f]{64}",source.get("build_id",""))):
        raise ValueError("wrong package channel or system identity")
    if (source.get("runtime_abi") != HOST_ABI or not re.fullmatch(r"[0-9a-f]{40}", source.get("kiki_revision", "")) or
            not re.fullmatch(r"[0-9a-f]{64}", source.get("header_sha256", ""))):
        raise ValueError("invalid runtime-source.json provenance")
    if source.get("files") != {"kiki_runtime.dll": manifest["kiki_runtime.dll"]}:
        raise ValueError("runtime-source.json hash mismatch")
    debug_hash = source.get("unstripped_sha256", "")
    if not re.fullmatch(r"[0-9a-f]{64}", debug_hash) or debug_hash == manifest["kiki_runtime.dll"]:
        raise ValueError("Expected the stripped emulator and a distinct Debug hash")
    # Older Full clients copy the outgoing mixed DLL before replacing it.
    # A higher build number alone does not advance the client version check.
    if minimum_key <= gadget_version_key("0.293"):
        raise ValueError("Select a Gadget version newer than 0.293 without automatic runtime snapshots")
    # Full and Lite require both roots after extraction. An empty directory
    # entry does not guarantee a documentation tree on the client.
    if not any(name.startswith("docs/") and data for name, data in records.items()):
        raise ValueError("The VPX support package needs documentation under docs/")
    destination = Path(destination)
    destination.mkdir(parents=True, exist_ok=True)
    metadata = {
        "channel": "public", "systems": ["spike2"],
        "minimum_gadget_version": minimum,
        "vpx_package_files": [{"name": name, "sha256": digest} for name, digest in sorted(manifest.items()) if name != "plugin.cfg"],
    }
    metadata_path = destination / "package-metadata.json"
    if metadata_path.exists():
        raise FileExistsError("choose a new output directory; existing prepared artifacts are preserved")
    metadata_path.write_text(json.dumps(metadata, indent=2) + "\n", encoding="utf-8", newline="\n")
    return Path(package), metadata_path


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--package", required=True, type=Path)
    parser.add_argument("--output-directory", required=True, type=Path)
    parser.add_argument("--minimum-gadget-version", required=True)
    args = parser.parse_args()
    for artifact in prepare(args.package, args.output_directory, args.minimum_gadget_version):
        print(artifact)
