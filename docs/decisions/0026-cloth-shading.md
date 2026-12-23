# Decision 0026: the Cloth shading model

Status: **proposed**, 2026-12-22, built on branch `cloth` for the author to judge. He asked for skin, cloth, eyes and hair
(spec 05, "Towards the New Year's video"), and for what needs nothing from him to be built overnight.

## Context

Cloth under Standard looks like painted plastic: a sharp-ish reflection where real fabric has none, and none of the
soft light its fibres catch at the edges. Every renderer that draws people has a model for it.

## Decision

A shading model, `model Cloth`, and a library shader, **Cloth**.

- **The sheen** is the microfacet layer of Estevez and Kulla (2017, Sony Pictures Imageworks; the same distribution is in
  glTF's sheen extension) with Neubelt and Pettineo's visibility term (2013, The Order: 1886). None of it is ours but the fit
  of how much it sends back in all (`shaders/BrdfCloth.h`), which dims the cloth under it so the two never add up to
  more than the light that arrives.
- **In place of the reflection, not beside it**: cotton and wool have no visible one. Silk and satin do, stretched along
  the threads (anisotropic): not here; Standard stands in for them.
- **Light through thin cloth**, as Translucent's, on the same material.
- **No new storage.** A cloth surface is marked in the place where Standard keeps its Clear Coat, and keeps its sheen's
  colour where others keep their reflection's. The G-buffer and the rays' payloads are the size they were, and every other
  surface's light is worked out as before.
- **Sampling**: the sheen is spread over the whole hemisphere, so the diffuse lobe's directions find it. Direct light on it
  comes from the light list as for any surface.
- **For the denoisers** it is specular light, divided by the sheen's own share, on a fully rough surface.

## What it can't do

- Moving with the body, or in the wind, is physics', not this.
- Fuzz that stands off the surface (a wool jumper's outline): that is geometry (hair's job).
- Threads seen from close up are a normal map (**Weave Map**); the light doesn't go round each one.

## Considered

- **Zeltner, Burley and Chiang's sheen** (2022, Disney; "fuzz" in OpenPBR): closer to a real volume of fibres, but reads a
  table; ours is arithmetic alone. Worth trying if velvet's edges look wrong.
- **A sheen on Standard** (spec 03 left it open): every Standard surface would carry the check and the property; a model
  of its own costs the others nothing.
