Kiki Gadget for Windows

Use Gadget to prepare and test tables. You can play installed tables in
Visual Pinball X with Gadget closed and no internet connection.

FIRST RUN

1. Run kiki-gadget.exe directly from a writable folder outside plugins/kiki.
2. In Guided Setup, select VPinballX_BGFX64.exe and your Tables folder.
   Gadget verifies the signed GitHub release and installs the VPX plugin
   and runtime together. Use a separate VPX folder for each Kiki edition.
   To add ordinary VPX games or change settings first, choose Open Library.
3. Add your own matching game image. Keep the prepared Spike 2 ZIP intact.
   Existing extracted games also work.
4. Use Run ROM to check startup. Stop the game before opening the table in VPX.

MANUAL PLUGIN INSTALLATION

Download the Windows kiki-vpx-plugin ZIP and kiki-stable-feed.json from
the same release at https://github.com/Kiki-pinball/kiki/releases.
Keep them together in one folder. Leave the ZIP unopened. In the library,
use the gear menu > Installations > Install plugin from ZIP. Select the ZIP
and review the destination. Gadget checks the signature and file hashes
before replacing any plugin files.

DATA AND DIAGNOSTICS

Gadget stores settings, logs, player data and caches in
%LOCALAPPDATA%\Kiki\KikiData. Game images and saves use the folders selected
in Gadget. Run kiki-gadget.exe --diagnose to check runtime and log locations.

TOPPER VIDEOS AND MEDIA RECORDS

Compatible H.264 MP4 topper videos install unchanged, including videos with
composition timing offsets. These offsets do not require conversion.
If a topper video is incompatible, choose "Convert and install" to make a
compatible H.264 MP4 with Windows' built-in converter. Progress can be cancelled;
your original video stays unchanged. The topper copy is silent. Conversion
requires the Windows media components and a decoder for the source format.
No third-party encoder or paid codec extension is downloaded by Gadget.

Download identities for toppers and backglasses live in KikiData/config/installed-media,
separate from table INIs. Gadget imports its old metadata keys when accessing
media or preparing shared companion files, then removes only those keys.
Temporary download credentials are discarded. Playback settings remain in the INI.
