// RayEngine - a project's code as the tests build it (tests/CMakeLists.txt: RayTestCode, a
// shared library built the way cmake/ProjectCode.cmake builds a project's). GameCodeTests loads it.

#include <rayengine/RayEngine.h>

#include <stdexcept>

// A spinning object: the guide's first example (docs/code.md), as written there.
// The data: what a script's public fields would be. Shown in the Inspector, saved, overridable.
struct Spin
{
    float degreesPerSecond = 45.f;
};
RAY_COMPONENT(Spin, degreesPerSecond);

// The code: runs every frame while playing, once for every object with a Spin (and a Transform,
// which every object has).
RAY_SYSTEM(SpinThings, ray::Phase::Gameplay, (ray::Transform& transform, const Spin& spin))
{
    transform.Rotate(ray::Vec3::Up(), spin.degreesPerSecond * ray::Time::Delta());
}

// Every field type, and fields left unlisted.
struct Everything
{
    float speed = 2.5f;
    int count = 3;
    bool on = true;
    ray::Color tint = { 0.5f, 0.25f, 1.f };
    float notListed = 7.f;
};
RAY_COMPONENT(Everything, speed, count, on, tint);

// A marker with no fields, and a counter a system raises for every marked object.
struct Marked
{
};
RAY_COMPONENT(Marked);

struct Counter
{
    int frames = 0;
};
RAY_COMPONENT(Counter, frames);

RAY_SYSTEM(CountFrames, ray::Phase::Input, (Counter& counter, const Marked&, ray::Object self))
{
    ++counter.frames;
    if (counter.frames == 1)
        ray::Log::Info("counting " + self.Name());
}

// Moves up while W is held (input), and finds another object by name.
struct Lift
{
    float metresPerSecond = 1.f;
};
RAY_COMPONENT(Lift, metresPerSecond);

RAY_SYSTEM(LiftWithW, ray::Phase::AfterGameplay, (ray::Object self, const Lift& lift))
{
    if (ray::Input::Held(ray::Key::W))
    {
        ray::Transform t = self.GetTransform();
        t.position.y += lift.metresPerSecond * ray::Time::Delta();
        self.SetTransform(t);
    }
    if (ray::Input::Pressed(ray::Key::Space))
        if (Counter* counter = ray::Object::Find("Counted").Get<Counter>())
            counter->frames += 100;
}

// A system that throws: it stops, the others go on.
struct Broken
{
    int unused = 0;
};
RAY_COMPONENT(Broken, unused);

RAY_SYSTEM(ThrowOnce, ray::Phase::Gameplay, (const Broken&))
{
    throw std::runtime_error("deliberately");
}

// Gameplay G3: a prefab field and a position field; spawning once, `offset` above itself.
struct Spawner
{
    ray::PrefabRef prefab;
    ray::Vec3 offset = { 0.f, 2.f, 0.f };
    bool done = false;
};
RAY_COMPONENT(Spawner, prefab, offset);

RAY_SYSTEM(SpawnOnce, ray::Phase::Gameplay, (ray::Object self, Spawner& spawner))
{
    if (spawner.done)
        return;
    spawner.done = true;
    const ray::Object made = ray::Scene::Spawn(spawner.prefab, self.WorldPosition() + spawner.offset);
    if (made.Valid())
        ray::Log::Error("a spawned object shouldn't be there before the system ends");
}

// Destroyed when X is pressed; counts the spinners there are then.
struct Doomed
{
};
RAY_COMPONENT(Doomed);

RAY_SYSTEM(DestroyDoomed, ray::Phase::AfterGameplay, (ray::Object self, const Doomed&))
{
    if (!ray::Input::Pressed(ray::Key::X))
        return;
    ray::Log::Info(std::to_string(ray::Scene::All<Spin>().size()) + " spinners; " + std::to_string(self.Children().size())
        + " children");
    self.Destroy();
}

// Game builds GB1: a text field and a scene field; a sign that loads its scene when L is pressed.
struct Signpost
{
    ray::Text label = "To the cave";
    ray::SceneRef scene;
};
RAY_COMPONENT(Signpost, label, scene);

RAY_SYSTEM(FollowSignpost, ray::Phase::Gameplay, (const Signpost& sign))
{
    if (ray::Input::Pressed(ray::Key::L))
        ray::Scene::Load(sign.scene);
}

// Sound S1b: a sound field; plays it when J is pressed.
struct Jukebox
{
    ray::SoundRef song;
    float volume = 0.8f;
};
RAY_COMPONENT(Jukebox, song, volume);

RAY_SYSTEM(PlayJukebox, ray::Phase::Gameplay, (const Jukebox& jukebox))
{
    if (ray::Input::Pressed(ray::Key::J))
        ray::Sound::Play(jukebox.song, jukebox.volume);
}

// The game's own data: points counted for every pointer, every frame, kept through scene loads.
struct Score
{
    int points = 0;
};
RAY_COMPONENT(Score, points);

struct Pointer
{
};
RAY_COMPONENT(Pointer);

RAY_SYSTEM(AddPoints, ray::Phase::Gameplay, (const Pointer&))
{
    ray::Game::Get<Score>().points += 1;
}

// A game manager (an always-loaded prefab): counts the frames it has lived through, across scenes.
struct Manager
{
    int frames = 0;
};
RAY_COMPONENT(Manager, frames);

RAY_SYSTEM(ManageFrames, ray::Phase::Gameplay, (Manager& manager))
{
    ++manager.frames;
}

// Object fields (UI U3b): an object and a Toggle, dragged in (or "~/<part>" inside the same prefab).
// Says what it found; switches its target off when `hide` is set.
struct Linked
{
    ray::Object target;
    ray::Ref<ray::Toggle> toggle;
    bool hide = false;
    bool targetValid = false;       // (not listed: what the system found)
    bool toggleOn = false;
};
RAY_COMPONENT(Linked, target, toggle, hide);

RAY_SYSTEM(CheckLinks, ray::Phase::Gameplay, (Linked& linked))
{
    linked.targetValid = linked.target.Valid();
    ray::Toggle* toggle = linked.toggle.Get();
    linked.toggleOn = toggle && toggle->on;
    if (linked.hide)
        linked.target.SetActive(false);
}

// The game's time scale (UI U4c): pauses when `pause` is set; says what time it saw.
struct Pauser
{
    bool pause = false;
    float sawDelta = -1.f;          // (not listed: what the system saw)
    float sawReal = -1.f;
    float sawScale = -1.f;
};
RAY_COMPONENT(Pauser, pause);

RAY_SYSTEM(PauseTime, ray::Phase::Input, (Pauser& pauser))
{
    pauser.sawDelta = ray::Time::Delta();
    pauser.sawReal = ray::Time::RealDelta();
    pauser.sawScale = ray::Time::Scale();
    ray::Time::SetScale(pauser.pause ? 0.f : 1.f);
}

// Saving (ray::Save): a health whose maximum is a setting and whose current value, hits and last attacker are
// state; the game's score and the manager's frames are saved too.
struct Vitals
{
    float max = 100.f;
    float current = 100.f;
    int hits = 0;
    ray::Object lastHitBy;
};
RAY_COMPONENT(Vitals, max);
RAY_SAVED(Vitals, current, hits, lastHitBy);
RAY_SAVED(Score, points);
RAY_SAVED(Manager, frames);
