# Microsoft WebView2 SDK

Version: 1.0.4191.47 (stable), downloaded from Microsoft's NuGet package:
https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/1.0.4191.47/microsoft.web.webview2.1.0.4191.47.nupkg

Package SHA-256: `f492bbf547d0da329553b6727435b677579b1e9f91cc9e4a1ad029366d5f23d0`.

Unmodified files retained: `build/native/include/WebView2.h`,
`runtimes/win-x64/native/WebView2Loader.dll`, `LICENSE.txt`, `NOTICE.txt`.
The DLL's Authenticode signature was verified as valid Microsoft Corporation.
The header compiles directly with MSYS2 UCRT64; no MSVC or Qt dependency.

Gadget embeds the x64 loader and license/notice resources in its executable,
then materializes byte-verified copies under `KikiData/browser/sdk-1.0.4191.47`
only when Playfield Tools opens. Loading uses an absolute path and the loader/system
DLL search directories. This keeps installer and signed executable updates in
step and preserves the executable's Windows-only import contract. Builds never
fetch the SDK. The Microsoft Edge WebView2 Evergreen Runtime remains a separate
machine component; Gadget reports a missing/broken runtime instead of silently
installing it or opening a different UI.

The profile is separate from the user's browser, at `KikiData/browser/profile`.
The hosted page is restricted to the active Gadget loopback origin. File pickers
remain native Gadget dialogs. Microsoft deployment reference:
https://learn.microsoft.com/microsoft-edge/webview2/concepts/distribution
