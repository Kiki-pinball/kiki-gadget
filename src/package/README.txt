Kiki Gadget for Windows

Use Gadget to prepare and test tables. You can play installed tables in
Visual Pinball X with Gadget closed and no internet connection.

FIRST RUN

1. Run kiki-gadget.exe directly from a writable folder outside plugins/kiki.
2. In Guided Setup, use the detected Visual Pinball installation, choose
   VPinballX_BGFX64.exe or install VPX 10.9. Gadget includes the matching
   VPX plugin and runtime for offline setup. New games default to table
   folders. Use the gear menu to customize ROM and save folders.
   Use a separate VPX folder for each Kiki edition.
   To add ordinary VPX games or change settings first, choose Open Library.
3. Choose Add Game. Select the folder containing your .vpx table or install
   from a file. Keep prepared SPIKE 2 ROM sets zipped.
4. Choose Launch in VPX. If the table needs a ROM, choose Set up & launch
   in VPX and select the matching game files. Run ROM is optional.

MANUAL PLUGIN INSTALLATION

Download the Windows kiki-vpx-plugin ZIP from
https://github.com/Kiki-pinball/kiki/releases. Leave the ZIP unopened.
In the library, use the gear menu > Installations > Install plugin from ZIP.
Select the ZIP and review the destination.

DATA AND DIAGNOSTICS

Gadget stores settings, logs, player data and caches in
%LOCALAPPDATA%\Kiki\KikiData. By default, saves for each game revision are in
%LOCALAPPDATA%\Kiki\Saves. Existing table saves move there on first use.
Custom save locations still apply. Run kiki-gadget.exe --diagnose to check runtime and log locations.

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
