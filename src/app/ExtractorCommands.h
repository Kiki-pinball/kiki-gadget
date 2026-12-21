#pragma once

#include "KikiGadgetOperations.h"

namespace kiki::gadget_app {
int showExtractorHelp(AppState *, const std::vector<std::wstring> &);
int runRootInspectionCommand(AppState *, const std::vector<std::wstring> &);
int runSysrootInspectionCommand(AppState *, const std::vector<std::wstring> &);
int runImportPlanCommand(AppState *, const std::vector<std::wstring> &);
int runRelinkCommand(AppState *, const std::vector<std::wstring> &);
int prepareExtractorInput(AppState *, std::vector<std::wstring> *,
                          kiki::native::ImageInput *);
int runImageBinCommand(AppState *, const std::vector<std::wstring> &);
int runImageFilesystemCommand(AppState *, const std::vector<std::wstring> &);
int runImageVerificationCommand(AppState *, const std::vector<std::wstring> &);
int runFullExtractionCommand(AppState *, const std::vector<std::wstring> &);
int runRomSetInstallCommand(AppState *, const std::vector<std::wstring> &);
int runRomSetConversionCommand(AppState *, const std::vector<std::wstring> &);
int runRomPackageCommand(AppState *, const std::vector<std::wstring> &);
int inspectImagePartitions(AppState *, const std::vector<std::wstring> &);
}  // namespace kiki::gadget_app
