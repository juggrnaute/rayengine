// RayEngine - loading a project's code library.
// Copyright (c) 2026 RayEngine contributors.

#include "play/GameCode.h"
#include "play/EngineComponentsHeader.h"

#include "play/ProjectComponents.h"

#include <system_error>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#include <unistd.h>
#endif

namespace ray
{
    namespace
    {
        void* OpenLibrary(const std::filesystem::path& path, std::string& error)
        {
#if defined(_WIN32)
            HMODULE module = LoadLibraryW(path.wstring().c_str());
            if (!module)
                error = "Windows couldn't load it (error " + std::to_string(GetLastError()) + ")";
            return module;
#else
            void* handle = dlopen(path.string().c_str(), RTLD_NOW | RTLD_LOCAL);
            if (!handle)
                error = dlerror();
            return handle;
#endif
        }

        void* FindSymbol(void* handle, const char* name)
        {
#if defined(_WIN32)
            return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(handle), name));
#else
            return dlsym(handle, name);
#endif
        }

        void CloseLibrary(void* handle)
        {
#if defined(_WIN32)
            FreeLibrary(static_cast<HMODULE>(handle));
#else
            dlclose(handle);
#endif
        }

        int ProcessId()
        {
#if defined(_WIN32)
            return int(GetCurrentProcessId());
#else
            return int(getpid());
#endif
        }
    }

    const char* GameCode::LibraryFileName()
    {
#if defined(_WIN32)
        return "Code.dll";
#elif defined(__APPLE__)
        return "Code.dylib";
#else
        return "Code.so";
#endif
    }

    GameCode::~GameCode()
    {
        Unload();
    }

    void GameCode::Unload()
    {
        if (m_handle)
            CloseLibrary(m_handle);
        m_handle = nullptr;
        m_systems.clear();
        m_components.clear();
        std::error_code ec;
        if (!m_loadedCopy.empty())
            std::filesystem::remove(m_loadedCopy, ec);
        m_loadedCopy.clear();
    }

    bool GameCode::Load(const std::filesystem::path& path, const std::filesystem::path& copyFolder, const detail::EngineApi* api,
        std::string& error, std::vector<std::string>& warnings)
    {
        if (m_handle)
        {
            error = "the project's code is already loaded (unload it first)";
            return false;
        }
        std::error_code ec;
        if (!std::filesystem::exists(path, ec))
        {
            error = "there's no " + path.filename().string() + " (has the code been built?)";
            return false;
        }

        // A copy per editor run, so the built file can be rebuilt meanwhile; earlier runs' copies
        // are cleared out when they're no longer in use.
        std::filesystem::path load = path;
        if (!copyFolder.empty())
        {
            std::filesystem::create_directories(copyFolder, ec);
            for (const auto& entry : std::filesystem::directory_iterator(copyFolder, ec))
                std::filesystem::remove(entry.path(), ec);   // (fails, harmlessly, for one in use)
            load = copyFolder / (path.stem().string() + "-" + std::to_string(ProcessId()) + "-" + std::to_string(++m_loads) + path.extension().string());
            std::filesystem::copy_file(path, load, std::filesystem::copy_options::overwrite_existing, ec);
            if (ec)
            {
                error = "couldn't copy it to " + load.string() + " (" + ec.message() + ")";
                return false;
            }
            m_loadedCopy = load;
        }

        std::string why;
        void* handle = OpenLibrary(load, why);
        if (!handle)
        {
            error = "couldn't load " + path.filename().string() + ": " + why;
            return false;
        }
        using Entry = const detail::Module* (*)(const detail::EngineApi*);
        const auto entry = reinterpret_cast<Entry>(FindSymbol(handle, RAY_CODE_ENTRY));
        if (!entry)
        {
            CloseLibrary(handle);
            error = path.filename().string() + " has no " RAY_CODE_ENTRY " (it wasn't built by the engine's CMake file)";
            return false;
        }
        const detail::Module* module = entry(api);
        if (!module || module->version != detail::kApiVersion)
        {
            CloseLibrary(handle);
            error = path.filename().string() + " was built against another version of the engine's headers: build it again";
            return false;
        }
        m_handle = handle;

        RegisterProjectComponents(module->components, warnings);
        RegisterSavedFields(module->saved, warnings);
        for (const detail::ComponentDesc* c = module->components; c; c = c->next)
            if (c->name)
                m_components.insert(m_components.begin(), c->name);

        for (const detail::SystemDesc* s = module->systems; s; s = s->next)
        {
            System system;
            system.name = s->name ? s->name : "?";
            system.phase = s->phase;
            system.run = s->run;
            const std::filesystem::path file = s->file ? std::filesystem::path(s->file) : std::filesystem::path();
            system.where = file.filename().string() + ":" + std::to_string(s->line);
            bool ok = true;
            for (uint32_t i = 0; i < s->paramCount; ++i)
            {
                const detail::ParamDesc& p = s->params[i];
                system.params.push_back(p);
                system.components.push_back(p.type == detail::ParamType::Component && p.component ? p.component : "");
                // (An engine component: "engine:PointLight", docs/plans/engine-components-in-code.md.)
                const std::string& name = system.components.back();
                const bool engine = name.rfind("engine:", 0) == 0 && FindEngineComponentType(name.substr(7));
                if (p.type == detail::ParamType::Component && !engine && !FindProjectComponent(name))
                {
                    warnings.push_back("The system " + system.name + " (" + system.where + ") asks for " + system.components.back()
                        + ", which isn't a component the engine took: it won't run.");
                    ok = false;
                }
            }
            if (ok)
                m_systems.insert(m_systems.begin(), std::move(system));   // (the chain lists the last first)
        }
        return true;
    }
}
