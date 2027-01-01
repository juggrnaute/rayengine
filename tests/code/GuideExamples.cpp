// RayEngine - the guide's recipes (docs/code.md), compiled into the test library: the test
// "Public headers: the guide's examples are compiled" checks every ```cpp block there is here.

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

// Everything the game remembers while it runs, on no object (ray::Game::Get<GameState>()).
struct GameState
{
    int coins = 0;
    int lives = 3;
    int checkpoint = 0;
    bool hasCaveKey = false;
};
RAY_COMPONENT(GameState, coins, lives, checkpoint, hasCaveKey);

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

// Animation A6, docs/code.md "Layers": the upper body waves while the legs keep the base's clip.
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

// Animation A6b, docs/code.md "Events": a clip's events heard by game code.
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

// docs/code.md, "A third-person player".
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

// docs/code.md, "Root motion": a controller of its own applying the clip's travel (Report Only).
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

// docs/code.md, "The engine's components": a torch that flickers.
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

// A red flash when hurt.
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

// Day and night.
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

// The code guide's "Pointing at other objects, and Get once".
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

// The code guide's ray::Ref ("Keeping a component"): the player's Health, kept between frames.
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

// The code guide's "From scripts to components and systems".
struct Turner
{
    float degreesPerSecond = 90.f;
};
RAY_COMPONENT(Turner, degreesPerSecond);

RAY_SYSTEM(Turn, ray::Phase::Gameplay, (ray::Transform& transform, const Turner& turner))
{
    transform.Rotate(ray::Vec3::Up(), turner.degreesPerSecond * ray::Time::Delta());
}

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

// The code guide's "A HUD", "A pause menu" and "A settings menu" recipes.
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

// The code guide's "Sound" example.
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

// The code guide's "Sound" examples: the music and a pause.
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

// The code guide's "Sound" examples: at a place, and a Sound Source.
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

// ---- Navigation (N2, N3): docs/code.md "An enemy that finds its way", "An animal that wanders", "Your own movement under a Nav Agent" ----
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

// The code guide's "Weather" recipe.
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
