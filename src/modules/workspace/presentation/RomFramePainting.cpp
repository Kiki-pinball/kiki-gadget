#include "RomFramePainting.h"

#include <algorithm>
#include <cstring>

namespace kiki::native::workspace {

void rotateRomFrame(const std::vector<unsigned char> &source, unsigned width,
                    unsigned height, unsigned degrees, std::vector<unsigned char> &output) {
    output.resize(source.size());
    if (source.size() != size_t(width) * height * 4 || degrees > 270 || degrees % 90) { output.clear(); return; }
    const unsigned targetWidth = degrees % 180 ? height : width;
    for (unsigned y = 0; y < height; ++y) for (unsigned x = 0; x < width; ++x) {
        const unsigned tx = degrees == 90 ? height - 1 - y : degrees == 180 ? width - 1 - x : degrees == 270 ? y : x;
        const unsigned ty = degrees == 90 ? x : degrees == 180 ? height - 1 - y : degrees == 270 ? width - 1 - x : y;
        std::memcpy(output.data() + (size_t(ty) * targetWidth + tx) * 4,
                    source.data() + (size_t(y) * width + x) * 4, 4);
    }
}

bool paintRomFrame(HDC device, const RECT &client, const void *bgra,
                   unsigned width, unsigned height) {
    const LONG clientWidth = client.right - client.left;
    const LONG clientHeight = client.bottom - client.top;
    if (!bgra || !width || !height || clientWidth <= 0 || clientHeight <= 0)
        return false;
    const double scale = std::min(static_cast<double>(clientWidth) / width,
                                  static_cast<double>(clientHeight) / height);
    const int targetWidth = static_cast<int>(width * scale);
    const int targetHeight = static_cast<int>(height * scale);
    if (!targetWidth || !targetHeight) return false;

    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = static_cast<LONG>(width);
    info.bmiHeader.biHeight = -static_cast<LONG>(height);
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    // The default BLACKONWHITE mode ANDs discarded pixels when shrinking,
    // introducing black speckles into otherwise colored ROM frames.
    const int previousMode = SetStretchBltMode(device, COLORONCOLOR);
    const int lines = StretchDIBits(device, client.left + (clientWidth - targetWidth) / 2,
                  client.top + (clientHeight - targetHeight) / 2,
                  targetWidth, targetHeight, 0, 0, width, height, bgra, &info,
                  DIB_RGB_COLORS, SRCCOPY);
    if (previousMode) SetStretchBltMode(device, previousMode);
    return lines != 0 && lines != static_cast<int>(GDI_ERROR);
}

}  // namespace kiki::native::workspace
