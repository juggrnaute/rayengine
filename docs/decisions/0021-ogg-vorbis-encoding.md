# Decision 0021: game builds compress sounds to Ogg Vorbis with libvorbis

Status: **accepted** by the author, 2026-11-18 ("fine with OGG then"; S4c's three choices: "agreed"). The
plan: `docs/plans/sound.md`, step S4c.

## Context

Sounds sit in a project as whatever the artist has, usually WAV: the best copy to work from, and
the one every import setting (Trim Silence, Force Mono, Sample Rate, the DC offset) is worked out
on. A game shipping them as WAV is about ten times bigger than it needs to be. Compressing once, at
the end, from the processed WAV keeps quality (never Ogg to Ogg) and keeps the project simple.

Considered: Ogg Vorbis (open, free of patents, every engine reads it; miniaudio already decodes it
through the stb_vorbis it ships); FLAC (lossless, about half WAV's size: too big for music and
ambience); Opus (better at low bit rates, but needs libopus to decode as well: a second decoder in
every game); MP3 (larger at the same quality; its encoders' licences mixed).

## Decision

**Ogg Vorbis, encoded with Xiph's libvorbis** (`external/vorbis`, 1.3.7, and its `external/ogg`,
1.3.6: submodules, unmodified, BSD licence). Only the encoder is built (`vorbis_enc`, in
`src/CMakeLists.txt`: their sources listed directly, Ogg's `config_types.h` generated as its CMake
does); decoding stays miniaudio's stb_vorbis, so games carry no second decoder.

- Each sound is prepared once (`audio/SoundPrepare`: its import settings worked out on the decoded
  audio) into `Cache/Sounds/<guid>-<hash>.wav`, 16-bit, which the editor plays. A game build packs
  that, or its Ogg (`<guid>-<hash>-q<quality>.ogg`, encoded once a version and quality) where the
  sound's **Compress** is on (the default, for every sound), stored under the sound's own name, so
  the game reads it as it read the source: nothing about playing a sound changes.
- One quality for the project (Build Settings > Audio, **Compression Quality**, Vorbis's 0 to 10, 5
  by default: about 160 kbit/s stereo), not one a sound (one knob is easier to reason about).

## Consequences

- Built games are about a tenth the size in sound; a compressed sound costs decoding while it plays
  (on the sound thread, about 1% of a core a stereo voice; none of the frame's). A short sound
  played dozens of times at once can turn Compress off.
- The first build after a change of quality encodes every sound again (a few seconds a minute of
  audio); the next builds reuse the cache.
- The BSD licences of libogg and libvorbis ship in `licenses` beside the editor and every game.
