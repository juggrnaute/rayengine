// RayEngine - ready-made objects with their code (CodeTemplates.h).

#include "editor/CodeTemplates.h"

#include "scene/Theme.h"

#include <cstdio>

namespace ray
{
    namespace
    {
        // ---- The guide's recipes (docs/code.md), line for line --------------------------------------

        const char* const kHudCode = R"rcode(#include <rayengine/RayEngine.h>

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
)rcode";

        const char* const kPauseMenuCode = R"rcode(#include <rayengine/RayEngine.h>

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
)rcode";

        const char* const kSettingsMenuCode = R"rcode(#include <rayengine/RayEngine.h>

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
)rcode";

        const char* const kWeatherCode = R"rcode(#include <rayengine/RayEngine.h>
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
)rcode";

        const char* const kFirstPersonCode = R"rcode(#include <rayengine/RayEngine.h>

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
)rcode";

        const char* const kThirdPersonCode = R"rcode(#include <rayengine/RayEngine.h>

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
)rcode";

        // ---- Building the objects -------------------------------------------------------------------

        // A prefab file's entities as they're made: each under its parent, fixed ids (so the object
        // fields can name them: "~/<id>").
        struct Builder
        {
            PrefabFileData data;

            PrefabEntityData& Add(const char* id, const char* name, const char* parent)
            {
                PrefabEntityData e;
                e.id = id;
                e.name = name;
                e.parent = parent ? parent : "";
                data.entities.push_back(e);
                return data.entities.back();
            }
        };

        // Component IDs unique in the file ("Type#0001", "Type#0002", ...): given once it's built.
        PrefabFileData Numbered(PrefabFileData data)
        {
            int next = 0;
            char tag[8];
            for (PrefabEntityData& entity : data.entities)
                for (ComponentData& component : entity.components)
                {
                    std::snprintf(tag, sizeof(tag), "%04x", ++next);
                    component.id = component.Type() + "#" + tag;
                }
            return data;
        }

        ComponentData Component(const char* type, const char* tag, Json::Value fields = Json::Value(Json::objectValue))
        {
            ComponentData c;
            c.id = std::string(type) + "#" + tag;
            c.fields = fields;
            return c;
        }

        Json::Value Colour(float r, float g, float b)
        {
            Json::Value c(Json::arrayValue);
            c.append(r), c.append(g), c.append(b);
            return c;
        }

        // A Rect: Fixed size, or Fit ("" width or height: Fit).
        Json::Value Rect(float width, float height)
        {
            Json::Value r(Json::objectValue);
            if (width > 0.f)
                r["width"] = width;
            else
                r["widthSize"] = "Fit";
            if (height > 0.f)
                r["height"] = height;
            else
                r["heightSize"] = "Fit";
            return r;
        }

        // Stacked children: a Column (or Row), centred.
        Json::Value Stack(const char* way, float gap)
        {
            Json::Value r = Rect(0.f, 0.f);
            r["stack"] = way;
            r["gap"] = gap;
            r["align"] = "Centre";
            r["cross"] = "Centre";
            return r;
        }

        Json::Value Words(const char* text, float size)
        {
            Json::Value w(Json::objectValue);
            w["text"] = text;
            w["size"] = size;
            w["wrap"] = false;
            return w;
        }

        // A Text on its own (as big as its words).
        // `width` above 0: that wide whatever it says (a value that changes: the layout around it stays
        // still), else as wide as its words.
        void AddText(Builder& b, const char* id, const char* name, const char* parent, const char* text, float size, float width = 0.f)
        {
            PrefabEntityData& e = b.Add(id, name, parent);
            e.components = { Component("UiRect", "r000", Rect(width, 0.f)), Component("Label", "l000", Words(text, size)) };
        }

        // A Button with its words, as Create > UI > Button makes one.
        void AddButton(Builder& b, const char* id, const char* name, const char* parent, const char* text)
        {
            Json::Value words = UiCreatedButtonWords();
            words["text"] = text;
            PrefabEntityData& e = b.Add(id, name, parent);
            e.components = { Component("UiRect", "r000", Rect(300.f, 60.f)), Component("Panel", "p000", UiCreatedPanel("Button")),
                Component("Button", "b000"), Component("Label", "l000", words) };
        }

        // A screen-covering dimmed backdrop (what's behind a menu, darker).
        void AddBackdrop(Builder& b, const char* id, const char* parent)
        {
            Json::Value rect(Json::objectValue);
            rect["pinX"] = "Stretch";
            rect["pinY"] = "Stretch";
            Json::Value panel(Json::objectValue);
            panel["colour"] = Colour(0.f, 0.f, 0.f);
            panel["opacity"] = 0.6;
            PrefabEntityData& e = b.Add(id, "Backdrop", parent);
            e.components = { Component("UiRect", "r000", rect), Component("Panel", "p000", panel) };
        }

        Json::Value Ref(const char* id)
        {
            return Json::Value(std::string("~/") + id);
        }

        PrefabFileData BuildHud()
        {
            Builder b;
            PrefabEntityData& root = b.Add("a1000000", "HUD", nullptr);
            Json::Value hud(Json::objectValue);
            hud["healthBar"] = Ref("a1000001");
            hud["coinText"] = Ref("a1000002");   // (the player: dragged in, it's in the scene)
            root.components = { Component("Screen", "s000"), Component("Hud", "h000", hud) };
            // The health bar, top left; the coins under it.
            Json::Value barRect = Rect(400.f, 24.f);
            barRect["x"] = 40.0;
            barRect["y"] = 40.0;
            PrefabEntityData& bar = b.Add("a1000001", "Health", "a1000000");
            bar.components = { Component("UiRect", "r000", barRect), Component("Panel", "p000", UiCreatedPanel("ProgressBar")),
                Component("ProgressBar", "g000") };
            Json::Value coinRect = Rect(0.f, 0.f);
            coinRect["x"] = 40.0;
            coinRect["y"] = 80.0;
            PrefabEntityData& coins = b.Add("a1000002", "Coins", "a1000000");
            coins.components = { Component("UiRect", "r000", coinRect), Component("Label", "l000", Words("Coins: 0", 32.f)) };
            return Numbered(b.data);
        }

        PrefabFileData BuildPauseMenu()
        {
            Builder b;
            // The root stays on (its system opens the menu); the two Screens are off until then.
            PrefabEntityData& root = b.Add("b2000000", "Pause Menu", nullptr);
            Json::Value pause(Json::objectValue);
            pause["menuScreen"] = Ref("b2100000");
            pause["settingsScreen"] = Ref("b2200000");
            pause["creditsScreen"] = Ref("b2300000");
            pause["resumeButton"] = Ref("b2100003");
            pause["settingsButton"] = Ref("b2100004");
            pause["creditsButton"] = Ref("b2100007");
            pause["quitButton"] = Ref("b2100005");
            pause["settingsBackButton"] = Ref("b2200020");
            pause["creditsBackButton"] = Ref("b2300004");
            root.components = { Component("PauseMenu", "m000", pause) };

            // The pause menu's page: a title and four Buttons, centred, over the game darkened.
            Json::Value menuOrder(Json::objectValue);
            menuOrder["order"] = 10;
            PrefabEntityData& menu = b.Add("b2100000", "Pause Screen", "b2000000");
            menu.active = false;
            menu.components = { Component("Screen", "s000", menuOrder) };
            AddBackdrop(b, "b2100001", "b2100000");
            PrefabEntityData& column = b.Add("b2100002", "Column", "b2100000");
            column.components = { Component("UiRect", "r000", Stack("Column", 16.f)) };
            {
                Json::Value at = column.components[0].fields;
                at["pinX"] = "Centre";
                at["pinY"] = "Middle";
                column.components[0].fields = at;
            }
            AddText(b, "b2100006", "Title", "b2100002", "Paused", 64.f);
            AddButton(b, "b2100003", "Resume", "b2100002", "Resume");
            AddButton(b, "b2100004", "Settings", "b2100002", "Settings");
            AddButton(b, "b2100007", "Credits", "b2100002", "Credits");
            AddButton(b, "b2100005", "Quit", "b2100002", "Quit");

            // The credits page (2026-11-20): a Text with a Credits component, which the game's
            // credits fill, in a Scroll View; and Back.
            Json::Value creditsOrder(Json::objectValue);
            creditsOrder["order"] = 12;
            PrefabEntityData& creditsPage = b.Add("b2300000", "Credits Screen", "b2000000");
            creditsPage.active = false;
            creditsPage.components = { Component("Screen", "s000", creditsOrder) };
            AddBackdrop(b, "b2300001", "b2300000");
            PrefabEntityData& creditsColumn = b.Add("b2300002", "Column", "b2300000");
            Json::Value creditsColumnRect = Stack("Column", 16.f);
            creditsColumnRect["pinX"] = "Centre";
            creditsColumnRect["pinY"] = "Middle";
            creditsColumn.components = { Component("UiRect", "r000", creditsColumnRect) };
            AddText(b, "b2300003", "Title", "b2300002", "Credits", 56.f);
            {
                Json::Value scrollRect = Rect(1000.f, 640.f);
                scrollRect["stack"] = "Column";
                scrollRect["cross"] = "Stretch";
                scrollRect["paddingX"] = 24.0;
                scrollRect["paddingY"] = 16.0;
                Json::Value scrollPanel(Json::objectValue);
                scrollPanel["colour"] = Colour(0.f, 0.f, 0.f);
                scrollPanel["opacity"] = 0.35;
                scrollPanel["cornerRadius"] = 8.0;
                PrefabEntityData& scroll = b.Add("b2300005", "Scroll View", "b2300002");
                scroll.components = { Component("UiRect", "r000", scrollRect), Component("Panel", "p000", scrollPanel),
                    Component("ScrollView", "v000") };
                Json::Value textRect = Rect(952.f, 0.f);   // (the view's inside: wrapped to it, as tall as it says)
                Json::Value words(Json::objectValue);
                words["text"] = "The game's credits";
                words["size"] = 24.0;
                words["wrap"] = true;
                PrefabEntityData& text = b.Add("b2300006", "Credits Text", "b2300005");
                text.components = { Component("UiRect", "r000", textRect), Component("Label", "l000", words),
                    Component("GameCredits", "g000") };
            }
            AddButton(b, "b2300004", "Back", "b2300002", "Back");

            // The settings page: a row for each setting, and Back.
            Json::Value settingsOrder(Json::objectValue);
            settingsOrder["order"] = 11;
            Json::Value settings(Json::objectValue);
            settings["fullScreenToggle"] = Ref("b2200011");
            settings["vsyncToggle"] = Ref("b2200013");
            settings["resolutionSlider"] = Ref("b2200017");
            settings["resolutionText"] = Ref("b2200018");
            settings["scaleSlider"] = Ref("b2200019");
            settings["scaleText"] = Ref("b2200027");
            settings["bouncesSlider"] = Ref("b2200031");
            settings["bouncesText"] = Ref("b2200033");
            settings["lightSlider"] = Ref("b2200043");
            settings["lightText"] = Ref("b2200045");
            settings["fogSlider"] = Ref("b2200035");
            settings["fogText"] = Ref("b2200037");
            settings["textureSlider"] = Ref("b2200039");
            settings["textureText"] = Ref("b2200041");
            PrefabEntityData& page = b.Add("b2200000", "Settings Screen", "b2000000");
            page.active = false;
            Json::Value volumes(Json::objectValue);
            volumes["masterSlider"] = Ref("b2200061");
            volumes["masterText"] = Ref("b2200063");
            volumes["musicSlider"] = Ref("b2200065");
            volumes["musicText"] = Ref("b2200067");
            volumes["effectsSlider"] = Ref("b2200069");
            volumes["effectsText"] = Ref("b2200071");
            volumes["voiceSlider"] = Ref("b2200073");
            volumes["voiceText"] = Ref("b2200075");
            volumes["ambienceSlider"] = Ref("b2200077");
            volumes["ambienceText"] = Ref("b2200079");
            page.components = { Component("Screen", "s000", settingsOrder), Component("SettingsMenu", "m000", settings),
                Component("VolumeMenu", "v000", volumes) };
            AddBackdrop(b, "b2200001", "b2200000");
            // Two columns side by side, centred: the graphics (with Back), and the sound.
            PrefabEntityData& columns = b.Add("b2200050", "Columns", "b2200000");
            Json::Value columnsRect = Stack("Row", 80.f);
            columnsRect["pinX"] = "Centre";
            columnsRect["pinY"] = "Middle";
            columnsRect["cross"] = "Start";
            columns.components = { Component("UiRect", "r000", columnsRect) };
            PrefabEntityData& list = b.Add("b2200002", "Graphics Column", "b2200050");
            Json::Value listRect = Stack("Column", 18.f);
            listRect["cross"] = "Start";
            list.components = { Component("UiRect", "r000", listRect) };
            AddText(b, "b2200003", "Title", "b2200002", "Graphics", 56.f);
            PrefabEntityData& sound = b.Add("b2200051", "Sound Column", "b2200050");
            sound.components = { Component("UiRect", "r000", listRect) };
            AddText(b, "b2200052", "Title", "b2200051", "Sound", 56.f);
            // A row: a Toggle and its words.
            auto toggleRow = [&](const char* rowId, const char* toggleId, const char* textId, const char* words) {
                PrefabEntityData& row = b.Add(rowId, words, "b2200002");
                row.components = { Component("UiRect", "r000", Stack("Row", 16.f)) };
                PrefabEntityData& toggle = b.Add(toggleId, "Toggle", rowId);
                toggle.components = { Component("UiRect", "r000", Rect(32.f, 32.f)), Component("Panel", "p000", UiCreatedPanel("Toggle")),
                    Component("Toggle", "t000") };
                AddText(b, textId, "Label", rowId, words, 28.f);
            };
            toggleRow("b2200010", "b2200011", "b2200021", "Full Screen");
            toggleRow("b2200012", "b2200013", "b2200022", "VSync");
            // A row: words, a Slider, and its value. The words and the value at fixed widths: the sliders
            // line up, and the page doesn't move as the value's words change length (2026-11-13:
            // "as the Resolution slider goes back and forth, the UI repositions which is jarring").
            auto sliderRow = [&](const char* rowId, const char* sliderId, const char* textId, const char* words, float low, float high,
                                 float value, const char* column = "b2200002") {
                PrefabEntityData& row = b.Add(rowId, words, column);
                row.components = { Component("UiRect", "r000", Stack("Row", 16.f)) };
                AddText(b, textId, "Label", rowId, words, 28.f, 230.f);
                Json::Value slider(Json::objectValue);
                slider["minimum"] = low;
                slider["maximum"] = high;
                slider["wholeNumbers"] = true;
                slider["value"] = value;
                PrefabEntityData& s = b.Add(sliderId, "Slider", rowId);
                s.components = { Component("UiRect", "r000", Rect(300.f, 28.f)), Component("Slider", "s000", slider) };
            };
            sliderRow("b2200016", "b2200017", "b2200024", "Resolution", 0.f, 3.f, 1.f);   // (Balanced: Performance to Native)
            AddText(b, "b2200018", "Resolution Name", "b2200016", "Balanced", 28.f, 180.f);
            sliderRow("b2200025", "b2200019", "b2200026", "Resolution Scale", 50.f, 100.f, 100.f);
            AddText(b, "b2200027", "Resolution Scale Value", "b2200025", "100%", 28.f, 180.f);
            // (Every graphics setting has its row: a new one in GameGraphics gets one here, and its lines
            // in the code above; CodeTemplateTests checks.)
            sliderRow("b2200030", "b2200031", "b2200032", "Bounces", 0.f, 4.f, 3.f);   // (0: direct light only)
            AddText(b, "b2200033", "Bounces Value", "b2200030", "3", 28.f, 180.f);
            sliderRow("b2200042", "b2200043", "b2200044", "Light Picking", 0.f, 4.f, 2.f);   // (8: 2, 4, 8, 16, 32)
            AddText(b, "b2200045", "Light Picking Value", "b2200042", "8", 28.f, 180.f);
            sliderRow("b2200034", "b2200035", "b2200036", "Fog Quality", 0.f, 3.f, 2.f);   // (High: Low to Ultra)
            AddText(b, "b2200037", "Fog Quality Name", "b2200034", "High", 28.f, 180.f);
            sliderRow("b2200038", "b2200039", "b2200040", "Texture Quality", 0.f, 2.f, 2.f);   // (Full: Quarter to Full)
            AddText(b, "b2200041", "Texture Quality Name", "b2200038", "Full", 28.f, 180.f);
            AddButton(b, "b2200020", "Back", "b2200002", "Back");
            // The sound's volumes (sound S3c): a row each, 0 to 100%.
            const char* const buses[5][5] = { { "b2200060", "b2200061", "b2200062", "b2200063", "Master" },
                { "b2200064", "b2200065", "b2200066", "b2200067", "Music" }, { "b2200068", "b2200069", "b2200070", "b2200071", "Effects" },
                { "b2200072", "b2200073", "b2200074", "b2200075", "Voice" }, { "b2200076", "b2200077", "b2200078", "b2200079", "Ambience" } };
            for (const auto& bus : buses)
            {
                sliderRow(bus[0], bus[1], bus[2], bus[4], 0.f, 100.f, 100.f, "b2200051");
                AddText(b, bus[3], (std::string(bus[4]) + " Value").c_str(), bus[0], "100%", 28.f, 90.f);
            }
            return Numbered(b.data);
        }

        // A falling Particle Emitter, turned upside down (an emitter gives off along its up).
        ComponentData Falling(float speed, float spread, float lifetime, float wind, float turbulence, float size, float stretch,
            float brightness, const Json::Value& lit)
        {
            Json::Value e(Json::objectValue);
            e["rate"] = 0.0;   // (the Weather's system sets it while playing: nothing falls in clear weather)
            e["burstAtStart"] = false;
            e["radius"] = 18.0;
            e["speed"] = speed;
            e["speedVariety"] = 0.15;
            e["spread"] = spread;
            e["lifetime"] = lifetime;
            e["lifetimeVariety"] = 0.2;
            e["gravity"] = 0.3;
            e["wind"] = wind;
            e["turbulence"] = turbulence;
            e["shader.StartSize"] = size;
            e["shader.EndSize"] = size;
            e["shader.Stretch"] = stretch;
            e["shader.Brightness"] = brightness;
            e["shader.StartColor"] = Colour(0.7f, 0.75f, 0.8f);
            e["shader.EndColor"] = Colour(0.7f, 0.75f, 0.8f);
            e["shader.LitColor"] = lit;
            e["shader.FadeOut"] = 0.1;
            e["shader.RotationVariety"] = 0.0;
            return Component("ParticleEmitter", "e000", e);
        }

        PrefabFileData BuildWeather()
        {
            // The recipe's steps: Weather, with its Rain, Snow and Lightning under it, each dragged in.
            // Its Atmosphere is the scene's (filled in when placed: CodeTemplate::sceneField).
            Builder b;
            PrefabEntityData& root = b.Add("e5000000", "Weather", nullptr);
            Json::Value weather(Json::objectValue);
            weather["rain"] = Ref("e5000001");
            weather["snow"] = Ref("e5000002");
            weather["lightning"] = Ref("e5000003");
            root.components = { Component("Weather", "w000", weather) };
            // Rain as tuned in the author's beach scene (2026-11-26, seen at 465 x 281: streaks thinner than
            // about 3 cm vanish at a low rendering resolution). Snow: a first guess, not seen.
            PrefabEntityData& rain = b.Add("e5000001", "Rain", "e5000000");
            rain.position = donut::math::float3(0.f, 12.f, 0.f);
            rain.rotation = donut::math::float3(180.f, 0.f, 0.f);
            rain.components = { Falling(13.f, 3.f, 1.6f, 0.6f, 0.f, 0.03f, 0.07f, 0.3f, Colour(0.6f, 0.66f, 0.72f)) };
            PrefabEntityData& snow = b.Add("e5000002", "Snow", "e5000000");
            snow.position = donut::math::float3(0.f, 12.f, 0.f);
            snow.rotation = donut::math::float3(180.f, 0.f, 0.f);
            snow.components = { Falling(1.5f, 25.f, 8.f, 1.f, 1.5f, 0.035f, 0.f, 0.5f, Colour(0.85f, 0.88f, 0.92f)) };
            snow.components.front().id = "ParticleEmitter#e001";
            snow.components.front().fields["gravity"] = 0.0;
            PrefabEntityData& lightning = b.Add("e5000003", "Lightning", "e5000000");
            lightning.position = donut::math::float3(0.f, 300.f, 0.f);
            Json::Value light(Json::objectValue);
            light["intensity"] = 0.0;   // (the Weather's system flashes it in a storm)
            light["temperature"] = 9000.0;
            lightning.components = { Component("PointLight", "l000", light) };
            return Numbered(b.data);
        }

        PrefabFileData BuildFirstPerson()
        {
            // The recipe's steps: the player, with a Character and First Person; under it, Head at eye
            // height with a Camera.
            Builder b;
            PrefabEntityData& root = b.Add("c3000000", "First Person Player", nullptr);
            root.components = { Component("Character", "c000"), Component("FirstPerson", "f000") };
            PrefabEntityData& head = b.Add("c3000001", "Head", "c3000000");
            head.position = donut::math::float3(0.f, 1.6f, 0.f);
            head.components = { Component("Camera", "c000") };
            return Numbered(b.data);
        }

        PrefabFileData BuildThirdPerson()
        {
            // The player, with a Character and Third Person; its model goes under it. Its camera, Player
            // Camera, is an object of its own at the top, not under the player, which turns as it runs
            // (left out when the scene has one: CodeTemplate::cameraObject).
            Builder b;
            PrefabEntityData& root = b.Add("d4000000", "Third Person Player", nullptr);
            root.components = { Component("Character", "c000"), Component("ThirdPerson", "t000") };
            PrefabEntityData& camera = b.Add("d4000001", "Player Camera", nullptr);
            camera.components = { Component("Camera", "c000") };
            return Numbered(b.data);
        }
    }

    const std::vector<CodeTemplate>& CodeTemplates()
    {
        static const std::vector<CodeTemplate> templates = {
            { "UI", "HUD", "A HUD: health and coins",
                "A health bar and a coin count, top left: the guide's recipe, its code put in the Code folder if it isn't "
                "there and its objects made. Then drag the player into its Hud's Player, and give the player a Player Stats.",
                { { "Hud.cpp", kHudCode } }, { "PlayerStats", "Hud" }, &BuildHud },
            { "UI", "Pause Menu", "A pause menu",
                "A pause menu with a settings page: Esc or a controller's Menu button opens it and stops the game's time; "
                "Resume, Settings (the graphics settings and the sound's volumes), Credits (the game's, filled in by the engine), Quit. The guide's recipes, their code put in the Code folder if "
                "it isn't there and their objects made, every field filled in: it works as it is.",
                { { "PauseMenu.cpp", kPauseMenuCode }, { "SettingsMenu.cpp", kSettingsMenuCode } }, { "PauseMenu", "SettingsMenu", "VolumeMenu" },
                &BuildPauseMenu },
            { "Player", "First Person Player", "A first-person player",
                "A player to walk around as: WASD or a controller's left stick, the mouse or right stick looks, Space or A "
                "jumps. The guide's recipe, its code put in the Code folder if it isn't there and its objects made (the "
                "player and its Head with the Camera), placed where the view looks.",
                { { "FirstPerson.cpp", kFirstPersonCode } }, { "FirstPerson" }, &BuildFirstPerson, true },
            { "Player", "Third Person Player", "A third-person player",
                "A player the camera follows from behind: WASD runs the way the camera looks, the mouse circles it. The "
                "guide's recipe, its code put in the Code folder if it isn't there, the player placed where the view looks "
                "and a Player Camera made. Then put your character's model under it and pick its Idle and Run clips.",
                { { "ThirdPerson.cpp", kThirdPersonCode } }, { "ThirdPerson" }, &BuildThirdPerson, true, "Player Camera" },
            { "World", "Weather", "Weather",
                "Weather that changes: clear, overcast, rain, a storm or snow, easing from one to the next, the ground "
                "soaking and drying, rain and snow falling round the camera, lightning in a storm. The guide's recipe, its "
                "code put in the Code folder if it isn't there and its objects made (Weather, with its Rain, Snow and "
                "Lightning under it). Its Atmosphere is filled in when the scene has an object with Clouds: that object "
                "also needs a Surface Effect, Fog and Wind. Then press Play and change Weather (0 to 4).",
                { { "Weather.cpp", kWeatherCode } }, { "Weather" }, &BuildWeather, false, nullptr, { "Weather", "atmosphere", "Clouds" } },
        };
        return templates;
    }
}
