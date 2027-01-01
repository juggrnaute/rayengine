# Writing a project's code

A project can hold its own C++ code: the gameplay. The editor builds it when the project opens and
runs it while you play. This guide is for people and agents alike: start at the top for a first
example, or jump to the reference. The headers in `include/rayengine/` are the full reference:
every function there has a comment saying what it does.

The engine is built on components and systems (an ECS), and so is a project's code:

- A **component** is plain data on an object: a struct of numbers and switches. Its fields show in
  the Inspector, are saved in scenes and prefabs, and can be changed per instance, exactly like the
  engine's own components (Point Light, Water).
- A **system** is a function that runs every frame while playing, once for every object that has
  the components it asks for.

If you have written scripts that sit on an object with their own fields and an Update function,
the change is this: the fields become a component, and the Update becomes a system, written once
and run over every object with that component. Everything an object knows lives in its components,
where the editor can see it, save it and put it back on Stop.

## Contents

- [Recipes](#recipes): complete examples to copy, from bobbing up and down to a third-person player, a HUD, a pause menu and an enemy that finds its way
- [Setting up](#setting-up) (and [changing code while the editor runs](#changing-code-while-the-editor-runs))
- [A first component and system](#a-first-component-and-system)
- [From scripts to components and systems](#from-scripts-to-components-and-systems): the one idea, the same things side by side, an enemy both ways
- [Thinking in components and systems](#thinking-in-components-and-systems): which call does what a script would
- [Structuring a game](#structuring-a-game): where data lives, systems talking through data, habits from scripts
- [The engine's components](#the-engines-components): lights, fog, post effects, physics settings
- [Physics](#physics)
- [Play mode](#play-mode)
- [Reference](#reference)
- [Giving your game to others](#giving-your-game-to-others)
- [Limits, and what comes next](#limits-and-what-comes-next)
- [For agents](#for-agents)

## Recipes

Each recipe is a complete example: copy it whole into a `.cpp` file in `Assets` (the reference
page's **Copy** button beside each), save (it builds and loads by itself), and add the component to
an object.
First time writing code for a project? [Setting up](#setting-up) and [a first component and
system](#a-first-component-and-system), below, come first: they say where the files go and how a
component and a system fit together.

### Bob up and down

A floating pickup. The component keeps where the object started (fields not listed are kept but
not shown or saved), and the system sets that the first time it runs:

```cpp
#include <rayengine/RayEngine.h>

// Floats up and down around where it was when play started.
struct Bob
{
    float height = 0.25f;           // metres above and below the middle
    float cyclesPerSecond = 0.5f;
    float startY = 0.f;             // (not listed: the system's own, not shown or saved)
    bool started = false;
};
RAY_COMPONENT(Bob, height, cyclesPerSecond);

RAY_SYSTEM(BobUpAndDown, ray::Phase::Gameplay, (ray::Transform& transform, Bob& bob))
{
    if (!bob.started)
    {
        bob.startY = transform.position.y;
        bob.started = true;
    }
    const float t = float(ray::Time::Elapsed());
    transform.position.y = bob.startY + bob.height * std::sin(t * bob.cyclesPerSecond * 6.2831853f);
}
```

### Move with the arrow keys

Walks forward and back and turns, along the ground, with the arrow keys (W, A, S and D work the
same way: `ray::Key::W` and so on).

```cpp
#include <rayengine/RayEngine.h>

// The arrow keys: up and down walk forward and back, left and right turn.
struct WalkWithKeys
{
    float metresPerSecond = 3.f;
    float turnDegreesPerSecond = 120.f;
};
RAY_COMPONENT(WalkWithKeys, metresPerSecond, turnDegreesPerSecond);

RAY_SYSTEM(WalkAround, ray::Phase::Gameplay, (ray::Transform& transform, const WalkWithKeys& walk))
{
    const float dt = ray::Time::Delta();
    if (ray::Input::Held(ray::Key::Left))
        transform.Rotate(ray::Vec3::Up(), walk.turnDegreesPerSecond * dt);
    if (ray::Input::Held(ray::Key::Right))
        transform.Rotate(ray::Vec3::Up(), -walk.turnDegreesPerSecond * dt);
    if (ray::Input::Held(ray::Key::Up))
        transform.position += transform.Forward() * (walk.metresPerSecond * dt);
    if (ray::Input::Held(ray::Key::Down))
        transform.position -= transform.Forward() * (walk.metresPerSecond * dt);
}
```

### Leave a mark on a surface

A bullet hole, a scorch mark, a footprint, a drip: `ray::Decals::Place` puts a decal on a surface
while playing. Make the mark in the editor first: a prefab with a **Decal** component (Hierarchy >
Create > Decal, its material and Size set, dragged into the Explorer), chosen here in a
`ray::PrefabRef` field so it is ready. A ray says where the surface is and which way it faces
(things need a Collider to be hit). Each mark is turned a different way, lasts `lastsSeconds`,
fades out over its last 2 seconds and is then removed.

```cpp
#include <rayengine/RayEngine.h>

// Leaves a mark on whatever is below it, now and then: a dripping pipe, a leaking barrel.
struct Drip
{
    ray::PrefabRef mark;            // a prefab with a Decal component
    float everySeconds = 2.f;
    float lastsSeconds = 20.f;
    float waited = 0.f;
};
RAY_COMPONENT(Drip, mark, everySeconds, lastsSeconds);

RAY_SYSTEM(DripMarks, ray::Phase::Gameplay, (ray::Object self, Drip& drip))
{
    drip.waited += ray::Time::Delta();
    if (drip.waited < drip.everySeconds)
        return;
    drip.waited = 0.f;
    // Straight down from the object, up to 10 m: the mark goes where the ray lands, facing the surface.
    const ray::RayHit hit = ray::Physics::Raycast(self.WorldPosition(), -ray::Vec3::Up(), 10.f);
    if (hit)
        ray::Decals::Place(drip.mark, hit.point, hit.normal, drip.lastsSeconds, 2.f);
}
```

At most 256 placed decals at once (`ray::Decals::SetMost` changes it): one more removes the oldest.

### Follow another object

Moves towards the object named Player, stopping a little way off. It runs after gameplay, so it
follows where the player is this frame. Positions are relative to what an object hangs under, so
this expects both at the top level of the Hierarchy.

```cpp
#include <rayengine/RayEngine.h>

// Moves towards the object named "Player", stopping `keepAway` metres from it.
struct FollowPlayer
{
    float metresPerSecond = 2.f;
    float keepAway = 1.5f;
};
RAY_COMPONENT(FollowPlayer, metresPerSecond, keepAway);

RAY_SYSTEM(Follow, ray::Phase::AfterGameplay, (ray::Transform& transform, const FollowPlayer& follow))
{
    static ray::Object player;   // found once, then kept (found again if it's gone)
    if (!player.Valid())
        player = ray::Object::Find("Player");
    if (!player.Valid())
        return;
    const ray::Vec3 toPlayer = player.Position() - transform.position;
    const float distance = toPlayer.Length();
    const float step = follow.metresPerSecond * ray::Time::Delta();
    if (distance > follow.keepAway)
        transform.position += toPlayer.Normalized() * (step < distance - follow.keepAway ? step : distance - follow.keepAway);
}
```

### Stun enemies for a while: components added and taken off

Data on an object says what happens to it: a system asking for a `Stunned` runs only on objects that
have one. So changing what an object does is giving it a component, or taking one off:
`enemy.Add(Stunned{ 2.f })` and `self.Remove<Stunned>()`. Systems see the change from the next system
on (what an object has changes once the running system finishes), and Stop puts every object back as
the scene has it. Only the project's own components (RAY_COMPONENT) are added this way; for one of the
engine's (a light), give the prefab one and switch it on and off. `Add` on an object spawned this frame
waits a frame: give the prefab the component instead, or add it next frame.

It also uses the math every game needs: `ray::Distance`, `ray::MoveTowards`, `ray::Quat::LookRotation`
and `ray::Quat::RotateTowards` (`Math.h`: also `Clamp`, `Lerp`, `InverseLerp`, `SmoothStep`, `Angle`,
`Quat::Slerp`, `Inverse`), and `ray::Random` (`Random.h`: `Range`, `Value`, `Chance`, `Direction`,
`InsideSphere`, `InsideCircle`, `Seed`).

```cpp
#include <rayengine/RayEngine.h>

// An enemy that walks towards its target (dragged in: the player), turning to face it.
struct Chaser
{
    ray::Object target;
    float metresPerSecond = 2.f;
};
RAY_COMPONENT(Chaser, target, metresPerSecond);

// Put on an enemy for a while: it stands still until the time is up, then the component takes itself off.
struct Stunned
{
    float seconds = 2.f;
};
RAY_COMPONENT(Stunned, seconds);

// On the player: F stuns every Chaser within `reach` metres (not Space: the first-person player jumps with it).
struct StunBlast
{
    float reach = 5.f;
};
RAY_COMPONENT(StunBlast, reach);

RAY_SYSTEM(WalkToTarget, ray::Phase::Gameplay, (ray::Transform& transform, const Chaser& chaser, ray::Object self))
{
    if (self.Has<Stunned>())
        return;   // (stunned: stands still)
    const ray::Vec3 goal = chaser.target.WorldPosition();
    const ray::Vec3 flat = { goal.x - transform.position.x, 0.f, goal.z - transform.position.z };
    transform.position = ray::MoveTowards(transform.position, goal, chaser.metresPerSecond * ray::Time::Delta());
    if (flat.Length() > 0.01f)
        transform.rotation = ray::Quat::RotateTowards(transform.rotation, ray::Quat::LookRotation(flat), 360.f * ray::Time::Delta());
}

RAY_SYSTEM(WearOff, ray::Phase::Gameplay, (Stunned& stunned, ray::Object self))
{
    stunned.seconds -= ray::Time::Delta();
    if (stunned.seconds <= 0.f)
        self.Remove<Stunned>();
}

RAY_SYSTEM(Blast, ray::Phase::Input, (const ray::Transform& transform, const StunBlast& blast))
{
    if (!ray::Input::Pressed(ray::Key::F))
        return;
    for (const ray::Object& enemy : ray::Scene::All<Chaser>())
        if (ray::Distance(enemy.WorldPosition(), transform.position) < blast.reach)
            enemy.Add(Stunned{ ray::Random::Range(1.5f, 2.5f) });   // (a little different each)
}
```

### Spawn things now and then

A `ray::PrefabRef` field gives the Inspector a prefab picker; `ray::Scene::Spawn` makes instances of
it while playing (Stop takes them away).

A scene loads only the prefabs it places or names in a field, and what those name in turn: choosing
the prefab in a `ray::PrefabRef` field on something in the scene (or in a prefab the scene places) is
what has it ready to spawn. Spawning one nothing in the scene names still works, but the game pauses
while it loads, and the Console says which prefab and how to fix it.

```cpp
#include <rayengine/RayEngine.h>

// Every few seconds, makes an instance of its prefab a little above itself.
struct SpawnEvery
{
    ray::PrefabRef prefab;
    float seconds = 2.f;
    ray::Vec3 offset = { 0.f, 1.f, 0.f };
    float waited = 0.f;   // (not listed: the system's own)
};
RAY_COMPONENT(SpawnEvery, prefab, seconds, offset);

RAY_SYSTEM(SpawnNowAndThen, ray::Phase::Gameplay, (ray::Object self, SpawnEvery& spawner))
{
    spawner.waited += ray::Time::Delta();
    if (spawner.waited < spawner.seconds)
        return;
    spawner.waited = 0.f;
    ray::Scene::Spawn(spawner.prefab, self.WorldPosition() + spawner.offset);
}
```

### Go to another scene with E

A `ray::SceneRef` field gives the Inspector a scene picker; `ray::Scene::Load` goes there. The scene
must be one of the game's (File > Build Settings). A `ray::Text` field holds a short text, here
what the door says when you're near.

```cpp
#include <rayengine/RayEngine.h>

// Press E within `reach` metres of the player and its scene loads.
struct Door
{
    ray::SceneRef scene;
    ray::Text message = "Press E to enter";
    float reach = 3.f;
    bool told = false;   // (not listed: the system's own)
};
RAY_COMPONENT(Door, scene, message, reach);

RAY_SYSTEM(UseDoor, ray::Phase::Gameplay, (const ray::Transform& transform, Door& door))
{
    const ray::Object player = ray::Object::Find("Player");
    const bool near = player.Valid() && (player.Position() - transform.position).Length() <= door.reach;
    if (near && !door.told)
        ray::Log::Info(door.message.Str());
    door.told = near;
    if (near && ray::Input::Pressed(ray::Key::E))
        ray::Scene::Load(door.scene);
}
```

### A game manager (a singleton)

**Singletons are always-loaded prefabs.** Make a prefab with the manager's components (its fields set
in the Inspector) and drag it into File > Build Settings > Always Loaded. The engine makes one
instance of it when the game starts, and whenever Play is pressed in the editor, whatever scene is
open, before anything runs, and carries it into every scene loaded after, as the game left it
(its parts' placements and their components' values). It's never placed in a scene, so there are
never two, and an empty scene still has it. Systems find it as anything else:
`ray::Scene::First<Type>()`.

For data with no place in the world, `ray::Game::Get<Type>()` is simpler still: the game's one value
of a component type, made from its defaults the first time it's asked for, kept through every scene
load, and gone on Stop, so each Play starts afresh. (A `static` variable in your code would also
live across scenes, but Stop wouldn't reset it and a code rebuild would wipe it.)

```cpp
#include <rayengine/RayEngine.h>

// The coins collected in the whole game, on no object.
struct Wallet
{
    int coins = 0;
};
RAY_COMPONENT(Wallet, coins);

// The game manager's settings, set in the Inspector on its always-loaded prefab.
struct GameManager
{
    int coinsToWin = 10;
    bool won = false;   // (not listed: the system's own)
};
RAY_COMPONENT(GameManager, coinsToWin);

RAY_SYSTEM(CheckForWin, ray::Phase::AfterGameplay, (GameManager& manager))
{
    if (!manager.won && ray::Game::Get<Wallet>().coins >= manager.coinsToWin)
    {
        manager.won = true;
        ray::Log::Info("You win!");
    }
}
```

A coin adds to the wallet with `ray::Game::Get<Wallet>().coins += 1;`.

### Save and load: a quicksave, chests that stay opened

**A save keeps what `RAY_SAVED` names**, on every object that has it: a component's **state** (whether a
chest is open, a current health, a count), as `RAY_COMPONENT` names its **settings** (what's in the
chest, a maximum health). They're usually different fields: settings come back from the scene and the
prefab when a save loads, so a change to them reaches old saves too. The game's own data
(`ray::Game::Get`) and the always-loaded objects are saved the same way.

**Leaving a scene and coming back finds it as it was left**, saved or not: the engine remembers each
scene the game has visited (the chest still open, the barrel still smashed) until the game ends, and a
save holds them all. `ray::Save::Write("quicksave")` writes the game to a slot, `ray::Save::Load` opens the
scene it was saved in and puts everything back before any system runs. `ray::Save::Exists` is for a
Continue button, `ray::Save::List` for a load menu.

```cpp
#include <rayengine/RayEngine.h>

// A chest: what's in it is a setting; whether it's been opened is state, kept in saves.
struct Chest
{
    int gold = 25;
    float reach = 2.f;
    bool opened = false;
};
RAY_COMPONENT(Chest, gold, reach);
RAY_SAVED(Chest, opened);

// The game's progress, on no object: kept in saves too.
struct Progress
{
    int gold = 0;
    int chestsOpened = 0;
};
RAY_COMPONENT(Progress);
RAY_SAVED(Progress, gold, chestsOpened);

RAY_SYSTEM(OpenChests, ray::Phase::Gameplay, (const ray::Transform& transform, Chest& chest))
{
    const ray::Object player = ray::Object::Find("Player");
    if (chest.opened || !player.Valid() || (player.Position() - transform.position).Length() > chest.reach)
        return;
    if (ray::Input::Pressed(ray::Key::E))
    {
        chest.opened = true;
        auto& progress = ray::Game::Get<Progress>();
        progress.gold += chest.gold;
        progress.chestsOpened += 1;
        ray::Log::Info("Gold: " + std::to_string(progress.gold));
    }
}

// On the game manager (an always-loaded prefab): F5 saves, F9 loads the last quicksave.
struct QuickSave
{
};
RAY_COMPONENT(QuickSave);

RAY_SYSTEM(QuickSaveKeys, ray::Phase::Input, (const QuickSave&))
{
    if (ray::Input::Pressed(ray::Key::F5) && ray::Save::Write("quicksave"))
        ray::Log::Info("Saved.");
    if (ray::Input::Pressed(ray::Key::F9) && ray::Save::Exists("quicksave"))
        ray::Save::Load("quicksave");
}
```

**Where things stand** isn't saved unless asked: add the **Saved** component (Add Component >
Gameplay) to the player, a pushed crate or anything whose place matters; its **Position** tick keeps
where it stands, its turn and its size. A door that only opens and closes needs none: its `RAY_SAVED`
field says it's open, and its system swings it there.

**Destroyed stays destroyed, spawned comes back**: an object placed in the scene and destroyed while
playing (a coin picked up) stays gone; one spawned while playing is made again if it has `RAY_SAVED`
fields or a Saved component (a dropped sword), and not otherwise (a bullet, a puff of smoke).

**A dungeon that refills**: untick **Remember When Left** on a Saved component, and that object is as
the scene has it on every visit (an enemy back, killed or not), while everything else stays as it was
left. `ray::Save::ForgetScene(scene)` forgets a whole scene (after three days of game time, say), and
`ray::Save::FirstVisit()` says whether the scene playing is new (a cutscene the first time only).

### Settings keys, and quitting

The engine shows no menu of its own in a game: no pause menu, no settings page. A game decides what
its players see. `ray::Graphics::Get()` gives the graphics settings, all together (full screen or
windowed, vsync, the rendering resolution and scale, bounces, the fog's and the textures' quality);
`ray::Graphics::Set(settings)` changes them at once and remembers them for the player's next start.
Keys are the quickest way, below; [A pause menu](#a-pause-menu) and [a settings
menu](#a-settings-menu) do it with the game's own buttons. `ray::Game::Quit()` ends the
game (in the editor: as Stop). Without something calling it, a built game closes only with Alt+F4.

```cpp
#include <rayengine/RayEngine.h>

// Keys for the game's settings, on the game manager's prefab: F1 bounce light (Bounces 0, or 3), F2 the rendering
// resolution, F11 full screen or windowed; Escape quits.
struct SettingsKeys
{
    bool sayWhat = true;   // print each change in the Console
};
RAY_COMPONENT(SettingsKeys, sayWhat);

RAY_SYSTEM(UseSettingsKeys, ray::Phase::Input, (const SettingsKeys& keys))
{
    if (ray::Input::Pressed(ray::Key::Escape))
        ray::Game::Quit();
    ray::GraphicsSettings settings = ray::Graphics::Get();
    const ray::GraphicsSettings before = settings;
    if (ray::Input::Pressed(ray::Key::F1))
        settings.bounces = settings.bounces == 0 ? 3 : 0;   // (0: direct light only, much the cheapest)
    if (ray::Input::Pressed(ray::Key::F2))   // Native, Quality, Balanced, Performance, Native, ...
        settings.resolution = ray::RenderResolution((uint32_t(settings.resolution) + 1) % 4);
    if (ray::Input::Pressed(ray::Key::F11))
        settings.display = settings.display == ray::DisplayMode::Fullscreen ? ray::DisplayMode::Windowed : ray::DisplayMode::Fullscreen;
    if (settings.bounces == before.bounces && settings.resolution == before.resolution && settings.display == before.display)
        return;
    ray::Graphics::Set(settings);
    if (keys.sayWhat)
        ray::Log::Info("Bounces " + std::to_string(settings.bounces) + ", resolution "
            + std::to_string(int(settings.resolution)));
}
```

The game's settings the first time a player starts it are in File > Build Settings > Graphics. In
the editor, a game's `Set` lasts until Stop (and full screen and vsync aren't changed there), then
the editor's own Edit > Graphics Settings are back.

### Take a photo

`ray::Graphics::TakePhoto()` takes a picture at the highest quality, whatever the player's settings:
Native resolution, Resolution Scale 100, 4 bounces, Fog Ultra and Texture Quality Full
for a moment, the game held still (its code, physics and animation wait) while the light settles,
about a second. The picture is saved as a PNG in the player's Pictures folder, in a folder named after
the game, without the game's UI; then the settings go back. It costs nothing until it's called.
`ray::Graphics::TakingPhoto()` is true while it settles. In the editor it's View > Take Photo
(Shift+F9).

```cpp
#include <rayengine/RayEngine.h>

// On the game manager: F12, or a controller's View button, takes a photo at the highest quality.
struct PhotoKey
{
    bool sayWhere = true;   // print in the Console that one is being taken
};
RAY_COMPONENT(PhotoKey, sayWhere);

RAY_SYSTEM(UsePhotoKey, ray::Phase::Input, (const PhotoKey& key))
{
    if (!ray::Input::Pressed(ray::Key::F12) && !ray::Input::Pressed(ray::GamepadButton::View))
        return;
    if (ray::Graphics::TakePhoto() && key.sayWhere)
        ray::Log::Info("Taking a photo: it goes in your Pictures folder, under the game's name.");
}
```

### A HUD: health and coins

What the player needs to see while playing, on a Screen: Hierarchy > Create > UI > **Progress Bar**
for the health and **Text** for the coins (Create > UI makes the Screen too, the first time). The
player keeps its numbers in a component of its own; the HUD's Screen holds `Hud`, with the player
and the two dragged in, and shows them. The text changes only when the count does.

**Or let the editor do it:** Hierarchy > Create > Recipes > **HUD** writes this code into `Assets/Code`
(as `Hud.cpp`), waits for it to build, and makes the HUD with its bar, text and fields set up;
then drag the player into its **Player** and give the player a **Player Stats**.

```cpp
#include <rayengine/RayEngine.h>

// On the player: what the HUD shows (the game's other systems change them: a coin picked up, a hit).
struct PlayerStats
{
    float health = 100.f;
    float most = 100.f;
    int coins = 0;
};
RAY_COMPONENT(PlayerStats, health, most, coins);

// On the HUD's Screen: the player, and the Progress Bar and Text that show its health and coins.
struct Hud
{
    ray::Object player;
    ray::Object healthBar;
    ray::Object coinText;
    int shownCoins = -1;            // (not listed: what the text says now)
};
RAY_COMPONENT(Hud, player, healthBar, coinText);

RAY_SYSTEM(ShowHud, ray::Phase::AfterGameplay, (Hud& hud))
{
    const PlayerStats* stats = hud.player.Get<PlayerStats>();
    ray::ProgressBar* bar = hud.healthBar.Get<ray::ProgressBar>();
    ray::Label* coins = hud.coinText.Get<ray::Label>();
    if (!stats || !bar || !coins)
        return;   // a field not dragged in yet
    bar->value = stats->most > 0.f ? stats->health / stats->most : 0.f;
    if (stats->coins != hud.shownCoins)
    {
        coins->text = ("Coins: " + std::to_string(stats->coins)).c_str();
        hud.shownCoins = stats->coins;
    }
}
```

### A pause menu

Esc (or a controller's Menu button) opens it and stops the game's time: `ray::Time::SetScale(0)`
stops what moves by `Time::Delta()`, physics, animation and particles, while the game's code keeps
running so the menu works. Resume, Esc or B closes it. Settings opens the next recipe's menu in its
place, Credits the game's credits, and their Back (or Esc, B) comes back.

Build it with Hierarchy > Create > UI: a **Screen** for the menu (Order above the HUD's) with four
**Buttons**, Resume, Settings, Credits and Quit; a second Screen for the settings menu, with its own
Back Button; and a third for the credits: a **Scroll View** with a **Text** in it, given a **Credits**
component (Add Component > UI > Credits), and a Back Button. Switch all three Screens off: closed,
they're hidden. `PauseMenu` goes on an object that stays on, the game manager (a switched-off object's
systems don't run), with the Screens and Buttons dragged in.

A Text with a Credits component shows the game's credits, filled in by the engine: the sources of
the assets the game uses (recorded in the Import Assistant, or Record Source... in the Inspector),
an installed denoiser plugin's notice, and the software the engine is built on. They're the same as the `Credits.txt` every
build writes beside the game; File > Build Settings, Credits, chooses whether they name every asset
license or only those asking for attribution. Working them out reads the game's scenes, so the first
time the page opens in the editor can take a moment; a built game reads them from its pack.

**Or let the editor do it:** Hierarchy > Create > Recipes > **Pause Menu** writes this recipe and the
next (`PauseMenu.cpp`, `SettingsMenu.cpp`) into `Assets/Code`, waits for them to build, and
makes the three pages in the scene, laid out, every field filled in: press Play and Esc.

```cpp
#include <rayengine/RayEngine.h>

// Which page of the pause menu shows.
enum class PausePage
{
    Closed,
    Main,
    Settings,
    Credits,
};

// The pause menu, on an object that stays switched on (the game manager): its three Screens (switched
// off in the scene) and its Buttons, dragged in.
struct PauseMenu
{
    ray::Object menuScreen;
    ray::Object settingsScreen;
    ray::Object creditsScreen;
    ray::Object resumeButton;
    ray::Object settingsButton;
    ray::Object creditsButton;
    ray::Object quitButton;
    ray::Object settingsBackButton;
    ray::Object creditsBackButton;
    PausePage page = PausePage::Closed;            // (not listed: the system's own)
    ray::Cursor cursorBefore = ray::Cursor::Free;  // (how the game had the cursor before it opened)
};
RAY_COMPONENT(PauseMenu, menuScreen, settingsScreen, creditsScreen, resumeButton, settingsButton, creditsButton, quitButton,
    settingsBackButton, creditsBackButton);

// Leaves a page for the menu's main page.
void BackToMain(PauseMenu& pause, ray::Object& page)
{
    page.SetActive(false);
    pause.menuScreen.SetActive(true);
    pause.page = PausePage::Main;
}

RAY_SYSTEM(UsePauseMenu, ray::Phase::Input, (PauseMenu& pause))
{
    ray::Button* resume = pause.resumeButton.Get<ray::Button>();
    ray::Button* settings = pause.settingsButton.Get<ray::Button>();
    ray::Button* credits = pause.creditsButton.Get<ray::Button>();
    ray::Button* quit = pause.quitButton.Get<ray::Button>();
    ray::Button* back = pause.settingsBackButton.Get<ray::Button>();
    ray::Button* creditsBack = pause.creditsBackButton.Get<ray::Button>();
    if (!resume || !settings || !credits || !quit || !back || !creditsBack)
        return;   // a field not dragged in yet
    const bool menuKey = ray::Input::Pressed(ray::Key::Escape) || ray::Input::Pressed(ray::GamepadButton::Menu);
    switch (pause.page)
    {
    case PausePage::Closed:
        if (menuKey)
        {
            pause.cursorBefore = ray::Input::GetCursor();
            ray::Input::SetCursor(ray::Cursor::Free);   // (a first-person game locked it)
            ray::Time::SetScale(0.f);
            pause.menuScreen.SetActive(true);
            pause.page = PausePage::Main;
        }
        break;
    case PausePage::Main:
        if (settings->Clicked())
        {
            pause.menuScreen.SetActive(false);
            pause.settingsScreen.SetActive(true);
            pause.page = PausePage::Settings;
        }
        else if (credits->Clicked())
        {
            pause.menuScreen.SetActive(false);
            pause.creditsScreen.SetActive(true);   // (its Text's Credits component fills it in)
            pause.page = PausePage::Credits;
        }
        else if (quit->Clicked())
            ray::Game::Quit();
        else if (resume->Clicked() || menuKey || ray::Input::Back())
        {
            pause.menuScreen.SetActive(false);
            ray::Time::SetScale(1.f);
            ray::Input::SetCursor(pause.cursorBefore);
            pause.page = PausePage::Closed;
        }
        break;
    case PausePage::Settings:
        if (back->Clicked() || ray::Input::Back())
            BackToMain(pause, pause.settingsScreen);
        break;
    case PausePage::Credits:
        if (creditsBack->Clicked() || ray::Input::Back())
            BackToMain(pause, pause.creditsScreen);
        break;
    }
}
```

### A settings menu

Every graphics setting there is, and the sound's volumes, on the pause menu's settings Screen in two
columns. The graphics: two **Toggles** (Full Screen,
VSync) and six **Sliders**, all Whole Numbers, each with a **Text** beside it saying
its value: the resolution (Minimum 0, Maximum 3: from Performance on the left to Native, the
sharpest, on the right), Resolution Scale (50 to 100: the percentage), Bounces (0 to 4: how many times light bounces; 0 is direct light only, much the cheapest), Light Picking (0 to 4: 2, 4, 8, 16 or 32), Fog Quality
(0 to 3: Low to Ultra) and Texture Quality (0 to 2: Quarter on the left to Full on the right). Each
has a Text label too. A game that doesn't want to offer one leaves its row out and takes its lines
from the code. `SettingsMenu` goes on the settings Screen itself: its system runs
only while the Screen is on, so it knows it was just opened when it didn't run the frame before, and
shows what's set then. Each change applies at once and is remembered for the player's next start
(`ray::Graphics::Set`). Going back is the pause menu's. The sound: `VolumeMenu`, on the same Screen,
has a **Slider** (0 to 100, Whole Numbers) and a **Text** for each of Master, Music, Effects, Voice and
Ambience, each change heard at once and remembered (`ray::Sound::SetBusVolume`); a game leaves out the
rows it doesn't want, or adds one for a bus of its own the same way.

```cpp
#include <rayengine/RayEngine.h>

// On the settings menu's Screen: its controls, dragged in. One for every graphics setting there is.
struct SettingsMenu
{
    ray::Object fullScreenToggle;
    ray::Object vsyncToggle;
    ray::Object resolutionSlider;   // Minimum 0, Maximum 3, Whole Numbers: Performance to Native
    ray::Object resolutionText;     // names the resolution
    ray::Object scaleSlider;        // Minimum 50, Maximum 100, Whole Numbers
    ray::Object scaleText;          // says the scale: "75%"
    ray::Object bouncesSlider;      // Minimum 0, Maximum 4, Whole Numbers: 0 is direct light only
    ray::Object bouncesText;        // says how many
    ray::Object lightSlider;        // Minimum 0, Maximum 4, Whole Numbers: 2, 4, 8, 16, 32
    ray::Object lightText;          // shows the light picking's number
    ray::Object fogSlider;          // Minimum 0, Maximum 3, Whole Numbers: Low to Ultra
    ray::Object fogText;            // names the fog's quality
    ray::Object textureSlider;      // Minimum 0, Maximum 2, Whole Numbers: Quarter to Full
    ray::Object textureText;        // names the textures' quality
    unsigned long long ranOnFrame = 0;   // (not listed: when the system last ran)
};
RAY_COMPONENT(SettingsMenu, fullScreenToggle, vsyncToggle, resolutionSlider, resolutionText, scaleSlider, scaleText,
    bouncesSlider, bouncesText, lightSlider, lightText, fogSlider, fogText, textureSlider, textureText);

RAY_SYSTEM(UseSettingsMenu, ray::Phase::Input, (SettingsMenu& menu))
{
    ray::Toggle* fullScreen = menu.fullScreenToggle.Get<ray::Toggle>();
    ray::Toggle* vsync = menu.vsyncToggle.Get<ray::Toggle>();
    ray::Slider* resolution = menu.resolutionSlider.Get<ray::Slider>();
    ray::Label* resolutionName = menu.resolutionText.Get<ray::Label>();
    ray::Slider* scale = menu.scaleSlider.Get<ray::Slider>();
    ray::Label* scaleValue = menu.scaleText.Get<ray::Label>();
    ray::Slider* bounces = menu.bouncesSlider.Get<ray::Slider>();
    ray::Label* bouncesValue = menu.bouncesText.Get<ray::Label>();
    ray::Slider* light = menu.lightSlider.Get<ray::Slider>();
    ray::Label* lightValue = menu.lightText.Get<ray::Label>();
    ray::Slider* fog = menu.fogSlider.Get<ray::Slider>();
    ray::Label* fogName = menu.fogText.Get<ray::Label>();
    ray::Slider* texture = menu.textureSlider.Get<ray::Slider>();
    ray::Label* textureName = menu.textureText.Get<ray::Label>();
    if (!fullScreen || !vsync || !resolution || !resolutionName || !scale || !scaleValue || !bounces || !bouncesValue
        || !light || !lightValue || !fog || !fogName || !texture || !textureName)
        return;   // a field not dragged in yet
    // Just opened (it runs only while its Screen is on: it didn't run last frame): show what's set now.
    const bool opened = ray::Time::Frame() != menu.ranOnFrame + 1;
    menu.ranOnFrame = ray::Time::Frame();
    ray::GraphicsSettings settings = ray::Graphics::Get();
    // Light Picking's slider stops at 2, 4, 8, 16 and 32: 0 to 4.
    auto lightStep = [](int samples) {
        int step = 0;
        while (step < 4 && (2 << (step + 1)) <= samples)
            ++step;
        return step;
    };
    if (opened)
    {
        fullScreen->on = settings.display == ray::DisplayMode::Fullscreen;
        vsync->on = settings.vsync;
        resolution->value = float(3 - uint32_t(settings.resolution));   // (the slider's right end: Native, the sharpest)
        scale->value = float(settings.resolutionScale);
        bounces->value = float(settings.bounces);
        light->value = float(lightStep(settings.lightPicking));
        fog->value = float(uint32_t(settings.fogQuality));
        texture->value = float(2 - uint32_t(settings.textureQuality));   // (the slider's right end: Full)
    }
    const bool changed = fullScreen->Changed() || vsync->Changed() || resolution->Changed()
        || scale->Changed() || bounces->Changed() || light->Changed() || fog->Changed()
        || texture->Changed();
    if (changed)
    {
        settings.display = fullScreen->on ? ray::DisplayMode::Fullscreen : ray::DisplayMode::Windowed;
        settings.vsync = vsync->on;
        settings.resolution = ray::RenderResolution(3 - uint32_t(resolution->value));
        settings.resolutionScale = int(scale->value);
        settings.bounces = int(bounces->value);
        settings.lightPicking = 2 << int(light->value);
        settings.fogQuality = ray::FogQuality(uint32_t(fog->value));
        settings.textureQuality = ray::TextureQuality(2 - uint32_t(texture->value));
        ray::Graphics::Set(settings);   // (Texture Quality reads the textures again: a short pause)
    }
    // What each slider's value is called, beside it.
    auto name = [](const ray::Slider& slider, const char* const* names, int count) {
        const int at = int(slider.value);
        return names[at < 0 ? 0 : at >= count ? count - 1 : at];
    };
    if (opened || resolution->Changed())
    {
        static const char* const names[] = { "Performance", "Balanced", "Quality", "Native" };
        resolutionName->text = name(*resolution, names, 4);
    }
    if (opened || scale->Changed())
        scaleValue->text = (std::to_string(int(scale->value)) + "%").c_str();
    if (opened || bounces->Changed())
        bouncesValue->text = std::to_string(int(bounces->value)).c_str();
    if (opened || light->Changed())
        lightValue->text = std::to_string(2 << int(light->value)).c_str();
    if (opened || fog->Changed())
    {
        static const char* const names[] = { "Low", "Medium", "High", "Ultra" };
        fogName->text = name(*fog, names, 4);
    }
    if (opened || texture->Changed())
    {
        static const char* const names[] = { "Quarter", "Half", "Full" };
        textureName->text = name(*texture, names, 3);
    }
}

// Beside it on the same Screen: the sound's volumes, a Slider for each (Minimum 0, Maximum 100, Whole
// Numbers) with a Text saying its percentage. Each change is heard at once and remembered for the
// player's next start (ray::Sound::SetBusVolume).
struct VolumeMenu
{
    ray::Object masterSlider;
    ray::Object masterText;
    ray::Object musicSlider;
    ray::Object musicText;
    ray::Object effectsSlider;
    ray::Object effectsText;
    ray::Object voiceSlider;
    ray::Object voiceText;
    ray::Object ambienceSlider;
    ray::Object ambienceText;
    unsigned long long ranOnFrame = 0;   // (not listed: when the system last ran)
};
RAY_COMPONENT(VolumeMenu, masterSlider, masterText, musicSlider, musicText, effectsSlider, effectsText, voiceSlider, voiceText,
    ambienceSlider, ambienceText);

RAY_SYSTEM(UseVolumeMenu, ray::Phase::Input, (VolumeMenu& menu))
{
    const bool opened = ray::Time::Frame() != menu.ranOnFrame + 1;
    menu.ranOnFrame = ray::Time::Frame();
    // A bus's row: just opened, its slider shows the volume; moved, it sets it. Its Text says it.
    auto row = [opened](ray::Object sliderObject, ray::Object textObject, const char* bus) {
        ray::Slider* slider = sliderObject.Get<ray::Slider>();
        ray::Label* text = textObject.Get<ray::Label>();
        if (!slider || !text)
            return;   // not dragged in (a game that offers fewer leaves rows out)
        if (opened)
            slider->value = float(int(ray::Sound::BusVolume(bus) * 100.f + 0.5f));
        else if (slider->Changed())
            ray::Sound::SetBusVolume(bus, slider->value / 100.f);
        if (opened || slider->Changed())
            text->text = (std::to_string(int(slider->value)) + "%").c_str();
    };
    row(menu.masterSlider, menu.masterText, ray::Bus::Master);
    row(menu.musicSlider, menu.musicText, ray::Bus::Music);
    row(menu.effectsSlider, menu.effectsText, ray::Bus::Effects);
    row(menu.voiceSlider, menu.voiceText, ray::Bus::Voice);
    row(menu.ambienceSlider, menu.ambienceText, ray::Bus::Ambience);
}
```

In the editor, Full Screen and VSync don't change the editor's window (as with the Settings keys
above); the rest apply while playing, until Stop.

### Ask for the player's name

A **Text Field** (Hierarchy > Create > UI > Text Field) is a line the player types into: click it,
or move focus to it and press Enter or A, then type; Enter ends the typing and counts as
`Submitted()`, Esc ends it and puts back what was there. Code reads `text`, and `Changed()` on any
frame the player altered it (a search box that filters as you type).

```cpp
#include <rayengine/RayEngine.h>

#include <string>

// On a Screen: a Text Field for the player's name, and a Text that greets them once Enter is pressed.
struct NameEntry
{
    ray::Object nameField;
    ray::Object greeting;
};
RAY_COMPONENT(NameEntry, nameField, greeting);

RAY_SYSTEM(GreetByName, ray::Phase::AfterGameplay, (NameEntry& entry))
{
    ray::TextField* field = entry.nameField.Get<ray::TextField>();
    ray::Label* greeting = entry.greeting.Get<ray::Label>();
    if (!field || !greeting)
        return;   // a field not dragged in yet
    if (field->Submitted())   // Enter, while it was typed into
        greeting->text = ("Hello, " + std::string(field->text.value) + "!").c_str();
}
```

While a field is typed into, the keyboard is its alone: `ray::Input::Held` and `Pressed` say
nothing, so letters typed into a name don't also move the player. The mouse and controllers still
reach the game. A field holds one line of up to 63 bytes (its **Max Length**).

### A health bar over an enemy's head

UI that stays over something in the world: add a **Follow in World** component to a UI element
(under a Screen) and each frame it is moved to where its place shows in the picture. For something
placed in the editor, set its **Follows** to the object and there is no code to write. For things
made while playing, code makes the element and tells it where: here each enemy spawns its own bar
under the HUD's Screen and sets the bar's `position` every frame. It is flat UI: not lit, and not
hidden by a wall between the camera and the enemy.

```cpp
#include <rayengine/RayEngine.h>

// On an enemy: puts a health bar on the HUD and keeps it over its head.
struct HealthBar
{
    ray::PrefabRef bar;             // a prefab: a Progress Bar with a Follow in World (Offset 0, 2, 0)
    ray::Object hud;                // the Screen the bar goes under
    float health = 1.f;             // 0 to 1 (the game's other systems change it)
    ray::Object made;               // (not listed: its bar)
};
RAY_COMPONENT(HealthBar, bar, hud, health);

RAY_SYSTEM(ShowHealthBars, ray::Phase::AfterGameplay, (ray::Object self, HealthBar& shows))
{
    if (shows.made.Id() == 0)
        shows.made = ray::Scene::Spawn(shows.bar, shows.hud);   // under the Screen; there from the next system on
    ray::UiFollow* follow = shows.made.Get<ray::UiFollow>();
    ray::ProgressBar* bar = shows.made.Get<ray::ProgressBar>();
    if (!follow || !bar)
        return;   // not made yet, or a field not set
    follow->position = self.WorldPosition();   // where the enemy is now: the bar's Offset lifts it over the head
    bar->value = shows.health;
    if (shows.health <= 0.f)
        shows.made.Destroy();       // (the enemy's own end is another system's)
}
```

A marker for where to go is the same component with **Out of the Picture** at Stay at the Edge: it
waits at the picture's edge on the side to turn towards.

### A list that grows: rows added from code

An inventory, a list of save files, a chat log of a few dozen lines: each row is a prefab (a Rect
at its top, with a Panel, some Text, perhaps a Button), spawned under a **Scroll View** (Hierarchy >
Create > UI > Scroll View), which stacks its children in a column and scrolls when they don't fit.
`ray::Scene::Spawn(prefab, parent)` puts the new row after the ones already there; `row.Destroy()`
takes one out and the rest close up. Good for up to a few hundred rows; for more, the next recipe.

```cpp
#include <rayengine/RayEngine.h>

// On a Scroll View: adds a row (a prefab with a Rect: a Panel, some Text) each time N is pressed,
// and takes the last one away with Backspace.
struct RowAdder
{
    ray::PrefabRef row;
    ray::Object last;               // (not listed: the row made most recently)
};
RAY_COMPONENT(RowAdder, row);

RAY_SYSTEM(AddRows, ray::Phase::Gameplay, (ray::Object self, RowAdder& adder))
{
    if (ray::Input::Pressed(ray::Key::N))
        adder.last = ray::Scene::Spawn(adder.row, self);   // under the Scroll View: stacked after the rows there
    if (ray::Input::Pressed(ray::Key::Backspace) && adder.last.Valid())
        adder.last.Destroy();
}
```

### A long list: thousands of rows

A leaderboard, a server browser, every item in the game: a **List** (Hierarchy > Create > UI > List:
a Scroll View with a List component). Give it a **Row Prefab** and a **Row Height**; while playing
it makes only the rows in view and reuses them as it scrolls. The game's code says how many items
there are (`list.count`) and fills in each row when the List hands it an item to show: every row
has a `ray::ListRow` whose `index` is the item's number (0 the first) and whose `fresh` is true on
the frame that changed. All rows are one height. A row's Button works as any other: read
`Clicked()` and the row's `index` to know which item was picked.

```cpp
#include <rayengine/RayEngine.h>

#include <string>

// On the row prefab's top object (beside its Rect): its two Text parts, dragged into these fields
// in the prefab.
struct ScoreRow
{
    ray::Object nameText;
    ray::Object scoreText;
};
RAY_COMPONENT(ScoreRow, nameText, scoreText);

// On the List: how many scores there are. (Here made up; a real game keeps them in its game data.)
struct ScoreBoard
{
    int scores = 10000;
};
RAY_COMPONENT(ScoreBoard, scores);

// How many items: the List makes only the rows in view, so ten thousand cost what fifteen do.
RAY_SYSTEM(SizeScoreBoard, ray::Phase::Gameplay, (ScoreBoard& board, ray::UiList& list))
{
    list.count = board.scores;
}

// Each row as it comes into view: told which item it shows now, it writes that item's words.
RAY_SYSTEM(FillScoreRows, ray::Phase::AfterGameplay, (ray::ListRow& row, ScoreRow& shows))
{
    if (!row.fresh)
        return;   // still showing the same item as last frame
    ray::Label* name = shows.nameText.Get<ray::Label>();
    ray::Label* score = shows.scoreText.Get<ray::Label>();
    if (!name || !score)
        return;   // a field not dragged in yet
    name->text = ("Player " + std::to_string(row.index + 1)).c_str();
    score->text = std::to_string(100000 - row.index * 7).c_str();
}
```

If the items themselves change (a score updates while its row is in view), fill the rows every
frame for that frame instead of only when `fresh`.

### Pick things up

The player is an object with a Player component, a marker with no fields; anything with a Pickup
disappears when the player comes close (and comes back on Stop).

```cpp
#include <rayengine/RayEngine.h>

// The player: a marker, found by the systems that need it.
struct Player
{
};
RAY_COMPONENT(Player);

// Picked up (removed) when the player comes within `reach` metres.
struct Pickup
{
    float reach = 1.f;
};
RAY_COMPONENT(Pickup, reach);

RAY_SYSTEM(PickUp, ray::Phase::Gameplay, (ray::Object self, const Pickup& pickup))
{
    const ray::Object player = ray::Scene::First<Player>();
    if (!player.Valid())
        return;
    if ((player.WorldPosition() - self.WorldPosition()).Length() <= pickup.reach)
    {
        ray::Log::Info("Picked up " + self.Name() + ".");
        self.Destroy();
    }
}
```

### Click on things: what the mouse is over

`ray::Picture::Pick(ray::Input::Pointer())` is what the mouse is over: the first Collider on the ray
from the camera through the pointer (an object with no Collider isn't found). Here a system marks it
with **debug drawing** (`ray::Debug`: lines and words over the picture, to see what code does) and
names it in the Console when it's clicked. The drawing shows in the editor's Scene panel while
playing, and not at all in a game build.

```cpp
#include <rayengine/RayEngine.h>

// On any one object: marks what the mouse is over, and says what was clicked.
struct ClickToInspect
{
    float reach = 100.f;            // metres
};
RAY_COMPONENT(ClickToInspect, reach);

RAY_SYSTEM(InspectUnderMouse, ray::Phase::Gameplay, (const ClickToInspect& inspect))
{
    const ray::Vec2 pointer = ray::Input::Pointer();
    if (pointer.x < 0.f)
        return;   // the pointer isn't over the picture, or the cursor is locked
    const ray::RayHit hit = ray::Picture::Pick(pointer, inspect.reach);
    if (!hit)
        return;
    // Drawn this frame only: drawn again every frame while the mouse is over it.
    ray::Debug::Point(hit.point, 0.3f, ray::Color{ 1.f, 0.8f, 0.2f });
    ray::Debug::Ray(hit.point, hit.normal * 0.5f, ray::Color{ 0.2f, 0.6f, 1.f });
    ray::Debug::Text(hit.point + ray::Vec3{ 0.f, 0.4f, 0.f }, hit.object.Name());
    if (ray::Input::Pressed(ray::MouseButton::Left))
        ray::Log::Info("Clicked " + hit.object.Name() + ".");
}
```

The other way round, `ray::Picture::FromWorld(point, pixel)` says where a point of the world shows
in the picture (false behind the camera): for placing a game's own marker. A health bar that follows
something needs no code for that ([above](#a-health-bar-over-an-enemys-head)).

### Say something when a key is pressed nearby

`ray::Object self` gives the object itself (its name here); `Input::Pressed` is true for one frame
per press.

```cpp
#include <rayengine/RayEngine.h>

// Press G within `reach` metres of it: its name says hello in the Console.
struct Greeter
{
    float reach = 2.f;
};
RAY_COMPONENT(Greeter, reach);

RAY_SYSTEM(Greet, ray::Phase::Gameplay, (ray::Object self, const ray::Transform& transform, const Greeter& greeter))
{
    if (!ray::Input::Pressed(ray::Key::G))
        return;
    const ray::Object player = ray::Object::Find("Player");
    if (player.Valid() && (player.Position() - transform.position).Length() <= greeter.reach)
        ray::Log::Info(self.Name() + " says hello.");
}
```

### Kick a ball

A Rigidbody is a component like any other: ask for it as a system's parameter (`ray::Rigidbody&`) or
with `self.Get<ray::Rigidbody>()`. Its calls push it: `AddImpulse` is a one-off kick, `AddForce` a
steady push (call it every frame it should push), `SetVelocity` sets its speed outright; its fields
(`mass`, `friction`, `bounciness`, `damping`) are its settings, changeable while playing.

```cpp
#include <rayengine/RayEngine.h>

// Space kicks it up and away (along +Z); a heavier one goes less far.
struct Kickable
{
    float strength = 5.f;
};
RAY_COMPONENT(Kickable, strength);

RAY_SYSTEM(Kick, ray::Phase::Gameplay, (const ray::Rigidbody& body, const Kickable& kick))
{
    if (ray::Input::Pressed(ray::Key::Space))
        body.AddImpulse((ray::Vec3::Up() + ray::Vec3::Forward()) * kick.strength);
}
```

### Hover over the ground

`ray::Physics::Raycast` says what's in a direction: here, how far the ground is below, and a force
that grows the lower it gets (less the speed it's already rising at, so it settles).

```cpp
#include <rayengine/RayEngine.h>

// Floats a Rigidbody about `height` metres over whatever is under it, as a hovercraft.
struct Hover
{
    float height = 1.5f;
    float strength = 30.f;
};
RAY_COMPONENT(Hover, height, strength);

RAY_SYSTEM(HoverOverGround, ray::Phase::Gameplay, (ray::Object self, const ray::Rigidbody& body, const Hover& hover))
{
    const ray::RayHit below = ray::Physics::Raycast(self.WorldPosition(), { 0.f, -1.f, 0.f }, hover.height * 2.f);
    if (!below)
        return;
    const float lift = (hover.height - below.distance) * hover.strength - body.Velocity().y * 2.f;
    if (lift > 0.f)
        body.AddForce({ 0.f, lift, 0.f });
}
```

### Collect coins with a trigger

A coin's Collider has **Is Trigger** on: things pass through it, and `ray::Physics::Contacts()`
lists who went in. The player is the Player marker from [Pick things up](#pick-things-up), on an
object with a Collider (and a Rigidbody, or later a Character).

```cpp
#include <rayengine/RayEngine.h>

// Collected (removed) when the player goes into its trigger.
struct Coin
{
    int value = 1;
};
RAY_COMPONENT(Coin, value);

RAY_SYSTEM(CollectCoins, ray::Phase::AfterGameplay, (ray::Object self, const Coin& coin))
{
    for (const ray::Contact& contact : ray::Physics::Contacts())
        if (contact.began && contact.Involves(self) && contact.Other(self).Has<Player>())
        {
            ray::Log::Info("Collected a coin worth " + std::to_string(coin.value) + ".");
            self.Destroy();
            return;
        }
}
```

### A first-person player

Walk around the scene as a player: WASD walks, Shift runs, Space jumps, the mouse looks around;
or with a controller, the left stick walks (pushed part way, slowly), pressing it in runs, A jumps,
the right stick looks around. (Hierarchy > Create > Recipes > **First Person Player** does these
steps for you: the code into `Assets/Code` as `FirstPerson.cpp`, built, and the player made where
the Scene view looks.)
Set it up in the editor:

1. An object for the player (Hierarchy > Create > Group, say), placed where the player starts,
   with a **Character** (Add Component; its pivot is at its feet) and this **First Person**
   component.
2. Under it, an object named **Head** at eye height (Position 0, 1.6, 0), with a **Camera**. While
   playing, the game looks through it.
3. Play: the system locks the cursor (Esc gives the mouse back to the editor; a click in the Scene
   takes it again).

The body turns left and right; the head tilts up and down. A Character doesn't fall by itself:
the system adds falling speed while it's off the ground, so how heavy a jump feels is yours to
change.

```cpp
#include <rayengine/RayEngine.h>

// A first-person player, on an object with a Character and a part named Head with a Camera.
struct FirstPerson
{
    float walkSpeed = 4.f;
    float runSpeed = 7.f;
    float jumpSpeed = 5.f;
    float mouseDegreesPerPixel = 0.15f;
    float stickDegreesPerSecond = 150.f;   // a controller's right stick all the way
    float pitch = 0.f;              // (not listed: the system's own)
    bool cursorLocked = false;      // (not listed: the system's own)
    float fallSpeed = 0.f;
};
RAY_COMPONENT(FirstPerson, walkSpeed, runSpeed, jumpSpeed, mouseDegreesPerPixel, stickDegreesPerSecond);

RAY_SYSTEM(FirstPersonControls, ray::Phase::Gameplay, (ray::Object self, ray::Transform& transform, const ray::Character& character, FirstPerson& player))
{
    // The mouse turns the view: the cursor locked (hidden and held) as play starts. (Free it for a
    // menu with ray::Input::SetCursor(ray::Cursor::Free).)
    if (!player.cursorLocked)
    {
        ray::Input::SetCursor(ray::Cursor::Locked);
        player.cursorLocked = true;
    }
    // Looking: the mouse (or the right stick) turns the body left and right, and tilts the head up
    // and down. The mouse is in pixels this frame; the stick is how far it's pushed, so it's a speed.
    // (The mouse only while the cursor is locked: with a menu open and the cursor free, the view stays put.)
    const bool looking = ray::Input::GetCursor() == ray::Cursor::Locked;
    const ray::Vec2 mouse = looking ? ray::Input::MouseMove() : ray::Vec2{};
    const ray::Vec2 stick = ray::Input::RightStick();
    const float stickTurn = player.stickDegreesPerSecond * ray::Time::Delta();
    transform.Rotate(ray::Vec3::Up(), -mouse.x * player.mouseDegreesPerPixel - stick.x * stickTurn);
    player.pitch += mouse.y * player.mouseDegreesPerPixel - stick.y * stickTurn;   // (a positive tilt looks down)
    if (player.pitch > 89.f)
        player.pitch = 89.f;
    if (player.pitch < -89.f)
        player.pitch = -89.f;
    for (const ray::Object& part : self.Children())
        if (part.Name() == "Head")
        {
            ray::Transform head = part.GetTransform();
            head.rotation = ray::Quat::Euler({ player.pitch, 0.f, 0.f });
            part.SetTransform(head);
        }

    // Walking: along the ground, the way the body faces.
    ray::Vec3 forward = transform.Forward();
    forward.y = 0.f;
    forward = forward.Normalized();
    const ray::Vec3 right = ray::Cross(forward, ray::Vec3::Up());
    const ray::Vec2 walk = ray::Input::Move();   // WASD, the arrows or the left stick: never longer than 1
    const bool running = ray::Input::Held(ray::Key::LeftShift) || ray::Input::Held(ray::GamepadButton::LeftStick);
    const ray::Vec3 move = (forward * walk.y + right * walk.x) * (running ? player.runSpeed : player.walkSpeed);

    // Falling and jumping: gravity adds up while in the air; Space on the ground jumps. On the ground
    // it isn't pulled down at all: a pull into a slope would slide it slowly down (the Character
    // follows the ground down slopes and steps by itself).
    if (character.IsGrounded() && player.fallSpeed <= 0.f)
        player.fallSpeed = ray::Input::Pressed(ray::Key::Space) || ray::Input::Pressed(ray::GamepadButton::A) ? player.jumpSpeed : 0.f;
    else
        player.fallSpeed -= 9.81f * ray::Time::Delta();
    character.Move({ move.x, player.fallSpeed, move.z });
}
```

### A third-person player

The camera follows behind the player and circles it with the mouse; WASD runs the way the camera
looks, the body turning to face where it goes; Space jumps; the scroll wheel zooms. With a
controller: the left stick runs (pushed part way, walks), the right stick circles the camera, A
jumps. The camera is
pulled in before walls, the ground and trees, so it never looks through them; and the character
blends from its idle to its run as it speeds up. (Hierarchy > Create > Recipes > **Third Person
Player** does steps 1 and 3 for you, the code into `Assets/Code` as `ThirdPerson.cpp`: then put
your character under it and pick its clips.) Set it up in the editor:

1. An object for the player (Hierarchy > Create > Group), where the player starts, with a
   **Character** (Add Component) and this **Third Person** component. Pick its **Idle** and **Run**
   clips (drop a file of animations on a field for its first clip), and set **Run Speed** to the
   speed the run clip was made for (4 to 6 metres a second; the feet slide if it's wrong). A
   **Walk** clip is optional: with one, holding Shift walks, and the blend goes idle, walk, run
   (set **Walk Speed** to its speed, about 1.5).
2. The character's model (its prefab) under it, with an **Animator**. Its Clip is what shows before
   Play (the idle is a good choice). If the run clip moves forward by itself (a Mixamo download
   without In Place), set the Animator's **Root Motion** to **Report Only**: it then runs in place
   and this system does the moving (else it springs back each time round, a stutter).
3. A **Camera** on an object of its own at the top of the Hierarchy, named **Player Camera** (not under
   the player, which turns as it runs).
4. Play: the system locks the cursor (Esc gives the mouse back to the editor; a click in the Scene
   takes it again).

When something comes between the player and the camera, the camera jumps in front of it at once
(no frame looking through a wall), and once the way is clear it eases back out over about 0.4 s (no
bouncing as it brushes past things). The wheel's zoom eases the same way in and out (0.15 s). The
player gets up to speed and stops over a moment (Acceleration; 0 for at once), so the idle eases
into the run. It goes where the keys say at once, and its body turns to catch up, fast at first and
easing in (Turn Sharpness: 10 makes half of any turn in about 0.07 s; more is snappier), so it answers
the keys without a wait; in a sharp turn the feet slide a little for a moment. With only an idle and a run, the feet slide a little at the
speeds between (half the run's stride at half its speed): a walk clip in the blend fixes that. The
blend's value (the speed) is eased by the Animator over 0.15 s (Blend's last argument), so a sudden
stop against a wall still blends rather than snapping to the idle. The
camera is a second system, run after the physics step has moved the player (`Phase::AfterGameplay`),
so it follows where the player is shown this frame: placed from the same system as the moving, it
would trail a frame behind and stutter whenever the frame rate dips. Five rays make a thick one, keeping the camera 0.3 m (`radius`)
from what it meets; they start inside the player's capsule, which a ray doesn't see from inside, so
the player never blocks its own camera. Thin things (a
railing, grass) have no Colliders or are passed by the ray.

```cpp
#include <rayengine/RayEngine.h>

#include <algorithm>
#include <cmath>

// A third-person player, on an object with a Character; its model (with an Animator) hangs under it,
// and the camera is an object of its own, named Player Camera, with a Camera.
struct ThirdPerson
{
    ray::ClipRef idle;
    ray::ClipRef walk;              // None: Shift does nothing, and idle blends straight into run
    ray::ClipRef run;
    float walkSpeed = 1.5f;         // metres a second; the walk clip's own speed (held Shift walks)
    float runSpeed = 5.f;           // metres a second; the run clip's own speed, so the feet don't slide
    float acceleration = 40.f;      // metres a second, each second: how quickly it gets up to speed and stops (0: at once)
    float jumpSpeed = 5.f;
    float turnSharpness = 10.f;     // how quickly the body turns to face the way it's going: more is snappier (10: half a turn's angle in 0.07 s)
    float mouseDegreesPerPixel = 0.15f;
    float stickDegreesPerSecond = 150.f;   // a controller's right stick all the way
    float cameraDistance = 4.f;     // metres behind the point it circles
    float cameraHeight = 1.6f;      // that point, above the feet
    float yaw = 0.f;                // (not listed: the system's own)
    bool cursorLocked = false;      // (not listed: the system's own)
    float pitch = 15.f;             // degrees down
    float zoom = 0.f;               // where the wheel put it
    float zoomNow = 0.f;            // eased towards it
    float zoomSpeed = 0.f;
    float facing = 0.f;
    float heading = 0.f;            // degrees: the way it's moving (where the keys last said)
    float fallSpeed = 0.f;
    float speed = 0.f;              // along the ground, as it's moving now
    float cameraNow = -1.f;         // how far the camera is now (below 0: not placed yet)
    float cameraSpeed = 0.f;
    bool pulledIn = false;          // something came between: easing back out once it's clear
    ray::Object camera;
};

// Eases `now` towards `target` over about `seconds`, starting and stopping gently (`speed` keeps its
// pace from frame to frame); a spring that doesn't overshoot.
float EaseTowards(float now, float target, float& speed, float seconds, float delta)
{
    const float omega = 2.f / seconds;
    const float x = omega * delta;
    const float slow = 1.f / (1.f + x + 0.48f * x * x + 0.235f * x * x * x);
    const float change = now - target;
    const float pull = (speed + omega * change) * delta;
    speed = (speed - omega * pull) * slow;
    const float next = target + (change + pull) * slow;
    if ((target - now > 0.f) == (next > target))
    {
        speed = 0.f;
        return target;
    }
    return next;
}
RAY_COMPONENT(ThirdPerson, idle, walk, run, walkSpeed, runSpeed, acceleration, jumpSpeed, turnSharpness, mouseDegreesPerPixel,
    stickDegreesPerSecond, cameraDistance, cameraHeight);

RAY_SYSTEM(ThirdPersonControls, ray::Phase::Gameplay, (ray::Object self, ray::Transform& transform, const ray::Character& character, ThirdPerson& player))
{
    // The mouse turns the view: the cursor locked (hidden and held) as play starts. (Free it for a
    // menu with ray::Input::SetCursor(ray::Cursor::Free).)
    if (!player.cursorLocked)
    {
        ray::Input::SetCursor(ray::Cursor::Locked);
        player.cursorLocked = true;
    }
    // The camera's angles: the mouse (or the right stick, a speed) circles it round the player and
    // tilts it; the wheel zooms.
    // (The mouse only while the cursor is locked: with a menu open and the cursor free, the view stays put.)
    const bool looking = ray::Input::GetCursor() == ray::Cursor::Locked;
    const ray::Vec2 mouse = looking ? ray::Input::MouseMove() : ray::Vec2{};
    const ray::Vec2 stick = ray::Input::RightStick();
    const float stickTurn = player.stickDegreesPerSecond * ray::Time::Delta();
    player.yaw -= mouse.x * player.mouseDegreesPerPixel + stick.x * stickTurn;
    player.pitch = std::clamp(player.pitch + mouse.y * player.mouseDegreesPerPixel - stick.y * stickTurn, -60.f, 70.f);   // (positive: looking down)
    player.zoom = std::clamp(player.zoom - (looking ? ray::Input::Scroll() : 0.f) * 0.5f, 1.5f - player.cameraDistance, 8.f);

    // Walking: WASD or the left stick along the ground, the way the camera looks.
    const ray::Quat look = ray::Quat::AxisAngle(ray::Vec3::Up(), player.yaw);
    const ray::Vec3 forward = look.Rotate(ray::Vec3::Forward());
    const ray::Vec3 right = look.Rotate(ray::Vec3::Right());
    const ray::Vec2 walk = ray::Input::Move();   // never longer than 1; a stick part way, less
    const float pushed = std::sqrt(walk.x * walk.x + walk.y * walk.y);
    const ray::Vec3 move = (forward * walk.y + right * walk.x).Normalized();

    // It goes where the keys say at once, and the body turns to catch up (its front is its +Z): fast
    // at first, easing in to the last few degrees, by the same amount each second at any frame rate.
    if (move.Length() > 0.01f)
    {
        player.heading = std::atan2(move.x, move.z) * 57.2957795f;
        const float left = std::remainder(player.heading - player.facing, 360.f);
        player.facing += left * (1.f - std::exp(-player.turnSharpness * ray::Time::Delta()));
        transform.rotation = ray::Quat::AxisAngle(ray::Vec3::Up(), player.facing);
    }

    // Getting up to speed and stopping over a moment (so the idle eases into the run; Acceleration 0:
    // at once), along the way the keys last said: letting go, it carries on that way as it stops.
    const bool walking = player.walk.Valid() && (ray::Input::Held(ray::Key::LeftShift) || pushed < 0.6f);
    const float wanted = move.Length() < 0.01f ? 0.f : walking ? player.walkSpeed : player.runSpeed;
    const float step = player.acceleration > 0.f ? player.acceleration * ray::Time::Delta() : 1000.f;
    player.speed += std::clamp(wanted - player.speed, -step, step);
    const ray::Vec3 velocity = ray::Quat::AxisAngle(ray::Vec3::Up(), player.heading).Rotate(ray::Vec3::Forward()) * player.speed;

    // Falling and jumping, as the first-person player (on the ground, no pull down a slope).
    if (character.IsGrounded() && player.fallSpeed <= 0.f)
        player.fallSpeed = ray::Input::Pressed(ray::Key::Space) || ray::Input::Pressed(ray::GamepadButton::A) ? player.jumpSpeed : 0.f;
    else
        player.fallSpeed -= 9.81f * ray::Time::Delta();
    character.Move({ velocity.x, player.fallSpeed, velocity.z });

    // Its animation: idle, walk and run by how fast it goes along the ground (its last step's speed: a
    // wall stopping it shows the idle), the speed eased over 0.15 s so a sudden stop doesn't snap.
    const ray::Animator* animator = self.GetInChildren<ray::Animator>();
    if (animator && player.idle.Valid() && player.run.Valid())
    {
        ray::Vec3 velocity = character.Velocity();
        velocity.y = 0.f;
        if (player.walk.Valid())
            animator->Blend({ { player.idle, 0.f }, { player.walk, player.walkSpeed }, { player.run, player.runSpeed } },
                velocity.Length(), 0.25f, 0.15f);
        else
            animator->Blend({ { player.idle, 0.f }, { player.run, player.runSpeed } }, velocity.Length(), 0.25f, 0.15f);
    }
}

// The camera, after the physics step has moved the player (Phase::AfterGameplay): following where the
// player is shown this frame, it doesn't trail a frame behind (a stutter whenever the frame rate dips).
RAY_SYSTEM(ThirdPersonCamera, ray::Phase::AfterGameplay, (ray::Object self, ThirdPerson& player))
{
    // The camera: behind the point it circles. Something coming between them (a wall, the ground, a
    // tree) pulls it in at once, so it never looks through it; once clear, it eases back out.
    if (!player.camera.Valid())
        player.camera = ray::Object::Find("Player Camera");
    if (!player.camera.Valid())
        return;
    const ray::Quat aim = ray::Quat::Euler({ player.pitch, player.yaw, 0.f });
    const ray::Vec3 back = -aim.Rotate(ray::Vec3::Forward());
    const ray::Vec3 centre = self.WorldPosition() + ray::Vec3::Up() * player.cameraHeight;
    // (The wheel's zoom eased the same both ways.)
    player.zoomNow = EaseTowards(player.zoomNow, player.zoom, player.zoomSpeed, 0.15f, ray::Time::Delta());
    const float wanted = player.cameraDistance + player.zoomNow;
    // (A thick ray: one from the centre and four around it, so the camera keeps `radius` from what it
    // meets and doesn't slip past an edge.)
    const float radius = 0.3f;
    const ray::Vec3 across = aim.Rotate(ray::Vec3::Right()) * radius;
    const ray::Vec3 up = aim.Rotate(ray::Vec3::Up()) * radius;
    float clear = wanted;
    for (const ray::Vec3& offset : { ray::Vec3{}, across, -across, up, -up })
        if (const ray::RayHit hit = ray::Physics::Raycast(centre + offset, back, wanted + radius))
            clear = std::min(clear, hit.distance - radius);
    clear = std::max(clear, 0.2f);
    if (player.cameraNow < 0.f || clear < player.cameraNow)
    {
        player.cameraNow = clear;   // in at once (and zooming in, already eased, follows)
        player.cameraSpeed = 0.f;
        player.pulledIn = clear < wanted - 0.01f;
    }
    else if (player.pulledIn)
    {
        player.cameraNow = EaseTowards(player.cameraNow, clear, player.cameraSpeed, 0.4f, ray::Time::Delta());   // out smoothly
        player.pulledIn = player.cameraNow < clear - 0.01f;
    }
    else
        player.cameraNow = clear;   // (zooming out, already eased)
    ray::Transform place;
    place.position = centre + back * player.cameraNow;
    place.rotation = aim;
    player.camera.SetTransform(place);
}
```

### Weather

Five kinds (clear, overcast, rain, a storm, snow), each a row of numbers in the table at the top;
setting **Weather** to another eases the clouds, the fog and the wind over to it, and the ground
follows more slowly: it soaks while it rains and takes far longer to dry. Rain and snow are
Particle Emitters kept over the camera, not across the world. In a storm a light flashes and
thunder follows. It needs no shader of yours: the wet ground and the lying snow are the engine's
Weather effect (`docs/shaders.md`, "Surface effects"), whose **Wetness** and **Snow** this turns.

**Or let the editor do it:** Hierarchy > Create > Recipes > **Weather** writes this code into `Assets/Code`
if it isn't there and makes a Weather object with its Rain, Snow and Lightning under it, each
dragged into its field; **Atmosphere** is filled in too when the scene has an object with Clouds.

By hand:
1. The object with the Sky and the Fog needs a **Surface Effect** (its Shader is Weather), **Clouds**,
   **Fog** and **Wind**. A new project's **Atmosphere** and Create > Atmosphere have them all; add
   what an older one lacks.
2. An empty object with this **Weather** component; drag that object into its **Atmosphere**.
3. Rain: an object with a **Particle Emitter**, turned upside down (Rotation X 180: an emitter
   gives off along its up) so it rains downwards: Radius 18, Speed 13, Spread 3, Lifetime 1.6, and
   in its shader's settings Start Size and End Size 0.03, Stretch 0.07, Brightness 0.3. Thinner
   streaks than about 3 cm vanish at a low rendering resolution. Drag it into **Rain**. The same,
   slow and drifting, into **Snow**. Their Rate is set for you while playing.
4. Lightning: an object with a **Point Light**, a few hundred metres up, into **Lightning**; a
   thunder sound into **Thunder**. Both can be left empty.
5. Change **Weather** (0 to 4) from your own code, or in the Inspector while playing.

```cpp
#include <rayengine/RayEngine.h>
#include <cmath>

// What each weather looks like: change these to taste.
struct WeatherLook
{
    float cumulus;       // the Clouds' Cumulus Amount: separate clouds
    float cover;         // the Clouds' Stratocumulus Amount: the grey sheet
    float fogDistance;   // the Fog's Attenuation Distance, metres: less is thicker
    float wind;          // the Wind's Strength
    float rain, snow;    // how hard each falls, 0 to 1 of its rate
    float wet, lying;    // what the ground heads for: the Surface Effect's Wetness and Snow
};
static const WeatherLook kWeather[5] = {
    { 0.25f, 0.1f, 400.f, 2.f, 0.f, 0.f, 0.f, 0.f },    // 0 clear
    { 0.5f, 0.9f, 200.f, 4.f, 0.f, 0.f, 0.f, 0.f },     // 1 overcast
    { 0.6f, 1.f, 90.f, 6.f, 0.6f, 0.f, 1.f, 0.f },      // 2 rain
    { 0.9f, 1.f, 60.f, 14.f, 1.f, 0.f, 1.f, 0.f },      // 3 storm
    { 0.4f, 1.f, 70.f, 3.f, 0.f, 1.f, 0.f, 1.f },       // 4 snow
};

// Weather that changes smoothly from one kind to the next.
struct Weather
{
    int weather = 0;                    // what it is turning into: 0 clear, 1 overcast, 2 rain, 3 storm, 4 snow
    ray::Object atmosphere;             // the object with the Surface Effect, the Clouds, the Fog and the Wind, dragged in
    float changeSeconds = 30.f;         // how long the sky, the fog and the wind take to change
    float soakSeconds = 60.f;           // how long rain takes to soak the ground, or snow to settle
    float drySeconds = 300.f;           // how long the ground takes to dry, or the snow to melt
    ray::Object rain;                   // an object with a Particle Emitter: the rain, dragged in
    ray::Object snow;                   // the same for the snow
    float rainRate = 8000.f;            // particles a second in a storm
    float snowRate = 1500.f;
    float fallHeight = 12.f;            // metres above the camera the rain and snow fall from
    ray::Object lightning;              // an object with a Point Light, high over the scene: it flashes in a storm
    float lightningIntensity = 20000.f;
    ray::SoundRef thunder;
    bool started = false;               // (from here on not listed: the system's own)
    int shown = 0;
    float blend = 1.f;
    WeatherLook from = {}, now = {};
    float wetness = 0.f, lying = 0.f;
    float nextFlash = 5.f, flash = 0.f, thunderIn = 0.f;
};
RAY_COMPONENT(Weather, weather, atmosphere, changeSeconds, soakSeconds, drySeconds, rain, snow, rainRate, snowRate, fallHeight,
    lightning, lightningIntensity, thunder);

RAY_SYSTEM(TurnTheWeather, ray::Phase::Gameplay, (Weather& weather))
{
    const ray::Object sky = weather.atmosphere;   // (not dragged in: only the rain, the snow and the lightning)
    const float dt = ray::Time::Delta();
    const int wanted = ray::Clamp(weather.weather, 0, 4);
    if (!weather.started)
    {
        weather.started = true;
        weather.shown = -1;   // (so the first frame sets everything)
        weather.from = weather.now = kWeather[wanted];
        weather.wetness = sky.ShaderValue("SurfaceEffect", "Wetness");   // as the scene has them
        weather.lying = sky.ShaderValue("SurfaceEffect", "Snow");
    }
    if (wanted != weather.shown)
    {
        weather.from = weather.now;
        weather.blend = weather.shown < 0 ? 1.f - 1e-3f : 0.f;
        weather.shown = wanted;
    }

    // The sky, the fog and the wind ease from what they were to the new weather's. Set only while they
    // change: the clouds are drawn again each time their settings do.
    if (weather.blend < 1.f)
    {
        weather.blend = ray::Clamp01(weather.blend + dt / ray::Clamp(weather.changeSeconds, 0.1f, 100000.f));
        const float t = ray::SmoothStep(weather.blend);
        const WeatherLook& a = weather.from;
        const WeatherLook& b = kWeather[wanted];
        weather.now = { ray::Lerp(a.cumulus, b.cumulus, t), ray::Lerp(a.cover, b.cover, t), ray::Lerp(a.fogDistance, b.fogDistance, t),
            ray::Lerp(a.wind, b.wind, t), ray::Lerp(a.rain, b.rain, t), ray::Lerp(a.snow, b.snow, t), ray::Lerp(a.wet, b.wet, t),
            ray::Lerp(a.lying, b.lying, t) };
        sky.SetShaderValue("Clouds", "CumulusAmount", weather.now.cumulus);
        sky.SetShaderValue("Clouds", "StratocumulusAmount", weather.now.cover);
        if (ray::HeightFog* fog = sky.Get<ray::HeightFog>())
            fog->attenuationDistance = weather.now.fogDistance;
        if (ray::Wind* wind = sky.Get<ray::Wind>())
            wind->strength = weather.now.wind;
    }

    // The ground follows slowly: it soaks while it rains and takes far longer to dry; snow the same.
    const float wetBefore = weather.wetness, lyingBefore = weather.lying;
    const float soak = dt / ray::Clamp(weather.soakSeconds, 0.1f, 100000.f), dry = dt / ray::Clamp(weather.drySeconds, 0.1f, 100000.f);
    weather.wetness = ray::MoveTowards(weather.wetness, weather.now.wet, weather.now.wet > weather.wetness ? soak : dry);
    weather.lying = ray::MoveTowards(weather.lying, weather.now.lying, weather.now.lying > weather.lying ? soak : dry);
    if (weather.wetness != wetBefore)
        sky.SetShaderValue("SurfaceEffect", "Wetness", weather.wetness);
    if (weather.lying != lyingBefore)
        sky.SetShaderValue("SurfaceEffect", "Snow", weather.lying);

    // Rain and snow fall round the camera only: a box of particles that goes where it goes.
    const ray::Vec2 size = ray::Picture::Size();
    const ray::PictureRay eye = ray::Picture::RayAt({ size.x * 0.5f, size.y * 0.5f });
    if (ray::ParticleEmitter* emitter = weather.rain.Get<ray::ParticleEmitter>())
    {
        emitter->rate = weather.rainRate * weather.now.rain;
        if (eye)
            weather.rain.SetWorldPosition(eye.from + ray::Vec3::Up() * weather.fallHeight);
    }
    if (ray::ParticleEmitter* emitter = weather.snow.Get<ray::ParticleEmitter>())
    {
        emitter->rate = weather.snowRate * weather.now.snow;
        if (eye)
            weather.snow.SetWorldPosition(eye.from + ray::Vec3::Up() * weather.fallHeight);
    }

    // A storm: every few seconds a flash (a quarter of a second, flickering), and its thunder after.
    if (wanted == 3 && weather.blend >= 1.f)
    {
        weather.nextFlash -= dt;
        if (weather.nextFlash <= 0.f)
        {
            weather.nextFlash = ray::Random::Range(4.f, 15.f);
            weather.flash = 1.f;
            weather.thunderIn = ray::Random::Range(0.3f, 3.f);
        }
    }
    weather.flash = ray::Clamp01(weather.flash - dt * 4.f);
    if (ray::PointLight* light = weather.lightning.Get<ray::PointLight>())
        light->intensity = weather.lightningIntensity * weather.flash * (std::sin(weather.flash * 40.f) > 0.f ? 1.f : 0.3f);
    if (weather.thunderIn > 0.f)
    {
        weather.thunderIn -= dt;
        if (weather.thunderIn <= 0.f)
            ray::Sound::Play(weather.thunder);
    }
}
```

What it doesn't do: rain falls through roofs (switch the Rain's emitter off from a trigger where
it matters), and everything is as wet indoors as out unless its material has **Ignore Surface
Effect** ticked. The lightning is a flash, not a bolt. There is no sound of rain. Nothing decides
when the weather changes: set **Weather** from your game's own code (at random now and then, by
place, by the story). The clouds are drawn again on every frame their amounts change (the half
minute of a change, by default): see the Stats' sky rows if a change of weather costs frames. With
the day and night recipe ("The engine's components"), both run side by side: this one doesn't touch
the sun.

### Ripples from the game, and something that floats

The shader guide's pool (`docs/shaders.md`, "Compute shaders", "A recipe: ripples on a pool"), joined to
the game: the player leaves ripples where it wades, and a toy boat rides them. The water runs on the
graphics card; the code tells it where the player is (`SetValue`) and reads its height back (`ReadBack`,
a few frames old, so nothing waits).

1. Set up the pool as that recipe says: its Compute Pass (**Ripples**) on the pool.
2. Add **RippleWalker** to the pool and drag the player into its **Walker**.
3. Add **FloatOnRipples** to a boat lying on the pool and drag the pool into its **Pool**.

```cpp
#include <rayengine/RayEngine.h>

// On the pool, beside its Compute Pass (the shader guide's Ripples): `walker` leaves ripples where it
// moves through the water.
struct RippleWalker
{
    ray::Object walker;                 // what makes the ripples: the player, dragged in
    float depth = 0.05f;                // how hard it pushes the water down
    float width = 0.3f;                 // metres
    float reach = 1.f;                  // metres above or below the water it still touches it
    ray::Vec3 last;                     // (from here on not listed: the system's own)
};
RAY_COMPONENT(RippleWalker, walker, depth, width, reach);

RAY_SYSTEM(MakeRipples, ray::Phase::Gameplay, (ray::Object self, const ray::ComputePass& water, RippleWalker& ripples))
{
    // From the pool's middle to the walker, and how far it went since the last frame.
    const ray::Vec3 at = ripples.walker.WorldPosition() - self.WorldPosition();
    const bool moved = (at - ripples.last).Length() > 0.001f;
    ripples.last = at;
    const bool wading = ripples.walker.Valid() && moved && at.y < ripples.reach && at.y > -ripples.reach;
    water.SetValue("Poke", wading ? ripples.depth : 0.f);
    if (wading)
    {
        water.SetValue("PokeX", at.x);
        water.SetValue("PokeZ", at.z);
        water.SetValue("PokeSize", ripples.width);
    }
}

// On anything that should float: it rides the ripples of `pool` up and down.
struct FloatOnRipples
{
    ray::Object pool;                   // the object with the Compute Pass, dragged in
    float height = 0.f;                 // metres above the still water
    float lift = 0.5f;                  // metres up or down for a ripple 1 high
    float smoothing = 8.f;              // higher follows quicker
};
RAY_COMPONENT(FloatOnRipples, pool, height, lift, smoothing);

RAY_SYSTEM(RideRipples, ray::Phase::Gameplay, (ray::Object self, const FloatOnRipples& floats))
{
    const ray::ComputePass* water = floats.pool.Get<ray::ComputePass>();
    if (!water)
        return;
    // The water's height where this is, as it was a few frames ago (nothing yet: the first frames).
    const ray::ComputeRead heights = water->ReadBack("RippleHeight");
    if (!heights)
        return;
    const ray::Vec3 middle = floats.pool.WorldPosition();
    const float size = ray::Clamp(water->Value("Size"), 0.1f, 1000.f);
    ray::Vec3 place = self.WorldPosition();
    const ray::Vec2 uv = { (place.x - middle.x) / size + 0.5f, (place.z - middle.z) / size + 0.5f };
    const float wanted = middle.y + floats.height + heights.Sample(uv) * floats.lift;
    place.y = ray::Lerp(place.y, wanted, ray::Clamp01(floats.smoothing * ray::Time::Delta()));
    self.SetWorldPosition(place);
}
```

The boat has no Rigidbody here (it is moved by the code). One walker for each pool: the shader has one
Poke. For more, give the shader more Poke settings and loop over them.

### Guards that see the player

Up to 64 guards, each seeing its target only when nothing is in the way, with every look traced on the
graphics card against the scene as it is drawn (things with no Collider too). For a guard or two,
`ray::Physics::Raycast` is simpler and answers at once; this is for many, or for hiding behind things
physics doesn't know. An answer is two or three frames old.

1. Make a shader file from the shader guide's **Line Of Sight** (`docs/shaders.md`, "A recipe: line of
   sight for a crowd").
2. An empty object with a **Compute Pass** using it (**When** as it is, Before Rendering), and **Sight**
   on the same object.
3. **Guard** on each guard: drag that object into its **Sight**, and the player into its **Target**.
4. Play, select a guard, and watch **Sees** in the Inspector as the player goes behind a wall. A line from
   its eyes to the player is green when it sees, red when something is in the way. No line: it isn't looking.
   The player is farther than **Range** or not in front of it (its front is +Z), its **Sight** or **Target** is
   empty, or the object with Sight has no Sight component.

```cpp
#include <rayengine/RayEngine.h>

// One end of a look, as the shader's uint4 buffers hold it: a place, and the object there.
struct LookPoint
{
    ray::Vec3 at;
    uint32_t object = 0;                // ray::Object::ShaderId; 0: nobody
};

// On the object with the Compute Pass (the shader guide's Line Of Sight): gathers every guard's look,
// sends them together, and hands the answers back.
struct Sight
{
    static constexpr int kMost = 64;    // as many as the shader's buffers hold
    float targetHeight = 1.2f;          // metres above a target's place: its chest
    int count = 0;                      // (from here on not listed: the systems' own)
    LookPoint from[kMost];
    LookPoint to[kMost];
};
RAY_COMPONENT(Sight, targetHeight);

// On each guard.
struct Guard
{
    ray::Object sight;                  // the object with Sight, dragged in
    ray::Object target;                 // who it looks for: the player, dragged in
    float eyeHeight = 1.6f;             // metres above its place
    float range = 20.f;                 // metres
    float angle = 110.f;                // degrees, all it sees from side to side
    bool sees = false;                  // whether it sees its target now (watch it in the Inspector)
};
RAY_COMPONENT(Guard, sight, target, eyeHeight, range, angle, sees);

// First, the answers that have arrived: to looks of a few frames ago.
RAY_SYSTEM(AnswerSight, ray::Phase::Input, (const ray::ComputePass& pass, const Sight& sight))
{
    const ray::ComputeRead seen = pass.ReadBack("Seen");
    for (int i = 0; i < seen.width; ++i)
        if (Guard* guard = ray::Object::FromShaderId(uint32_t(seen.WholeAt(i, 0, 0))).Get<Guard>())
            guard->sees = seen.WholeAt(i, 0, 1) != 0;
}

// Then each guard asks, if its target is near enough and in front of it.
RAY_SYSTEM(LookForTarget, ray::Phase::Gameplay, (ray::Object self, Guard& guard))
{
    Sight* sight = guard.sight.Get<Sight>();
    const ray::Vec3 eye = self.WorldPosition() + ray::Vec3::Up() * guard.eyeHeight;
    const ray::Vec3 chest = guard.target.WorldPosition() + ray::Vec3::Up() * (sight ? sight->targetHeight : 0.f);
    const ray::Vec3 way = chest - eye;
    const float inFront = ray::Dot(way.Normalized(), self.WorldRotation().Rotate(ray::Vec3::Forward()));
    if (!sight || !guard.target.Valid() || way.Length() > guard.range || inFront < std::cos(guard.angle * 0.5f * 3.14159265f / 180.f))
    {
        guard.sees = false;
        return;
    }
    // Drawn while playing in the editor: green when it sees, red when something is in the way.
    ray::Debug::Line(eye, chest, guard.sees ? ray::Color{ 0.f, 1.f, 0.f } : ray::Color{ 1.f, 0.f, 0.f });
    if (sight->count < Sight::kMost)
    {
        sight->from[sight->count] = { eye, self.ShaderId() };
        sight->to[sight->count] = { chest, guard.target.ShaderId() };
        ++sight->count;
    }
}

// Last, all of them are sent (the places nobody took this frame say so: nobody).
RAY_SYSTEM(SendLooks, ray::Phase::AfterGameplay, (const ray::ComputePass& pass, Sight& sight))
{
    for (int i = sight.count; i < Sight::kMost; ++i)
        sight.from[i] = sight.to[i] = LookPoint();
    pass.Write("LookFrom", sight.from, Sight::kMost);
    pass.Write("LookTo", sight.to, Sight::kMost);
    sight.count = 0;
}
```

`guard.sees` is then a switch like any other: give the guard a [Nav Agent](#an-enemy-that-finds-its-way)
and set its destination while it's on. A guard's eyes look along its front (+Z).

### Animate a character by how it moves

A character that stands, walks and runs as it moves, and falls when in the air: the blend follows its
speed, so walking slowly shows mostly the walk, and speeding up mixes in the run with the feet kept
in step. Set it up in the editor:

1. The character's model (its skinned mesh, made into a prefab from its file) with an **Animator**
   (Add Component). Its Clip is what shows before Play; this system takes over when Play starts.
2. On the object with the **Character** (the model can hang under it; `GetInChildren<ray::Animator>()`
   finds an Animator below), this **Animate By Movement** component, with the Idle, Walk, Run and Fall clips picked in
   the Inspector (drop a file of animations on a field for its first clip).
3. Set Walk Speed and Run Speed to the speeds the clips were made for (a walk is about 1.5 metres a
   second, a run 4 to 6), so the feet don't slide. Moved by the first-person player above, or any
   code that moves the Character.

```cpp
#include <rayengine/RayEngine.h>

// Animates a character by how it moves: idle, walk and run blended by its speed, a fall clip in the air.
// On the object with the Character; its Animator can be on it or on the model under it.
struct AnimateByMovement
{
    ray::ClipRef idle;
    ray::ClipRef walk;
    ray::ClipRef run;
    ray::ClipRef fall;              // in the air (a jump, a drop); None: the blend goes on
    float walkSpeed = 1.5f;         // metres a second the walk clip is made for
    float runSpeed = 5.f;           // and the run clip
    float airTime = 0.f;            // (not listed: the system's own)
};
RAY_COMPONENT(AnimateByMovement, idle, walk, run, fall, walkSpeed, runSpeed);

RAY_SYSTEM(AnimateCharacters, ray::Phase::AfterGameplay, (ray::Object self, const ray::Character& character, AnimateByMovement& clips))
{
    const ray::Animator* animator = self.GetInChildren<ray::Animator>();   // (on the model under it)
    if (!animator)
        return;

    // In the air for more than a moment (not a step down a stair): falling.
    clips.airTime = character.IsGrounded() ? 0.f : clips.airTime + ray::Time::Delta();
    if (clips.airTime > 0.15f && clips.fall.Valid())
    {
        animator->CrossFade(clips.fall, 0.2f);
        return;
    }

    // On the ground: standing, walking and running, blended by how fast it goes along the ground.
    ray::Vec3 velocity = character.Velocity();
    velocity.y = 0.f;
    animator->Blend({ { clips.idle, 0.f }, { clips.walk, clips.walkSpeed }, { clips.run, clips.runSpeed } }, velocity.Length());
}
```

### Walk in every direction (2D blends)

`Blend2D` places each clip at a point, x and y, and mixes the clips around the point it's given: at a
clip's own point, that clip alone; between clips, the nearest mixed, each at the same point of its
cycle so the feet stay in step. Its usual use is a character that walks in every direction while it
faces one way (aiming, or a camera that turns the body with it), by how fast it goes to its right (x)
and ahead (y). Moving forward and to the right at once mixes the forward and the right walk; past
the outermost clip, that clip alone (sped up or slowed down only if your code calls `SetSpeed`). Add
clips further out for running in every direction (`{ runForward, 0, 5 }` and so on). Blend's and
Blend2D's last argument eases the value over that many seconds (95% of the way), so a sudden change
of direction mixes over a moment instead of snapping; 0 (the default) uses it as given.

```cpp
#include <rayengine/RayEngine.h>

// Walks in every direction while facing one way (aiming, a lock-on): the velocity, seen from the
// character, picks among a forward, a backward and two sideways walks. On the object with the Character.
struct StrafeByMovement
{
    ray::ClipRef idle;
    ray::ClipRef forward;
    ray::ClipRef back;
    ray::ClipRef left;
    ray::ClipRef right;
    float walkSpeed = 2.f;          // metres a second the walks are made for
};
RAY_COMPONENT(StrafeByMovement, idle, forward, back, left, right, walkSpeed);

RAY_SYSTEM(StrafeCharacters, ray::Phase::AfterGameplay, (ray::Object self, const ray::Character& character, StrafeByMovement& clips))
{
    const ray::Animator* animator = self.GetInChildren<ray::Animator>();
    if (!animator)
        return;
    // How fast it goes ahead and to its right, as the body faces.
    const ray::Quat facing = self.GetTransform().rotation;
    const ray::Vec3 velocity = character.Velocity();
    const float ahead = ray::Dot(velocity, facing.Rotate(ray::Vec3::Forward()));
    const float toRight = ray::Dot(velocity, facing.Rotate(ray::Vec3::Right()));
    const float s = clips.walkSpeed;
    animator->Blend2D({ { clips.idle, 0.f, 0.f }, { clips.forward, 0.f, s }, { clips.back, 0.f, -s },
                         { clips.right, s, 0.f }, { clips.left, -s, 0.f } },
        toRight, ahead, 0.25f, 0.1f);
}
```

Play, CrossFade and Blend can be called every frame: asking for what already plays changes nothing.
A clip can also be named as the mesh Inspector lists it (`animator.Play("Run")`), by its file's name
for a file of one clip, or as `"Characters/Hero.fbx#Run"`. More in the reference's
[Animator](#animator-animatorh).

### An enemy that finds its way

Walking straight at the player ([above](#stun-enemies-for-a-while-components-added-and-taken-off))
stops at the first wall. **Navigation** finds the way round: the engine works out where a character
can walk from the scene's Colliders and Terrains (floors, stairs, ramps, doorways it fits through),
and a **Nav Agent** component walks its object there. Turn navigation on for the project first
(**View > Navigation > Use Navigation**; the window also shows the walkable ground, and holds the
agent types: how wide and tall the things that walk are). Then give the enemy a **Character**, a
**Nav Agent** (Add Component > Physics) and this:

```cpp
#include <rayengine/RayEngine.h>

// An enemy that goes after its target (dragged in: the player), round walls and up stairs. On an object
// with a Nav Agent (and a Character, to walk as one). The project needs navigation on: View >
// Navigation > Use Navigation.
struct Hunter
{
    ray::Object target;
};
RAY_COMPONENT(Hunter, target);

RAY_SYSTEM(HuntTarget, ray::Phase::Gameplay, (const ray::NavAgent& agent, const Hunter& hunter))
{
    // Told every frame: the Nav Agent keeps its path while the target has barely moved.
    if (hunter.target.Valid())
        agent.SetDestination(hunter.target.WorldPosition());
}
```

That is all the code: the Nav Agent finds the path, keeps it as the player moves, walks the Character
along it (its **Speed**, **Acceleration** and **Stopping Distance** are in the Inspector), turns to
face the way it goes, and steers round other Nav Agents (and crates, barrels and the player), so ten
enemies don't pile into one spot.
While playing in the editor with View > Navigation open, each agent's path ahead is drawn in the
Scene panel. What an enemy does is still this code's: read `agent.Arrived()` to attack,
`agent.PathBlocked()` to give up (the target is somewhere it can't reach: it walks as near as it
can), call `agent.Stop()` to stand.

The ground follows the scene: switch a door's object off (or destroy a wall, or spawn a bridge:
anything with a Collider and no Rigidbody) and a fraction of a second later the path goes that way.
Things with a Rigidbody aren't ground: agents steer round them where they meet them, but a doorway a
crate blocks stays blocked.

In a big scene the ground is worked out over the first seconds of play, nearest the camera first
(`ray::Navigation::Ready()` says when it's all there): until then `SetDestination` to far ground
returns false. A second agent type (a wide monster) is the Nav Agent's **Agent Type**. For a path
without a Nav Agent (to count its length, to draw it), `ray::Navigation::FindPath(from, to)` gives
its corners.

### An animal that wanders

`ray::Navigation::RandomPointNear(center, radius, point)` picks a place to go, among the ground that
can be walked to from `center`: an animal, a villager, a guard with nothing to do.

```cpp
#include <rayengine/RayEngine.h>

// An animal that wanders: it walks to a place picked at random near where it started, waits, and picks
// another. On an object with a Nav Agent (and a Character).
struct Wanderer
{
    float radius = 10.f;            // metres from where it started
    float waitSeconds = 3.f;        // how long it stands at each place
    bool started = false;           // (not listed: the system's own)
    ray::Vec3 home;
    float wait = 0.f;
};
RAY_COMPONENT(Wanderer, radius, waitSeconds);

RAY_SYSTEM(WanderAbout, ray::Phase::Gameplay, (const ray::Transform& transform, const ray::NavAgent& agent, Wanderer& wanderer))
{
    if (!wanderer.started)
    {
        wanderer.started = true;
        wanderer.home = transform.position;
    }
    if (agent.HasDestination())
        return;   // (on its way)
    wanderer.wait -= ray::Time::Delta();
    if (wanderer.wait > 0.f)
        return;
    // Somewhere new, among the ground it can walk to; then it waits there. (No place yet, the ground
    // still being worked out: it asks again after the wait.)
    ray::Vec3 place;
    if (ray::Navigation::RandomPointNear(wanderer.home, wanderer.radius, place))
        agent.SetDestination(place);
    wanderer.wait = wanderer.waitSeconds;
}
```

### Your own movement under a Nav Agent

With its **Drive Character** off a Nav Agent only works out the way: `agent.DesiredVelocity()` is
how it wants to move this frame, and code moves the object. So the same movement code can serve the
player and everything else, and a game's own rules (a sprint, a stagger, mud) sit in one place.

```cpp
#include <rayengine/RayEngine.h>

// Moves a Character the way its Nav Agent wants to go, by this code rather than the Nav Agent's own
// (its Drive Character off): the place for a game's own movement (a sprint, a stagger, a slow in mud).
struct WalksByCode
{
    float slowed = 1.f;             // 1: as fast as the Nav Agent wants; 0.5: half
    float fallSpeed = 0.f;          // (not listed: the system's own)
};
RAY_COMPONENT(WalksByCode, slowed);

RAY_SYSTEM(WalkByCode, ray::Phase::Gameplay, (const ray::NavAgent& agent, const ray::Character& character, WalksByCode& walk))
{
    const ray::Vec3 want = agent.DesiredVelocity() * walk.slowed;
    walk.fallSpeed = character.IsGrounded() ? 0.f : walk.fallSpeed - 9.81f * ray::Time::Delta();
    character.Move({ want.x, walk.fallSpeed, want.z });
}
```

## Setting up

You need Visual Studio with its C++ workload ("Desktop development with C++" in the Visual Studio Installer). The editor
finds it by itself, including an editor unzipped from a shared build; without it, the Console says what to install and
the scene runs on without the project's code.

1. **Explorer > right-click a folder > Create > Component** makes a new file there with a component and its system
   ready to fill in, named as you ask (`Health` makes `Health.cpp`, `struct Health` and `UpdateHealth`), and opens it.
   Code lives in `Assets` with everything else, in whatever folders suit you: every `.cpp` and `.h` file there is
   built together. (Not in a folder whose name ends in `~` or starts with a dot.) A new project has none.
2. **Right-click a code file (or Assets) > Open in Visual Studio** opens all the project's code with the engine's
   headers set up, so autocomplete knows `ray::` and everything in it. Make new files in the Explorer, not in Visual
   Studio, which would put them in the project's `Cache`.
3. **Building happens by itself.** The editor builds the code when it opens the project (before
   the scene loads, so your components are known when it does), and again whenever you save a code
   file: a few seconds later the new code is running in the editor. **Build Code** (the same
   right-click menu) does the same by hand; a code file's Inspector says whether the code is loaded. See [Changing code while the editor runs](#changing-code-while-the-editor-runs).

To use a header from another folder, write its path from Assets: `#include "Player/Health.h"`. An add-on's
code (`docs/assets.md`, "Add-ons") is built together with yours, and its headers are found the same way.

### Working with a coding agent

A coding agent (one that reads and writes files in a folder and runs commands) can write a
project's code. Open it on the project's folder; it finds **`AGENTS.md`** there (new projects come
with it; for an older project, copy one from a new project): where this guide and the
headers are, the rules for code in one list, and how to check its work. Its last section has this
machine's paths, kept current by the editor.

The agent checks its code builds without the editor's help:

```
RayEngine --build-code --project <the project's folder>
```

builds the code exactly as the editor does (in `Cache/Code/Check`, so an open editor isn't
disturbed), prints the compiler's messages, and lists the components and systems the code has.
Exit code 0: built and loaded; 1: errors (the messages say where); 2: the project has no code. No
window or GPU is needed. Once it builds, save it (the editor loads it a moment later) and press
Play. Setting up the scene (adding the agent's components to objects) is yours in the Inspector,
the agent saying exactly what to add, or the agent's own if you let it connect to the editor
(Help > Connect an Agent; [the editor guide's "Agents"](editor.md#agents)).

The build goes into the project's `Cache/Code/` folder (not kept in version control; the editor
makes it again). If a build fails when the project opens, the last build that worked is used, with
a warning.

### Changing code while the editor runs

Save a `.cpp` or `.h` file (or add, rename or delete one) and the editor, about half a second
later, builds the code in the background (the Console shows it), then swaps the new code in:

- **What your scene holds is kept.** Every component's values come back as the scene and its
  prefabs say: a field you set in the Inspector keeps its value, a new field starts at its default,
  and a field you renamed starts at its default too (the scene still holds the old name's value,
  unused; renaming it back brings it back).
- **A component you removed from the code** isn't lost from the scene: it's kept in the files, as
  an unknown component, until the code has it again (or you remove it from the objects).
- **A build with errors changes nothing**: the code that was running goes on, and the Console
  says where the errors are. Fix them and save again.
- **While playing**, a rebuild that works stops play first (the Console says so): a running game's
  values can't move from one build's structs to another's. Press Play again.
- Fields the system keeps for itself (not listed in `RAY_COMPONENT`) start at their defaults again.

## A first component and system

An example, `Spin.cpp`, makes things turn. First the data, a component:

```cpp
#include <rayengine/RayEngine.h>

// The data: what a script's public fields would be. Shown in the Inspector, saved, overridable.
struct Spin
{
    float degreesPerSecond = 45.f;
};
RAY_COMPONENT(Spin, degreesPerSecond);
```

`RAY_COMPONENT` names the struct and lists the fields the editor should know about. `45.f` is the
value a new Spin starts with. Then the code, a system:

```cpp
#include <rayengine/RayEngine.h>

// The code: runs every frame while playing, once for every object with a Spin (and a Transform,
// which every object has).
RAY_SYSTEM(SpinThings, ray::Phase::Gameplay, (ray::Transform& transform, const Spin& spin))
{
    transform.Rotate(ray::Vec3::Up(), spin.degreesPerSecond * ray::Time::Delta());
}
```

Read it as: *"SpinThings, during gameplay, for every object with a Transform and a Spin: turn it
around its up axis by its speed times the frame's time."* The parameters say what the system needs:
`ray::Transform&` (it changes where the object is, so no `const`) and `const Spin&` (it only reads
the speed). Multiplying by `ray::Time::Delta()`, the seconds since the last frame, makes it turn
45 degrees a second whatever the frame rate.

To try it: select an object in the scene, **Add Component > Spin**, press **Play**. It turns. Stop,
change **Degrees Per Second** in the Inspector, play again. Put Spin on a prefab and every instance
turns; override the speed on one instance and that one turns at its own speed.

## From scripts to components and systems

If you've written scripts on objects (a class with fields and an Update, attached to an object),
this is the one idea that changes: **the data and the code come apart.**

- A script is data and code together, one copy on each object.
- Here the **data is a component** (a plain struct, on each object that has it), and the **code is a
  system** (one function, run every frame for every object that has the components it asks for).

The same object turning, both ways. As a script (in the usual style, not code for this engine):

```text
class Turner : Script
{
    public float degreesPerSecond = 90;

    void Update()
    {
        transform.Rotate(up, degreesPerSecond * deltaTime);
    }
}
```

As a component and a system:

```cpp
#include <rayengine/RayEngine.h>

struct Turner
{
    float degreesPerSecond = 90.f;
};
RAY_COMPONENT(Turner, degreesPerSecond);

RAY_SYSTEM(Turn, ray::Phase::Gameplay, (ray::Transform& transform, const Turner& turner))
{
    transform.Rotate(ray::Vec3::Up(), turner.degreesPerSecond * ray::Time::Delta());
}
```

The fields moved into the struct; Update became the system; `transform` and the script's own fields
became the system's parameters. Put a Turner on a hundred objects and the system runs a hundred
times a frame, once for each, with that object's Transform and Turner: there's no Update per object,
just one job done across all of them.

### The same ideas, side by side

| With scripts | Here | Why it's different |
| --- | --- | --- |
| A script class on an object | A component (the data) and one or more systems (the code) | Data and code apart: systems are small, and any mix of components works on an object |
| The script's public fields | The component's fields listed in `RAY_COMPONENT` (shown, saved, overridable) | The same idea |
| The script's private fields | The component's fields not listed (kept on each object, not shown or saved) | Memory per object still lives on the object, in its component |
| `this`, the object the script is on | The components in the system's line, or `ray::Object self` for the object itself | A system is handed what it works on |
| Update | A system | One function for every object that fits, not one call per script |
| Start | A field the system checks the first time (`started`) | Systems run every frame; there's nothing that runs once yet |
| A class hierarchy (an enemy is a character is a creature) | A set of components: an enemy is an object with Health, Enemy and a Character | Mix and match pieces instead of inheriting: a turret is Health and Turret, no walking |
| An interface ("can be damaged") | A component that says it can: Health | Systems ask for the component, so anything with Health can be hurt |
| A method overridden by each kind of thing | A component for each kind, each with its own system (Walker, Turret) | No overriding: each behaviour is its own small system |
| Calling a method on another object (`player.TakeDamage(10)`) | Writing to its component (`health->damage += 10`); its own system acts on it | Nobody reaches into another's code: they change data, and the owner's system decides what it means |
| An event or callback (entering a trigger, a click) | Data a system looks at each frame (`ray::Physics::Contacts()`, later a button's `Clicked()`) | Nothing calls you: you look |
| A coroutine, a timer, "do this in 2 seconds" | A timer field the system counts down | The timer is data, so it's saved, reset on Stop, and visible |
| A manager with a list of all the enemies | A system that asks for Enemy: the engine keeps the list | No lists to keep in step by hand |
| Switching a script off | Switching the object off (`SetActive(false)`: all its systems stop), or a field the system checks | Adding and removing components from code is not there yet |
| A cached reference to another object's component | A `ray::Object` field (dragged in, in the Inspector), and one `Get` at the top of the system | The object is kept; its component is looked up once a frame ([Get once](#pointing-at-other-objects-and-get-once)) |

### A bigger example: an enemy

An enemy that walks to the player and hits them once a second. With a script, that would be one
class: fields, an Update that walks, checks the distance, counts down, and calls the player's
TakeDamage. Here it's a component and two systems, each doing one job; the hit is a number added to
the player's Health, not a call into the player's code. (Player and Health are the guide's: [Pick
things up](#pick-things-up), [Systems talk through data](#systems-talk-through-data).)

```cpp
#include <rayengine/RayEngine.h>

// What an enemy is: the script's fields.
struct Enemy
{
    float speed = 3.f;
    float reach = 1.5f;
    float damagePerHit = 10.f;
    float secondsBetweenHits = 1.f;
    float cooldown = 0.f;   // (not listed: its own timer)
    ray::Object player;     // (not listed: found once, kept)
};
RAY_COMPONENT(Enemy, speed, reach, damagePerHit, secondsBetweenHits);

// One job: walking towards the player. Runs for every enemy.
RAY_SYSTEM(EnemyChases, ray::Phase::Gameplay, (ray::Transform& transform, Enemy& enemy))
{
    if (!enemy.player.Valid())
        enemy.player = ray::Scene::First<Player>();
    if (!enemy.player.Valid())
        return;
    ray::Vec3 toPlayer = enemy.player.Position() - transform.position;
    toPlayer.y = 0.f;
    if (toPlayer.Length() > enemy.reach)
        transform.position = transform.position + toPlayer.Normalized() * enemy.speed * ray::Time::Delta();
}

// Another job: hitting. It doesn't call a function on the player: it adds to the player's Health's
// damage, and the Health system (the guide's ApplyDamage) decides what that means.
RAY_SYSTEM(EnemyAttacks, ray::Phase::Gameplay, (const ray::Transform& transform, Enemy& enemy))
{
    enemy.cooldown -= ray::Time::Delta();
    if (enemy.cooldown > 0.f || !enemy.player.Valid())
        return;
    if ((enemy.player.Position() - transform.position).Length() <= enemy.reach)
        if (Health* health = enemy.player.Get<Health>())
        {
            health->damage += enemy.damagePerHit;
            enemy.cooldown = enemy.secondsBetweenHits;
        }
}
```

Why split it like that, when one system could do both? Because each piece now stands alone. A
turret is Health and a Turret component with its own aiming system, using the same Health; a
boss can be an Enemy with an extra component for its special attack, its own system, without touching
these two; and the player's death is decided in one place (ApplyDamage), whoever hit them.

### When it doesn't click

- **"Where do I put the code for *this* object?"** In a system that asks for that object's
  component. It runs for this object, and for every other one with the component: that's the point.
- **"How does this object talk to that one?"** It changes that one's data (a field in its component)
  and that one's system reacts, now or next frame. The [Systems talk through data](#systems-talk-through-data)
  section has the patterns.
- **"Why can't I keep the component?"** Components move in memory, so a pointer is for this frame
  only. Keep the object (a `ray::Object` field) and `Get` its component once at the top of the system.
- **"Which runs first?"** Systems run by phase (Input, Gameplay, physics, AfterGameplay). If one thing
  must follow another, put them in different phases.
- **"It feels like more pieces."** For one object, a little. By the tenth kind of enemy, the pieces are
  what save you: each new kind is a new mix of the ones you have, not a new subclass.

## Thinking in components and systems

| In a script on an object | Here |
| --- | --- |
| Public fields shown in the Inspector | A component's listed fields |
| A private field the script keeps | A field in the component, not listed in `RAY_COMPONENT` (kept, not shown or saved) |
| Update, run for this object | A system, run for every object with the components |
| Start, run once | A `started` field the system checks (see [Bob](#bob-up-and-down)) |
| Getting another component on the same object | Ask for it as another parameter, or `self.Get<Type>()` |
| A public field you drag another object into | A `ray::Object` field: drag the object from the Hierarchy onto it in the Inspector |
| Finding another object by name | `ray::Object::Find("Name")`, kept once found (a `ray::Object` field is better: renaming doesn't break it) |
| Finding a component on another object, for this frame | `ray::Find<Type>()` (the first in the Hierarchy) gives the component itself |
| Finding an object to keep (the player, the game manager) | `ray::Scene::First<Type>()` gives the first object with that component; keep it |
| Finding every object of a kind | `ray::Scene::All<Type>()` |
| A cached reference to a component (`rb = GetComponent<Rigidbody>()` in Start) | Keep the object (a `ray::Object` field), and at the top of the system `ray::Rigidbody* rb = ball.Get<ray::Rigidbody>();` once, then use `rb` for the rest of it. A pointer from `Get` is good for its frame only, so it's got again next frame, once ([Get once](#pointing-at-other-objects-and-get-once)) |
| Switching an object on and off (`SetActive`) | `object.SetActive(false)`, `IsActive()`: Stop puts it back as the scene has it |
| TryGetComponent | `if (Type* t = other.Get<Type>())`: `Get` is null when there's none |
| Making a copy of a prefab while playing | `ray::Scene::Spawn(prefab, position)`, with a `ray::PrefabRef` field to choose the prefab |
| Removing an object while playing | `self.Destroy()` |
| Going to another level (loading a scene) | `ray::Scene::Load("Cave")`, or a `ray::SceneRef` field; File > Build Settings lists the game's scenes |
| Quitting the game | `ray::Game::Quit()` |
| A graphics settings page (resolution, full screen, vsync, quality) | `ray::Graphics::Get()` and `Set()`: [Settings keys](#settings-keys-and-quitting) |
| A singleton game manager, kept through scene loads | An always-loaded prefab (File > Build Settings): [A game manager](#a-game-manager-a-singleton) |
| A static variable for data shared across scenes | `ray::Game::Get<Type>()` |
| A string field | `ray::Text` (up to 63 bytes) |
| Printing to the console | `ray::Log::Info("text")` |

Some habits that help:

- **Small components, one job each.** Bob, Spin and Follow Player are separate components, so an
  object can have any mix of them. A system asks for exactly what it needs.
- **State lives in components.** If the system needs to remember something about an object (where
  it started, a timer), give the component a field for it. Leave it out of `RAY_COMPONENT` if it
  isn't something to set in the Inspector.
- **One-off things are components too.** The player is an object with a Player component (even
  one with no fields, a marker); the systems that move it ask for it. That there is only one
  doesn't change how it's written.
- **Systems don't know the order of objects.** If one thing must happen after another (the camera
  follows the player after the player moved), put them in different phases.

## Structuring a game

How the pieces of a game fit together in components and systems, for someone used to scripts on
objects. None of it is enforced; it's what keeps a game easy to change as it grows.

### Where data lives

| The data | Where it goes | Example |
| --- | --- | --- |
| About one object | A component on that object | a door's `reach`, a coin's `value` |
| Tuning shared by every copy of a thing | That component's values on the thing's prefab (override one copy when it differs) | an enemy's speed |
| Game-wide settings to tune in the Inspector | A component on an always-loaded prefab, the game manager ([A game manager](#a-game-manager-a-singleton)) | coins needed to win, starting lives |
| Game-wide state the game changes as it runs | `ray::Game::Get<Type>()`, grouped into one struct or a few by topic (its fields in `RAY_SAVED` to keep them in saves) | coins collected, the checkpoint, keys found |
| About one scene | A component on an object in that scene | where the player starts, this level's music |

Group the game-wide state rather than making a struct per number: one `GameState` reads easily,
and splits into a few (`PlayerStats`, `Progress`) once it grows past a screenful.

```cpp
#include <rayengine/RayEngine.h>

// Everything the game remembers while it runs, on no object (ray::Game::Get<GameState>()).
struct GameState
{
    int coins = 0;
    int lives = 3;
    int checkpoint = 0;
    bool hasCaveKey = false;
};
RAY_COMPONENT(GameState, coins, lives, checkpoint, hasCaveKey);
```

Keep a handle on it with `auto&` (`auto& state = ray::Game::Get<GameState>();`): without the `&`
you'd change a copy.

### Systems talk through data

A script would call another's method (`player.TakeDamage(10)`). Here a system writes a request into
a component, and the system that owns that job acts on it. The damage below can come from any
number of things (zones, enemies, falling) without the health code knowing about any of them, and
each piece can be tested, switched off or replaced on its own.

```cpp
#include <rayengine/RayEngine.h>

// Anything that can be hurt. Other systems add to `damage`; ApplyDamage takes it off once a frame.
struct Health
{
    float health = 100.f;
    float damage = 0.f;   // (not listed: this frame's, from other systems)
};
RAY_COMPONENT(Health, health);

// Hurts everything with Health within `radius` metres, `perSecond` a second.
struct DamageZone
{
    float radius = 2.f;
    float perSecond = 20.f;
};
RAY_COMPONENT(DamageZone, radius, perSecond);

RAY_SYSTEM(HurtNearby, ray::Phase::Gameplay, (const ray::Transform& transform, const DamageZone& zone))
{
    for (const ray::Object& victim : ray::Scene::All<Health>())
        if ((victim.Position() - transform.position).Length() <= zone.radius)
            victim.Get<Health>()->damage += zone.perSecond * ray::Time::Delta();
}

// After everything has had its say: the damage taken, and what running out means.
RAY_SYSTEM(ApplyDamage, ray::Phase::AfterGameplay, (ray::Object self, Health& health))
{
    if (health.damage <= 0.f)
        return;
    health.health -= health.damage;
    health.damage = 0.f;
    if (health.health > 0.f)
        return;
    if (self.Has<Player>())
    {
        ray::Game::Get<GameState>().lives -= 1;
        health.health = 100.f;
        ray::Log::Info("Lives left: " + std::to_string(ray::Game::Get<GameState>().lives));
    }
    else
        self.Destroy();
}
```

The phases set the order: what the player wants (`Input`), then what happens (`Gameplay`), then
what follows from it (`AfterGameplay`). A request written in one phase is acted on in a later one
the same frame.

### Pointing at other objects, and `Get` once

A system that needs another object (the HUD's health bar, a door's lever) keeps that object in a
`ray::Object` field, listed in `RAY_COMPONENT` so the Inspector shows it: drag the object from the
Hierarchy onto the field. Then, **at the top of the system, `Get` each component it needs from that
object once, into a local, and use the local for the rest of the system.**

```cpp
#include <rayengine/RayEngine.h>

// A lamp the player switches from a Toggle on the HUD, and dims with a Slider: both dragged in.
struct LampControls
{
    ray::Object toggleObject;   // the HUD's Toggle
    ray::Object sliderObject;   // the HUD's Slider (Minimum 0, Maximum 20)
};
RAY_COMPONENT(LampControls, toggleObject, sliderObject);

RAY_SYSTEM(SwitchLamp, ray::Phase::Gameplay, (const LampControls& controls, ray::PointLight& lamp))
{
    // Once, at the top: what this system uses from other objects, got once and kept in locals.
    const ray::Toggle* toggle = controls.toggleObject.Get<ray::Toggle>();
    const ray::Slider* slider = controls.sliderObject.Get<ray::Slider>();
    if (!toggle || !slider)
        return;   // not dragged in yet, or not a Toggle and a Slider
    lamp.enabled = toggle->on;
    lamp.intensity = slider->value;
}
```

Not this, which looks the same things up again and again, and searches every object by name each
frame:

```text
if (ray::Object::Find("Lamp Toggle").Get<ray::Toggle>()->on)
    lamp.intensity = ray::Object::Find("Lamp Slider").Get<ray::Slider>()->value;
if (ray::Object::Find("Lamp Toggle").Get<ray::Toggle>()->Changed())
    ray::Log::Info("switched");
```

The rule, for people and coding agents alike:

- **The object's own components are the system's parameters** (`ray::PointLight& lamp` above, and
  `ray::Transform&` for where it is): no `Get` at all.
- **Another object's: one `Get` per component, at the top of the system,** into a local named for
  what it is (`button`, `bar`, `rb`), reused below. Never `Get` the same component twice in a system,
  never inside a loop when it could be got before it, and never get a Transform when the system can
  ask for it.
- **Point with a field, don't search.** `ray::Object::Find("Name")` and `ray::Scene::First<Type>()`
  look through every object; when one is needed, find once and keep the `ray::Object` in a field.
- **Keep the object, not the pointer.** A pointer from `Get` is good for this frame only (components
  move in memory), so it lives in a local, never in a field.

Why it matters: each `Get` is a lookup (about 60 nanoseconds, below): nothing once, but code that
gets the same thing everywhere does it thousands of times a frame across a big scene. And a system
that gets everything at the top says in one place what it touches. The local is null when the object
is gone or has no such component; check it once, where it's got.

**What things cost** (measured by the test "Game code's cost" with 20,000 objects, 2026-11-21, on a
desktop CPU; a laptop's are somewhat slower):

| What | About |
|---|---|
| A system's work per object, `ray::Transform&` and a component as parameters (beside what it does itself) | 35 ns: 10,000 objects in 0.35 ms |
| `transform.position` read or set inside such a system | nothing extra: the system works on the Transforms where they are |
| `object.Get<T>()` (a project's component) | 60 ns to read, 90 ns the first time it's changed |
| `object.Valid()` | 25 ns |
| `object.GetTransform()`, `object.Position()` | 35 ns |
| `object.SetPosition(p)` (a get and a set) | 100 ns |
| `object.WorldPosition()` | 150 ns |
| `ray::Picture::RayAt(pixel)`, `FromWorld(point, pixel)` | 400 ns (the frame's first call also finds the camera: 30 µs with 20,000 objects) |
| `ray::Picture::Pick(pixel)` | the same, and one `Physics::Raycast` |
| `ray::Debug::Line(...)` | 20 ns in the editor (and its drawing in the Scene panel); 2 ns in a game build, where nothing is drawn |
| `ray::Object::Find("Name")` | 5 ms with 20,000 objects (it reads every name): once, never per frame |
| Stop, after a game changed 20,000 objects | 0.15 s |

So a system's own parameters are the fast way: they cost nothing beyond the system's 35 ns an object,
while each call through an `Object` adds 25 to 150 ns. Those calls are still cheap enough for a few
thousand a frame.

In a prefab, a field pointing at one of the prefab's own parts points at each copy's own part: a
Door prefab whose `lever` field is its Lever part opens with its own lever in every copy. A field
pointing elsewhere in the scene is set on the placed object (or on the scene's copy of a prefab).
For a prefab that isn't in the scene yet, use a `ray::PrefabRef` field and `ray::Scene::Spawn`: an
object field holds only objects in the scene (dragged from the Hierarchy), and refuses a prefab dragged
from the Explorer, saying so in the Console.

### Habits from scripts that don't carry over

- **One big script per object.** A Player script that walks, jumps, holds health, an inventory
  and the camera becomes several small components and systems (Walk With Keys, Health, Inventory,
  First Person), each reusable: an enemy can have Health too.
- **Logic in the data.** Components hold values; systems do the work. A small helper function
  that works something out from a component is fine; a component that runs things isn't.
- **Inheritance between kinds of things** (an Enemy that is a Character that is a Thing). Give
  objects the components they need instead, and a marker (a component with no fields, like
  `Player`) when systems must tell them apart.
- **Looking things up all over the place.** Ask for the object's own components as the system's
  parameters; point at other objects with a `ray::Object` field, and `Get` each component you need
  from them once, at the top of the system ([Get once](#pointing-at-other-objects-and-get-once)).
- **A system that asks only for `ray::Transform`** (or only for `ray::Object self` and the
  Transform) runs on every object in the scene: a big outdoor scene has tens of thousands. Put a
  component of your own in its line too, so it runs on the objects that have it; the Stats panel's
  rows under Game code name each system and its time, so a slow one shows itself. (Objects a
  system leaves where they were cost the renderer nothing: only those whose Transform it changed
  count as moved.)
- **Static variables for shared data.** `ray::Game::Get<Type>()` instead: Stop resets it, scene
  loads keep it, and a code rebuild doesn't wipe it.
- **Objects that must outlive their scene.** Make them always-loaded prefabs (File > Build
  Settings) rather than carrying a placed object across; each scene places its own player where it
  starts, and what the player carries lives in game data.

### A game's files

A small game's code might be a folder `Assets/Code` (or be spread among the things it's for: `Assets/Player/Player.cpp`
beside the player's prefab):

```
Code/
  GameState.h     the game-wide state (ray::Game::Get<GameState>())
  GameManager.cpp the always-loaded manager: settings, winning and losing
  Player.cpp      the Player marker, walking, the camera
  Health.cpp      Health, damage, what running out means
  Pickups.cpp     coins, keys
  Doors.cpp       doors between scenes
```

A component used by more than one file goes in a header (`GameState.h`), declared once.

## The engine's components

Lights, the sun, the sky, clouds, fog, wind, every post effect, Water, the Camera, a Rigidbody, a
Character, an Animator, a Particle Emitter, the game UI's (`ray::Screen`, `ray::UiRect`, `ray::Panel`,
`ray::UiImage`, `ray::Label`: a health bar's width, a panel's opacity, a score's text): the engine's own components are components
to your code as yours are. Ask for one as a system's parameter, `self.Get<T>()`, `self.GetInChildren<T>()`, or
`ray::Find<T>()` (the first in the scene: the scene's fog, sky or post effects). Their fields are
the Inspector's settings, named as in scene files and on the reference page (Help > Documentation,
Components): change them and the engine applies them after the system runs, from that frame's
picture on; Stop puts them back, as everything else the game changes.

A torch that flickers (on the object with the Point Light):

```cpp
#include <rayengine/RayEngine.h>

#include <cmath>

struct Flicker
{
    float brightness = 10.f;        // the light's Intensity on average
    float amount = 0.25f;           // how much of it comes and goes
    float speed = 9.f;
};
RAY_COMPONENT(Flicker, brightness, amount, speed);

RAY_SYSTEM(FlickerLights, ray::Phase::Gameplay, (const Flicker& flicker, ray::PointLight& light))
{
    const float t = float(ray::Time::Elapsed()) * flicker.speed;
    const float wave = 0.6f * std::sin(t) + 0.4f * std::sin(t * 2.7f + 1.3f);   // (two waves: less regular)
    light.intensity = flicker.brightness * (1.f + flicker.amount * wave);
}
```

A red flash when hurt, on whichever object holds the post effects (a Vignette in its Inspector):

```cpp
#include <rayengine/RayEngine.h>

struct HurtFlash
{
    float seconds = 0.4f;
    float left = 0.f;               // (not listed: set when hurt, counting down)
};
RAY_COMPONENT(HurtFlash, seconds);

RAY_SYSTEM(ShowHurtFlash, ray::Phase::AfterGameplay, (HurtFlash& flash))
{
    flash.left = std::max(flash.left - ray::Time::Delta(), 0.f);
    if (ray::Vignette* vignette = ray::Find<ray::Vignette>())
    {
        vignette->colour = { 0.6f, 0.f, 0.f };
        vignette->intensity = 0.6f * flash.left / flash.seconds;
    }
}
```

Day and night: the sun turned and dimmed through the day (on the object with the Directional Light).

```cpp
#include <rayengine/RayEngine.h>

struct DayCycle
{
    float minutesPerDay = 10.f;
};
RAY_COMPONENT(DayCycle, minutesPerDay);

RAY_SYSTEM(TurnTheSun, ray::Phase::Gameplay, (ray::Transform& transform, const DayCycle& day, ray::DirectionalLight& sun))
{
    const float hours = std::fmod(float(ray::Time::Elapsed()) / (day.minutesPerDay * 60.f) * 24.f + 6.f, 24.f);   // (from 6 am)
    const float height = (hours - 6.f) / 12.f * 180.f;   // degrees above the horizon: 0 at 6 am, 180 at 6 pm
    transform.rotation = ray::Quat::Euler({ height, 30.f, 0.f });
    sun.intensity = height > 0.f && height < 180.f ? 10.f * std::sin(height * 0.0174533f) : 0.f;
}
```

Day and night with a moon. The engine has one light in the sky, so this fakes the moon with it: by
day the Directional Light is the sun; at dusk it hands over to the moon (the same light, dim and
blue, already up when the sun sets, so it never goes fully dark between them). Night gets its own
look, eased in and out with the light and leaving the day alone: more exposure (moonlight is dim: a
night that is only darker is just black), a darker sky (at night the sky is the darkest thing in the
picture), a little less colour, and a blue tint over the whole picture, which is what ties the land
to the sky; and darker clouds (white ones glare against a dimmed sky). On the object with the Directional Light; drag in the object with the **Exposure** (set
to Fixed) and **Colour Adjustments**, and the one with the **Sky**.

```cpp
#include <rayengine/RayEngine.h>

// Day and night with a moon, faked with one light: on the object with the Directional Light.
// By day the light is the sun. At dusk it hands over to the moon, which is already up when the sun
// sets, so it never goes fully dark in between. Night has its own exposure, a darker sky, less
// colour and a blue tint, so it reads as night and the day is untouched.
struct DayNight
{
    float minutesPerDay = 10.f;     // a whole day and night
    float startHour = 9.f;          // the hour when Play starts (0 to 24)
    float heading = 30.f;           // degrees: which way the sun and moon cross the sky
    float sunIntensity = 10.f;
    float sunTemperature = 6500.f;
    float moonIntensity = 0.1f;     // night only: how bright the moonlight is
    float moonTemperature = 20000.f; // much cooler than the sun: blue
    ray::Object postObject;         // the object with the Exposure (set to Fixed) and Colour Adjustments, dragged in
    ray::Object skyObject;          // the object with the Sky, dragged in
    float dayExposure = 0.f;        // stops, as the Exposure component's own number
    float nightExposure = 3.f;      // night only
    float nightSky = 0.3f;          // night only: the sky's Intensity (the day's is 1): a dark sky over lit ground
    float nightSaturation = -20.f;  // night only: Colour Adjustments' Saturation (the day's is 0)
    ray::Color nightTint = { 0.238f, 0.462f, 0.791f };   // night only: Colour Adjustments' Colour Filter (the day's is white); #86B5E6 in a colour picker
    float overlapHours = 0.25f;     // how long the moon is up with the sun at each end of the night
    ray::Color nightClouds = { 0.12f, 0.16f, 0.25f };   // night only: the Clouds' Color (the day's is white), on the Sky's object
    bool started = false;           // (not listed: the system's own)
    float hour = 0.f;
    float cloudsShown = -1.f;
};
RAY_COMPONENT(DayNight, minutesPerDay, startHour, heading, sunIntensity, sunTemperature, moonIntensity, moonTemperature,
    postObject, skyObject, dayExposure, nightExposure, nightSky, nightSaturation, nightTint, overlapHours, nightClouds);

RAY_SYSTEM(TurnDayAndNight, ray::Phase::Gameplay, (ray::Transform& transform, DayNight& day, ray::DirectionalLight& light))
{
    if (!day.started)
    {
        day.started = true;
        day.hour = ray::Clamp(day.startHour, 0.f, 24.f);
    }
    day.hour = std::fmod(day.hour + ray::Time::Delta() / (day.minutesPerDay * 60.f) * 24.f, 24.f);

    // The sun is up from 6 to 18. The moon is up from 16 to 8: it has already risen when the sun
    // sets and is still up when the sun rises, so the light never has to pass through nothing.
    const float sunHeight = (day.hour - 6.f) / 12.f * 180.f;                              // degrees round: 0 rising, 180 setting
    const float moonHours = 12.f + 2.f * day.overlapHours;   // (it rises that long before sunset, sets that long after sunrise)
    const float moonHeight = std::fmod(day.hour - (18.f - day.overlapHours) + 24.f, 24.f) / moonHours * 180.f;
    const float sunLight = sunHeight > 0.f && sunHeight < 180.f ? day.sunIntensity * std::sin(sunHeight * 0.0174533f) : 0.f;
    const float moonLight = moonHeight < 180.f ? day.moonIntensity * std::sin(moonHeight * 0.0174533f) : 0.f;

    // The one light is whichever gives more. It changes over at the moment they give the same, so
    // the brightness doesn't jump; the light does swing across the sky then, so it dips for that
    // moment (to a third: not to black) to hide the shadows turning.
    const bool sun = sunLight >= moonLight;
    const float more = sun ? sunLight : moonLight, less = sun ? moonLight : sunLight;
    const float alike = more > 0.f ? ray::Clamp((less / more - 0.6f) / 0.4f, 0.f, 1.f) : 0.f;   // 1 right at the change
    transform.rotation = ray::Quat::Euler({ sun ? sunHeight : moonHeight, day.heading, 0.f });
    light.intensity = more * (1.f - 0.67f * alike * alike);
    light.temperature = sun ? day.sunTemperature : day.moonTemperature;

    // The look: the day's while the sun gives much more than the moon, easing to the night's as they meet.
    const float daylight = ray::Clamp((sunLight - moonLight) / day.sunIntensity * 4.f, 0.f, 1.f);
    if (ray::Exposure* exposure = day.postObject.Get<ray::Exposure>())
        exposure->exposure = day.nightExposure + (day.dayExposure - day.nightExposure) * daylight;
    if (ray::Sky* sky = day.skyObject.Get<ray::Sky>())
        sky->intensity = day.nightSky + (1.f - day.nightSky) * daylight;
    if (ray::ColourAdjustments* colour = day.postObject.Get<ray::ColourAdjustments>())
    {
        colour->saturation = day.nightSaturation * (1.f - daylight);
        colour->colourFilter = { 1.f + (day.nightTint.r - 1.f) * (1.f - daylight), 1.f + (day.nightTint.g - 1.f) * (1.f - daylight),
            1.f + (day.nightTint.b - 1.f) * (1.f - daylight) };
    }
    // The clouds darken with the night, or they stay as white as by day against the dimmed sky. Set
    // only as it changes (dusk and dawn): the clouds are drawn again each time their settings do.
    if (std::abs(daylight - day.cloudsShown) > 0.01f)
    {
        day.cloudsShown = daylight;
        day.skyObject.SetShaderColor("Clouds", "Color", { day.nightClouds.r + (1.f - day.nightClouds.r) * daylight,
            day.nightClouds.g + (1.f - day.nightClouds.g) * daylight, day.nightClouds.b + (1.f - day.nightClouds.b) * daylight });
    }
    // The stars wheel round once a day (Sky Atmosphere's: raise its Stars on the Sky, and they show by
    // themselves once the sky is dark). Every frame is fine: the sky isn't drawn again for this setting.
    // (A Sky shader without stars: take this line out, or the Console says once that it has no such setting.)
    day.skyObject.SetShaderValue("Sky", "StarRotation", day.hour * 15.f);
}
```

What it can't do, being one light: the moon is the light's own plain disc, and it appears and goes
a little above the horizon (**Overlap Hours**: less, and it sets nearer the horizon but dusk and dawn
get darker); and like any system it runs only while playing. Stars: raise **Stars** in the Sky's
settings (Sky Atmosphere's; 0 by default) and they come out as the sky darkens and turn through the night. The clouds'
night colour (**Night Clouds**) is set on the object with the Sky: its Clouds go there too. For a quick look: Minutes Per
Day 1, Start Hour 16.

- **The rules are your components' rules.** Take `ray::PointLight&` to change it, `const
  ray::PointLight&` to read it; `Get` and `Find` give a pointer good for this frame only (keep the
  `ray::Object`, not the pointer: a component's storage moves when objects gain or lose components).
  Finding by `Find` looks through the scene: do it once and keep the object, or use a system's
  parameter, which needs no finding at all.
- **What's offered**: every settings field (numbers, switches, colours, choices as enums:
  `fog.quality = ray::HeightFog::Quality::High`). Not (yet): fields that hold an asset (a material,
  texture, shader, colour lookup), lists, a Terrain, and a Water's Mode, Width and Length (they make
  it again). A Collider's and a Character's settings, a Rigidbody's Motion and an Animator's settings
  are read only while playing (the engine makes them when Play starts): a change is ignored, the
  Console says so once. A Rigidbody's mass, friction, bounciness and damping change while playing.
- **Values are checked as the Inspector checks them**: out of range is clamped to it; a value it
  can't take (not a number) is ignored, the Console saying so once.
- **A shader's own settings** (a Sky, Clouds, Water, Particle Emitter, Surface Effect or Compute Pass shader's, which depend on the
  shader chosen, so the code can't know them when it compiles) are set by name:
  `self.SetShaderValue("Water", "Haze", 0.3f)`, `self.ShaderValue("Water", "Haze")`; a name the
  shader doesn't have is refused, the Console saying so. A Surface Effect's is how code changes every
  surface at once: `self.SetShaderValue("SurfaceEffect", "Wetness", 0.7f)` (`docs/shaders.md`,
  "Surface effects").
- **A shader's colour settings** the same way (since 2026-11-26): `self.SetShaderColor("Clouds", "Color", { 0.2f, 0.25f, 0.4f })`,
  `self.ShaderColor("Clouds", "Color")` (linear, as a colour field's).
- **The cost**, on the CPU: about 0.2 microseconds for each object's component handed to the code
  in a frame (a parameter or `Get`), and about 1 more for each one whose values changed (applied as
  an Inspector edit is). A hundred lights changed every frame: about 0.15 ms (measured 2026-11-08;
  the Stats panel's CPU row **Game code** shows it while playing). Values set to what they already
  are cost nothing more, and switched-off objects cost nothing.
  A project's own components cost far less: as a system's parameter nothing extra (the system works
  on them where they are), through `Get` about 60 nanoseconds.


## The game UI from code

The game UI's components are engine components like any other (`ray::Label`, `ray::ProgressBar`, a
Panel's colour). Its controls also say what the player did, read as keys are: true for the frame it
happened, nothing to wire up.

| Control | Fields | Calls |
| --- | --- | --- |
| `ray::Button` | `interactable`, its looks | `Clicked()` (let go of, pressed on it, or pressed with Enter or A), `Hovered()`, `Held()`, `Focused()` |
| `ray::Toggle` | `on`, `interactable` | `Changed()` (the player flipped it), `Hovered()`, `Focused()` |
| `ray::Slider` | `value`, `minimum`, `maximum`, `wholeNumbers`, `interactable` | `Changed()` (the player moved it), `Hovered()`, `Held()`, `Focused()` |
| `ray::ProgressBar` | `value` (0 to 1), `fillColour`, `direction` | |
| `ray::TextField` | `text` (what it holds), `placeholder`, `maxLength`, `content`, `interactable` | `Changed()` (the player altered its text), `Submitted()` (Enter, while typed into), `Editing()`, `Hovered()`, `Focused()` |
| `ray::ScrollView` | `positionY`, `positionX` (points scrolled from the contents' top and left), `direction`, `movement`, `ends`, `wheelSpeed`, its bar | |
| `ray::UiList` | `count` (how many items; code sets it), `rowHeight`, `gap` (its Row Prefab is set in the Inspector) | |
| `ray::UiFollow` | `position` (a place in the world, used while Follows is empty), `offset`, `pivot`, `offScreen`, `edgeMargin`, `maxDistance`, `fadeDistance` (Follows is set in the Inspector) | |
| `ray::ListRow` | `index` (which item its row shows, 0 the first), `fresh` (true the frame that changed) | |

Setting `on` or `value` from code moves the control without counting as Changed. A field linked to
a Theme value (`docs/editor.md`, "A Theme") reads as the Theme's value; setting it from code keeps
what's set until Stop. The pointer clicks
them while the cursor is free (`ray::Input::SetCursor`, free as play starts): a game that locks the
cursor to look around frees it when it shows a menu.

**Keys and controllers** work them too, while the cursor is free, with nothing to set up: the arrows,
the d-pad or a flick of the left stick move focus to the nearest control that way (the first press
picks the top-left one; held, it steps again after 0.4 seconds and then ten times a second, through
a long list or along a Slider), and Enter or A presses it: a Button clicks, a Toggle flips (it looks pressed,
and is `Held()`, while the key is down). A focused
Slider takes left and right as its value, a tenth of the way each press (one step with Whole
Numbers). The focused control shows a light ring until the pointer moves; clicking a control moves
focus to it. Focus stays on the topmost Screen that has controls, so a menu shown over the HUD keeps
it. `ray::Input::Back()` (Esc, or B) is for closing a menu: the game decides what it closes.

**A Scroll View** scrolls with the wheel over it, its bar, the right stick, Page Up and Page Down,
Home and End, and follows focus to a control out of sight, with nothing to set up. From code, set
where it is scrolled to: `view->positionY = 0.f;` goes to the top (gliding there, or at once with
Movement at Jump); a position past the end is brought back to the end. Reading `positionY` gives
where it is heading.

Point at the controls with `ray::Object` fields (drag them in, in the Inspector) and `Get` them once at
the top of the system ([Get once](#pointing-at-other-objects-and-get-once)).

```cpp
#include <rayengine/RayEngine.h>

// The health bar: a Progress Bar on the HUD shows the player's health (HealthDisplay, on the player).
struct HealthDisplay
{
    float current = 100.f;
    float most = 100.f;
    ray::Object healthBar;   // the HUD's Progress Bar, dragged in
};
RAY_COMPONENT(HealthDisplay, current, most, healthBar);

RAY_SYSTEM(ShowHealth, ray::Phase::AfterGameplay, (const HealthDisplay& health))
{
    if (ray::ProgressBar* bar = health.healthBar.Get<ray::ProgressBar>())
        bar->value = health.most > 0.f ? health.current / health.most : 0.f;
}
```

```cpp
#include <rayengine/RayEngine.h>

// A settings page: a Toggle and a Slider (Minimum 50, Maximum 100, Whole Numbers) dragged in, set
// from the graphics settings as it opens, applied as the player changes them; Back (the button, or
// Esc or B) quits for now.
struct SettingsPage
{
    ray::Object vsyncToggle;
    ray::Object scaleSlider;
    ray::Object backButton;
    bool shown = false;             // (not listed: the system's own)
};
RAY_COMPONENT(SettingsPage, vsyncToggle, scaleSlider, backButton);

RAY_SYSTEM(SettingsControls, ray::Phase::Input, (SettingsPage& page))
{
    // Each control got once, here, and used below.
    ray::Toggle* vsync = page.vsyncToggle.Get<ray::Toggle>();
    ray::Slider* scale = page.scaleSlider.Get<ray::Slider>();
    ray::Button* back = page.backButton.Get<ray::Button>();
    if (!vsync || !scale || !back)
        return;
    ray::GraphicsSettings settings = ray::Graphics::Get();
    if (!page.shown)
    {
        // Free the cursor to click (a first-person game locked it), and show what's set now.
        ray::Input::SetCursor(ray::Cursor::Free);
        vsync->on = settings.vsync;
        scale->value = float(settings.resolutionScale);
        page.shown = true;
    }
    if (vsync->Changed() || scale->Changed())
    {
        settings.vsync = vsync->on;
        settings.resolutionScale = int(scale->value);
        ray::Graphics::Set(settings);
    }
    if (back->Clicked() || ray::Input::Back())
        ray::Game::Quit();
}
```

A menu is shown and hidden by switching its Screen object on and off (`menu.SetActive(true)`, with
`menu` a `ray::Object` field): a switched-off Screen isn't drawn and its controls can't be used.

## Physics

Objects with a **Collider** are solid while playing; with a **Rigidbody** as well, they fall, get
pushed and bounce (Inspector: Add Component; their settings are in the reference page's
Components, and in `docs/editor.md`). Physics runs
between the Gameplay and AfterGameplay phases, 60 steps a second whatever the frame rate. A
system can move a Rigidbody object by setting its Transform: it's put there, and physics goes on
from there; a Rigidbody set to **Moved By Code** goes wherever its Transform says and pushes what's
in its way (a lift, a door). An object with a Collider and no Rigidbody can be moved too: it's
solid where it is now, but it doesn't push anything (for something that moves often, use Moved By
Code). A Terrain's ground is solid, and so are its trees where the tree's prefab has a Collider.

A **Character** (Add Component) is a capsule that walks: a system's `ray::Character&` parameter (or
`self.Get<ray::Character>()`) gives it, with `Move(velocity)` (call it every frame it should move: metres a second; it
keeps to the ground, walks up steps lower than its Step Height and slopes gentler than its Max
Slope, slides along walls and pushes Rigidbodies, never going through anything), `IsGrounded()`
and `Velocity()` (how it actually moved). It isn't a Rigidbody: physics doesn't throw it about, and
it doesn't fall unless the code says so. Rays, triggers and falling things meet it. A **Camera**
(Add Component) is what the game looks through while playing: the switched-on one, along its
object's forward (+Z); without one, play keeps the editor's view. See
[A first-person player](#a-first-person-player).

The code can ask physics these things (recipes at the top: [Kick a ball](#kick-a-ball),
[Hover over the ground](#hover-over-the-ground), [Collect coins with a trigger](#collect-coins-with-a-trigger)):

- **What a ray hits**: `ray::Physics::Raycast(from, direction, maxDistance)` gives a `ray::RayHit`
  (use it as true or false): the `object` hit, the `point`, the surface's `normal` and the
  `distance`. Triggers are passed through, and so is a Collider the ray starts inside, so a ray
  from an object's own position sees past it. The ground and the trees of a Terrain are the
  Terrain object. It sees where things were after the last physics step.
- **What's near, and thick rays** (since 2026-11-21): `ray::Physics::OverlapSphere(center, radius)` lists
  every object whose Collider touches a ball, `OverlapBox(center, halfSize, rotation)` a box (each once, in
  no set order); `SphereCast(from, direction, radius, maxDistance)` sweeps a ball and gives a `RayHit` like a
  ray's (where it first touches, how far its centre travelled): whether something fits through a gap.
- **Filters**: each query, and `Raycast`, takes a `ray::QueryFilter`: `filter.ignore = self` passes over the
  asker and everything under it, `filter.OnlyWith<Enemy>()` looks only at objects with an Enemy (or under one
  with it), `filter.SkipWith<Ghost>()` at none with a Ghost, and `filter.triggers = true` sees triggers too.
  Objects with no Collider are never found: give an enemy a Collider (a trigger, if nothing should bump it)
  to find it this way. A ball of 5 m round 100 objects costs microseconds; `ray::Scene::All<Enemy>()` with a
  `ray::Distance` each does the same without Colliders.
- **Pushing a Rigidbody**: a `ray::Rigidbody` (a system's parameter, or `self.Get<ray::Rigidbody>()`):
  `AddImpulse(v)` (a one-off kick: the velocity changes by v / mass), `AddForce(v)` (newtons, for this
  frame: call it every frame it should keep pushing), `SetVelocity(v)`, `Velocity()`. For Moving ones;
  a Moved By Code one goes where its Transform says. `HasBody()` says whether physics made a body for
  it (it needs a Collider). Its `mass`, `friction`, `bounciness` and `damping` can be changed while
  playing; its `motion`, and a Collider's or Character's shape, only before Play (for now).
- **What touched what**: `ray::Physics::Contacts()` lists the pairs of objects that started
  (`began`) or stopped touching in the last physics update, each pair once however long they touch
  (things at rest still touch); `trigger` when one is a trigger. `Involves(self)` and `Other(self)`
  pick out the ones about an object. Systems in AfterGameplay see this frame's; ones in Input and
  Gameplay, last frame's. A list rather than a function called on contact, so it stays a system
  reading data; it's built once a frame, so asking for it in many systems costs a copy each.

## Play mode

- **Play** (the Scene toolbar, or Ctrl+P) starts the systems; **Stop** ends them and puts back
  everything the code changed: every object where it was, every component as the scene has it.
- **While playing, the scene can't be edited**: creating, deleting, undo and saving wait for Stop
  (the Console says so). The game changes only the running copy, never what is saved.
- **The Inspector shows and changes the running game**: select an object while playing to watch your
  components' fields as your code changes them, and change them (or the object's Transform) to try a
  value: a speed, a light's intensity. Stop puts these changes back like the code's own
  (`docs/editor.md`, "Play"). Not an object reference field, and of the engine's components only the
  fields code can change.
- **The cursor is the game's to decide** (`ray::Input::SetCursor`): **free** as play starts (shown and
  moving: menus, a game played with a pointer) or **locked** (hidden and held: the mouse turns the
  camera; a first-person game locks it as it starts, and frees it for its menus). Nothing about it is
  assumed for any kind of game. In the editor:
  - Free: the game has the keys while the Scene panel has focus, and the mouse while the pointer is
    over the Scene; click another panel to work in the editor again (every key then reads as up to
    the game). Esc is the game's, for its own menus.
  - Locked: as the Fly tool, the mouse captured in the Scene. Esc gives the mouse and keys back to
    the editor; a click in the Scene takes them again, and so does the game locking it again (a menu
    closed) while the Scene has focus.
  - A built game has the keys and mouse while its window has focus, the cursor shown or hidden as
    the game sets it.
- The game is seen through the switched-on **Camera** (a component: put it on the player's head);
  without one, through the editor's camera as it was when Play was pressed. Stop puts the editor's
  view back.
- An error in a system: a C++ exception stops that system (the Console names it and says why); a
  crash (reading memory it shouldn't) is caught on Windows and stops it the same way, the Console
  naming the line it happened on (`crashed at Lamp.cpp:37`) and whether it went through a null
  pointer, most often a `Get` that found nothing used without checking (an empty object field: [Get
  once](#pointing-at-other-objects-and-get-once)). The line comes from the code's debug file, looked
  up only when a crash happens; the optimised build can now and then name one a line or two away.
  The other systems go on. Save before playing, as a crash outside a system can still close the
  editor. A built game writes its errors to its log file, never a box in front of the player.

## Reference

Include everything with `#include <rayengine/RayEngine.h>`. All of it is in the namespace `ray`.

### Components (`Component.h`)

`RAY_COMPONENT(Type, field, field, ...)`, right after the struct, in the same namespace:

- Fields can be `float` (a number), `int` (a whole number), `bool` (a switch), `ray::Color` (a
  colour, linear), `ray::Vec3` (three numbers: a position, a direction, an offset),
  `ray::PrefabRef` (a prefab: the Inspector shows a picker, and takes a prefab dragged from the
  Explorer; `ray::Scene::Spawn` makes instances of it), `ray::SceneRef` (a scene, picked the same
  way; `ray::Scene::Load` goes there; renaming the file doesn't break it), `ray::ClipRef` (an
  animation clip, picked the same way, or a mesh file dropped on it for its first clip; an Animator
  plays it), `ray::SoundRef` (a sound: a `.wav`, `.ogg`, `.flac` or `.mp3` file, picked the same way;
  `ray::Sound::Play` plays it) or `ray::Text` (`Text.h`:
  a short text, up to 63 bytes, a text box in the Inspector; read it with `.c_str()` or `.Str()`,
  set it with `= "words"`), `ray::Object` (another object in the scene: drag it from the Hierarchy
  onto the field; Delete or right-click > None clears it; see [Get
  once](#pointing-at-other-objects-and-get-once)) or `ray::Ref<Type>` (the same, taking only objects
  with that component: `ray::Ref<ray::Button>`).
- An object field pointing at a part of the same prefab points at each copy's own part; one pointing
  anywhere else holds that object (renaming or moving it doesn't break it). A field pointing at an
  object that's gone, or in another scene, reads as none (`Valid()` false).
- Up to 16 listed fields, or none (a marker: `struct Player {}; RAY_COMPONENT(Player);`).
- Fields not listed are kept in the struct (the systems can use them) but aren't shown, saved or
  overridden; they start at the struct's defaults.
- A component holds plain values only: no `std::string`, `std::vector` or pointers to memory it
  owns (the engine copies it as plain bytes, and the build says so if it can't). For text, use
  `ray::Text`.
- The Inspector shows the struct's name and field names in words: `degreesPerSecond` is **Degrees
  Per Second**, `WaterBob` is **Water Bob**.
- A component named like one of the engine's (Sky, Water) is refused with a message.
- If more than one `.cpp` uses a component, put the struct and its `RAY_COMPONENT` in a header.

### Systems (`System.h`)

`RAY_SYSTEM(Name, phase, (parameters)) { body }`, in a `.cpp` file:

- Parameters, any number, in any order: `Type&` (it changes it) or `const Type&` (it reads it) for
  each component the objects must have, `ray::Transform` included; `ray::Object self` for the
  object itself.
- **Phases**, in order each frame: `ray::Phase::Input` (reading input into components),
  `ray::Phase::Gameplay` (most things), then physics (the engine's: objects with a Collider and a
  Rigidbody move), then `ray::Phase::AfterGameplay` (following other things, where physics left
  them).
  Systems in the same phase run in the order they're written within a file; between files, don't
  rely on it.
- Objects switched off (or inside a switched-off Group) are skipped, and so are objects whose
  instance removed the component.
- Cost: a system's work is one function call per object, with the components it asks for laid out
  one after another, so thousands of objects are cheap. `Object::Find` looks through every object,
  so call it once and keep the result.

### The engine's components (`EngineComponents.generated.h`)

Every engine settings component as a struct, named as in files (`ray::PointLight`, `ray::HeightFog`,
`ray::Vignette`, `ray::DirectionalLight`, `ray::Water`, `ray::Camera`, ...), its fields as in files,
each with the Inspector's tooltip and range above it; choices as enums named after the field. Made by
the engine from its own components (a test keeps it current). `ray::Rigidbody`, `ray::Character`,
`ray::Animator`, `ray::ParticleEmitter` and `ray::ComputePass` are the same with calls added (their own headers). See
[The engine's components](#the-engines-components).

| Call | What it does |
|---|---|
| `self.Get<ray::PointLight>()` | its component (null if none): read and change its fields |
| `self.GetInChildren<ray::Animator>()` | its own, else the first on an object below it |
| `ray::Find<ray::Vignette>()` | the first object in the scene with one (the Hierarchy's order) |
| a system's `ray::PointLight&` | every object with one (and the system's other components) |
| `self.SetShaderValue(component, property, value)`, `ShaderValue(...)` | a Sky's, Clouds', Water's, Particle Emitter's, Surface Effect's or Compute Pass's shader setting, by name (`SetShaderColor`, `ShaderColor`: a colour one) |

### Objects (`Object.h`)

`ray::Object` is a handle: small, cheap to copy and keep. `ray::Object::Find(name)` finds one by its
name in the Hierarchy. A handle to an object that's gone isn't `Valid()`, and its calls do nothing.

| Call | What it does |
| --- | --- |
| `Valid()` | whether the object exists |
| `Name()` | its name as the Hierarchy shows it |
| `Parent()` | what it hangs under |
| `GetTransform()`, `SetTransform(t)` | where it is, relative to its parent; moving shows from the next system |
| `Position()`, `SetPosition(p)` | the same, for the position alone |
| `WorldPosition()` | where it is in the world, not relative to its parent, now (moves made earlier this frame included, the physics step's too in `AfterGameplay`) |
| `GetWorldTransform()`, `SetWorldTransform(t)` | where it is in the world (position, rotation and scale through what it hangs under), and moving it to a place in the world whatever it hangs under |
| `WorldRotation()`, `SetWorldPosition(p)`, `SetWorldRotation(r)` | the same, for one part |
| `LookAt(point)` | turns it to face a point in the world (its front, +Z, towards it); `transform.LookAt(point)` does the same in a system, in its parent's space |
| `Children()` | what hangs directly under it: its parts, then objects placed under it |
| `Get<Type>()` | its component, to read or change (null if none; good for this frame only): one of the project's, or one of the engine's ([The engine's components](#the-engines-components-enginecomponentsgeneratedh)) |
| `GetInChildren<Type>()` | its own component, else the first on an object below it (depth first): a character's Animator on its model, a torch's flame's Particle Emitter |
| `SetShaderValue(component, property, value)`, `ShaderValue(component, property)` | a setting of the shader its Sky, Clouds, Water, Particle Emitter, Surface Effect or Compute Pass uses, by name (`"Water"`, `"Haze"`): a project's own shader's settings can't be known when the code compiles |
| `Has<Type>()` | whether it has the component |
| `Add(value)`, `Remove<Type>()` | puts one of the project's components on it, or takes one off, from the next system on; Stop puts it back ([Stun enemies for a while](#stun-enemies-for-a-while-components-added-and-taken-off)) |
| `Destroy()` | removes it and what's under it, after the running system; Stop brings it back. A part of an object (a wall's torch) can't be removed on its own |
| `SetActive(bool)`, `IsActive()` | switches it on or off (off: its systems skip it and what's under it, it isn't drawn, a Screen's controls can't be used), and whether it's switched on itself; Stop puts it back as the scene has it |
| `Id()` | a number for it while it exists: new each Play and each time its scene loads, so never kept |
| `SceneId()`, `ray::Object::FindBySceneId(id)` | its ID in the scene file (`"a91f03c7"`; a part's, its path: `"a91f03c7/5b1d0e2f"`): the same every Play, through moves, renames and prefab edits, for naming an object in a game's own files or across plays (a quest's "talk to this one"); found again with `FindBySceneId`. Empty for one spawned while playing; a duplicate made in the editor gets a new one |


### `ray::Ref` (`Ref.h`)

The guide doesn't use it; it's here for those who like it. A `ray::Ref<Health>` holds an object (an
id, eight bytes) and looks up its Health each time it's used (`ref->damage`), as `Get` does, so it
can't go stale. It's a `ray::Object` field and a `Get` in one, which is why the guide prefers the two
written out ([Get once](#pointing-at-other-objects-and-get-once)): a `Get` you can see is one you
don't repeat by accident, and every `->` on a `Ref` is a lookup. Listed in `RAY_COMPONENT`, the
Inspector takes only objects with that component; unlisted (below), the system sets it.

```cpp
#include <rayengine/RayEngine.h>

struct Chase
{
    float speed = 3.f;
    ray::Ref<Health> target;   // kept (not in RAY_COMPONENT: not shown or saved)
};
RAY_COMPONENT(Chase, speed);

RAY_SYSTEM(ChaseTarget, ray::Phase::Gameplay, (Chase& chase))
{
    if (!chase.target)                              // not set yet, or the player's gone
        chase.target = ray::Scene::First<Player>(); // the object with a Player
    if (chase.target)
        chase.target->damage += 1.f;   // (the guide's Health, from its damage zone)
}
```

| | |
| --- | --- |
| `ray::Ref<T> r = object;`, `r = object;` | the T on that object |
| `if (r)` | there's a T to use: the object is still there and still has one |
| `r->field`, `r->Call()` | the T's fields and calls (check `if (r)` first unless it can't be empty) |
| `r.Get()` | the T now, or null (good for this frame only) |
| `r.GetObject()` | the object it's on |

Stop empties it with everything else, so each Play finds things afresh.
### Animator (`Animator.h`)

A `ray::Animator` (a system's parameter, `self.Get<ray::Animator>()`, or
`self.GetInChildren<ray::Animator>()` from the object that walks when the model hangs under it) is what
the skinned meshes under an **Animator** component play while playing (`docs/assets.md`, "Animating a character"). When Play starts it plays the
component's Clip from its start (or holds it, for Hold Pose); these change that. A clip is named as
the mesh Inspector lists it (`"Run"`; in the Animator's own clip's file first, else the first file
that has it), by its file's name for its first clip (`"Anim_Player_Run_01a"`), as
`"<file>#<clip>"`, or given as a `ray::ClipRef` field picked in the Inspector. A name no clip has is
refused (false, and the Console says so once).

A built game holds only the clips it uses: those its scenes and prefabs name (an Animator's Clip, a
`ray::ClipRef` field) and those whose name, or file's name, your code has in quotes (`Play("Run")`).
A name put together while playing (`"Attack" + std::to_string(combo)`) isn't seen: works in the
editor, refused in the game. Give such clips `ray::ClipRef` fields (`attack1`, `attack2`, `attack3`,
picked from by number in your code), which also keep working when a clip's file is renamed or moved.

| Call | What it does |
| --- | --- |
| `Play(clip)` | plays it from its start, at once; already playing it, nothing changes (call it every frame freely) |
| `CrossFade(clip, seconds)` | the same, fading over from the pose shown in `seconds` (0.2 to 0.3 for a walk turning into a run) |
| `Blend({ { clip, at }, ... }, value, fadeSeconds = 0.25, valueSeconds = 0)` | several clips mixed by `value`: between two clips' `at`, the two blended, each at the same point of its cycle (feet stay in step); outside, the nearest alone. The same clips again: only the value changes. `valueSeconds` above 0 eases the value there (95% of the way in that time) |
| `Blend2D({ { clip, x, y }, ... }, x, y, fadeSeconds = 0.25, valueSeconds = 0)` | the same with clips placed at points: those around the point given are mixed (walking in every direction, by speed to the right and ahead) |
| `SetSpeed(s)`, `Speed()` | how fast it plays, times the component's Speed (0 paused, below 0 backwards) |
| `SetTime(seconds)`, `Time()`, `Length()` | where it is in what plays, and how long that is (a blend: its cycle) |
| `IsPlaying()` | still going: looping, or not at its end yet (a held pose isn't playing) |
| `ClipName()` | what plays (a blend: the clip that weighs most) |
| `RootMotion()` | the clip's travel last frame: `move` (metres along the ground, in the world) and `turnDegrees` (about up, positive to the left); with the Animator's Root Motion set to Report Only, yours to apply (below) |
| `Fired(name)`, `FiredCount(name)` | whether the event `name` fired since last frame (and how many times): its clip passed a moment named so, set on the clip in its file's Inspector (Animations). True on the one frame after; a blend fires the events of the clip that weighs most; a layer's own on that layer, while its weight is above 0 |
| `Layer(n)` | layer `n` (1 to 8) over the base: a `ray::AnimatorLayer` (small, cheap to copy) with all of the above, and the rows below |
| `SetMask(ray::BodyMask::UpperBody)`, `SetMask("mixamorig:Spine")` | a layer's bones: body parts of a humanoid (`UpperBody`, `LowerBody`, `Head`, `LeftArm`, `RightArm`, `Arms`; combine with `\|`), or a bone and everything below it (any skeleton); both at once with `SetMask(parts, bone)`; none: the whole body |
| `SetWeight(w, seconds = 0)`, `Weight()` | how much a layer counts on its bones, 0 to 1, reached over `seconds` |
| `Stop(seconds = 0.25)` | lets go of a layer: its weight to 0 over `seconds` |

**Root motion** (animation A6c): a clip that travels by itself (a vault, a roll, a lunge, a walk made
moving forward) normally springs back where it started each time round. The Animator's **Root
Motion** in the Inspector takes that travel out of the pose so it plays in place, and then either
**Move the Object** (the engine moves the Animator's object by it, through its Character, or one above
it, when there is one, so walls and slopes stop it; and turns it) or **Report Only** (nothing moves:
your code reads `RootMotion()` and moves the character as it likes, a controller of your own):

```cpp
#include <rayengine/RayEngine.h>

struct FollowRootMotion
{
    float scale = 1.f;              // 1: as far as the clip goes
};
RAY_COMPONENT(FollowRootMotion, scale);

RAY_SYSTEM(MoveByRootMotion, ray::Phase::Gameplay,
    (ray::Object self, ray::Transform& transform, const ray::Character& character, const FollowRootMotion& follow))
{
    const ray::Animator* animator = self.GetInChildren<ray::Animator>();
    if (!animator || ray::Time::Delta() <= 0.f)
        return;
    const ray::RootMotion step = animator->RootMotion();
    character.Move(step.move * (follow.scale / ray::Time::Delta()));
    transform.Rotate(ray::Vec3::Up(), step.turnDegrees);
}
```

The travel is the root bone's along the ground: a humanoid's hips (its file's Inspector, Humanoid),
else the skeleton's first bone; its height stays in the pose (a jump's rise and fall play as made).
The base's travel only (not layers'); a blend's is its two clips' travel blended. In the editor the
clip plays in place. A clip made in place has none (0).

**Events** (animation A6b) are named moments in a clip ("Footstep" at 0.4 s and 0.9 s of a walk, "Hit"
at the frame a sword lands), set on the clip in its file's Inspector. Ask each frame:

```cpp
#include <rayengine/RayEngine.h>

struct Footsteps
{
    int steps = 0;                  // (not listed: counted for this example)
};
RAY_COMPONENT(Footsteps);

RAY_SYSTEM(CountFootsteps, ray::Phase::Gameplay, (ray::Object self, Footsteps& footsteps))
{
    const ray::Animator* animator = self.GetInChildren<ray::Animator>();
    if (animator && animator->Fired("Footstep"))
        ++footsteps.steps;          // play a sound, leave a print, raise dust
}
```

**Layers** (animation A6) play over the base on some bones: wave or aim with the upper body while the
legs run, a limp on the legs while the rest acts. A layer applies where its mask says, by its weight,
over the base and the layers below it (layer 2 over layer 1). It starts at full weight the first time
it plays something; after `Stop`, the next `CrossFade` fades it back in over the cross-fade's time
(`Play` brings it back at once). Each layer keeps its own time, speed and cross-fades.

```cpp
void Wave(ray::Object self, bool waving)
{
    const ray::Animator* animator = self.GetInChildren<ray::Animator>();
    if (!animator)
        return;
    const ray::AnimatorLayer upper = animator->Layer(1);
    upper.SetMask(ray::BodyMask::UpperBody);
    if (waving)
        upper.CrossFade("Wave", 0.2f);   // the legs keep whatever the base plays
    else
        upper.Stop(0.3f);
}
```

Layers replace what's under them on their bones (adding on top, a breath over any pose, comes later);
body-part masks need the figure to be a humanoid (its file's Inspector, Humanoid; the Console says so
once if not); the masks' edges are hard (a bone is in or out).

Each skinned mesh's bones follow the clip's of the same name; a clip made for another human figure
plays through its body parts instead (`docs/assets.md`, "Humanoids"); one made for another kind of
skeleton moves few bones or none (the Console says which bones it doesn't move). A Static Mesh that isn't Animated stays
still whatever its Animator plays.

### Particle Emitter (`ParticleEmitter.h`)

A `ray::ParticleEmitter` (a system's parameter, `self.Get<ray::ParticleEmitter>()`, or
`self.GetInChildren<ray::ParticleEmitter>()` for a torch's flame under the torch) is the object's
Particle Emitter: its fields are its settings (`rate`, `lifetime`, `speed`, `burst` and the rest, as
the Inspector has them; change them while playing), and its calls start, stop and burst it. What it
changes lasts until Stop.

| Call | What it does |
|---|---|
| `Play()` | starts giving off particles at its Rate (its Burst first, as when it starts), switching it on if it was off |
| `Stop(clear = false)` | gives off no more; the living ones live out their Lifetime (smoke drifts on, debris lies where it fell). `Stop(true)`: they're gone at once |
| `IsPlaying()` | whether it's giving off particles |
| `Burst(count)` | gives off `count` at once, now, playing or not (an explosion, a footstep's puff); `Burst()` its Burst setting's. Up to the particles it keeps alive: give its Burst setting about the most you'll ask for, so it has room, and turn its **Burst At Start** off so it doesn't burst on its own when it starts |

A burst when a key is pressed:

```cpp
#include <rayengine/RayEngine.h>

// A burst from the object's Particle Emitter when Space is pressed. In the Inspector: its Rate 0, its
// Burst at least as many as asked for here (the room kept for them), Burst At Start off.
struct BurstOnKey
{
    int count = 40;
};
RAY_COMPONENT(BurstOnKey, count);

RAY_SYSTEM(BurstWhenPressed, ray::Phase::Gameplay, (ray::Object self, BurstOnKey& burst))
{
    if (ray::Input::Pressed(ray::Key::Space))
        if (const ray::ParticleEmitter* emitter = self.GetInChildren<ray::ParticleEmitter>())
            emitter->Burst(burst.count);
}
```

Bursts given off where the emitter isn't simulated (beyond its Max Distance from the camera) are lost.

### Blend Shapes (`BlendShapes.h`)

A `ray::BlendShapes` (a system's `const ray::BlendShapes&`, or `self.GetInChildren<ray::BlendShapes>()`)
moves a face: the object needs a **Blend Shapes** component, whose Inspector lists the shapes its mesh was
made with. What a clip on the Animator does to the face is added.

| Call | What it does |
|---|---|
| `Set(shape, weight)` | how much of a shape shows, by its name in the Inspector: 0 none, 1 all (kept within -1 and 2). The same name written another way works too (`"jawOpen"` for `Jaw_Open`). False, and the Console says so once, if the mesh has no such shape |
| `Get(shape)` | the weight it was last set to, or the Inspector's |
| `SetAll({ { shape, weight }, ... })` | several at once: quicker than one call each, for a whole face every frame |

Eyes that blink by themselves, as eyes do, at uneven times:

```cpp
#include <rayengine/RayEngine.h>

// Blinks now and then. On the object with the Blend Shapes component. Change the two names below to the
// ones its Inspector lists for closing the left and right eye.
struct Blink
{
    float everySeconds = 4.f;   // about how long between blinks
    float blinkSeconds = 0.2f;  // how long one takes, shut and open again
    float next = 1.f;           // (not listed: seconds until the next)
};
RAY_COMPONENT(Blink, everySeconds, blinkSeconds);

RAY_SYSTEM(BlinkEyes, ray::Phase::AfterGameplay, (const ray::BlendShapes& face, Blink& blink))
{
    blink.next -= ray::Time::Delta();
    if (blink.next < -blink.blinkSeconds)
        blink.next = blink.everySeconds * ray::Random::Range(0.4f, 1.6f);
    // Shut half way through the blink, open at both ends.
    const float through = blink.next < 0.f ? -blink.next / blink.blinkSeconds : 0.f;
    const float shut = ray::SmoothStep(1.f - ray::Clamp(through < 0.5f ? 1.f - through * 2.f : through * 2.f - 1.f, 0.f, 1.f));
    face.SetAll({ { "eyeBlinkLeft", shut }, { "eyeBlinkRight", shut } });
}
```

### Compute Pass (`ComputePass.h`)

A `ray::ComputePass` (a system's `const ray::ComputePass&`, or `self.Get<ray::ComputePass>()`) is the
object's Compute Pass: a shader of the project's own that runs on the graphics card every frame (the
shader guide, "Compute shaders"). `enabled` and `when` are fields; its calls:

| Call | What it does |
|---|---|
| `SetValue(property, value)`, `Value(property)` | a number setting of its shader (`[Property] float`), by its name there; its kernels see it this frame. False if there is no such setting |
| `SetColor(property, colour)` | a colour setting, linear |
| `Write(buffer, elements, count)`, `Write(buffer, vector)` | puts a list at the start of one of its shader's `[Buffer]`s before its kernels run this frame: rays to trace, places to paint. Elements are plain values as many bytes as the buffer's: `float` for `float`, `ray::Vec3` for `float3`, a struct of a `ray::Vec3` and a `uint32_t` for `uint4`. False (the Console says why) if they don't fit |
| `Restart()` | clears its textures and buffers and runs its `once` kernels again. Play and Stop do it to every pass |
| `ReadBack(resource)` | what its kernels wrote into the texture or buffer of that name, as a `ray::ComputeRead` |

A `ray::ComputeRead` is false until something has arrived; then it has `width`, `height`, `channels`,
`At(x, y, channel)`, `Sample(uv, channel)` (smoothed between texels) and `WholeAt` (whole numbers,
exactly). It is good for this frame only.

- **It is late, never slow**: the copy arrives usually two or three frames after the kernels wrote it, and
  the picture never waits for it. Call `ReadBack` every frame you want fresh numbers; stop calling and
  nothing is copied.
- **It costs a copy** of the whole resource each time, on the graphics card and again on the CPU: 256 KB for a
  256 x 256 `rg16f`. At most 16 MB. For one number out of a big picture, have a kernel gather it into a
  small `[Buffer]`.
- **Setting values doesn't start a simulation over**: `once` kernels don't run again for it while playing.
- What the code sets lasts until Stop.
- **Objects in a shader** are whole numbers: `object.ShaderId()` to send one, `ray::Object::FromShaderId(id)` for one
  read back (a ray's `SceneHit.object`; not Valid if it's gone since). Read them with `WholeAt`, not `At`. They
  aren't kept between plays: don't save them.

### The scene (`Scene.h`)

- `ray::Scene::Load(door.scene)` does the same for a `ray::SceneRef` field (false if none is chosen).
- `ray::Game::Get<Type>()` (`Game.h`): the game's one value of a component type, on no object, kept
  through every scene load until Stop (a score, flags). Singletons with fields set in the
  Inspector are always-loaded prefabs instead ([A game manager](#a-game-manager-a-singleton)).
- `ray::Scene::Load("Cave")` loads another of the game's scenes (File > Build Settings lists them)
  in place of this one, at the end of the frame: this scene's objects go, the new one's start, and
  the game's time goes on. The name is the scene file's ("Cave" for `Scenes/Cave.scene`), or its
  path in Assets (`"Levels/Cave"`); capitals don't matter. False (and the Console says why) if
  there's no such scene among the game's. In the editor, Stop goes back to the scene you pressed
  Play in. Only the always-loaded prefabs and the game's data (`ray::Game::Get`) carry over.
  Meanwhile the screen keeps the last frame of the scene before (the game goes on running) until the
  new one has settled: drawn a few frames (the light's first frames are noisy), its grass and trees
  placed around the camera, at most three seconds; the Console says how long. There's no fade of
  the engine's: a game makes its own (a black picture faded in by its UI) if it wants one.

- `ray::Scene::Spawn(prefab, position)` (or with a whole `ray::Transform`) makes an instance of a
  prefab while playing, at the top level; Stop takes it away. It's made after the running system
  finishes: the handle it gives can be kept straight away, and is `Valid()` from the next system
  on (a later phase, or the next frame), so set its components then. Spawned objects show in the
  Hierarchy while playing.
- `ray::Decals::Place(prefab, point, normal, seconds, fadeSeconds, scale, turnDegrees)` puts a decal
  on a surface while playing: an instance of a prefab with a Decal component, at `point`, facing
  into the surface whose `normal` points away from it (a `ray::Physics::Raycast` hit gives both).
  It lasts `seconds` (0: until destroyed), fades out over the last `fadeSeconds` and is removed;
  `scale` multiplies its size; `turnDegrees` turns it about the way it faces
  (`ray::Decals::RandomTurn`, the default: a different turn each time). It returns the object, as
  `Spawn` does. `ray::Decals::SetMost(count)`: the most placed decals at once (256 at first, up to
  4096): one more removes the oldest. A placed decal costs what one placed in the editor costs to
  draw; each frame one is placed, fades or goes, the scene's decals are listed again (about 0.3 ms
  of CPU time with 500 decals in the scene, less with fewer). Like every decal: at most 8 over one point, none on water
  or glass, and its glow lights nothing.
- `ray::Scene::Spawn(prefab, parent)` (and with a `ray::Transform`, placed from the parent) makes
  the instance under `parent`, after the children already there: a row added to a Scroll View or to
  any UI element that stacks its children. The parent can be an object spawned a line earlier.
  Destroying the parent takes it too. Not Valid if the parent isn't.
- `ray::Scene::All<Type>()` gives every object with a component (switched-off ones too, in no set
  order); `ray::Scene::First<Type>()` one of them, for something there is one of (the player).
  Both look only at objects with that component.

### Sound (`Sound.h`)

`ray::Sound::Play(sound, volume = 1)` plays a `ray::SoundRef` field's sound once, while playing:
not placed anywhere (heard the same wherever the camera is: a click, a stinger, a voice on a radio).
`volume` is 1 as recorded, 0 silent, a little above 1 louder. Many play at once; each ends by itself.
It returns a `ray::Sound::Playing`: `.IsPlaying()` while it plays, `.Stop()` stops it, `.Valid()` if it
started at all (not when the field is None or the file isn't a sound: the Console says why, once).
A sound's file is read the first time it plays and kept, so later plays start at once. When the game
stops, its sounds stop.

```cpp
#include <rayengine/RayEngine.h>

struct Doorbell
{
    ray::SoundRef chime;
};
RAY_COMPONENT(Doorbell, chime);

RAY_SYSTEM(RingDoorbell, ray::Phase::Gameplay, (const Doorbell& bell))
{
    if (ray::Input::Pressed(ray::Key::B))
        ray::Sound::Play(bell.chime);
}
```

**At a place.** `ray::Sound::PlayAt(sound, point, volume = 1, nearDistance = 1, farDistance = 40)` plays
it once at `point` in the world (a footstep, an impact, a door slamming): full volume within
`nearDistance` metres of the listener, quieter further off (as sound is in the open: about half at twice
Near), silent past `farDistance`, and from the left or the right as the listener turns. It stays where
it started; for a sound that moves with an object, give the object a Sound Source.

```cpp
#include <rayengine/RayEngine.h>

struct Knocker
{
    ray::SoundRef knock;
};
RAY_COMPONENT(Knocker, knock);

RAY_SYSTEM(Knock, ray::Phase::Gameplay, (const ray::Transform& transform, const Knocker& knocker))
{
    if (ray::Input::Pressed(ray::Key::K))
        ray::Sound::PlayAt(knocker.knock, transform.position);
}
```

**A Sound Source** (Add Component > Audio) plays its Sound from its object, and moves with it. Its
settings: Volume, Pitch (2 an octave up), Pitch Variation (each play a random amount higher or lower,
so a sound played often doesn't sound copied), Loop, Play on Start (as soon as the game starts, or the
object is spawned or switched on), In the World (off: heard the same everywhere, for music), Near and
Far (drawn as two blue spheres when it's selected), Falloff (Natural, as in the open air, or Linear),
Fade In and Fade Out (seconds; 0, the default, starts and stops at once, with a few milliseconds' ramp
so it doesn't click). Switching it or its object off, or destroying the object, stops it (fading out
over Fade Out). From code, `ray::SoundSource` has its settings as fields (change them while it plays:
`volume`, `pitch`, `nearDistance`, ...) and four calls: `Play(fadeSeconds = -1)` (from the start; below 0:
its own Fade In), `Stop(fadeSeconds = -1)` (below 0: its own Fade Out), `FadeTo(share, seconds)` (to
`share` of its Volume and kept there: a radio turned down while someone speaks) and `IsPlaying()`.

```cpp
#include <rayengine/RayEngine.h>

struct Radio
{
    float quietShare = 0.2f;
};
RAY_COMPONENT(Radio, quietShare);

RAY_SYSTEM(TuneRadio, ray::Phase::Gameplay, (const Radio& radio, ray::SoundSource& sound))
{
    if (ray::Input::Pressed(ray::Key::R))
    {
        if (sound.IsPlaying())
            sound.Stop(2.f);   // (fades out over 2 seconds)
        else
            sound.Play();
    }
    if (ray::Input::Pressed(ray::Key::Q))
        sound.FadeTo(radio.quietShare, 0.5f);
    if (ray::Input::Pressed(ray::Key::E))
        sound.FadeTo(1.f, 0.5f);
}
```

**The listener.** Sounds are heard from the camera, unless a Sound Listener (Add Component > Audio)
is on an object that's switched on: then from that object, facing its +Z (a third-person game puts one
on the character, so a sound beside the character is beside the player, not beside the camera behind).
With several, the first one made is used.

**Buses.** Every sound plays through a bus, a volume for a whole kind of sound: `ray::Bus::Music`,
`Ambience`, `Effects`, `Voice` and `UI`, all into `Master` (everything's volume). A Sound Source picks
its bus in the Inspector (Effects by default); `Play` and `PlayAt` use Effects, or the bus given as their
second and third argument: `ray::Sound::Play(click, ray::Bus::UI)`. For each bus:

- `ray::Sound::SetBusVolume(bus, volume)`: 0 silent to 1 full, at once (eased over a few milliseconds so a
  slider dragged doesn't crackle): the player's setting, what a settings menu's sliders set. In a built
  game it's remembered for the player's next start, beside their graphics settings; in the editor, it
  lasts until Stop. A game starts with Build Settings > Audio's Volume for each bus (100% unless set).
  `BusVolume(bus)` reads it.
- `ray::Sound::FadeBus(bus, share, seconds)`: down (or up) to `share` of its volume over `seconds`, and
  kept there, on top of the volume (the player's setting stays as it was): the music down to 0.3 while
  someone speaks, then back to 1. `BusFade(bus)` is where it is now.
- `ray::Sound::Muffle(bus, amount, seconds = 0)`: 0 clear to 1 heavily muffled (the high sounds cut,
  only the low ones left, as through a wall or under water), reached over `seconds`. `BusMuffle(bus)`.

`ray::Sound::Pause()` holds every sound but the UI bus's where it is, silent, until `Resume()`;
`IsPaused()`. The music: `ray::Sound::PlayMusic(sound, crossfadeSeconds = 1)` plays one track at a time
on the Music bus, looping; a different one crossfades from the one before, the same one again is left
playing (so it can be called every frame). `StopMusic(fadeSeconds = 1)`. When the game stops, the buses
go back to as they were (full, clear, playing). A bus named wrongly is ignored, with a Console line once.
A project's own buses (File > Build Settings > Audio: Footsteps, Weapons) are named the same way, by
their name: `ray::Sound::SetBusVolume("Footsteps", 0.8f)`, `ray::Sound::PlayAt(step, point, "Footsteps")`.
Each feeds one of the six, so it's turned down, faded and paused with that one too. Build Settings >
Audio also sets each bus's compressor and ducking (the music dropping by itself while a Voice sound
plays: no code), the limiter on Master, and `PlayMusic`'s crossfade when it's given none.

```cpp
#include <rayengine/RayEngine.h>

struct BattleMusic
{
    ray::SoundRef calm;
    ray::SoundRef battle;
    bool fighting = false;
};
RAY_COMPONENT(BattleMusic, calm, battle, fighting);

RAY_SYSTEM(ChooseMusic, ray::Phase::Gameplay, (BattleMusic& music))
{
    if (ray::Input::Pressed(ray::Key::F))
        music.fighting = !music.fighting;
    // Called every frame: the same track again is left playing; a change crossfades over 3 seconds.
    ray::Sound::PlayMusic(music.fighting ? music.battle : music.calm, 3.f);
    // A pause menu: the game's sounds held and muffled, the music turned down; its clicks on the UI bus.
    if (ray::Input::Pressed(ray::Key::Escape))
    {
        if (ray::Sound::IsPaused())
        {
            ray::Sound::Resume();
            ray::Sound::Muffle(ray::Bus::Music, 0.f, 0.3f);
            ray::Sound::FadeBus(ray::Bus::Music, 1.f, 0.3f);
        }
        else
        {
            ray::Sound::Pause();
            ray::Sound::Muffle(ray::Bus::Music, 0.7f, 0.3f);
            ray::Sound::FadeBus(ray::Bus::Music, 0.5f, 0.3f);
        }
    }
}
```

Not yet: loudness evened out on import, and sounds in a built game (only while
playing in the editor for now).

### Graphics settings (`Graphics.h`)

`ray::Graphics::Get()` → `ray::GraphicsSettings`: `display` (`ray::DisplayMode::Fullscreen` or
`Windowed`), `vsync`, `resolution` (`ray::RenderResolution::Native`, `Quality`, `Balanced`,
`Performance`: the pixels rendered, the lighting included, before upscaling), `resolutionScale` (50
to 100, 100 by default: the picture made at that percentage of the screen's width and height and
stretched to fill it; the biggest performance setting, softer below 100, the game's UI still sharp;
`resolution` works within it), `bounces` (0 to 4, 3 by default: how many times light bounces
between surfaces on its way to what you see. One of the most expensive settings: each bounce costs
about as much again, around a millisecond each on a mid-range card; 0 is direct light only, much the
cheapest, and shadowed places go dark), `lightPicking` (2, 4, 8, 16 or 32, 8 by default; another number is taken down to one of them: how many of the scene's lamps
and glowing surfaces each pixel weighs up before it picks one to be lit by. Lower is faster and noisier, and small lights among many can look
dimmer; in a scene with few lights it may not make any difference; the sun, the sky and bounce light don't change with it), `fogQuality` (`ray::FogQuality::Low` to `Ultra`: the quality of every
Fog whose Quality is Global, its default; a Fog given a Quality of its own keeps it),
`textureQuality` (`ray::TextureQuality::Full`, `Half`, `Quarter`: every texture's width and height
halved or quartered in video memory, a quarter or a sixteenth of the textures' memory; no change to
the frame time unless the textures didn't fit; textures 256 pixels and under and the UI's pictures
left alone; applied at once, with a short pause while the textures are read again). (There is
no smoke setting: soft particles' smoke is always at its finest, one volume of about 20 MB of video
memory shared by all the smoke in view.) `ray::Graphics::Set(settings)` applies them and remembers them for the player's next start
(in `%LOCALAPPDATA%\<Game name>\Settings.json`); the first time, the game's defaults (File > Build
Settings > Graphics). `ray::Graphics::Defaults()` gives those defaults (a "Reset to defaults" button:
`ray::Graphics::Set(ray::Graphics::Defaults())`); `ray::Graphics::PlayerChose()` says whether this player
has settings of their own yet (false on a first start, and on every Play in the editor), so a game can
pick its own starting settings once without undoing the player's. `ray::Game::Quit()` (`Game.h`) ends
the game. Changing the resolution (or its scale), bounce
light or fog takes a few frames to settle (the denoisers start afresh); switching full screen, a moment.

### Transform (`Transform.h`)

`position` (metres), `rotation` (a `ray::Quat`), `scale`, all relative to the parent.
`Rotate(axis, degrees)` turns it around an axis of its parent; `RotateLocal(axis, degrees)` around
its own. `Forward()`, `Right()`, `Up()` are the ways it faces: its own +Z, -X and +Y (decision 0017:
objects face +Z, as models from Blender and glTF files do; a positive X tilt turns the front down).

### Physics (`Physics.h`, `Rigidbody.h`)

`ray::Physics::Raycast(from, direction, maxDistance = 1000)` → `ray::RayHit` (`hit`, `object`,
`point`, `normal`, `distance`). `ray::Physics::Contacts()` → the `ray::Contact`s of the last physics
update (`a`, `b`, `began`, `trigger`, `Involves(o)`, `Other(o)`). `ray::Rigidbody` (a component:
its settings' fields; `HasBody()`, `Velocity()`, `SetVelocity(v)`, `AddForce(v)`, `AddImpulse(v)`).
`ray::Character` (a component: its settings' fields; `Move(v)`, `IsGrounded()`, `Velocity()`;
`Character.h`). See [Physics](#physics).

### The picture (`Picture.h`)

What the game's camera (the switched-on Camera) shows, where it is now: moves made earlier in the
frame count. Pixels count from the picture's top-left, x right and y down, as
`ray::Input::Pointer()` gives them; an Aspect Ratio's bars aren't part of the picture.

| Call | What it gives |
| --- | --- |
| `ray::Picture::Size()` | the picture in pixels (`ray::Vec2`); { 0, 0 } before the first frame is drawn |
| `ray::Picture::RayAt(pixel)` | `ray::PictureRay`: `from` (the camera), `direction` (a length of 1), `At(distance)`; false with no camera |
| `ray::Picture::Pick(pixel, maxDistance = 1000, filter)` | what is under the pixel: the first Collider on that ray, a `ray::RayHit` (as `Physics::Raycast`) |
| `ray::Picture::FromWorld(point, pixel)` | where a world point shows, in `pixel`; false if it's behind the camera (one off to the side gives a pixel outside the picture) |

### Navigation (`Navigation.h`, `NavAgent.h`)

Paths for things that walk by themselves, over the ground the engine works out from the scene's
Colliders and Terrains (the ground under a Water too, unless the agent type has a Max Water Depth: then
not where the water is deeper than that). Off until the project turns it on (View > Navigation > Use
Navigation): every call then gives nothing. Built while the game runs, nearest the camera first.
`agentType` is a type's name from View > Navigation (left out: the first). Recipes:
[an enemy that finds its way](#an-enemy-that-finds-its-way), [an animal that wanders](#an-animal-that-wanders),
[your own movement](#your-own-movement-under-a-nav-agent).

A **Nav Agent** component (`ray::NavAgent`: as a system's parameter, or `self.Get<ray::NavAgent>()`)
walks its object. Its fields (`agentType`, `speed`, `acceleration`, `stoppingDistance`, `turnSharpness`,
`avoidOthers`, `driveCharacter`) can be changed while playing. At most 256 of each agent type walk at
once. Costs about a hundredth of a millisecond an agent a frame (to be measured), nothing with none
(in the Stats panel's Navigation row). With **Avoid Others** they steer round each other and round
the nearest Rigidbodies and Characters (64 at most, within 8 m of the type's agents). A Collider
without a Rigidbody that comes, goes or moves has the ground under it worked out again in the
background (`ray::Navigation::Ready()` is false until it is); the old ground is used meanwhile.

| Call | What it does |
| --- | --- |
| `agent.SetDestination(point)` | walks there, from this frame; false if no walkable ground is near `point` (or navigation is off). Fine every frame: a point that has barely moved keeps the path |
| `agent.Stop()` | stands where it is, with no destination |
| `agent.HasDestination()` | going somewhere, not there yet |
| `agent.Arrived()` | reached the last destination (within Stopping Distance); true until the next `SetDestination` or `Stop` |
| `agent.Moving()` | walking, or still slowing down |
| `agent.PathBlocked()` | the destination can't be reached: it walks as near as it can, and stops there |
| `agent.RemainingDistance()` | metres still to walk, about (exact on the last straight) |
| `agent.DesiredVelocity()` | how it wants to move this frame, metres a second: for code that moves the object itself (Drive Character off) |

Without a Nav Agent:

| Call | What it gives |
| --- | --- |
| `ray::Navigation::FindPath(from, to, agentType)` | `ray::NavPath`: `points` (the corners, from start to end), `complete` (false: `to` can't be reached, the path goes as near as it can), `Length()`; false when there's no path at all. The ends are moved onto walkable ground within 2 m across, 4 m up or down. Costs more the longer the way: ask now and then, not every frame |
| `ray::Navigation::IsReachable(from, to, agentType)` | whether a complete path exists (costs as FindPath) |
| `ray::Navigation::NearestPoint(at, point, reach = 2, agentType)` | the walkable point nearest `at` within `reach` metres, in `point`; false if none |
| `ray::Navigation::RandomPointNear(center, radius, point, agentType)` | a walkable point picked at random within `radius` of `center`, among ground that can be walked to from it; uses `ray::Random` |
| `ray::Navigation::Ready(agentType)` | whether that type's ground is all worked out |
| `ray::Navigation::Enabled(agentType)` | whether there is navigation for that type at all (on, and such a type) |

### Debug drawing (`Debug.h`)

To see what code does: `ray::Debug::Line(from, to, colour, seconds)`, `Ray(from, direction, ...)` (the
direction's length is the line's), `Point(point, size, ...)` (a small cross), `Sphere(center, radius, ...)`,
`Box(center, halfSize, rotation, ...)` and `Text(at, text, ...)`. Colours are `ray::Color` (white when
left out). Each lasts `seconds`; 0 (the default) is this frame only, for code that draws every frame.
They show over the picture in the editor's Scene panel while playing, on top of everything (not
hidden behind walls), and go on Stop. A game build draws none, and there the calls cost next to
nothing (2 ns); in the editor a line costs about 20 ns to keep, and its drawing (a sphere is 72 lines). At most 200,000 lines (and 200,000 texts) at
once: past that they're dropped, with a warning.

### Saving and loading (`Save.h`)

**In short: `RAY_SAVED` for your components' state; the Saved component for where an object stands.**
Everything a game changes goes in a component (or `ray::Game::Get`) and is named in `RAY_SAVED`; an
object's place is kept only with a Saved component (Position ticked), so a scene's trees and walls stay
where the scene puts them.

A save holds, by field name (so a struct can change and old saves still load: a field added keeps its
default, one removed is skipped):

- every object's `RAY_SAVED` fields (`RAY_SAVED(Type, field, ...)` beside `RAY_COMPONENT`, up to 16; the
  fields may be listed in both, or in `RAY_SAVED` only); an object field (`ray::Object`, `ray::Ref<T>`)
  as where its object is in the scene, found again on loading (one spawned while playing isn't kept);
- the **Saved** component's choices: **Position** (where it stands, its turn and size; on by default) and
  **Remember When Left** (off: as the scene has it on every visit);
- what was destroyed (placed objects stay gone) and spawned (made again when they have `RAY_SAVED`
  fields or a Saved component);
- the game's data (`ray::Game::Get`) and the always-loaded objects;
- every scene the game has visited, as it was left (kept while the game runs, saved or not; gone on Stop).

| Call | What it does |
| --- | --- |
| `ray::Save::Write(slot)` | writes the game to `slot` now (a name: letters, digits, spaces, `-`, `_`; up to 60); the old one in it replaced only once the new one is whole; false if it couldn't |
| `ray::Save::Load(slot)` | at the end of the frame: the scene it was saved in opens, what it holds goes back in before any system runs; false if there's no such save |
| `ray::Save::Exists(slot)`, `Delete(slot)` | whether there's one; deletes it |
| `ray::Save::List()` | every save (`ray::SaveSlot`: `name`, `written` in seconds since 1970), newest first |
| `ray::Save::ForgetScene(scene)`, `ForgetThisScene()` | the next visit finds the scene as built |
| `ray::Save::FirstVisit()` | whether the scene playing is new to this game |

Saves are written to the player's own folder for the game (`%LOCALAPPDATA%\<Game>\Saves`, as
`<slot>.save`: readable JSON); while playing in the editor, to `%LOCALAPPDATA%\<Game> (Editor)\Saves`,
so testing never touches a player's saves. Not kept yet: physics movement (a thrown object's speed) and
where an animation is; objects carried from one scene to the next other than always-loaded ones. Cost
(measured, the test "Saving: Save::Write ..."): nothing while playing; about 20 µs for each object with
something to keep when a save is written, and the same when a scene is left (it's remembered): 5,000 such
objects took 105 ms to write (a 760 KB file) and 175 ms to leave and enter with the save loaded. Objects
with nothing saved cost nothing (20,000 of them: 0.06 ms).

### Time (`Time.h`)

`ray::Time::Delta()` (seconds since the last frame: multiply speeds by it; 0 on Play's first frame;
a long hitch counts as at most 0.25 s), `ray::Time::Elapsed()` (seconds since Play),
`ray::Time::Frame()` (frames since Play).

`ray::Time::SetScale(scale)` sets how fast the game's time runs from the next frame: 0 stops it (a
pause menu: [the recipe](#a-pause-menu)), 1 as made, 0.5 slow motion. `Delta()` and `Elapsed()` follow
it, and so do physics, animation and particles; the game's code keeps running (its menus work), and the
water, clouds and wind keep moving. `ray::Time::Scale()` is the scale now; `ray::Time::RealDelta()` the
frame's seconds as they really passed (for what moves while paused). Stop puts it back to 1.

### Input (`Input.h`)

`ray::Input::Held(ray::Key::Space)` (down now), `ray::Input::Pressed(key)` (went down this frame),
the same for `ray::MouseButton::Left`, `Right`, `Middle`; `ray::Input::MouseMove()` (pixels this
frame), `ray::Input::Scroll()`, `ray::Input::Captured()`; the cursor: `ray::Input::SetCursor(ray::Cursor::Locked)`
or `Free` (free as play starts; see Play mode), `ray::Input::GetCursor()`, and `ray::Input::Pointer()` (where
the pointer is over the game's picture, pixels from its top-left; { -1, -1 } while it's elsewhere or
the cursor is locked). Keys are named by what's printed on them:
`A` to `Z`, `Num0` to `Num9`, `Space`, `Enter`, `Escape` (in the editor, with the cursor locked, it also frees the mouse; the game gets the press all the same, so a pause menu opens on it), `Tab`, `Backspace`,
`LeftShift`, `RightShift`, `LeftCtrl`, `RightCtrl` (on a Mac too, the Control keys, not Cmd), `LeftAlt`, `RightAlt`, the arrows `Up`, `Down`,
`Left`, `Right`, `F1` to `F12`, `PageUp`, `PageDown`, `Home`, `End`. `ray::Input::Back()`: Esc or a controller's B pressed this frame, for
closing a menu (the game decides what Back does).

**Game controllers** need nothing set up: plug one in (Xbox, PlayStation, Switch Pro and most others;
their buttons in the same places). They're the game's all the time it plays, the mouse captured or
not.

| Call | What it gives |
| --- | --- |
| `ray::Input::Held(ray::GamepadButton::A)`, `Pressed(...)` | down now; went down this frame (one frame per press) |
| `ray::Input::LeftStick()`, `RightStick()` | `ray::Vec2`: x right, y up (pushed away), each -1 to 1, never longer than 1, exactly 0 at rest (a small dead zone taken off) |
| `ray::Input::LeftTrigger()`, `RightTrigger()` | how far pulled, 0 to 1 |
| `ray::Input::GamepadConnected()` | whether one is there |
| `ray::Input::Move()` | which way to walk from W A S D, the arrows or the left stick: x right, y forward, never longer than 1 (a stick part way, less: walking slowly) |

Buttons go by an Xbox controller's names: `A` (the bottom face button: Cross on PlayStation), `B`
(right), `X` (left), `Y` (top), `LeftBumper`, `RightBumper`, `View`, `Menu` (pausing), `LeftStick` and
`RightStick` (pressed in), the d-pad's `Up`, `Down`, `Left`, `Right`, and `LeftTrigger` and
`RightTrigger` as buttons (pulled past halfway). Every call takes a controller number last, 0 (the
first connected, the default) to 3: `ray::Input::LeftStick(1)` for a second player's. A stick is how
far it's pushed, not how far it moved: for looking around, multiply by degrees a second and
`ray::Time::Delta()` (the first-person recipe does), not by the mouse's degrees per pixel. Not yet:
rumble, and changing which button does what (a game's settings menu, later).

### The Console (`Log.h`)

`ray::Log::Info(text)`, `ray::Log::Warning(text)`, `ray::Log::Error(text)`. Build text with `+` and
`std::to_string(number)`. Print when something happens, not every frame.

### Math (`Math.h`)

`ray::Vec3` (`x`, `y`, `z`; `+ - *`, `Length()`, `Normalized()`, `Vec3::Up()`, `Right()`,
`Forward()`), `ray::Dot`, `ray::Cross`, `ray::Lerp`, `ray::Quat` (`Quat::AxisAngle(axis, degrees)`,
`Quat::Euler(degrees)` as the Inspector's rotation, `*` to combine, `Rotate(v)`), `ray::Vec2`,
`ray::Color`. Y is up; objects, cameras and lights face +Z (decision 0017), so an object's right is
-X (`Vec3::Right()`); a positive X tilt turns the front down; distances are metres, angles degrees.

## Giving your game to others

**File > Build Game** makes the game for the system the editor runs on: a folder on Windows and Linux, one app on a Mac.
Copy it whole; it needs nothing installed.

Built games are **unsigned**: nothing in them proves to the player's system who made them.
- **On Windows**, a downloaded game may bring up a warning the first time; the player chooses to run it anyway.
- **On a Mac**, a downloaded game is stopped the first time. The player opens **System Settings > Privacy & Security**, scrolls
  down to the message about the game, presses **Open Anyway** and confirms, once. Tell them so where they download it, and
  that it needs an M3 chip or newer and macOS 26 or later. The game has a seal that it is whole (an "ad hoc" signature), so
  don't change anything inside the app after building it: macOS then says it's damaged. Zip it with Finder's Compress.

If you sell a game for the Mac you may want your own Apple developer account (paid, yearly): with it you sign the game and
have Apple check it ("notarize"), and players aren't stopped. The engine doesn't do that for you. Leave
`libmetalirconverter.dylib` in the app's `Frameworks` folder exactly as it is: it is Apple's own, under Apple's licence
(in the game's `licenses` folder: read it before you sell a game with it).

## Limits, and what comes next

- Saving code while playing stops play (above): changing code in a running game comes later, if
  ever.
- Text is short (`ray::Text`, 63 bytes):
  that holds for a UI Text's words set from code too (`ray::Label`'s `text`), while one typed in
  the Inspector can be longer (code reads its first 63 bytes and, unless it changes them, leaves the
  rest as typed). A Text's font is chosen in the Inspector only. Its marks work from code as typed
  (`label->text = "Score: <b>10</b>"`), and count towards the 63 bytes. Setting the same words
  each frame costs nothing extra: a Text is laid out again only when they change.
- An object placed in a scene can't yet be kept across scene loads (only always-loaded prefabs are);
  a Rigidbody on an always-loaded prefab starts still in each new scene.
- Moving an object under another while playing, and destroying a part on its own, aren't there yet.
- A camera's roll (turning about its forward) isn't followed: the view stays level. Forces at a point and
  spinning (torque) later.
- The Inspector while playing: no gizmos in the Scene (the Transform's numbers move things), and an
  object reference field can't be changed.
- Animation (A3): one layer for now (no upper body playing its own clip), no events at a moment of a
  clip (a footstep's sound), no root motion (a clip that moves the character itself), and no 2D blends
  (strafing); they come in A6. Objects are held on bones by Sockets, set up in the editor (A4): a
  socket is an object, so `ray::Object::Find("RightHand Socket").WorldPosition()` is where the hand
  is. Equipping while playing (moving an object into a socket) waits for reparenting while playing.

## For agents

- Write systems the way [Get once](#pointing-at-other-objects-and-get-once) says, and check code you
  generate or review for it: the object's own components as parameters; another object through a
  `ray::Object` field (listed, so it's dragged in) with one `Get` per component at the top of the
  system, in a local reused below; no `Find` by name or `Scene::First` every frame; no `ray::Ref` in
  examples or recipes.
- The public headers (`include/rayengine/`) are the contract: a project's code sees nothing else
  of the engine. Every declaration there has a comment saying what it does; the test
  `Public headers: every public declaration says what it does` fails if one is missing.
- Every ` ```cpp ` block in this guide is compiled: it must appear line for line in `tests/code/`
  (the test library), checked by `Public headers: the guide's examples are compiled`. Examples that
  aren't meant to compile use another fence.
- How the engine side works: `src/play/` (`GameCode` loads the library, `ProjectComponents` makes
  its components value components, `GameRuntime` runs the systems and restores on Stop,
  `CodeBuild` runs CMake) and decision 0012.
- Changing what the library and the engine pass between them (`include/rayengine/detail/Api.h`)
  means raising `kApiVersion`, so libraries built against the old headers are rebuilt.
