# Test Windows updates while the release repository is private

Use a local Public Full or Lite preview as the starting application. The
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

1. Start each preview in its own writable folder. Record the version and
   settings. Use a separate test VPX installation.
2. Once a newer release has been approved and published inside the private
   repository, choose **Check for Updates**. The updater skips drafts and
   releases marked as prereleases. A version suffix such as `-alpha7` is fine
   when the GitHub release itself is marked stable. Both Windows EXEs must
   be attached to the same tag.
3. Confirm Full selects Full and Lite selects Lite. If the engine changes,
   the new app needs matching VPX support from the same signed release.
   Decline the restart once and verify the old files. Then close VPX,
   accept the restart and check the version, settings, EXE digest and runtime.
   Test standalone app updates separately on a copy without a VPX installation.
4. A normal release EXE uses anonymous GitHub requests after it replaces the
   preview. To verify the current-version result while private, run a local
   rehearsal build of that same version. Repeat the anonymous check with
   the shipping EXEs once the repository is public.

## Check repair and compatibility

In the disposable installation, edit a setting in `plugin.cfg`, remove a
runtime DLL and leave an extra file in `plugins/kiki`. Repair from Gadget.
The DLL should return and the setting should survive. Look for the extra
file in `Kiki-Recovery` alongside `plugins`. A conflicting `KIKI_CHANNEL`
must stop the install. With the marker missing, the publisher needs the
previous receipt and a matching plugin or runtime to recognize the edition.

An older updater can replace the app first. After an app-only upgrade from
alpha7, Full offers to repair the old Public runtime and Lite shows
**Repair Kiki**. Both require the matching package. To exercise this path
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
