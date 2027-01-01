# Shared inputs for the desktop Gadget's object bundles and the standalone
# Lite project. Windows-only extraction and host code stays with its caller.
set(KIKI_STERN_CATALOG "" CACHE FILEPATH "Optional generated Stern catalog")
if(KIKI_STERN_CATALOG)
  set(KIKI_PREP_STERN_CATALOG "${KIKI_STERN_CATALOG}")
else()
  set(KIKI_PREP_STERN_CATALOG "${KIKI_GADGET_SOURCE_DIR}/modules/game_library/stern/SternGameCodeData.cpp")
endif()

set(KIKI_PREP_JSON
  "${KIKI_GADGET_SOURCE_DIR}/core/JsonEncoding.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/core/JsonParser.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/core/JsonStringParsing.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/core/JsonValue.cpp")

set(KIKI_PREP_STERN_RELEASE
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_library/stern/SternReleaseCatalog.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_library/stern/SternReleaseMatching.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_library/stern/SternReleaseNames.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_library/stern/SternReleasePresentation.cpp")

# The normal build reads plaintext media only. Additional preparation code
# comes from an explicit source directory selected at configure time.
set(KIKI_CARD_PROVIDER_DIR "" CACHE PATH "Optional card reader source directory")
set(KIKI_CARD_PROVIDER_SOURCES "")
if(KIKI_CARD_PROVIDER_DIR)
  include("${KIKI_CARD_PROVIDER_DIR}/Sources.cmake")
  if(NOT KIKI_CARD_PROVIDER_SOURCES)
    message(FATAL_ERROR "The selected card reader supplied no sources")
  endif()
  include_directories(AFTER "${KIKI_CARD_PROVIDER_DIR}")
  add_compile_definitions(KIKI_ADDITIONAL_CARD=1)
endif()

set(KIKI_PREP_EXT
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/filesystem/ext/ExtApi.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/filesystem/ext/ExtBlocks.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/filesystem/ext/ExtDirectories.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/filesystem/ext/ExtFiles.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/filesystem/ext/ExtOpenedFiles.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/filesystem/ext/ExtVolume.cpp")

set(KIKI_PREP_FAT
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/filesystem/fat/FatApi.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/filesystem/fat/FatClusters.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/filesystem/fat/FatDirectory.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/filesystem/fat/FatVolume.cpp")

set(KIKI_PREP_PACKAGE
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/package/ElfInspection.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/package/PackagePrimitives.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/package/SidxIdentity.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/package/SidxParsing.cpp")

set(KIKI_PREP_ZIP
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/archive/zip/ZipCard.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/archive/zip/ZipDeflate.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/archive/zip/ZipDirectory.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/archive/zip/ZipFilesystem.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/archive/zip/ZipImageOperations.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/archive/zip/ZipInflateIo.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/archive/zip/ZipMemberExtraction.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/archive/zip/ZipPaths.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/archive/zip/ZipReader.cpp")

set(KIKI_PREP_ROM_SET
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/archive/rom_set/RomSetReader.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/archive/rom_set/RomSetWriter.cpp")

set(KIKI_PREP_ROOT_INSPECTION
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_library/inspection/RootExtractedInspection.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_library/inspection/RootGameIdentity.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_library/inspection/RootRuntimeLayout.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_library/inspection/RootInspectionSupport.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_library/inspection/RootRomSetInspection.cpp")

set(KIKI_PREP_SET_INSTALL
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/extraction/VpmuSupport.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/extraction/VpmuDownload.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/extraction/PreparedSetInstallation.cpp"
  "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/extraction/RomSetInstallation.cpp")
