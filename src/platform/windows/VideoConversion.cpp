#include "VideoConversionDetail.h"
#include "VideoConversion.h"
#include <codecapi.h>
#include <algorithm>
#include <filesystem>
#include <stdexcept>

namespace kiki::native::video_conversion {
namespace {
using namespace detail;
struct ConversionFailure { HRESULT code; const wchar_t *phase; };
void check(HRESULT result, const wchar_t *phase) {
    if (FAILED(result)) throw ConversionFailure{result, phase};
}
struct OutputFile {
    std::wstring path;
    bool keep = false;
    ~OutputFile() { if (!keep && !path.empty()) DeleteFileW(path.c_str()); }
};
std::wstring explanation(const ConversionFailure &failure) {
    wchar_t code[16]; swprintf(code, 16, L"0x%08lX", static_cast<unsigned long>(failure.code));
    std::wstring result = L"Windows could not " + std::wstring(failure.phase) + L" (" + code + L"). ";
    if (failure.code == HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND) || failure.code == MF_E_TOPO_CODEC_NOT_FOUND)
        result += L"The required Windows media component or codec is unavailable. On Windows N, install Microsoft's Media Feature Pack. ";
    result += L"Your original video and installed topper were kept. You can also choose a non-fragmented H.264 MP4.";
    return result;
}
void cancelled(const Progress &progress, unsigned percent) {
    if (progress && !progress(percent)) throw ConversionFailure{HRESULT_FROM_WIN32(ERROR_CANCELLED), L"finish conversion"};
}
}

bool convert(const std::wstring &input, const std::wstring &output,
             const Progress &progress, std::wstring *error) {
    if (error) error->clear();
    OutputFile partial;
    try {
        std::error_code fsError;
        if (!std::filesystem::path(input).is_absolute() || !std::filesystem::is_regular_file(input, fsError) ||
            !std::filesystem::path(output).is_absolute())
            throw ConversionFailure{E_INVALIDARG, L"open the local video"};
        cancelled(progress, 0);
        MediaFoundation mf;
        check(mf.start(), L"start its media converter");
        Com<IMFAttributes> attributes;
        check(mf.attributes(attributes.put(), 2), L"prepare video decoding");
        check(attributes->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE), L"prepare video decoding");
        Com<IMFSourceReader> reader;
        check(mf.reader(input.c_str(), attributes.get(), reader.put()), L"open this video format");
        check(reader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE), L"select the video track");
        check(reader->SetStreamSelection(MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE), L"select the video track");
        Com<IMFMediaType> requested, decoded;
        check(mf.mediaType(requested.put()), L"prepare video decoding");
        check(requested->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video), L"prepare video decoding");
        check(requested->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12), L"prepare video decoding");
        check(reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, requested.get()), L"decode this video's codec");
        check(reader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, decoded.put()), L"read the video dimensions");
        UINT32 width = 0, height = 0, fpsN = 0, fpsD = 0;
        check(MFGetAttributeSize(decoded.get(), MF_MT_FRAME_SIZE, &width, &height), L"read the video dimensions");
        check(MFGetAttributeRatio(decoded.get(), MF_MT_FRAME_RATE, &fpsN, &fpsD), L"read the video frame rate");
        if (!width || !height || (width % 2) || (height % 2) || width > 8192 || height > 8192 || !fpsN || !fpsD)
            throw ConversionFailure{MF_E_INVALIDMEDIATYPE, L"convert these video dimensions or frame rate"};
        UINT32 interlace = MFVideoInterlace_Unknown;
        decoded->GetUINT32(MF_MT_INTERLACE_MODE, &interlace);
        if (interlace != MFVideoInterlace_Progressive && interlace != MFVideoInterlace_Unknown)
            throw ConversionFailure{MF_E_INVALIDMEDIATYPE, L"convert interlaced video"};
        const LONGLONG frameDuration = 10000000LL * fpsD / fpsN;
        PROPVARIANT duration; PropVariantInit(&duration);
        LONGLONG total = 0;
        if (SUCCEEDED(reader->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &duration)) && duration.vt == VT_UI8)
            total = static_cast<LONGLONG>(duration.uhVal.QuadPart);
        PropVariantClear(&duration);

        Com<IMFMediaType> encoded;
        check(mf.mediaType(encoded.put()), L"prepare H.264 encoding");
        check(encoded->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video), L"prepare H.264 encoding");
        check(encoded->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264), L"prepare H.264 encoding");
        check(encoded->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_Base), L"select H.264 Baseline");
        check(encoded->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive), L"prepare H.264 encoding");
        const auto bitrate = static_cast<UINT32>(std::clamp<double>(double(width) * height * fpsN / fpsD * .20, 2000000, 40000000));
        check(encoded->SetUINT32(MF_MT_AVG_BITRATE, bitrate), L"set the conversion quality");
        check(MFSetAttributeSize(encoded.get(), MF_MT_FRAME_SIZE, width, height), L"preserve the video dimensions");
        check(MFSetAttributeRatio(encoded.get(), MF_MT_FRAME_RATE, fpsN, fpsD), L"preserve the video frame rate");
        UINT32 aspectN = 1, aspectD = 1;
        MFGetAttributeRatio(decoded.get(), MF_MT_PIXEL_ASPECT_RATIO, &aspectN, &aspectD);
        check(MFSetAttributeRatio(encoded.get(), MF_MT_PIXEL_ASPECT_RATIO, aspectN, aspectD), L"preserve the video aspect ratio");

        // Claim an unused destination before asking Windows to create its MP4.
        HANDLE reserved = CreateFileW(output.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (reserved == INVALID_HANDLE_VALUE) throw ConversionFailure{HRESULT_FROM_WIN32(GetLastError()), L"create the converted copy"};
        CloseHandle(reserved); partial.path = output;
        Com<IMFSinkWriter> writer;
        Com<IMFAttributes> writerAttributes;
        check(mf.attributes(writerAttributes.put(), 2), L"prepare the MP4 writer");
        check(writerAttributes->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4), L"select the MP4 container");
        // Use the inbox software encoder, whose Baseline profile has no B-frames.
        check(writerAttributes->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, FALSE), L"select the Windows encoder");
        check(mf.writer(output.c_str(), nullptr, writerAttributes.get(), writer.put()), L"create the MP4 writer");
        DWORD stream = 0;
        check(writer->AddStream(encoded.get(), &stream), L"add the H.264 video track");
        check(writer->SetInputMediaType(stream, decoded.get(), nullptr), L"start H.264 encoding");
        check(writer->BeginWriting(), L"start writing the converted video");
        LONGLONG first = -1;
        unsigned frames = 0, percent = 0;
        while (true) {
            cancelled(progress, percent);
            DWORD flags = 0; LONGLONG time = 0;
            Com<IMFSample> sample;
            check(reader->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nullptr, &flags, &time, sample.put()), L"decode this video");
            if (flags & MF_SOURCE_READERF_ERROR) throw ConversionFailure{E_FAIL, L"decode this video"};
            if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {
                Com<IMFMediaType> changed;
                check(reader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, changed.put()), L"read a changed video format");
                UINT32 changedWidth = 0, changedHeight = 0;
                MFGetAttributeSize(changed.get(), MF_MT_FRAME_SIZE, &changedWidth, &changedHeight);
                if (changedWidth != width || changedHeight != height)
                    throw ConversionFailure{MF_E_INVALIDMEDIATYPE, L"convert a video that changes dimensions"};
                check(writer->SetInputMediaType(stream, changed.get(), nullptr), L"adapt the decoded video format");
            }
            if (sample.get()) {
                if (first < 0) first = time;
                check(sample->SetSampleTime(std::max<LONGLONG>(0, time - first)), L"preserve video timing");
                LONGLONG length = 0;
                if (FAILED(sample->GetSampleDuration(&length)) || length <= 0)
                    check(sample->SetSampleDuration(frameDuration), L"preserve video timing");
                check(writer->WriteSample(stream, sample.get()), L"encode the video frame");
                ++frames;
                percent = total > 0 ? static_cast<unsigned>(std::clamp<LONGLONG>((time - first) * 100 / total, 0, 99)) : 0;
                cancelled(progress, percent);
            }
            if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
        }
        if (!frames) throw ConversionFailure{MF_E_INVALID_FILE_FORMAT, L"find video frames in this file"};
        cancelled(progress, 99);
        check(writer->Finalize(), L"finish the converted MP4");
        cancelled(progress, 100);
        partial.keep = true;
        return true;
    } catch (const ConversionFailure &failure) {
        if (error) *error = failure.code == HRESULT_FROM_WIN32(ERROR_CANCELLED)
            ? L"Conversion cancelled. Your original video and installed topper were kept."
            : explanation(failure);
    } catch (const std::exception &) {
        if (error) *error = L"The video could not be converted. Your original video and installed topper were kept.";
    }
    return false;
}
} // namespace kiki::native::video_conversion
