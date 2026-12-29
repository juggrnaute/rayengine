// RayEngine - writing a film's pictures as they're made (docs/plans/video.md): numbered PNGs anywhere, or an MP4 (H.264) with the system's own
// encoder: Media Foundation on Windows, AVFoundation on a Mac. Nothing of anyone's encoder ships with the engine.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace ray
{
    struct VideoFormat
    {
        uint32_t width = 0;        // even numbers: H.264 holds colour at half size
        uint32_t height = 0;
        uint32_t frameRate = 30;
    };

    class VideoWriter
    {
    public:
        virtual ~VideoWriter() = default;
        // The next picture: 4 bytes a pixel (RGBA, sRGB-encoded as shown), `pitch` bytes a row.
        virtual bool Add(const uint8_t* rgba, size_t pitch, std::string& error) = 0;
        // Finished: the file made playable. Without it (a cancelled film), an MP4 is not.
        virtual bool Finish(std::string& error) = 0;
    };

    // Can this system write an MP4?
    [[nodiscard]] bool CanWriteMovies();
    // An MP4 at `file` (its folder made if needed). Null with `error` saying why.
    std::unique_ptr<VideoWriter> MakeMovieWriter(const std::filesystem::path& file, const VideoFormat& format, std::string& error);
    // Pictures in a folder of their own: 00000.png, 00001.png and on.
    std::unique_ptr<VideoWriter> MakePictureWriter(const std::filesystem::path& folder, const VideoFormat& format, std::string& error);

    // The user's Videos folder's "RayEngine" folder (a Mac's Movies). Empty if none can be found.
    std::filesystem::path VideoFolder();
    // Bits a second for a film that keeps its grain and fine detail: a master to cut and upload, not a small file.
    [[nodiscard]] uint32_t MovieBitRate(const VideoFormat& format);
    // A picture as the encoders take it (NV12): brightness for each pixel, then colour for each 2 x 2, in BT.709's video range (16 to 235).
    // Converted here, not by the system, so the colours are the same everywhere. `lumaPitch` and `chromaPitch`: bytes a row of each.
    void ToNv12(const uint8_t* rgba, size_t pitch, uint32_t width, uint32_t height, uint8_t* luma, size_t lumaPitch, uint8_t* chroma, size_t chromaPitch);
}
