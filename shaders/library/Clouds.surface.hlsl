// RayEngine - the Clouds shader (lights and sky K4b, decision 0016; cloud types K4b-4): volumetric clouds
// from the engine's baked noise (CloudShapeNoise, CloudDetailNoise), as five layers, each a cloud
// type to start from (Cumulus, Stratocumulus, Stratus, Cirrus, Wisps) with the same controls (the author,
// 2026-10-24: "layer 1 is initially set to be cumulus, layer 2 stratus, etc ... and each layer has an
// opacity so you can blend them"): each layer's Enabled switch and Density), and presets that set
// them all. No settings over the layers that only scale theirs (2026-10-24: Size and Density
// were; each layer's own now, Cloud Size in kilometres). Clouds fill the cloud zone between
// the Clouds component's Altitude and Altitude + Thickness; Cirrus is a thin flat layer high above it
// (CloudInput.height -2 and -3). The shader says how dense the cloud is at each point; the engine
// sends the light through it. Copy to Assets to make your own.
// Part of the engine's read-only library (decision 0004).
// Copyright (c) 2026 RayEngine contributors.
//
// [Shader] name "Clouds" id "a039c286b0e847c7824b5b5a15193282" model Clouds animated volumetric covermap
// [Property] float EdgeSharpness = 1 range(0, 1) "Edge Sharpness" "Soft, foggy edges (0) to crisp ones (1), for every layer: how fast a cloud thickens from its edge inwards."
// [Property] float WindSpeed = 8 range(0, 100) "Wind Speed" "How fast the clouds drift, metres a second; at 0 they are still, and cost almost nothing once drawn." motion
// [Property] float WindDirection = 60 range(0, 360) "Wind Direction" "Which way the clouds drift: degrees from the world's x axis towards its z."
// [Property] color Color = (1, 1, 1) "Color" "Tints all the clouds (white: as the light makes them)."
// [Section] "Layer 1: Cumulus" switch CumulusEnabled
// [Property] toggle CumulusEnabled = true "Enabled" "Turns this layer on or off (off: it costs nothing), keeping its settings."
// [Property] float CumulusDensity = 1 range(0, 50) "Density" "How thick this layer's clouds are: 1 soft and see-through, higher thicker and more solid, with darker undersides. Blend layers by giving each its own."
// [Property] float CumulusAmount = 0.3 range(0, 1) "Amount" "How many clouds: 0 none, 0.5 one in every place there is room for one, 1 grown together into a deck. The share of the sky they cover follows from this and their size."
// [Property] float CumulusSize = 4 range(0.2, 15) "Cloud Size" "How wide a typical cloud is, in kilometres. Bigger clouds also cover more of the sky: lower Amount for fewer of them."
// [Property] float CumulusSizeVariety = 0.6 range(0, 1) "Size Variety" "All about the same size (0) to a few big clouds among many small ones (1)."
// [Property] float CumulusHeight = 0.4 range(0, 1) "Height" "How tall each cloud is for its width: flat sheets (0) to towers taller than they are wide (1). All rise from one flat, level base."
// [Property] float CumulusDetail = 0.5 range(0, 1) "Detail" "Big soft shapes (0) against small lumps (1): high is busy, each cloud made of many smaller ones, with lumpy edges."
// [Property] float CumulusPuffiness = 0.9 range(0, 1) "Puffiness" "Smooth rounded tops (0) to billowing cauliflower heads (1)."
// [Property] float CumulusWispiness = 0.2 range(0, 1) "Wispiness" "Clean edges (0) to ragged, torn wisps (1)."
// [Property] float CumulusClumping = 0.5 range(0, 1) "Clumping" "How the clouds are spread: 0 evenly, in rows, 0.5 at random, 1 gathered in groups with wide clear sky between."
// [Property] float CumulusStretch = 0 range(0, 1) "Stretch" "Round (0) to drawn out along the wind (1): rolls and streaks."
// [Property] float CumulusBottom = 0 range(0, 1) "Bottom" "Where this layer's flat cloud bases sit: 0 the bottom of the cloud zone (the Clouds' Altitude), 1 its top (Altitude plus Thickness)."
// [Property] float CumulusTop = 0.8 range(0, 1) "Top" "The highest this layer's clouds may reach, from 0 the zone's bottom to 1 its top: a cloud's own height (Height, and its size) is cut off here."
// [Section] "Layer 2: Stratocumulus" closed switch StratocumulusEnabled
// [Property] toggle StratocumulusEnabled = false "Enabled" "Turns this layer on or off (off: it costs nothing), keeping its settings."
// [Property] float StratocumulusDensity = 1 range(0, 50) "Density" "How thick this layer's clouds are: 1 soft and see-through, higher thicker and more solid, with darker undersides. Blend layers by giving each its own."
// [Property] float StratocumulusAmount = 0.8 range(0, 1) "Amount" "How many clouds: 0 none, 0.5 one in every place there is room for one, 1 grown together into a deck. The share of the sky they cover follows from this and their size."
// [Property] float StratocumulusSize = 1.2 range(0.2, 15) "Cloud Size" "How wide a typical cloud is, in kilometres. Bigger clouds also cover more of the sky: lower Amount for fewer of them."
// [Property] float StratocumulusSizeVariety = 0.3 range(0, 1) "Size Variety" "All about the same size (0) to a few big clouds among many small ones (1)."
// [Property] float StratocumulusHeight = 0.15 range(0, 1) "Height" "How tall each cloud is for its width: flat sheets (0) to towers taller than they are wide (1). All rise from one flat, level base."
// [Property] float StratocumulusDetail = 0.4 range(0, 1) "Detail" "Big soft shapes (0) against small lumps (1): high is busy, each cloud made of many smaller ones, with lumpy edges."
// [Property] float StratocumulusPuffiness = 0.5 range(0, 1) "Puffiness" "Smooth rounded tops (0) to billowing cauliflower heads (1)."
// [Property] float StratocumulusWispiness = 0.2 range(0, 1) "Wispiness" "Clean edges (0) to ragged, torn wisps (1)."
// [Property] float StratocumulusClumping = 0.05 range(0, 1) "Clumping" "How the clouds are spread: 0 evenly, in rows, 0.5 at random, 1 gathered in groups with wide clear sky between."
// [Property] float StratocumulusStretch = 0.2 range(0, 1) "Stretch" "Round (0) to drawn out along the wind (1): rolls and streaks."
// [Property] float StratocumulusBottom = 0 range(0, 1) "Bottom" "Where this layer's flat cloud bases sit: 0 the bottom of the cloud zone (the Clouds' Altitude), 1 its top (Altitude plus Thickness)."
// [Property] float StratocumulusTop = 0.3 range(0, 1) "Top" "The highest this layer's clouds may reach, from 0 the zone's bottom to 1 its top: a cloud's own height (Height, and its size) is cut off here."
// [Section] "Layer 3: Stratus" closed switch StratusEnabled
// [Property] toggle StratusEnabled = false "Enabled" "Turns this layer on or off (off: it costs nothing), keeping its settings."
// [Property] float StratusDensity = 1 range(0, 50) "Density" "How thick this layer's clouds are: 1 soft and see-through, higher thicker and more solid, with darker undersides. Blend layers by giving each its own."
// [Property] float StratusAmount = 1 range(0, 1) "Amount" "How many clouds: 0 none, 0.5 one in every place there is room for one, 1 grown together into a deck. The share of the sky they cover follows from this and their size."
// [Property] float StratusSize = 4.5 range(0.2, 15) "Cloud Size" "How wide a typical cloud is, in kilometres. Bigger clouds also cover more of the sky: lower Amount for fewer of them."
// [Property] float StratusDetail = 0.2 range(0, 1) "Detail" "Big soft shapes (0) against small lumps (1): high is busy, each cloud made of many smaller ones, with lumpy edges."
// [Property] float StratusPuffiness = 0.1 range(0, 1) "Puffiness" "Smooth rounded tops (0) to billowing cauliflower heads (1)."
// [Property] float StratusWispiness = 0.3 range(0, 1) "Wispiness" "Clean edges (0) to ragged, torn wisps (1)."
// [Property] float StratusClumping = 0.6 range(0, 1) "Clumping" "How the clouds are spread: 0 evenly, in rows, 0.5 at random, 1 gathered in groups with wide clear sky between."
// [Property] float StratusStretch = 0.4 range(0, 1) "Stretch" "Round (0) to drawn out along the wind (1): rolls and streaks."
// [Property] float StratusBottom = 0 range(0, 1) "Bottom" "Where this layer's flat cloud bases sit: 0 the bottom of the cloud zone (the Clouds' Altitude), 1 its top (Altitude plus Thickness)."
// [Property] float StratusTop = 0.15 range(0, 1) "Top" "The highest this layer's clouds may reach, from 0 the zone's bottom to 1 its top: a cloud's own height (Height, and its size) is cut off here."
// [Section] "Layer 4: Cirrus" closed switch CirrusEnabled
// [Property] toggle CirrusEnabled = false "Enabled" "Turns this layer on or off (off: it costs nothing), keeping its settings."
// [Property] float CirrusDensity = 1 range(0, 4) "Density" "How thick this layer's clouds are: 0 none, 1 typical; higher gives darker undersides and less sky through their thin parts. Blend layers by giving each its own."
// [Property] float CirrusCoverage = 0.45 range(0, 1) "Coverage" "How much of the sky this layer's clouds cover: 0 none, 0.5 about half of it, 1 nearly all."
// [Property] float CirrusSize = 3 range(0.2, 15) "Cloud Size" "How big one cloud is, in kilometres: small for many small clouds, large for a few big masses."
// [Property] float CirrusDetail = 0.6 range(0, 1) "Detail" "Big soft shapes (0) against small lumps (1): high is busy, each cloud made of many smaller ones, with lumpy edges."
// [Property] float CirrusWispiness = 0.8 range(0, 1) "Wispiness" "Clean edges (0) to ragged, torn wisps (1)."
// [Property] float CirrusStretch = 0.85 range(0, 1) "Stretch" "Round (0) to drawn out along the wind (1): rolls and streaks."
// [Property] float CirrusAltitude = 8 range(5, 14) "Altitude" "How high the cirrus is, in kilometres (real cirrus: 6 to 12 km); always above the cloud zone. A thin flat layer: it has no depth."
// [Section] "Layer 5: Wisps" closed switch WispsEnabled
// [Property] toggle WispsEnabled = false "Enabled" "Turns this layer on or off (off: it costs nothing), keeping its settings."
// [Property] float WispsDensity = 0.4 range(0, 50) "Density" "How thick this layer's clouds are: 1 soft and see-through, higher thicker and more solid, with darker undersides. Blend layers by giving each its own."
// [Property] float WispsAmount = 0.3 range(0, 1) "Amount" "How many clouds: 0 none, 0.5 one in every place there is room for one, 1 grown together into a deck. The share of the sky they cover follows from this and their size."
// [Property] float WispsSize = 0.6 range(0.2, 15) "Cloud Size" "How wide a typical cloud is, in kilometres. Bigger clouds also cover more of the sky: lower Amount for fewer of them."
// [Property] float WispsDetail = 0.7 range(0, 1) "Detail" "Big soft shapes (0) against small lumps (1): high is busy, each cloud made of many smaller ones, with lumpy edges."
// [Property] float WispsPuffiness = 0.3 range(0, 1) "Puffiness" "Smooth rounded tops (0) to billowing cauliflower heads (1)."
// [Property] float WispsWispiness = 0.9 range(0, 1) "Wispiness" "Clean edges (0) to ragged, torn wisps (1)."
// [Property] float WispsClumping = 0.3 range(0, 1) "Clumping" "How the clouds are spread: 0 evenly, in rows, 0.5 at random, 1 gathered in groups with wide clear sky between."
// [Property] float WispsStretch = 0.3 range(0, 1) "Stretch" "Round (0) to drawn out along the wind (1): rolls and streaks."
// [Property] float WispsBottom = 0.05 range(0, 1) "Bottom" "Where this layer's flat cloud bases sit: 0 the bottom of the cloud zone (the Clouds' Altitude), 1 its top (Altitude plus Thickness)."
// [Property] float WispsTop = 0.5 range(0, 1) "Top" "The highest this layer's clouds may reach, from 0 the zone's bottom to 1 its top: a cloud's own height (Height, and its size) is cut off here."
// [Preset] "Fair Weather" CumulusEnabled=true StratocumulusEnabled=false StratusEnabled=false CirrusEnabled=true WispsEnabled=true CumulusDensity=1 CumulusAmount=0.3 CumulusSize=4 CumulusSizeVariety=0.6 CumulusHeight=0.4 CumulusDetail=0.5 CumulusPuffiness=0.9 CumulusClumping=0.5 CumulusTop=0.8 CirrusDensity=0.3 CirrusCoverage=0.3 WispsDensity=0.25 WispsAmount=0.2 EdgeSharpness=1
// [Preset] "A Few Big Clouds" CumulusEnabled=true StratocumulusEnabled=false StratusEnabled=false CirrusEnabled=true WispsEnabled=false CumulusDensity=1 CumulusAmount=0.1 CumulusSize=8 CumulusSizeVariety=0.4 CumulusHeight=0.5 CumulusDetail=0.5 CumulusPuffiness=0.9 CumulusClumping=0.5 CumulusTop=1 CirrusDensity=0.3 CirrusCoverage=0.25 EdgeSharpness=1
// [Preset] "Busy Cumulus" CumulusEnabled=true StratocumulusEnabled=false StratusEnabled=false CirrusEnabled=true WispsEnabled=true CumulusDensity=1 CumulusAmount=0.55 CumulusSize=2 CumulusSizeVariety=0.5 CumulusHeight=0.6 CumulusDetail=0.85 CumulusPuffiness=1 CumulusClumping=0.65 CumulusTop=0.6 CirrusDensity=0.2 CirrusCoverage=0.3 WispsDensity=0.3 WispsAmount=0.25 EdgeSharpness=1
// [Preset] "Broken Deck" CumulusEnabled=false StratocumulusEnabled=true StratusEnabled=false CirrusEnabled=false WispsEnabled=true StratocumulusDensity=1 StratocumulusAmount=0.75 StratocumulusSize=1.2 StratocumulusClumping=0.05 WispsDensity=0.2 WispsAmount=0.3 EdgeSharpness=0.8
// [Preset] "Overcast" CumulusEnabled=false StratocumulusEnabled=true StratusEnabled=true CirrusEnabled=false WispsEnabled=true StratusDensity=1.3 StratusAmount=1 StratocumulusDensity=0.8 StratocumulusAmount=0.75 WispsDensity=0.25 WispsAmount=0.3 EdgeSharpness=0.5
// [Preset] "Towering" CumulusEnabled=true StratocumulusEnabled=false StratusEnabled=false CirrusEnabled=true WispsEnabled=true CumulusDensity=1 CumulusAmount=0.25 CumulusSize=6 CumulusSizeVariety=0.7 CumulusHeight=1 CumulusTop=1 CumulusPuffiness=1 CumulusDetail=0.6 CumulusClumping=0.8 CirrusDensity=0.4 CirrusCoverage=0.35 WispsDensity=0.3 WispsAmount=0.2 EdgeSharpness=1
// [Preset] "High Cirrus" CumulusEnabled=true StratocumulusEnabled=false StratusEnabled=false CirrusEnabled=true WispsEnabled=false CirrusDensity=1 CirrusCoverage=0.55 CirrusStretch=0.9 CumulusDensity=1.5 CumulusAmount=0.15 CumulusSize=3
// [Preset] "Clear" CumulusEnabled=false StratocumulusEnabled=false StratusEnabled=false CirrusEnabled=false WispsEnabled=false

#include "surface/CloudLayers.hlsli"

void Clouds(CloudInput input, inout CloudOutput o)
{
    // The layers, from this shader's properties (surface/CloudLayers.hlsli: the same as Clouds Simple's).
    CloudsKind kinds[4];
    kinds[0] = CloudsKindOf(CumulusEnabled, CumulusDensity, CumulusAmount, CumulusSize, CumulusSizeVariety, CumulusHeight, CumulusDetail,
        CumulusPuffiness, CumulusWispiness, CumulusClumping, CumulusStretch, CumulusBottom, CumulusTop, 1.0, 0.0);
    kinds[1] = CloudsKindOf(StratocumulusEnabled, StratocumulusDensity, StratocumulusAmount, StratocumulusSize, StratocumulusSizeVariety,
        StratocumulusHeight, StratocumulusDetail, StratocumulusPuffiness, StratocumulusWispiness, StratocumulusClumping, StratocumulusStretch,
        StratocumulusBottom, StratocumulusTop, 1.0, 17.3);
    kinds[2] = CloudsKindOf(StratusEnabled, StratusDensity, StratusAmount, StratusSize, 0.2, 0.05, StratusDetail, StratusPuffiness,
        StratusWispiness, StratusClumping, StratusStretch, StratusBottom, StratusTop, 1.0, 41.9);
    kinds[3] = CloudsKindOf(WispsEnabled, WispsDensity, WispsAmount, WispsSize, 0.7, 0.3, WispsDetail, WispsPuffiness, WispsWispiness,
        WispsClumping, WispsStretch, WispsBottom, WispsTop, 1.3, 63.1);
    const CloudsKind cirrus = CloudsKindOf(CirrusEnabled, CirrusDensity, CirrusCoverage, CirrusSize, 0.0, 0.0, CirrusDetail, 0.0,
        CirrusWispiness, 0.5, CirrusStretch, 0.0, 1.0, 1.6, 87.7);
    CloudsShared over;
    over.edgeSharpness = EdgeSharpness;
    over.windSpeed = WindSpeed;
    over.windDirection = WindDirection;
    over.cirrusAltitude = CirrusAltitude;
    over.flat = false;
    o.color = Color;
    CloudLayersRun(kinds, cirrus, over, input, o);
}
