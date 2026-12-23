// RayEngine - colliders drawn in the Scene panel (physics PH2): the selected objects' (and their
// parts') as green wireframes, as they collide while playing (the same numbers the physics body is
// made of: physics/ColliderShape), or every one with View > Debug > Show All Colliders.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"

#include "Viewer.h"
#include "physics/ColliderShape.h"
#include "scene/SoundComponents.h"
#include "editor/ColliderSilhouette.h"
#include "play/GameRuntime.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <unordered_set>

using namespace donut::math;

namespace ray
{
    namespace
    {
        constexpr ImU32 kColliderColour = IM_COL32(110, 235, 120, 230);
        constexpr ImU32 kDecalColour = IM_COL32(235, 190, 90, 230);   // (a selected Decal's box and the way it projects)
        constexpr ImU32 kVolumeColour = IM_COL32(200, 160, 245, 240);        // (a selected Volume's box)
        constexpr ImU32 kVolumeFaint = IM_COL32(200, 160, 245, 90);          // (any other's)
        constexpr ImU32 kSoundColour = IM_COL32(110, 180, 245, 230);   // (a selected Sound Source's Near and Far)
        constexpr ImU32 kTriggerColour = IM_COL32(110, 235, 120, 120);   // (fainter: things pass through)
        constexpr int kSegments = 32;
        // An invisible mesh collider's silhouette is worked out each frame it's shown: past this many
        // triangles, its bounds instead (about 3 ms a frame at a million, on the CPU).
        constexpr size_t kMostSilhouetteTriangles = 1000000;

        struct Painter
        {
            ImDrawList* drawList;
            ImVec2 origin;
            float2 viewport;
            float3 eye, forward, up;
            float fov;
            float3 position;   // the shape's frame in the world
            quat rotation;
            ImU32 colour;
            float thickness;

            float3 World(const float3& local) const { return position + applyQuat(rotation, local); }
            void Line(const float3& a, const float3& b) const
            {
                float2 pa, pb;
                if (!ProjectToViewport(eye, forward, up, fov, viewport, World(a), pa)
                    || !ProjectToViewport(eye, forward, up, fov, viewport, World(b), pb))
                    return;   // (behind the camera: left out rather than drawn wrong)
                drawList->AddLine(ImVec2(origin.x + pa.x, origin.y + pa.y), ImVec2(origin.x + pb.x, origin.y + pb.y), colour, thickness);
            }
            // The same, in dashes (a mesh collider's outline, when its triangles are too many to draw).
            void Dashed(const float3& a, const float3& b) const
            {
                constexpr int kDashes = 12;
                for (int i = 0; i < kDashes; ++i)
                    if (i % 2 == 0)
                        Line(a + (b - a) * (float(i) / kDashes), a + (b - a) * (float(i + 1) / kDashes));
            }
            // A circle (or part of one) of `radius` around `centre`, in the plane of `u` and `v`.
            void Arc(const float3& centre, const float3& u, const float3& v, float radius, float from, float to) const
            {
                const int segments = std::max(4, int(kSegments * (to - from) / 6.2831853f));
                float3 previous = centre + (u * std::cos(from) + v * std::sin(from)) * radius;
                for (int i = 1; i <= segments; ++i)
                {
                    const float a = from + (to - from) * float(i) / float(segments);
                    const float3 next = centre + (u * std::cos(a) + v * std::sin(a)) * radius;
                    Line(previous, next);
                    previous = next;
                }
            }
        };
    }

    namespace
    {
        // The corners of a box in the unit cube round an object, `in` in from each side (as a share of it), in the world.
        void BoxCorners(const affine3& toWorld, const float3& in, float3 corners[8])
        {
            for (int i = 0; i < 8; ++i)
            {
                const float3 side((i & 1) ? 1.f : -1.f, (i & 2) ? 1.f : -1.f, (i & 4) ? 1.f : -1.f);
                corners[i] = toWorld.transformPoint(side * (0.5f - in));
            }
        }
        template <typename Edge>
        void BoxEdges(const Edge& edge)
        {
            for (int i = 0; i < 8; ++i)
                for (int bit : { 1, 2, 4 })
                    if (!(i & bit))
                        edge(i, i | bit);
        }
    }

    void Editor::DrawVolumes(const ImVec2& origin, const ImVec2& size)
    {
        const EditorCamera& camera = m_viewer.Camera();
        Painter paint{ ImGui::GetWindowDrawList(), origin, float2(size.x, size.y), camera.Position(), camera.Forward(), camera.Up(),
            camera.verticalFovDegrees, float3(0.f), quat::identity(), kVolumeFaint, 1.5f * m_scale };
        paint.drawList->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true);
        m_viewer.World().World().each([&](flecs::entity entity, const Volume& volume) {
            if (!volume.present || !m_viewer.World().InCurrentStage(entity) || !SceneWorld::ActiveInHierarchy(entity) || !entity.has<WorldTransform>())
                return;
            // Selected: it, or the object it's part of or hangs under.
            bool selected = false;
            if (m_scene)
                for (flecs::entity e = entity; e && e.is_alive() && !selected; e = SceneWorld::ParentOf(e))
                {
                    const std::string address = m_scene->Document().AddressOf(e);
                    selected = !address.empty() && std::find(m_scene->Selection().begin(), m_scene->Selection().end(), address) != m_scene->Selection().end();
                }
            const affine3& toWorld = entity.get<WorldTransform>().value;
            float3 corners[8];
            BoxCorners(toWorld, float3(0.f), corners);
            paint.colour = selected ? kVolumeColour : kVolumeFaint;
            BoxEdges([&](int a, int b) { paint.Line(corners[a], corners[b]); });
            if (!selected || !(volume.edgeFade > 0.f))
                return;
            // Where it's at full strength: inside its Edge Fade (nowhere when that takes up the whole box).
            const float3 metres = max(float3(length(toWorld.m_linear.row0), length(toWorld.m_linear.row1), length(toWorld.m_linear.row2)), float3(1e-4f));
            const float3 in = float3(volume.edgeFade) / metres;
            if (in.x >= 0.5f || in.y >= 0.5f || in.z >= 0.5f)
                return;
            BoxCorners(toWorld, in, corners);
            paint.colour = kVolumeFaint;
            BoxEdges([&](int a, int b) { paint.Dashed(corners[a], corners[b]); });
        });
        paint.drawList->PopClipRect();
    }

    flecs::entity Editor::VolumeEdgeAt(const ImVec2& origin, const ImVec2& size, const ImVec2& mouse)
    {
        const EditorCamera& camera = m_viewer.Camera();
        const float2 viewport(size.x, size.y), at(mouse.x - origin.x, mouse.y - origin.y);
        flecs::entity found;
        float nearest = 6.f * m_scale;   // (pixels: about the line's own width either side)
        m_viewer.World().World().each([&](flecs::entity entity, const Volume& volume) {
            if (!volume.present || !m_viewer.World().InCurrentStage(entity) || !SceneWorld::ActiveInHierarchy(entity) || !entity.has<WorldTransform>())
                return;
            float3 corners[8];
            BoxCorners(entity.get<WorldTransform>().value, float3(0.f), corners);
            BoxEdges([&](int a, int b) {
                float2 pa, pb;
                if (!ProjectToViewport(camera.Position(), camera.Forward(), camera.Up(), camera.verticalFovDegrees, viewport, corners[a], pa)
                    || !ProjectToViewport(camera.Position(), camera.Forward(), camera.Up(), camera.verticalFovDegrees, viewport, corners[b], pb))
                    return;
                const float2 along = pb - pa;
                const float t = std::clamp(dot(at - pa, along) / std::max(dot(along, along), 1e-6f), 0.f, 1.f);
                const float distance = length(at - (pa + along * t));
                if (distance < nearest)
                {
                    nearest = distance;
                    found = entity;
                }
            });
        });
        return found;
    }

    void Editor::DrawColliders(const ImVec2& origin, const ImVec2& size)
    {
        // Which: every one, or the selection's (each selected object and its parts).
        std::vector<flecs::entity> entities;
        flecs::world& world = m_viewer.World().World();
        if (m_showAllColliders)
        {
            world.query_builder<const Collider>().build().each([&](flecs::entity entity, const Collider&) {
                if (m_viewer.World().InCurrentStage(entity))
                    entities.push_back(entity);
            });
            world.query_builder<const Character>().build().each([&](flecs::entity entity, const Character&) {
                if (m_viewer.World().InCurrentStage(entity))
                    entities.push_back(entity);
            });
        }
        else if (m_scene)
            for (const std::string& id : m_scene->Selection())
                if (const flecs::entity selected = m_scene->Document().Find(id))
                {
                    const flecs::entity_t owner = SceneDocument::OwnerOf(selected).id();
                    std::vector<flecs::entity> stack = { selected };
                    while (!stack.empty())
                    {
                        const flecs::entity e = stack.back();
                        stack.pop_back();
                        entities.push_back(e);
                        SceneWorld::ForEachChild(e, [&](flecs::entity child) {
                            if (const PartOf* part = child.try_get<PartOf>(); part && part->owner == owner)
                                stack.push_back(child);
                        });
                    }
                }
        // Mesh colliders on their own object's drawn mesh: outlined by the selection outline's pass,
        // in green dashes (set each frame, empty when none).
        std::vector<flecs::entity_t> outlined;
        struct Outlined
        {
            Viewer& viewer;
            std::vector<flecs::entity_t>& list;
            ~Outlined() { viewer.SetColliderOutlined(list); }
        } outlinedAtEnd{ m_viewer, outlined };
        if (entities.empty())
            return;

        const EditorCamera& camera = m_viewer.Camera();
        Painter paint{ ImGui::GetWindowDrawList(), origin, float2(size.x, size.y), camera.Position(), camera.Forward(), camera.Up(),
            camera.verticalFovDegrees, float3(0.f), quat::identity(), kColliderColour, 1.5f * m_scale };
        paint.drawList->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true);
        std::unordered_set<flecs::entity_t> drawn;
        std::unordered_set<flecs::entity_t> decalsDrawn;
        for (const flecs::entity& entity : entities)
        {
            // A Decal's box (decals D1), with an arrow the way it projects (its +Z).
            if (const Decal* decal = entity.try_get<Decal>();
                decal && decal->present && entity.has<WorldTransform>() && decalsDrawn.insert(entity.id()).second)
            {
                float3 position, degrees, scale;
                DecomposeTransform(entity.get<WorldTransform>().value, float3(0.f), position, degrees, scale);
                paint.position = position;
                paint.rotation = RotationFromEulerDegrees(degrees);
                paint.colour = kDecalColour;
                const float3 h = 0.5f * decal->size * scale;
                auto corner = [&](int i) { return float3((i & 1) ? h.x : -h.x, (i & 2) ? h.y : -h.y, (i & 4) ? h.z : -h.z); };
                for (int i = 0; i < 8; ++i)
                    for (int bit : { 1, 2, 4 })
                        if (!(i & bit))
                            paint.Line(corner(i), corner(i | bit));
                const float head = 0.25f * std::min(std::abs(h.x), std::abs(h.y));
                const float3 tip(0.f, 0.f, h.z);
                paint.Line(float3(0.f, 0.f, -h.z), tip);
                paint.Line(tip, tip + float3(head, 0.f, -head));
                paint.Line(tip, tip + float3(-head, 0.f, -head));
            }
            // A Sound Source placed in the world (sound S2): its Near and Far as two spheres, three circles
            // each, the Far one fainter.
            if (const SoundSource* source = entity.try_get<SoundSource>();
                source && source->present && source->inTheWorld && entity.has<WorldTransform>() && decalsDrawn.insert(entity.id()).second)
            {
                paint.position = entity.get<WorldTransform>().value.m_translation;
                paint.rotation = quat::identity();
                for (const auto& [radius, colour] : { std::pair{ source->nearDistance, kSoundColour },
                         std::pair{ source->farDistance, (kSoundColour & 0x00FFFFFFu) | (120u << 24) } })
                {
                    paint.colour = colour;
                    paint.Arc(float3(0.f), float3(1.f, 0.f, 0.f), float3(0.f, 1.f, 0.f), radius, 0.f, 6.2831853f);
                    paint.Arc(float3(0.f), float3(1.f, 0.f, 0.f), float3(0.f, 0.f, 1.f), radius, 0.f, 6.2831853f);
                    paint.Arc(float3(0.f), float3(0.f, 1.f, 0.f), float3(0.f, 0.f, 1.f), radius, 0.f, 6.2831853f);
                }
                paint.colour = kColliderColour;
            }
            const Collider* collider = entity.try_get<Collider>();
            // A Character's capsule (PH5), as physics makes it: upright from its feet, at its own
            // size (not scaled), in place of a Collider beside it.
            Collider capsule;
            const Character* character = entity.try_get<Character>();
            if (character && character->present)
            {
                capsule.shape = Collider::Shape::Capsule;
                capsule.radius = std::max(character->radius, 0.05f);
                capsule.height = std::max(character->height, capsule.radius * 2.f + 0.01f);
                capsule.offset = float3(0.f, capsule.height * 0.5f, 0.f);
                collider = &capsule;
            }
            else
                character = nullptr;
            if (!collider || !collider->present || !entity.has<WorldTransform>() || !drawn.insert(entity.id()).second)
                continue;
            if (!SceneWorld::ActiveInHierarchy(entity))
                continue;   // (switched off: no body while playing either)
            float3 position, degrees, scale;
            DecomposeTransform(entity.get<WorldTransform>().value, float3(0.f), position, degrees, scale);
            if (character)
            {
                scale = float3(1.f);
                degrees = float3(0.f);
            }
            const ColliderShape shape = ShapeOf(*collider, scale);
            paint.position = position;
            paint.rotation = RotationFromEulerDegrees(degrees);
            paint.colour = collider->trigger ? kTriggerColour : kColliderColour;
            const float3 c = shape.centre;
            const float3 x(1.f, 0.f, 0.f), y(0.f, 1.f, 0.f), z(0.f, 0.f, 1.f);
            switch (shape.kind)
            {
            case ColliderShape::Kind::Mesh:
            {
                // Its triangles' edges (a dense mesh, past 20,000 triangles: its bounds, to keep the
                // panel quick).
                const Guid guid = CollisionMeshOf(*collider, entity.try_get<MeshAsset>());
                const Viewer::ColliderMesh* mesh = guid.IsNull() ? nullptr : m_viewer.ColliderMeshOf(guid);
                if (!mesh)
                    break;
                auto at = [&](uint32_t i) { return c + mesh->positions[i] * shape.scale; };
                // On its object's own mesh, drawn by the renderer: the selection outline's pass outlines
                // it, green, whatever its size (2026-11-20: every triangle's edge was "really busy";
                // "the one with tons of tris is better, the outline").
                if (collider->mesh.IsNull() && entity.has<StaticMesh>())
                    if (const MaterialSlots* slots = entity.try_get<MaterialSlots>(); slots && slots->present)
                    {
                        outlined.push_back(entity.id());
                        break;
                    }
                if (mesh->indices.size() / 3 <= 20000)
                {
                    for (size_t i = 0; i + 2 < mesh->indices.size(); i += 3)
                    {
                        const float3 a = at(mesh->indices[i]), b = at(mesh->indices[i + 1]), d = at(mesh->indices[i + 2]);
                        paint.Line(a, b);
                        paint.Line(b, d);
                        paint.Line(d, a);
                    }
                    break;
                }
                // Too many to draw. On its object's own mesh: that mesh's outline, green and dashed (as
                // the selection's is drawn; 2026-11-03: the dashed box was confusing).
                if (collider->mesh.IsNull() && entity.has<StaticMesh>())
                {
                    // Drawn by the renderer: the selection outline's pass outlines it. An invisible mesh
                    // (no Materials) isn't in the picture: its silhouette, as lines, from here.
                    const MaterialSlots* slots = entity.try_get<MaterialSlots>();
                    if (slots && slots->present)
                    {
                        outlined.push_back(entity.id());
                        break;
                    }
                    if (mesh->indices.size() / 3 <= kMostSilhouetteTriangles)
                    {
                        std::unique_ptr<SilhouetteMesh>& silhouette = m_colliderSilhouettes[guid];
                        if (!silhouette)
                            silhouette = std::make_unique<SilhouetteMesh>(BuildSilhouetteMesh(mesh->positions, mesh->indices));
                        // (The camera in the collider's own space: its rotation undone.)
                        const float3 eye = applyQuat(inverse(paint.rotation), paint.eye - paint.position);
                        SilhouetteEdges(*silhouette, c, shape.scale, eye, m_silhouetteLines);
                        for (const auto& [a, b] : m_silhouetteLines)
                            paint.Line(a, b);
                        break;
                    }
                }
                // Another mesh: its bounds, dashed (so it isn't taken for a Box collider), and a label
                // saying what it is (2026-10-20: "a bit confusing").
                box3 bounds = box3::empty();
                for (const float3& p : mesh->positions)
                    bounds = bounds | p;
                const float3 lo = bounds.m_mins, hi = bounds.m_maxs;
                auto corner = [&](int i) { return c + float3((i & 1) ? hi.x : lo.x, (i & 2) ? hi.y : lo.y, (i & 4) ? hi.z : lo.z) * shape.scale; };
                for (int i = 0; i < 8; ++i)
                    for (int bit : { 1, 2, 4 })
                        if (!(i & bit))
                            paint.Dashed(corner(i), corner(i | bit));
                float2 label;
                if (ProjectToViewport(paint.eye, paint.forward, paint.up, paint.fov, paint.viewport, paint.World(corner(7)), label))
                {
                    char text[96];
                    std::snprintf(text, sizeof(text), "Mesh collider: %zu triangles", mesh->indices.size() / 3);
                    const ImVec2 p(origin.x + label.x + 4.f * m_scale, origin.y + label.y - ImGui::GetFontSize() - 2.f * m_scale);
                    paint.drawList->AddText(ImVec2(p.x + 1.f, p.y + 1.f), IM_COL32(0, 0, 0, 180), text);
                    paint.drawList->AddText(p, paint.colour, text);
                }
                break;
            }
            case ColliderShape::Kind::Box:
            {
                const float3 h = shape.halfExtents;
                auto corner = [&](int i) { return c + float3((i & 1) ? h.x : -h.x, (i & 2) ? h.y : -h.y, (i & 4) ? h.z : -h.z); };
                for (int i = 0; i < 8; ++i)
                    for (int bit : { 1, 2, 4 })
                        if (!(i & bit))
                            paint.Line(corner(i), corner(i | bit));
                break;
            }
            case ColliderShape::Kind::Sphere:
                paint.Arc(c, x, y, shape.radius, 0.f, 6.2831853f);
                paint.Arc(c, x, z, shape.radius, 0.f, 6.2831853f);
                paint.Arc(c, y, z, shape.radius, 0.f, 6.2831853f);
                break;
            case ColliderShape::Kind::Capsule:
            {
                const float r = shape.radius, half = shape.halfCylinder;
                const float3 top = c + y * half, bottom = c - y * half;
                paint.Arc(top, x, z, r, 0.f, 6.2831853f);
                paint.Arc(bottom, x, z, r, 0.f, 6.2831853f);
                for (const float3& side : { x, -x, z, -z })
                    paint.Line(top + side * r, bottom + side * r);
                // The rounded ends, seen from the front and the side.
                paint.Arc(top, x, y, r, 0.f, 3.14159265f);
                paint.Arc(top, z, y, r, 0.f, 3.14159265f);
                paint.Arc(bottom, x, y, r, 3.14159265f, 6.2831853f);
                paint.Arc(bottom, z, y, r, 3.14159265f, 6.2831853f);
                break;
            }
            }
        }
        paint.drawList->PopClipRect();
    }

    void Editor::DrawGameDebug(const ImVec2& origin, const ImVec2& size)
    {
        // What the game's code drew (ray::Debug, gameplay G8): over everything, through the Scene panel's camera
        // (the game's while playing; wherever the panel flies to otherwise).
        const GameRuntime* runtime = m_viewer.Runtime();
        if (!runtime || (runtime->DebugLines().empty() && runtime->DebugTexts().empty()) || size.x < 1.f || size.y < 1.f)
            return;
        const EditorCamera& camera = m_viewer.Camera();
        const float3 eye = camera.Position();
        const float3 f = normalize(camera.Forward());
        const float3 r = normalize(cross(f, camera.Up()));
        const float3 u = cross(r, f);
        const float tanHalf = std::tan(radians(camera.verticalFovDegrees) * 0.5f);
        const float aspect = size.x / size.y;
        auto colourOf = [](const float3& linear) {
            // (Linear, as ray::Color is: shown as the picture shows it.)
            auto c = [](float v) { return int(std::clamp(std::pow(std::max(v, 0.f), 1.f / 2.2f), 0.f, 1.f) * 255.f + 0.5f); };
            return IM_COL32(c(linear.x), c(linear.y), c(linear.z), 255);
        };
        // A point in camera space (x right, y up, z ahead) to the panel, once it's in front.
        auto toPanel = [&](const float3& v) {
            return ImVec2(origin.x + (0.5f + 0.5f * v.x / (v.z * tanHalf * aspect)) * size.x,
                origin.y + (0.5f - 0.5f * v.y / (v.z * tanHalf)) * size.y);
        };
        auto cameraSpace = [&](const float3& p) {
            const float3 d = p - eye;
            return float3(dot(d, r), dot(d, u), dot(d, f));
        };
        constexpr float kNear = 0.01f;
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true);
        const float thickness = 1.5f * m_scale;
        for (const GameRuntime::DebugLine& line : runtime->DebugLines())
        {
            float3 a = cameraSpace(line.from), b = cameraSpace(line.to);
            if (a.z < kNear && b.z < kNear)
                continue;
            // (Partly behind the camera: cut where it crosses in front, rather than left out.)
            if (a.z < kNear)
                a = a + (b - a) * ((kNear - a.z) / (b.z - a.z));
            else if (b.z < kNear)
                b = b + (a - b) * ((kNear - b.z) / (a.z - b.z));
            draw->AddLine(toPanel(a), toPanel(b), colourOf(line.colour), thickness);
        }
        for (const GameRuntime::DebugText& text : runtime->DebugTexts())
        {
            const float3 at = cameraSpace(text.at);
            if (at.z < kNear)
                continue;
            const ImVec2 p = toPanel(at);
            const ImVec2 extent = ImGui::CalcTextSize(text.text.c_str());
            const ImVec2 corner(p.x - 0.5f * extent.x, p.y - 0.5f * extent.y);
            draw->AddText(ImVec2(corner.x + 1.f, corner.y + 1.f), IM_COL32(0, 0, 0, 200), text.text.c_str());   // (readable on anything)
            draw->AddText(corner, colourOf(text.colour), text.text.c_str());
        }
        draw->PopClipRect();
    }
}
