"""Sign and verify public feeds with a disposable key pair. Proves a built publisher works.

    python -B tools/publisher/smoke_test.py KikiUpdatePublisher.exe [SCRATCH_PARENT]

The keys live in a new folder under SCRATCH_PARENT (default: the system temp
folder) and are deleted on exit. Nothing here uses or reads a release key.
"""
import base64
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
from zipfile import ZipFile

CHANNEL = "public"
URL = "https://github.com/Kiki-pinball/kiki/releases/download/v0.0.1/"


def run(*command):
    return subprocess.run([str(part) for part in command], capture_output=True, text=True)


def require(result, message):
    if result.returncode != 0:
        raise SystemExit(f"{message}: {result.stderr.strip() or result.stdout.strip()}")


def main(publisher, parent=None):
    with tempfile.TemporaryDirectory(prefix="kiki-publisher-smoke-", dir=parent) as temp:
        work = Path(temp)
        require(run(publisher, "keygen", work / "public.bcrypt", work / "private.bcrypt"), "keygen failed")
        require(run(publisher, "keygen", work / "other.bcrypt", work / "other-private.bcrypt"), "keygen failed")
        app = work / "kiki-gadget.exe"
        app.write_bytes(b"MZ disposable payload")
        package = work / "kiki-vpx-plugin-windows-mingw-x64.zip"
        with ZipFile(package, "w") as archive:
            archive.writestr("kiki/SHA256SUMS", "")
        metadata = work / "metadata.json"
        metadata.write_text(json.dumps({
            "minimum_gadget_version": "0.1", "channel": CHANNEL, "systems": ["spike2"],
            "vpx_package_files": [{"name": "kiki-plugin.dll", "sha256": hashlib.sha256(b"x").hexdigest()}]}))
        for accepted in ([], [hashlib.sha256(b"earlier").hexdigest()]):
            feed = work / f"feed-{len(accepted)}.json"
            require(run(publisher, "app", "--private", work / "private.bcrypt", "--version", "0.0.1",
                        "--revision", "0" * 40, "--payload", app, "--url", URL + app.name,
                        "--machine-package", package, "--machine-package-url", URL + package.name,
                        "--package-metadata", metadata, "--summary", "Smoke test.",
                        *[arg for value in accepted for arg in ("--accept", value)], "--out", feed),
                    f"signing with {len(accepted)} accepted hash(es) failed")
            require(run(publisher, "verify", work / "public.bcrypt", feed), "verification failed")
            payload = json.loads(base64.b64decode(json.loads(feed.read_text())["payload_base64"]))
            if payload["components"][0]["files"][0]["from_sha256"] != accepted:
                raise SystemExit("The signed feed carries other accepted hashes")
            if run(publisher, "verify", work / "other.bcrypt", feed).returncode == 0:
                raise SystemExit("A feed verified with another key")
        sign = (publisher, "app", "--private", work / "private.bcrypt", "--revision", "0" * 40,
                "--payload", app, "--url", URL + app.name, "--machine-package", package,
                "--machine-package-url", URL + package.name, "--package-metadata", metadata,
                "--summary", "Smoke test.")
        feed = work / "feed-pre-release.json"
        require(run(*sign, "--version", "1.0.0-alpha1", "--out", feed), "signing a pre-release failed")
        require(run(publisher, "verify", work / "public.bcrypt", feed), "pre-release verification failed")
        payload = json.loads(base64.b64decode(json.loads(feed.read_text())["payload_base64"]))
        if payload["release_version"] != "1.0.0-alpha1":
            raise SystemExit("The signed feed carries another release version")
        for version in ("1.0.0+build", "1.0.0-01", "1.0.0-", "v1.0.0", "1.0.0-" + "a" * 27):
            if run(*sign, "--version", version, "--out", work / "rejected.json").returncode == 0:
                raise SystemExit(f"The publisher signed the invalid version {version}")
        metadata.write_text(json.dumps(dict(json.loads(metadata.read_text()), minimum_gadget_version="1.0.0-alpha1")))
        require(run(*sign, "--version", "1.0.0-alpha2", "--out", work / "feed-minimum.json"),
                "signing with a pre-release minimum failed")
        for minimum in ("1.0.0+build", "1.0.0-" + "a" * 27):
            metadata.write_text(json.dumps(dict(json.loads(metadata.read_text()), minimum_gadget_version=minimum)))
            if run(*sign, "--version", "1.0.0-alpha2", "--out", work / "rejected.json").returncode == 0:
                raise SystemExit(f"The publisher signed the invalid minimum Gadget version {minimum}")
    print("Publisher signed and verified feeds with 0 and 1 accepted hash and a pre-release; "
          "another key and invalid versions were rejected")


if __name__ == "__main__":
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    # Absolute: Windows resolves a relative program path against PATH, not the working directory.
    main(Path(sys.argv[1]).resolve(), sys.argv[2] if len(sys.argv) == 3 else None)
