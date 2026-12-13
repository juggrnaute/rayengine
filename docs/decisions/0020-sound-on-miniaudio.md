# Decision 0020: sound is built on miniaudio

Status: **accepted** by the author, 2026-11-17 ("miniaudio sounds good"). The plan: `docs/plans/sound.md`.

## Context

A game needs to open the audio device, decode sound files, mix many sounds on a thread of its own
that a slow frame can't stall, and place them in the world (louder near, panned left and right).
Every part of sound (assets, components, the code API, game builds) is built on whatever does that,
so changing it later means redoing most of the work.

Considered (the plan's table): miniaudio; OpenAL Soft (LGPL, a burden on every game shipped); FMOD
and Wwise (paid past a budget, with authoring applications of their own beside the editor); SDL3's
audio (a device and a stream only: the mixer and the 3D left to us).

## Decision

**miniaudio** (`external/miniaudio`, a submodule at 0.11.26, unmodified; public domain or MIT-0):
two files, no dependencies, WASAPI on Windows; WAV, FLAC and MP3 decoding built in and Ogg Vorbis
through the stb_vorbis it ships; its engine mixes on its own thread with groups (our buses), 3D
position, distance falloff, pitch, fades and streaming.

- It is compiled once (`src/audio/Miniaudio.c`) and included only in `src/audio/`: the rest of the
  engine sees `SoundSystem`, so the editor, the player and the game's code never name it.
- Sounds are played from their file's bytes in memory (`SoundSystem::Play`), so a sound read from
  the project's folder and one read from a built game's pack take the same path.
- Without an audio device the engine mixes to nothing and runs the same, silent (a Console line);
  the tests mix without a device and read the mix back.
- Sound traced through the scene's geometry (occlusion, reverb: step S5) is a layer on top: Steam
  Audio plugs into miniaudio.

## Consequences

- A fault in a later miniaudio means updating the submodule (0.11.26 was chosen for the fix to
  CVE-2026-32837, in 0.11.25's WAV reader).
- What miniaudio's engine doesn't do (effects chains per sound, music made of layers) we build on
  its node graph, or leave out.
