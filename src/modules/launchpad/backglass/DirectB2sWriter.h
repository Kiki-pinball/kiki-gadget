#pragma once

#include <cstdint>
#include <string>
#include <vector>

/* Writes a static .directb2s: XML carrying one piece of artwork, embedded as
 * base64 PNG. This is the whole file format for a backglass that only shows a
 * translite -- there are no lamps, reels or animations to describe, and the
 * format has no external reference of any kind, so the result is portable to
 * any machine.
 *
 * The rules below come from reading b2sbackglassserver's own parser
 * (Forms/formBackglass.vb, LoadBackglass) rather than from other people's
 * files, because a backglass the server rejects fails with a message box and
 * no log line, which is nearly impossible to diagnose from the outside:
 *
 *   - Version is compared with the SERVER's version as a Visual Basic STRING,
 *     between MinimumDirectB2SVersion ("1.0") and B2S_VERSION_STRING. "1.2"
 *     sorts below every 2.x server, so it is always accepted; a file claiming
 *     "2.1.6" is refused outright by a 2.1.3 server.
 *   - Name, TableType, DMDType and GrillHeight are dereferenced with no null
 *     guard. Any one of them missing is a hard failure, so all four are always
 *     written.
 *   - Images/BackglassImage is the single always-lit form. Writing
 *     BackglassOffImage instead would set OnAndOffImage and hold the glass
 *     DARK until ROM lamp data lights it -- which never arrives on a table
 *     that feeds B2S nothing.
 *   - No FileName attribute is written anywhere. The server never reads it,
 *     and it is how backglasses in the wild end up carrying their author's
 *     absolute paths.
 *
 * Everything here is pure: no window, no network, no clock, no GUID source.
 * The identifiers are inputs so a test can pin them and compare bytes. */
namespace kiki::native::backglass {

using ImageBytes = std::vector<std::uint8_t>;

struct BackglassDocument {
    /* <Name Value>. Display metadata only -- B2S finds a backglass by the
     * table's filename, never by this. */
    std::wstring name;
    ImageBytes backglassPng;
    ImageBytes thumbnailPng;  // optional; omitted when empty

    /* Inert as far as the server is concerned, but the B2S Designer writes
     * them and round-trips through it read better when they are present.
     * Omitted when empty. */
    std::wstring projectGuid;
    std::wstring projectGuid2;
    std::wstring assemblyGuid;
};

/* The finished document, CRLF-terminated, ready to write as bytes. Returns an
 * empty string when there is no backglass image to embed, since a backglass
 * without artwork is never what the caller meant. */
std::string writeDirectB2s(const BackglassDocument &document);

/* A fresh GUID in the Designer's spelling (upper case, no braces), or an empty
 * string if the platform refuses one. Separated from the writer so the writer
 * itself stays deterministic. */
std::wstring newDocumentGuid();

}  // namespace kiki::native::backglass
