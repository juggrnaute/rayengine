// RayEngine - the system's folder picker.
// Copyright (c) 2026 RayEngine contributors.

#ifndef __APPLE__   // (a Mac's: FolderDialogMac.mm)
#include "editor/FolderDialog.h"
#include "project/AssetMeta.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shobjidl.h>
#else
#include "editor/FolderPickerProgram.h"

#ifndef GLFW_INCLUDE_NONE
#define GLFW_INCLUDE_NONE   // (no OpenGL headers: they needn't be installed)
#endif
#include <GLFW/glfw3.h>
#include <cstdlib>
#include <imgui.h>
#endif

namespace ray
{
#ifndef _WIN32
    static const std::filesystem::path& FolderPicker()
    {
        // (Looked for once: asked every frame a dialog with a Browse button is open.)
        static const std::filesystem::path program = [] {
            const char* search = std::getenv("PATH");
            const char* desktop = std::getenv("XDG_CURRENT_DESKTOP");
            return FindFolderPicker(search ? search : "", desktop ? desktop : "");
        }();
        return program;
    }
#endif

    bool HasFolderDialog()
    {
#ifdef _WIN32
        return true;
#else
        return !FolderPicker().empty();
#endif
    }

    std::optional<std::filesystem::path> PickFolder(const std::string& title, const std::filesystem::path& start)
    {
#ifdef _WIN32
        const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        std::optional<std::filesystem::path> chosen;
        IFileOpenDialog* dialog = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
        {
            FILEOPENDIALOGOPTIONS options = 0;
            dialog->GetOptions(&options);
            dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
            dialog->SetTitle(FromUtf8(title).wstring().c_str());
            std::error_code ec;
            if (!start.empty() && std::filesystem::is_directory(start, ec))
            {
                IShellItem* folder = nullptr;
                if (SUCCEEDED(SHCreateItemFromParsingName(std::filesystem::path(start).make_preferred().wstring().c_str(), nullptr,
                        IID_PPV_ARGS(&folder))))
                {
                    dialog->SetFolder(folder);
                    folder->Release();
                }
            }
            if (SUCCEEDED(dialog->Show(GetActiveWindow())))
            {
                IShellItem* result = nullptr;
                if (SUCCEEDED(dialog->GetResult(&result)))
                {
                    PWSTR path = nullptr;
                    if (SUCCEEDED(result->GetDisplayName(SIGDN_FILESYSPATH, &path)))
                    {
                        chosen = std::filesystem::path(path);
                        CoTaskMemFree(path);
                    }
                    result->Release();
                }
            }
            dialog->Release();
        }
        if (SUCCEEDED(init))
            CoUninitialize();
        return chosen;
#else
        if (FolderPicker().empty())
            return std::nullopt;
        // The window's events are still taken in while the picker is open, or the desktop calls the editor
        // "not responding" after a few seconds.
        const std::optional<std::filesystem::path> chosen = RunFolderPicker(FolderPickerCommand(FolderPicker(), title, start), glfwPollEvents);
        // Clicks and keys the editor got meanwhile are dropped: the picker was in front.
        ImGuiIO& io = ImGui::GetIO();
        io.ClearEventsQueue();
        io.ClearInputKeys();
        io.ClearInputMouse();
        return chosen;
#endif
    }
}
#endif
