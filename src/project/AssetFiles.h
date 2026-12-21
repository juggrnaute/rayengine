// RayEngine - file operations the Explorer offers on assets: deleting (with the sidecar) and
// showing an asset in the system's file browser. No GPU or UI, so deleting is covered by tests.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace ray
{
    // Deletes an asset (a file, or a folder with everything in it) and its .meta sidecar. On
    // Windows they go to the Recycle Bin, on Linux to the desktop's Trash (project/Trash.h), so a mistake
    // can be undone there. `path` is Assets-relative. The asset watcher notices the change as it
    // would any other.
    bool DeleteAssetFiles(const std::filesystem::path& assetsFolder, const std::string& path, std::string& error);
    // Many files and folders to the Recycle Bin (Windows) in one go: one shell call, not one each (a
    // pack's Tidy, hundreds of files). On Linux, the Trash. Missing ones are skipped. Safe on a worker.
    bool RecycleFiles(const std::vector<std::filesystem::path>& files, std::string& error);

    // Renames an asset or folder in place (F2 in the Explorer), with its sidecar, so its GUID and
    // everything pointing at it stay. `newName` is the name without the extension for files (the
    // extension is kept, as in Unity), the whole name for folders. `newPath` is the result.
    bool RenameAsset(const std::filesystem::path& assetsFolder, const std::string& path, const std::string& newName,
        std::string& newPath, std::string& error);

    // Copies an asset or folder next to itself (Ctrl+D in the Explorer), named as Unity does:
    // "Rock" becomes "Rock 1", "Rock 1" becomes "Rock 2", skipping names already taken. The copy's
    // sidecars keep their settings (a mesh's material assignments) with new GUIDs. Assets inside
    // a copied folder still point at the originals' GUIDs where they point at each other.
    bool DuplicateAsset(const std::filesystem::path& assetsFolder, const std::string& path, std::string& newPath, std::string& error);

    // Moves an asset or folder into another folder (dragging it onto a folder in the Explorer), with
    // its sidecar, so its GUID and everything pointing at it stay. `folder` is Assets-relative; ""
    // is Assets itself. Refuses a name already taken there and a folder moved into itself. `newPath`
    // is the result (unchanged if it already was there).
    bool MoveAsset(const std::filesystem::path& assetsFolder, const std::string& path, const std::string& folder,
        std::string& newPath, std::string& error);

    // Pastes a copy of an asset or folder (Ctrl+C, then Ctrl+V in the Explorer) into `folder`
    // ("" is Assets itself): into its own folder, named as Duplicate names copies; elsewhere, under
    // its own name if free, numbered if not. The copy's sidecars get new GUIDs, keeping their
    // settings. Refuses a folder pasted into itself.
    bool CopyAsset(const std::filesystem::path& assetsFolder, const std::string& path, const std::string& folder,
        std::string& newPath, std::string& error);

    // Copies a file or folder from outside the project (dragged in from Windows Explorer) into a
    // folder of Assets ("" is Assets itself). A name already taken gets a number, as Duplicate
    // names copies. Sidecars that come along get new GUIDs (they belong to another project, or to
    // this one's originals); files without one get theirs from the asset database, as any new file
    // does. Refuses a source that is already inside Assets (drag it within the Explorer to move it).
    bool CopyIntoAssets(const std::filesystem::path& assetsFolder, const std::filesystem::path& source, const std::string& folder,
        std::string& newPath, std::string& error);

    // Every folder under Assets (Assets-relative, '/' separators, sorted), empty ones included,
    // leaving out the ones the asset database ignores (hidden, or ending in "~").
    std::vector<std::string> ListAssetFolders(const std::filesystem::path& assetsFolder);

    // Makes an empty folder in `parent` (Assets-relative, "" for Assets itself), named "New Folder",
    // or "New Folder 1" and so on when taken, as Unity names them. `newPath` is the result.
    bool CreateAssetFolder(const std::filesystem::path& assetsFolder, const std::string& parent, std::string& newPath,
        std::string& error);

    // A file's extension as an asset type knows it: ".surface.hlsl" for a shader (a rename keeps
    // it, a copy counts on before it), else the last one. AssetStem is the name before it.
    std::string AssetExtension(const std::filesystem::path& file);
    std::string AssetStem(const std::filesystem::path& file);

    // Opens a text file to edit: in the program the system uses for it, else (Windows) Notepad.
    bool OpenInTextEditor(const std::filesystem::path& file, std::string& error);

    // Opens a file in the program the system uses for it (double-click in the Explorer): an image
    // in the image viewer, a text file in the text editor.
    bool OpenWithDefaultProgram(const std::filesystem::path& file, std::string& error);
    // A web page (https only) in the system's browser.
    bool OpenWebPage(const std::string& url, std::string& error);

    // Opens the system's file browser showing `file`: on Windows an Explorer window with the file
    // selected (as Unity's "Show in Explorer"); elsewhere its folder.
    bool RevealInFileBrowser(const std::filesystem::path& file, std::string& error);
}
