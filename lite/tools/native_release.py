"""Build a qualified Lite port on its own runner. No upload or release credentials."""
import argparse
import hashlib
import os
from pathlib import Path
import platform
import re
import subprocess
import sys
import tarfile
import zipfile

GADGET = Path(__file__).resolve().parents[2]
HOSTS = {"linux-x64": ("Linux", "x86_64"), "macos-x64": ("Darwin", "x86_64"),
         "macos-arm64": ("Darwin", "arm64")}


def preflight(gadget, target, tag):
    if tag != "v" + (gadget / "VERSION").read_text().strip() or not re.fullmatch(r"v[0-9][0-9a-zA-Z.-]{0,31}", tag):
        raise ValueError("The release tag must match the locked Gadget version")
    common = ["Audio.c", "Posix.cpp", "Transfer.cpp", "Transfer.h", "ToolView.h", "DesktopSession.h", "DesktopSession.cpp", "DesktopTools.cpp"]
    specific = ["GtkView.cpp"] if target == "linux-x64" else ["MacView.mm"]
    required = ["src/platform/posix/ImportCrypto.cpp", *("lite/src/" + n for n in common + specific)]
    missing = [n for n in required if not (gadget / n).is_file()]
    if missing:
        raise ValueError(f"{target} is not ready in this Gadget revision. Missing " + ", ".join(missing))


def output(*cmd):
    return subprocess.check_output(cmd, text=True).strip()


def check_binary(exe, target, tag, members):
    if not exe.is_file() or not os.access(exe, os.X_OK) or exe.is_symlink():
        raise ValueError("Missing executable from the Lite installation")
    if target == "linux-x64":
        if "x86-64" not in output("file", "-b", exe) or "not found" in output("ldd", exe):
            raise ValueError("Expected Linux x64 with resolved libraries")
    else:
        subprocess.run(["lipo", exe, "-verify_arch", HOSTS[target][1]], check=True)
        for line in output("otool", "-L", exe).splitlines()[1:]:
            if not line.strip().startswith(("/usr/lib/", "/System/Library/", "@executable_path/", "@rpath/", "@loader_path/")):
                raise ValueError(f"Non-portable Mac library: {line}")
        subprocess.run(["codesign", "--verify", "--deep", "--strict", exe.parents[2]], check=True)
    identity = "public kiki_runtime"
    if members is not None:
        expected = (members / "hosts/gadget/lite/release-identity.txt").read_text(encoding="ascii").strip()
        if not re.fullmatch(r"[a-z0-9-]+ [a-z0-9_]+", expected) or expected.split()[0] == "public" or expected.split()[1] == "kiki_runtime":
            raise ValueError("Invalid edition identity")
        identity = expected
    if output(exe, "--release-identity") != tag[1:] + " " + identity:
        raise ValueError("Unexpected Lite version, edition or runtime")


def pack(root, target, tag, members, dest):
    app = "kiki-gadget-lite" + ("-private" if members is not None else "")
    mac = target.startswith("macos-")
    item = root / (app + ".app" if mac else app)
    if item.is_symlink() or set(root.iterdir()) != {item}:
        raise ValueError("Unexpected Lite installation contents")
    exe = item / "Contents/MacOS" / app if mac else item
    check_binary(exe, target, tag, members)
    dest.mkdir(parents=True, exist_ok=True)
    path = dest / (f"{app}-{target}" + (".zip" if mac else ".tar.gz"))
    if mac:
        with zipfile.ZipFile(path, "x", zipfile.ZIP_DEFLATED) as archive:
            for file in sorted(item.rglob("*")):
                if file.is_symlink():
                    raise ValueError(f"Unexpected link: {file}")
                if file.is_file():
                    archive.write(file, file.relative_to(root))
    else:
        with tarfile.open(path, "x:gz") as archive:
            archive.add(exe, arcname=app)
    return path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", choices=HOSTS)
    parser.add_argument("tag")
    parser.add_argument("--members", type=Path)
    args = parser.parse_args()
    private = args.members is not None
    if (platform.system(), platform.machine()) != HOSTS[args.target]:
        raise ValueError("Wrong host for the selected Lite build")
    preflight(GADGET, args.target, args.tag)
    home = GADGET.parent / "kiki"
    build = GADGET / "lite/build" / args.target
    install = build / "portable"
    options = ["-DKIKI_BUILD_RUN_NUMBER=", "-DKIKI_BUILD_ORIGIN=", "-DKIKI_DEFAULT_UPDATE_FEED=",
               "-DKIKI_RUNTIME_FEED=", "-DKIKI_LITE_PUBLIC_RELEASES=OFF"]
    if private:
        source = args.members.resolve() / "hosts/gadget"
        subprocess.run([sys.executable, "-B", args.members / "tools/build_members.py", "--step", "runtime"], check=True)
        sdk = args.members.resolve() / "build/members/sdk"
        options += ["-DKIKI_BUILD_LITE=ON", "-DKIKI_BUILD_DESKTOP=OFF"]
    else:
        source = GADGET / "lite"
        subprocess.run(["bash", home / "build.sh"], check=True)
        sdk = home / "build/sdk"
        sys.path.insert(0, str(home / "tools"))
        import runtime_revision
        options += ["-Dexpected_sdk_revision=" + runtime_revision.revision(home)]
    subprocess.run(["cmake", "-S", source, "-B", build, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
                    "-DBUILD_TESTING=ON", f"-DKIKI_HOST_BUILD_DIR={sdk}", *options], check=True)
    subprocess.run(["cmake", "--build", build, "--target", "kiki-gadget-lite", "lite_desktop_session_test", *(["lite_update_choice"] if private else []), "--parallel", "3"], check=True)
    subprocess.run(["ctest", "--test-dir", build, "--no-tests=error", "--output-on-failure"], check=True)
    subprocess.run(["cmake", "--install", build, "--component", "Lite", "--prefix", install], check=True)
    artifact = pack(install, args.target, args.tag, args.members, Path("native-output"))
    with artifact.open("rb") as file:
        sha = hashlib.file_digest(file, "sha256").hexdigest()
    with Path(os.environ["GITHUB_OUTPUT"]).open("a", encoding="utf-8") as log:
        print("sha256=" + sha, file=log)


if __name__ == "__main__":
    main()
