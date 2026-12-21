#pragma once

#include "DirectB2sWriter.h"

#include <cstdint>
#include <functional>
#include <string>

/* Turning a downloaded translite into the PNG a .directb2s embeds.
 *
 * This does NOT reuse the thumbnail decoder in BackglassThumbnails.cpp, which
 * is built for previews and would quietly damage the artwork: it converts to
 * PREMULTIPLIED BGRA, which is lossy wherever the image has alpha, and it
 * refuses anything above 4096 on an edge. A backglass is stored at full size
 * and must survive the round trip untouched.
 *
 * WIC does the whole job, so the pixels are never handled here: the decoded
 * frame is handed straight to a PNG encoder. That also means webp comes in
 * for free, which matters because the library is mostly webp -- and it is why
 * embedding webp DIRECTLY is not an option, since the .NET B2S server decodes
 * through GDI+, which has no webp codec and would show nothing at all.
 *
 * Reached through CoCreateInstance alone, with the GUIDs defined locally, so
 * the executable keeps its Windows-system-imports contract without a
 * windowscodecs import -- the same convention BackglassThumbnails.cpp uses. */
namespace kiki::native::backglass {

/* Re-encodes any image WIC can decode as PNG. `maxEdge` of 0 keeps the native
 * size; otherwise the image is scaled down to fit that longest edge, which is
 * how the embedded thumbnail is made. Returns false with `error` set. */
bool transcodeToPng(const std::wstring &sourcePath, unsigned maxEdge,
                    ImageBytes *png, std::wstring *error,
                    const std::function<bool()> &cancelled = {});

/* Writes a bounded preview atomically; call on a COM-initialized worker. */
bool writeTranslitePreview(const std::wstring &sourcePath,
                          const std::wstring &destination, std::wstring *error,
                          const std::function<bool()> &cancelled = {});

}  // namespace kiki::native::backglass
