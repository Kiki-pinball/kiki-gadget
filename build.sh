#!/usr/bin/env bash
# Build Full and Lite against one staged Kiki SDK.
#   bash build.sh --local --sdk PATH   preview from this checkout as it is; never promoted
#   bash build.sh --sdk PATH           candidate; PROJECT_HOME names the approved kiki runtime revision
#                                      (python -B kiki/tools/runtime_revision.py --repo kiki)
set -eo pipefail
cd "$(dirname "$0")"
usage() { echo "Usage: bash build.sh [--local [--github-rehearsal|--public-preview]] --sdk PATH" >&2; exit 2; }
local_preview=0
rehearsal=OFF
public_preview=OFF
sdk=""
while [[ $# -gt 0 ]]; do
  case "$1" in
    --local) [[ "$local_preview" == 0 ]] || usage; local_preview=1 ;;
    --github-rehearsal) rehearsal=ON ;;
    --public-preview) public_preview=ON ;;
    --sdk) [[ -z "$sdk" && -n "${2:-}" ]] || usage; sdk=$2; shift ;;
    *) usage ;;
  esac
  shift
done
[[ -n "$sdk" ]] || usage
[[ "$rehearsal" == OFF || "$public_preview" == OFF ]] || usage
[[ "$rehearsal$public_preview" == OFFOFF || "$local_preview" == 1 ]] || usage
if [[ "$local_preview" == 1 ]]; then
  if [[ -n "${CI:-}" || -n "${GITHUB_ACTIONS:-}" ]]; then
    echo "Local previews are forbidden in CI." >&2
    exit 2
  fi
  export KIKI_LOCAL_PREVIEW=1
  out=build/local
  lite_out=lite/build/local
else
  # A candidate never inherits a preview from the environment.
  export KIKI_LOCAL_PREVIEW=0
  # The SDK's own check refuses a preview SDK or another revision when CMake configures.
  [[ -n "${PROJECT_HOME:-}" ]] || { echo "Candidates require PROJECT_HOME set to the runtime revision of the approved kiki commit (tools/runtime_revision.py in kiki)." >&2; exit 2; }
  out=build
  lite_out=lite/build
fi
case "$(uname -s)-$(uname -m)" in
  MINGW*-x86_64|MSYS*-x86_64) [[ "$MSYSTEM" == UCRT64 ]] || { echo "Use MSYS2 UCRT64." >&2; exit 2; } ;;
  *) echo "Gadget builds require Windows x64 with MSYS2 UCRT64." >&2; exit 2 ;;
esac
[[ -f "$sdk/SHA256SUMS" ]] || { echo "No staged SDK in $sdk" >&2; exit 2; }
sdk=$(cygpath -m "$(cd "$sdk" && pwd -P)")
jobs="${KIKI_BUILD_JOBS:-4}"
common=(-C tools/project-services.cmake -G Ninja -DCMAKE_BUILD_TYPE=Release "-DKIKI_HOST_BUILD_DIR=$sdk" "-DKIKI_GITHUB_REHEARSAL=$rehearsal" "-DKIKI_PUBLIC_PREVIEW=$public_preview")
[[ "$local_preview" == 1 ]] || common+=("-Dexpected_sdk_revision=$PROJECT_HOME")
# MSYS2 uses /tmp, which may not permit case-sensitive extraction.
# An MSYS login shell started from another shell may lack LOCALAPPDATA.
if [[ -n "${LOCALAPPDATA:-}" ]]; then
  scratch=$(cygpath -m "$LOCALAPPDATA")/Temp
else
  scratch_source="${TEMP:-${TMP:-}}"
  [[ -n "$scratch_source" ]] || { echo "Set LOCALAPPDATA, TEMP or TMP to a Windows temporary folder." >&2; exit 2; }
  scratch=$(cygpath -m "$scratch_source")
fi

cmake -S . -B "$out/windows" "${common[@]}"
cmake --build "$out/windows" --parallel "$jobs"
bash platforms/build-runnable-windows-package.sh "$out/windows" "$out/package"
"$out/package/kiki-gadget.exe" --check-release-config
TMP="$scratch" TEMP="$scratch" ctest --test-dir "$out/windows" --parallel 4 --output-on-failure --no-tests=error

cmake -S lite -B "$lite_out/windows" "${common[@]}"
cmake --build "$lite_out/windows" --parallel "$jobs"
TMP="$scratch" TEMP="$scratch" ctest --test-dir "$lite_out/windows" --parallel 4 --output-on-failure --no-tests=error
echo "Built Full in $out/package and Lite in $lite_out/windows"
