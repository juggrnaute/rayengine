// RayEngine - the grading table (post effects; shaders/post/Grading.h): each entry, a colour of the
// scene's light, graded and tone mapped as the scene's grading components ask, then through the
// Colour Lookup where there is one (or, for a table taking film log, through it in place of the tone
// curve). Made again only when a setting changes (32 x 32 x 32 entries:
// well under a tenth of a millisecond).
// Copyright (c) 2026 RayEngine contributors.

#include <donut/shaders/binding_helpers.hlsli>
#include "post/Grading.h"

cbuffer c_Grading : register(b0) { GradingConstants g_Grading; };
Texture3D<float4> t_UserLut  : register(t0);   // the Colour Lookup's table (sRGB in and out)
SamplerState s_Linear        : register(s0);
RWTexture3D<float4> u_Table  : register(u0);

float3 ToSrgb(float3 c)
{
    c = saturate(c);
    return select(c <= 0.0031308, c * 12.92, 1.055 * pow(c, 1.0 / 2.4) - 0.055);
}

float3 FromSrgb(float3 c)
{
    c = saturate(c);
    return select(c <= 0.04045, c / 12.92, pow((c + 0.055) / 1.055, 2.4));
}

[numthreads(4, 4, 4)]
void main(uint3 entry : SV_DispatchThreadID)
{
    if (any(entry >= GRADING_LUT_SIZE))
        return;
    const float3 light = GradingLutDecode(float3(entry) / float(GRADING_LUT_SIZE - 1));
    if (g_Grading.userLut != 0 && g_Grading.userLutLog != 0)
    {
        // A print film emulation (a table taking film log): the light in film log through the table
        // instead of the tone curve (its output is a video picture, gamma 2.4), the screen's grading after.
        const float3 scene = GradeScene(light, g_Grading);
        const float n = g_Grading.userLutSize;
        const float3 at = GradeCineon(scene) * ((n - 1.0) / n) + 0.5 / n;
        const float3 looked = pow(saturate(t_UserLut.SampleLevel(s_Linear, at, 0).rgb), 2.4);
        const float3 toned = ToneMapWith(g_Grading.toneMapper, scene);
        u_Table[entry] = float4(GradeScreen(lerp(toned, looked, g_Grading.userLutAmount), g_Grading), 1.0);
        return;
    }
    float3 shown = GradeColour(light, g_Grading);
    if (g_Grading.userLut != 0)
    {
        // A table from another program (a .cube file): sRGB colours in, sRGB colours out.
        const float n = g_Grading.userLutSize;
        const float3 at = ToSrgb(shown) * ((n - 1.0) / n) + 0.5 / n;
        const float3 looked = FromSrgb(t_UserLut.SampleLevel(s_Linear, at, 0).rgb);
        shown = lerp(shown, looked, g_Grading.userLutAmount);
    }
    u_Table[entry] = float4(shown, 1.0);
}
