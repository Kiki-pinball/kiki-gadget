#pragma once

// All editable Lite copy lives here. Keep paths, file filters, format tokens,
// third-party notices and messages from shared Gadget code in their owners.
namespace kiki::lite::strings {

// Portable Insider Connected

inline constexpr char percentSign[] = "%";
inline constexpr char ellipsis[] = "...";

// Window and navigation
inline constexpr char startupWarning[] =
    "Kiki Gadget is intended only for emulation developers or very experienced Visual Pinball 10.9 users.";
inline constexpr char openLite[] = "Open Gadget";
inline constexpr char licenseWindow[] = "About Kiki Gadget";
inline constexpr char aboutTip[] = "About and licenses";
inline constexpr char credits[] = "Kiki Project contributors";
inline constexpr char legalHeading[] = "Licenses and third-party notices";
inline constexpr char licenses[] = "Licenses";
inline constexpr char closeLabel[] = "Close";
inline constexpr char brand[] = "Kiki";
inline constexpr char edition[] = "Gadget";
inline constexpr char setup[] = "Setup";
inline constexpr char addGame[] = "Add a game";
inline constexpr char games[] = "Games";
inline constexpr char gameLibrary[] = "Game library";
inline constexpr char gamesIntro[] = "Run ROM in Gadget or open the table in Visual Pinball.";
inline constexpr char gameFolder[] = "Choose an existing ROM folder";
inline constexpr char chooseTableFolder[] = "Choose a folder containing a VPX table and its ROM";
inline constexpr char addTable[] = "Add existing table folder";
inline constexpr char addTableHint[] = "Link a .vpx table and its ROM.";
inline constexpr char addRom[] = "Add existing ROM folder";
inline constexpr char addRomHint[] = "Use game files you already extracted.";
inline constexpr char linkZip[] = "Use an existing ROM ZIP";
inline constexpr char linkZipHint[] = "Link a Kiki ZIP or set up a VPMU ZIP.";
inline constexpr wchar_t noLinkedTable[] = L"Choose a folder with a compatible ROM and one .vpx file. If there are multiple tables, the table name must match the ROM or folder name.";
inline constexpr char chooseRomZip[] = "Choose ROM ZIP";
inline constexpr char romZipFilter[] = "Kiki or VPMU ROM ZIP";
inline constexpr char checkingGame[] = "Checking game files";
inline constexpr char pickVersion[] = "Choose a version";
inline constexpr char pickVersionHint[] = "Select a version, then choose Use this version to save it to Games.";
inline constexpr char noTable[] = "No VPX table linked";
inline constexpr wchar_t noCompatibleGame[] = L"No compatible game found. Choose a table folder, a complete extracted game or a Kiki ROM ZIP.";
inline constexpr wchar_t linkFailed[] = L"Gadget couldn't save this game. Check that you can write to the settings file.";
inline constexpr char noGames[] = "No games yet";
inline constexpr char noGamesHint[] = "Download a game, prepare a card image or link a game you already have.";
inline constexpr char playTip[] = "To play in VPX, open the .vpx file from the table folder or use your front end.";
inline constexpr char romOnlyHint[] = "Choose Add a game, then Add existing table folder to link a table and its ROM.";
inline constexpr char missingTableHint[] = "Run ROM still works without a table. Restore the .vpx file or link its new folder with Add a game.";
inline constexpr char runningHint[] = "Use the Run ROM window for displays and controls. Stop the ROM before opening a table in VPX.";
inline constexpr char stoppingHint[] = "Waiting for the Run ROM window to close.";
inline constexpr char linkAgain[] = "Gadget couldn't save this game. Check folder permissions, then link the game again.";
inline constexpr char findRom[] = "Restore the game files or link the game again from its new folder or ROM ZIP.";
inline constexpr char linkVersion[] = "Use this version";
inline constexpr char openSetup[] = "Open setup";
inline constexpr char openGameFolder[] = "Open game folder";
inline constexpr wchar_t openGameManually[] = L"Open the game folder manually.\n";
inline constexpr char romFound[] = "ROM found";
inline constexpr char romMissing[] = "ROM missing";
inline constexpr char romRunning[] = "Run ROM is open";
inline constexpr char romStopping[] = "Stopping ROM...";
inline constexpr char tableMissing[] = "VPX table missing";
inline constexpr char exampleTable[] = "ScoreView example";
inline constexpr char optionalTable[] = "A table is optional for Run ROM.";
inline constexpr char testRom[] = "Run ROM";
inline constexpr char testRomSeparator[] = " - ";
inline constexpr char liveTestRom[] = "Live \xc2\xb7 Run ROM";
inline constexpr char fpsUnavailable[] = "--";
inline constexpr char deviceSwitch[] = "SWITCH";
inline constexpr char deviceGi[] = "GI";
inline constexpr char deviceLamp[] = "LAMP";
inline constexpr char deviceMotor[] = "MOTOR";
inline constexpr char deviceDriver[] = "DRIVER";
inline constexpr char stopTest[] = "Stop ROM";
inline constexpr wchar_t stopFailed[] = L"Gadget couldn't stop the ROM. Close the Run ROM window.";
inline constexpr char loadingRom[] = "LOADING - PLEASE WAIT";
inline constexpr char serviceBack[] = "Back";
inline constexpr char serviceMinus[] = "Service -";
inline constexpr char servicePlus[] = "Service +";
inline constexpr char serviceSelect[] = "Select";
inline constexpr char leftFlipper[] = "Left flipper";
inline constexpr char actionButton[] = "Action";
inline constexpr char rightFlipper[] = "Right flipper";
inline constexpr char coin[] = "Coin";
inline constexpr char startSwitch[] = "Start";
inline constexpr char switchUnavailable[] = "This game has no matching switch.";
inline constexpr char rom[] = "ROM";
inline constexpr char table[] = "Visual Pinball table";
inline constexpr char missing[] = "File missing";
inline constexpr char gameSaveWarning[] = "The table was created, but Gadget couldn't save it to Games. Check the settings file and folder permissions.";
inline constexpr char needPlugin[] = "Install Kiki in Setup to use Run ROM.";
inline constexpr wchar_t incompatibleRuntime[] = L"Install a compatible Kiki runtime for this computer.";
inline constexpr wchar_t needProfile[] = L"The installed Kiki version does not support this ROM.";
inline constexpr wchar_t busyState[] = L"Cannot open the saved game. Close any other session and check folder permissions.";
inline constexpr wchar_t runtimeFailed[] = L"Kiki could not run the game.";
inline constexpr char pressKey[] = "Press a key in this window. Escape cancels.";
inline constexpr char switchClosed[] = "closed";
inline constexpr char switchOpen[] = "open";
inline constexpr char videoCounters[] = "Video frames   Hardware %llu   Software %llu   Fallbacks %llu";
inline constexpr char noWebKit[] = "Install WebKitGTK 4.1 to use the ROM tools.";
inline constexpr char noLayout[] = "No playfield layout is available for this game.";
inline constexpr char noAudio[] = "No audio output is available. Playback will continue without sound.";
inline constexpr char noGraphics[] = "Run ROM requires an OpenGL display.";
inline constexpr wchar_t invalidRom[] = L"Gadget couldn't verify this ROM. Check the original game folder.";
inline constexpr wchar_t noRuntime[] = L"Choose Visual Pinball and install Kiki in Setup before using Run ROM.";
inline constexpr wchar_t launchFailed[] = L"Could not open Run ROM.";
inline constexpr char switches[] = "Switches";
inline constexpr char playfield[] = "Playfield";
inline constexpr char secondScreen[] = "Second screen";
inline constexpr char showSecondScreen[] = "Show second screen";
inline constexpr char hideSecondScreen[] = "Hide second screen";
inline constexpr char performance[] = "Performance";
inline constexpr char devices[] = "Devices";
inline constexpr char lights[] = "Lights";
inline constexpr char mechs[] = "Mechs";
inline constexpr char motors[] = "Motors";
inline constexpr char drivers[] = "Drivers";
inline constexpr char all[] = "All";
inline constexpr char pin[] = "Pin";
inline constexpr char unpin[] = "Unpin";
inline constexpr char fpsOn[] = "FPS on";
inline constexpr char fpsOff[] = "FPS off";
inline constexpr char srcFps[] = "SRC  ";
inline constexpr char hostFps[] = "     HOST  ";
inline constexpr char renderFps[] = "RENDER  ";
inline constexpr char drawFps[] = "     DRAW  ";
inline constexpr char chooseVpxFirst[] = "Choose Visual Pinball first.";
inline constexpr char createTableLink[] = "Create a Kiki table";
inline constexpr char createTableUrl[] = "https://kiki-pinball.com/#convert/startup";

// Browser links only. The verified download routes are separate.

// Progress and recovery
inline constexpr char windowTitle[] = "Kiki Gadget";
inline constexpr char back[] = "Back";
inline constexpr char interrupted[] = "Download interrupted";
inline constexpr char attention[] = "Something needs attention";
inline constexpr char retryHint[] = "You can try again with the same settings.";
inline constexpr char backHint[] = "Go back to review your selection.";
inline constexpr char installFolder[] = "Installation folder";
inline constexpr char retry[] = "Try again";
inline constexpr char returnToSetup[] = "Return to setup";
inline constexpr char starting[] = "Starting";
inline constexpr char elapsed[] = "Elapsed  ";
inline constexpr char waiting[] = "No new progress for ";
inline constexpr char finished[] = "Complete";
inline constexpr char fatalPortable[] = "Gadget has to close. Details are in kiki-gadget-error.log beside the app.";
inline constexpr char fatalTemporary[] = "Gadget has to close. Details are in kiki-gadget-error.log in your temporary folder.";
inline constexpr char fatalNoLog[] = "Gadget has to close. The error log could not be saved.";
inline constexpr wchar_t unexpectedOperation[] = L"An unexpected error interrupted this operation.";
inline constexpr wchar_t operationFailed[] = L"Could not complete this operation. ";
inline constexpr wchar_t operationStartFailed[] = L"Could not start the operation. ";
inline constexpr char cancelling[] = "Cancelling safely...";
inline constexpr char cancelHint[] = "You can cancel while Gadget prepares the files.";
inline constexpr char cancel[] = "Cancel";

// Visual Pinball
inline constexpr char chooseMacApp[] = "Choose VPinballX_BGFX.app";
inline constexpr char chooseLinuxApp[] = "Choose VPinballX_BGFX";
inline constexpr char chooseParent[] = "Choose a parent folder for Visual Pinball";
inline constexpr char guidedSetup[] = "Guided Setup";
inline constexpr char setupIntro[] = "Step 1 of 3   Choose Visual Pinball 10.9";
inline constexpr char newInstall[] = "Install Visual Pinball 10.9";
inline constexpr char downloadVpxPrefix[] = "Download Visual Pinball ";
inline constexpr char useExisting[] = "Choose existing VPX";
inline constexpr char useCurrent[] = "Use this installation";
inline constexpr char chooseAnother[] = "Choose another installation";
inline constexpr char installIntro[] = "Step 1 of 3   Review the new Visual Pinball installation";
inline constexpr char foldersIntro[] = "Step 2 of 3   Confirm your installation and Tables folder";
inline constexpr char foldersHint[] = "Gadget will use this Tables folder for new ROMs and example tables. Existing tables stay where they are.";
inline constexpr char useFolders[] = "Use these folders";
inline constexpr char chooseFolder[] = "Choose folder";
inline constexpr char change[] = "Change";
inline constexpr char browse[] = "Browse";
inline constexpr char installHint[] = "Gadget will verify the GitHub download and leave any existing installation in place.";
inline constexpr char downloadAndInstall[] = "Download and install";
inline constexpr char installingVpx[] = "Installing Visual Pinball";
inline constexpr char homeTitle[] = "Setup complete";
inline constexpr char homeIntro[] = "Visual Pinball and Kiki are ready. Add a game or open Games to use an existing one.";
inline constexpr char supportIntro[] = "Step 3 of 3   Set up Kiki support for Visual Pinball";
inline constexpr char saveIntro[] = "Step 3 of 3   Save your setup to finish";
inline constexpr char retrySave[] = "Retry saving";
inline constexpr char versionPrefix[] = "Visual Pinball ";
inline constexpr char tablesFolder[] = "Tables folder";
inline constexpr char chooseTables[] = "Choose the Tables folder";

// Kiki setup
inline constexpr char supportReady[] = "Kiki support detected";
inline constexpr char readyHint[] = "Run ROM opens the game displays in Gadget. To play a table, open its .vpx file in Visual Pinball.";
inline constexpr char checkKiki[] = "Check the Kiki folder";
inline constexpr char checkAgain[] = "Check again";
inline constexpr char chooseFolderKiki[] = "Choose Kiki folder";
inline constexpr char copyPlugin[] = "Copy the plugin and emulator into 10.9's plugin folder.";
inline constexpr char installKiki[] = "Install Kiki";
inline constexpr char settingsWarning[] = "Settings weren't saved. Check kiki-gadget-settings.json and make sure the app folder is writable.";
inline constexpr char pluginRequirement[] = "Install the matching Kiki plugin and emulator for VPX 10.9 to run games.";
inline constexpr char chooseExtracted[] = "Choose the extracted kiki folder";
inline constexpr char installingKiki[] = "Installing Kiki";
inline constexpr char bundledTitle[] = "Kiki plugin and emulator";
inline constexpr char bundledHint[] = "Install the included files in the VPX 10.9 plugins folder.";
// Linux portable updates
inline constexpr char linuxLocal[] = "Select the extracted plugin package, outside VPX.";
inline constexpr char linuxNotice[] = "Updates";
inline constexpr char actionsTitle[] = "Check for updates";
inline constexpr char buildSeparator[] = "  /  ";
inline constexpr char actionsVersion[] = "Version ";
inline constexpr char updateKiki[] = "Update Kiki";
inline constexpr char updatingKiki[] = "Updating Kiki";
inline constexpr char checkingUpdates[] = "Checking for Kiki updates";
inline constexpr char checkOnline[] = "Check online";
inline constexpr wchar_t noRelease[] = L"No compatible package with a verified download is available in the latest Kiki release.";
inline constexpr wchar_t gettingRelease[] = L"Downloading the Kiki plugin and emulator";
inline constexpr wchar_t releaseUnavailable[] = L"Couldn't read the latest Kiki release from GitHub. You can still choose a local package.";
inline constexpr wchar_t noFeed[] = L"Online updates are unavailable in this build.";
inline constexpr char updateIntro[] = "Review the package before replacing the plugin and emulator.";
inline constexpr char updateSource[] = "Selected package";
inline constexpr char updateTarget[] = "Installation folder";
inline constexpr char updateHint[] = "Close VPX first. Gadget checks the files and keeps your settings and saves.";
inline constexpr char updated[] = "Kiki updated";
inline constexpr char unchanged[] = "Kiki already matches this package";
inline constexpr wchar_t readingBundle[] = L"Checking the included Kiki package";
inline constexpr wchar_t writeBundleError[] = L"Cannot stage Kiki. Check free space and permissions in the VPX plugins folder.";
inline constexpr wchar_t badBundle[] = L"Cannot verify the included Kiki package. Get a fresh copy of Gadget.";
inline constexpr wchar_t unsafeUpdate[] = L"Gadget could not verify the existing installation. Check for local changes or a missing SHA256SUMS file. Your files were left in place.";
inline constexpr wchar_t updateConflict[] = L"This update conflicts with a local file or link. No files were replaced. ";
inline constexpr wchar_t applyingUpdate[] = L"Updating the plugin and emulator";

// Add a game
inline constexpr char cardFilter[] = "Card images and ROM sets";
inline constexpr char chooseSource[] = "Choose a source";
inline constexpr char sourcesIntro[] = "Download a game, use an existing folder or install a ROM set.";
inline constexpr char download[] = "Download";
inline constexpr char downloadGame[] = "Download a game or update";
inline constexpr char browseStern[] = "Browse Stern releases by title, edition and version.";
inline constexpr char useCard[] = "Install a ROM set or SD card";
inline constexpr char useCardHint[] = "Create a table from a ZIP or card image.";
inline constexpr char chooseCard[] = "Choose a Kiki or VPMU ROM ZIP or SD card image";

// Stern catalog
inline constexpr char searchCards[] = "Search SD cards";

// Card details
inline constexpr char gigabytes[] = " GB";
inline constexpr char required[] = "Required";
inline constexpr char notNeeded[] = "Not needed";
inline constexpr char noCards[] = "No matching SD cards";
inline constexpr char differentSearch[] = "Try a different title or version.";
inline constexpr char catalogTitle[] = "Stern SD cards";
inline constexpr char catalogIntro[] = "Search by game, edition or version, then review the selected card.";
inline constexpr char searchTooltip[] = "Search the Stern catalog";
inline constexpr wchar_t editionSeparator[] = L"  \u00b7  ";
inline constexpr char noSelection[] = "-";
inline constexpr char titleEdition[] = "Title and edition";
inline constexpr char version[] = "Version";
inline constexpr char selectedCard[] = "Selected SD card";
inline constexpr char cardCapacity[] = "Card size";
inline constexpr char keyFile[] = "Key file";
inline constexpr char reviewCard[] = "Review card";

// Review
inline constexpr char reviewTitle[] = "Create a table folder";
inline constexpr char vpmuReview[] = "Gadget links or copies the VPMU ROM for a new Kiki table with separate saves.";
inline constexpr char vpmuLibraries[] = "SPIKE 2 system files";
inline constexpr char vpmuChoose[] = "Choose ZIP";
inline constexpr char vpmuNeedFiles[] = "Gadget uses local files or downloads 61 MiB from Stern if needed.";
inline constexpr wchar_t noVpmuLibraries[] = L"VPMU omits graphics, sound and video libraries. Choose a complete Kiki SPIKE 2 ZIP or let Gadget get the files automatically.";
inline constexpr char reviewIntro[] = "Gadget will add the ROM ZIP, a ScoreView example and its setup files.";
inline constexpr wchar_t downloadSize[] = L" GB download   \u00b7   ";
inline constexpr wchar_t cardSize[] = L" card";
inline constexpr char unconfirmed[] = "   \xc2\xb7   Playback support unconfirmed";
inline constexpr wchar_t fallbackTableSuffix[] = L" (Stern)";
inline constexpr char tableName[] = "Table name";
inline constexpr char tableNameHint[] = "Leave blank to use the title, edition and year from the catalog.";
inline constexpr char keyRequired[] = "Key file required for this encrypted card";
inline constexpr char keyOptional[] = "Key file for encrypted cards only";
inline constexpr char noFile[] = "No file selected";
inline constexpr char chooseKey[] = "Choose key";
inline constexpr char changeKey[] = "Change key";
inline constexpr char chooseKeyTitle[] = "Choose your key file";
inline constexpr char downloadCreate[] = "Download and create";
inline constexpr char createTable[] = "Create table";
inline constexpr wchar_t missingKey[] = L"Choose the key file for this encrypted card.";
inline constexpr char preparingGame[] = "Preparing your game";

// Finished
inline constexpr char tableCreated[] = "Table created";
inline constexpr char successIntro[] = "Open the example in Visual Pinball to check the game display and audio.";
inline constexpr char tableFolder[] = "Table folder";
inline constexpr char supportMissing[] = "Set up Kiki support before playing. ";
inline constexpr char unknownProfile[] = "Playback support for this version is unconfirmed.";
inline constexpr char exampleHint[] = "The example displays the score and runs the game audio. It has no playable table mechanics.";
inline constexpr char addAnother[] = "Add another";
inline constexpr char openTableFolder[] = "Open table folder";
inline constexpr wchar_t openManually[] = L"Open the table folder manually.\n";

inline constexpr wchar_t unpackKiki[] = L"Unpacking Kiki support";
inline constexpr wchar_t downloadingCard[] = L"Downloading the Stern SD card";

// Linux and macOS
inline constexpr wchar_t macHostHint[] = L"Choose VPinballX_BGFX.app.";
inline constexpr wchar_t linuxHostHint[] = L"Select VPinballX_BGFX in the Visual Pinball folder.";
inline constexpr wchar_t openingDmg[] = L"Opening the verified disk image";
inline constexpr wchar_t cancelled[] = L"Cancelled.";
inline constexpr wchar_t openDmgError[] = L"Could not open the Visual Pinball disk image.";
inline constexpr wchar_t copyDmgError[] = L"Could not finish copying Visual Pinball from the disk image.";
inline constexpr wchar_t unpackingVpx[] = L"Unpacking the verified Visual Pinball archive";
inline constexpr wchar_t unpackError[] = L"Cannot unpack Visual Pinball. Check tar and available disk space.";
inline constexpr wchar_t chooseCompatible[] = L"Select an existing 64-bit VPX 10.9 build for this device.";
inline constexpr wchar_t selectPluginFolder[] = L"Select the extracted Kiki folder containing plugin.cfg and SHA256SUMS.";
inline constexpr wchar_t distinctFolder[] = L"Choose a separate, unpacked plugin folder.";
inline constexpr wchar_t copyingKiki[] = L"Copying Kiki support";
inline constexpr wchar_t specialFile[] = L"The Kiki folder contains an unexpected link or special file.";
inline constexpr wchar_t copyError[] = L"Cannot copy Kiki support. ";

// Installation checks
inline constexpr wchar_t invalidVpx[] = L"Choose a 64-bit Visual Pinball 10.9 BGFX installation. Gadget could not verify this build.";
inline constexpr wchar_t incompleteVpx[] = L"The selected VPX installation is missing its plugins or scripts. Choose a complete installation.";
inline constexpr wchar_t checkingVpx[] = L"Checking the Visual Pinball installation";
inline constexpr wchar_t unexpectedVpx[] = L"The downloaded executable does not match the pinned VPX build.";
inline constexpr wchar_t vpxInstalled[] = L"Visual Pinball installed";
inline constexpr wchar_t verifyingPackage[] = L"Verifying the Kiki plugin and runtime";
inline constexpr wchar_t badPackage[] = L"Cannot verify this Kiki support package.";
inline constexpr wchar_t badPlugin[] = L"The selected package does not contain Kiki's VPX plugin configuration.";
inline constexpr wchar_t checkFiles[] = L"Check the installed support files in ";
inline constexpr wchar_t pluginInstalled[] = L"Kiki plugin installed";
inline constexpr wchar_t diskSpace[] = L"Choose a Tables folder with more free space for the download, expanded card and ROM.";

// Working folders
inline constexpr wchar_t missingFolder[] = L"Choose an existing folder. ";
inline constexpr wchar_t notWritable[] = L"Cannot write to this folder. ";
inline constexpr wchar_t permissions[] = L"Cannot protect temporary files in this folder.";
inline constexpr wchar_t occupied[] = L"This path is already in use or inaccessible. Choose another name or folder.\n";
inline constexpr wchar_t createError[] = L"Could not create ";

// Game preparation
inline constexpr wchar_t invalidTableName[] = L"Use a single table name without a drive, slashes or reserved filename characters.";
inline constexpr wchar_t wrongCard[] = L"The downloaded card does not match the game and version you chose.";
inline constexpr wchar_t invalidGame[] = L"The card has an invalid game or version identifier.";
inline constexpr wchar_t cannotCreate[] = L"Cannot create ";
inline constexpr wchar_t selectCard[] = L"Select a Stern SD card from the catalog.";
inline constexpr wchar_t selectKey[] = L"Select the key file for this encrypted card before downloading it.";
inline constexpr wchar_t checkingSource[] = L"Checking the source";
inline constexpr wchar_t tablesError[] = L"Cannot create the Tables folder. Choose a writable folder in Setup.";
inline constexpr wchar_t gameFolderError[] = L"Could not create the table folders. ";
inline constexpr wchar_t missingFile[] = L"The selected game file is missing or unreadable.";
inline constexpr wchar_t creatingExample[] = L"Creating the ScoreView example";
inline constexpr wchar_t createdProgress[] = L"Table created";

// File transfers
inline constexpr wchar_t downloadError[] = L"Cannot start the download. Check your connection and destination folder.";
inline constexpr wchar_t downloadCancelled[] = L"Download cancelled.";
inline constexpr wchar_t dns[] = L"Gadget couldn't find the download server. Check your internet connection and try again.";
inline constexpr wchar_t transferError[] = L"Download failed. ";
inline constexpr wchar_t checksumError[] = L"The downloaded file failed its size or checksum check.";
inline constexpr wchar_t saveError[] = L"Could not save the download.";
inline constexpr wchar_t downloadingVpx[] = L"Downloading Visual Pinball";

} // namespace kiki::lite::strings
