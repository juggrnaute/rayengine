// RayDenoiser: what its 8-bit layers' kernels share (Conv3x3_8.hlsl, Conv3x3_8Fast.hlsl): a layer's constants and buffers, and its
// input values read from their sources and rounded to signed bytes. Included after Platform.hlsli.
#ifndef RAY_RAYDENOISER_CONV3X3_8_LOAD_HLSLI
#define RAY_RAYDENOISER_CONV3X3_8_LOAD_HLSLI

struct LayerConstants
{
    uint Width;          // this layer's picture
    uint Height;
    uint Pitch;          // its rows' length in pixels, in the output and in any source the same size
    uint InChannels;     // all of them, a multiple of 16
    uint InChannels0;    // from Source0 (the rest from Source1)
    uint Mode0;          // 0 as it is, 1 max-pooled, 2 upsampled
    uint Mode1;
    uint Pitch0;         // Source0's and Source1's rows, in their own pixels
    uint Pitch1;
    uint OutChannels;    // a multiple of 16
    uint Relu;
    float InScale;       // 8-bit layers: the input's step (its trained range / 127)
    uint InChannels8;    // 8-bit layers: the weights' input rows, InChannels rounded up to TILE_K
    uint Format0;        // 8-bit layers: how Source0 and Source1 are stored: 0 half, 1 signed 8-bit (Step0, Step1 a step)
    uint Format1;
    float Step0;
    float Step1;
    uint OutFormat;      // 8-bit layers: 0 half out; 1 signed 8-bit out, at OutStep (its consumer's input step)
    float OutStep;
    float InScaleInv;    // 1 / InScale and 1 / OutStep: the rounding multiplies (a division a value cost time)
    float OutStepInv;
};
RAY_PUSH_CONSTANT ConstantBuffer<LayerConstants> g_Layer : register(b0);

ByteAddressBuffer Source0 : register(t0);
ByteAddressBuffer Source1 : register(t1);
TILE_WEIGHTS Weights : register(t2);   // signed 8-bit, [tap][InChannels8][OutChannels]
ByteAddressBuffer Biases : register(t3);    // half
ByteAddressBuffer Scales : register(t4);    // float, one an output channel: its weights' step
RWByteAddressBuffer Output : register(u0);

// 8 halves (a uint4) as their largest with another 8, element by element.
uint4 Max8(uint4 a, uint4 b)
{
    uint4 r;
    [unroll] for (uint i = 0; i < 4; ++i)
    {
        const float lo = max(f16tof32(a[i] & 0xffff), f16tof32(b[i] & 0xffff));
        const float hi = max(f16tof32(a[i] >> 16), f16tof32(b[i] >> 16));
        r[i] = f32tof16(lo) | (f32tof16(hi) << 16);
    }
    return r;
}

// 8 channels (from the channel'th, of a source with `channels` a pixel) of the source pixel for picture pixel (x, y).
uint4 Read8(ByteAddressBuffer source, uint mode, uint pitch, uint channels, uint channel, uint x, uint y)
{
    if (mode == 2)
        return source.Load4((((y / 2) * pitch + x / 2) * channels + channel) * 2);
    if (mode == 1)
    {
        const uint at = ((2 * y) * pitch + 2 * x) * channels + channel;
        const uint down = pitch * channels;
        return Max8(Max8(source.Load4(at * 2), source.Load4((at + channels) * 2)),
                    Max8(source.Load4((at + down) * 2), source.Load4((at + down + channels) * 2)));
    }
    return source.Load4(((y * pitch + x) * channels + channel) * 2);
}

uint2 Quantize8(uint4 halves);

// 8 signed bytes (a uint2) as their largest with another 8, byte by byte (max pooling commutes with the rounding).
uint2 MaxBytes(uint2 a, uint2 b)
{
    uint2 r = 0;
    [unroll] for (uint j = 0; j < 8; ++j)
    {
        const int x = int(((a[j / 4] >> (8 * (j % 4))) & 0xff) << 24) >> 24;
        const int y = int(((b[j / 4] >> (8 * (j % 4))) & 0xff) << 24) >> 24;
        r[j / 4] |= (uint(max(x, y)) & 0xff) << (8 * (j % 4));
    }
    return r;
}

// 8 channels of an 8-bit source (one byte a channel), read as Read8 reads a half one.
uint2 Read8Bytes(ByteAddressBuffer source, uint mode, uint pitch, uint channels, uint channel, uint x, uint y)
{
    if (mode == 2)
        return source.Load2(((y / 2) * pitch + x / 2) * channels + channel);
    if (mode == 1)
    {
        const uint at = ((2 * y) * pitch + 2 * x) * channels + channel;
        const uint down = pitch * channels;
        return MaxBytes(MaxBytes(source.Load2(at), source.Load2(at + channels)),
                        MaxBytes(source.Load2(at + down), source.Load2(at + down + channels)));
    }
    return source.Load2((y * pitch + x) * channels + channel);
}

// 8 signed bytes stored at another step, rounded again to this layer's (a source read by two layers, stored at the
// first's step: enc_conv1, 2 and 3's outputs feed the decoder too).
uint2 Restep(uint2 packed, float from)
{
    const float ratio = from * g_Layer.InScaleInv;
    uint2 r = 0;
    [unroll] for (uint j = 0; j < 8; ++j)
    {
        const int q = int(((packed[j / 4] >> (8 * (j % 4))) & 0xff) << 24) >> 24;
        const int n = int(clamp(round(float(q) * ratio), -127.0, 127.0));
        r[j / 4] |= (uint(n) & 0xff) << (8 * (j % 4));
    }
    return r;
}

// 8 channels of a source as this layer's signed bytes, whichever way it's stored.
uint2 Load8(ByteAddressBuffer source, uint format, float step, uint mode, uint pitch, uint channels, uint channel,
            uint x, uint y)
{
    if (format == 1)
    {
        const uint2 bytes = Read8Bytes(source, mode, pitch, channels, channel, x, y);
        return step == g_Layer.InScale ? bytes : Restep(bytes, step);
    }
    return Quantize8(Read8(source, mode, pitch, channels, channel, x, y));
}

// 8 halves rounded to signed 8 bits with the layer's input step, as oidn_unet.py's fake_quantize (times the step's
// inverse rather than divided by it: off from PyTorch by a step only when a value lands within a rounding of a half):
// round to the nearest, ties to even (HLSL's round), held to -127..127; packed 4 a uint, the first in the lowest byte.
uint2 Quantize8(uint4 halves)
{
    uint2 packed = 0;
    [unroll] for (uint j = 0; j < 8; ++j)
    {
        const uint h = (halves[j / 2] >> (16 * (j % 2))) & 0xffff;
        const int q = int(clamp(round(f16tof32(h) * g_Layer.InScaleInv), -127.0, 127.0));
        packed[j / 4] |= (uint(q) & 0xff) << (8 * (j % 4));
    }
    return packed;
}

#endif
