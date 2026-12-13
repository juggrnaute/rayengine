// RayEngine - saving and loading the game: what RAY_SAVED names (Component.h), on every object that has
// it, the game's own data (ray::Game::Get), the always-loaded objects, what was destroyed or spawned, and
// what each scene visited was like when it was left. A save is a slot, a short name ("quicksave",
// "slot1"), written to the player's own folder for the game; in the editor, to one of its own (so testing
// never touches a player's saves). docs/code.md, "Saving and loading", says what is kept.
#pragma once

#include "rayengine/SceneRef.h"
#include "rayengine/detail/Api.h"

#include <cstdint>
#include <string>
#include <vector>

namespace ray
{
    // A save slot (Save::List): its name, and when it was written.
    struct SaveSlot
    {
        // The slot's name, as Save::Write was given it.
        std::string name;
        // When it was written: seconds since 1970 (UTC).
        int64_t written = 0;
    };

    namespace Save
    {
        // Writes the game to `slot` now: every object's RAY_SAVED fields (and the Saved component's
        // choices), the game's data, the always-loaded objects, and every scene visited as it was left.
        // An old save in the slot is replaced only once the new one is written whole. A name is letters,
        // digits, spaces, - and _ (up to 60). False if it couldn't be written (the Console says why).
        inline bool Write(const std::string& slot)
        {
            return detail::g_api && detail::g_api->saveWrite(detail::g_api->engine, slot.c_str()) != 0;
        }

        // Loads `slot` at the end of this frame: the scene it was saved in opens, and what the save holds
        // goes back in before any system runs. Every scene's remembered state is the save's from then on.
        // False if there's no such save or it can't be read (the game goes on as it is).
        inline bool Load(const std::string& slot)
        {
            return detail::g_api && detail::g_api->saveLoad(detail::g_api->engine, slot.c_str()) != 0;
        }

        // Whether there's a save in `slot` (a Continue button: shown only then).
        inline bool Exists(const std::string& slot)
        {
            return detail::g_api && detail::g_api->saveExists(detail::g_api->engine, slot.c_str()) != 0;
        }

        // Deletes the save in `slot`. False if there was none.
        inline bool Delete(const std::string& slot)
        {
            return detail::g_api && detail::g_api->saveDelete(detail::g_api->engine, slot.c_str()) != 0;
        }

        // Every save, the newest first (a load menu).
        inline std::vector<SaveSlot> List()
        {
            std::vector<SaveSlot> out;
            if (!detail::g_api)
                return out;
            std::vector<detail::SaveSlotData> slots(detail::g_api->saveList(detail::g_api->engine, nullptr, 0));
            slots.resize(detail::g_api->saveList(detail::g_api->engine, slots.data(), uint32_t(slots.size())));
            for (const detail::SaveSlotData& s : slots)
                out.push_back({ std::string(s.name), s.written });
            return out;
        }

        // Forgets how `scene` was left: the next visit finds it as built (a dungeon whose enemies come back
        // after a while). Objects whose Saved component says Remember When Left off are never remembered.
        inline void ForgetScene(const SceneRef& scene)
        {
            if (detail::g_api && scene.Valid())
                detail::g_api->forgetScene(detail::g_api->engine, scene.guid);
        }

        // Forgets how the scene playing was left, for its next visit (this visit goes on as it is).
        inline void ForgetThisScene()
        {
            if (detail::g_api)
                detail::g_api->forgetScene(detail::g_api->engine, nullptr);
        }

        // Whether the scene playing is new to this game: true on the first visit (and after ForgetScene),
        // false when it was entered as it was left. For setting a scene up once (a cutscene's first time).
        inline bool FirstVisit()
        {
            return detail::g_api && detail::g_api->firstVisit(detail::g_api->engine) != 0;
        }
    }
}
