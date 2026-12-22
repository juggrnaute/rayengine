// RayEngine - a Mac's window sizes. macOS counts them in points, and a Retina screen has two pixels to each. Everything the
// engine draws and every mouse position it's given is in pixels, as on Windows.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <nvrhi/nvrhi.h>

namespace ray::mac
{
// A mouse position in points, in pixels: `points` is the window's size and `pixels` its picture's, the same way across.
inline double ToPixels(double position, int points, int pixels)
{
    return points > 0 ? position * pixels / points : position;
}

inline double ToPoints(double position, int points, int pixels)
{
    return pixels > 0 ? position * points / pixels : position;
}

// A Mac's window stores blue first, and the copy into it can't swap the colours: so the pictures do too.
inline nvrhi::Format WindowFormat(nvrhi::Format asked)
{
    switch (asked)
    {
    case nvrhi::Format::RGBA8_UNORM: return nvrhi::Format::BGRA8_UNORM;
    case nvrhi::Format::SRGBA8_UNORM: return nvrhi::Format::SBGRA8_UNORM;
    default: return asked;
    }
}
}
