# How a path tracer spends its time

RayEngine draws every frame by path tracing: for each pixel it follows rays of light through the
scene, bouncing off and through what they meet, to the sun, the sky and every glowing surface. Most
real-time engines rasterize instead: they draw each object's triangles to the screen, then light
them with tricks (shadow maps, baked lighting, screen-space effects). The two spend their time very
differently, so building a scene that runs well asks different questions. (2026-10-30.)

## An up-front cost per pixel, then good scaling

A rasterizer's fixed cost per frame is tiny; its cost grows with the content: every triangle drawn,
every draw call, every light (each one reshades what it touches), every shadow map. Double the
forest, double the work.

A path tracer pays a large cost up front, per pixel: every pixel sends its rays, then the light
sampling and the denoiser run, whatever the scene
holds. What decides that cost is **what each pixel sees**, not how much the scene contains:

- Sky costs almost nothing: a ray that meets nothing ends at once.
- An expensive material filling the screen costs about what a whole world of it does. One tree's
  leaves up close, or a single quad of water filling the view, can cost as much as a forest or an
  ocean seen at the same coverage: every pixel pays for a see-through, bouncing surface either way.
- Past that, adding more of the same scales well: a forest's thousands of trees mostly add steps to
  each ray's search, not proportionally more work.

So simple scenes are cheaper to rasterize, and rich ones can be cheaper to path trace.

## Nearly free

- **Lights.** The renderer picks a few lights per pixel out of thousands, so a hundred lamps cost
  about what one does. Glowing materials are lights: a lit window, a screen, lava, a lantern's glass
  and a campfire's flames (its Particle Emitter's Lights) all light the scene, with soft shadows.
- **Triangle count.** Rays find triangles through a tree of boxes; doubling the triangles adds a
  step to the search, not double the work.
- **Draw calls.** There are none: every ray goes through one structure holding the whole scene.
  Copies of the same mesh share it.
- **Bounce light and reflections.** They come from the same rays, not from extra passes per effect.

## What costs

- **Layers a ray passes through**: leaves, glass, water, see-through particles. Each layer is
  another hit to work out, for every ray that crosses it. Dense foliage and stacked glass cost the
  most. (That's why sharp particles are drawn over the image instead of traced.)
- **Bounces**: each bounce is another ray per pixel (Edit > Graphics Settings > Bounces).
- **Resolution**: the up-front cost is per pixel, so it grows with the pixels rendered. The
  upscaler's modes (Edit > Graphics Settings > Resolution) render fewer and fill in the rest;
  Resolution Scale makes the whole picture smaller and stretches it to the screen (softer, and the
  biggest saving).
- **Scattered, fine geometry**: rays bouncing through foliage or clutter jump about in memory,
  which costs more than the triangle count suggests.
- **Things that move or bend**: swaying plants and animated characters have their part of the
  search structure redone every frame (Stats: Deform, Skinning, TLAS build).
- **Many different meshes**: each unique mesh takes graphics memory; many copies of one are cheap.
- **Many different surface shaders**: neighbouring rays often hit different things and so run
  different shading code. On DirectX 12 the GPU regroups rays by what they hit before shading them,
  so rays that run the same shader run it together, which is much faster than a mix. The groups
  are by surface shader, not by material: materials that share a shader group together however
  their properties and textures differ. A few surface shaders reused across a scene keep the groups
  large; a different one on every prop splits them. (Within a group, a property that switches a
  large part of the shader on or off splits the work a little; shared textures also stay in the
  GPU's caches.) Reusing materials pays in a rasterizer too, where it saves draw calls.
- **Noise**: not milliseconds, but the price of very small, very bright or fast-changing lights:
  each pixel samples only a few lights a frame, and the denoiser has to settle what changes. A
  steady light (one per emitter) is calmer than many flickering ones.

## Building with it

- Light with the world itself: lamps, signs, windows and fires as emissive materials, placed as
  freely as props.
- Spend detail on silhouettes and close-up geometry without counting triangles.
- Reuse surface shaders where you can: vary the look through materials and their properties
  (colours, textures, values) rather than writing a new shader for each prop.
- Watch see-through layers (foliage, glass, water, particles), what fills the screen up close, and
  what moves.
- The Stats panel's groups (Rendering, Geometry, Sky and Clouds, Fog, Water, Particles) are the
  budget: the frame's time, by what spends it.

## One equation, two ways to solve it

All of lighting comes down to one equation, the rendering equation (Kajiya, 1986). For a point on a
surface, seen from one direction:

```
light leaving = light it gives off
              + the sum, over every direction above the surface, of
                  light arriving from that direction
                  x how much of it this surface sends toward the viewer (the material)
                  x the angle it arrives at
```

"Light arriving from a direction" is itself the light leaving whatever is there, worked out the same
way. That's bounce light, and it's why the equation has no shortcut: every point's light depends on
every other point's.

**What can be split exactly.** The equation is linear: the light is a sum, so it can be worked out
in parts and the parts added. A room lit by two lamps is exactly the room lit by one, plus the room
lit by the other. Direct light (straight from a light) and bounce light (by way of other surfaces)
add up the same way, and so do a material's diffuse and specular reflection. That's why lighting has
the vocabulary it has: diffuse and specular, direct and bounce, reflections, emission. They're the
pieces of this one equation, and they can be worked out separately and summed with no error. Ray
Engine does it too: direct light and bounce light are separate passes (Stats' Direct light and Bounce
light rows), summed before the denoiser.

That linearity is what let rasterizing's inventors attack the equation a piece at a time, each piece
with whatever the hardware of their day could afford: a direct light here, a shadow there, bounce
light baked offline. The results were remarkably good and remarkably cheap, plausible images on
computers far weaker than today's. But some of the pieces they took apart aren't sums.

**What can't.** Inside the sum, each direction's light is a product: the light out there, times
whether anything blocks it, times the material, times the angle. A rasterizing renderer works out
those factors separately, each with its own system: a shadow map for what blocks the sun, ambient
occlusion for how hidden a corner is, a probe or lightmap for the light arriving, a reflection probe
for what the surface mirrors. Then it multiplies the results. But the average of a product isn't the
product of the averages: the difference is how the factors vary together (their covariance), and
it's exactly what the split throws away. That's where the familiar errors come from:

- **A corner darkened that the sun is lighting.** Ambient occlusion knows the corner is hidden from
  most directions, but not that the few directions it's open to are the sun's.
- **Light leaking through a wall.** A probe averages the light arriving at a point in space, without
  knowing which side of the wall a surface is on.
- **A dull spot in a reflection.** A reflection probe is captured from one place, so a surface
  elsewhere reflects what that place saw.

Each system is tuned to hide the others' mistakes, which is why rasterized lighting is layers of
fixes. A cache of lighting (probes, a grid, a texture) has the same limit however it's computed:
somewhere, it stores a factor apart from the others.

**What a path tracer does instead.** It samples the light's journey directly, no tricks. It never
splits the product. Each path picks a direction, finds
what's there, and evaluates the whole product at that one point: the light, what blocks it, the
material and the angle, together. One path is a wild guess, but the average of many is the right
answer, covariance and all. The error that's left is noise, not bias: random, different every frame,
and it shrinks as paths are added, where a split's error stays put however long you look. Removing
that noise is the job of reusing samples and the denoiser, and it's where a path tracer's
own small biases come back in, chosen on purpose: a denoiser blurs a little, trading a sliver of
detail for a steady picture.

This is the reason RayEngine is a path tracer rather than a better lighting cache. In the author's words
(2026-11-22): the people who invented rasterizing's tricks were "basically decomposing this equation
and then attacking pieces of it based on what they could achieve with hardware of their era. And they
got some pretty damn good looking, efficient results out of that. But the co-terms matter. And path
tracing is so elegant because it just... samples the light transport directly, no tricks, no BS." The
two sections below are its consequences: shadows that need no system of their own, and errors that
fade instead of staying.

## Why the engine traces paths instead of storing light

Many renderers store light ahead of time: lightmaps baked into textures, probes placed around a level,
grids or caches of light updated as the game runs. RayEngine stores none (beyond what the denoiser
keeps from last frame) and traces paths every frame. This section is why.

### What storing all the light would mean

The light in a scene is a function of where you are and which way you look: at every point, light
arrives from every direction. That is five numbers (three for position, two for direction), plus time
when anything moves. A cache is that function written down at some resolution: a grid of points, each
holding a few directions' worth of light.

Two facts make that a losing game:

- **Materials can limit its detail; visibility can't.** Materials work in a cache's favour: a rough or
  matte surface blurs the light arriving at it over a wide cone of directions, so the light it sends on
  is smooth and cheap to store. That is why caches get away with coarse grids for soft, diffuse light.
  Visibility works against it: wherever something blocks light, the light steps: a shadow edge, a
  contact shadow under a chair leg, light through a keyhole. A step has unlimited detail, so no grid is
  ever fine enough. A coarse grid smears the steps, which is where light leaking through walls and
  missing contact shadows come from. A fine one costs memory and update time for the whole scene, in
  five dimensions, most of it in places no camera will look.
- **Visibility changes everywhere at once.** Move a door, a character or the sun, and the stored light
  is wrong wherever that change can be seen from, often across the whole level. Updating a cache fast
  enough means updating it coarsely or slowly, which shows up as light that lags behind what moved.

Every storing method works around these with limits: lighting that can't change, objects that can't
move, rules about wall thickness, probes placed by hand. That is the cost the engine avoids.

### What tracing paths does instead

A path tracer never writes the light down. For each pixel it asks one question, what light reaches
this point of the camera, and finds the answer by following random paths from the camera into the
scene, bouncing off surfaces until they find light. It is a search, done fresh every frame, only for
what the camera sees.

- **Cost follows the screen, not the scene.** The work is pixels times paths a pixel, whatever the
  level's size, and a hundred lamps cost about the same as one.
- **Nothing is ever stale.** Each frame's paths see the scene as it is now: a moved door, a new light,
  the sun at a new angle.
- **Its errors are noise, not mistakes.** A path tracer's pixels scatter around the right answer, and
  the average of more paths comes closer to it, for any scene. A cache's errors (leaks, missing shadows,
  lag) are wrong answers that more frames don't fix and a denoiser can't remove. Noise is what denoisers
  are built for ("Light as a signal", next).

### Why random paths and not a finer grid

The light reaching a pixel is an average over every path light can take to it: one bounce, two
bounces, any number. Each bounce adds dimensions, so it's an average over a space of very many
dimensions. A grid's cost grows exponentially with the number of dimensions, so grids are hopeless
here. The error of an average of random samples shrinks with the square root of the number of samples
no matter how many dimensions there are. That is why random sampling (Monte Carlo) is the standard
method for such averages everywhere, from physics to finance, and why it is the general way to solve
the rendering equation for any scene: every material, every light, any number of bounces, with one
method.

### Where stored light still helps

Storing light as the answer is what the engine avoids; storing hints about where to look is different.
The renderer keeps a summary of where the scene's lights are and how bright, which helps each path
choose a light worth sampling; guiding bounce directions the same way would be a hint too. Hints make
each path better while every answer still comes from paths traced this frame, so the errors stay noise.

## Light as a signal: sampling, noise and denoising

Path tracing is sampling. The picture is a signal: the light arriving at each point of the screen. Each
path a pixel traces is one random sample of that signal, and a denoiser is the filter that rebuilds the
signal from too few samples. Seen this way, most of the renderer's choices follow from a few facts.

### What the signal is like

- **Smooth in most places, broken by steps.** Rough surfaces and large lights blur light, so a lit wall
  or the inside of a soft shadow changes slowly. Anything that blocks light cuts a sharp step into it: a
  shadow edge, a contact shadow, a silhouette. Where the steps are isn't known until rays find them.
- **Its detail changes from place to place.** The same frame holds flat areas (almost no detail), soft
  ramps (some) and hard edges (unlimited). So there is no single right amount of blur for a frame: the
  right amount changes at every pixel, and along an edge differs from across it.
- **Pictures in general fall off smoothly with detail.** Photographs and renders have most of their
  energy in broad shapes and less and less in finer detail. Noise that has the same shape (blotches
  rather than speckle) looks like real lighting, and no filter can tell the two apart.

### What the noise is like

- **Zero on average:** each pixel's samples average to the right answer; one frame's few samples
  scatter around it.
- **Uneven in strength:** a pixel in full shadow from a light has no noise from it; a pixel lit by a
  small, bright light has a lot.
- **Spiky:** most samples are small, and now and then one is enormous (a path through a gap that finds
  a bright light). Those are fireflies. Averaging alone handles them badly: blurring a spike spreads it
  into a blob. They need a separate step that recognises and limits outliers.
- **Best when it is speckle:** noise that is independent from pixel to pixel and frame to frame spreads
  its energy evenly over all detail sizes, most of it in the fine detail where the picture has little,
  so a filter can remove it while keeping the picture. Noise shared between neighbouring pixels or
  frames turns into blotches that look like light.

So the renderer has two jobs before the denoiser: make each sample better (less noise), and keep the
noise that's left as independent speckle. Choosing lights by how much they likely contribute does the
first. Reusing samples between pixels and frames works against the second: neighbours' noise becomes
alike, and averaging over time is something the denoiser already does. That is why the engine reuses
no samples between pixels or frames: measured, reuse of bounce light never paid for its time, and it made slow
blotches.

### Jitter: turning stair steps into noise

Sampling on a fixed grid can't show detail finer than the grid; finer detail shows up as false
patterns instead (stair steps, shimmering, moiré). Moving the sample positions randomly within each
pixel turns those false patterns into noise, which a denoiser can remove. Moving the whole grid by a
different offset within a pixel each frame (the jitter sequence) gives each pixel many sample
positions over time, which is how an enlarged picture recovers detail finer than the resolution it was
made at. The engine uses 16 offsets before the sequence repeats when nothing is enlarged, and more the
more it enlarges (32 at Performance, where the picture is made at half the size each way).

### What a denoiser does

A denoiser decides, at every pixel and every frame, how much to average:

- **In space:** how wide to blur and in which direction (along an edge, not across it), from an estimate
  of how much detail the light has there and how noisy it is. Normals, depth and material (the guide
  images) show where surfaces' edges are; shadow edges appear in none of them and have to be found in
  the noisy light itself.
- **In time:** how much of last frame to keep. The history is one stored image, blended with the new
  frame like a running average, fetched from where each surface was last frame along the motion
  vectors. A long memory means little noise but lag (ghosting); the denoiser shortens it where a surface
  has just come into view or the light is changing.
- **Outliers:** limiting fireflies before averaging, so they don't spread.
- **When enlarging:** also rebuilding the full-size picture from samples taken at jittered positions on
  a coarser grid.

The best possible filter for a given pixel is known in principle: average exactly as much as that
pixel's detail and noise allow. What can't be known exactly from a few noisy samples is how much detail
and noise each pixel has. That estimate is the whole difference between denoisers:

- **Rule-based denoisers** (the engine had one until December 2026) estimate it with
  rules people wrote and tuned: edge tests on the guide images, variance measured in small windows,
  history limits. Rules cover the cases their authors foresaw, so the result is softer where the rules
  are unsure, and fireflies can slip through.
- **DLSS Ray Reconstruction** learns the estimate from a large amount of rendered footage paired with
  near-perfect references (NVIDIA doesn't publish the details). It does the spatial, temporal, outlier
  and enlarging jobs together, and improves as NVIDIA trains new models, with no change to the engine.
  Where it fails, it is in situations its training saw less of; a slow swimming in dim rooms lit only
  by bounce light, when enlarging, is one.

### What follows for a scene

- More samples help, even with the best denoiser: it can only rebuild what the samples contain. In the
  engine's tests Ray Reconstruction's picture stopped getting calmer after about four paths a pixel, so
  beyond that, extra paths buy little.
- Enlarging leaves fewer samples per screen pixel, so more of the picture is the denoiser's estimate;
  Native has the most samples and swims the least.
- Big lights and rough materials make light that is easy to sample and denoise; tiny bright lights,
  contact shadows and dim light that only bounces are the hard cases. A glowing lampshade is easier
  than a small light inside a closed shade for the same reason.

## Shadows: one light, not layers of fixes

A rasterizing renderer builds its shadows in layers. The sun's shadow comes from a shadow map: the
scene drawn from the light's point of view, often split into cascades by distance, softened by
filtering, and tuned with a bias setting to avoid speckles ("acne") on one side and shadows
detaching from objects on the other. Bounce light is worked out separately, often from probes, a
grid or baked textures, then darkened again in corners by ambient occlusion and contact shadows.
Each layer fixes a weakness of the one below, and they don't always agree: light leaking through a
thin wall, a seam where two cascades meet, a corner darkened that the sun is actually lighting
(why, above: each layer works out one factor of the light on its own).

A path tracer has no shadow system. A shadow is simply light that didn't arrive: a ray toward the
sun, the sky or a lamp met something on the way. Sun shadows, sky shadows, soft edges that sharpen
where objects touch, and bounce light all come from the same rays, so they always agree, and there's
nothing to tune.

Its errors are different in kind. Each pixel follows only a few rays a frame, so the raw image is
noisy; the denoiser (RayDenoiser, or an installed denoiser plugin)
turns that noise into a clean picture. What's left is soft and temporary: a little blur in fine
detail, bounce light that takes a moment to settle after something changes, a faint trail behind
fast-moving objects. Hold the camera still and the image settles toward the right answer. A
rasterizer's errors are structural, wrong the same way every frame; a path tracer's are
statistical, and fade with time. Denoisers are an active area of graphics research, with heavy
investment from the makers of graphics cards, and each generation keeps more fine detail and settles
faster after a change.

## Why its errors are easier to live with

This is partly a matter of taste, but there are reasons many people find a path tracer's errors
less bothersome than a rasterizer's:

- **They look like a camera's.** Slight softness in fine detail, a trail behind something moving
  fast, a moment for the light to settle: these resemble film grain, motion blur and a lens's
  limits. Years of photographs and films have taught us to accept them as part of a picture, not as
  mistakes in it.
- **They're wrong in a plausible direction.** A denoised image errs toward a slightly blurred
  version of the right answer. A shadow map errs toward something impossible: light through a solid
  wall, a shadow floating away from the object casting it. Eyes are quick to flag what breaks the
  rules of light, and slow to notice a little softness.
- **The lighting agrees with itself.** Shadows, bounce light and reflections come from the same
  rays, so even when the image is soft, it's consistent. Mismatches between separate lighting
  systems (a dark corner the sun is lighting) break the illusion more than blur does.
- **They show up when the eye is least sensitive.** Most of the errors appear in motion, when we see
  less fine detail anyway, and fade when the camera stops, which is when we look closely.
- **They fade instead of staying.** A structural error stays wrong for as long as you look at it.

## Lowering quality makes the image softer, not different

Getting a rasterized scene to look right means tuning many separate systems, each with its own
settings: shadow cascades and resolution, shadow bias, probe or grid density for bounce light,
reflection methods, ambient occlusion's radius and strength. Turning any of them down for speed
changes how the scene looks: shadows go blocky, light starts leaking, reflections disappear.

A path tracer has few settings, and most of them trade resolution or sampling for frame time.
Turned down, the picture gets a little blurrier or slower to settle, but the lighting stays the
same: the same shadows, the same bounce, the same mood. So there's far less tension between
performance and the look an artist chose: the scene is lit once, for how it should look, and the
quality settings decide how sharply that look is drawn.

Seven settings change the picture, the same in the editor (Edit > Graphics Settings) and in a game's
settings menu (Display and VSync are there too, but don't). **Resolution Scale** and **Resolution**
make the picture softer and save the most time; **Fog Quality** makes the fog coarser; **Texture
Quality** makes textures blurrier to save video memory rather than time. All four leave the lighting
as it is. **Bounces** is the exception: turning it down darkens places lit only by bounced light (at
0 there is none), so it's best decided once for a game rather than used as a speed setting. **Light
Sampling** sits between: it trades noise for speed, but on its lowest steps small lights among many can look
dimmer, so check those scenes before offering them.

## How real-time rendering got here

Most of what a renderer does today is an old idea that became affordable, or a workaround for
something that once cost too much. Knowing which is which explains a lot of the engine's parts, and
when an old rule of thumb no longer holds. (2026-11-10: "knowing the history of rendering is
very useful too".)

- **Rasterizing, 1970s on.** Each triangle is projected to the screen and its pixels filled in. A
  depth buffer (1974) keeps the nearest surface at each pixel; texture mapping (1974) puts pictures
  on surfaces; mipmaps (1983) keep a texture's smaller, pre-blurred copies so far surfaces don't
  shimmer. Graphics cards did this in fixed hardware by the late 1990s, and with programmable
  shaders from about 2001.
- **Faking light.** Rasterizing knows only what faces the camera, so everything about light was a
  separate trick: shadow maps (1978: the scene drawn from the light, to see what it reaches), baked
  lightmaps (bounce light worked out offline and stored in textures, so lights couldn't move), and
  screen-space effects from the late 2000s (ambient occlusion and reflections worked out from what's
  on screen, so they vanish at the screen's edges).
- **Deferred shading, proposed 1988, common in games from the late 2000s.** First record what each
  pixel sees (its colour, normal, depth: the G-buffer), then light each pixel once, rather than
  shading every object once per light. It made hundreds of lights affordable.
- **Anti-aliasing.** Supersampling rendered the frame at several times the resolution and shrank
  it: the best quality, at several times the cost. Multisampling took extra samples only at
  triangles' edges: cheaper, but still costly, and it didn't fit deferred shading. Anisotropic
  filtering read textures along a surface's slant (a far floor's pixel covers a long, thin sliver
  of it): once a costly setting, now nearly free.
- **Temporal methods, 2010s.** The camera is nudged by a fraction of a pixel each frame and the
  frames are blended: the extra samples come from earlier frames, nearly free. Upscalers (from
  2018) went further: render fewer pixels and rebuild the rest from history. The catch, then and
  now: when the history can't be trusted (fast motion, things appearing), ghosting, smearing or noise.
- **Ray and path tracing.** Ray tracing follows rays from the camera into the scene (1980); path
  tracing (1986) follows them on through every bounce, which is how light actually works: shadows,
  reflections, bounce light and soft light from big sources all come out of one method. Films moved
  to it over the 2000s and 2010s, at minutes or hours per frame.
- **Real time, 2018 on.** Graphics cards gained hardware for tracing rays (2018). Two ideas made a
  path tracer fit in a frame's few milliseconds: **reusing samples** between neighbouring pixels and
  frames (ReSTIR, from 2020: a few rays a pixel do the work of hundreds; ReSTIR PT, 2022, for the
  bounce light) and **denoisers trained to see through the noise** (DLSS Ray Reconstruction, 2023:
  denoising, anti-aliasing and upscaling in one step).

What RayEngine keeps from that history, and what it drops:

- **Kept**: the G-buffer (the Stats' Primary rays, G-buffer: traced, not rasterized, then shared
  by the lighting passes and as the denoiser's guides), mipmaps and anisotropic filtering, and temporal
  blending (inside DLSS-RR).
- **Dropped**: shadow maps, baked lighting, screen-space effects and limits on how many lights
  move. Light is worked out from the world itself, every frame.
- **Inherited with it**: temporal blending's weak spot. Something that's clean while the camera is
  still and noisy in motion (the far water was, 2026-11-10) is the history being thrown away, and
  the fix is usually to make each frame on its own less noisy.

## Further reading

- Fabian Giesen, "A trip through the Graphics Pipeline": how a graphics card processes a frame, in
  plain words.
- Akenine-Möller, Haines, Hoffman and others, *Real-Time Rendering*: the reference for game rendering.
- Pharr, Jakob and Humphreys, *Physically Based Rendering*: the standard textbook on path tracing, free
  online at pbr-book.org, including chapters on sampling and reconstruction.
- Kajiya, "The Rendering Equation" (1986): the equation this engine solves, and path tracing as the
  way to solve it.
- Cook, "Stochastic Sampling in Computer Graphics" (1986): why random sample positions turn stair
  steps and shimmer into noise, the idea behind jitter.
- Field, "Relations between the statistics of natural images and the response properties of cortical
  cells" (1987): why pictures are mostly broad shapes, and why blotchy noise looks like real light.
- Durand and others, "A Frequency Analysis of Light Transport" (2005): light as a signal; how materials
  blur it and visibility sharpens it.
- Schied and others, "Spatiotemporal Variance-Guided Filtering" (2017): an influential rule-based
  real-time denoiser.
- Bako and others, "Kernel-Predicting Convolutional Networks for Denoising Monte Carlo Renderings"
  (2017): the move from hand-written denoising rules to learned ones.
