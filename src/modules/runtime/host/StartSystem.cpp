#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "RuntimeHostDetail.h"

namespace kiki::native {

// The public edition has no external system sessions. Each executable links
// exactly one definition of RuntimeHost::startSystem.
bool RuntimeHost::startSystem(const SystemLaunch &launch, SessionLog *log, std::wstring *error, const std::wstring &runtimeOptions) {

    (void)launch; (void)log; (void)runtimeOptions;
    if (error) *error = L"This edition does not accept external system launches.";
    return false;

}

}  // namespace kiki::native
