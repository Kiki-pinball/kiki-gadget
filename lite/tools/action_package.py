"""Select one Release package from the build of an explicit reviewed plugin revision. CI only.

    python -B lite/tools/action_package.py PLATFORM PLUGIN_REVISION KIKI_REVISION

The plugin does not pin Kiki. KIKI_REVISION is the runtime revision of the
approved engine commit, taken from the release checkout or another edition's lock
(python -B tools/runtime_revision.py in kiki prints it: the newest commit that
changed a runtime input, which the SDK and the runtime's identity name), and the
package must have been built from it.
"""
import hashlib
import io
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tarfile
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from prepare_update_packages import verify_windows_runtime

REPO = "Kiki-pinball/kiki-vpx-plugin"
PLATFORMS = {"windows-mingw-x64": ".zip", "linux-x64": ".tar.gz"}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def api(path, *, raw=False):
    data = subprocess.check_output(["gh", "api", f"repos/{REPO}/{path}"])
    return data if raw else json.loads(data)


def choose(run, platform, artifacts, jobs=()):
    sha = run["head_sha"]
    # A Windows-only failure must not hide a successful Linux build.
    # Bind the successful job to this exact completed run and attempt.
    linux_ok = platform == "linux-x64" and run["conclusion"] == "failure" and any(
        job["name"] == platform and job["conclusion"] == "success"
        and job["run_id"] == run["id"] and job["head_sha"] == sha
        and job["run_attempt"] == run["run_attempt"] for job in jobs)
    require((run["conclusion"] == "success" or linux_ok) and run["head_branch"] == "main"
            and run["event"] in ("push", "workflow_dispatch")
            and run["head_repository"]["full_name"] == REPO, "No clean plugin build on main")
    pattern = rf"kiki-vpx-plugin-{platform}-\d+\.\d+\.\d+-\d+-([a-f0-9]{{7,40}})"
    found = []
    for item in artifacts:
        name = item["name"].removesuffix(PLATFORMS[platform])
        match = re.fullmatch(pattern, name)
        if match and sha.startswith(match[1]) and not item["expired"]:
            found.append(item)
    require(len(found) == 1, "Expected one live, revision-matched Release package")
    return found[0]


def contents(data, windows):
    result = {}
    def add(name, size, reader):
        name = name.removeprefix("./")
        require(name.startswith(("kiki/", "docs/")) and "\\" not in name
                and not set(name.split("/")) & {"", ".", "..", "debug"}
                and name not in result and size <= 268435456, "Unexpected package member")
        result[name] = reader()
    if windows:
        with zipfile.ZipFile(io.BytesIO(data)) as archive:
            for f in archive.infolist():
                if not f.is_dir():
                    add(f.filename, f.file_size, lambda: archive.read(f))
    else:
        with tarfile.open(fileobj=io.BytesIO(data), mode="r:gz") as archive:
            for f in archive:
                if not f.isdir():
                    require(f.isfile(), "Unexpected link in plugin package")
                    add(f.name, f.size, lambda: archive.extractfile(f).read())
    return result


def verify(data, platform, pin, sha):
    windows = platform == "windows-mingw-x64"
    files = contents(data, windows)
    source = files["docs/KIKI-SOURCE.txt"].decode().splitlines()
    require(f"commit={pin}" in source and
            "repository=https://github.com/Kiki-pinball/kiki.git" in source, "Wrong emulator pin")
    manifest = {}
    for line in files.pop("kiki/SHA256SUMS").decode().splitlines():
        digest, path = line.split("  ", 1)
        require(path not in manifest, "Duplicate manifest entry")
        manifest[path] = digest
    actual = {k[5:]: hashlib.sha256(v).hexdigest() for k, v in files.items() if k.startswith("kiki/")}
    require(actual == manifest and files["kiki/VPX_VERSION"].strip() == b"10.9", "Incorrect package inventory")
    meta = json.loads(files["kiki/runtime-source.json"])
    require(not meta.get("local_preview") and meta["sources"] == {"kiki": pin} and meta["plugin_revision"] == sha
            and meta["channel"] == "public" and meta["systems"] == ["spike2"]
            and meta["kiki_revision"] == pin and meta["runtime_abi"] == 3 and meta["frontends"] == "A32"
            and files["kiki/KIKI_CHANNEL"].strip() == b"public"
            and re.fullmatch("[0-9a-f]{64}", meta["build_id"]), "Unexpected runtime composition")
    if not windows:
        require({"kiki-plugin.so", "kiki_runtime.so", "plugin.cfg", "assets/kikicontroller.vbs"}
                <= manifest.keys(), "Missing Linux pair or installation files")
        for name in ("kiki-plugin.so", "kiki_runtime.so"):
            binary = files["kiki/" + name]
            require(binary.startswith(b"\x7fELF\x02\x01") and binary[18:20] == b"\x3e\x00",
                    "Expected a Linux x64 shared object")
        return
    verify_windows_runtime(meta, files)
    runtime = "kiki_runtime.dll"
    require(meta["kiki_revision"] == pin and meta["runtime_abi"] == 3
            and meta["files"] == {runtime: manifest[runtime]}
            and re.fullmatch("[0-9a-f]{64}", meta["unstripped_sha256"])
            and meta["unstripped_sha256"] != manifest[runtime], "Expected a stripped Release pair")
    for name, component, revision in [(runtime, "kiki", pin), ("kiki-plugin.dll", "kiki-vpx-plugin", sha)]:
        blob = files["kiki/" + name]
        identity = f"schema=1\ncomponent={component}\nrevision={revision}\ndirty=no\n".encode()
        require((identity in blob or identity.replace(b"\n", b"\r\n") in blob) and
                b"api_header_sha256=" + meta["header_sha256"].encode() in blob, "Wrong binary revision")


def main(platform, sha, pin=None):
    require(platform in PLATFORMS and re.fullmatch("[0-9a-f]{40}", sha)
            and re.fullmatch("[0-9a-f]{40}", pin or ""),
            "Pass the platform, the full reviewed plugin revision and the approved Kiki revision")
    try:
        require(api(f"commits/{sha}")["sha"] == sha, "Unknown plugin revision")
    except subprocess.CalledProcessError:
        raise SystemExit("Cannot read kiki-vpx-plugin. Grant Contents and Actions read access to the plugin App "
                         "or set a scoped KIKI_PLUGIN_READ_TOKEN for private Linux builds.") from None
    status = "completed" if platform == "linux-x64" else "success"
    runs = api(f"actions/workflows/build.yml/runs?branch=main&status={status}&head_sha={sha}")["workflow_runs"]
    require(runs and all(run["head_sha"] == sha for run in runs),
            "No completed main build of the reviewed plugin revision")
    # Plugin CI builds each plugin commit against the head of kiki main, so runs of
    # the same plugin commit can carry different engines. Take the newest run whose
    # package verifies against both the plugin and the approved Kiki revision.
    problems = []
    for run in runs:
        try:
            jobs = api(f"actions/runs/{run['id']}/jobs")["jobs"] if run["conclusion"] == "failure" else ()
            artifact = choose(run, platform, api(f"actions/runs/{run['id']}/artifacts")["artifacts"], jobs)
            # The plugin uploads its package with archive: false, so GitHub serves the
            # package itself and the artifact digest covers exactly those bytes.
            data = api(f"actions/artifacts/{artifact['id']}/zip", raw=True)
            digest = hashlib.sha256(data).hexdigest()
            require(artifact["digest"] == "sha256:" + digest, "GitHub artifact digest mismatch")
            verify(data, platform, pin, sha)
            break
        except (ValueError, KeyError, OSError, EOFError, subprocess.CalledProcessError,
                zipfile.BadZipFile, tarfile.TarError) as error:
            # An expired, unreadable or foreign artifact must not hide an older approved run.
            problems.append(f"run {run.get('id')}: {type(error).__name__}: {error}")
    else:
        raise ValueError("No build of plugin " + sha + " verifies against Kiki " + pin + ": " + "; ".join(problems))
    folder = Path("build/inputs")
    folder.mkdir(parents=True, exist_ok=True)
    path = folder / ("plugin" + PLATFORMS[platform])
    path.write_bytes(data)
    print(f"Verified plugin {sha}, emulator {pin}, run {run['id']}, artifact {artifact['id']}, SHA256 {digest}")
    with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as out:
        print(f"path={path.absolute().as_posix()}\nsha256={digest}", file=out)


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2], sys.argv[3])
