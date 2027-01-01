// RayEngine - RayDenoiser's work around the network, a frame at a time (docs/plans/raydenoiser-engine.md, step 3): the
// exposure, last frame's output moved along the motion with how far to trust it, the network's input packed, and its
// output turned back into the picture and next frame's history. The same arithmetic as tools/denoiser's run.py, model.py
// and oidn_unet.py (the research branch) for net7 with the options exposure, centred_target, oidn_inputs, history_delta,
// no_specular and memory (net7ms); checked against them frame by frame by --raydenoiser-check with a .rdclip file.
//
// Entry points, in order each frame:
//   Blocks    the noisy picture's luminance averaged over 16 x 16 blocks
//   Exposure  one group: the blocks' median (their mean where it's 0), steadied over frames, the scale to 0.18
//   Pack      a thread a pixel of the network's (padded) size: its input
//   Finish    a thread a pixel: the network's output to the picture and the history
// Buffers are all raw (byte addressed). Inputs: 4 float4 a pixel at the picture's size: (noisy rgb, linear; depth),
// (diffuse albedo, 0), (normal, -1 to 1; 0), (motion: pixels to where it was last frame, xy; the depth's change, z; 0).
// The history: 12 floats a pixel at the network's size (the picture, log(1 + light) at last frame's exposure; the 8
// memory channels; 1 spare). The network's input and output: half precision, InChannels and OutChannels a pixel.
// Copyright (c) 2026 RayEngine contributors.

#include "Platform.hlsli"   // (push constants on both graphics APIs)

struct FrameConstants
{
    uint Width;          // the picture
    uint Height;
    uint PaddedWidth;    // the network's: multiples of 16, the picture's edge pixels repeated beyond it
    uint PaddedHeight;
    uint InChannels;     // the network's input and output channels as stored (multiples of 16)
    uint OutChannels;
    uint MemoryStride;   // the memory's channels (8; MemoryChannels()), and the history's floats a pixel from bit 8
                         // (HistoryStride())
    uint Starting;       // 1 at a clip's first frame or a cut: no history, the exposure started afresh
    float2 JitterShift;  // this frame's camera jitter less last frame's, pixels
    uint View;           // 0 the picture; 1 the history's trust (white where last frame's picture is used); 2 the estimate
                         // before the blend (a network trained on the jittered samples, below Native)
    uint Tests;          // checks, to look at (Fable's review, 2026-12-04): 1 no history, 2 no memory, 4 exposure frozen,
                         // (8 not used), 16 the plain depth test (ghosting at Performance),
                         // 32 the four-pixel test needing half the weight to agree, 64 the trust as the agreeing share,
                         // 128 the blend in linear light, 256 the history's picture fetched with a cubic, 512 the network
                         // blind to its history (option blind_estimate sets it: the blend alone keeps the history),
                         // 4096 no keep when still (Finish), 32768 the network's own keep in place of the hand-built one
                         // (HandKeep), 16777216 no moving-caster rule (Finish), bits 20 to 23 its settings while they're tuned
                         // (CasterFrames, CasterRestart),
                         // 1024 the crossover (the picture's fine band from this frame's estimate), 2048 its blur wider,
                         // 16384 the history at the jitter's shift, 65536 glass and water left out of the light's factors,
                         // 262144 an uncovered pixel's history kept when fetched in place (Pack),
                         // 131072 glass and water seen first not tested (the glass test, DepthAgrees; fused only),
                         // 524288 no short average (less of the history kept where it and the short mean are apart; FastFrames),
                         // 33554432 last frame's depths read from its inputs, not their compact buffer (PreviousDepth; fused only)
    float Hold;          // 0, or a fixed share of the history kept, times the trust, blended after the network
    uint Blend;          // 1: the network's own keep (its output 3) blends the history in; the memory from output 4 on
    float KeepCap;       // the most it may keep (oidn_unet.py's KEEP_CAP)
    uint HistoryLength;  // 1: option history_length: the history's age (its twelfth float) and the motion's length as
                         // inputs 16 + Memory and 17 + Memory, and onto the keep's logit by KeepAgeX and KeepAgeY
    uint ClosestDepth;   // 1: option closest_depth: the depth test passes where any of the four pixels round the fetch
                         // agrees, and the history is fetched from those that agree (model.warp)
    float KeepAgeX;      // the keep's logit + KeepAgeX x the age (over kAgeMax) + KeepAgeY x the motion's length (two
    float KeepAgeY;      // floats, not a float2: a float2 at byte 76 would be moved to 80 by the constant buffer's packing)
    float AgeCap;        // the history's age held to this (kAgeMax: off): long holds lock in worms and a green tint in dim
                         // bounce-lit areas (2026-12-04: age 11 clears them, a bit noisier)
    uint SurfaceInputs;  // 1: option surface_inputs: the F0 in channels 6 to 8, and the roughness and the two hit distances
                         // after the age and the motion (Gather's parts 1 to 4)
    uint Demod;          // 1: option demod: the network reads the light over its reflectance (Gather's part 5), and its
                         // estimate is composed back to a picture (times part 6, plus part 7) before the blend
    uint Footprint;      // 1: option footprint_inputs: parts 5 and 6's w (Gather) as two inputs after the surface inputs
    uint LightBlend;     // 1: option light_blend: with demod, the history holds the light, blended before this frame's
                         // reflectance is multiplied in (oidn_unet.py; 2026-12-06: Performance's soft textures)
    uint Centred;        // 1: option centred_target: the network's picture sits at the pixel centres, so its history is
                         // fetched with the plain motion; 0: it sits at the jittered samples, fetched with the jitter's
                         // shift too (model.warp_history; Fable's review, 2026-12-06: net7hdj's was fetched plain)
    uint SpecularHistory;// 1: option specular_history: the history fetched again along the reflection's own motion (Gather's
                         // part 7 w), with its trust, the specular share (part 4 w) and the roughness, six inputs after
                         // the footprint's (model.specular_fetch, oidn_unet.py; 2026-12-07: specular motion vectors)
    uint RawMean;        // 1: option raw_mean: the raw light the network reads (demod's) averaged over frames beside it
                         // (RawMeans), four inputs after all the others: the mean's difference from this frame's light in
                         // the curve, and log2(its count) / 6 (model.raw_mean_step, oidn_unet.py)
    uint OutputSize;     // the fused passes (FUSED): the output's width, and its height from bit 16, and a rendered
    float PixelAngle;    // pixel's angle, as Renderer.hlsl's Gather has them
    uint InputMaskLow;   // not 0: the file keeps only these of the inputs Pack fills (bit c: channel c; High: 32 on), packed
    uint InputMaskHigh;  // in order: a blind network's zero inputs dropped at export (export_engine.py), 28 stored as 16
    float InputStepInv;  // not 0: the network's input stored as signed bytes at its first layer's step (1 / this), as
                         // that layer would round it on loading (RayDenoiserNetwork::InputStepInv; 2026-12-17: half the
                         // bytes Pack writes and the two layers reading it read); 0: as halves. Check 67108864: halves.
                         // (The history's floats a pixel, 12 or 4 for a blind_estimate network, moved into MemoryStride
                         // for the room: the push constants hold 128 bytes.)
};

RAY_PUSH_CONSTANT ConstantBuffer<FrameConstants> g_Frame : register(b0);

// FUSED (a define; 2026-12-08: the passes fused): Blocks and Pack read the renderer's images themselves, in
// place of Renderer.hlsl's Gather writing eight float4s a pixel for them to read back; Pack stores only what later
// passes read (parts 0, 3, 6 and 7: the picture and depth, the motion, the reflectance, the rest). The same arithmetic
// (Gather.hlsli); the unfused passes are untouched.
#ifdef FUSED
Texture2D<float4> t_Noisy : register(t5);
Texture2D<uint4> t_GBufferDiffuse : register(t6);
Texture2D<float4> t_GBufferNormal : register(t7);
Texture2D<float> t_ViewZ : register(t8);
Texture2D<float4> t_Motion : register(t9);
Texture2D<uint4> t_GBufferSpecular : register(t10);
Texture2D<float4> t_DiffuseLighting : register(t11);
Texture2D<float4> t_SpecularLighting : register(t12);
Texture2D<float4> t_DiffuseFactor : register(t13);
Texture2D<float4> t_SpecularFactor : register(t14);
Texture2D<float2> t_SpecularMotion : register(t15);
Texture2D<uint4> t_DirectChoice : register(t16);   // x: the pixel's chosen light plus one (0: none); w: 1 where the pixel's shadow ray was stopped by something that moved (DirectShade.hlsl)
RWByteAddressBuffer NewInputs : register(u7);    // this frame's inputs, written by Pack (the unfused Gather's)
// Each pixel's depth and the glass test's depth, two floats a pixel at the picture's size, apart from the inputs: what
// next frame's four taps a pixel read (DepthAgrees). Read from the inputs, 128 bytes a pixel, they pulled two separate
// 32-byte blocks a tap; Pack was memory-bound (Nsight, 2026-12-17: VRAM 88%, 1.6 ms at Native on an RTX 4070 Super).
// Check 33554432 reads them from the inputs as before, to compare.
ByteAddressBuffer PreviousDepths : register(t0);
RWByteAddressBuffer NewDepths : register(u8);
// Each pixel's depth at each of the camera jitter's points, a half each, at the picture's size: the same-ray test's
// (SameRayBefore). The jitter repeats, so a still pixel's ray this frame is the ray it cast one round ago. An image
// with a layer for each point, so a frame reads and writes one layer, 2 bytes a pixel. (First a buffer with a
// pixel's 16 points side by side: every frame then pulled a different word of every pixel's 32 bytes, the whole 66 MB
// through the cache at 1080p, and RayDenoiser's row went from 6.87 to 7.06 ms; 2026-12-20: "very expensive".)
#ifdef __spirv__
[[vk::image_format("r16f")]]
#endif
RWTexture2DArray<float> RayDepths : register(u9);
#include "Gather.hlsli"
// COUPLED (a define, with FUSED): the light coupling (Couple.hlsl), for a network trained with it. Pack also adds the raw light up
// over 4 x 4 cells, and Finish multiplies the network's light by the gain worked out from them, before anything else reads it.
#ifdef COUPLED
RWByteAddressBuffer RawCells : register(u10);   // a cell: the raw light's sum over the pixels that count, / 16; which count, a bit each
ByteAddressBuffer LightGain : register(t17);
#include "CoupleGain.hlsli"
static float4 s_RawLight = float4(0.0, 0.0, 0.0, 0.0);   // (this pixel's raw light at the frame's exposure, and 1 where it counts)
groupshared float4 s_RawCell[64];
#endif
// (Their own entry names, so the compiled files sit beside the unfused ones and don't replace them.)
#define Blocks_main BlocksFused_main
#define Pack_main PackFused_main
#else
ByteAddressBuffer Inputs : register(t0);
#endif
ByteAddressBuffer PreviousInputs : register(t1);
ByteAddressBuffer History : register(t2);
ByteAddressBuffer NetworkOutput : register(t3);
RWByteAddressBuffer NewHistory : register(u0);
RWByteAddressBuffer Blocks : register(u1);
RWByteAddressBuffer Exposure : register(u2);     // level, scale, last frame's scale
RWByteAddressBuffer NetworkInput : register(u3);
RWByteAddressBuffer Picture : register(u4);      // float4 a pixel at the picture's size: the light, linear
ByteAddressBuffer RawMeans : register(t4);       // float4 a pixel at the network's size: the raw light's mean (linear, the scene's), its count
RWByteAddressBuffer NewRawMeans : register(u6);
RWByteAddressBuffer Held : register(u5);         // float4 a pixel at the network's size: the history through the curve, its trust (Hold)

static const float kLogClamp = 11.0;
static const float kLightTop = 59873.1417; // exp(11) - 1: the largest light the curves take (model.py's clamp at 11)
static const float kExposureLevel = 0.18;
static const float kRawMeanTop = 16.0;     // (model.py's RAW_MEAN_TOP, FRAMES, MOVING and STILL)
static const float kRawMeanFrames = 32.0;
static const float kRawMeanMoving = 8.0;
static const float kRawMeanStill = 0.5;
static const float kStillKeep = 0.995;   // (the most a still pixel keeps: about 200 frames; the author's pick, 2026-12-08)
// The short average (2026-12-14: with the camera still, the sun moving, lights switching and moving objects'
// shadows took 1 to 2 seconds to settle. A still pixel keeps about 200 frames, and the depth test asks only whether the
// surface is the same, never whether its light is). Beside the history, a short running mean of the network's estimate
// (FastFrames frames; RawMeans' buffers, free when the network has no raw_mean option) and the mean square of the
// estimate's step from it (how much the estimate wobbles here from frame to frame). Each frame the history is compared
// with the short mean; where they are further apart than FastBand wobbles + kFastFloor, the light there has changed,
// and LESS OF THE HISTORY IS KEPT: the counts (the age, keep when still's) come down, toward kFastRestart frames at
// twice the band and beyond, so the blend weighs this frame's estimate more and the history catches up as a running
// mean from the change on (a stale value halves each frame at the most). The history's own value is never altered:
// only how much of it the blend keeps. Where nothing changes the two agree and nothing is done. The change detector of
// two averaging lengths (two exponential averages compared, as in control charts and trading's moving-average
// crossings); the running mean's weight from its count, Yang et al. 2009. Only for a network that blends light
// (light_blend) without raw_mean. Check 524288 turns it off.
// A changed pixel settles in three or four frames.
// THE DEFAULT, 2026-12-25: 8 frames, a band of 1 wobble, and the wobble measured over 32 frames of its own (kWobbleFrames)
// instead of over the short mean's. At 2 frames, below, still views in bounce light lost whole patches of their history at
// random (2026-12-25: 8 "fixes it. But we set it to 2 to deal with shadows moving and ghosting better"): that noise
// is spiky, and one bright frame moves a mean of 2 half its own height. At 8 with the wobble over the same 8, a change was
// itself taken for wobble before the short mean had followed it, so the band widened and shadows lingered. Over 32 the band
// stays the noise's while the change arrives: in a simulation of this rule, as calm as 8 and nearly as quick as 2
// (`docs/plans/raydenoiser-short-average.md`).
// The settings it had before, from Tests' bits 28 to 31 while they're being tuned (2026-12-14: at 8 frames moving
// shadows still blurred, the short mean itself trailing a shadow by its length; but at 4 "too much stillframe noise",
// so 8 stayed the default, with a band of 1 wobble, until 2026-12-20): bits 28 and 29 the rule (0: the default above; 1: 2
// frames and 2 wobbles, 2026-12-20 to 25; 2: 8 and 1, before that; 3: 4 and 2; the last three with the wobble over the
// short mean's own frames), bits 30 and 31 the band in wobbles (0: the rule's own; 1: 0.5; 2: 1; 3: 2).
// (2 frames and 2 wobbles, 2026-12-20. A shadow that went with nothing moving that frame, an object switched
// off or a cube pulled away from standing, left its imprint or its edge for a second or two: "shadows do fade. that
// is working, it's just not working well enough". At 2 frames "it disappear[s] much faster. much, much better", and
// "there's more grain in the still frame in bistro shade"; with the band at 2 wobbles as well, "shadows clear, bistro
// is calm". A short mean of 2 frames follows a change at once and is noisy, so alone it takes noise for change; the
// wider band asks for a bigger difference. A rule of answers from the shadow rays, built the same evening to do
// this, made moving shadows worse twice and was dropped: `docs/plans/raydenoiser-engine.md`.)
static const float kFastRestart = 1.0;   // (the frames a pixel's counts come down to where its light plainly changed)
static const float kWobbleFrames = 32.0;
static const float kFastFloor = 0.003;   // (the curve's space: about a 5 % change of light)
// The moving-caster rule (the author and agent 2, 2026-12-15, "Shadow signals"; 2026-12-16: "the shadow ray for
// moving shadows"). The short average answers a change of light only after about its own length, and a moving shadow's
// edge is somewhere new every frame; whether a still pixel's light changed can't be told from noise by looking at a
// frame or two. But the renderer knows: the direct light pass says, a pixel, whether the ray to its chosen light was
// stopped by an object that moved this frame (t_DirectChoice's w). Where it was, a shadow is arriving or moving
// across; where it was a frame or two ago and isn't now, one has just left. Either way the pixel's light is changing,
// and less of the history is kept: the counts (the age, keep when still's) come down to CasterRestart frames while the
// mark lasts, and build again as a running mean after. The mark is held CasterFrames frames after the last ray that
// set it (kept in Held beside the still count, in place: only a still pixel has one): a shadow's soft edge is sampled
// by one ray a frame, which misses the caster on some frames. No history is compared with anything: the mark is the
// renderer's own fact. Only objects that moved as a whole count (not grass bending or a character standing: their
// shade would lose its long average for good); a moved light or a light switched on has no caster: the short average's.
// No published source is known for it; shadow maps' caches are thrown away by moving casters in the same spirit.
// Fused passes only. Check 16777216 turns it off.
// Its settings, from MemoryStride's bits 26 to 29 while they're tuned: bits 26 and 27 the frames the mark lasts (0: 4,
// the default; 1: 1; 2: 2; 3: 8), bits 28 and 29 the frames the counts come down to (0: 0.5; 1: none, the estimate
// alone; 2: 1; 3: 2). (They were Tests' bits 20 to 23 until 2026-12-20, where bits 20 and 21 were also two checks, the
// still count's view and the still pixels' depth tests: ticking either changed how long the mark lasts, and picking a
// length ticked them. Tests is full, so the settings moved.)
float CasterFrames()
{
    const uint pick = (g_Frame.MemoryStride >> 26) & 3u;
    return pick == 0 ? 4.0 : pick == 1 ? 1.0 : pick == 2 ? 2.0 : 8.0;
}
float CasterRestart()
{
    const uint pick = (g_Frame.MemoryStride >> 28) & 3u;
    return pick == 0 ? 0.5 : pick == 1 ? 0.0 : pick == 2 ? 1.0 : 2.0;
}
// The inside of a moving shadow (2026-12-26: "the interiors of the shadows are noisy";
// `docs/plans/raydenoiser-inside-shadow.md`). The rule above marks a pixel each frame a mover stops its light, so all the
// inside of a moving object's shadow, where little changes, ran on CasterRestart()'s half a frame: some 70 % of one frame's
// noise. Here the mark also counts how many frames the ray to one light has been stopped, and past kInsideAfter of them
// the counts may grow to InsideFrames().
// A pixel asks about one light a frame, and the sky is one: a frame that asked another light says nothing of this
// shadow, so it leaves the count as it is (2026-12-27: "yes ignore it. agreed"); without that, 15 % of frames spent on
// another light lost two pixels in three (tools/denoiser/bounce_sim's shsoft.py, on the research branch). The first ray to
// the same light that gets through ends it, and the mark fades over CasterFrames() as before: the shadow lets go as it did.
// More than kInsideGap frames without an answer end it too, and CasterFrames() of them while it is still counting.
// The mark, one float in Held: 0 to 1 the rule's own, fading; from 128 up, exact in a float: the light (16 bits, plus 1) x
// 128 + the frames without an answer (3 bits) x 16 + the frames stopped (4 bits, up to 15).
// No published source is known. From View's bits 16 and 17 (the editor's checks' bits 38 and 39): 0: 8 frames, the default
// (2026-12-27, in the engine: "the shadow setting helps. I'd say, 8 frames is best"); 1: 4; 2: 16; 3: off, half a frame as before.
static const uint kInsideAfter = 6u;
static const uint kInsideGap = 7u;
static const float kJustUncovered = 2.0;   // MoveHistory to CasterStep: marked this frame by the uncovered rule, whatever the ray says
float InsideFrames()
{
    const uint pick = (g_Frame.View >> 16) & 3u;
    return pick == 0u ? 8.0 : pick == 1u ? 4.0 : pick == 2u ? 16.0 : 0.0;
}
bool InsideShadow(float mark)
{
    return InsideFrames() > 0.0 && mark >= 128.0 && (uint(mark) & 15u) > kInsideAfter;
}
// Last frame's mark (0 where the pixel isn't still), brought to this frame by its ray.
float CasterStep(float before, uint4 choice)
{
    const bool stopped = (choice.w & 1u) != 0u;
    if (before == kJustUncovered)
        return 1.0;
    if (InsideFrames() <= 0.0)
        return stopped ? 1.0 : before >= 128.0 ? 0.0 : saturate(before - 1.0 / CasterFrames());
    const bool counting = before >= 128.0;
    const uint word = counting ? uint(before) : 0u;
    const uint run = word & 15u;
    const uint gap = (word >> 4) & 7u;
    const uint was = word >> 7;
    // (The light's low 16 bits: two lights 65,536 apart in the list read as one, which costs a late answer.)
    const uint light = choice.x == 0u ? 0u : ((choice.x - 1u) & 0xffffu) + 1u;
    const bool inside = run > kInsideAfter;
    if (stopped && !(counting && inside && light != was))
        return float(light * 128u + (counting && light == was ? min(run + 1u, 15u) : 1u));
    if (!counting)
        return saturate(before - 1.0 / CasterFrames());
    if (light == was)
        return saturate(1.0 - 1.0 / CasterFrames());   // (it got through: the shadow has gone, or this is its soft edge)
    // (Another light, or none: nothing learnt.)
    return gap + 1u >= (inside ? kInsideGap : uint(CasterFrames())) ? 0.0 : float(was * 128u + (gap + 1u) * 16u + run);
}
// (Finish moves the history as well as blending it: below, before Pack.)
bool HistoryInFinish() { return (g_Frame.Tests & 8u) != 0; }

// The summed surprise (2026-12-26: a Kalman filter's "surprise" on the blend; `docs/plans/raydenoiser-surprise.md`),
// beside the short average. Read as a Kalman filter, keep when still has gain 1 / (n + 1): the
// history's variance is one frame's over the n frames in it, and nothing ever changes. The surprise is how far this frame's
// estimate lands from the history, over how far it should by those two (the wobble, and the wobble / n); held to
// SurpriseTop, so one spike says little. Two sums, brighter and darker, gather it frame by frame less SurpriseSlack, never
// under 0: the CUSUM test (Page, "Continuous Inspection Schemes", 1954). Noise of both signs keeps them near 0; a change of
// light has one sign and climbs. Past SurpriseLimit the light has changed: the counts come down to kFastRestart, as the short
// average brings them, and the sums start over. A faint change shows in time, where the short average needs one wider than
// its band. The short average runs beside it: the surprise is held to its top and is of the channels' mean, so alone it was
// slow on a large change and blind to one of colour only (Fable's review, 2026-12-26). The sums: two halves
// in Held's fourth word, in place, so only a still pixel has them; a moving one is the short average's, as before. Fused passes only (HistoryInFinish).
// From MemoryStride's bits 30 and 31 (the editor's checks' bits 36 and 37): 0 quick, the default (2026-12-26:
// "Quick helps the most. the edges are totally gone"); 1 calm; 2 quick too; 3 off, the short average alone.
// SurpriseRule() itself: 0 off, 1 calm, 2 quick.
uint SurpriseRule()
{
    const uint pick = (g_Frame.MemoryStride >> 30) & 3u;
    if (!HistoryInFinish() || pick == 3u)
        return 0u;
    return pick == 1u ? 1u : 2u;
}
float SurpriseTop() { return SurpriseRule() == 1u ? 6.0 : 3.0; }
float SurpriseSlack() { return SurpriseRule() == 1u ? 1.0 : 0.5; }
float SurpriseLimit() { return SurpriseRule() == 1u ? 10.0 : 7.0; }
// (The short average's rule: with the surprise on, its default, whatever is picked: the wobble is over 32 frames.)
uint FastRule() { return SurpriseRule() != 0u ? 0u : (g_Frame.Tests >> 28) & 3u; }
float FastFrames()
{
    const uint pick = FastRule();
    return pick == 1 ? 2.0 : pick == 3 ? 4.0 : 8.0;
}
float FastBand()
{
    const uint pick = (g_Frame.Tests >> 30) & 3u, rule = FastRule();
    return pick == 0 ? (rule == 1 || rule == 3 ? 2.0 : 1.0) : pick == 1 ? 0.5 : pick == 2 ? 1.0 : 2.0;
}
bool WobbleApart() { return FastRule() == 0u; }   // (over kWobbleFrames, not the short mean's frames)

static const float kAgeMax = 32.0;   // (oidn_unet.py's HISTORY_LENGTH_MAX: the age stops here)

// The hand-built keep, the default for a network that blends and carries the age (2026-12-09: "can we just have
// the motion cap at 32 by default (count rule)? ... no need to retrain it yet"; check 32768 puts the network's own keep
// back, to compare; the research branch's plan, "The keep test"; run.py --count-keep): the running mean's share, frames / (frames + 1), at most the network's cap, times the trust, where
// frames is the history's age, held to the motion cap (gone, 2026-12-15: its bits are the change test's; 0, no cap, was the default) where the pixel moves half a
// pixel a frame or more, to the full age where it is still, in between in between. A moving history is fetched between
// pixels every frame, so it is worth fewer frames than its age. ageMotion: the age (after the age cap) and the motion's
// length over 4, at most 1 (Pack's), so half a pixel is 0.125.
float HandKeep(float2 ageMotion, float trust)
{
    const float frames = ageMotion.x;
    return min(frames / (frames + 1.0), g_Frame.KeepCap) * trust;
}

// The PU curve (Aydin et al. 2008, "Extending Quality Metrics to Full Luminance Range Images": a fit of PU2 normalised
// at 100 cd/m^2), with Open Image Denoise's constants (training/color.py, Apache 2.0) as oidn_unet.py uses them.
static const float PU_A = 1.41283765e+03;
static const float PU_B = 1.64593172e+00;
static const float PU_C = 4.31384981e-01;
static const float PU_D = -2.94139609e-03;
static const float PU_E = 1.92653254e-01;
static const float PU_F = 6.26026094e-03;
static const float PU_G = 9.98620152e-01;
static const float PU_Y0 = 1.57945760e-06;
static const float PU_Y1 = 3.22087631e-02;
static const float PU_X0 = 2.23151711e-03;
static const float PU_X1 = 3.70974749e-01;

float PuNormScale() { return 1.0 / (PU_E * log(65504.0 + PU_F) + PU_G); }

float PuForward(float y)
{
    if (y <= PU_Y0)
        return PU_A * y;
    if (y <= PU_Y1)
        return PU_B * pow(max(y, PU_Y0), PU_C) + PU_D;
    return PU_E * log(y + PU_F) + PU_G;
}

float PuInverse(float x)
{
    if (x <= PU_X0)
        return x / PU_A;
    if (x <= PU_X1)
        return pow(max((x - PU_D) / PU_B, 0.0), 1.0 / PU_C);
    return exp((x - PU_G) / PU_E) - PU_F;
}

// Linear light, clamped as model.py does on its way through log(1 + x), to the normalised curve.
float3 ToPu(float3 light)
{
    const float3 y = clamp(light, 0.0, kLightTop);
    return float3(PuForward(y.r), PuForward(y.g), PuForward(y.b)) * PuNormScale();
}

float Expm1Clamped(float logLight) { return max(exp(min(logLight, kLogClamp)) - 1.0, 0.0); }

// As features.to_log: not a number 0, infinitely bright 65504, never below 0.
float SanitisedOne(float v) { return isnan(v) ? 0.0 : isinf(v) ? (v > 0.0 ? 65504.0 : 0.0) : max(v, 0.0); }
float3 Sanitised(float3 light) { return float3(SanitisedOne(light.r), SanitisedOne(light.g), SanitisedOne(light.b)); }

// The exposure's 16 x 16 blocks across and down (not constants: the push constants are at nvrhi's 128 bytes).
uint BlocksX() { return (g_Frame.Width + 15) / 16; }
uint BlocksY() { return (g_Frame.Height + 15) / 16; }
uint MemoryChannels() { return g_Frame.MemoryStride & 0xffu; }
uint HistoryStride() { return (g_Frame.MemoryStride >> 8) & 0xffu; }
// The exposure's floor (MemoryStride's bits 16 to 23, in 256ths; 0: none): the brightness the scale is worked out from
// is no less than this share of the blocks' mean. 2026-12-19: a lamp in the dark, more than half the frame
// nearly black: the median near nothing, the scale enormous, the lit floor many times brighter than any trained frame,
// every decoder layer past its 8-bit range (the frame pink or red; "Check: exposure frozen" cured it). A lit patch
// always lifts the mean. Adjustable while it's measured (--raydenoiser-exposure-floor).
float ExposureFloor() { return float((g_Frame.MemoryStride >> 16) & 0xffu) / 256.0; }
// The input's dither (MemoryStride's bits 24 and 25; 0: none, 1: channels 0 to 2, the frame's light, 2: every channel;
// --raydenoiser-input-dither, to try): before a value is rounded to its byte, a random part of a step is added, under
// half a step either way, another each pixel, channel and frame. 2026-12-20: faint rings left in a lamp's smooth
// falloff, fainter the more of the 8-bit steps the light spans: a ramp rounded the same way every frame is stairs in
// one place; dithered, the stairs become fine noise about the true value, which the history's blend and the network
// average away. A value on a step exactly (0, a flag's 1) stays there. Dither before rounding: Roberts, "Picture
// coding using pseudo-random noise", 1962.
uint InputDither() { return (g_Frame.MemoryStride >> 24) & 3u; }
uint DitherHash(uint v)   // (PCG's output step: Jarzynski and Olano, "Hash Functions for GPU Rendering", JCGT 2020)
{
    v = v * 747796405u + 2891336453u;
    const uint word = ((v >> ((v >> 28u) + 4u)) ^ v) * 277803737u;
    return (word >> 22u) ^ word;
}
uint PixelOf(uint2 p) { return min(p.y, g_Frame.Height - 1) * g_Frame.Width + min(p.x, g_Frame.Width - 1); }
#ifdef FUSED
// As Renderer.hlsl's OutputPixelOf: an output pixel that shows a rendered pixel.
uint2 OutputPixelOf(uint2 renderPixel)
{
    const uint2 output = uint2(g_Frame.OutputSize & 0xffffu, g_Frame.OutputSize >> 16);
    const float2 scale = float2(output) / float2(g_Frame.Width, g_Frame.Height);
    return min(uint2((float2(renderPixel) + 0.5) * scale), output - 1);
}
#endif
float4 Input(ByteAddressBuffer b, uint2 p, uint part) { return asfloat(b.Load4((PixelOf(p) * 8 + part) * 16)); }

// ---------------------------------------------------------------------------------------------------------------------

[numthreads(64, 1, 1)]
void Blocks_main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= BlocksX() * BlocksY())
        return;
    const uint2 block = uint2(id.x % BlocksX(), id.x / BlocksX());
    const uint2 start = block * 16;
    const uint2 end = min(start + 16, uint2(g_Frame.Width, g_Frame.Height));
    float sum = 0.0;
    for (uint y = start.y; y < end.y; ++y)
        for (uint x = start.x; x < end.x; ++x)
        {
#ifdef FUSED
            const float3 light = min(Sanitised(t_Noisy[OutputPixelOf(uint2(x, y))].rgb), kLightTop);
#else
            const float3 light = min(Sanitised(Input(Inputs, uint2(x, y), 0).rgb), kLightTop);
#endif
            sum += dot(light, float3(0.2126, 0.7152, 0.0722));
        }
    const uint2 size = end - start;
    Blocks.Store(id.x * 4, asuint(sum / float(size.x * size.y)));
}

// ---------------------------------------------------------------------------------------------------------------------

groupshared uint gs_Bins[256];
groupshared float gs_Sums[1024];
groupshared uint gs_Prefix;
groupshared uint gs_Mask;
groupshared uint gs_Rank;

// The median as PyTorch's (the lower of the two middle values for an even count), by selecting its bits a byte at a
// time: a count of the values under each byte, then the byte the rank falls in. Any count of blocks, one group.
[numthreads(1024, 1, 1)]
void Exposure_main(uint thread : SV_GroupIndex)
{
    const uint count = BlocksX() * BlocksY();
    float sum = 0.0;
    for (uint i = thread; i < count; i += 1024)
        sum += asfloat(Blocks.Load(i * 4));
    gs_Sums[thread] = sum;
    if (thread == 0)
    {
        gs_Prefix = 0;
        gs_Mask = 0;
        gs_Rank = (count - 1) / 2;
    }
    for (int shift = 24; shift >= 0; shift -= 8)
    {
        if (thread < 256)
            gs_Bins[thread] = 0;
        GroupMemoryBarrierWithGroupSync();
        for (uint j = thread; j < count; j += 1024)
        {
            const uint bits = asuint(max(asfloat(Blocks.Load(j * 4)), 0.0)) & 0x7fffffffu;
            if ((bits & gs_Mask) == gs_Prefix)
                InterlockedAdd(gs_Bins[(bits >> uint(shift)) & 255u], 1u);
        }
        GroupMemoryBarrierWithGroupSync();
        if (thread == 0)
        {
            uint below = 0, bin = 0;
            for (; bin < 255; ++bin)
            {
                if (below + gs_Bins[bin] > gs_Rank)
                    break;
                below += gs_Bins[bin];
            }
            gs_Rank -= below;
            gs_Prefix |= bin << uint(shift);
            gs_Mask |= 255u << uint(shift);
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (thread != 0)
        return;
    float total = 0.0;
    for (uint t = 0; t < 1024; ++t)
        total += gs_Sums[t];
    const float median = asfloat(gs_Prefix);
    const float mean = total / float(count);
    const float now = max(median > 0.0 ? median : mean, ExposureFloor() * mean);
    const float lastLevel = asfloat(Exposure.Load(0));
    const float lastScale = asfloat(Exposure.Load(4));
    float level = g_Frame.Starting != 0 ? now : 0.7 * lastLevel + 0.3 * now;
    float scale = clamp(kExposureLevel / max(level, 1e-6), 1e-3, 1e6);
    if ((g_Frame.Tests & 4u) != 0 && g_Frame.Starting == 0)
    {
        level = lastLevel;   // (the check: the scale held where it was)
        scale = lastScale;
    }
    Exposure.Store3(0, asuint(float3(level, scale, g_Frame.Starting != 0 ? scale : lastScale)));
    Exposure.Store2(12, asuint(float2(median, mean)));   // (for --raydenoiser-watch's line)
    Exposure.Store(20, Exposure.Load(20) + 1);           // (the frames, counted: the input's dither's seed)
}

// ---------------------------------------------------------------------------------------------------------------------

// A buffer at the network's size read between pixels, as PyTorch's grid_sample (bilinear, corners aligned, positions
// held inside the picture: its padding "border").
float HistoryAt(uint2 p, uint channel)
{
    return asfloat(History.Load(((p.y * g_Frame.PaddedWidth + p.x) * HistoryStride() + channel) * 4));
}

struct Taps
{
    uint2 p00, p11;
    float2 f;
};

Taps TapsAt(float2 position)
{
    const float2 top = float2(g_Frame.PaddedWidth - 1, g_Frame.PaddedHeight - 1);
    const float2 p = clamp(position, 0.0, top);
    Taps t;
    t.p00 = uint2(floor(p));
    t.p11 = min(t.p00 + 1, uint2(top));
    t.f = p - floor(p);
    return t;
}

float Blend(float a, float b, float c, float d, float2 f)
{
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}

// Last frame's depth and the glass test's depth at `p` (a padded pixel: the picture's edge, as PixelOf): from the
// compact buffer, or (check 33554432, and unfused) from last frame's inputs, as before.
float PreviousDepth(uint2 p)
{
#ifdef FUSED
    if ((g_Frame.Tests & 33554432u) == 0)
        return asfloat(PreviousDepths.Load(PixelOf(p) * 8) & 0x7FFFFFFFu);   // (the sign bit: StillBefore's)
#endif
    return Input(PreviousInputs, p, 0).a;
}
float PreviousGlassDepth(uint2 p)
{
#ifdef FUSED
    if ((g_Frame.Tests & 33554432u) == 0)
        return asfloat(PreviousDepths.Load(PixelOf(p) * 8 + 4));
#endif
    return Input(PreviousInputs, p, 6).w;
}

// model.warp's closest_depth test at one of the four pixels round a fetch: last frame's depth there within 5% of what this
// pixel's depth was expected to be.
// The glass test (fused passes; check 131072 off): glass or water seen first leaves the depth and the motion of what is
// behind it, so the depth test can't see it come or go: a glass ball crossing the sea kept the history of where it had
// been (2026-12-14). The renderer hands the first glass's depth as last frame's camera saw that point (the
// motion's w, GBufferCommon.hlsli; 0: no glass first), stored a frame in part 6's w (nothing reads it there: Finish
// takes part 6's rgb). A tap agrees where it had glass first if this pixel has and none if it hasn't, and the glass
// was within kGlassAgree of as far: wide, since what was stored is a frame old in a moving camera (a fifth of the
// depth a frame is a fast flight low over the sea), and a ball in front of the sea is far nearer than the sea behind.
static float s_GlassNow = -1.0;   // this pixel's, set by Pack; under 0: no test
static const float kGlassAgree = 0.15;

bool DepthAgrees(uint2 p, float expected)
{
#ifdef FUSED
    if (s_GlassNow >= 0.0)
    {
        const float was = PreviousGlassDepth(p);
        if (s_GlassNow > 0.0 ? !(was > 0.0 && abs(was - s_GlassNow) <= kGlassAgree * s_GlassNow) : was > 0.0)
            return false;
    }
#endif
    return abs(PreviousDepth(p) - expected) <= 0.05 * max(expected, 1e-3);
}

// The four taps' bilinear weights, each kept only where its depth agrees (closest_depth): their sum, and the weights.
float4 RawMeanAt(uint2 p) { return asfloat(RawMeans.Load4((p.y * g_Frame.PaddedWidth + p.x) * 16)); }

float4 AgreeingWeights(Taps t, float expected)
{
    const float4 w = float4((1.0 - t.f.x) * (1.0 - t.f.y), t.f.x * (1.0 - t.f.y), (1.0 - t.f.x) * t.f.y, t.f.x * t.f.y);
    const float4 ok = float4(DepthAgrees(t.p00, expected) ? 1.0 : 0.0, DepthAgrees(uint2(t.p11.x, t.p00.y), expected) ? 1.0 : 0.0,
                             DepthAgrees(uint2(t.p00.x, t.p11.y), expected) ? 1.0 : 0.0, DepthAgrees(t.p11, expected) ? 1.0 : 0.0);
    return w * ok;
}

// Check 256 (2026-12-06: blurry below Native): the picture's three channels fetched with a Catmull-Rom cubic over the
// 4 x 4 pixels round the position, not bilinear, held within the four nearest taps' range so it can't ring. The bilinear
// fetch blurs the history a little every frame, even with the camera still; untrained, to see whether a sharper fetch in
// training is worth a run (the enlarging's tuning found the cubic sharper in motion, 2026-12-06).
float3 HistoryCubic(Taps h)
{
    const float2 f = h.f;
    const float2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    const float2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    const float2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    const float2 w3 = f * f * (-0.5 + 0.5 * f);
    const float wx[4] = { w0.x, w1.x, w2.x, w3.x };
    const float wy[4] = { w0.y, w1.y, w2.y, w3.y };
    const int2 top = int2(g_Frame.PaddedWidth - 1, g_Frame.PaddedHeight - 1);
    float3 sum = 0.0;
    [unroll] for (int j = 0; j < 4; ++j)
        [unroll] for (int i = 0; i < 4; ++i)
        {
            const uint2 q = uint2(clamp(int2(h.p00) + int2(i - 1, j - 1), int2(0, 0), top));
            sum += wx[i] * wy[j] * float3(HistoryAt(q, 0), HistoryAt(q, 1), HistoryAt(q, 2));
        }
    float3 low = 1e30, high = -1e30;
    const uint2 corners[4] = { h.p00, uint2(h.p11.x, h.p00.y), uint2(h.p00.x, h.p11.y), h.p11 };
    [unroll] for (uint k = 0; k < 4; ++k)
    {
        const float3 v = float3(HistoryAt(corners[k], 0), HistoryAt(corners[k], 1), HistoryAt(corners[k], 2));
        low = min(low, v);
        high = max(high, v);
    }
    return clamp(sum, low, high);
}

// model.warp's position: off screen when it isn't a number; held within two pixels of the picture.
static const float kInPlaceStill = 0.05;   // rendered pixels a frame under which a pixel's history is fetched in place

// Whether a still pixel's history is kept without the depth tests; check 2097152 puts the tests back for it, to
// compare (2026-12-18: still foliage stays grainy, worse the smaller its leaves on screen; the still
// count's view showed the uncovered rule, then the depth test, setting the count back all over the canopy every
// frame; with this, "that fixed it exactly", and "it helped with shadow ghosting too"). The tests are there for a pixel that shows
// something it didn't last frame, and that takes something moving: this pixel's surface (then it isn't still) or
// what was there before (then that moved, and Pack marked it in the depth's sign bit). Where neither moved, a depth
// that differs is the jitter landing on another leaf or on what's behind it, not a change, and dropping the history
// for it left foliage smaller than a pixel with no long average at all. The 3 x 3 pixels round it must all have been
// still, so a pixel beside something moving keeps today's tests (0.1.2's trail fix). Rejecting history by what moved
// rather than by depth is an old idea in temporal anti-aliasing; this arrangement of it is ours. What it gives up:
// something that appears or goes without moving (spawned, removed) is left to the short average to catch.
// Where something was last frame that has moved since (2026-12-20). StillBefore's record is a frame old: it says what
// was moving last frame, so on the first frame an object moves (it starts, or it moves in jumps: dragged by the mouse,
// which reports less often than frames are drawn, or after a long frame) the ground it uncovers found nothing had been
// moving there and kept its history, the object's own picture with a long count behind it: a patch in the object's
// shape left where it stood, and a line for every jump (2026-12-20: "weird ghosting of its edges", "especially
// bad when I click and drag a cube"; with the depth tests back, "way better"). So Pack stamps, for every pixel that
// moved this frame, the pixels it was at last frame (its own place plus its motion, the four round that) with this
// frame's number, and a still pixel with a stamp on it or beside it isn't waived. In Held's first word, which nothing
// else uses when Finish moves the history (HistoryInFinish); otherwise the rule is as before. Several pixels may stamp
// one word in the same frame: they write the same number (the top bit apart, below), so the order doesn't matter.
// What it misses: something that moved and can no longer be seen (gone behind something, or off the screen); last
// frame's record still covers it where it was already moving. Rejecting history by what moved is an old idea in
// temporal anti-aliasing; no published source is known for this arrangement. Check 4194304 turns it off.
// The top bit: it moved kUncoverSpeed rendered pixels or more (the uncovered rule's, MoveHistory).
static const float kUncoverSpeed = 1.0;
uint VacatedStamp() { return (Exposure.Load(20) & 0x00FFFFFFu) | 0x01000000u; }
bool Vacated(uint2 p, bool fastOnly)
{
    const uint word = Held.Load((p.y * g_Frame.PaddedWidth + p.x) * 32);
    return (word & 0x01FFFFFFu) == VacatedStamp() && (!fastOnly || (word & 0x80000000u) != 0u);
}
// (With the stamp, the depth the thing was at there last frame: VacatedHere's.)
void StampVacated(uint2 pixel, float2 motion, float depthWas)
{
    const int2 base = int2(floor(float2(pixel) + motion));
    const uint stamp = VacatedStamp() | (dot(motion, motion) >= kUncoverSpeed * kUncoverSpeed ? 0x80000000u : 0u);
    [unroll] for (int j = 0; j < 2; ++j)
        [unroll] for (int i = 0; i < 2; ++i)
        {
            const int2 q = base + int2(i, j);
            if (q.x >= 0 && q.y >= 0 && q.x < int(g_Frame.Width) && q.y < int(g_Frame.Height))
                Held.Store2((uint(q.y) * g_Frame.PaddedWidth + uint(q.x)) * 32, uint2(stamp, asuint(depthWas)));
        }
}

// What this pixel showed last frame has moved away (2026-12-20): a stamp from something that moved kUncoverSpeed pixels
// or more, left at the depth this pixel showed last frame. The depth test can't tell an object from the ground where
// they touch: along the line a cube sits on the paving the two are at one depth, so when the cube was dragged away
// the strip at its foot passed the test and kept the cube's picture, on some pixels and not their neighbours: stripes
// of speckle along its bottom edge, one for each jump (2026-12-20, Bistro; lifted off the ground, "they
// disappear"). The depth is asked to match so that something still with a thing moving behind it (a railing, someone
// walking past) isn't taken for the mover: the stamp there is at the mover's depth, the pixel showed the railing's.
// Within kContactBand, tight: a still thing and a mover within that of each other at a pixel are still mixed up, and
// the still one loses a few frames of history there. An object's number a pixel would be exact (what temporal
// anti-aliasing commonly uses; 2026-12-20: "I think objectid is a good idea"): the renderer keeps none yet,
// and with one this compares numbers in place of depths. No published source is known for the depth in its place.
static const float kContactBand = 0.02;
bool VacatedHere(uint2 pixel)
{
#ifdef FUSED
    if (!Vacated(pixel, true))
        return false;
    const float was = asfloat(Held.Load((pixel.y * g_Frame.PaddedWidth + pixel.x) * 32 + 4));
    const float shown = PreviousDepth(pixel);
    return isfinite(was) && abs(was - shown) <= kContactBand * max(shown, 1e-3);
#else
    return false;
#endif
}

// The same-ray test (2026-12-20). StillBefore's waiver stood on "nothing was moving here", which is not "nothing
// changed here": an object switched on hasn't moved, so its pixels kept the background's picture and it showed
// through for two or three seconds, until the short average caught it (2026-12-20: "when I enable the object
// set active, it takes 2-3 sec to have the background ghost fade"); one switched off, the same the other way; one that
// starts to move, the stamps' case above. What the waiver is for is foliage smaller than a pixel, where the jitter
// lands on one leaf and then another with nothing changing. That can be asked directly: the camera's jitter repeats
// (JitterPhases points: 16 at Native, more below it), so with the camera and the pixel still, the ray cast this frame
// is the ray cast one round ago, and nothing along it has changed only if it finds the same depth. Each pixel keeps its
// depth at every point of the jitter (RayDepths, a half each), and counts the frames in a row its ray agreed with
// itself a round before (in Held's third word). The waiver asks for kSameRayFrames of them: on the frame something
// appears, goes or moves off, the ray disagrees and the count is 0. (A round's worth isn't needed: after a change the
// depth test starts the history afresh, and from then the count only has to cover frames the test would fail on by
// the jitter alone. One frame is too few: where an object stood for less than a round, the ray after it leaves can
// agree with one from before it came.) After the camera stops, a pixel's depths are another view's until a round has
// gone by: the waiver comes back a round and kSameRayFrames frames later (20 frames at Native), where the old one
// took one. An object's number a pixel couldn't do this: under a leaf-sized jitter the
// object changes every frame with nothing happening. No published source is known for it. Check 4194304: the waiver
// by what was moving last frame alone, as 2026-12-18's.
static const float kSameRayFrames = 4.0;
static const float kSameRayBand = 0.002;   // (a depth and itself kept as a half are half a step apart at most, a two-thousandth)
static uint s_SameRay = 0;                 // (this pixel's count, set by SameRayBefore before MoveHistory)
static uint s_SameRayWord = 0;             // (its word in Held as read, and whether it is watched: SameRayAfter's)
static bool s_SameRayWatched = false;
uint JitterPhases() { return (g_Frame.View >> 8) & 255u; }
// Only the pixels that need it are watched (2026-12-20). Done for every pixel, the test cost RayDenoiser's row 0.28 ms
// at 1080p (7.05 against 6.77 with its check on, "very expensive"; the depths laid out a layer a point in place
// of side by side changed nothing, so it wasn't the memory moved). The waiver is only ever asked for by a still pixel
// that failed its depth test: foliage smaller than a pixel, and edges, where the jitter lands on one thing and then
// another. So a pixel is watched for kSameRayWatch frames from the last time it failed while still, and only a watched
// pixel reads and writes its depth; a wall or a floor reads one word of Held, which Finish has open anyway, and stops.
// A pixel that starts being watched finds whatever its layer last held: nothing, or its depths from an earlier watch,
// which agree at once if nothing has changed since and disagree if something has (the failure that started the watch
// was then the change itself, and the depth test, not the waiver, is what is wanted). kSameRayWatch is longer than
// two rounds of the jitter for any the View word can carry up to 123 points, so a watch that ends has rewritten every
// point since the change that began it. A pixel that fails less often than once in kSameRayWatch frames isn't waived
// when it does, and starts afresh that once. In the word: a mark, the frames left to watch, the count.
static const uint kSameRayWatch = 255u;
static const uint kSameRayMark = 0x52610000u;
bool SameRayOn(uint2 pixel)
{
#ifdef FUSED
    // (Not with its check on: nothing read or stored, so ticking it shows what the test costs.)
    return JitterPhases() != 0u && (g_Frame.Tests & 8u) != 0 && (g_Frame.Tests & 4194304u) == 0 && pixel.x < g_Frame.Width &&
           pixel.y < g_Frame.Height;
#else
    return false;
#endif
}
// Before MoveHistory: this pixel's count, from its ray this frame against the same ray a round ago, if it is watched.
void SameRayBefore(uint2 pixel, float depth, float3 motion)
{
    s_SameRay = 0;
    s_SameRayWord = 0;
    s_SameRayWatched = false;
#ifdef FUSED
    if (!SameRayOn(pixel))
        return;
    const uint kept = Held.Load((pixel.y * g_Frame.PaddedWidth + pixel.x) * 32 + 8);
    s_SameRayWord = kept;
    if ((kept & 0xFFFF0000u) != kSameRayMark || ((kept >> 8) & 255u) == 0u)
        return;
    s_SameRayWatched = true;
    const uint3 at = uint3(pixel, Exposure.Load(20) % JitterPhases());   // (the frames counted, as the jitter counts them)
    const float was = RayDepths[at];
    const float now = clamp(depth, 0.0, 60000.0);   // (the sky's depth is beyond a half's reach)
    RayDepths[at] = now;
    const bool still = all(isfinite(motion.xy)) && dot(motion.xy, motion.xy) < kInPlaceStill * kInPlaceStill;
    s_SameRay = still && abs(was - now) <= kSameRayBand * max(now, 1e-3) ? min((kept & 255u) + 1u, 255u) : 0u;
#endif
}
// After MoveHistory: the watch started again where the pixel failed its depth test while still, a frame shorter
// where it didn't; the word stored only where it changed (a wall's never does).
void SameRayAfter(uint2 pixel, float depth, float3 motion, bool depthFailed)
{
#ifdef FUSED
    if (!SameRayOn(pixel))
        return;
    const bool still = all(isfinite(motion.xy)) && dot(motion.xy, motion.xy) < kInPlaceStill * kInPlaceStill;
    const uint left = s_SameRayWatched ? (s_SameRayWord >> 8) & 255u : 0u;
    const uint watch = depthFailed && still ? kSameRayWatch : (left > 0u ? left - 1u : 0u);
    // (A watch that starts this frame keeps this frame's depth: the next round has it to agree with.)
    if (!s_SameRayWatched && watch > 0u)
        RayDepths[uint3(pixel, Exposure.Load(20) % JitterPhases())] = clamp(depth, 0.0, 60000.0);
    const uint word = watch > 0u ? kSameRayMark | (watch << 8) | s_SameRay : 0u;
    if (word != s_SameRayWord)
        Held.Store((pixel.y * g_Frame.PaddedWidth + pixel.x) * 32 + 8, word);
#endif
}

bool StillBefore(uint2 pixel, float3 motion)
{
#ifdef FUSED
    if ((g_Frame.Tests & 2097152u) != 0 || (g_Frame.Tests & 33554432u) != 0)
        return false;
    if (!all(isfinite(motion.xy)) || dot(motion.xy, motion.xy) >= kInPlaceStill * kInPlaceStill)
        return false;
    uint moved = 0;
    [unroll] for (int dy = -1; dy <= 1; ++dy)
        [unroll] for (int dx = -1; dx <= 1; ++dx)
        {
            const int2 p = clamp(int2(pixel) + int2(dx, dy), int2(0, 0), int2(g_Frame.Width - 1, g_Frame.Height - 1));
            moved |= PreviousDepths.Load(PixelOf(uint2(p)) * 8);
            // (And nothing that was here or beside it has moved since: the stamps, where Finish moves the history.)
            if ((g_Frame.Tests & 8u) != 0 && (g_Frame.Tests & 4194304u) == 0 && Vacated(uint2(p), false))
                moved |= 0x80000000u;
        }
    // (And its own ray has agreed with itself, a round of the jitter apart, some frames running: the same-ray test.)
    if ((g_Frame.Tests & 8u) != 0 && (g_Frame.Tests & 4194304u) == 0 && JitterPhases() != 0u && float(s_SameRay) < kSameRayFrames)
        return false;
    return (moved & 0x80000000u) == 0;
#else
    return false;
#endif
}

float2 FetchPosition(uint2 pixel, float2 motion)
{
    float2 p = float2(pixel) + motion;
    if (!isfinite(p.x) || !isfinite(p.y))
        p = float2(-2.0, -2.0);
    return clamp(p, float2(-2.0, -2.0), float2(g_Frame.PaddedWidth + 1, g_Frame.PaddedHeight + 1));
}

// Last frame's history moved to this pixel: the depth test's trust, the history fetched (in place where still), the
// still count and the moving-caster mark carried on (Held's last two floats), the short mean moved, the age. Pack's, and
// (HistoryInFinish) Finish's, so the blend needs nothing handed over from Pack (2026-12-17: one pass reprojects and
// blends; Pack's 32 bytes a pixel into Held, and the short mean's 16, no longer written and read back).
// Check 1048576 (the trust view as the still count; 2026-12-18: still foliage below Native stays grainy and
// "no keep when still" changes nothing there): what set keep when still's count back this frame. 0 nothing; 1 the
// fetch was off the screen; 2 the depth test at the jitter's shift failed; 3 no in-place tap agreed (the uncovered
// rule); 4 the pixel moved 0.1 pixel or more; 5 the short average brought it down; 6 the moving-caster rule did; 7 the summed surprise.
static uint s_CountWhy = 0;

struct MovedHistory
{
    float trust;
    bool inside;
    bool agrees;
    float expected;
    float3 motion;
    float moved[12];
    float3 past;          // last frame's picture, through the curve, at this frame's exposure
    float2 ageMotion;     // option history_length: the age (where trusted, capped) and the motion's length over 4
    float stillFrames;
    float casterMark;
    bool depthFailed;     // a depth test failed here, before any waiver
    float4 fastMoved;
};

MovedHistory MoveHistory(uint2 pixel, float4 noisyDepth, float3 motionIn, float scale, float lastScale, bool fastHistory)
{
    float stillFrames = 0.0;
    float casterMark = 0.0;
    float4 fastMoved = float4(0.0, 0.0, 0.0, -1.0);
    const float3 motion = motionIn;
    // How far to trust it (tested where this frame's jittered sample was last frame, the depth buffers being
    // jittered); the history itself fetched there too for a network trained on the jittered samples, else with the
    // plain motion (a centred network's output sits at pixel centres).
    const float2 tested = FetchPosition(pixel, motion.xy + g_Frame.JitterShift);
    // (Inside the picture, not the network's padding: the padding repeats the edge pixels, so their depth agrees and
    // a fetch landing there took a stretched copy of the edge as trusted history: streaks along the bottom and right
    // edges in motion, the author's Swimming scene, 2026-12-06. model.warp, trained on unpadded crops, has no such band.)
    const float2 top = float2(g_Frame.Width - 1, g_Frame.Height - 1);
    const bool inside = all(tested >= 0.0) && all(tested <= top);
    const Taps d = TapsAt(tested);
    const float expected = noisyDepth.a + motion.z;
    bool agrees;
    float share = 1.0;   // (check 64: the trust as the agreeing taps' share of the blend, not all or nothing)
    if (g_Frame.ClosestDepth != 0 && (g_Frame.Tests & 16u) == 0)
    {
        // (Option closest_depth: any of the four pixels round the fetch agreeing, by its share of the bilinear blend:
        // model.warp's weight > 1e-4.)
        const float4 w = AgreeingWeights(d, expected);
        // (Check 32: at least half the blend's weight must agree, not any of it: foliage ghosted in motion with "any",
        // a leaf beside the sky always finding one agreeing neighbour; 2026-12-04.)
        agrees = w.x + w.y + w.z + w.w > ((g_Frame.Tests & 32u) != 0 ? 0.5 : 1e-4);
        if ((g_Frame.Tests & 64u) != 0)
            share = saturate(w.x + w.y + w.z + w.w);
    }
    else
    {
        const float wasDepth = Blend(PreviousDepth(d.p00), PreviousDepth(uint2(d.p11.x, d.p00.y)),
                                     PreviousDepth(uint2(d.p00.x, d.p11.y)), PreviousDepth(d.p11), d.f);
        agrees = abs(wasDepth - expected) <= 0.05 * max(expected, 1e-3);
    }
    // (A still pixel where nothing was moving last frame keeps its history whatever the depths say: StillBefore.)
    bool depthFailed = inside && !agrees;   // (the same-ray test watches the pixels this is true of: SameRayAfter)
    bool waived = false;
    if (inside && !agrees && StillBefore(pixel, motion))
    {
        agrees = true;
        share = 1.0;
        waived = true;
    }
    float trust = inside && agrees ? share : 0.0;
#ifdef FUSED
    // (What it showed last frame has moved away, though the depths agree: an object's foot on the ground. VacatedHere.)
    if (trust > 0.0 && (g_Frame.Tests & 8u) != 0 && (g_Frame.Tests & 8388608u) == 0 && all(isfinite(motion.xy)) &&
        dot(motion.xy, motion.xy) < kInPlaceStill * kInPlaceStill && pixel.x < g_Frame.Width && pixel.y < g_Frame.Height &&
        VacatedHere(pixel))
    {
        agrees = false;
        trust = 0.0;
    }
#endif

    // (The history fetched with the plain motion, in place, for every network (2026-12-13: "history fetched in
    // place did it"). A network trained on the jittered samples used to fetch it at the jitter's shift (`tested`),
    // between pixels, every frame, so a still view's history, kept up to about 200 frames, was smoothed again each
    // frame: foliage's light came out as painted clumps (by a 1-D copy, a leaf-scale pattern kept 8 % of its contrast
    // against 97 % in place; Fable's review). The network's estimate is a single frame's, so nothing needs the shift.
    // The trust is still tested at `tested`, where this frame's jittered sample was last frame. Check 16384 puts the old
    // fetch back, to compare. Only a still pixel (moving under kInPlaceStill rendered pixels a frame) is fetched in
    // place: in motion the in-place fetch sat up to a pixel from where the trust was tested, so at an edge old colour
    // slipped past the test (2026-12-13: "it does increase ghosting a tad, at performance"); there the history
    // is short-lived anyway, so the shift's blur doesn't compound, and it's fetched as before.)
    const bool inPlace = g_Frame.Centred != 0 ||
                         ((g_Frame.Tests & 16384u) == 0 && all(isfinite(motion.xy)) && dot(motion.xy, motion.xy) < kInPlaceStill * kInPlaceStill);
    const Taps h = TapsAt(inPlace ? FetchPosition(pixel, motion.xy) : tested);
    // (Option closest_depth: the history fetched from the four pixels whose depth agrees, their weights renormalised;
    // plain bilinear where none does. model.warp_history: the plain motion's position, tested against the same
    // expected depth.)
    float4 tap = float4((1.0 - h.f.x) * (1.0 - h.f.y), h.f.x * (1.0 - h.f.y), (1.0 - h.f.x) * h.f.y, h.f.x * h.f.y);
    bool allAgree = true;   // (check 256's cubic only where the four taps all agree: an edge keeps the depth-tested fetch)
    if (g_Frame.ClosestDepth != 0 && (g_Frame.Tests & 16u) == 0)
    {
        const float4 w = AgreeingWeights(h, expected);
        const float sum = w.x + w.y + w.z + w.w;
        allAgree = abs(sum - 1.0) < 1e-4;
        if (sum > 1e-4)
            tap = w / max(sum, 1e-4);
        else if (inPlace && (g_Frame.Tests & 262144u) == 0 && !waived)
        {
            depthFailed = true;
            if (!StillBefore(pixel, motion))
                trust = 0.0;
        }
        // (Fetched in place, the trust is still tested at `tested`, up to a pixel away (the jitter's shift). Where
        // none of the in-place taps agrees, a pixel just uncovered by something that moved, plain bilinear took
        // the occluder's history (and its age, so a keep near 0.97 at once) while the test, a pixel off, found
        // the background and trusted it: a trail in the moving object's colour along its outline (the author,
        // 2026-12-13: a white trail behind an emissive cube over water, dark trails behind grass; Fable's
        // diagnosis). No agreeing tap where it's fetched, no history. Check 262144 puts the old way back.)
    }
    {
        // (Keep when still's count: one more where this pixel moved under a tenth of a pixel (the motion without
        // the jitter's part) and its history is trusted, else none. Kept in Held, read here before this frame's is
        // written: a still pixel is the same pixel, so it needs no fetch along the motion.)
        const float moving = length(motion.xy);
        const float before = asfloat(Held.Load((pixel.y * g_Frame.PaddedWidth + pixel.x) * 32 + 24));
        stillFrames = isfinite(moving) && moving < 0.1 && trust > 0.0 && isfinite(before) ? min(before + 1.0, 4096.0) : 0.0;
        s_CountWhy = !inside ? 1u : !agrees ? 2u : trust <= 0.0 ? 3u : !(isfinite(moving) && moving < 0.1) ? 4u : 0u;
        // (The moving-caster rule's mark, kept as the still count is: last frame's, where the pixel
        // is still; this frame's ray fades it or sets it again below, CasterStep.)
        const float marked = asfloat(Held.Load((pixel.y * g_Frame.PaddedWidth + pixel.x) * 32 + 28));
        casterMark = stillFrames > 0.0 && isfinite(marked) ? marked : 0.0;
        // (The uncovered rule, 2026-12-20: a still pixel a moving object has just uncovered is marked as the
        // moving-caster rule marks one, so for the frames the mark lasts it keeps next to nothing and its long average
        // starts once the object is clear. A wall is brighter right beside an object standing close in front of it
        // (measured on the author's lamp-lit cube: by a fifth in the last two or three pixels, by a tenth and less from
        // five out, the cube still or moving, in the renderer's own input), and the strip an object uncovers each
        // frame is that strip. Starting afresh there, the pixel's first sample is the bright one, right for that
        // frame and wrong a frame later, and a running mean gives it a half, a third, a quarter: a bright line where
        // the object's edge was, each frame, fading over 10 to 15 frames (15 % off after 3, 5 % after 6 to 9). The
        // network's estimate was within a few per cent of the input up to the edge: not its doing. Only behind
        // something that moved kUncoverSpeed pixels or more (the stamp's top bit): a blade of grass swaying less than
        // that uncovers what it will cover again. Marked this frame, it lasts as the caster's does (CasterFrames),
        // through Finish's own lines. No published source is known; SVGF (Schied et al. 2017) blurs newly uncovered
        // pixels more, by their history's length, where this forgets their first frames. Check 8388608 turns it off.)
#ifdef FUSED
        if ((g_Frame.Tests & 8u) != 0 && (g_Frame.Tests & 8388608u) == 0 && inside && trust <= 0.0 && isfinite(moving) &&
            moving < 0.1 && pixel.x < g_Frame.Width && pixel.y < g_Frame.Height && Vacated(pixel, true))
            casterMark = kJustUncovered;
#endif
    }
    if (fastHistory && trust > 0.0)
    {
        // (Fetched as the raw mean is: with the motion, in place where still, from the taps whose depth agrees.)
        const Taps r = TapsAt(FetchPosition(pixel, motion.xy));
        float4 rt = float4((1.0 - r.f.x) * (1.0 - r.f.y), r.f.x * (1.0 - r.f.y), (1.0 - r.f.x) * r.f.y, r.f.x * r.f.y);
        if (g_Frame.ClosestDepth != 0 && (g_Frame.Tests & 16u) == 0)
        {
            const float4 w = AgreeingWeights(r, expected);
            const float sum = w.x + w.y + w.z + w.w;
            if (sum > 1e-4)
                rt = w / max(sum, 1e-4);
        }
        const float4 a = RawMeanAt(r.p00), b = RawMeanAt(uint2(r.p11.x, r.p00.y)), c = RawMeanAt(uint2(r.p00.x, r.p11.y)),
                     e = RawMeanAt(r.p11);
        // (A tap with no short mean (w under 0) leaves the pixel without one this frame.)
        if (a.w >= 0.0 && b.w >= 0.0 && c.w >= 0.0 && e.w >= 0.0)
        {
            const float4 was = rt.x * a + rt.y * b + rt.z * c + rt.w * e;
            const float3 light = float3(Expm1Clamped(was.r), Expm1Clamped(was.g), Expm1Clamped(was.b)) * (scale / lastScale);
            if (all(isfinite(was)))
                fastMoved = float4(ToPu(light), max(was.w, 0.0));
        }
    }
    // (The short history (HistoryStride 4): the picture and the age only, the age stored fourth and read here as the
    // twelfth; the memory's eight, which a blind network reads as zero, not fetched: 16 loads a pixel where 48 were.)
    const bool shortHistory = HistoryStride() == 4u;
    float moved[12];
    [unroll] for (uint c = 0; c < 12; ++c)
    {
        moved[c] = 0.0;
        if (!shortHistory || c < 3 || c == 11)
        {
            const uint from = shortHistory && c == 11 ? 3u : c;
            moved[c] = tap.x * HistoryAt(h.p00, from) + tap.y * HistoryAt(uint2(h.p11.x, h.p00.y), from) +
                       tap.z * HistoryAt(uint2(h.p00.x, h.p11.y), from) + tap.w * HistoryAt(h.p11, from);
        }
    }
    if ((g_Frame.Tests & 256u) != 0 && allAgree)
    {
        const float3 cubic = HistoryCubic(h);
        moved[0] = cubic.r;
        moved[1] = cubic.g;
        moved[2] = cubic.b;
    }
    // Last frame's picture at this frame's exposure (model.rescale_history), through the curve; as its difference
    // from the noisy picture (option history_delta), zero where it isn't trusted, beside the trust and the memory.
    const float ratio = scale / lastScale;
    const float3 past = ToPu(float3(Expm1Clamped(moved[0]), Expm1Clamped(moved[1]), Expm1Clamped(moved[2])) * ratio);
    MovedHistory r;
    r.trust = trust;
    r.inside = inside;
    r.agrees = agrees;
    r.expected = expected;
    r.motion = motion;
    r.moved = moved;
    r.past = past;
    r.ageMotion = float2(0.0, 0.0);
    if (g_Frame.HistoryLength != 0)
    {
        // (Option history_length: the age as fetched, where trusted (oidn_unet.py: the count x held), and the motion's
        // length without the jitter's part, over 4, at most 1, a broken motion reading as moving.)
        float moving = length(motion.xy) / 4.0;
        moving = isfinite(moving) ? saturate(moving) : 1.0;
        r.ageMotion = float2(min(moved[11] * trust, g_Frame.AgeCap), moving);
    }
    r.stillFrames = stillFrames;
    r.casterMark = casterMark;
    r.depthFailed = depthFailed;
    r.fastMoved = fastMoved;
    return r;
}

// Check 8 (set by RayDenoiserTemporal, not a setting: the fused passes, a blind network with the short history, no
// crossover, raw mean or specular history; check 134217728 off): the history moved in Finish, not Pack.

#ifdef COUPLED
void PackPixel(uint3 id)
#else
[numthreads(8, 8, 1)]
void Pack_main(uint3 id : SV_DispatchThreadID)
#endif
{
    const uint2 pixel = id.xy;
    if (pixel.x >= g_Frame.PaddedWidth || pixel.y >= g_Frame.PaddedHeight)
        return;
    const float scale = asfloat(Exposure.Load(4));
    const float lastScale = asfloat(Exposure.Load(8));

    // (This pixel's inputs: the unfused Gather's eight float4s read back, or made here from the renderer's images and
    // the four parts later passes read stored. A padded pixel reads the picture's edge, as PixelOf.)
    float4 current[8];
#ifdef FUSED
    {
        const uint2 inside = min(pixel, uint2(g_Frame.Width - 1, g_Frame.Height - 1));
        GatherParts(inside, OutputPixelOf(inside), g_Frame.PixelAngle, (g_Frame.Tests & 65536u) == 0, current);
        s_GlassNow = (g_Frame.Tests & 131072u) == 0 ? max(t_Motion[inside].w, 0.0) : -1.0;
        if (pixel.x < g_Frame.Width && pixel.y < g_Frame.Height)
        {
            const uint to = (pixel.y * g_Frame.Width + pixel.x) * 128;
            NewInputs.Store4(to, asuint(current[0]));
            NewInputs.Store4(to + 48, asuint(current[3]));
            // (Part 6's w stored as the glass test's depth, not the footprint: only its rgb is read back.)
            NewInputs.Store4(to + 96, asuint(float4(current[6].rgb, max(t_Motion[inside].w, 0.0))));
            NewInputs.Store4(to + 112, asuint(current[7]));
            // (The depth's sign bit: set where this pixel moved, kInPlaceStill rendered pixels or more, or its motion
            // is broken: next frame's StillBefore. PreviousDepth reads the depth without it.)
            const bool movedNow = !all(isfinite(current[3].xy)) || dot(current[3].xy, current[3].xy) >= kInPlaceStill * kInPlaceStill;
            NewDepths.Store2(PixelOf(pixel) * 8, uint2((asuint(current[0].a) & 0x7FFFFFFFu) | (movedNow ? 0x80000000u : 0u),
                                                       asuint(max(t_Motion[inside].w, 0.0))));
            // (Where it was last frame, stamped: Vacated, for Finish's StillBefore and the uncovered rule.)
            if (movedNow && HistoryInFinish() && all(isfinite(current[3].xy)) && (g_Frame.Tests & 12582912u) != 12582912u)
                StampVacated(pixel, current[3].xy, current[0].a + current[3].z);
        }
    }
#else
    [unroll] for (uint part = 0; part < 8; ++part)
        current[part] = Input(Inputs, pixel, part);
#endif

    const float4 noisyDepth = current[0];
    const float3 picturePu = ToPu(min(Sanitised(noisyDepth.rgb), kLightTop) * scale);
    // (Option demod: the network's light input is the reflected light over its reflectance, at this frame's exposure as
    // the picture; the history's difference stays from the noisy picture, as oidn_unet.py's forward.)
    const float3 noisy = g_Frame.Demod != 0 ? ToPu(min(Sanitised(current[5].rgb), kLightTop) * scale) : picturePu;
#ifdef COUPLED
    {
        const float3 reflect = current[6].rgb;
        const bool counts = min(reflect.r, min(reflect.g, reflect.b)) > kCoupleUsable;
        s_RawLight = counts ? float4(min(Sanitised(current[5].rgb) * scale, kLightTop), 1.0) : float4(0.0, 0.0, 0.0, 0.0);
    }
#endif
    // (Option oidn_inputs: the albedo 0 to 1, the normal from -1..1 to 0..1, as Open Image Denoise was trained on them;
    // no_specular: the specular colour read as zero.)
    const float3 albedo = saturate(current[1].rgb);
    const float3 normal = clamp(current[2].xyz, -1.0, 1.0) * 0.5 + 0.5;

    float channels[48];   // (34 with option specular_history: the input stored as 48)
    [unroll] for (uint z = 0; z < 48; ++z)
        channels[z] = 0.0;
    channels[0] = noisy.r; channels[1] = noisy.g; channels[2] = noisy.b;
    channels[3] = albedo.r; channels[4] = albedo.g; channels[5] = albedo.b;
    channels[9] = normal.r; channels[10] = normal.g; channels[11] = normal.b;
    if (g_Frame.SurfaceInputs != 0)
    {
        // (Option surface_inputs: the F0 as the albedo's second three, 0 to 1; the roughness and the two hit distances
        // after the memory and the age and motion, as oidn_unet.py's forward appends them.)
        const float3 f0 = saturate(current[4].rgb);
        channels[6] = f0.r; channels[7] = f0.g; channels[8] = f0.b;
        const uint at = 16 + MemoryChannels() + (g_Frame.HistoryLength != 0 ? 2u : 0u);
        channels[at] = current[1].w;
        channels[at + 1] = current[2].w;
        channels[at + 2] = current[3].w;
    }

    // (Option raw_mean: this frame's raw light, a firefly capped at kRawMeanTop at the frame's exposure; alone, the mean
    // of one frame.)
    const float3 rawNow = min(min(Sanitised(current[5].rgb), kLightTop), kRawMeanTop / max(scale, 1e-12));
    float4 rawMean = float4(rawNow, 1.0);
    float4 held = float4(0.0, 0.0, 0.0, 0.0);
    float age = 0.0;
    float2 ageMotion = float2(0.0, 0.0);   // (option history_length: the age and the motion's length, for Finish)
    float stillFrames = 0.0;               // (keep when still: how many frames running this pixel hasn't moved)
    float casterMark = 0.0;                // (the moving-caster rule: 1 where a moving object stopped this pixel's light, fading)
    // (The short average, moved to this pixel: the short mean through the curve at this frame's exposure, and the wobble;
    // w under 0: none (a cut, or the history not trusted). For Finish, through NewRawMeans.)
    const bool fastHistory = g_Frame.RawMean == 0 && g_Frame.Blend != 0 && g_Frame.LightBlend != 0 && (g_Frame.Tests & 524288u) == 0;
    float4 fastMoved = float4(0.0, 0.0, 0.0, -1.0);
    if (g_Frame.Starting == 0 && (g_Frame.Tests & 1u) == 0 && !HistoryInFinish())
    {
        const MovedHistory mh = MoveHistory(pixel, noisyDepth, current[3].xyz, scale, lastScale, fastHistory);
        const float3 motion = mh.motion;
        const float expected = mh.expected;
        const bool inside = mh.inside;
        const bool agrees = mh.agrees;
        const float trust = mh.trust;
        float moved[12] = mh.moved;
        const float3 past = mh.past;
        stillFrames = mh.stillFrames;
        casterMark = mh.casterMark;
        fastMoved = mh.fastMoved;
        if (g_Frame.RawMean != 0)
        {
            // (model.raw_mean_step: the mean fetched with the motion without the jitter's shift (a still camera fetches it
            // exactly: no blur added a frame), from the taps whose depth agrees; trusted as the history is, all or
            // nothing; restarted where it isn't. Its count stops at kRawMeanFrames, at kRawMeanMoving where the pixel
            // moves kRawMeanStill pixels a frame or more. Each frame's own samples, never the network's output: no loop.
            // Nehab et al. 2007; Yang et al. 2009.)
            const Taps r = TapsAt(FetchPosition(pixel, motion.xy));
            float4 rt = float4((1.0 - r.f.x) * (1.0 - r.f.y), r.f.x * (1.0 - r.f.y), (1.0 - r.f.x) * r.f.y, r.f.x * r.f.y);
            if (g_Frame.ClosestDepth != 0 && (g_Frame.Tests & 16u) == 0)
            {
                const float4 w = AgreeingWeights(r, expected);
                const float sum = w.x + w.y + w.z + w.w;
                if (sum > 1e-4)
                    rt = w / max(sum, 1e-4);
            }
            const float4 was = rt.x * RawMeanAt(r.p00) + rt.y * RawMeanAt(uint2(r.p11.x, r.p00.y)) +
                               rt.z * RawMeanAt(uint2(r.p00.x, r.p11.y)) + rt.w * RawMeanAt(r.p11);
            const float rawTrust = inside && agrees ? 1.0 : 0.0;
            float moving = length(motion.xy);
            moving = isfinite(moving) ? moving : 1e4;
            const float still = saturate(1.0 - moving / kRawMeanStill);
            const float limit = min(kRawMeanFrames, kRawMeanMoving + max(kRawMeanFrames - kRawMeanMoving, 0.0) * still);
            const float count = max(min(max(was.w * rawTrust, 0.0) + 1.0, limit), 1.0);
            float3 mean = was.rgb * rawTrust + rawNow * (1.0 - rawTrust);
            mean += (rawNow - mean) / count;
            rawMean = float4(mean, count);
        }
        // (Option light_blend: the history is the light, so its difference from the noisy light; else from the noisy picture.)
        const float3 deltaBase = g_Frame.LightBlend != 0 ? noisy : picturePu;
        channels[12] = (past.r - deltaBase.r) * trust;
        channels[13] = (past.g - deltaBase.g) * trust;
        channels[14] = (past.b - deltaBase.b) * trust;
        channels[15] = trust;
        [unroll] for (uint m = 0; m < 8; ++m)
            if (m < MemoryChannels() && (g_Frame.Tests & 2u) == 0)
                channels[16 + m] = moved[3 + m] * trust;
        held = float4(past, trust);
        if (g_Frame.HistoryLength != 0)
        {
            age = mh.ageMotion.x;
            channels[16 + MemoryChannels()] = saturate(age / kAgeMax);
            channels[17 + MemoryChannels()] = mh.ageMotion.y;
            ageMotion = mh.ageMotion;
        }
    }
    else if (g_Frame.HistoryLength != 0)
    {
        // (No history: the age 0, the motion read anyway, as the network reads it at a clip's first frame.)
        float moving = length(current[3].xy) / 4.0;
        moving = isfinite(moving) ? saturate(moving) : 1.0;
        channels[17 + MemoryChannels()] = moving;
        ageMotion = float2(0.0, moving);
    }
    if (g_Frame.Footprint != 0)
    {
        // (Option footprint_inputs: the reflection's blur on screen and the diffuse hit over the depth, after the memory,
        // the age and motion and the surface inputs, as oidn_unet.py's forward appends them.)
        const uint at = 16 + MemoryChannels() + (g_Frame.HistoryLength != 0 ? 2u : 0u) + (g_Frame.SurfaceInputs != 0 ? 3u : 0u);
        channels[at] = current[5].w;
        channels[at + 1] = current[6].w;
    }
    if (g_Frame.SpecularHistory != 0)
    {
        // (Option specular_history: last frame's history fetched again along where what this pixel reflects was, with
        // the jitter's shift as the surface's fetch; trusted where that motion is valid and lands inside the picture, no
        // depth test (on a shiny floor the reflection's last place is elsewhere on the floor). In the curve and as its
        // difference from the noisy light, as the main history; then its trust, the specular share and the roughness.)
        const uint at = 16 + MemoryChannels() + (g_Frame.HistoryLength != 0 ? 2u : 0u) + (g_Frame.SurfaceInputs != 0 ? 3u : 0u)
                        + (g_Frame.Footprint != 0 ? 2u : 0u);
        float specularTrust = 0.0;
        float3 specularDelta = float3(0.0, 0.0, 0.0);
        if (g_Frame.Starting == 0 && (g_Frame.Tests & 1u) == 0)
        {
            const uint packedMotion = asuint(current[7].w);
            const float2 reflected = float2(f16tof32(packedMotion), f16tof32(packedMotion >> 16));
            const float2 position = FetchPosition(pixel, reflected + g_Frame.JitterShift);
            const float2 top = float2(g_Frame.Width - 1, g_Frame.Height - 1);
            if (reflected.x > -9000.0 && reflected.y > -9000.0 && all(position >= 0.0) && all(position <= top))
            {
                const Taps h = TapsAt(position);
                const float4 tap = float4((1.0 - h.f.x) * (1.0 - h.f.y), h.f.x * (1.0 - h.f.y), (1.0 - h.f.x) * h.f.y, h.f.x * h.f.y);
                float3 moved;
                [unroll] for (uint c = 0; c < 3; ++c)
                    moved[c] = tap.x * HistoryAt(h.p00, c) + tap.y * HistoryAt(uint2(h.p11.x, h.p00.y), c) +
                               tap.z * HistoryAt(uint2(h.p00.x, h.p11.y), c) + tap.w * HistoryAt(h.p11, c);
                const float3 past = ToPu(float3(Expm1Clamped(moved.r), Expm1Clamped(moved.g), Expm1Clamped(moved.b)) * (scale / lastScale));
                specularTrust = 1.0;
                specularDelta = past - noisy;
            }
        }
        channels[at] = specularDelta.r * specularTrust;
        channels[at + 1] = specularDelta.g * specularTrust;
        channels[at + 2] = specularDelta.b * specularTrust;
        channels[at + 3] = specularTrust;
        channels[at + 4] = current[4].w;   // (the specular share)
        channels[at + 5] = current[1].w;   // (the roughness, as features 12)
    }
    if (g_Frame.RawMean != 0)
    {
        // (Last of all the inputs, as oidn_unet.py's forward appends them; not hidden by blindness: none of it is the
        // network's own.)
        const uint at = 16 + MemoryChannels() + (g_Frame.HistoryLength != 0 ? 2u : 0u) + (g_Frame.SurfaceInputs != 0 ? 3u : 0u)
                        + (g_Frame.Footprint != 0 ? 2u : 0u) + (g_Frame.SpecularHistory != 0 ? 6u : 0u);
        const float3 meanPu = ToPu(rawMean.rgb * scale);
        channels[at] = meanPu.r - noisy.r;
        channels[at + 1] = meanPu.g - noisy.g;
        channels[at + 2] = meanPu.b - noisy.b;
        channels[at + 3] = log2(max(rawMean.w, 1.0)) / 6.0;
        NewRawMeans.Store4((pixel.y * g_Frame.PaddedWidth + pixel.x) * 16, asuint(rawMean));
    }
    if ((g_Frame.Tests & 512u) != 0)
    {
        // (Check 512 / option blind_estimate (the research branch's plan, "The history loop"): the network shown no history,
        // as at a fresh pixel: the history's difference and trust, the memory, the age, and the reflection's history and
        // its trust read as zero. The blend (Held, Finish) and the keep's age term still use the real ones. Its estimate is
        // then made from this frame alone, so its errors are new every frame and the blend averages them, where a network
        // copying its history feeds its own errors back: the slow drift of a still view. oidn_unet.py's columns.)
        [unroll] for (uint c = 12; c < 16; ++c)
            channels[c] = 0.0;
        [unroll] for (uint m = 0; m < 8; ++m)
            if (m < MemoryChannels())
                channels[16 + m] = 0.0;
        if (g_Frame.HistoryLength != 0)
            channels[16 + MemoryChannels()] = 0.0;
        if (g_Frame.SpecularHistory != 0)
        {
            const uint at = 16 + MemoryChannels() + (g_Frame.HistoryLength != 0 ? 2u : 0u) + (g_Frame.SurfaceInputs != 0 ? 3u : 0u)
                            + (g_Frame.Footprint != 0 ? 2u : 0u);
            [unroll] for (uint k = 0; k < 4; ++k)
                channels[at + k] = 0.0;
        }
    }
    if (!HistoryInFinish())
    {
        // (Moved in Finish instead, HistoryInFinish: nothing handed over.)
        const uint heldAt = (pixel.y * g_Frame.PaddedWidth + pixel.x) * 32;
        Held.Store4(heldAt, asuint(held));
#ifdef FUSED
        casterMark = CasterStep(casterMark, (g_Frame.Tests & 16777216u) == 0 && pixel.x < g_Frame.Width && pixel.y < g_Frame.Height ? t_DirectChoice[pixel] : uint4(0, 0, 0, 0));
#endif
        Held.Store4(heldAt + 16, asuint(float4(ageMotion, stillFrames, casterMark)));
        if (fastHistory)
            NewRawMeans.Store4((pixel.y * g_Frame.PaddedWidth + pixel.x) * 16, asuint(fastMoved));
    }

    if ((g_Frame.InputMaskLow | g_Frame.InputMaskHigh) != 0)
    {
        float kept[48];
        [unroll] for (uint z = 0; z < 48; ++z)
            kept[z] = 0.0;
        uint next = 0;
        [unroll] for (uint c = 0; c < 48; ++c)
            if (((c < 32 ? g_Frame.InputMaskLow >> c : g_Frame.InputMaskHigh >> (c - 32)) & 1u) != 0)
                kept[next++] = channels[c];
        channels = kept;
    }
    if (g_Frame.InputStepInv > 0.0)
    {
        // As signed bytes: each channel rounded to half precision, then to the first layer's step, exactly as its
        // Quantize8 (Conv3x3_8.hlsl) would on loading the halves; laid out as Read8Bytes reads (a byte a channel).
        const uint at = (pixel.y * g_Frame.PaddedWidth + pixel.x) * g_Frame.InChannels;
        const uint dither = InputDither();
        // (The frame's count, kept by Exposure_main beside its numbers.)
        uint seed = dither != 0 ? DitherHash(pixel.x + DitherHash(pixel.y + DitherHash(Exposure.Load(20)))) : 0;
        [unroll] for (uint q = 0; q < 12; ++q)
            if (q * 4 < g_Frame.InChannels)
            {
                uint packed = 0;
                [unroll] for (uint j = 0; j < 4; ++j)
                {
                    float offset = 0.0;
                    if (dither == 2 || (dither == 1 && q * 4 + j < 3))
                    {
                        seed = DitherHash(seed);
                        offset = (float(seed >> 8) + 0.5) / 16777216.0 * 0.998 - 0.499;   // (within half a step, never at it)
                    }
                    const int v = int(clamp(round(f16tof32(f32tof16(channels[q * 4 + j])) * g_Frame.InputStepInv + offset), -127.0, 127.0));
                    packed |= (uint(v) & 0xffu) << (8 * j);
                }
                NetworkInput.Store(at + q * 4, packed);
            }
        return;
    }
    const uint at = (pixel.y * g_Frame.PaddedWidth + pixel.x) * g_Frame.InChannels * 2;
    [unroll] for (uint q = 0; q < 24; ++q)
        if (q * 2 < g_Frame.InChannels)
            NetworkInput.Store(at + q * 4, f32tof16(channels[q * 2]) | (f32tof16(channels[q * 2 + 1]) << 16));
}

#ifdef COUPLED
// (A group is 2 x 2 cells: the network's size is a multiple of 16.)
[numthreads(8, 8, 1)]
void PackCoupled_main(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint thread : SV_GroupIndex)
{
    PackPixel(id);
    s_RawCell[thread] = s_RawLight;
    GroupMemoryBarrierWithGroupSync();
    if (thread >= 4)
        return;
    const uint2 within = uint2(thread & 1u, thread >> 1);
    const uint2 cell = group.xy * 2 + within;
    float3 sum = 0.0;
    uint counts = 0u;
    for (uint i = 0; i < 16; ++i)
    {
        const float4 raw = s_RawCell[(within.y * 4 + i / 4) * 8 + within.x * 4 + i % 4];
        sum += raw.rgb;
        counts |= raw.w > 0.0 ? 1u << i : 0u;
    }
    RawCells.Store4((cell.y * (g_Frame.PaddedWidth / 4) + cell.x) * 16, uint4(asuint(sum / 16.0), counts));
}
#endif

// ---------------------------------------------------------------------------------------------------------------------

// (Finish: the unfused build's, reading this frame's inputs as Pack, either way, stored them; and, FUSED, FinishFused,
// which moves the history itself (HistoryInFinish), reading them from where the fused Pack wrote them.)
#ifdef FUSED
#ifdef COUPLED
#define Finish_main FinishCoupled_main
#else
#define Finish_main FinishFused_main
#endif
float4 ThisFrameInput(uint2 p, uint part) { return asfloat(NewInputs.Load4((PixelOf(p) * 8 + part) * 16)); }
#else
float4 ThisFrameInput(uint2 p, uint part) { return Input(Inputs, p, part); }
#endif
[numthreads(8, 8, 1)]
void Finish_main(uint3 id : SV_DispatchThreadID)
{
    const uint2 pixel = id.xy;
    if (pixel.x >= g_Frame.PaddedWidth || pixel.y >= g_Frame.PaddedHeight)
        return;
    const uint at = (pixel.y * g_Frame.PaddedWidth + pixel.x) * g_Frame.OutChannels * 2;
    const uint4 a = NetworkOutput.Load4(at);
    const uint4 b = NetworkOutput.Load4(at + 16);
    const uint words[8] = { a.x, a.y, a.z, a.w, b.x, b.y, b.z, b.w };
    float raw[16];
    [unroll] for (uint w = 0; w < 8; ++w)
    {
        raw[w * 2] = f16tof32(words[w] & 0xffffu);
        raw[w * 2 + 1] = f16tof32(words[w] >> 16);
    }
    // The picture back from the curve, as log(1 + light) at this frame's exposure: the history keeps it so; the memory
    // bounded to -1..1.
    const float norm = PuNormScale();
#ifdef COUPLED
    {
        // (The light coupling, above: the network's light times the gain at this pixel, and back through the curve.)
        const float3 reflect = ThisFrameInput(pixel, 6).rgb;
        if (min(reflect.r, min(reflect.g, reflect.b)) > kCoupleUsable)
        {
            const float3 gain = GainAt(pixel, g_Frame.PaddedWidth / 4, g_Frame.PaddedHeight / 4);
            [unroll] for (uint g = 0; g < 3; ++g)
                raw[g] = PuForward(max(PuInverse(min(raw[g], 1.0) / norm), 0.0) * gain[g]) * norm;
        }
    }
#endif
    // (Hold, the check: a fixed share of the history, times its trust, kept: the blend the design proposes, untrained.)
    const uint heldAt = (pixel.y * g_Frame.PaddedWidth + pixel.x) * 32;
    float4 held;
    float2 ageMotion;
    float4 fastMovedHere = float4(0.0, 0.0, 0.0, -1.0);   // (HistoryInFinish: the short mean moved here, not by Pack)
    if (HistoryInFinish())
    {
        // (The history moved here, as Pack moves it otherwise (MoveHistory): this pass both reprojects and blends, and
        // nothing is handed between passes: Held keeps only the still count and the caster mark, from frame to frame.)
        const float scaleNow = asfloat(Exposure.Load(4));
        const float scaleBefore = asfloat(Exposure.Load(8));
        const float4 noisyDepth = ThisFrameInput(pixel, 0);
        const float3 motion = ThisFrameInput(pixel, 3).xyz;
        const bool fastHistory = g_Frame.RawMean == 0 && g_Frame.Blend != 0 && g_Frame.LightBlend != 0 && (g_Frame.Tests & 524288u) == 0;
        float stillFrames = 0.0, casterMark = 0.0;
        held = float4(0.0, 0.0, 0.0, 0.0);
        ageMotion = float2(0.0, 0.0);
#ifdef FUSED
        // (The glass test's depth, as Pack reads it: stored in part 6's w.)
        s_GlassNow = (g_Frame.Tests & 131072u) == 0 ? max(ThisFrameInput(pixel, 6).w, 0.0) : -1.0;
#endif
        if (g_Frame.Starting == 0 && (g_Frame.Tests & 1u) == 0)
        {
            SameRayBefore(pixel, noisyDepth.a, motion);   // (before MoveHistory: StillBefore reads its count)
            const MovedHistory mh = MoveHistory(pixel, noisyDepth, motion, scaleNow, scaleBefore, fastHistory);
            SameRayAfter(pixel, noisyDepth.a, motion, mh.depthFailed);
            held = float4(mh.past, mh.trust);
            ageMotion = mh.ageMotion;
            stillFrames = mh.stillFrames;
            casterMark = mh.casterMark;
            fastMovedHere = mh.fastMoved;
        }
        else if (g_Frame.HistoryLength != 0)
        {
            float moving = length(motion.xy) / 4.0;
            ageMotion = float2(0.0, isfinite(moving) ? saturate(moving) : 1.0);
        }
#ifdef FUSED
        casterMark = CasterStep(casterMark, (g_Frame.Tests & 16777216u) == 0 && pixel.x < g_Frame.Width && pixel.y < g_Frame.Height ? t_DirectChoice[pixel] : uint4(0, 0, 0, 0));
#endif
        Held.Store2(heldAt + 24, asuint(float2(stillFrames, casterMark)));
    }
    else
    {
        held = asfloat(Held.Load4(heldAt));
        ageMotion = asfloat(Held.Load4(heldAt + 16)).xy;
    }
    // (Option blend: keep = cap x sigmoid(its output 3) x the trust, as oidn_unet.py's forward; else the Hold check. Option
    // history_length: the logit plus the age's and the motion's direct terms.)
    float logit = raw[3];
    if (g_Frame.HistoryLength != 0)
        logit += g_Frame.KeepAgeX * saturate(ageMotion.x / kAgeMax) + g_Frame.KeepAgeY * ageMotion.y;
    // (The Hold check, above 0, replaces a blending network's keep too: a still view at 0.98 or 0.99 shows whether a
    // longer average calms a crawl its 0.95 at most leaves. 2026-12-08: it did nothing for such a network.)
    float keep = g_Frame.Blend != 0 && g_Frame.Hold <= 0.0 ? g_Frame.KeepCap / (1.0 + exp(-logit)) * held.a
                                                           : g_Frame.Hold * held.a;
    if ((g_Frame.Tests & 32768u) == 0 && g_Frame.Blend != 0 && g_Frame.Hold <= 0.0 && g_Frame.HistoryLength != 0)
        keep = HandKeep(ageMotion, held.a);
    // (Keep when still, always on for a network that blends, no setting (2026-12-08: "check keep when still is
    // the answer", "I don't want it a setting"; check 4096 turns it off to compare, the Hold check overrides it). How it
    // came: (2026-12-08: Hold at 0.99 calmed Bistro's crawl "to dlss levels, but obviously a lot of
    // ghosting"; the still shot at a forced 0.98, blind: 0.8 x DLSS-RR's noise up to 6 Hz): where the pixel has been
    // still n frames the keep is at least n / (n + 1), the running mean's share (Yang et al. 2009), up to kStillKeep; the
    // network's own where that is higher, and wherever anything moves. A light that changes over a still pixel lags by
    // the mean's length: what the check is for seeing.)
    if (g_Frame.Blend != 0 && g_Frame.Hold <= 0.0 && (g_Frame.Tests & 4096u) == 0)
    {
        const float n = asfloat(Held.Load(heldAt + 24));
        keep = max(keep, min(kStillKeep, n / (n + 1.0)) * held.a);
    }
    const uint memoryAt = g_Frame.Blend != 0 ? 4 : 3;
    // The estimate, through the curve (0 to 1). Option demod: the network's light times this frame's reflectance (with
    // the fog's transmittance) plus the noise-free rest, at this frame's exposure, back through the curve: a picture,
    // blended with the picture history (oidn_unet.py's forward).
    float est[3] = { min(raw[0], 1.0), min(raw[1], 1.0), min(raw[2], 1.0) };
    if (g_Frame.Demod != 0 && g_Frame.LightBlend == 0)
    {
        const float scaleNow = asfloat(Exposure.Load(4));
        const float3 reflect = max(ThisFrameInput(pixel, 6).rgb, 0.0);
        const float3 rest = max(Sanitised(ThisFrameInput(pixel, 7).rgb), 0.0) * scaleNow;
        [unroll] for (uint e = 0; e < 3; ++e)
        {
            const float light = max(PuInverse(est[e] / norm), 0.0);
            est[e] = PuForward(light * reflect[e] + rest[e]) * norm;
        }
    }
    // (The short average, above kFastRestart: this frame's estimate into the short mean; less of the history kept where
    // the two are apart. The history's value itself is used as fetched.)
    const float3 past = min(held.rgb, 1.0);
    const float kFastFrames = FastFrames(), kFastBand = FastBand();
    float fastLimit = -1.0;   // (not under 0: the counts come down to this many frames)
    uint surpriseSums = 0u;   // (the summed surprise's two sums for the next frame: none unless kept below)
    if (g_Frame.RawMean == 0 && g_Frame.Blend != 0 && g_Frame.LightBlend != 0 && (g_Frame.Tests & 524288u) == 0)
    {
        const uint fastAt = (pixel.y * g_Frame.PaddedWidth + pixel.x) * 16;
        const float4 moved = HistoryInFinish() ? fastMovedHere : asfloat(NewRawMeans.Load4(fastAt));
        const float3 now = float3(est[0], est[1], est[2]);
        float3 fast = now;
        float wobble = 0.0;
        if (moved.w >= 0.0 && held.a > 0.0)
        {
            const float frames = min(ageMotion.x + 1.0, kFastFrames);
            const float3 step = now - moved.rgb;
            fast = moved.rgb + step / frames;
            // (The wobble: the step's mean square over the same frames or kWobbleFrames, a frame's share capped at twice the wobble,
            // so a real change, which is what the band is there to catch, widens it only slowly.)
            // (Capped from the first frame after the wobble's start, not only at the mean's full length: a restart
            // brings the frames down, and uncapped there, the steps of a shadow still crossing the pixel went straight
            // into the wobble, widening the band just where the change was: the hand-built keep left more of a moving
            // shadow's trail than a low keep everywhere did, 2026-12-14 09:26.)
            float square = dot(step, step) / 3.0;
            if (moved.w > 0.0)
                square = min(square, 2.0 * moved.w + 4.0 * kFastFloor * kFastFloor);
            // (Over frames of its own it isn't started afresh when the counts come down, which is just when it's needed. Its
            // first step alone says little: twice its square, so a quiet first step doesn't read the next one as a change.)
            if (WobbleApart())
                wobble = moved.w > 0.0 ? lerp(moved.w, square, 1.0 / kWobbleFrames) : 2.0 * square;
            else
                wobble = lerp(moved.w, square, 1.0 / frames);
            const uint surpriseRule = SurpriseRule();
            const float stillFor = surpriseRule != 0u ? asfloat(Held.Load(heldAt + 24)) : 0.0;
            if (surpriseRule != 0u && stillFor >= 1.0)
            {
                // (The summed surprise, above SurpriseRule, beside the short average. Not while the moving-caster rule holds
                // the counts down, nor on the wobble's first frame: the sums stay at 0.)
                if (keep > 0.0 && moved.w > 0.0 && !((g_Frame.Tests & 16777216u) == 0 && asfloat(Held.Load(heldAt + 28)) > 0.0))
                {
                    const uint word = Held.Load(heldAt + 12);
                    float2 sums = float2(f16tof32(word & 0xffffu), f16tof32(word >> 16));
                    // (Whatever the word held before the check was ticked: numbers, and none past the limit.)
                    sums = all(isfinite(sums)) ? clamp(sums, 0.0, SurpriseLimit()) : 0.0;
                    if (stillFor < 2.0)
                        sums = 0.0;
                    const float frames = max(ageMotion.x, min(stillFor, 1.0 / (1.0 - kStillKeep)));   // (in the history, as the keep has it)
                    const float miss = dot(now - past, float3(1.0, 1.0, 1.0) / 3.0);
                    const float expected = sqrt(wobble * (1.0 + 1.0 / max(frames, 1.0))) + kFastFloor;
                    const float surprise = clamp(miss / expected, -SurpriseTop(), SurpriseTop());
                    sums = max(sums + float2(surprise, -surprise) - SurpriseSlack(), 0.0);
                    if (max(sums.x, sums.y) > SurpriseLimit())
                    {
                        fastLimit = kFastRestart;
                        keep = min(keep, fastLimit / (fastLimit + 1.0));
                        if (s_CountWhy == 0u && stillFor > fastLimit)
                            s_CountWhy = 7u;
                        Held.Store(heldAt + 24, asuint(min(stillFor, fastLimit)));
                        sums = 0.0;
                    }
                    surpriseSums = f32tof16(sums.x) | (f32tof16(sums.y) << 16);
                }
            }
            // (On a still pixel both run: the sums find a faint change, the short average a large one or one of colour alone.)
            if (keep > 0.0)
            {
                const float band = kFastBand * sqrt(wobble) + kFastFloor;
                const float3 out3 = abs(past - fast) / band;
                const float over = max(out3.r, max(out3.g, out3.b));
                if (over > 1.0)
                {
                    // (How far the counts come down: none at the band's edge, to kFastRestart at twice it and beyond:
                    // a real change, since both sides are means (the short one's own noise is about a quarter of a
                    // wobble). The age coming down restarts the short mean too (its frames above), so neither trails
                    // the change. To kFastFrames only, a moving shadow stayed blurred (2026-12-14); the
                    // network's own keep, low everywhere, cleared it but "gets noisy like crazy on bistro".)
                    const float shortLimit = lerp(1.0 / (1.0 - kStillKeep), kFastRestart, saturate(over - 1.0));
                    fastLimit = fastLimit >= 0.0 ? min(fastLimit, shortLimit) : shortLimit;
                    if (shortLimit <= kFastRestart)
                        surpriseSums = 0u;   // (it let go: the sums start over with it)
                    keep = min(keep, fastLimit / (fastLimit + 1.0));
                    if (s_CountWhy == 0u && asfloat(Held.Load(heldAt + 24)) > fastLimit)
                        s_CountWhy = 5u;
                    Held.Store(heldAt + 24, asuint(min(asfloat(Held.Load(heldAt + 24)), fastLimit)));
                }
            }
        }
        const float3 kept = float3(log(1.0 + max(PuInverse(fast.r / norm), 0.0)), log(1.0 + max(PuInverse(fast.g / norm), 0.0)),
                                   log(1.0 + max(PuInverse(fast.b / norm), 0.0)));
        NewRawMeans.Store4(fastAt, asuint(float4(kept, wobble)));
        if (SurpriseRule() != 0u)
            Held.Store(heldAt + 12, surpriseSums);
    }
    // (The moving-caster rule, above CasterFrames: while the pixel's mark lasts, the counts held down to CasterRestart
    // frames (InsideFrames well inside a moving shadow), so the blend is mostly this frame's estimate; they build again from there once the mark has gone.)
    if (g_Frame.Blend != 0 && g_Frame.Hold <= 0.0 && (g_Frame.Tests & 16777216u) == 0 && keep > 0.0 &&
        asfloat(Held.Load(heldAt + 28)) > 0.0)
    {
        const bool insideShadow = InsideShadow(asfloat(Held.Load(heldAt + 28)));   // (the inside of a moving shadow, above InsideFrames)
        const float limit = insideShadow ? InsideFrames() : CasterRestart();
        fastLimit = fastLimit >= 0.0 ? min(fastLimit, limit) : limit;
        keep = min(keep, limit / (limit + 1.0));
        if (s_CountWhy == 0u && asfloat(Held.Load(heldAt + 24)) > limit)
            s_CountWhy = insideShadow ? 8u : 6u;
        Held.Store(heldAt + 24, asuint(min(asfloat(Held.Load(heldAt + 24)), limit)));
    }
    float history[12];
    [unroll] for (uint c = 0; c < 3; ++c)
    {
        if ((g_Frame.Tests & 128u) != 0 && keep > 0.0)
        {
            // (Check 128: the blend in linear light, not the PU curve's space. Averaging noisy values through a curve that
            // bends like a log reads darker, the more so the noisier the channel: in dim bounce-lit areas red and blue,
            // noisier than green, darken more: the green tint the author saw on Bistro's and Sponza's floors, gone with no
            // history, 2026-12-04.)
            const float now = max(PuInverse(est[c] / norm), 0.0);
            const float before = max(PuInverse(past[c] / norm), 0.0);
            history[c] = log(1.0 + lerp(now, before, keep));
        }
        else
        {
            const float estimate = keep > 0.0 ? lerp(est[c], past[c], keep) : est[c];
            history[c] = log(1.0 + max(PuInverse(min(estimate, 1.0) / norm), 0.0));
        }
    }
    // (Option history_length: this frame's age for the next, after the memory: one more where the history held, 1 where it
    // started afresh.)
    const float nextAge = held.a > 0.0 ? min((fastLimit >= 0.0 ? min(ageMotion.x, fastLimit) : ageMotion.x) + 1.0, kAgeMax) : 1.0;
    const uint h = (pixel.y * g_Frame.PaddedWidth + pixel.x) * HistoryStride() * 4;
    if (HistoryStride() == 4u)
    {
        // (The short history: the picture and the age; the memory's outputs, never read again, not squashed or stored.)
        NewHistory.Store4(h, asuint(float4(history[0], history[1], history[2], g_Frame.HistoryLength != 0 ? nextAge : 0.0)));
    }
    else
    {
        [unroll] for (uint m = 0; m < 9; ++m)
            history[3 + m] = m < MemoryChannels() ? tanh(raw[min(memoryAt + m, 15u)]) : 0.0;
        if (g_Frame.HistoryLength != 0)
            history[3 + MemoryChannels()] = nextAge;
        NewHistory.Store4(h, asuint(float4(history[0], history[1], history[2], history[3])));
        NewHistory.Store4(h + 16, asuint(float4(history[4], history[5], history[6], history[7])));
        NewHistory.Store4(h + 32, asuint(float4(history[8], history[9], history[10], history[11])));
    }

    if (pixel.x < g_Frame.Width && pixel.y < g_Frame.Height)
    {
        const float scale = asfloat(Exposure.Load(4));
        float3 light = float3(Expm1Clamped(history[0]), Expm1Clamped(history[1]), Expm1Clamped(history[2])) / scale;
        if ((g_Frame.Tests & 3072u) != 0 && g_Frame.Blend != 0 && (g_Frame.LightBlend != 0 || g_Frame.Demod == 0))
        {
            // (Check 1024, always on for a network trained with option crossover, and 2048, wider, untrained: the picture's light = this frame's estimate + the blurred
            // difference of the blend from the estimate, so the blend gives only the broad band (its long average, which
            // ended the blotches) and the fine band is this frame's, at this frame's jittered samples: the blend
            // averaging frames jittered apart on the render-size grid cancels what is finer than the grid, and a blind
            // network can't put it back. The history itself is blended as before; only the picture changes. A Gaussian
            // of sigma 1.5 pixels over 5 x 5 (2048: 3 over 9 x 9). The band split: Burt and Adelson 1983. Fable's
            // review, 2026-12-07. In the curve's space, as the blend.)
            const bool wide = (g_Frame.Tests & 2048u) != 0;
            const int radius = wide ? 4 : 2;
            const float falloff = wide ? 1.0 / 18.0 : 1.0 / 4.5;
            float3 low = 0.0;
            float total = 0.0;
            for (int dy = -radius; dy <= radius; ++dy)
                for (int dx = -radius; dx <= radius; ++dx)
                {
                    // (The picture's edge repeated, not the padding's: oidn_unet.py's crossover_blur.)
                    const int2 n = clamp(int2(pixel) + int2(dx, dy), int2(0, 0), int2(g_Frame.Width, g_Frame.Height) - 1);
                    const uint cell = uint(n.y) * g_Frame.PaddedWidth + uint(n.x);
                    const uint2 o = NetworkOutput.Load2(cell * g_Frame.OutChannels * 2);
                    const float4 r = float4(f16tof32(o.x & 0xffffu), f16tof32(o.x >> 16), f16tof32(o.y & 0xffffu),
                                            f16tof32(o.y >> 16));
                    const float4 was = asfloat(Held.Load4(cell * 32));
                    float l = r.w;
                    if (g_Frame.HistoryLength != 0)
                    {
                        const float2 am = asfloat(Held.Load2(cell * 32 + 16));
                        l += g_Frame.KeepAgeX * saturate(am.x / kAgeMax) + g_Frame.KeepAgeY * am.y;
                    }
                    float k = (g_Frame.Hold > 0.0 ? g_Frame.Hold : g_Frame.KeepCap / (1.0 + exp(-l))) * was.a;
                    if ((g_Frame.Tests & 32768u) == 0 && g_Frame.Hold <= 0.0 && g_Frame.HistoryLength != 0)
                        k = HandKeep(asfloat(Held.Load2(cell * 32 + 16)), was.a);
                    if (g_Frame.Hold <= 0.0 && (g_Frame.Tests & 4096u) == 0)
                    {
                        const float n = asfloat(Held.Load(cell * 32 + 24));
                        k = max(k, min(kStillKeep, n / (n + 1.0)) * was.a);
                    }
                    const float w = exp(-float(dx * dx + dy * dy) * falloff);
                    low += w * k * (min(was.rgb, 1.0) - min(r.rgb, 1.0));
                    total += w;
                }
            const float3 crossed = saturate(float3(est[0], est[1], est[2]) + low / total);
            light = float3(max(PuInverse(crossed.r / norm), 0.0), max(PuInverse(crossed.g / norm), 0.0),
                           max(PuInverse(crossed.b / norm), 0.0)) / scale;
        }
        if (g_Frame.LightBlend != 0)
        {
            // (Option light_blend: the blended light (the history) times this frame's reflectance with the fog's
            // transmittance, plus the noise-free rest: the picture, as oidn_unet.py composes it after the blend.)
            const float3 reflect = max(ThisFrameInput(pixel, 6).rgb, 0.0);
            const float3 rest = max(Sanitised(ThisFrameInput(pixel, 7).rgb), 0.0);
            light = light * reflect + rest;
        }
        if ((g_Frame.View & 255u) == 2)
        {
            // (A network trained on the jittered samples (option nearest_target), below Native: its estimate before the
            // blend, which sits at this frame's samples; the blend's history would average the jitter back toward the
            // pixel centres. The enlarging gathers over frames instead. 2026-12-06.)
            [unroll] for (uint e = 0; e < 3; ++e)
                light[e] = max(PuInverse(min(est[e], 1.0) / norm), 0.0) / scale;
            if (g_Frame.LightBlend != 0)
                light = light * max(ThisFrameInput(pixel, 6).rgb, 0.0) + max(Sanitised(ThisFrameInput(pixel, 7).rgb), 0.0);
        }
        if ((g_Frame.View & 255u) == 1)
        {
            // (A network that blends (option blend, or the Hold check): the share of last frame's picture the blend kept. Else
            // the trust it was given, as packed for it: channel 15 of its input, half precision. Not the packed trust for a
            // blending network: the blind check zeroes that input, and the view read black while the blend kept history,
            // 2026-12-07.)
            if ((g_Frame.Tests & 1048576u) != 0)
            {
                // (Check 1048576: keep when still's count, black at none to white at 100 frames; where something set
                // it back this frame, why (s_CountWhy): yellow off the screen, red the depth test, magenta no
                // in-place tap, blue moving, green the short average, orange the summed surprise, cyan the moving-caster rule,
                // pink the inside of a moving shadow (InsideFrames). Only with the
                // history moved in this pass, the default.)
                const float n = asfloat(Held.Load(heldAt + 24));
                light = saturate(n / 100.0);
                if (s_CountWhy == 1u) light = float3(1.0, 1.0, 0.0);
                if (s_CountWhy == 2u) light = float3(1.0, 0.0, 0.0);
                if (s_CountWhy == 3u) light = float3(1.0, 0.0, 1.0);
                if (s_CountWhy == 4u) light = float3(0.0, 0.2, 1.0);
                if (s_CountWhy == 5u) light = float3(0.0, 1.0, 0.0);
                if (s_CountWhy == 6u) light = float3(0.0, 1.0, 1.0);
                if (s_CountWhy == 7u) light = float3(1.0, 0.4, 0.0);
                if (s_CountWhy == 8u) light = float3(1.0, 0.5, 0.8);
            }
            else if (g_Frame.Blend != 0 || g_Frame.Hold > 0.0)
                light = keep;
            else
            {
                const uint inputPixel = pixel.y * g_Frame.PaddedWidth + pixel.x;
                if (g_Frame.InputStepInv > 0.0)
                {
                    // (The input as signed bytes, Pack: channel 15's byte, back at its step.)
                    const uint word = NetworkInput.Load(inputPixel * g_Frame.InChannels + 12);
                    light = float(int((word >> 24) << 24) >> 24) / g_Frame.InputStepInv;
                }
                else
                {
                    const uint word = NetworkInput.Load(inputPixel * g_Frame.InChannels * 2 + 15 / 2 * 4);
                    light = f16tof32(word >> 16);
                }
            }
        }
        // (In half precision, 8 bytes a pixel (2026-12-17): every reader ends in half precision anyway, the output or
        // FSR's colour image (Renderer.hlsl), so the rounding only happens sooner. Within half's range, as those
        // readers clamp it.)
        const float3 kept = clamp(light, -65504.0, 65504.0);
        Picture.Store2((pixel.y * g_Frame.Width + pixel.x) * 8,
                       uint2(f32tof16(kept.r) | (f32tof16(kept.g) << 16), f32tof16(kept.b) | (f32tof16(1.0) << 16)));
    }
}
