// Standalone fixture generator. The player never loads this code or an encoder.
// clang++ -std=c++17 -O2 -fno-exceptions -municode tests/sample.cpp -o build/sample.exe -lmfreadwrite -lmfplat -lmfuuid -lole32
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <cstdio>
#include <cwchar>

using Microsoft::WRL::ComPtr;

#define CHECK(call) do { HRESULT hr_ = (call); if (FAILED(hr_)) { \
    std::fprintf(stderr, "%s failed (0x%08lX)\n", #call, (DWORD)hr_); return hr_; \
} } while (false)

struct Video {
    unsigned width = 1280, height = 720, fps = 30;

    HRESULT format(IMFMediaType* type, REFGUID subtype) const {
        CHECK(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
        CHECK(type->SetGUID(MF_MT_SUBTYPE, subtype));
        CHECK(type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive));
        CHECK(MFSetAttributeSize(type, MF_MT_FRAME_SIZE, width, height));
        CHECK(MFSetAttributeRatio(type, MF_MT_FRAME_RATE, fps, 1));
        CHECK(MFSetAttributeRatio(type, MF_MT_PIXEL_ASPECT_RATIO, 1, 1));
        return S_OK;
    }

    // A bright band sweeps across a two-tone checkerboard once per loop.
    // Generate NV12 directly so no RGB conversion filter is required.
    void draw(BYTE* dst, unsigned frame) const {
        const unsigned offset = width * frame / (fps * 3);
        for (unsigned y = 0; y < height; ++y) {
            for (unsigned x = 0; x < width; ++x) {
                const unsigned phase = (x + width - offset) % width;
                const bool light = ((x / 64) ^ (y / 64)) & 1;
                *dst++ = phase < width / 12 ? 220 : (light ? 108 : 68);
            }
        }
        for (unsigned y = 0; y < height / 2; ++y) {
            for (unsigned x = 0; x < width; x += 2) {
                *dst++ = y < height / 4 ? 160 : 106;
                *dst++ = y < height / 4 ? 100 : 158;
            }
        }
    }
};

static HRESULT encode(const wchar_t* path, Video video) {
    ComPtr<IMFSinkWriter> writer;
    ComPtr<IMFMediaType> input, output;
    CHECK(MFCreateSinkWriterFromURL(path, nullptr, nullptr, &writer));
    CHECK(MFCreateMediaType(&output));
    CHECK(video.format(output.Get(), MFVideoFormat_H264));
    const DWORD pixels = video.width * video.height;
    CHECK(output->SetUINT32(MF_MT_AVG_BITRATE, pixels * video.fps / 8));
    DWORD stream;
    CHECK(writer->AddStream(output.Get(), &stream));
    CHECK(MFCreateMediaType(&input));
    CHECK(video.format(input.Get(), MFVideoFormat_NV12));
    CHECK(writer->SetInputMediaType(stream, input.Get(), nullptr));
    CHECK(writer->BeginWriting());

    const DWORD size = pixels * 3 / 2;
    for (unsigned i = 0; i < video.fps * 3; ++i) {
        ComPtr<IMFMediaBuffer> buffer;
        ComPtr<IMFSample> sample;
        CHECK(MFCreateMemoryBuffer(size, &buffer));
        BYTE* data;
        CHECK(buffer->Lock(&data, nullptr, nullptr));
        video.draw(data, i);
        CHECK(buffer->Unlock());
        CHECK(buffer->SetCurrentLength(size));
        CHECK(MFCreateSample(&sample));
        CHECK(sample->AddBuffer(buffer.Get()));
        // Difference of adjacent timestamps avoids rounding drift at 30/60 fps.
        const LONGLONG time = i * 10000000LL / video.fps;
        CHECK(sample->SetSampleTime(time));
        CHECK(sample->SetSampleDuration((i + 1) * 10000000LL / video.fps - time));
        CHECK(writer->WriteSample(stream, sample.Get()));
    }
    CHECK(writer->Finalize());
    return S_OK;
}

static unsigned number(const wchar_t* text) {
    wchar_t* end;
    unsigned value = std::wcstoul(text, &end, 10);
    return *end ? 0 : value;
}

int wmain(int argc, wchar_t** argv) {
    Video video;
    if (argc == 5) video = {number(argv[2]), number(argv[3]), number(argv[4])};
    if ((argc != 2 && argc != 5) || video.width < 64 || video.width > 4096 ||
        video.height < 64 || video.height > 2304 || (video.width | video.height) & 1 ||
        video.fps < 1 || video.fps > 60) {
        std::fprintf(stderr, "Usage: sample.exe output.mp4 [even-width even-height fps]\n");
        return 2;
    }
    CHECK(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    HRESULT hr = MFStartup(MF_VERSION);
    if (SUCCEEDED(hr)) {
        hr = encode(argv[1], video);
        MFShutdown();
    }
    CoUninitialize();
    return FAILED(hr) ? 1 : 0;
}
