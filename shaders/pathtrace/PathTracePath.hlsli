// RayEngine - the reference path tracer's paths (see PathTraceCommon.hlsli). Included after the
// file defines `TracedSurface TraceSurface(float3 origin, float3 dir, float coneWidth, float
// coneSpread)`: the first surface along a ray, `coneWidth` the ray's footprint at its origin and
// `coneSpread` how fast it widens (RayCone.h).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_PATH_TRACE_PATH_HLSLI
#define RAY_PATH_TRACE_PATH_HLSLI

#include "pathtrace/ReferenceParticles.hlsli"   // (sharp particles, P5d)
#include "pathtrace/ReferenceSkin.hlsli"
#include "pathtrace/ReferenceHair.hlsli"
#include "sky/SkyDetail.hlsli"

// The sun met along `dir`: seen (the drawn disc: Angular Diameter) until the path has scattered; then
// light, over the cone its sampling uses (Shadow Angle), so the two weigh against each other.
float3 SunMet(float3 dir, bool scattered)
{
    return scattered ? SunDiscRadiance(g_Scene.sun, dir) : SunDrawnRadiance(g_Scene.sun, dir);
}

float3 TracePath(float3 origin, float3 dir, inout Rng rng)
{
    s_CloudBudget = c_CloudBudget;
    float3 radiance = 0;
    float3 throughput = 1;
    // The last vertex was in the fog and sampled the lights directly: a light this path now hits
    // by chance was counted there already.
    bool lightsSampled = false;
    // What the last vertex was, for the sun's disc and the Point and Spot lights' spheres when this
    // ray meets them: after a surface, weighed against that surface's light sampling (MisWeight,
    // with the BRDF's chance of this direction, lastBsdfPdf); after the fog, not at all (the fog
    // sampled them, and its phase function is smooth enough to leave them to that); after the
    // camera, glass or a mirror bounce, fully (none can sample them: BrdfMirror.h). The spheres
    // aren't seen by the camera (nor through glass from it): lights are invisible, as in real time.
    static const uint c_FromCamera = 0;
    static const uint c_FromGlass = 1;
    static const uint c_FromSurface = 2;
    static const uint c_FromFog = 3;
    static const uint c_FromMirror = 4;
    static const uint c_FromCloud = 5;   // (volumetric clouds, K4b: the sun sampled at every stop in them)
    uint lastVertex = c_FromCamera;
    float lastBsdfPdf = 0.0;
    float3 lastPosition = 0.0;   // the last surface's, where its light sampling was done
    bool cameraChain = true;   // nothing but glass since the camera
    // Caustics left out (2026-10-15: fireflies kept piling up in the reference with a mirror
    // in the fog): the sun's and the Point and Spot lights' light reflected by a mirror (a smooth
    // metal) onto the fog or a rough surface (the fog lit by the sun's reflection in a mirror, a
    // floor lit by it): neither sampled at the mirror nor met after it. Found only by the rare path
    // that lines up with a tiny, very bright light, they would take hours to settle, and real time
    // doesn't have them. The same through any perfect mirror bounce (roughness below 0.05, paint
    // too: real time meets the sun and those lights in mirrors only along a chain of mirrors from
    // the camera).
    // (Glossy non-metals and clear coats above that keep theirs: faint, 4% reflections.)
    bool scatteredBefore = false;   // a fog or rough-surface vertex so far
    bool viaMirror = false;         // a mirror since it
    const bool sun = SunEnabled(g_Scene.sun);
    // The ray's footprint (ray cones, RayCone.h): its width so far, and how fast it widens: the
    // camera's pixel spread, kept through mirror-smooth surfaces, a wider one after anything else.
    float coneWidth = 0.0;
    float coneSpread = RayConePixelSpread(length(g_Const.cameraUp), g_Const.viewportSize.y);
    // Inside solid glass (or water, ice): the light fades with distance travelled, per colour
    // (Beer-Lambert), at `absorption` per metre, taken from the surface the path went in through.
    bool insideTransparent = false;
    float3 absorption = 0;
    float3 waterScattering = 0;     // and in water, of that the scattered share (R2: random walks)
    // The sun was sampled where the path last scattered in water (SunInWater): its disc met later,
    // through the surface, was counted there (bent by the waves, it would be a caustic: R6).
    bool sunSampledInWater = false;
    // Volumetric clouds (K4b, decision 0016): the path walks through them where it stops in their slab;
    // having just left them, the stretch it left along was tested already (testing it again would give
    // the escape a second chance to stop).
    const bool cloudsVolume = CloudsVolumetric();
    const float2 cloudCentre = g_Const.cameraPosition.xz;
    bool leftCloud = false;
    SkinWalk skinWalk = (SkinWalk)0;   // (under skin: decision 0027)
    uint hairMeetings = 0;             // (strands of hair met: decision 0029)

    for (uint bounce = 0; bounce <= g_Const.maxBounces; bounce++)
    {
        // The surface, worked out by its material's shader (even when the path then scatters in the
        // fog first: in a ray tracing pipeline the hit shader does it on the way back).
        const TracedSurface traced = TraceSurface(origin, dir, coneWidth, coneSpread);
        const bool hitSurface = traced.hit;

        // Under skin (ReferenceSkin.hlsli): a step of its walk, or out through the surface, which then sends
        // the light on evenly every way (below, as a white surface). The whole walk counts as one bounce.
        bool outOfSkin = false;
        if (skinWalk.on)
        {
            const float reach = hitSurface ? traced.t : 1.0e30;
            const float3 ahead = dir;
            const float t = SkinStep(skinWalk, reach, rng, dir);
            if (t < 0.0)
                break;
            outOfSkin = t >= reach && traced.surface.skin;
            if (!outOfSkin)
            {
                // (Only skin lets it out: eyes and teeth inside a head are passed through.)
                origin += ahead * (t >= reach ? t + c_SkinInset : t);
                --bounce;   // (the loop's count put back: at 0 it wraps, and wraps again)
                continue;
            }
            skinWalk.on = false;
            throughput *= skinWalk.carried;
        }

        // The volumetric clouds: does the path stop in them on its way? Then it walks through them,
        // stop by stop (each scattering by the droplets' phase function, the sun sampled at each,
        // its light dimmed by the cloud on the way out), until it leaves their slab, down into the
        // scene or up to the sky, which the next turn of this loop traces. The walk's hundreds of
        // stops count as one bounce: a thick cloud's whiteness is many scatterings, not a few.
        if (cloudsVolume && !insideTransparent && !leftCloud && !outOfSkin)
        {
            float t = CloudCollision(origin, dir, hitSurface ? traced.t : CLOUD_REACH, cloudCentre, coneWidth, coneSpread, rng);
            if (t < -1.5)
                break;   // (the pixel's cloud budget spent: the path ends)
            if (t >= 0.0)
            {
                float3 position = origin + dir * t;
                coneWidth += t * coneSpread;
                coneSpread = RAY_CONE_BOUNCE_SPREAD;
                bool left = false;
                for (uint stop = 0; stop < c_CloudStops; ++stop)
                {
                    throughput *= CLOUD_ALBEDO;
                    if (sun)
                        radiance += throughput * CloudSunAt(position, dir, rng);
                    // A direction drawn from the droplets' phase function exactly (the path's weight unchanged).
                    const float cosTheta = CloudPhaseCosine(rng);
                    dir = CloudDirectionAround(dir, cosTheta, NextFloat(rng));
                    origin = position;
                    {
                        // (Russian roulette: the walk ends by chance, the rest weighted up. Inside a
                        // cloud the weight only loses the droplets' tenth of a percent a stop, so this
                        // ends the walk about that often, as the droplets absorb it, and keeps its weight.)
                        const float keep = min(max(throughput.r, max(throughput.g, throughput.b)), 1.0);
                        if (NextFloat(rng) >= keep)
                            break;
                        throughput /= keep;
                    }
                    t = CloudCollision(origin, dir, CLOUD_REACH, cloudCentre, coneWidth, coneSpread, rng);
                    if (t < -1.5)
                        break;   // (the budget spent: ends in the cloud)
                    if (t < 0.0)
                    {
                        left = true;
                        break;
                    }
                    position = origin + dir * t;
                    coneWidth += t * coneSpread;
                }
                if (!left)
                    break;   // (ended in the cloud)
                lastVertex = c_FromCloud;
                lightsSampled = false;
                cameraChain = false;
                scatteredBefore = true;
                viaMirror = false;
                sunSampledInWater = false;
                leftCloud = true;
                continue;
            }
        }
        leftCloud = false;

        // Does the path scatter in the fog before it gets there? (The sky counts as 10 km away,
        // as in the real-time composite.)
        float fogT = -1.0;
        float3 fogColor = g_Scene.fog.albedo;
        bool fogGlows = false;   // (a Shader of the Fog's own can give it light)
        if (g_Scene.fog.enabled != 0 && !insideTransparent && !outOfSkin)   // (no fog inside glass)
        {
            const float reach = hitSurface ? traced.t : 1.0e4;
            const float tau = -log(1.0 - NextFloat(rng));
            fogT = ReferenceFogScatter(origin, dir, reach, tau, rng, fogColor, fogGlows);
        }
        // Smoke (P5d, ReferenceSmoke.hlsli): does the path stop in it before the fog or the surface?
        float3 smokeColour = 0.0;
        const float smokeT = insideTransparent || outOfSkin ? -1.0
            : MediumCollision(origin, dir, fogT >= 0.0 ? fogT : (hitSurface ? traced.t : 1.0e30), rng, smokeColour);
        if (g_Scene.volumeCount != 0u && !insideTransparent && !outOfSkin)   // (the Volumes' own light, up to there)
            radiance += throughput * VolumesGlow(origin, dir, smokeT >= 0.0 ? smokeT : (fogT >= 0.0 ? fogT : (hitSurface ? traced.t : 1.0e30)), rng);
        // Sharp particles on the way (P5d, ReferenceParticlesAlong): seen from the camera, and the
        // reflected ones in mirrors and through glass and water, until the path first scatters. Their
        // glow is added, what's behind dimmed by them; or the path scatters off a lit one.
        ParticleScatter atParticle = (ParticleScatter)0;
        if (!scatteredBefore && !insideTransparent && !outOfSkin)
        {
            const float reach = smokeT >= 0.0 ? smokeT : (fogT >= 0.0 ? fogT : (hitSurface ? traced.t : 1.0e30));
            atParticle = ReferenceParticlesAlong(origin, dir, reach, bounce == 0, throughput, radiance, rng);
        }
        // (In the smoke, nearer than any particle: scattered there, as off a lit particle, by the
        // smoke's colour and phase function.)
        if (!atParticle.scattered && smokeT >= 0.0)
        {
            throughput *= smokeColour;
            atParticle.scattered = true;
            atParticle.t = smokeT;
            atParticle.forward = FOG_SMOKE_ANISOTROPY;
        }
        // The fog's own light (its Shader's), up to where the path stops. (Off a lit particle or in the
        // smoke, the throughput already has its colour: the glow in front of it is tinted a little.)
        if (fogGlows)
            radiance += throughput * ReferenceFogGlow(origin, dir, atParticle.scattered ? atParticle.t : (fogT >= 0.0 ? fogT : (hitSurface ? traced.t : 1.0e4)), rng);
        // Point and Spot lights' spheres on the way (LocalLightsMet), up to where the path scatters in
        // the fog (or off a particle), or else to the surface.
        if (g_Scene.localLightCount > 0 && !cameraChain && lastVertex != c_FromFog && !viaMirror && !outOfSkin)
        {
            const float reach = atParticle.scattered ? atParticle.t : (fogT >= 0.0 ? fogT : (hitSurface ? traced.t : 1.0e30));   // (or in the smoke)
            radiance += throughput * LocalLightsMet(origin, dir, reach, lastPosition, lastVertex == c_FromSurface, lastBsdfPdf,
                insideTransparent ? absorption : 0.0);
        }
        if (atParticle.scattered)
        {
            // Off a lit particle or in the smoke (its colour already in the throughput): the lights and
            // the sun sampled there as in the fog, then on along its phase function.
            const float3 position = origin + dir * atParticle.t;
            coneWidth += atParticle.t * coneSpread;
            coneSpread = RAY_CONE_BOUNCE_SPREAD;
            lightsSampled = g_Const.lightCount > 0;
            if (lightsSampled)
                radiance += throughput * DirectLightScattered(position, dir, atParticle.forward, rng);
            if (sun)
                radiance += throughput * SunAtParticle(position, dir, atParticle.forward, rng);
            lastVertex = c_FromFog;   // (its lights sampled: as after the fog)
            cameraChain = false;
            scatteredBefore = true;
            viaMirror = false;
            sunSampledInWater = false;
            origin = position;
            dir = SamplePhaseOf(dir, atParticle.forward, rng);
            if (!RussianRoulette(bounce, throughput, rng))
                break;
            continue;
        }
        if (fogT >= 0.0)
        {
            const float t = fogT;
            {
                const float3 position = origin + dir * t;
                coneWidth += t * coneSpread;
                coneSpread = RAY_CONE_BOUNCE_SPREAD;
                throughput *= fogColor;   // what scatters rather than being absorbed
                lightsSampled = g_Const.lightCount > 0;
                if (lightsSampled)
                    radiance += throughput * FogDirectLight(position, dir, rng);
                lastVertex = c_FromFog;
                cameraChain = false;
                scatteredBefore = true;
                viaMirror = false;
                if (sun)
                    radiance += throughput * SunInFog(position, dir, rng);
                origin = position;
                dir = SamplePhase(dir, rng);
                if (!RussianRoulette(bounce, throughput, rng))
                    break;
                continue;
            }
        }

        // In water (R2): does the path scatter before it gets there? A distance drawn by one colour's
        // extinction, picked evenly; weighed by all three's (the chance over the colours), so each
        // colour fades and scatters as its own.
        bool fadedInWater = false;
        if (insideTransparent && any(waterScattering > 0.0) && !outOfSkin)
        {
            const float reach = hitSurface ? traced.t : 1.0e30;
            const float pick = NextFloat(rng);
            const float sigma = pick < 1.0 / 3.0 ? absorption.r : (pick < 2.0 / 3.0 ? absorption.g : absorption.b);
            const float t = sigma > 0.0 ? -log(1.0 - NextFloat(rng)) / sigma : 1.0e30;
            if (t < reach)
            {
                const float3 kept = exp(-absorption * t);
                const float chance = dot(absorption * kept, 1.0 / 3.0);
                throughput *= chance > 0.0 ? waterScattering * absorption * kept / chance : 0.0;
                const float3 position = origin + dir * t;
                coneWidth += t * coneSpread;
                coneSpread = RAY_CONE_BOUNCE_SPREAD;
                if (sun)
                    radiance += throughput * SunInWater(position, dir, rng);
                sunSampledInWater = sun;
                lastVertex = c_FromGlass;   // (the other lights weren't sampled: met by chance, they count in full)
                cameraChain = false;
                scatteredBefore = true;
                viaMirror = false;
                origin = position;
                dir = SampleWaterDirection(dir, rng);
                if (!RussianRoulette(bounce, throughput, rng))
                    break;
                continue;
            }
            // (Nothing hit: through the endless water only colours it doesn't fade at all.)
            const float3 kept = hitSurface ? exp(-absorption * reach) : float3(absorption <= 0.0);
            const float chance = dot(kept, 1.0 / 3.0);
            throughput *= chance > 0.0 ? kept / chance : 0.0;
            fadedInWater = true;
        }

        if (!hitSurface)
        {
            // Out of solid glass or water that never ends (an Ocean with no floor): everything the
            // colour doesn't let through is absorbed over the endless distance (as GBufferInitial).
            if (insideTransparent)
                throughput *= step(absorption, 0.0);
            // The clouds (K4a): seen from the camera (through mirrors and glass), sharp, in front of the
            // sky without them, as the real-time passes draw them; after anything else, the map's.
            float sunThroughClouds = 1.0;
            if (cameraChain && CloudsOn() && !cloudsVolume)
            {
                const CloudsSeen clouds = CloudsAlong(origin, dir, coneSpread, g_Scene.sun.direction, g_Scene.sun.irradiance);
                const float3 clearSky = ClearSkyRadiance(dir);
                // (The Sky shader's detail, its stars, behind the clouds: seen, never lighting.)
                radiance += throughput * ((clearSky + SkyDetailRadiance(dir, clearSky, coneSpread, g_Scene.sun.direction, g_Scene.sun.irradiance)) * clouds.clear + clouds.light);
                sunThroughClouds = clouds.clear;
            }
            else
            {
                // (Volumetric clouds: the sky without them; the walk above decided the path got through.
                // A high flat layer, the Clouds shader's Cirrus, in front of that sky, as the real-time
                // panorama has it.)
                if (cloudsVolume)
                {
                    const float2 level = length(dir.xz) > 1e-4 ? normalize(dir.xz) : float2(1.0, 0.0);
                    const float3 skyLight = 0.5 * (ClearSkyRadiance(float3(0.0, 1.0, 0.0)) + ClearSkyRadiance(float3(level.x, 0.02, level.y)));
                    const CloudsSeen high = CloudHighAlong(LoadCloudLayer(), origin, dir, coneSpread, g_Scene.sun.direction, g_Scene.sun.irradiance, skyLight);
                    const float3 clearSky = ClearSkyRadiance(dir);
                    const float3 detail = cameraChain ? SkyDetailRadiance(dir, clearSky, coneSpread, g_Scene.sun.direction, g_Scene.sun.irradiance) : 0.0;
                    radiance += throughput * ((clearSky + detail) * high.clear + high.light);
                    sunThroughClouds = high.clear;
                }
                else
                {
                    const float3 sky = SkyRadiance(dir);
                    radiance += throughput * (sky + (cameraChain ? SkyDetailRadiance(dir, sky, coneSpread, g_Scene.sun.direction, g_Scene.sun.irradiance) : 0.0));
                }
                // (Seen, the drawn disc: from the camera through glass and mirrors only; after a scatter,
                // the shadows' cone, as the sun's sampling has it: Shadow Angle.)
                if (sun && !cloudsVolume && any(SunMet(dir, scatteredBefore) > 0.0))
                    sunThroughClouds = CloudSunTransmittance(origin, dir);   // (as the sun's sampling has it: SunArriving)
            }
            // The sun's disc: weighed against the last surface's sun sampling; not after the fog.
            if (sun && lastVertex != c_FromFog && lastVertex != c_FromCloud && !viaMirror && !sunSampledInWater)
            {
                const float sunWeight = lastVertex == c_FromSurface ? MisWeight(lastBsdfPdf, 1.0 / g_Scene.sun.solidAngle) : 1.0;
                radiance += throughput * SunMet(dir, scatteredBefore) * sunWeight * sunThroughClouds;
            }
            break;
        }

        coneWidth += traced.t * coneSpread;
        if (insideTransparent && !fadedInWater && !outOfSkin)
            throughput *= exp(-absorption * traced.t);
        SurfaceHit hit = traced.surface;
        // Foam on water (W2, surface/Cover.h): covered in that share of paths, as the real-time
        // G-buffer covers it in that share of frames; the cover is then an opaque rough surface.
        // (Asked only of surfaces with a cover: the random numbers of every other path are as before.)
        if (SurfaceHasCover(hit) && NextFloat(rng) < SurfaceCoverAt(hit))
            MakeCoverSurface(hit);
        if (hit.material.roughness > 0.1)
            coneSpread = RAY_CONE_BOUNCE_SPREAD;   // (mirror-smooth: reflections stay as sharp as the camera sees)

        // Hair (ReferenceHair.hlsli): scattered as a strand scatters it, and on to the next.
        if (hit.hair && !outOfSkin)
        {
            if (!lightsSampled)
                radiance += throughput * hit.material.emissiveColor;
            lightsSampled = false;
            const HairHit strand = MeetStrand(hit, dir, rng);
            if (sun)
                radiance += throughput * SunAtHair(strand, rng);
            if (g_Scene.localLightCount > 0)
                radiance += throughput * LocalLightsAtHair(strand, rng);
            const float4 u4 = float4(NextFloat(rng), NextFloat(rng), NextFloat(rng), NextFloat(rng));
            const float3 to = HairDraw(strand.strand, strand.meeting, u4);
            float chance;
            const float3 light = HairScattered(strand.strand, strand.meeting, to, chance);
            if (!(chance > 0.0) || ++hairMeetings > c_HairMeetings)
                break;
            throughput *= light / chance;
            if (hairMeetings > 6u)   // (ended by chance once little is left, the rest weighted up)
            {
                const float keep = min(2.0 * max(throughput.r, max(throughput.g, throughput.b)), 0.98);
                if (NextFloat(rng) >= keep)
                    break;
                throughput /= keep;
            }
            lastVertex = c_FromSurface;
            lastBsdfPdf = chance;
            lastPosition = strand.middle;
            scatteredBefore = true;
            viaMirror = false;
            cameraChain = false;
            sunSampledInWater = false;
            coneSpread = RAY_CONE_BOUNCE_SPREAD;
            dir = normalize(HairToWorld(strand, to));
            origin = HairLeave(strand, dir);
            --bounce;   // (not counted as a bounce: hair is as fair as it is with as many as it takes)
            continue;
        }

        // Skin: its shine as any surface's, or in under it, by chance (what goes in is what the shine leaves, as
        // Standard's diffuse light has it). And out of it: a plain white surface, met from inside.
        if (outOfSkin)
        {
            hit.geometryNormal = -hit.geometryNormal;
            hit.smoothNormal = -hit.smoothNormal;
            hit.shadingNormal = -hit.shadingNormal;
            hit.lift = 0.0;   // (worked out for the other side)
            hit.material.diffuseAlbedo = 1.0;
            hit.material.specularF0 = 0.0;
            hit.material.roughness = 1.0;
            hit.material.emissiveColor = 0.0;
        }
        else if (hit.skin && hit.frontFace && any(hit.transmission > SKIN_MIN_DISTANCE))
        {
            if (!lightsSampled)
                radiance += throughput * hit.material.emissiveColor;
            lightsSampled = false;
            hit.material.emissiveColor = 0.0;
            const float shine = Luminance(hit.material.specularF0);
            const float shines = clamp(2.0 * shine / max(shine + Luminance(hit.material.diffuseAlbedo), 1e-6), 0.2, 0.8);
            if (NextFloat(rng) >= shines)
            {
                throughput *= (1.0 - hit.material.specularF0) / (1.0 - shines);
                skinWalk = SkinEnter(hit, rng, origin, dir);
                cameraChain = false;
                scatteredBefore = true;
                viaMirror = false;
                --bounce;   // (coming out is the bounce)
                continue;
            }
            throughput /= shines;
            hit.material.diffuseAlbedo = 0.0;
        }

        if (!lightsSampled)
            radiance += throughput * hit.material.emissiveColor;
        lightsSampled = false;

        float3 u;
        u.x = NextFloat(rng);
        u.y = NextFloat(rng);
        u.z = NextFloat(rng);
        float3 next;

        if (hit.transparent)
        {
            // Glass: reflect or go through (bent, unless thin), tinted on the way.
            TransparentBsdf glass;
            glass.normal = hit.shadingNormal;
            glass.geoNormal = hit.geometryNormal;
            glass.viewDir = -dir;
            glass.roughness = TransparentRoughness(hit.material.roughness);
            glass.thin = hit.thin;
            glass.eta = hit.thin || hit.frontFace ? hit.ior : 1.0 / hit.ior;
            float weight;
            bool transmitted;
            if (!TransparentSample(glass, u, next, weight, transmitted))
                break;
            lastVertex = c_FromGlass;   // (glass can't sample lights: this path counts them if it meets them)
            throughput *= weight;
            if (transmitted)
            {
                if (hit.thin)
                    throughput *= hit.transmission;
                else if (hit.frontFace)
                {
                    insideTransparent = true;
                    absorption = TransparentAbsorption(hit.transmission, hit.transmissionDistance);
                    waterScattering = hit.scattering;
                }
                else
                {
                    insideTransparent = false;
                    absorption = 0;
                    waterScattering = 0;
                }
            }
            if (!RussianRoulette(bounce, throughput, rng))
                break;
            origin = hit.position + BrdfRayNormal(hit.geometryNormal, next) * 1e-3;
            dir = next;
            continue;
        }

        // Next direction from the surface's BRDF (diffuse or glossy lobe), weighted by
        // BRDF x cosine / pdf.
        BrdfSurface surface;
        surface.normal = hit.shadingNormal;
        surface.geoNormal = hit.smoothNormal;   // (the surface light treats as real: SceneAccess.hlsli)
        surface.viewDir = outOfSkin ? hit.shadingNormal : -dir;   // (evenly every way: seen from anywhere outside)
        surface.diffuseAlbedo = hit.material.diffuseAlbedo;
        surface.diffuseTransmission = hit.diffuseTransmission;
        surface.specularF0 = hit.material.specularF0;
        surface.roughness = BrdfRoughness(hit.material.roughness);
        surface.coat = hit.coat;
        surface.coatRoughness = BrdfRoughness(hit.coatRoughness);
        // (The camera's surface, through glass too: more samples to its reflection, as real time.)
        surface.reflectFloor = cameraChain
            ? BrdfPrimaryReflectFloorFor(surface.roughness, surface.coat, surface.coatRoughness)
            : 0.0;

        const bool mirror = hit.material.roughness <= 0.1 && Luminance(hit.material.specularF0) > 0.5;
        const bool caustic = mirror && scatteredBefore;   // (left out: above)
        // The sun, sampled directly (SunAtSurface); not at the last vertex, which emissive
        // triangles and the path tracer don't light either (it would be one bounce more than theirs).
        if (sun && bounce < g_Const.maxBounces && !caustic)
            radiance += throughput * SunAtSurface(hit.position, hit.lift, surface, rng);
        // Point and Spot lights, the same way (LocalLightsAtSurface).
        if (g_Scene.localLightCount > 0 && bounce < g_Const.maxBounces && !caustic)
            radiance += throughput * LocalLightsAtSurface(hit.position, hit.lift, surface, rng);

        BrdfSampleResult sampled;
        if (!BrdfSampleFull(surface, u, sampled))
            break;
        next = sampled.dir;
        throughput *= sampled.weight;
        lastVertex = sampled.mirror ? c_FromMirror : c_FromSurface;
        lastBsdfPdf = sampled.pdf;
        if (sampled.mirror)
            viaMirror = viaMirror || scatteredBefore;   // (a caustic from here on: above)
        else if (mirror)
            viaMirror = caustic;
        else
        {
            scatteredBefore = true;
            viaMirror = false;
        }
        sunSampledInWater = false;   // (this surface sampled the sun for itself)
        lastPosition = hit.position;
        cameraChain = false;
        if (!RussianRoulette(bounce, throughput, rng))
            break;

        origin = LeaveSurface(hit.position, hit.smoothNormal, hit.lift, next);   // (through a translucent surface: from behind)
        dir = next;
    }

    return radiance;
}

// One sample for a pixel, added to its running mean. `thread`: which block of g_Const.step x step
// pixels; this frame's turn picks the pixel in it (pathtrace/ReferenceSteps.h).
void ShadePixel(uint2 thread)
{
    const uint step = max(g_Const.step, 1u);
    const uint2 pixel = thread * step + ReferenceStepCell(g_Const.turn, step);
    if (any(pixel >= uint2(g_Const.viewportSize)))
        return;
    Rng rng = InitRng(pixel, g_Const.frameIndex);

    float2 jitter = g_Const.jitter != 0 ? float2(NextFloat(rng), NextFloat(rng)) : 0.5;
    float2 uv = (float2(pixel) + jitter) / g_Const.viewportSize;
    float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    float3 dir = normalize(g_Const.cameraForward + ndc.x * g_Const.cameraRight + ndc.y * g_Const.cameraUp);

    float3 sample = TracePath(g_Const.cameraPosition, dir, rng);
    if (any(isnan(sample)) || any(isinf(sample)))
        sample = 0;

    // Each pixel counts its own samples, in its alpha: 1 + the samples (0: cleared, nothing yet; 1:
    // standing in for a neighbour, no sample of its own). So the pacing can change how many pixels a
    // frame traces without starting the picture over. (The post pass takes alpha 1 or more as a
    // picture's pixel.)
    const float4 previous = u_Accumulation[pixel];
    const float samples = max(previous.a - 1.0, 0.0);
    const float3 mean = samples > 0.0 ? previous.rgb + (sample - previous.rgb) / (samples + 1.0) : sample;
    u_Accumulation[pixel] = float4(mean, samples + 2.0);   // (the post pass makes it the picture: render/PostPass.h)
    // Its block's cells without a sample of their own yet: this one stands in for them.
    if (step > 1)
    {
        const uint2 corner = thread * step;
        for (uint y = 0; y < step; ++y)
            for (uint x = 0; x < step; ++x)
            {
                const uint2 cell = corner + uint2(x, y);
                if (all(cell < uint2(g_Const.viewportSize)) && any(cell != pixel) && u_Accumulation[cell].a < 1.5)
                    u_Accumulation[cell] = float4(mean, 1.0);
            }
    }
}

#endif // RAY_PATH_TRACE_PATH_HLSLI
