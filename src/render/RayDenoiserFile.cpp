// RayEngine - RayDenoiser's files, read and checked without a GPU.
// Copyright (c) 2026 RayEngine contributors.

#include "render/RayDenoiserFile.h"
#include <cstdio>
#include <limits>

#include <bit>
#include <json/json.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>

namespace ray
{
    namespace
    {
        // The .rdnn file: "RDNN", its version (1), the header's length, the header (JSON), then the data from the
        // next multiple of 256 bytes. tools/denoiser/export_engine.py writes it; the header's fields are described
        // there and in docs/plans/raydenoiser-engine.md.
        constexpr char kMagic[4] = { 'R', 'D', 'N', 'N' };
        constexpr uint32_t kVersion = 1;

        uint32_t ReadU32(const std::vector<uint8_t>& b, size_t at)
        {
            uint32_t v;
            std::memcpy(&v, b.data() + at, 4);
            return v;
        }

    }

    uint32_t RayDenoiserLayer::InPadded() const
    {
        uint32_t sum = 0;
        for (const RayDenoiserPart& p : parts)
            sum += p.padded;
        return sum;
    }

    std::string ParseRayDenoiserFile(const std::vector<uint8_t>& bytes, RayDenoiserFile& file)
    {
        file = {};
        if (bytes.size() < 12 || std::memcmp(bytes.data(), kMagic, 4) != 0)
            return "not a RayDenoiser network file (made by tools/denoiser/export_engine.py)";
        if (ReadU32(bytes, 4) != kVersion)
            return "a RayDenoiser network file of version " + std::to_string(ReadU32(bytes, 4)) + ", not " +
                   std::to_string(kVersion) + ": export it again with this version's tools/denoiser/export_engine.py";
        const uint32_t headerBytes = ReadU32(bytes, 8);
        if (12ull + headerBytes > bytes.size())
            return "the file is cut short (its header)";
        const size_t dataStart = (12 + size_t(headerBytes) + 255) / 256 * 256;
        if (dataStart > bytes.size())
            return "the file is cut short (its data)";

        Json::Value root;
        {
            Json::CharReaderBuilder builder;
            std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
            std::string errors;
            const char* begin = reinterpret_cast<const char*>(bytes.data() + 12);
            if (!reader->parse(begin, begin + headerBytes, &root, &errors))
                return "its header doesn't read: " + errors;
        }
        file.source = root.get("source", "").asString();
        file.step = root.get("step", 0).asInt();
        for (const Json::Value& v : root["options"])
        {
            file.options.push_back(v.asString());
            file.countKeep = file.countKeep || v.asString() == "count_keep";
            file.couple = file.couple || v.asString() == "couple";
        }
        for (const Json::Value& v : root["inputs"])
            file.inputs.push_back(v.asString());
        file.inputChannels = root.get("input_channels", 0).asUInt();
        file.inputPadded = root.get("input_padded", 0).asUInt();
        file.fullInputChannels = root.get("full_input_channels", 0).asUInt();
        if (root.isMember("input_mask") && root["input_mask"].size() == 2)
        {
            file.inputMask[0] = root["input_mask"][0].asUInt();
            file.inputMask[1] = root["input_mask"][1].asUInt();
        }
        file.memory = root.get("memory", 0).asUInt();
        file.blend = root.get("blend", false).asBool();
        file.keepCap = root.get("keep_cap", 0.95).asFloat();
        file.historyLength = root.get("history_length", false).asBool();
        file.closestDepth = root.get("closest_depth", false).asBool();
        file.surfaceInputs = root.get("surface_inputs", false).asBool();
        file.demod = root.get("demod", false).asBool();
        file.footprint = root.get("footprint", false).asBool();
        file.specularHistory = root.get("specular_history", false).asBool();
        file.blindEstimate = root.get("blind_estimate", false).asBool();
        file.jittered = root.get("jittered", false).asBool();
        file.trustShare = root.get("trust_share", false).asBool();
        file.lightBlend = root.get("light_blend", false).asBool();
        file.crossover = root.get("crossover", false).asBool();
        file.rawMean = root.get("raw_mean", false).asBool();
        if (root["keep_age"].isArray() && root["keep_age"].size() == 2)
        {
            file.keepAge[0] = root["keep_age"][0].asFloat();
            file.keepAge[1] = root["keep_age"][1].asFloat();
        }
        const uint32_t expected = 16 + file.memory + (file.historyLength ? 2 : 0) + (file.surfaceInputs ? 3 : 0) +
                                  (file.footprint ? 2 : 0) + (file.specularHistory ? 6 : 0) + (file.rawMean ? 4 : 0);
        // (A file whose export dropped the inputs a blind network reads as zero: its option's channel counts are the
        // full layout's; the stored ones are the kept channels, in order.)
        const uint32_t full = file.fullInputChannels ? file.fullInputChannels : file.inputChannels;
        if (file.fullInputChannels)
        {
            const uint32_t kept = uint32_t(std::popcount(file.inputMask[0]) + std::popcount(file.inputMask[1]));
            if (!file.blindEstimate || kept != file.inputChannels || file.fullInputChannels > 48 ||
                file.fullInputChannels < file.inputChannels ||
                (file.fullInputChannels < 64 && ((uint64_t(file.inputMask[1]) << 32 | file.inputMask[0]) >> file.fullInputChannels) != 0))
                return "its dropped inputs don't add up (input_mask keeps " + std::to_string(kept) + " of " +
                       std::to_string(file.fullInputChannels) + ", it stores " + std::to_string(file.inputChannels) +
                       "; only a blind_estimate network drops any)";
        }
        if (file.rawMean && (!file.demod || file.memory != 8 || full != expected))
            return "its option raw_mean averages demod's light: it needs demod, 8 memory channels and " +
                   std::to_string(expected) + " inputs (it has " + std::to_string(full) + ")";
        if (file.historyLength && (!file.blend || file.memory != 8 || full != expected))
            return "its option history_length needs the blend, 8 memory channels and " + std::to_string(expected) +
                   " inputs (it has " + std::to_string(full) + ")";
        if (file.surfaceInputs && (file.memory != 8 || full != expected))
            return "its option surface_inputs needs 8 memory channels and " + std::to_string(expected) + " inputs (it has " +
                   std::to_string(full) + ")";
        if (file.footprint && (file.memory != 8 || full != expected))
            return "its option footprint_inputs needs 8 memory channels and " + std::to_string(expected) + " inputs (it has " +
                   std::to_string(full) + ")";
        if (file.specularHistory && (file.memory != 8 || !file.blend || full != expected))
            return "its option specular_history needs the blend, 8 memory channels and " + std::to_string(expected) +
                   " inputs (it has " + std::to_string(full) + ")";
        if (file.inputPadded > 48)
            return "its stored inputs (" + std::to_string(file.inputPadded) + ") are more than the 48 the engine packs";
        if (file.blindEstimate && !file.blend)
            return "its option blind_estimate keeps the history only through the blend: it needs the blend";
        if (file.crossover && !file.lightBlend)
            return "its option crossover splits the blended light's bands: it needs light_blend";
        if (file.couple && (!file.demod || !file.lightBlend || !file.blindEstimate))
            return "its option couple needs demod, light_blend and blind_estimate";
        if (file.lightBlend && (!file.demod || !file.blend))
            return "its option light_blend blends demod's light: it needs demod and the blend";
        if (file.trustShare && !file.closestDepth)
            return "its option trust_share is the four-tap depth test's share: it needs closest_depth";
        if (file.jittered && !file.blend)
            return "its option nearest_target hands on its estimate before the blend: it needs the blend";
        if (file.demod && !file.blend)
            return "its option demod composes its estimate inside the blend: it needs the blend";
        if (!file.inputChannels || file.inputPadded % 16 || file.inputPadded < file.inputChannels)
            return "its input channels (" + std::to_string(file.inputChannels) + ", stored as " +
                   std::to_string(file.inputPadded) + ") aren't usable: stored channels must be a multiple of 16";
        file.data.assign(bytes.begin() + dataStart, bytes.end());

        std::map<std::string, size_t> earlier;   // a layer's name to its index
        for (const Json::Value& l : root["layers"])
        {
            RayDenoiserLayer layer;
            layer.name = l.get("name", "").asString();
            layer.level = l.get("level", 0).asUInt();
            layer.out = l.get("out", 0).asUInt();
            layer.outPadded = l.get("out_padded", 0).asUInt();
            layer.relu = l.get("relu", true).asBool();
            layer.weightsOffset = l["weights"][0].asUInt64();
            layer.weightsBytes = l["weights"][1].asUInt64();
            layer.biasesOffset = l["biases"][0].asUInt64();
            layer.biasesBytes = l["biases"][1].asUInt64();
            layer.actTop = l["act_top"].isNumeric() ? l["act_top"].asFloat() : 0.f;
            const std::string what = "layer " + layer.name + ": ";
            if (layer.name.empty() || earlier.count(layer.name))
                return "a layer without a name, or named twice (" + layer.name + ")";
            if (layer.level > 4)
                return what + "deeper than the network's 4 halvings";
            if (!layer.out || layer.outPadded % 16 || layer.outPadded < layer.out)
                return what + "its output channels aren't stored as a multiple of 16";
            const Json::Value& parts = l["parts"];
            if (parts.size() < 1 || parts.size() > 2)
                return what + "it reads " + std::to_string(parts.size()) + " sources (1 or 2 can be run)";
            for (Json::ArrayIndex i = 0; i < parts.size(); ++i)
            {
                RayDenoiserPart part;
                part.from = parts[i].get("from", "").asString();
                const std::string mode = parts[i].get("mode", "").asString();
                part.mode = mode == "pool" ? RayDenoiserPart::Mode::Pool
                          : mode == "up"   ? RayDenoiserPart::Mode::Up
                          : RayDenoiserPart::Mode::Direct;
                if (mode != "pool" && mode != "up" && mode != "direct")
                    return what + "it reads " + part.from + " as \"" + mode + "\" (direct, pool or up can be run)";
                part.channels = parts[i].get("channels", 0).asUInt();
                part.padded = parts[i].get("padded", 0).asUInt();
                uint32_t sourceLevel = 0, sourceChannels = file.inputChannels, sourcePadded = file.inputPadded;
                if (part.from != "input")
                {
                    const auto found = earlier.find(part.from);
                    if (found == earlier.end())
                        return what + "it reads " + part.from + ", which isn't an earlier layer";
                    const RayDenoiserLayer& s = file.layers[found->second];
                    sourceLevel = s.level;
                    sourceChannels = s.out;
                    sourcePadded = s.outPadded;
                    layer.source[i] = int(found->second);
                }
                const uint32_t expected = part.mode == RayDenoiserPart::Mode::Pool ? layer.level - 1
                                        : part.mode == RayDenoiserPart::Mode::Up   ? layer.level + 1
                                        : layer.level;
                if ((part.mode == RayDenoiserPart::Mode::Pool && layer.level == 0) || sourceLevel != expected)
                    return what + "it reads " + part.from + " (at size 1/" + std::to_string(1u << sourceLevel) +
                           ") as " + mode + " at size 1/" + std::to_string(1u << layer.level);
                if (part.channels != sourceChannels || part.padded != sourcePadded)
                    return what + "its channels from " + part.from + " don't match what that gives";
                layer.parts.push_back(part);
            }
            const uint64_t weights = 9ull * layer.InPadded() * layer.outPadded * 2;
            if (layer.weightsBytes != weights || layer.biasesBytes != uint64_t(layer.outPadded) * 2)
                return what + "its weights or biases aren't the size its channels make";
            if (l.isMember("weights8"))
            {
                layer.weights8Offset = l["weights8"][0].asUInt64();
                layer.weights8Bytes = l["weights8"][1].asUInt64();
                layer.scalesOffset = l["scales"][0].asUInt64();
                layer.scalesBytes = l["scales"][1].asUInt64();
                layer.in8 = l.get("in8", 0).asUInt();
                if (!(layer.actTop > 0.f) || layer.in8 % 32 || layer.in8 < layer.InPadded() ||
                    layer.weights8Bytes != 9ull * layer.in8 * layer.outPadded || layer.scalesBytes != layer.outPadded * 4ull ||
                    layer.weights8Offset % 256 || layer.scalesOffset % 256 ||
                    layer.weights8Offset + layer.weights8Bytes > file.data.size() ||
                    layer.scalesOffset + layer.scalesBytes > file.data.size())
                    return what + "its 8-bit weights aren't the size or place its channels make";
            }
            if (layer.weightsOffset % 256 || layer.biasesOffset % 256 ||
                layer.weightsOffset + layer.weightsBytes > file.data.size() ||
                layer.biasesOffset + layer.biasesBytes > file.data.size())
                return what + "its weights or biases lie outside the file's data";
            earlier[layer.name] = file.layers.size();
            file.layers.push_back(std::move(layer));
        }
        if (file.layers.empty())
            return "it has no layers";
        const RayDenoiserLayer& last = file.layers.back();
        if (last.level != 0 || last.out < 3)
            return "its last layer (" + last.name + ") doesn't give a full-size picture";
        if (last.out != 3 + (file.blend ? 1u : 0u) + file.memory || last.out > 16)
            return "its last layer gives " + std::to_string(last.out) + " channels, not the picture's 3" +
                   (file.blend ? std::string(", the keep's 1") : std::string()) + " and the memory's " +
                   std::to_string(file.memory);
        return {};
    }

    std::string ParseRayDenoiserClip(const std::vector<uint8_t>& bytes, RayDenoiserClip& clip)
    {
        clip = {};
        if (bytes.size() < 12 || std::memcmp(bytes.data(), "RDCL", 4) != 0)
            return "not a RayDenoiser clip file (made by tools/denoiser/export_engine.py --clip)";
        if (ReadU32(bytes, 4) != 1)
            return "a clip file of version " + std::to_string(ReadU32(bytes, 4)) + ", not 1";
        const uint32_t headerBytes = ReadU32(bytes, 8);
        if (12ull + headerBytes > bytes.size())
            return "the file is cut short (its header)";
        Json::Value root;
        {
            Json::CharReaderBuilder builder;
            std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
            std::string errors;
            const char* begin = reinterpret_cast<const char*>(bytes.data() + 12);
            if (!reader->parse(begin, begin + headerBytes, &root, &errors))
                return "its header doesn't read: " + errors;
        }
        clip.width = root.get("width", 0).asUInt();
        clip.height = root.get("height", 0).asUInt();
        clip.paddedWidth = root.get("padded_width", 0).asUInt();
        clip.paddedHeight = root.get("padded_height", 0).asUInt();
        clip.inputChannels = root.get("input_channels", 0).asUInt();
        clip.inputParts = root.get("input_parts", 4).asUInt();
        if (clip.inputParts != 4 && clip.inputParts != 5 && clip.inputParts != 8)
            return "its raw inputs have " + std::to_string(clip.inputParts) + " parts a pixel, not 4, 5 or 8";
        if (!clip.width || !clip.height || clip.paddedWidth != (clip.width + 15) / 16 * 16 ||
            clip.paddedHeight != (clip.height + 15) / 16 * 16 || !clip.inputChannels)
            return "its sizes aren't usable (the network's must be the picture's rounded up to 16)";
        const size_t dataStart = (12 + size_t(headerBytes) + 255) / 256 * 256;
        if (dataStart > bytes.size())
            return "the file is cut short (its data)";
        clip.data.assign(bytes.begin() + dataStart, bytes.end());
        for (const Json::Value& f : root["frames"])
        {
            RayDenoiserClipFrame frame;
            frame.number = f.get("number", 0).asInt();
            frame.jitterX = f["jitter"][0].asFloat();
            frame.jitterY = f["jitter"][1].asFloat();
            frame.scale = f.get("k", 0.0).asFloat();
            frame.fresh = f.get("fresh", false).asBool();
            frame.inputs = f.get("inputs", 0).asUInt64();
            frame.networkInput = f.get("network_input", 0).asUInt64();
            frame.picture = f.get("picture", 0).asUInt64();
            if (frame.inputs + clip.InputsBytes() > clip.data.size() ||
                frame.networkInput + clip.NetworkInputBytes() > clip.data.size() ||
                frame.picture + clip.PictureBytes() > clip.data.size())
                return "frame " + std::to_string(frame.number) + "'s parts lie outside the file";
            clip.frames.push_back(frame);
        }
        if (clip.frames.empty())
            return "it has no frames";
        if (!clip.frames[0].fresh)
            return "its first frame has history before it (export from a clip's start)";
        return {};
    }

    std::string ParseRayDenoiserFrame(const std::vector<uint8_t>& bytes, RayDenoiserFrame& frame)
    {
        frame = {};
        if (bytes.size() < 24 || std::memcmp(bytes.data(), "RDIN", 4) != 0)
            return "not a RayDenoiser frame file (made by tools/denoiser/export_engine.py --frame)";
        uint32_t header[5];
        std::memcpy(header, bytes.data() + 4, sizeof(header));
        if (header[0] != 1)
            return "a frame file of version " + std::to_string(header[0]) + ", not 1";
        frame.width = header[1];
        frame.height = header[2];
        frame.inChannels = header[3];
        frame.outChannels = header[4];
        if (!frame.width || !frame.height || frame.width % 16 || frame.height % 16 || !frame.inChannels || !frame.outChannels)
            return "its size (" + std::to_string(frame.width) + " x " + std::to_string(frame.height) +
                   ") or channels aren't usable: sizes must be multiples of 16";
        const size_t pixels = size_t(frame.width) * frame.height;
        const size_t floats = pixels * (frame.inChannels + frame.outChannels);
        if (bytes.size() != 24 + floats * 4)
            return "the file is " + std::to_string(bytes.size()) + " bytes, not the " + std::to_string(24 + floats * 4) +
                   " its size makes";
        frame.input.resize(pixels * frame.inChannels);
        frame.output.resize(pixels * frame.outChannels);
        std::memcpy(frame.input.data(), bytes.data() + 24, frame.input.size() * 4);
        std::memcpy(frame.output.data(), bytes.data() + 24 + frame.input.size() * 4, frame.output.size() * 4);
        return {};
    }

    bool RayDenoiserDifference::Matches() const
    {
        // (Half precision between 16 layers against PyTorch's single: about 1e-3 of the output's range on average.
        // A wrong layer order, a weight transposed or a missed bias shows as differences near the values themselves.)
        const double scale = std::max(1.0, largestValue);
        return notNumbers == 0 && mean <= 0.005 * scale && largest <= 0.1 * scale;
    }

    RayDenoiserDifference CompareRayDenoiserOutputs(const std::vector<float>& reference, uint32_t referenceChannels,
                                                    const std::vector<float>& engine, uint32_t engineChannels,
                                                    uint32_t pixels, uint32_t channels)
    {
        RayDenoiserDifference d;
        double sum = 0;
        size_t count = 0;
        for (uint32_t p = 0; p < pixels; ++p)
            for (uint32_t c = 0; c < channels; ++c)
            {
                const double a = reference[size_t(p) * referenceChannels + c];
                const double b = engine[size_t(p) * engineChannels + c];
                if (!std::isfinite(b))
                {
                    ++d.notNumbers;
                    continue;
                }
                const double diff = std::abs(a - b);
                d.largest = std::max(d.largest, diff);
                d.largestValue = std::max(d.largestValue, std::abs(a));
                sum += diff;
                ++count;
            }
        d.mean = count ? sum / double(count) : 0;
        return d;
    }

    RayDenoiserPictureDifference CompareRayDenoiserPictures(const float* reference, const float* engine,
                                                            uint32_t engineChannels, size_t pixels)
    {
        RayDenoiserPictureDifference d;
        double sum = 0;
        size_t count = 0;
        for (size_t p = 0; p < pixels; ++p)
            for (uint32_t c = 0; c < 3; ++c)
            {
                const double b = engine[p * engineChannels + c];
                if (!std::isfinite(b))
                {
                    ++d.notNumbers;
                    continue;
                }
                const double diff = std::abs(std::log1p(std::max(b, 0.0)) - std::log1p(std::max(double(reference[p * 3 + c]), 0.0)));
                d.largest = std::max(d.largest, diff);
                sum += diff;
                ++count;
            }
        d.mean = count ? sum / double(count) : 0;
        return d;
    }

    namespace
    {
        float HalfBits(uint16_t h)
        {
            const uint32_t sign = (h >> 15) & 1u, exponent = (h >> 10) & 31u, mantissa = h & 1023u;
            float v;
            if (exponent == 0)
                v = std::ldexp(float(mantissa), -24);
            else if (exponent == 31)
                v = mantissa ? std::numeric_limits<float>::quiet_NaN() : std::numeric_limits<float>::infinity();
            else
                v = std::ldexp(float(mantissa | 1024u), int(exponent) - 25);
            return sign ? -v : v;
        }
    }

    bool FoldInputStep(const RayDenoiserFile& file, size_t layerIndex, float inputStep, std::vector<int8_t>& weights8,
                       std::vector<float>& scales)
    {
        if (layerIndex >= file.layers.size())
            return false;
        const RayDenoiserLayer& layer = file.layers[layerIndex];
        if (!layer.EightBit() || layer.parts.size() != 2 || !(inputStep > 0.f))
            return false;
        const size_t inputs = size_t(layer.parts[0].padded) + layer.parts[1].padded, outputs = layer.outPadded;
        if (layer.weightsBytes != 9 * inputs * outputs * 2 || layer.in8 < inputs ||
            layer.weights8Bytes != 9 * size_t(layer.in8) * outputs || layer.scalesBytes != outputs * sizeof(float) ||
            layer.weightsOffset + layer.weightsBytes > file.data.size())
            return false;
        const float ratio = inputStep / (layer.actTop / 127.f);
        std::vector<float> w(9 * inputs * outputs);
        std::vector<float> largest(outputs, 0.f);
        for (size_t tap = 0; tap < 9; ++tap)
            for (size_t in = 0; in < inputs; ++in)
                for (size_t out = 0; out < outputs; ++out)
                {
                    const size_t at = (tap * inputs + in) * outputs + out;
                    uint16_t h;
                    std::memcpy(&h, file.data.data() + layer.weightsOffset + at * 2, 2);
                    w[at] = HalfBits(h) * (in >= layer.parts[0].padded ? ratio : 1.f);
                    largest[out] = std::max(largest[out], std::abs(w[at]));
                }
        scales.assign(outputs, 0.f);
        for (size_t out = 0; out < outputs; ++out)
            scales[out] = std::max(largest[out], 1e-12f) / 127.f;
        weights8.assign(9 * size_t(layer.in8) * outputs, 0);
        for (size_t tap = 0; tap < 9; ++tap)
            for (size_t in = 0; in < inputs; ++in)
                for (size_t out = 0; out < outputs; ++out)
                    weights8[(tap * layer.in8 + in) * outputs + out] = int8_t(std::clamp(
                        std::nearbyint(w[(tap * inputs + in) * outputs + out] / scales[out]), -127.f, 127.f));
        return true;
    }


    std::string DescribeRayDenoiserWatch(const std::string& layer, float top, const uint32_t* counts, uint32_t channels,
                                         uint64_t values, uint32_t listFirst)
    {
        float largest = 0.f;
        uint64_t above = 0, under = 0, some = 0;
        std::vector<std::pair<uint32_t, uint32_t>> cut;   // (how many above, the channel)
        for (uint32_t c = 0; c < channels; ++c)
        {
            float v;
            std::memcpy(&v, &counts[c * 4], 4);
            largest = std::max(largest, v);
            above += counts[c * 4 + 1];
            under += counts[c * 4 + 2];
            some += counts[c * 4 + 3];
            if (counts[c * 4 + 1])
                cut.push_back({ counts[c * 4 + 1], c });
        }
        const double all = double(std::max<uint64_t>(values, 1)) * std::max(channels, 1u);
        char text[512];
        std::snprintf(text, sizeof(text),
                      "RayDenoiser watch: %s reads up to %.2f, its range %.2f; %.2f%% of values above the range (cut off), "
                      "%.1f%% under half a step (rounded to nothing), %.1f%% exactly zero",
                      layer.c_str(), largest, top, 100.0 * double(above) / all, 100.0 * double(under) / all,
                      100.0 * (all - double(some)) / all);
        std::string line = text;
        if (!cut.empty())
        {
            std::sort(cut.begin(), cut.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
            line += "; cut off most: ";
            for (size_t i = 0; i < std::min<size_t>(cut.size(), 4); ++i)
            {
                float v;
                std::memcpy(&v, &counts[cut[i].second * 4], 4);
                std::snprintf(text, sizeof(text), "%schannel %u (%.1f%% of it, up to %.2f)", i ? ", " : "", cut[i].second,
                              100.0 * double(cut[i].first) / double(std::max<uint64_t>(values, 1)), v);
                line += text;
            }
        }
        if (listFirst)
        {
            // (The input, already in bytes: "above" counted the bytes at the top, where a constant 1 sits too.)
            for (const char* was : { "above the range (cut off)", "cut off most" })
                if (const size_t at = line.find(was); at != std::string::npos)
                    line.replace(at, std::strlen(was), was[0] == 'a' ? "at the top of the range (cut off, or 1)" : "at the top most");
            line += "; its first channels up to";
            for (uint32_t c = 0; c < std::min(listFirst, channels); ++c)
            {
                float v;
                std::memcpy(&v, &counts[c * 4], 4);
                std::snprintf(text, sizeof(text), " %.2f", v);
                line += text;
            }
        }
        return line;
    }

}
