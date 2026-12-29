// RayEngine - MP4s on Windows, with Media Foundation's H.264 encoder (the graphics card's when it has one): VideoWriter.h.
// Copyright (c) 2026 RayEngine contributors.

#ifdef _WIN32

#include "video/VideoWriter.h"

#include "project/AssetMeta.h"   // ToUtf8

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <codecapi.h>

#include <cstdio>

namespace ray
{
    namespace
    {
        template <typename T>
        struct Held   // (a COM object, let go at the end)
        {
            T* object = nullptr;
            Held() = default;
            Held(const Held&) = delete;
            Held& operator=(const Held&) = delete;
            ~Held() { Drop(); }
            void Drop()
            {
                if (object)
                    object->Release();
                object = nullptr;
            }
            T* operator->() const { return object; }
        };

        std::string Failed(const char* what, HRESULT result)
        {
            char text[160];
            std::snprintf(text, sizeof text, "%s (Windows error 0x%08X)", what, unsigned(result));
            return text;
        }

        class MovieWriter final : public VideoWriter
        {
        public:
            explicit MovieWriter(const VideoFormat& format) : m_format(format) {}
            ~MovieWriter() override
            {
                m_writer.Drop();
                if (m_started)
                    MFShutdown();
                if (m_com)
                    CoUninitialize();
            }

            bool Open(const std::filesystem::path& file, std::string& error)
            {
                // (Already started another way on this thread: its way is fine, and it isn't ours to end.)
                m_com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
                HRESULT result = MFStartup(MF_VERSION, MFSTARTUP_LITE);
                if (FAILED(result))
                {
                    error = Failed("Windows' video support didn't start: on an N edition of Windows, install the Media Feature Pack", result);
                    return false;
                }
                m_started = true;
                // The graphics card's encoder; then, if that can't take this size, Windows' own.
                result = Begin(file, true);
                if (FAILED(result))
                    result = Begin(file, false);
                if (FAILED(result))
                {
                    error = Failed("Windows' video encoder wouldn't start: try a smaller Size, or Pictures", result);
                    return false;
                }
                return true;
            }

            bool Add(const uint8_t* rgba, size_t pitch, std::string& error) override
            {
                const DWORD luma = m_format.width * m_format.height, bytes = luma + luma / 2;
                Held<IMFMediaBuffer> buffer;
                Held<IMFSample> sample;
                BYTE* data = nullptr;
                HRESULT result = MFCreateMemoryBuffer(bytes, &buffer.object);
                if (SUCCEEDED(result))
                    result = buffer->Lock(&data, nullptr, nullptr);
                if (SUCCEEDED(result))
                {
                    ToNv12(rgba, pitch, m_format.width, m_format.height, data, m_format.width, data + luma, m_format.width);
                    buffer->Unlock();
                    result = buffer->SetCurrentLength(bytes);
                }
                if (SUCCEEDED(result))
                    result = MFCreateSample(&sample.object);
                if (SUCCEEDED(result))
                    result = sample->AddBuffer(buffer.object);
                // (Each picture's time from its number, so 1/30 s never adds up to a drift. In 100 ns units.)
                const LONGLONG start = LONGLONG(m_next * 10000000ull / m_format.frameRate);
                const LONGLONG end = LONGLONG((m_next + 1) * 10000000ull / m_format.frameRate);
                if (SUCCEEDED(result))
                    result = sample->SetSampleTime(start);
                if (SUCCEEDED(result))
                    result = sample->SetSampleDuration(end - start);
                if (SUCCEEDED(result))
                    result = m_writer->WriteSample(m_stream, sample.object);
                if (FAILED(result))
                {
                    error = Failed("Windows' video encoder stopped", result);
                    return false;
                }
                ++m_next;
                return true;
            }

            bool Finish(std::string& error) override
            {
                const HRESULT result = m_writer->Finalize();
                m_writer.Drop();
                if (FAILED(result))
                    error = Failed("the video couldn't be finished", result);
                return SUCCEEDED(result);
            }

        private:
            HRESULT Begin(const std::filesystem::path& file, bool hardware)
            {
                m_writer.Drop();
                Held<IMFAttributes> settings;
                HRESULT result = MFCreateAttributes(&settings.object, 2);
                if (SUCCEEDED(result))
                    result = settings->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, hardware ? TRUE : FALSE);
                if (SUCCEEDED(result))   // (as fast as the pictures come, not at the speed they'd play)
                    result = settings->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);
                if (SUCCEEDED(result))
                    result = MFCreateSinkWriterFromURL(file.c_str(), nullptr, settings.object, &m_writer.object);
                Held<IMFMediaType> out, in;
                if (SUCCEEDED(result))
                    result = MakeType(MFVideoFormat_H264, out);
                if (SUCCEEDED(result))
                    result = out->SetUINT32(MF_MT_AVG_BITRATE, MovieBitRate(m_format));
                if (SUCCEEDED(result))
                    result = out->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High);
                if (SUCCEEDED(result))
                    result = m_writer->AddStream(out.object, &m_stream);
                if (SUCCEEDED(result))
                    result = MakeType(MFVideoFormat_NV12, in);
                if (SUCCEEDED(result))
                    result = in->SetUINT32(MF_MT_DEFAULT_STRIDE, m_format.width);
                if (SUCCEEDED(result))
                    result = m_writer->SetInputMediaType(m_stream, in.object, nullptr);
                if (SUCCEEDED(result))
                    result = m_writer->BeginWriting();
                if (FAILED(result))
                    m_writer.Drop();
                return result;
            }

            HRESULT MakeType(const GUID& subtype, Held<IMFMediaType>& type) const
            {
                HRESULT result = MFCreateMediaType(&type.object);
                if (SUCCEEDED(result))
                    result = type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
                if (SUCCEEDED(result))
                    result = type->SetGUID(MF_MT_SUBTYPE, subtype);
                if (SUCCEEDED(result))
                    result = type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
                if (SUCCEEDED(result))
                    result = MFSetAttributeSize(type.object, MF_MT_FRAME_SIZE, m_format.width, m_format.height);
                if (SUCCEEDED(result))
                    result = MFSetAttributeRatio(type.object, MF_MT_FRAME_RATE, m_format.frameRate, 1);
                if (SUCCEEDED(result))
                    result = MFSetAttributeRatio(type.object, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
                // (How ToNv12 made the colours, so players undo the same.)
                if (SUCCEEDED(result))
                    result = type->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
                if (SUCCEEDED(result))
                    result = type->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709);
                if (SUCCEEDED(result))
                    result = type->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709);
                if (SUCCEEDED(result))
                    result = type->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
                return result;
            }

            VideoFormat m_format;
            Held<IMFSinkWriter> m_writer;
            DWORD m_stream = 0;
            unsigned long long m_next = 0;
            bool m_started = false;
            bool m_com = false;
        };
    }

    bool CanWriteMovies()
    {
        // (Not on an N edition of Windows without its Media Feature Pack. The engine links to these two only when they're called: /DELAYLOAD.)
        static const bool found = LoadLibraryW(L"mfplat.dll") != nullptr && LoadLibraryW(L"mfreadwrite.dll") != nullptr;
        return found;
    }

    std::unique_ptr<VideoWriter> MakeMovieWriter(const std::filesystem::path& file, const VideoFormat& format, std::string& error)
    {
        if (!CanWriteMovies())
        {
            error = "this Windows has no video support: install its Media Feature Pack (Settings > Optional features), or record Pictures";
            return nullptr;
        }
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        if (ec)
        {
            error = "couldn't make the folder " + ToUtf8(file.parent_path()) + " (" + ec.message() + ")";
            return nullptr;
        }
        auto writer = std::make_unique<MovieWriter>(format);
        if (!writer->Open(file, error))
            return nullptr;
        return writer;
    }
}

#endif
