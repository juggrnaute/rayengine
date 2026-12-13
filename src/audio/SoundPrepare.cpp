// RayEngine - a sound as it plays (SoundPrepare.h).
// Copyright (c) 2026 RayEngine contributors.

#include "audio/SoundPrepare.h"

#include "audio/SoundSystem.h"

#include <vorbis/vorbisenc.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <random>

namespace ray
{
    namespace
    {
        // Raised when what PrepareSamples does changes, so every sound is prepared again.
        constexpr uint64_t kPrepareVersion = 1;
        constexpr float kSilence = 0.001f;   // -60 dB below full scale

        uint64_t Mix(uint64_t h, uint64_t v)
        {
            h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
            return h;
        }

        bool WriteFileAtomically(const std::filesystem::path& destination, const void* bytes, size_t size, std::string& error)
        {
            std::error_code ec;
            std::filesystem::create_directories(destination.parent_path(), ec);
            std::filesystem::path temporary = destination;
            temporary += ".tmp";
            {
                std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
                out.write(static_cast<const char*>(bytes), std::streamsize(size));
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

        bool ReadSamples(const std::filesystem::path& file, std::vector<float>& samples, SoundInfo& info, std::string& error)
        {
            std::ifstream in(file, std::ios::binary);
            const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
            if (bytes.empty())
            {
                error = "couldn't read " + file.filename().string();
                return false;
            }
            return DecodeSound(bytes, samples, info, error);
        }

        // A windowed sinc (32 taps a side, Hann), its cutoff at the lower rate's Nyquist: no aliasing taking
        // game audio down to 22.05 kHz. (A few seconds for a long track, once, in the background.)
        std::vector<float> Resample(const std::vector<float>& in, uint32_t channels, uint32_t from, uint32_t to)
        {
            const size_t frames = in.size() / channels;
            if (frames == 0 || from == to)
                return in;
            const double ratio = double(to) / double(from);
            const size_t outFrames = std::max<size_t>(1, size_t(std::floor(double(frames) * ratio)));
            std::vector<float> out(outFrames * channels);
            const double cutoff = std::min(1.0, ratio);   // (below the lower rate's Nyquist)
            constexpr int kTaps = 32;
            const double pi = 3.14159265358979323846;
            for (size_t o = 0; o < outFrames; ++o)
            {
                const double at = double(o) / ratio;
                const long centre = long(std::floor(at));
                for (uint32_t c = 0; c < channels; ++c)
                {
                    double sum = 0.0, weights = 0.0;
                    for (long i = centre - kTaps + 1; i <= centre + kTaps; ++i)
                    {
                        if (i < 0 || size_t(i) >= frames)
                            continue;
                        const double x = (double(i) - at) * cutoff;
                        const double sinc = std::abs(x) < 1e-9 ? 1.0 : std::sin(pi * x) / (pi * x);
                        const double window = 0.5 + 0.5 * std::cos(pi * (double(i) - at) / double(kTaps));   // (Hann)
                        const double w = sinc * std::max(0.0, window);
                        sum += w * in[size_t(i) * channels + c];
                        weights += w;
                    }
                    out[o * channels + c] = weights > 0.0 ? float(sum / weights) : 0.f;
                }
            }
            return out;
        }
    }

    SoundPrepare PrepareOf(const SoundImportSettings& settings)
    {
        SoundPrepare prepare;
        prepare.trimSilence = settings.trimSilence;
        prepare.forceMono = settings.forceMono;
        prepare.sampleRate = settings.sampleRate;
        return prepare;
    }

    uint64_t PreparedSoundHash(uint64_t contentHash, const SoundImportSettings& settings)
    {
        const SoundPrepare prepare = PrepareOf(settings);
        uint64_t h = Mix(contentHash, kPrepareVersion);
        h = Mix(h, prepare.trimSilence ? 1 : 0);
        h = Mix(h, prepare.forceMono ? 1 : 0);
        return Mix(h, prepare.sampleRate);
    }

    std::filesystem::path PreparedSoundPath(const std::filesystem::path& cacheFolder, const std::string& guid, uint64_t preparedHash)
    {
        char name[96];
        std::snprintf(name, sizeof(name), "%s-%016llx.wav", guid.c_str(), static_cast<unsigned long long>(preparedHash));
        return cacheFolder / "Sounds" / name;
    }

    std::filesystem::path CompressedSoundPath(const std::filesystem::path& cacheFolder, const std::string& guid, uint64_t preparedHash,
        int quality)
    {
        char name[112];
        std::snprintf(name, sizeof(name), "%s-%016llx-q%d.ogg", guid.c_str(), static_cast<unsigned long long>(preparedHash), quality);
        return cacheFolder / "Sounds" / name;
    }

    void PrepareSamples(std::vector<float>& samples, uint32_t& channels, uint32_t& sampleRate, const SoundPrepare& prepare,
        double* trimmedSeconds)
    {
        if (trimmedSeconds)
            *trimmedSeconds = 0.0;
        if (channels == 0 || samples.empty())
            return;
        size_t frames = samples.size() / channels;
        // Force Mono: the channels' average (a placed sound is one point anyway).
        if (prepare.forceMono && channels > 1)
        {
            std::vector<float> mono(frames);
            for (size_t f = 0; f < frames; ++f)
            {
                float sum = 0.f;
                for (uint32_t c = 0; c < channels; ++c)
                    sum += samples[f * channels + c];
                mono[f] = sum / float(channels);
            }
            samples = std::move(mono);
            channels = 1;
        }
        if (prepare.sampleRate != 0 && prepare.sampleRate != sampleRate)
        {
            samples = Resample(samples, channels, sampleRate, prepare.sampleRate);
            sampleRate = prepare.sampleRate;
        }
        frames = samples.size() / channels;
        // The DC offset, always: each channel's average taken off (a cheap microphone's off-centre
        // recording: lost headroom, a click where it starts and stops).
        for (uint32_t c = 0; c < channels; ++c)
        {
            double sum = 0.0;
            for (size_t f = 0; f < frames; ++f)
                sum += samples[f * channels + c];
            const float mean = float(sum / double(frames));
            for (size_t f = 0; f < frames; ++f)
                samples[f * channels + c] -= mean;
        }
        // Trim Silence: from the first sample above -60 dB to the last, a 5 ms margin kept each side.
        if (prepare.trimSilence)
        {
            auto loud = [&](size_t f) {
                for (uint32_t c = 0; c < channels; ++c)
                    if (std::abs(samples[f * channels + c]) > kSilence)
                        return true;
                return false;
            };
            size_t first = 0, last = frames;
            while (first < frames && !loud(first))
                ++first;
            while (last > first && !loud(last - 1))
                --last;
            if (first < last)
            {
                const size_t margin = size_t(sampleRate) / 200;
                first = first > margin ? first - margin : 0;
                last = std::min(frames, last + margin);
                if (trimmedSeconds)
                    *trimmedSeconds = double(first) / double(sampleRate);
                samples = std::vector<float>(samples.begin() + std::ptrdiff_t(first * channels), samples.begin() + std::ptrdiff_t(last * channels));
            }
        }
    }

    std::vector<uint8_t> EncodeWav16(const std::vector<float>& samples, uint32_t channels, uint32_t sampleRate)
    {
        const uint32_t dataBytes = uint32_t(samples.size() * 2);
        std::vector<uint8_t> out(44 + size_t(dataBytes));
        auto put32 = [&](size_t at, uint32_t v) { for (int i = 0; i < 4; ++i) out[at + i] = uint8_t(v >> (8 * i)); };
        auto put16 = [&](size_t at, uint16_t v) { out[at] = uint8_t(v); out[at + 1] = uint8_t(v >> 8); };
        std::memcpy(out.data(), "RIFF", 4);
        put32(4, 36 + dataBytes);
        std::memcpy(out.data() + 8, "WAVEfmt ", 8);
        put32(16, 16);
        put16(20, 1);   // PCM
        put16(22, uint16_t(channels));
        put32(24, sampleRate);
        put32(28, sampleRate * channels * 2);
        put16(32, uint16_t(channels * 2));
        put16(34, 16);
        std::memcpy(out.data() + 36, "data", 4);
        put32(40, dataBytes);
        // Dithered (triangular, a bit's worth): no quiet fade turning into a buzz at 16 bits.
        std::minstd_rand random(12345);
        std::uniform_real_distribution<float> half(-0.5f, 0.5f);
        for (size_t i = 0; i < samples.size(); ++i)
        {
            const float scaled = samples[i] * 32767.f + half(random) + half(random);
            const int value = int(std::lround(std::clamp(scaled, -32768.f, 32767.f)));
            put16(44 + i * 2, uint16_t(int16_t(value)));
        }
        return out;
    }

    bool EncodeOggVorbis(const std::vector<float>& samples, uint32_t channels, uint32_t sampleRate, int quality,
        std::vector<uint8_t>& out, std::string& error)
    {
        out.clear();
        if (channels == 0 || channels > 255 || sampleRate == 0)
        {
            error = "no audio to compress";
            return false;
        }
        vorbis_info info;
        vorbis_info_init(&info);
        if (vorbis_encode_init_vbr(&info, long(channels), long(sampleRate), float(std::clamp(quality, 0, 10)) / 10.f) != 0)
        {
            vorbis_info_clear(&info);
            error = "the Ogg Vorbis encoder doesn't take " + std::to_string(channels) + " channels at " + std::to_string(sampleRate) + " Hz";
            return false;
        }
        vorbis_comment comment;
        vorbis_comment_init(&comment);
        vorbis_comment_add_tag(&comment, "ENCODER", "RayEngine");
        vorbis_dsp_state dsp;
        vorbis_block block;
        vorbis_analysis_init(&dsp, &info);
        vorbis_block_init(&dsp, &block);
        ogg_stream_state stream;
        ogg_stream_init(&stream, 0x52617945);   // (one stream: any serial number)
        ogg_page page;
        ogg_packet packet;
        auto write = [&](const ogg_page& p) {
            out.insert(out.end(), p.header, p.header + p.header_len);
            out.insert(out.end(), p.body, p.body + p.body_len);
        };
        {
            ogg_packet header, headerComment, headerCode;
            vorbis_analysis_headerout(&dsp, &comment, &header, &headerComment, &headerCode);
            ogg_stream_packetin(&stream, &header);
            ogg_stream_packetin(&stream, &headerComment);
            ogg_stream_packetin(&stream, &headerCode);
            while (ogg_stream_flush(&stream, &page) != 0)
                write(page);
        }
        const size_t frames = samples.size() / channels;
        constexpr size_t kChunk = 4096;
        bool ended = false;
        for (size_t at = 0; !ended;)
        {
            const size_t count = std::min(kChunk, frames - at);
            if (count == 0)
                vorbis_analysis_wrote(&dsp, 0);   // (the end)
            else
            {
                float** buffer = vorbis_analysis_buffer(&dsp, int(count));
                for (size_t f = 0; f < count; ++f)
                    for (uint32_t c = 0; c < channels; ++c)
                        buffer[c][f] = samples[(at + f) * channels + c];
                vorbis_analysis_wrote(&dsp, int(count));
                at += count;
            }
            while (vorbis_analysis_blockout(&dsp, &block) == 1)
            {
                vorbis_analysis(&block, nullptr);
                vorbis_bitrate_addblock(&block);
                while (vorbis_bitrate_flushpacket(&dsp, &packet))
                {
                    ogg_stream_packetin(&stream, &packet);
                    while (ogg_stream_pageout(&stream, &page) != 0)
                    {
                        write(page);
                        if (ogg_page_eos(&page))
                            ended = true;
                    }
                }
            }
            if (count == 0)
                ended = true;
        }
        while (ogg_stream_flush(&stream, &page) != 0)
            write(page);
        ogg_stream_clear(&stream);
        vorbis_block_clear(&block);
        vorbis_dsp_clear(&dsp);
        vorbis_comment_clear(&comment);
        vorbis_info_clear(&info);
        return !out.empty();
    }

    bool PrepareSoundFile(const std::filesystem::path& source, const SoundPrepare& prepare, const std::filesystem::path& prepared,
        std::string& error)
    {
        std::vector<float> samples;
        SoundInfo info;
        if (!ReadSamples(source, samples, info, error))
            return false;
        uint32_t channels = info.channels, rate = info.sampleRate;
        PrepareSamples(samples, channels, rate, prepare);
        const std::vector<uint8_t> wav = EncodeWav16(samples, channels, rate);
        return WriteFileAtomically(prepared, wav.data(), wav.size(), error);
    }

    bool CompressSoundFile(const std::filesystem::path& prepared, int quality, const std::filesystem::path& destination,
        std::string& error)
    {
        std::vector<float> samples;
        SoundInfo info;
        if (!ReadSamples(prepared, samples, info, error))
            return false;
        std::vector<uint8_t> ogg;
        if (!EncodeOggVorbis(samples, info.channels, info.sampleRate, quality, ogg, error))
            return false;
        return WriteFileAtomically(destination, ogg.data(), ogg.size(), error);
    }
}
