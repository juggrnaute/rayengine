// RayEngine - one captured frame on disk: the training-data capture's file (docs/plans/raydenoiser.md,
// step 0; docs/capture.md). No GPU here: the frame's images arrive as bytes, as the GPU held them.
//
// The file: "RAYCAP1\n", the header's length (4 bytes, little-endian), the header as JSON, then each
// image's bytes in the header's order, each compressed on its own with zstd (or stored as they are,
// "compression": "none"). The header names each image, its size, its format (nvrhi's name for it,
// e.g. "RGBA16_FLOAT") and its bytes before and after compressing, so a reader needs nothing else:
// tools/capture/raycap.py reads it into NumPy arrays.
// Copyright (c) 2026 RayEngine contributors.

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ray
{
    struct CaptureImage
    {
        std::string name;            // e.g. "noisy_diffuse" (docs/capture.md lists them)
        uint32_t width = 0;
        uint32_t height = 0;
        std::string format;          // nvrhi's name for the texels' format, e.g. "RGBA16_FLOAT"
        uint32_t bytesPerTexel = 0;
        std::vector<uint8_t> data;   // width * height * bytesPerTexel, rows top to bottom, no padding
    };

    struct CaptureFrame
    {
        uint32_t frame = 0;          // its place in the capture's sequence
        double time = 0.0;           // the engine's clock for moving things (wind, water, clouds), seconds
        float eye[3] = { 0.f, 0.f, 0.f };       // the camera's place, metres
        float forward[3] = { 0.f, 0.f, 1.f };   // and where it looks (unit length)
        float jitter[2] = { 0.f, 0.f };         // the camera's offset within a rendered pixel this frame, pixels
        uint32_t renderSize[2] = { 0, 0 };      // the size rendered
        uint32_t outputSize[2] = { 0, 0 };      // the size shown (larger when enlarged)
        std::string kind;            // "inputs" (a frame of the sequence) or "target" (the frame added up)
        uint32_t frames = 1;         // a target: how many frames were added up
        std::string scene;           // the scene captured (its path in the project)
        std::vector<CaptureImage> images;

        [[nodiscard]] const CaptureImage* Find(const std::string& name) const;
    };

    // `compressionLevel` 0: stored as they are; otherwise zstd's level (3: quick, and most of the gain).
    [[nodiscard]] bool WriteCaptureFile(const std::filesystem::path& path, const CaptureFrame& frame, int compressionLevel = 3);
    // The header only (`images` with their names, sizes and formats but no data) when `withImages` is false.
    [[nodiscard]] bool ReadCaptureFile(const std::filesystem::path& path, CaptureFrame& frame, bool withImages = true);

    // Half floats, as the GPU keeps light (rounded to nearest; too large: infinity).
    [[nodiscard]] uint16_t CaptureFloatToHalf(float f);
    [[nodiscard]] float CaptureHalfToFloat(uint16_t h);

    // The capture's file names: inputs_00000.raycap, target_00000.raycap.
    [[nodiscard]] std::string CaptureFileName(const std::string& kind, uint32_t frame);
}
