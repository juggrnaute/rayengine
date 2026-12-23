// RayEngine - a new project's plain objects (StarterObjects.h).

#include "scene/StarterObjects.h"

#include "assets/StarterCube.h"
#include "assets/SurfaceShaders.h"
#include "project/AssetDatabase.h"
#include "scene/ValueComponents.h"

namespace ray
{
    namespace
    {
        ComponentData Defaults(const char* type, const char* tag)
        {
            ComponentData component{ std::string(type) + "#" + tag };
            component.fields = WithDefaults(*FindValueType(type), Json::Value(Json::objectValue));
            return component;
        }

        Json::Value Vector(float x, float y, float z)
        {
            Json::Value v(Json::arrayValue);
            v.append(x), v.append(y), v.append(z);
            return v;
        }

        PrefabFileData Shape(const char* name, const Guid& mesh, const char* slot, const Guid& material, ComponentData collider)
        {
            PrefabEntityData root;
            root.id = "00000000";
            root.name = name;
            ComponentData staticMesh{ "StaticMesh#0001" };
            staticMesh.fields["mesh"] = mesh.ToString();
            ComponentData slots{ "MaterialSlots#0002" };
            slots.fields = Json::Value(Json::objectValue);
            slots.fields[slot] = material.IsNull() ? std::string() : material.ToString();
            root.components = { staticMesh, slots, collider };
            PrefabFileData data;
            data.entities.push_back(root);
            return data;
        }
    }

    // (One Settings object until 2026-11-18; "split the default starter scene's Settings prefab into
    // two ... cleaner when trying to modify an environment component vs a post/color one".)
    PrefabFileData AtmosphereObject()
    {
        // (The sky first, its clouds, then the fog: 2026-10-15, 2026-10-21.)
        ComponentData sky = Defaults("Sky", "0001");
        sky.fields["shader"] = kSkyAtmosphereShader.ToString();   // (its settings: the shader's defaults; decision 0006)
        ComponentData clouds = Defaults("Clouds", "0002");
        clouds.fields["shader"] = kCloudsSimpleShader.ToString();   // (the flat one: 2026-10-26)
        ComponentData fog = Defaults("HeightFog", "0003");
        fog.fields["quality"] = "Global";   // (the game's graphics settings': 2026-10-31)
        PrefabEntityData root;
        root.id = "00000000";
        root.name = "Atmosphere";
        // The Weather surface effect, dry and snowless: it does nothing until its Wetness or Snow is
        // raised, and the Weather recipe then has nothing to add (2026-11-26: "that way the recipe
        // doesnt require you to add anything").
        ComponentData effect = Defaults("SurfaceEffect", "0005");
        effect.fields["shader"] = kWeatherShader.ToString();
        root.components = { sky, clouds, fog, Defaults("Wind", "0004"), effect };
        PrefabFileData data;
        data.entities.push_back(root);
        return data;
    }

    PrefabFileData PostProcessingObject()
    {
        PrefabEntityData root;
        root.id = "00000000";
        root.name = "Post Processing";
        root.components = { Defaults("Exposure", "0001"), Defaults("ToneMapping", "0002"), Defaults("Bloom", "0003") };
        PrefabFileData data;
        data.entities.push_back(root);
        return data;
    }

    PrefabFileData CubeObject(const Guid& material)
    {
        // A Box fitting it (solid while playing): 1 m, centred half a metre from its corner pivot.
        ComponentData collider = Defaults("Collider", "0003");
        collider.fields["shape"] = "Box";
        collider.fields["offset"] = Vector(0.5f, 0.5f, 0.5f);
        return Shape("Cube", EngineCubeMesh(), kStarterCubeSlot, material, collider);
    }

    PrefabFileData DecalObject(const Guid& material)
    {
        ComponentData decal = Defaults("Decal", "0001");
        decal.fields["material"] = material.IsNull() ? std::string() : material.ToString();
        PrefabEntityData root;
        root.id = "00000000";
        root.name = "Decal";
        root.components = { decal };
        PrefabFileData data;
        data.entities.push_back(root);
        return data;
    }

    PrefabFileData VolumeObject()
    {
        ComponentData volume = Defaults("Volume", "0001");
        volume.fields["shader"] = kMistShader.ToString();
        volume.fields["density"] = 1.0;
        volume.fields["shader.PatchSize"] = 2.0;   // (the Fog's 18 m patches are bigger than the box)
        PrefabEntityData root;
        root.id = "00000000";
        root.name = "Volume";
        root.components = { volume };
        PrefabFileData data;
        data.entities.push_back(root);
        return data;
    }

    PrefabFileData SphereObject(const Guid& material)
    {
        ComponentData collider = Defaults("Collider", "0003");
        collider.fields["shape"] = "Sphere";
        collider.fields["radius"] = 0.5;   // (centred on its pivot: the engine's Sphere's is its centre)
        return Shape("Sphere", EngineSphereMesh(), kSampleSphereSlot, material, collider);
    }

    PrefabFileData MaterialPreviewObject(const Guid& material)
    {
        PrefabFileData object = SphereObject(material);
        object.entities.front().name = "Material Preview";
        object.entities.front().components.push_back(Defaults("MaterialPreview", "0004"));
        return object;
    }

    PrefabFileData PlaneObject(const Guid& material)
    {
        // A Box under the surface (a flat one has no inside to push out of): its top at the plane.
        ComponentData collider = Defaults("Collider", "0003");
        collider.fields["shape"] = "Box";
        collider.fields["size"] = Vector(kPlaneSize, 0.1f, kPlaneSize);
        collider.fields["offset"] = Vector(0.f, -0.05f, 0.f);
        return Shape("Plane", EnginePlaneMesh(), kPlaneSlot, material, collider);
    }
}
