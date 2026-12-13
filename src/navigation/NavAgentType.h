// RayEngine - a size of thing that walks (docs/plans/navigation.md, N1): Project.json's
// "navigationAgents", each with a navigation mesh of its own (navigation/NavMesh). Plain data, read and
// written by project/Project.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <string>
#include <vector>

namespace ray
{
    // A size of thing that walks (Project.json "navigationAgents"; Window > Navigation): each gets a
    // navigation mesh of its own, since a wolf fits where a giant doesn't.
    struct NavAgentType
    {
        std::string name = "Humanoid";
        float radius = 0.3f;        // metres: how close to a wall its middle can come
        float height = 1.8f;        // metres: the headroom it needs
        float stepHeight = 0.3f;    // metres: the highest step (or kerb) it walks up
        float maxSlope = 45.f;      // degrees: the steepest ground it walks on
        // Metres: the deepest water it walks through; 0: any depth (water doesn't stop it: it walks the
        // ground under a Water as any other ground, the default. 2026-11-24: "ground under water
        // should be treated as regular old navigation area", "it would be nice to have an option though").
        float maxWaterDepth = 0.f;
        bool operator==(const NavAgentType&) const = default;
    };

    // A project's types when it lists none: one, Humanoid, the Character component's size.
    inline std::vector<NavAgentType> DefaultNavAgentTypes() { return { NavAgentType{} }; }
}
