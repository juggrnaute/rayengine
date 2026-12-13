// RayEngine - decals: the numbers the CPU's grid builder (src/scene/DecalGrid) and the shaders that
// read the grid share (decision 0019, docs/plans/decals.md). Only #defines: read by C++ and HLSL alike.
// Copyright (c) 2026 RayEngine contributors.

#ifndef DECAL_PARAMETERS_H
#define DECAL_PARAMETERS_H

// The grid's cells: cubes this many metres a side, anywhere in the world (found by a hash of the
// cell's whole-number place; no bounds to set up).
#define DECAL_CELL_SIZE 2.0
// A hit looks at this many slots of the table at most for its cell (the builder grows the table
// until every cell is found within them).
#define DECAL_MAX_PROBES 8
// At most this many decals are drawn over one point (the first of its cell's list that hold it).
#define DECAL_MAX_AT_POINT 8
// A decal touching more cells than this is "large": kept in a short list every hit reads, not in
// the cells (a road stripe 200 m long; a handful is fine, hundreds are not).
#define DECAL_MAX_CELLS 64
// At most this many large decals are read at a hit.
#define DECAL_MAX_LARGE 8
// At most this many of a cell's list are looked at by a hit (the first ones).
#define DECAL_MAX_LIST 64
// Where the engine's block (surface/EngineBlock.h) says where the decals start in the properties'
// buffer, in bytes (EngineBlock::decalsAt); and the packed decals' header there, 8 uints: [0] where
// the records start (bytes from the header), [1] the table, [2] the table's mask (slots - 1),
// [3] the indices, [4] how many large decals (the indices' first), [5] 1 with a table, 0 without,
// [6] how many decals, [7] spare.
#define DECALS_AT_OFFSET 156
#define DECAL_HEADER_UINTS 8
// A slot of the table: 3 uints. [0]: the cell's x (low 16 bits) and z (high 16), each a whole number
// plus 32768; [1]: its y plus 32768 (low 16) and how many decals it lists (high 16; 0: an empty
// slot); [2]: where its list starts in the indices.
#define DECAL_SLOT_UINTS 3
// A decal's record: 16 floats. Three rows taking a world point into the box (each axis -0.5 to 0.5
// inside it; the box projects along its +Z), then its material's index, its opacity, the cosine of
// its Angle Fade (a surface turned further than that from facing the decal takes none of it; the
// fade runs over DECAL_ANGLE_SOFT of cosine before it), and one spare.
#define DECAL_RECORD_FLOATS 16
#define DECAL_ANGLE_SOFT 0.15

#endif
