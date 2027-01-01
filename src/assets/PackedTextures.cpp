// RayEngine - pictures packed inside a mesh file.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/PackedTextures.h"

#include "assets/TextureCompress.h"
#include "project/AssetMeta.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace fs = std::filesystem;

namespace ray
{
    namespace
    {
        std::string Lower(std::string s)
        {
            for (char& c : s)
                c = char(std::tolower(static_cast<unsigned char>(c)));
            return s;
        }

        // The extensions a name may have that are a picture's (anything else after a dot is part of the name:
        // "Metal.001").
        bool IsPictureExtension(const std::string& extension)
        {
            for (const char* e : { ".png", ".jpg", ".jpeg", ".tga", ".dds", ".bmp", ".webp", ".psd", ".exr", ".hdr", ".tif", ".tiff", ".ktx2" })
                if (extension == e)
                    return true;
            return false;
        }
    }

    bool ReadPackedTextures(const fs::path& path, std::vector<EmbeddedTexture>& textures, std::string& error)
    {
        textures.clear();
        const std::string extension = Lower(ToUtf8(path.extension()));
        if (extension == ".fbx")
            return ReadPackedTexturesFbx(path, textures, error);
        if (extension == ".gltf" || extension == ".glb")
            return ReadPackedTexturesGltf(path, textures, error);
        return true;
    }

    std::string PictureExtension(const std::vector<uint8_t>& bytes)
    {
        auto starts = [&](const char* mark, size_t length, size_t at = 0) {
            return bytes.size() >= at + length && std::memcmp(bytes.data() + at, mark, length) == 0;
        };
        if (starts("\x89PNG\r\n\x1a\n", 8)) return ".png";
        if (starts("\xff\xd8\xff", 3)) return ".jpg";
        if (starts("DDS ", 4)) return ".dds";
        if (starts("RIFF", 4) && starts("WEBP", 4, 8)) return ".webp";
        if (starts("8BPS", 4)) return ".psd";
        if (starts("\x76\x2f\x31\x01", 4)) return ".exr";
        if (starts("#?", 2)) return ".hdr";
        if (starts("II*\0", 4) || starts("MM\0*", 4)) return ".tif";
        if (starts("\xabKTX 20\xbb", 8)) return ".ktx2";
        if (starts("BM", 2)) return ".bmp";
        return {};
    }

    std::string PackedTextureName(const std::string& wanted, const std::vector<uint8_t>& bytes)
    {
        std::string name = wanted.substr(wanted.find_last_of("/\\") + 1);   // (npos + 1 is 0)
        for (char& c : name)
            if (std::strchr("<>:\"/\\|?*", c) || static_cast<unsigned char>(c) < 32)
                c = '-';
        std::string extension;
        if (const size_t dot = name.find_last_of('.'); dot != std::string::npos && IsPictureExtension(Lower(name.substr(dot))))
        {
            extension = Lower(name.substr(dot));
            name.resize(dot);
        }
        while (!name.empty() && (name.back() == '.' || name.back() == ' '))
            name.pop_back();
        while (!name.empty() && name.front() == '.')
            name.erase(name.begin());
        // (Names Windows keeps for devices.)
        const std::string low = Lower(name.substr(0, name.find('.')));
        const bool numbered = low.size() == 4 && (low.rfind("com", 0) == 0 || low.rfind("lpt", 0) == 0) && std::isdigit(static_cast<unsigned char>(low[3]));
        if (numbered || low == "con" || low == "prn" || low == "aux" || low == "nul")
            name = "_" + name;
        if (name.empty())
            name = "Texture";
        const std::string really = PictureExtension(bytes);
        if (!really.empty() && !(really == ".jpg" && extension == ".jpeg") && !(really == ".tif" && extension == ".tiff"))
            extension = really;
        return name + (extension.empty() ? ".tga" : extension);   // (the one kind with no mark of its own)
    }

    std::string PackedTexturesNote(const fs::path& meshFile, const std::vector<std::string>& names)
    {
        if (names.empty())
            return {};
        // Unpacked already: in the folder UnpackTextures makes, or where the layout or the maker put them.
        const fs::path folder = meshFile.parent_path();
        std::error_code ec;
        for (const std::string& name : names)
            for (const fs::path& place : { folder / FromUtf8(ToUtf8(meshFile.stem()) + " Textures"), folder, folder / "Textures", folder.parent_path() / "Textures" })
                if (fs::exists(place / FromUtf8(name), ec))
                    return {};
        return std::to_string(names.size()) + (names.size() == 1 ? " texture is" : " textures are") + " packed inside this file, so its "
            "materials come in plain. Right-click its folder > Import Assets... unpacks them and makes its materials.";
    }
}
