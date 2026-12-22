// RayEngine - a project's code library, loaded (gameplay plan G2, decision 0012): finds its entry
// point, checks it was built against these headers, registers its components (play/ProjectComponents)
// and keeps its systems for play mode (play/GameRuntime). No GPU, so it is tested (the tests load a
// library built from tests/code).
//
// The library is loaded from a copy (in `copyFolder`), so the built file can be rebuilt while the
// editor runs. A rebuilt one replaces it (Unload, then Load: gameplay G4, Viewer::ReloadCode).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <rayengine/detail/Api.h>

#include <filesystem>
#include <string>
#include <vector>

namespace ray
{
    class GameCode
    {
    public:
        GameCode() = default;
        ~GameCode();
        GameCode(const GameCode&) = delete;
        GameCode& operator=(const GameCode&) = delete;

        // A system as the engine keeps it (its description stays in the loaded library).
        struct System
        {
            std::string name;
            uint32_t phase = 0;
            std::vector<detail::ParamDesc> params;
            std::vector<std::string> components;   // per parameter: the component's name ("" if none)
            detail::SystemRun run = nullptr;
            std::string where;                      // "Spin.cpp:12"
        };

        // Loads the library at `path` (copied into `copyFolder` first, if given), handing it `api`
        // (which must outlive this; the engine fills its frame and functions). False with `error` if
        // it can't be loaded, has no entry point, or was built against other headers. Problems with
        // single components (a name the engine uses) are in `warnings`; the rest still loads.
        bool Load(const std::filesystem::path& path, const std::filesystem::path& copyFolder, const detail::EngineApi* api,
            std::string& error, std::vector<std::string>& warnings);
        [[nodiscard]] bool Loaded() const { return m_handle != nullptr; }
        // Unloads the library (to load a rebuilt one: gameplay G4). Its systems go; its components
        // stay registered until the next library replaces or retires them. Nothing may be playing,
        // and the ECS must hold none of its components' values (ForgetProjectComponents).
        void Unload();
        // Systems in the order the library lists them.
        [[nodiscard]] const std::vector<System>& Systems() const { return m_systems; }
        // The components' names, in the order written.
        [[nodiscard]] const std::vector<std::string>& Components() const { return m_components; }

        // The library's file name for this platform: "Code.dll", "Code.dylib" or "Code.so".
        static const char* LibraryFileName();

    private:
        void* m_handle = nullptr;
        std::filesystem::path m_loadedCopy;
        std::vector<System> m_systems;
        std::vector<std::string> m_components;
        uint32_t m_loads = 0;   // (each load's copy has its own name, so the last one can still be in use)
    };
}
