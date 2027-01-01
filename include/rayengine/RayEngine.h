// RayEngine - everything a project's code can use, in one include: `#include <rayengine/RayEngine.h>`.
// The guide is docs/code.md; each header below says what it holds.
#pragma once

#include "rayengine/Math.h"        // Vec2, Vec3, Quat, Color; Distance, Clamp, MoveTowards, LookRotation, Slerp
#include "rayengine/Random.h"      // random numbers: Range, Chance, InsideSphere
#include "rayengine/Transform.h"   // where an object is
#include "rayengine/Component.h"   // RAY_COMPONENT: data on objects
#include "rayengine/Object.h"      // a handle to an object: find, name, transform, components
#include "rayengine/Ref.h"         // a component kept between frames: ray::Ref<Health>
#include "rayengine/System.h"      // RAY_SYSTEM: code run every frame while playing
#include "rayengine/Scene.h"       // spawning prefabs, finding objects, loading scenes
#include "rayengine/PrefabRef.h"   // a prefab chosen in the Inspector
#include "rayengine/SceneRef.h"    // a scene chosen in the Inspector
#include "rayengine/Text.h"        // a short text a component can hold
#include "rayengine/Game.h"        // the game's own data, kept through scene loads; quitting
#include "rayengine/Graphics.h"    // the graphics settings, for the game's own settings page
#include "rayengine/Time.h"        // frame time
#include "rayengine/Input.h"       // keyboard and mouse
#include "rayengine/Log.h"         // messages in the Console
#include "rayengine/Rigidbody.h"   // a Rigidbody's velocity, forces and impulses
#include "rayengine/Physics.h"     // rays, and what touched what
#include "rayengine/Picture.h"     // the picture: a ray through a pixel (mouse picking), a point to a pixel
#include "rayengine/Navigation.h"  // paths for things that walk by themselves: FindPath, NearestPoint
#include "rayengine/Save.h"        // saving and loading the game (RAY_SAVED names what's kept)
#include "rayengine/Debug.h"       // lines, spheres, boxes and words drawn from code, to see what it does
#include "rayengine/Character.h"   // a Character that walks: Move, IsGrounded
#include "rayengine/NavAgent.h"    // a Nav Agent that finds its way: SetDestination, Arrived
#include "rayengine/Animator.h"    // what a character plays: Play, CrossFade, Blend
#include "rayengine/BlendShapes.h" // a face's blend shapes: Set, SetAll
#include "rayengine/ParticleEmitter.h"   // a Particle Emitter: Play, Stop, Burst, SetRate
#include "rayengine/ComputePass.h" // a Compute Pass: its shader's settings, Restart, ReadBack
#include "rayengine/Decals.h"      // decals made while playing: Place
#include "rayengine/Ui.h"          // the game UI's controls: Button Clicked, Toggle and Slider Changed
#include "rayengine/ClipRef.h"     // an animation clip chosen in the Inspector
#include "rayengine/Sound.h"       // playing sounds: Play, PlayAt, and a sound chosen in the Inspector (ray::SoundRef)
#include "rayengine/SoundSource.h" // a Sound Source: Play, Stop, FadeTo
#include "rayengine/EngineComponents.generated.h"   // the engine's own components as structs: ray::PointLight, ray::Vignette, ...
