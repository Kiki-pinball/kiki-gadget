#!/usr/bin/env bash
# Build and verify the complete Windows package a human can launch.
# Run from an MSYS2 UCRT64 shell.
set -euo pipefail

if [[ "${MSYSTEM:-}" != "UCRT64" ]]; then
  echo "Run this command from an MSYS2 UCRT64 shell." >&2
  exit 2
fi

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
build_dir="${1:-build/windows}"
package_dir="${2:-build/package}"

cd "$repo_root"
build_root="$(realpath -m "$repo_root/build")"
package_dir="$(realpath -m "$package_dir")"
if [[ "$package_dir" != "$build_root/"* ]]; then
  echo "Package destination must stay under $build_root: $package_dir" >&2
  exit 2
fi

cmake --build "$build_dir" --config Release \
  --target kiki_desktop_contract --parallel
cmake -E remove_directory "$package_dir"
cmake --install "$build_dir" --config Release --prefix "$package_dir"

package_dir="$(cd "$package_dir" && pwd)"
required=(
  kiki-gadget.exe
  licenses/THIRD_PARTY_COMPONENTS-kiki-gadget.md
  README.txt
)
for path in "${required[@]}"; do
  if [[ ! -f "$package_dir/$path" ]]; then
    echo "Runnable package is missing $path" >&2
    exit 1
  fi
done

for path in \
  plugin-kiki.dll libkiki_runtime_v9.dll kiki-plugin.dll kiki_machine_dispatcher.dll kiki_emulator.dll kiki-emulator.dll libEGL.dll libGLESv2.dll openh264.dll; do
  if [[ -e "$package_dir/$path" ]]; then
    echo "App-only package unexpectedly contains $path" >&2
    exit 1
  fi
done

clean_path="$package_dir:/c/Windows:/c/Windows/System32"
if ! /usr/bin/env PATH="$clean_path" /usr/bin/timeout 20s \
    "$package_dir/kiki-gadget.exe" --help >/dev/null; then
  echo "Runnable package failed its clean-PATH launch smoke test." >&2
  exit 1
fi

echo "Runnable Windows package verified at $package_dir"
