# Rehearse Windows updates during Lite retirement

Use a local Public Full preview as the starting application. The
preview reads releases from `Kiki-pinball/kiki` using the signed-in GitHub CLI.
It still checks the version, tag, download URL, size and SHA-256. VPX setup
still requires the normal publisher signature on the release feed.

## Build the starting applications

From the Gadget root in MSYS2 UCRT64, with a matching local Kiki SDK staged,
run the following command.

```sh
bash build.sh --local --github-rehearsal --sdk ../kiki/build/local/sdk
```

The Windows outputs are `build/local/package/kiki-gadget.exe` and
`lite/build/local/windows/kiki-gadget-lite.exe`. The build runs the offline
tests, including a browser-renamed Full download and Lite restart rollback.
Omit `--github-rehearsal` on the next
local build to turn this mode off. Release packaging rejects this option.

## Check access

Install GitHub CLI on the **test machine** with its folder on PATH. The
signed-in account needs read access to the release repository. Check
`gh auth status --hostname github.com`. In Windows Sandbox, sign in there
separately. Keep host credentials and configuration outside the sandbox.

Run `build/local/windows/desktop/github_rehearsal_test.exe --live-list` on
the test machine. This optional check reads the release list without
downloading an update. A count of zero means the account reached the
repository and there are no visible releases. The ordinary offline test
uses a local CLI fixture and makes no requests to GitHub.

## Rehearse the upgrade

1. Start Full in a writable folder with a disposable VPX installation. Record
   its version, settings and game associations. Check for updates. Drafts
   and GitHub prereleases must be ignored.
2. For the transition release, keep both signed Windows EXEs on the same
   stable tag. Public alpha8 and alpha9 reject a newer tag without Lite.
   Verify the upgrade from each with release fixtures. Full must select
   Full. An existing Lite updater must finish its restart into the retirement
   notice. Opening Lite directly or with `--test-rom` must never start a game.
3. Confirm **Exit** leaves the library untouched and **Download Gadget Full**
   opens the official Public Full download. Keep the original settings, ROMs,
   tables and saves in place. The download does not import a library or
   replace VPX. Keep the Members channel separate.
4. Test the next stable tag with only Full for Windows, including a list with
   the earlier pair in either order. The updated Full must select the newer
   Full. Reject duplicated, corrupt or mismatched assets. Test the signed
   runtime update separately. Decline restart once, then close VPX and accept.
   Check the new version, digest, settings, runtime and a standalone install.
5. Keep a [manual Full download](https://github.com/Kiki-pinball/kiki/releases/latest/download/kiki-gadget.exe)
   available for people who miss the transition. Once a newer Full-only
   release is listed, the older app cannot fall back to the paired tag.
   Verify this link without GitHub credentials.

## Check repair and compatibility

In the disposable installation, edit a setting in `plugin.cfg`, remove a
runtime DLL and leave an extra file in `plugins/kiki`. Repair from Gadget.
The DLL should return and the setting should survive. Look for the extra
file in `Kiki-Recovery` alongside `plugins`. A conflicting `KIKI_CHANNEL`
must stop the install. With the marker missing, the publisher needs the
previous receipt and a matching plugin or runtime to recognize the edition.

An older updater can replace the app first. After an app-only upgrade from
alpha7, Full offers to repair the old Public runtime using the matching
package. To exercise this path
without starting a player, run the following test from the Gadget root.
Keep the original `kiki-stable-feed.json` beside the previous release ZIP.
The final argument is a matching local preview bundle containing `kiki/`
and `docs/`. Only the test uses this preview as a recovery fixture.

```sh
build/local/windows/desktop/release_update_test.exe \
  build/local/package/kiki-gadget.exe \
  "$previous/kiki-gadget.exe" "$previous_zip" "$preview_bundle"
```

The updater follows SemVer. After `1.0.0-alpha9`, use a higher series such
as `1.0.0-beta.1` and continue with dotted numeric identifiers. Both
`1.0.0-alpha10` and `1.0.0-alpha.10` sort below `1.0.0-alpha9` on existing
clients. The tests check discovery through `beta.10`.

These steps do not require a change to the Shared Library or the Members
updater. Creating a tag or release is a separate publishing operation.
