// RayEngine - reading an EXR picture's first channel (assets/ExrImage.h).
// Copyright (c) 2026 RayEngine contributors.

#include "assets/ExrImage.h"

#include <tinyexr.h>

#include <cstdlib>

namespace ray
{
    bool DecodeExrFirstChannel(const std::vector<uint8_t>& bytes, int& width, int& height, std::vector<float>& values, std::string& error)
    {
        width = height = 0;
        values.clear();
        // (An EXR starts with its magic number: 0x76, 0x2f, 0x31, 0x01.)
        if (bytes.size() < 4 || bytes[0] != 0x76 || bytes[1] != 0x2f || bytes[2] != 0x31 || bytes[3] != 0x01)
        {
            error = "it isn't an EXR file";
            return false;
        }
        float* rgba = nullptr;
        const char* message = nullptr;
        if (LoadEXRFromMemory(&rgba, &width, &height, bytes.data(), bytes.size(), &message) != TINYEXR_SUCCESS || !rgba)
        {
            error = std::string("can't read it as an EXR (") + (message ? message : "unknown reason")
                + "; DWAA, DWAB and B44 compression aren't read: save it with ZIP, PIZ or none)";
            if (message)
                FreeEXRErrorMessage(message);
            std::free(rgba);
            return false;
        }
        values.resize(size_t(width) * size_t(height));
        for (size_t i = 0; i < values.size(); ++i)
            values[i] = rgba[i * 4];
        std::free(rgba);
        return true;
    }
}
