// RayEngine - a sound as it plays (sound S4c, docs/plans/sound.md): its import settings worked out once
// on the decoded audio (DC offset removed always; Force Mono, Sample Rate, Trim Silence when asked),
// kept in the cache as a 16-bit WAV the editor plays; a game build packs that, or compresses it to
// Ogg Vorbis (libvorbis: decision 0021). The source file is never changed. No GPU, tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "project/AssetMeta.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ray
{
    // What changes the audio itself (Normalize, loop points, Loading and Compress don't).
    struct SoundPrepare
    {
        bool trimSilence = false;   // dead air (quieter than -60 dB) cut from the start and the end
        bool forceMono = false;     // the channels averaged into one: half the memory
        uint32_t sampleRate = 0;    // 0: as recorded; else resampled to it (lower: less memory, less treble)
    };
    SoundPrepare PrepareOf(const SoundImportSettings& settings);

    // The audio as it plays: the source's content hash and what changes the audio, together. Names the
    // prepared WAV, its Ogg and its loudness file (so a change of Force Mono measures it again).
    uint64_t PreparedSoundHash(uint64_t contentHash, const SoundImportSettings& settings);
    std::filesystem::path PreparedSoundPath(const std::filesystem::path& cacheFolder, const std::string& guid, uint64_t preparedHash);
    std::filesystem::path CompressedSoundPath(const std::filesystem::path& cacheFolder, const std::string& guid, uint64_t preparedHash,
        int quality);

    // Interleaved float samples (as DecodeSound gives them), changed in place: mixed to mono, resampled,
    // the DC offset removed, then the silence trimmed. `trimmedSeconds`: how much came off the start.
    void PrepareSamples(std::vector<float>& samples, uint32_t& channels, uint32_t& sampleRate, const SoundPrepare& prepare,
        double* trimmedSeconds = nullptr);

    // A 16-bit WAV of them (dithered, clipped at full scale).
    std::vector<uint8_t> EncodeWav16(const std::vector<float>& samples, uint32_t channels, uint32_t sampleRate);
    // Ogg Vorbis at `quality`, Vorbis's 0 to 10 (5: about 160 kbit/s for stereo at 44.1 kHz; the project's
    // Compression Quality, Build Settings > Audio).
    bool EncodeOggVorbis(const std::vector<float>& samples, uint32_t channels, uint32_t sampleRate, int quality,
        std::vector<uint8_t>& out, std::string& error);

    // Reads `source`, prepares it and writes the WAV to `prepared` (a temporary file first).
    bool PrepareSoundFile(const std::filesystem::path& source, const SoundPrepare& prepare, const std::filesystem::path& prepared,
        std::string& error);
    // Compresses a prepared WAV to `destination` (a temporary file first).
    bool CompressSoundFile(const std::filesystem::path& prepared, int quality, const std::filesystem::path& destination,
        std::string& error);
}
