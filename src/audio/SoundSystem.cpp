// RayEngine - sound over miniaudio (audio/SoundSystem.h).
// Copyright (c) 2026 RayEngine contributors.

#include "audio/SoundSystem.h"

#include "miniaudio.h"
#include "audio/Loudness.h"
#include "project/GameAudio.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace ray
{
    namespace
    {
        const char* FormatName(ma_encoding_format format)
        {
            switch (format)
            {
            case ma_encoding_format_wav: return "WAV";
            case ma_encoding_format_flac: return "FLAC";
            case ma_encoding_format_mp3: return "MP3";
            case ma_encoding_format_vorbis: return "Ogg Vorbis";
            default: return "unknown";
            }
        }

        // Which format the bytes are, by their first bytes (miniaudio tries each in turn otherwise, and
        // doesn't say which it found).
        ma_encoding_format Sniff(const std::vector<uint8_t>& bytes)
        {
            auto starts = [&](const char* magic, size_t at = 0) {
                const size_t n = std::strlen(magic);
                return bytes.size() >= at + n && std::memcmp(bytes.data() + at, magic, n) == 0;
            };
            if (starts("RIFF") && starts("WAVE", 8))
                return ma_encoding_format_wav;
            if (starts("fLaC"))
                return ma_encoding_format_flac;
            if (starts("OggS"))
                return ma_encoding_format_vorbis;
            if (starts("ID3") || (bytes.size() >= 2 && bytes[0] == 0xFF && (bytes[1] & 0xE0) == 0xE0))
                return ma_encoding_format_mp3;
            return ma_encoding_format_unknown;
        }

        // The shortest start or stop: a sound cut mid-wave clicks.
        constexpr float kRampMilliseconds = 5.f;

        std::string Reason(ma_result result)
        {
            return ma_result_description(result);
        }

        const char* const kBusNames[kBusCount] = { "Master", "Music", "Ambience", "Effects", "Voice", "UI" };

        // Muffling's cut-off: clear (0) passes up to 20 kHz; fully muffled (1), only below 400 Hz, as
        // through a wall. Evenly spaced in pitch between (half muffled: about 2.8 kHz).
        double MuffleCutoff(float amount, ma_uint32 sampleRate)
        {
            const double cutoff = 20000.0 * std::pow(400.0 / 20000.0, double(std::clamp(amount, 0.f, 1.f)));
            return std::min(cutoff, 0.45 * double(sampleRate));
        }
    }

    // A bus's dynamics, a node of our own in miniaudio's mixing graph, run on the mixing thread: a
    // compressor, the ducking's gain and a limiter, in that order. Settings are set from the game's
    // thread (atomics) and read once per block.
    struct Dynamics
    {
        ma_node_base base;   // (first: miniaudio's handle to it)
        ma_uint32 channels = 2;
        float rate = 48000.f;
        std::atomic<bool> compress{ false };
        std::atomic<float> threshold{ -18.f }, ratio{ 3.f }, attack{ 10.f }, release{ 150.f }, makeup{ 0.f };
        std::atomic<bool> limit{ false };
        std::atomic<float> ceiling{ -1.f };
        std::atomic<float> duckTarget{ 1.f }, duckAttack{ 0.2f }, duckRelease{ 0.8f };
        std::atomic<float> reduction{ 0.f };   // how much the compressor and limiter took off last block (dB, 0 or below)
        std::atomic<float> peak{ 0.f };        // the loudest sample out since it was last read (the Mixer's meter)
        // The mixing thread's own.
        float level = 0.f, limitLevel = 0.f, duck = 1.f;
    };

    namespace
    {
        float FromDecibels(float db) { return std::pow(10.f, db / 20.f); }
        // A one-pole smoother's coefficient: how much of the old value stays each sample for a reaction of
        // `milliseconds` (0: none stays: at once).
        float Smoothing(float milliseconds, float rate)
        {
            return milliseconds <= 0.f ? 0.f : std::exp(-1.f / (milliseconds * 0.001f * rate));
        }

        void ProcessDynamics(ma_node* node, const float** in, ma_uint32* frameCountIn, float** out, ma_uint32* frameCountOut)
        {
            Dynamics& d = *reinterpret_cast<Dynamics*>(node);
            const ma_uint32 frames = std::min(*frameCountIn, *frameCountOut);
            *frameCountIn = frames;
            *frameCountOut = frames;
            const float* x = in[0];
            float* y = out[0];
            const ma_uint32 channels = d.channels;
            const bool compress = d.compress.load(std::memory_order_relaxed);
            const float threshold = FromDecibels(d.threshold.load(std::memory_order_relaxed));
            const float slope = 1.f / std::max(d.ratio.load(std::memory_order_relaxed), 1.f) - 1.f;
            const float attack = Smoothing(d.attack.load(std::memory_order_relaxed), d.rate);
            const float release = Smoothing(d.release.load(std::memory_order_relaxed), d.rate);
            const float makeup = compress ? FromDecibels(d.makeup.load(std::memory_order_relaxed)) : 1.f;
            const bool limit = d.limit.load(std::memory_order_relaxed);
            const float ceiling = FromDecibels(d.ceiling.load(std::memory_order_relaxed));
            const float limitRelease = Smoothing(100.f, d.rate);
            const float duckTarget = d.duckTarget.load(std::memory_order_relaxed);
            const float duckSmoothing = Smoothing(1000.f * (duckTarget < d.duck ? d.duckAttack.load(std::memory_order_relaxed)
                                                                                 : d.duckRelease.load(std::memory_order_relaxed)), d.rate);
            float least = 1.f, loudest = 0.f;
            for (ma_uint32 f = 0; f < frames; ++f)
            {
                float peak = 0.f;
                for (ma_uint32 c = 0; c < channels; ++c)
                    peak = std::max(peak, std::abs(x[f * channels + c]));
                float gain = 1.f;
                if (compress)
                {
                    // The level followed (quickly up, slowly down); above the threshold, the part over it
                    // brought down to 1/ratio.
                    d.level = peak + (peak > d.level ? attack : release) * (d.level - peak);
                    if (d.level > threshold)
                        gain = std::pow(d.level / threshold, slope);
                }
                d.duck = duckTarget + duckSmoothing * (d.duck - duckTarget);
                float reduce = gain;
                gain *= makeup * d.duck;
                if (limit)
                {
                    // Up at once (so nothing passes over the ceiling), back down over 100 ms.
                    const float level = peak * gain;
                    d.limitLevel = level > d.limitLevel ? level : level + limitRelease * (d.limitLevel - level);
                    if (d.limitLevel > ceiling)
                    {
                        const float cut = ceiling / d.limitLevel;
                        gain *= cut;
                        reduce *= cut;
                    }
                }
                least = std::min(least, reduce);
                for (ma_uint32 c = 0; c < channels; ++c)
                    y[f * channels + c] = x[f * channels + c] * gain;
                loudest = std::max(loudest, peak * gain);
            }
            if (loudest > d.peak.load(std::memory_order_relaxed))
                d.peak.store(loudest, std::memory_order_relaxed);
            d.reduction.store(20.f * std::log10(std::max(least, 1e-6f)), std::memory_order_relaxed);
        }

        ma_node_vtable g_dynamicsVtable = { ProcessDynamics, nullptr, 1, 1, 0 };

        void InitDynamics(Dynamics& d, ma_node_graph* graph, ma_uint32 channels, ma_uint32 rate)
        {
            d.channels = channels;
            d.rate = float(rate);
            ma_node_config config = ma_node_config_init();
            config.vtable = &g_dynamicsVtable;
            config.pInputChannels = &channels;
            config.pOutputChannels = &channels;
            ma_node_init(graph, &config, nullptr, &d.base);
        }
    }

    const char* SoundBusName(int bus) { return bus >= 0 && bus < kBusCount ? kBusNames[bus] : ""; }

    int SoundBusOf(const std::string& name)
    {
        for (int bus = 0; bus < kBusCount; ++bus)
            if (name == kBusNames[bus])
                return bus;
        return -1;
    }

    bool ReadSoundInfo(const std::vector<uint8_t>& bytes, SoundInfo& info, std::string& error)
    {
        info = {};
        const ma_encoding_format format = Sniff(bytes);
        if (format == ma_encoding_format_unknown)
        {
            error = "not a sound file this engine reads (WAV, Ogg Vorbis, FLAC or MP3)";
            return false;
        }
        ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 0, 0);
        config.encodingFormat = format;
        ma_decoder decoder;
        const ma_result result = ma_decoder_init_memory(bytes.data(), bytes.size(), &config, &decoder);
        if (result != MA_SUCCESS)
        {
            error = "it can't be read as " + std::string(FormatName(format)) + " (" + Reason(result) + ")";
            return false;
        }
        ma_uint64 frames = 0;
        ma_decoder_get_length_in_pcm_frames(&decoder, &frames);
        info.channels = decoder.outputChannels;
        info.sampleRate = decoder.outputSampleRate;
        info.frames = frames;
        info.seconds = info.sampleRate ? double(frames) / double(info.sampleRate) : 0.0;
        info.format = FormatName(format);
        ma_decoder_uninit(&decoder);
        return true;
    }

    namespace
    {
        // miniaudio's file reading for streams (S4a): its callbacks first (miniaudio reads them from the
        // start of what it's given), then how a name's file is found.
        struct StreamOwner
        {
            ma_vfs_callbacks callbacks;
            std::function<bool(const std::string&, SoundStreamSpan&)> locate;
        };
        ma_vfs_callbacks StreamCallbacks();
    }

    struct SoundSystem::Voice
    {
        uint32_t number = 0;
        bool stopping = false;   // fading out after Stop
        int bus = -1;            // (-1: none, straight to the output)
        std::shared_ptr<const std::vector<uint8_t>> bytes;
        SoundDataRef data;
        bool streamed = false;   // (its sound owns its decoder: miniaudio's stream)
        ma_decoder decoder;
        ma_sound sound;
    };

    struct SoundSystem::State
    {
        ma_engine engine;
        bool started = false;
        bool device = false;
        // A sound playing: its file's bytes, read as it plays, and miniaudio's sound over them.
        // Streaming (S4a): miniaudio's file reading goes through `vfs`, which finds a name's file and
        // part of it with `locate` (a game's sound inside its pack).
        StreamOwner vfs;
        std::vector<std::unique_ptr<Voice>> voices;
        uint32_t next = 1;
        // A bus: a group in miniaudio's mixing graph (its sounds feed it), then its dynamics (the
        // compressor, ducking, Master's limiter), then a low-pass filter (the muffling), then the bus it
        // feeds (Master: the output).
        struct Bus
        {
            std::string name;
            int parent = -1;   // (-1: the output)
            int duckedBy = -1;
            float duckTo = 1.f;   // (a share)
            float loudness = -18.f;   // its Loudness Target (LUFS: Normalize)
            ma_sound_group group;
            Dynamics dynamics;
            ma_lpf_node filter;
            float volume = 1.f;
            bool muted = false, soloed = false;   // (the Mixer panel's, while testing)
            float fade = 1.f;   // (FadeBus's target)
            bool paused = false;
            // Muffling, moved on by Update by the mixer's clock (in frames).
            float muffleFrom = 0.f, muffleTo = 0.f, muffleNow = 0.f;
            ma_uint64 muffleStart = 0, muffleFrames = 0;
        };
        std::vector<std::unique_ptr<Bus>> buses;   // (the six, then the project's own)
        bool busesMade = false;

        Voice* Find(uint32_t number) const
        {
            for (const std::unique_ptr<Voice>& voice : voices)
                if (voice->number == number)
                    return voice.get();
            return nullptr;
        }
        static void Release(Voice& voice)
        {
            ma_sound_uninit(&voice.sound);
            if (!voice.streamed)
                ma_decoder_uninit(&voice.decoder);
        }
    };

    bool DecodeSound(const std::vector<uint8_t>& bytes, std::vector<float>& samples, SoundInfo& info, std::string& error)
    {
        samples.clear();
        if (!ReadSoundInfo(bytes, info, error))
            return false;
        ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 0, 0);
        config.encodingFormat = Sniff(bytes);
        ma_decoder decoder;
        if (ma_decoder_init_memory(bytes.data(), bytes.size(), &config, &decoder) != MA_SUCCESS)
        {
            error = "it can't be read";
            return false;
        }
        // (Read in pieces: a length a format can't say beforehand, MP3's, is found by reading to the end.)
        std::vector<float> piece(size_t(4096) * std::max(info.channels, 1u));
        for (;;)
        {
            ma_uint64 read = 0;
            ma_decoder_read_pcm_frames(&decoder, piece.data(), 4096, &read);
            samples.insert(samples.end(), piece.begin(), piece.begin() + std::ptrdiff_t(read * info.channels));
            if (read < 4096)
                break;
        }
        ma_decoder_uninit(&decoder);
        info.frames = info.channels ? samples.size() / info.channels : 0;
        info.seconds = info.sampleRate ? double(info.frames) / double(info.sampleRate) : 0.0;
        return true;
    }

    namespace
    {
        // A streamed file: the part of a file that is the sound (all of it, or a sound in a game's pack).
        struct StreamFile
        {
            std::ifstream in;
            uint64_t start = 0, size = 0, at = 0;
        };

        ma_result StreamOpen(ma_vfs* vfs, const char* path, ma_uint32 mode, ma_vfs_file* file)
        {
            auto* state = static_cast<StreamOwner*>(vfs);
            if (!path || !file || (mode & MA_OPEN_MODE_WRITE))
                return MA_INVALID_ARGS;
            SoundStreamSpan span;
            if (!state->locate || !state->locate(path, span))
                return MA_DOES_NOT_EXIST;
            auto stream = std::make_unique<StreamFile>();
            stream->in.open(std::filesystem::u8path(span.file), std::ios::binary);
            if (!stream->in)
                return MA_DOES_NOT_EXIST;
            stream->start = span.offset;
            stream->size = span.size;
            stream->in.seekg(std::streamoff(span.offset));
            *file = stream.release();
            return MA_SUCCESS;
        }

        ma_result StreamOpenW(ma_vfs*, const wchar_t*, ma_uint32, ma_vfs_file*) { return MA_NOT_IMPLEMENTED; }

        ma_result StreamClose(ma_vfs*, ma_vfs_file file)
        {
            delete static_cast<StreamFile*>(file);
            return MA_SUCCESS;
        }

        ma_result StreamRead(ma_vfs*, ma_vfs_file file, void* out, size_t bytes, size_t* read)
        {
            auto* stream = static_cast<StreamFile*>(file);
            const uint64_t left = stream->size - std::min(stream->at, stream->size);
            const size_t want = size_t(std::min<uint64_t>(bytes, left));
            stream->in.clear();
            stream->in.seekg(std::streamoff(stream->start + stream->at));
            stream->in.read(static_cast<char*>(out), std::streamsize(want));
            const size_t got = size_t(std::max<std::streamsize>(stream->in.gcount(), 0));
            stream->at += got;
            if (read)
                *read = got;
            return got == 0 && bytes > 0 ? MA_AT_END : MA_SUCCESS;
        }

        ma_result StreamWrite(ma_vfs*, ma_vfs_file, const void*, size_t, size_t*) { return MA_NOT_IMPLEMENTED; }

        ma_result StreamSeek(ma_vfs*, ma_vfs_file file, ma_int64 offset, ma_seek_origin origin)
        {
            auto* stream = static_cast<StreamFile*>(file);
            const int64_t base = origin == ma_seek_origin_start ? 0 : origin == ma_seek_origin_current ? int64_t(stream->at) : int64_t(stream->size);
            const int64_t to = base + offset;
            if (to < 0 || uint64_t(to) > stream->size)
                return MA_BAD_SEEK;
            stream->at = uint64_t(to);
            return MA_SUCCESS;
        }

        ma_result StreamTell(ma_vfs*, ma_vfs_file file, ma_int64* cursor)
        {
            *cursor = ma_int64(static_cast<StreamFile*>(file)->at);
            return MA_SUCCESS;
        }

        ma_result StreamInfo(ma_vfs*, ma_vfs_file file, ma_file_info* info)
        {
            info->sizeInBytes = static_cast<StreamFile*>(file)->size;
            return MA_SUCCESS;
        }

        ma_vfs_callbacks StreamCallbacks()
        {
            ma_vfs_callbacks callbacks{};
            callbacks.onOpen = StreamOpen;
            callbacks.onOpenW = StreamOpenW;
            callbacks.onClose = StreamClose;
            callbacks.onRead = StreamRead;
            callbacks.onWrite = StreamWrite;
            callbacks.onSeek = StreamSeek;
            callbacks.onTell = StreamTell;
            callbacks.onInfo = StreamInfo;
            return callbacks;
        }
    }

    void SoundSystem::SetStreamLocator(std::function<bool(const std::string& name, SoundStreamSpan& span)> locate)
    {
        m_state->vfs.locate = std::move(locate);
    }

    size_t SoundSystem::StreamingCount() const
    {
        size_t count = 0;
        for (const std::unique_ptr<Voice>& voice : m_state->voices)
            count += voice->streamed ? 1 : 0;
        return count;
    }

    SoundSystem::SoundSystem() : m_state(std::make_unique<State>()) {}

    SoundSystem::~SoundSystem() { Shutdown(); }

    bool SoundSystem::Start(bool device, std::string& error)
    {
        Shutdown();
        ma_engine_config config = ma_engine_config_init();
        m_state->vfs.callbacks = StreamCallbacks();
        config.pResourceManagerVFS = &m_state->vfs;
        if (!device)
        {
            config.noDevice = MA_TRUE;
            config.channels = 2;
            config.sampleRate = 48000;
        }
        ma_result result = ma_engine_init(&config, &m_state->engine);
        if (result != MA_SUCCESS && device)
        {
            // No audio device (none plugged in, or the system's audio off): mix to nothing, so the game
            // runs the same, silent.
            error = "no audio device (" + Reason(result) + "): the game runs silent";
            config.noDevice = MA_TRUE;
            config.channels = 2;
            config.sampleRate = 48000;
            result = ma_engine_init(&config, &m_state->engine);
            if (result != MA_SUCCESS)
                return false;
            m_state->started = true;
            m_state->device = false;
            return false;
        }
        if (result != MA_SUCCESS)
        {
            error = "the sound mixer couldn't start (" + Reason(result) + ")";
            return false;
        }
        m_state->started = true;
        m_state->device = device;
        ma_engine_set_volume(&m_state->engine, m_muted ? 0.f : 1.f);
        MakeBuses();
        return true;
    }

    void SoundSystem::MakeBuses()
    {
        for (int i = 0; i < kBusCount; ++i)
            AddBus(kBusNames[i], i == kBusMaster ? -1 : int(kBusMaster));
        m_state->busesMade = true;
        // (Master's limiter on, as a project's mixing has it unless it says otherwise.)
        m_state->buses[kBusMaster]->dynamics.limit = true;
        m_state->buses[kBusMaster]->dynamics.ceiling = -1.f;
    }

    int SoundSystem::AddBus(const std::string& name, int parent)
    {
        ma_engine& engine = m_state->engine;
        const ma_uint32 channels = ma_engine_get_channels(&engine), rate = ma_engine_get_sample_rate(&engine);
        auto bus = std::make_unique<State::Bus>();
        bus->name = name;
        bus->parent = parent;
        ma_sound_group_config config = ma_sound_group_config_init_2(&engine);
        config.flags = MA_SOUND_FLAG_NO_SPATIALIZATION;
        // (Volume changes eased over 10 ms, so a slider dragged doesn't crackle.)
        config.volumeSmoothTimeInPCMFrames = rate / 100;
        ma_sound_group_init_ex(&engine, &config, &bus->group);
        InitDynamics(bus->dynamics, ma_engine_get_node_graph(&engine), channels, rate);
        const ma_lpf_node_config filter = ma_lpf_node_config_init(channels, rate, MuffleCutoff(0.f, rate), 2);
        ma_lpf_node_init(ma_engine_get_node_graph(&engine), &filter, nullptr, &bus->filter);
        ma_node_attach_output_bus(&bus->group, 0, &bus->dynamics, 0);
        ma_node_attach_output_bus(&bus->dynamics, 0, &bus->filter, 0);
        ma_node* feeds = parent < 0 ? ma_engine_get_endpoint(&engine) : static_cast<ma_node*>(&m_state->buses[parent]->group);
        ma_node_attach_output_bus(&bus->filter, 0, feeds, 0);
        m_state->buses.push_back(std::move(bus));
        return int(m_state->buses.size()) - 1;
    }

    void SoundSystem::RemoveBusesFrom(int first)
    {
        // Their sounds first (a sound's group must outlive it), then the buses, last made first.
        auto& voices = m_state->voices;
        for (size_t i = 0; i < voices.size();)
            if (voices[i]->bus >= first)
            {
                State::Release(*voices[i]);
                voices.erase(voices.begin() + std::ptrdiff_t(i));
            }
            else
                ++i;
        while (int(m_state->buses.size()) > first)
        {
            State::Bus& bus = *m_state->buses.back();
            ma_sound_group_uninit(&bus.group);
            ma_node_uninit(&bus.dynamics, nullptr);
            ma_lpf_node_uninit(&bus.filter, nullptr);
            m_state->buses.pop_back();
        }
    }

    void SoundSystem::Shutdown()
    {
        if (!m_state || !m_state->started)
            return;
        for (std::unique_ptr<Voice>& voice : m_state->voices)
            State::Release(*voice);
        m_state->voices.clear();
        RemoveBusesFrom(0);
        m_state->busesMade = false;
        ma_engine_uninit(&m_state->engine);
        m_state->started = false;
        m_state->device = false;
    }

    bool SoundSystem::Running() const { return m_state->started; }
    bool SoundSystem::HasDevice() const { return m_state->started && m_state->device; }

    uint32_t SoundSystem::Play(std::shared_ptr<const std::vector<uint8_t>> bytes, float volume, std::string& error)
    {
        SoundStart start;
        start.volume = volume;
        return Play(std::move(bytes), start, error);
    }

    namespace
    {
        // A looping sound's loop between its loop points (frames at its rate), when it has them.
        void SetLoopPoints(ma_data_source* source, ma_uint32 rate, const SoundData& data)
        {
            if (!source || rate == 0 || (data.loopStart <= 0.0 && data.loopEnd <= 0.0))
                return;
            const ma_uint64 first = ma_uint64(std::max(data.loopStart, 0.0) * rate);
            const ma_uint64 last = data.loopEnd > data.loopStart ? ma_uint64(data.loopEnd * rate) : ~ma_uint64(0);
            ma_data_source_set_loop_point_in_pcm_frames(source, first, last);
        }
    }

    uint32_t SoundSystem::Play(const SoundDataRef& data, const SoundStart& start, std::string& error)
    {
        if (!data)
        {
            error = "no sound";
            return 0;
        }
        // Normalize: its measured loudness brought to its bus's target (Master's for none).
        SoundStart adjusted = start;
        if (!std::isnan(data->loudness) && !m_state->buses.empty())
        {
            const int bus = start.bus >= 0 && start.bus < int(m_state->buses.size()) ? start.bus : int(kBusMaster);
            LoudnessMeasure measured;
            measured.lufs = data->loudness;
            adjusted.volume *= FromDecibels(NormalizeGainDb(measured, m_state->buses[size_t(bus)]->loudness));
        }
        if (data->stream.empty())
        {
            const uint32_t number = Play(std::shared_ptr<const std::vector<uint8_t>>(data, &data->bytes), adjusted, error);
            if (Voice* voice = number ? m_state->Find(number) : nullptr; voice && start.loop)
                SetLoopPoints(&voice->decoder, voice->decoder.outputSampleRate, *data);
            return number;
        }
        if (!m_state->started)
        {
            error = "sound isn't running";
            return 0;
        }
        // Streamed: miniaudio's resource manager reads it through our file reading (StreamCallbacks), a
        // little ahead, on its own thread.
        auto voice = std::make_unique<Voice>();
        voice->data = data;
        voice->streamed = true;
        const ma_uint32 flags = ma_uint32(MA_SOUND_FLAG_STREAM) | (start.placed ? 0u : ma_uint32(MA_SOUND_FLAG_NO_SPATIALIZATION));
        ma_sound_group* bus = start.bus >= 0 && start.bus < int(m_state->buses.size()) ? &m_state->buses[start.bus]->group : nullptr;
        voice->bus = bus ? start.bus : -1;
        const ma_result result = ma_sound_init_from_file(&m_state->engine, data->stream.c_str(), flags, bus, nullptr, &voice->sound);
        if (result != MA_SUCCESS)
        {
            error = "it couldn't be streamed (" + Reason(result) + ")";
            return 0;
        }
        if (start.loop)
        {
            ma_uint32 rate = 0;
            ma_sound_get_data_format(&voice->sound, nullptr, nullptr, &rate, nullptr, 0);
            SetLoopPoints(ma_sound_get_data_source(&voice->sound), rate, *data);
        }
        return StartVoice(std::move(voice), adjusted);
    }

    uint32_t SoundSystem::Play(std::shared_ptr<const std::vector<uint8_t>> bytes, const SoundStart& start, std::string& error)
    {
        if (!m_state->started)
        {
            error = "sound isn't running";
            return 0;
        }
        if (!bytes || bytes->empty())
        {
            error = "the sound file is empty";
            return 0;
        }
        const ma_encoding_format format = Sniff(*bytes);
        if (format == ma_encoding_format_unknown)
        {
            error = "not a sound file this engine reads (WAV, Ogg Vorbis, FLAC or MP3)";
            return 0;
        }
        auto voice = std::make_unique<Voice>();
        voice->bytes = std::move(bytes);
        ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 0, 0);
        config.encodingFormat = format;
        ma_result result = ma_decoder_init_memory(voice->bytes->data(), voice->bytes->size(), &config, &voice->decoder);
        if (result != MA_SUCCESS)
        {
            error = "it can't be read as " + std::string(FormatName(format)) + " (" + Reason(result) + ")";
            return 0;
        }
        // Placed: panned by its place in the listener's space (SoundScene works out where each sound is
        // from the listener: +X right, -Z ahead), with no distance falloff of miniaudio's (SoundScene's,
        // in the volume) and no Doppler. (Its attenuation is left on, with a Near so large it never
        // falls off: "none" skips the panning, and the volume with it.)
        const ma_uint32 flags = start.placed ? 0u : ma_uint32(MA_SOUND_FLAG_NO_SPATIALIZATION);
        ma_sound_group* bus = start.bus >= 0 && start.bus < int(m_state->buses.size()) ? &m_state->buses[start.bus]->group : nullptr;
        voice->bus = bus ? start.bus : -1;
        result = ma_sound_init_from_data_source(&m_state->engine, &voice->decoder, flags, bus, &voice->sound);
        if (result != MA_SUCCESS)
        {
            ma_decoder_uninit(&voice->decoder);
            error = "it couldn't be played (" + Reason(result) + ")";
            return 0;
        }
        return StartVoice(std::move(voice), start);
    }

    uint32_t SoundSystem::StartVoice(std::unique_ptr<Voice> voice, const SoundStart& start)
    {
        if (start.placed)
        {
            ma_sound_set_positioning(&voice->sound, ma_positioning_relative);
            ma_sound_set_attenuation_model(&voice->sound, ma_attenuation_model_linear);
            ma_sound_set_min_distance(&voice->sound, 1.0e7f);
            ma_sound_set_max_distance(&voice->sound, 2.0e7f);
            ma_sound_set_doppler_factor(&voice->sound, 0.f);
            ma_sound_set_position(&voice->sound, start.position[0], start.position[1], start.position[2]);
        }
        ma_sound_set_volume(&voice->sound, std::max(start.volume, 0.f));
        ma_sound_set_pitch(&voice->sound, std::clamp(start.pitch, 0.05f, 8.f));
        ma_sound_set_looping(&voice->sound, start.loop ? MA_TRUE : MA_FALSE);
        // (A few milliseconds at least: a sound starting mid-wave clicks.)
        ma_sound_set_fade_in_milliseconds(&voice->sound, 0.f, 1.f, ma_uint64(std::max(start.fadeIn * 1000.f, kRampMilliseconds)));
        ma_sound_start(&voice->sound);
        voice->number = m_state->next++;
        if (m_state->next == 0)
            m_state->next = 1;
        const uint32_t number = voice->number;
        m_state->voices.push_back(std::move(voice));
        return number;
    }

    void SoundSystem::Stop(uint32_t sound, float fadeSeconds)
    {
        Voice* voice = m_state->Find(sound);
        if (!voice || voice->stopping)
            return;
        // Faded out (a few milliseconds at least), then let go by Update once silent. It counts as
        // stopped from now.
        voice->stopping = true;
        ma_sound_stop_with_fade_in_milliseconds(&voice->sound, ma_uint64(std::max(fadeSeconds * 1000.f, kRampMilliseconds)));
    }

    void SoundSystem::FadeTo(uint32_t sound, float volume, float seconds)
    {
        if (Voice* voice = m_state->Find(sound); voice && !voice->stopping)
            ma_sound_set_fade_in_milliseconds(&voice->sound, -1.f, std::max(volume, 0.f), ma_uint64(std::max(seconds * 1000.f, kRampMilliseconds)));
    }

    void SoundSystem::SetVolume(uint32_t sound, float volume)
    {
        if (Voice* voice = m_state->Find(sound))
            ma_sound_set_volume(&voice->sound, std::max(volume, 0.f));
    }

    void SoundSystem::SetPitch(uint32_t sound, float pitch)
    {
        if (Voice* voice = m_state->Find(sound))
            ma_sound_set_pitch(&voice->sound, std::clamp(pitch, 0.05f, 8.f));
    }

    void SoundSystem::SetPosition(uint32_t sound, const float position[3])
    {
        if (Voice* voice = m_state->Find(sound))
            ma_sound_set_position(&voice->sound, position[0], position[1], position[2]);
    }

    void SoundSystem::StopAll()
    {
        for (std::unique_ptr<Voice>& voice : m_state->voices)
            State::Release(*voice);
        m_state->voices.clear();
    }

    bool SoundSystem::IsPlaying(uint32_t sound) const
    {
        const Voice* voice = m_state->Find(sound);
        return voice && !voice->stopping && !ma_sound_at_end(&voice->sound);
    }

    double SoundSystem::Position(uint32_t sound) const
    {
        const Voice* voice = m_state->Find(sound);
        if (!voice)
            return 0.0;
        float seconds = 0.f;
        ma_sound_get_cursor_in_seconds(const_cast<ma_sound*>(&voice->sound), &seconds);
        return seconds;
    }

    void SoundSystem::SetMuted(bool muted)
    {
        m_muted = muted;
        if (m_state->started)
            ma_engine_set_volume(&m_state->engine, muted ? 0.f : 1.f);
    }

    void SoundSystem::SetBusVolume(int bus, float volume)
    {
        if (bus < 0 || bus >= int(m_state->buses.size()))
            return;
        m_state->buses[bus]->volume = std::max(volume, 0.f);
        ApplyAudible();
    }

    void SoundSystem::ApplyAudible()
    {
        // Heard: not muted, and, while any bus is soloed, soloed itself, feeding one that is, or fed by
        // one (Master, when Voice is soloed).
        auto& buses = m_state->buses;
        bool anySolo = false;
        for (const auto& bus : buses)
            anySolo |= bus->soloed;
        for (size_t i = 0; i < buses.size(); ++i)
        {
            bool heard = !buses[i]->muted;
            if (heard && anySolo)
            {
                bool related = false;
                for (int b = int(i); b >= 0 && !related; b = buses[size_t(b)]->parent)
                    related = buses[size_t(b)]->soloed;   // (it, or a bus it feeds, is soloed)
                for (size_t j = 0; j < buses.size() && !related; ++j)
                    if (buses[j]->soloed)
                        for (int b = buses[j]->parent; b >= 0 && !related; b = buses[size_t(b)]->parent)
                            related = b == int(i);   // (a soloed bus feeds it)
                heard = related;
            }
            ma_sound_group_set_volume(&buses[i]->group, heard ? buses[i]->volume : 0.f);
        }
    }

    void SoundSystem::SetBusMuted(int bus, bool muted)
    {
        if (bus < 0 || bus >= int(m_state->buses.size()))
            return;
        m_state->buses[size_t(bus)]->muted = muted;
        ApplyAudible();
    }

    void SoundSystem::SetBusSoloed(int bus, bool soloed)
    {
        if (bus < 0 || bus >= int(m_state->buses.size()))
            return;
        m_state->buses[size_t(bus)]->soloed = soloed;
        ApplyAudible();
    }

    bool SoundSystem::BusMuted(int bus) const { return bus >= 0 && bus < int(m_state->buses.size()) && m_state->buses[size_t(bus)]->muted; }
    bool SoundSystem::BusSoloed(int bus) const { return bus >= 0 && bus < int(m_state->buses.size()) && m_state->buses[size_t(bus)]->soloed; }

    float SoundSystem::TakeBusPeak(int bus)
    {
        if (bus < 0 || bus >= int(m_state->buses.size()))
            return 0.f;
        return m_state->buses[size_t(bus)]->dynamics.peak.exchange(0.f);
    }

    void SoundSystem::SetDefaultVolumes(const GameAudio& settings)
    {
        const GameAudio mixing = settings.Clamped();
        for (int i = 0; i < kBusCount; ++i)
            SetBusVolume(i, mixing.buses[i].volume);
        for (const OwnBus& own : mixing.own)
            SetBusVolume(BusOf(own.name), own.mixing.volume);
    }

    float SoundSystem::BusVolume(int bus) const { return bus >= 0 && bus < int(m_state->buses.size()) ? m_state->buses[bus]->volume : 0.f; }

    void SoundSystem::FadeBus(int bus, float share, float seconds)
    {
        if (bus < 0 || bus >= int(m_state->buses.size()))
            return;
        m_state->buses[bus]->fade = std::max(share, 0.f);
        ma_sound_group_set_fade_in_milliseconds(&m_state->buses[bus]->group, -1.f, m_state->buses[bus]->fade,
            ma_uint64(std::max(seconds * 1000.f, kRampMilliseconds)));
    }

    float SoundSystem::BusFade(int bus) const
    {
        if (bus < 0 || bus >= int(m_state->buses.size()))
            return 1.f;
        return ma_sound_group_get_current_fade_volume(const_cast<ma_sound_group*>(&m_state->buses[bus]->group));
    }

    void SoundSystem::Muffle(int bus, float amount, float seconds)
    {
        if (bus < 0 || bus >= int(m_state->buses.size()))
            return;
        State::Bus& b = *m_state->buses[bus];
        b.muffleFrom = b.muffleNow;
        b.muffleTo = std::clamp(amount, 0.f, 1.f);
        b.muffleStart = ma_engine_get_time_in_pcm_frames(&m_state->engine);
        b.muffleFrames = ma_uint64(std::max(seconds, 0.f) * float(ma_engine_get_sample_rate(&m_state->engine)));
        if (b.muffleFrames == 0)
            UpdateMuffle(bus, b.muffleTo);
    }

    float SoundSystem::BusMuffle(int bus) const { return bus >= 0 && bus < int(m_state->buses.size()) ? m_state->buses[bus]->muffleNow : 0.f; }

    void SoundSystem::UpdateMuffle(int bus, float amount)
    {
        State::Bus& b = *m_state->buses[bus];
        if (std::abs(amount - b.muffleNow) < 0.002f && amount != b.muffleTo)
            return;   // (too small a step to hear: the filter's set again only when it moves enough)
        if (amount == b.muffleNow)
            return;
        b.muffleNow = amount;
        const ma_uint32 rate = ma_engine_get_sample_rate(&m_state->engine);
        const ma_lpf_config config = ma_lpf_config_init(ma_format_f32, ma_engine_get_channels(&m_state->engine), rate, MuffleCutoff(amount, rate), 2);
        ma_lpf_node_reinit(&config, &b.filter);
    }

    void SoundSystem::PauseBus(int bus, bool paused)
    {
        if (bus < 0 || bus >= int(m_state->buses.size()) || m_state->buses[bus]->paused == paused)
            return;
        // (A stopped group doesn't read its sounds: they hold where they are.)
        m_state->buses[bus]->paused = paused;
        if (paused)
            ma_sound_group_stop(&m_state->buses[bus]->group);
        else
            ma_sound_group_start(&m_state->buses[bus]->group);
    }

    bool SoundSystem::BusPaused(int bus) const { return bus >= 0 && bus < int(m_state->buses.size()) && m_state->buses[bus]->paused; }

    void SoundSystem::SetMixing(const GameAudio& settings)
    {
        if (!m_state->busesMade)
            return;
        const GameAudio mixing = settings.Clamped();
        // The project's own buses: made again only when their names or what they feed changed (their
        // sounds stop then).
        bool same = m_state->buses.size() == size_t(kBusCount) + mixing.own.size();
        for (size_t i = 0; same && i < mixing.own.size(); ++i)
        {
            const State::Bus& bus = *m_state->buses[size_t(kBusCount) + i];
            same = bus.name == mixing.own[i].name && bus.parent == SoundBusOf(mixing.own[i].feeds);
        }
        if (!same)
        {
            RemoveBusesFrom(kBusCount);
            for (const OwnBus& own : mixing.own)
                AddBus(own.name, std::max(SoundBusOf(own.feeds), 0));
        }
        auto apply = [&](State::Bus& bus, const BusMixing& m) {
            Dynamics& d = bus.dynamics;
            d.compress = m.compress;
            d.threshold = m.threshold;
            d.ratio = m.ratio;
            d.attack = m.attack;
            d.release = m.release;
            d.makeup = m.makeup;
            d.duckAttack = m.duckAttack;
            d.duckRelease = m.duckRelease;
            bus.duckedBy = m.duckedBy.empty() ? -1 : BusOf(m.duckedBy);
            bus.duckTo = FromDecibels(m.duckTo);
            bus.loudness = m.loudness;
        };
        for (int i = 0; i < kBusCount; ++i)
            apply(*m_state->buses[size_t(i)], mixing.buses[i]);
        for (size_t i = 0; i < mixing.own.size(); ++i)
            apply(*m_state->buses[size_t(kBusCount) + i], mixing.own[i].mixing);
        m_state->buses[kBusMaster]->dynamics.limit = mixing.limiter;
        m_state->buses[kBusMaster]->dynamics.ceiling = mixing.limiterCeiling;
    }

    int SoundSystem::BusOf(const std::string& name) const
    {
        for (size_t i = 0; i < m_state->buses.size(); ++i)
            if (m_state->buses[i]->name == name)
                return int(i);
        return -1;
    }

    int SoundSystem::BusCount() const { return int(m_state->buses.size()); }

    std::string SoundSystem::BusName(int bus) const
    {
        return bus >= 0 && bus < int(m_state->buses.size()) ? m_state->buses[size_t(bus)]->name : std::string();
    }

    float SoundSystem::BusReduction(int bus) const
    {
        return bus >= 0 && bus < int(m_state->buses.size()) ? m_state->buses[size_t(bus)]->dynamics.reduction.load() : 0.f;
    }

    void SoundSystem::ResetBuses()
    {
        if (!m_state->busesMade)
            return;
        for (const auto& bus : m_state->buses)
            bus->muted = bus->soloed = false;
        for (int bus = 0; bus < int(m_state->buses.size()); ++bus)
        {
            SetBusVolume(bus, 1.f);
            FadeBus(bus, 1.f, 0.f);
            Muffle(bus, 0.f, 0.f);
            PauseBus(bus, false);
        }
    }

    void SoundSystem::Update()
    {
        if (m_state->busesMade)
        {
            const ma_uint64 now = ma_engine_get_time_in_pcm_frames(&m_state->engine);
            for (int bus = 0; bus < int(m_state->buses.size()); ++bus)
            {
                const State::Bus& b = *m_state->buses[bus];
                if (b.muffleNow == b.muffleTo)
                    continue;
                const float t = b.muffleFrames == 0 ? 1.f : std::min(1.f, float(double(now - b.muffleStart) / double(b.muffleFrames)));
                UpdateMuffle(bus, t >= 1.f ? b.muffleTo : b.muffleFrom + (b.muffleTo - b.muffleFrom) * t);
            }
        }
        // Ducking: a bus ducked while anything plays on the bus that ducks it (or on a bus feeding that).
        if (m_state->busesMade)
        {
            std::vector<char> sounding(m_state->buses.size(), 0);
            for (const std::unique_ptr<Voice>& voice : m_state->voices)
                if (!voice->stopping && !ma_sound_at_end(&voice->sound) && ma_sound_is_playing(&voice->sound))
                    for (int bus = voice->bus; bus >= 0 && !sounding[size_t(bus)]; bus = m_state->buses[size_t(bus)]->parent)
                        sounding[size_t(bus)] = 1;
            for (const std::unique_ptr<State::Bus>& bus : m_state->buses)
                bus->dynamics.duckTarget = bus->duckedBy >= 0 && sounding[size_t(bus->duckedBy)] ? bus->duckTo : 1.f;
        }
        auto& voices = m_state->voices;
        for (size_t i = 0; i < voices.size();)
            if (ma_sound_at_end(&voices[i]->sound) || (voices[i]->stopping && !ma_sound_is_playing(&voices[i]->sound)))
            {
                State::Release(*voices[i]);
                voices.erase(voices.begin() + std::ptrdiff_t(i));
            }
            else
                ++i;
    }

    size_t SoundSystem::PlayingCount() const { return m_state->voices.size(); }

    void SoundSystem::Render(float* out, uint64_t frames)
    {
        if (!m_state->started || m_state->device)
        {
            std::fill(out, out + frames * 2, 0.f);
            return;
        }
        ma_uint64 read = 0;
        ma_engine_read_pcm_frames(&m_state->engine, out, frames, &read);
        std::fill(out + read * 2, out + frames * 2, 0.f);
    }
}
