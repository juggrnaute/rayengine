// RayEngine - how loud a sound is perceived (ITU-R BS.1770-4).
// Copyright (c) 2026 RayEngine contributors.

#include "audio/Loudness.h"

#include "audio/SoundSystem.h"

#include <json/json.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <memory>

namespace ray
{
    namespace
    {
        // A biquad filter (direct form 1), per channel.
        struct Biquad
        {
            double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
            double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
            double Run(double x)
            {
                const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
                x2 = x1;
                x1 = x;
                y2 = y1;
                y1 = y;
                return y;
            }
        };

        // BS.1770's K-weighting at any sample rate: a high shelf (+4 dB above about 1.5 kHz: the head's
        // effect) then a high-pass (about 38 Hz: the ear's lack of interest in rumble), from the
        // standard's analogue prototypes (the 48 kHz coefficients it lists come out of these).
        void KWeighting(uint32_t rate, Biquad& shelf, Biquad& highPass)
        {
            const double pi = 3.14159265358979323846;
            {
                const double f0 = 1681.974450955533, gain = 3.999843853973347, q = 0.7071752369554196;
                const double k = std::tan(pi * f0 / rate);
                const double vh = std::pow(10.0, gain / 20.0), vb = std::pow(vh, 0.4996667741545416);
                const double a0 = 1.0 + k / q + k * k;
                shelf.b0 = (vh + vb * k / q + k * k) / a0;
                shelf.b1 = 2.0 * (k * k - vh) / a0;
                shelf.b2 = (vh - vb * k / q + k * k) / a0;
                shelf.a1 = 2.0 * (k * k - 1.0) / a0;
                shelf.a2 = (1.0 - k / q + k * k) / a0;
            }
            {
                const double f0 = 38.13547087602444, q = 0.5003270373238773;
                const double k = std::tan(pi * f0 / rate);
                const double a0 = 1.0 + k / q + k * k;
                highPass.b0 = 1.0;
                highPass.b1 = -2.0;
                highPass.b2 = 1.0;
                highPass.a1 = 2.0 * (k * k - 1.0) / a0;
                highPass.a2 = (1.0 - k / q + k * k) / a0;
            }
        }

        double ToLufs(double power) { return -0.691 + 10.0 * std::log10(std::max(power, 1e-20)); }
    }

    LoudnessMeasure MeasureLoudness(const std::vector<float>& samples, uint32_t channels, uint32_t sampleRate)
    {
        LoudnessMeasure measure;
        if (channels == 0 || sampleRate == 0 || samples.empty())
            return measure;
        const size_t frames = samples.size() / channels;
        for (const float v : samples)
            measure.peak = std::max(measure.peak, std::abs(v));
        // Each channel K-weighted and squared; summed over channels (weight 1 each), a frame at a time.
        std::vector<double> power(frames, 0.0);
        for (uint32_t c = 0; c < channels; ++c)
        {
            Biquad shelf, highPass;
            KWeighting(sampleRate, shelf, highPass);
            for (size_t f = 0; f < frames; ++f)
            {
                const double y = highPass.Run(shelf.Run(double(samples[f * channels + c])));
                power[f] += y * y;
            }
        }
        // 400 ms blocks, a new one every 100 ms; each block's mean power. A sound shorter than one block
        // is measured as one block of its own length.
        const size_t block = std::max<size_t>(1, size_t(sampleRate) * 4 / 10), step = std::max<size_t>(1, size_t(sampleRate) / 10);
        std::vector<double> blocks;
        std::vector<double> sums(frames + 1, 0.0);
        for (size_t f = 0; f < frames; ++f)
            sums[f + 1] = sums[f] + power[f];
        if (frames < block)
            blocks.push_back(sums[frames] / double(frames));
        else
            for (size_t start = 0; start + block <= frames; start += step)
                blocks.push_back((sums[start + block] - sums[start]) / double(block));
        // Gates: -70 LUFS absolute, then 10 LU under the loudness of what passed.
        auto gated = [&](double floor, double& mean) {
            double sum = 0.0;
            size_t count = 0;
            for (const double b : blocks)
                if (ToLufs(b) > floor)
                {
                    sum += b;
                    ++count;
                }
            mean = count ? sum / double(count) : 0.0;
            return count;
        };
        double mean = 0.0;
        if (gated(-70.0, mean) == 0)
            return measure;
        const double relative = ToLufs(mean) - 10.0;
        if (gated(std::max(relative, -70.0), mean) == 0)
            return measure;
        measure.lufs = float(ToLufs(mean));
        return measure;
    }

    float NormalizeGainDb(const LoudnessMeasure& measured, float target)
    {
        if (measured.lufs <= -69.9f)
            return 0.f;
        return std::clamp(target - measured.lufs, -24.f, 12.f);
    }

    std::string FormatLoudness(const LoudnessMeasure& measure)
    {
        Json::Value root(Json::objectValue);
        root["lufs"] = measure.lufs;
        root["peak"] = measure.peak;
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "";
        return Json::writeString(builder, root);
    }

    bool ParseLoudness(const std::string& text, LoudnessMeasure& measure)
    {
        Json::Value root;
        Json::CharReaderBuilder builder;
        std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
        std::string error;
        if (!reader->parse(text.data(), text.data() + text.size(), &root, &error) || !root.isObject() || !root["lufs"].isNumeric())
            return false;
        measure.lufs = root["lufs"].asFloat();
        measure.peak = root["peak"].isNumeric() ? root["peak"].asFloat() : 0.f;
        return true;
    }

    std::string LoudnessFileName(const std::string& guid, uint64_t contentHash)
    {
        char hash[32];
        std::snprintf(hash, sizeof(hash), "%016llx", static_cast<unsigned long long>(contentHash));
        return guid + "-" + hash + "-loudness.json";
    }

    bool MeasureLoudnessFile(const std::filesystem::path& source, const std::filesystem::path& destination, std::string& error)
    {
        std::ifstream in(source, std::ios::binary);
        const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
        if (bytes.empty())
        {
            error = "couldn't read " + source.filename().string();
            return false;
        }
        std::vector<float> samples;
        SoundInfo info;
        if (!DecodeSound(bytes, samples, info, error))
            return false;
        const LoudnessMeasure measure = MeasureLoudness(samples, info.channels, info.sampleRate);
        std::error_code ec;
        std::filesystem::create_directories(destination.parent_path(), ec);
        std::filesystem::path temporary = destination;
        temporary += ".tmp";
        {
            std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
            out << FormatLoudness(measure);
            if (!out)
            {
                error = "couldn't write " + temporary.string();
                return false;
            }
        }
        std::filesystem::rename(temporary, destination, ec);
        if (ec)
        {
            error = "couldn't write " + destination.string() + " (" + ec.message() + ")";
            return false;
        }
        return true;
    }
}
