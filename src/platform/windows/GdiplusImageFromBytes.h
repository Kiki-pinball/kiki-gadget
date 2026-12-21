#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <gdiplus.h>
#include <shlwapi.h>

#include <memory>
#include <string>

namespace kiki::native {

/* Decodes an image held in memory into a GDI+ bitmap that owns its pixels,
 * so the bytes and the stream can go away once this returns. Null when the
 * bytes are not an image GDI+ can decode. */
inline std::unique_ptr<Gdiplus::Image> gdiplusImageFromBytes(
    const std::string &bytes) {
    if (bytes.empty()) return nullptr;
    IStream *stream = SHCreateMemStream(
        reinterpret_cast<const BYTE *>(bytes.data()),
        static_cast<UINT>(bytes.size()));
    if (!stream) return nullptr;
    std::unique_ptr<Gdiplus::Image> decoded;
    {
        std::unique_ptr<Gdiplus::Bitmap> streamed(
            Gdiplus::Bitmap::FromStream(stream));
        if (streamed && streamed->GetLastStatus() == Gdiplus::Ok) {
            const UINT width = streamed->GetWidth();
            const UINT height = streamed->GetHeight();
            std::unique_ptr<Gdiplus::Bitmap> copy(streamed->Clone(
                0, 0, static_cast<INT>(width), static_cast<INT>(height),
                PixelFormat32bppARGB));
            if (copy && copy->GetLastStatus() == Gdiplus::Ok)
                decoded = std::move(copy);
        }
    }
    stream->Release();
    return decoded;
}

}  // namespace kiki::native
