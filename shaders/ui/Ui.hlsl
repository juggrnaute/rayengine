// RayEngine - game UI (docs/plans/ui.md; render/UiPass): every rectangle of the Screens, drawn over
// the finished picture at the window's resolution, back to front. A Panel is worked out by distance
// from its rounded edge (no textures): its fill, a border inside the edge, a soft shadow behind,
// each edge smoothed over a pixel. An Image is its picture, tinted. A letter of a Text is read from the
// font sheet by its distance to the outline (ui/UiText: 128 on it), smoothed over a pixel of the
// drawing whatever its size. The picture is display-encoded
// (sRGB values, as the renderers write), so the colours here are too; written premultiplied.
// Copyright (c) 2026 RayEngine contributors.

#pragma pack_matrix(row_major)

#include <donut/shaders/binding_helpers.hlsli>
#include "ui/UiParameters.h"

cbuffer c_Ui : register(b0)
{
    UiConstants g_Ui;
};
StructuredBuffer<UiQuad> t_Quads : register(t0);
Texture2D<float4> t_Image : register(t1);   // this draw's picture (an Image's; a stand-in for Panels)
SamplerState s_Linear : register(s0);

struct VertexOut
{
    float4 position : SV_Position;
    float2 pixel : PIXEL;                 // pixels from the drawing's top-left, before an italic letter's slant
    nointerpolation uint quad : QUAD;
};

// How much a quad's drawn area reaches past its rectangle: its shadow, and a pixel for the smoothed edge.
float Reach(UiQuad q)
{
    return q.shadowOpacity > 0.0 ? q.shadowSize + abs(q.shadowOffset) + 1.0 : 1.0;
}

VertexOut MainVS(uint vertex : SV_VertexID, uint instance : SV_InstanceID)
{
    VertexOut o;
    o.quad = g_Ui.firstQuad + instance;
    const UiQuad q = t_Quads[o.quad];
    const float reach = q.textured != 0 ? 0.0 : Reach(q);
    // Two triangles: 0 1 2, 2 1 3 of the corners (0,0) (1,0) (0,1) (1,1).
    static const uint kCorner[6] = { 0, 1, 2, 2, 1, 3 };
    const uint c = kCorner[vertex];
    const float2 corner = float2(c & 1, c >> 1);
    const float2 lo = q.rect.xy - reach;
    const float2 hi = q.rect.zw + reach;
    o.pixel = lerp(lo, hi, corner);
    const float2 drawn = o.pixel + float2(q.slant * (q.baseline - o.pixel.y), 0.0);
    const float2 ndc = drawn / g_Ui.size * float2(2.0, -2.0) + float2(-1.0, 1.0);
    o.position = float4(ndc, 0.0, 1.0);
    return o;
}

// Distance from a rounded rectangle's edge (negative inside), half its size `halfSize`, corner radius `r`.
float RoundedBox(float2 p, float2 halfSize, float r)
{
    r = min(r, min(halfSize.x, halfSize.y));
    const float2 d = abs(p) - halfSize + r;
    return length(max(d, 0.0)) + min(max(d.x, d.y), 0.0) - r;
}

float3 Encode(float3 linearColour)   // linear to display (sRGB)
{
    const float3 c = saturate(linearColour);
    return select(c <= 0.0031308, c * 12.92, 1.055 * pow(c, 1.0 / 2.4) - 0.055);
}

float4 Drawn(UiQuad q, VertexOut i);

// Each rectangle, cut to the Scroll Views it is inside (U5a): a rounded box, its edge smoothed over a
// pixel like every other. (Premultiplied, so the cut is one multiply.)
float4 MainPS(VertexOut i) : SV_Target
{
    const UiQuad q = t_Quads[i.quad];
    const float2 clipCentre = (q.clip.xy + q.clip.zw) * 0.5;
    const float2 clipHalf = (q.clip.zw - q.clip.xy) * 0.5;
    // (The pixel as drawn: an italic letter's lean included.)
    const float2 drawn = i.pixel + float2(q.slant * (q.baseline - i.pixel.y), 0.0);
    const float inside = saturate(0.5 - RoundedBox(drawn - clipCentre, clipHalf, q.clipRadius));
    if (inside <= 0.0)
        discard;
    return Drawn(q, i) * inside;
}

float4 Drawn(UiQuad q, VertexOut i)
{
    const float2 centre = (q.rect.xy + q.rect.zw) * 0.5;
    const float2 halfSize = (q.rect.zw - q.rect.xy) * 0.5;
    const float d = RoundedBox(i.pixel - centre, halfSize, q.radius);
    const float cover = saturate(0.5 - d);   // (the edge smoothed over a pixel)

    if (q.textured == 2)
    {
        const float2 t = saturate((i.pixel - q.rect.xy) / max(q.rect.zw - q.rect.xy, 1e-3));
        const float sheet = t_Image.SampleLevel(s_Linear, lerp(q.uv.xy, q.uv.zw, t), 0).r;
        // Pixels inside the outline, pushed out for bold.
        const float inside = (sheet * 255.0 - 128.0) / 128.0 * q.spread * q.pixelsPerTexel + q.radius;
        if (q.shadowSize > 0.0)
        {
            // A soft letter (a Text's shadow): its edge, and its outline's, spread over shadowSize.
            const float soft = smoothstep(0.0, 1.0, saturate((inside + q.border) / q.shadowSize + 0.5));
            const float alpha = soft * q.colour.a;
            return float4(q.colour.rgb * alpha, alpha);
        }
        const float fill = saturate(inside + 0.5) * q.colour.a;
        float4 o = float4(q.colour.rgb * fill, fill);
        if (q.border > 0.0)
        {
            // The outline round it, behind the fill.
            const float ring = saturate(inside + q.border + 0.5) * q.borderColour.a;
            o += float4(q.borderColour.rgb * ring, ring) * (1.0 - o.a);
        }
        return o;
    }
    if (q.textured != 0)
    {
        const float2 t = saturate((i.pixel - q.rect.xy) / max(q.rect.zw - q.rect.xy, 1e-3));
        const float4 picture = t_Image.SampleLevel(s_Linear, lerp(q.uv.xy, q.uv.zw, t), 0);   // (linear: an sRGB texture)
        const float alpha = picture.a * q.colour.a * cover;
        return float4(Encode(picture.rgb) * q.colour.rgb * alpha, alpha);
    }

    // The fill, its border inside the edge.
    float3 colour = q.colour.rgb;
    if (q.border > 0.0)
        colour = lerp(q.borderColour.rgb, q.colour.rgb, saturate(-d - q.border + 0.5));
    const float fillAlpha = cover * q.colour.a;
    float4 o = float4(colour * fillAlpha, fillAlpha);

    // The soft shadow behind: the same box moved down, its edge spread over Shadow Size.
    if (q.shadowOpacity > 0.0)
    {
        const float spread = max(q.shadowSize, 1.0);
        const float ds = RoundedBox(i.pixel - centre - float2(0.0, q.shadowOffset), halfSize, q.radius + q.shadowSize * 0.5);
        const float t = saturate(ds / spread + 0.5);
        const float shadow = q.shadowOpacity * (1.0 - smoothstep(0.0, 1.0, t));
        o += float4(0.0, 0.0, 0.0, shadow) * (1.0 - o.a);
    }
    return o;
}
