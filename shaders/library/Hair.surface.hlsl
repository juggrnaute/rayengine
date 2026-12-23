// RayEngine - the Hair shader: strands of hair or fur, on the Hair shading model (decision 0029). Light glances off a strand's
// outside as a white highlight, passes through and glows with the light behind, and comes back off the far wall as a second,
// coloured highlight; and what one strand lets by lights the next, which is what makes fair hair fair. For
// strand meshes (.hair files). The colour comes from the pigment real hair has, Melanin and how red it is, or from
// Base Color for dyed hair and fur. Part of the engine's read-only library (decision 0004): Copy to Assets to make your own.
// Copyright (c) 2026 RayEngine contributors.
//
// [Shader] name "Hair" id "8d3b60c7e2f94a15b7c4d1096a5ef328" model Hair
// [Property] toggle Natural = true "Natural Color" "On: the color real hair gets from its pigment (Melanin, Redness). Off: Base Color, for dyed hair and fur."
// [Property] float Melanin = 0.45 range(0, 1) "Melanin" "How much pigment: 0 white, 0.15 blond, 0.45 brown, 0.8 and up black." ignoredUnless(Natural)
// [Property] float Redness = 0.3 range(0, 1) "Redness" "How much of it is the red kind: 1 for ginger." ignoredUnless(Natural)
// [Property] color BaseColor = (1, 1, 1) "Base Color" ignoredWhen(Natural)
// [Property] float Variation = 0.15 range(0, 1) "Variation" "How much one strand's color differs from the next's."
// [Property] float Roughness = 0.3 range(0, 1) "Roughness" "How wide the highlights are along the strands: 0.2 sleek, 0.5 dry."
// [Property] float RoundRoughness = 0.3 range(0, 1) "Roughness Around" "How widely light spreads around each strand: more looks softer and lighter."
// [Property] float ScaleTilt = 2 range(0, 10) "Scale Tilt" "How far the scales on a strand lean towards its tip, in degrees. It pulls the two highlights apart."
// [Property] color Emission = (0, 0, 0) "Emission" emission
// [Property] float EmissionStrength = 1 range(0, 10000) "Emission Strength" emission

void Surface(SurfaceInput input, inout SurfaceOutput o)
{
    // (V is a random number of the strand's own.)
    const float own = 1.0 + (input.uv.y * 2.0 - 1.0) * Variation;
    if (Natural)
    {
        // The two pigments' absorption (d'Eon and others, 2011), and more of it the darker, not evenly: twice the slider is
        // more than twice the pigment (as Chiang and others' controls, 2016).
        const float amount = -log(max(1.0 - Melanin * 0.98, 0.0001)) * own;
        const float3 absorbs = lerp(float3(0.419, 0.697, 1.37), float3(0.187, 0.4, 1.05), Redness) * amount;
        // As the colour a mass of it looks, which the shading model turns back into this absorption.
        const float r = RoundRoughness;
        const float fit = 5.969 - 0.215 * r + 2.532 * r * r - 10.73 * r * r * r + 5.574 * r * r * r * r + 0.245 * r * r * r * r * r;
        o.baseColor = exp(-sqrt(absorbs) * fit);
    }
    else
        o.baseColor = saturate(BaseColor * own);
    o.roughness = Roughness;
    o.hairRoughnessAround = RoundRoughness;
    o.hairTilt = ScaleTilt * 0.01745329;
    o.emission = Emission * EmissionStrength;
}
