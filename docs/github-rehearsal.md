# Rehearse Windows updates

Use a local Public Full preview as the starting application. The
preview reads releases from `Kiki-pinball/kiki` using the signed-in GitHub CLI.
It still checks the version, tag, download URL, size and SHA-256. VPX setup
still requires the normal publisher signature on the release feed.

## Build the starting application

From the Gadget root in MSYS2 UCRT64, with a matching local Kiki SDK staged,
run the following command.

```sh
bash build.sh --local --github-rehearsal --sdk ../kiki/build/local/sdk
```

The build produces a single Windows executable in build/local/package and runs the offline update tests.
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
2. Verify Gadget selects the newest valid version. Reject duplicated,
   corrupt or mismatched downloads. Test the signed runtime update separately.
3. Decline restart once, then close VPX and accept. Check the new version,
   digest, settings and a standalone install.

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
