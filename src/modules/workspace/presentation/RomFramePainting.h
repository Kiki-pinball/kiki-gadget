#pragma once

#include <windows.h>
#include <vector>

namespace kiki::native::workspace {

void rotateRomFrame(const std::vector<unsigned char> &source, unsigned width,
                    unsigned height, unsigned degrees, std::vector<unsigned char> &output);

// Paint a top-down BGRA frame, centered and fitted to the client rectangle.
void paintRomFrame(HDC device, const RECT &client, const void *bgra,
                   unsigned width, unsigned height);

}  // namespace kiki::native::workspace
