#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "TransliteImage.h"

#include <windows.h>
/* Defined in this translation unit so the factory and the PNG container are
 * reached through CoCreateInstance alone, keeping the executable free of a
 * windowscodecs import. DEFINE_GUID marks them selectany, so the copy in
 * BackglassThumbnails.cpp does not clash at link time. */
#include <initguid.h>
#include <wincodec.h>

#include <algorithm>
#include <filesystem>
#include <fstream>

namespace kiki::native::backglass {
namespace {

template <typename T>
struct ComPointer {
    T *value = nullptr;
    ~ComPointer() { if (value) value->Release(); }
    T **operator&() { return &value; }
    T *operator->() const { return value; }
    explicit operator bool() const { return value != nullptr; }
};

/* Generous next to the thumbnail decoder's 4096: a translite scan is
 * routinely 2848 wide and a future one could be larger, but something has to
 * stop a malformed header from asking for an enormous allocation. */
constexpr UINT kMaximumEdge = 16384;

bool fail(std::wstring *error, const wchar_t *text) {
    if (error) *error = text;
    return false;
}

}  // namespace

bool transcodeToPng(const std::wstring &sourcePath, unsigned maxEdge,
                    ImageBytes *png, std::wstring *error,
                    const std::function<bool()> &cancelled) {
    if (!png) return false;
    png->clear();
    if (cancelled && cancelled()) return fail(error, L"Cancelled.");

    ComPointer<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr,
                                CLSCTX_INPROC_SERVER, IID_IWICImagingFactory,
                                reinterpret_cast<void **>(&factory))))
        return fail(error, L"Windows Imaging Component is unavailable.");

    ComPointer<IWICBitmapDecoder> decoder;
    if (FAILED(factory->CreateDecoderFromFilename(
            sourcePath.c_str(), nullptr, GENERIC_READ,
            WICDecodeMetadataCacheOnDemand, &decoder)))
        return fail(error, L"Windows could not read this image. A webp needs "
                           L"Windows 10 1809 or later.");

    ComPointer<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, &frame)))
        return fail(error, L"The image has no readable frame.");

    UINT width = 0, height = 0;
    if (FAILED(frame->GetSize(&width, &height)) || !width || !height ||
        width > kMaximumEdge || height > kMaximumEdge)
        return fail(error, L"The image's dimensions are unusable.");

    /* Straight BGRA, never premultiplied: this is the artwork itself, not a
     * preview being composited onto something. */
    ComPointer<IWICFormatConverter> converter;
    if (FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(frame.value, GUID_WICPixelFormat32bppBGRA,
                                     WICBitmapDitherTypeNone, nullptr, 0.0,
                                     WICBitmapPaletteTypeCustom)))
        return fail(error, L"The image could not be converted for encoding.");

    /* The scaler, when a thumbnail was asked for. Declared out here so it
     * outlives the WriteSource call below. */
    ComPointer<IWICBitmapScaler> scaler;
    IWICBitmapSource *source = converter.value;
    UINT outWidth = width, outHeight = height;
    if (maxEdge > 0 && (width > maxEdge || height > maxEdge)) {
        const double scale =
            static_cast<double>(maxEdge) / std::max(width, height);
        outWidth = std::max<UINT>(1, static_cast<UINT>(width * scale + 0.5));
        outHeight = std::max<UINT>(1, static_cast<UINT>(height * scale + 0.5));
        if (FAILED(factory->CreateBitmapScaler(&scaler)) ||
            FAILED(scaler->Initialize(converter.value, outWidth, outHeight,
                                      WICBitmapInterpolationModeFant)))
            return fail(error, L"The image could not be resized.");
        source = scaler.value;
    }

    ComPointer<IStream> stream;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream)))
        return fail(error, L"Windows refused a memory stream for the image.");

    ComPointer<IWICBitmapEncoder> encoder;
    if (FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
        FAILED(encoder->Initialize(stream.value, WICBitmapEncoderNoCache)))
        return fail(error, L"The PNG encoder is unavailable.");

    ComPointer<IWICBitmapFrameEncode> output;
    if (FAILED(encoder->CreateNewFrame(&output, nullptr)) ||
        FAILED(output->Initialize(nullptr)) ||
        FAILED(output->SetSize(outWidth, outHeight)))
        return fail(error, L"The PNG frame could not be started.");

    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    if (cancelled && cancelled()) return fail(error, L"Cancelled.");
    if (FAILED(output->SetPixelFormat(&format)) ||
        FAILED(output->WriteSource(source, nullptr)) ||
        FAILED(output->Commit()) || FAILED(encoder->Commit()))
        return fail(error, L"The image could not be encoded as PNG.");
    if (cancelled && cancelled()) return fail(error, L"Cancelled.");

    HGLOBAL memory = nullptr;
    if (FAILED(GetHGlobalFromStream(stream.value, &memory)) || !memory)
        return fail(error, L"The encoded image could not be read back.");
    STATSTG statistics{};
    if (FAILED(stream->Stat(&statistics, STATFLAG_NONAME)) ||
        statistics.cbSize.QuadPart > GlobalSize(memory))
        return fail(error, L"The encoded image size could not be read.");
    const SIZE_T size = static_cast<SIZE_T>(statistics.cbSize.QuadPart);
    const void *bytes = GlobalLock(memory);
    if (!bytes || size == 0) {
        if (bytes) GlobalUnlock(memory);
        return fail(error, L"The encoded image was empty.");
    }
    png->assign(static_cast<const std::uint8_t *>(bytes),
                static_cast<const std::uint8_t *>(bytes) + size);
    GlobalUnlock(memory);
    return true;
}

bool writeTranslitePreview(const std::wstring &sourcePath,
                          const std::wstring &destination, std::wstring *error,
                          const std::function<bool()> &cancelled) {
    ImageBytes png;
    if (!transcodeToPng(sourcePath, 300, &png, error, cancelled)) return false;
    std::error_code failure;
    const std::filesystem::path target(destination);
    std::filesystem::create_directories(target.parent_path(), failure);
    if (failure) return fail(error, L"The preview cache is unavailable.");
    const std::wstring partial = destination + L"." +
        std::to_wstring(GetCurrentProcessId()) + L"." +
        std::to_wstring(GetCurrentThreadId()) + L".download";
    std::ofstream output(std::filesystem::path(partial), std::ios::binary);
    output.write(reinterpret_cast<const char *>(png.data()),
                 static_cast<std::streamsize>(png.size()));
    output.close();
    const bool stopped = cancelled && cancelled();
    const bool published = !output.fail() && !stopped &&
        MoveFileExW(partial.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING);
    if (!published) {
        DeleteFileW(partial.c_str());
        return fail(error, stopped ? L"Cancelled." : L"The preview could not be saved.");
    }
    return true;
}

}  // namespace kiki::native::backglass
