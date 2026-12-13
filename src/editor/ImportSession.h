// RayEngine - one run of the Import Assistant in the editor (EditorImport.cpp): the pack's folder,
// its scan (read off the main thread), the guesses, then the drafts made from them and the showroom
// scene they're shown in, until Finish or Cancel (ImportMake.h, ImportShowroom.h).
// Copyright (c) 2026 RayEngine contributors.

#pragma once

#include "ImportMake.h"
#include "ImportShowroom.h"
#include "ImportState.h"
#include "assets/TextureSizing.h"
#include "project/AssetSource.h"
#include "editor/DraftEdits.h"

#include <future>
#include <utility>
#include <memory>
#include <optional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace ray
{
    struct ImportSession
    {
        // A file of several objects drafted as one prefab (Join), a prefab each (Split), or one prefab with a part each
        // (Parts: 2026-11-21).
        enum class FileAs { Join, Split, Parts };

        std::string folder;                 // Assets-relative, where the pack's files are now ("" while copying)
        // The workers: copying in and reading (the folder it ended up in, and what was read), then making.
        std::shared_ptr<ImportProgress> progress = std::make_shared<ImportProgress>();
        bool copying = false;               // the first worker copies first, the asset watch held meanwhile
        bool copiedIn = false;              // the Assistant copied the folder in (dropped files): Cancel removes it
        std::future<std::pair<std::string, PackScan>> scanning;
        std::future<ImportResult> making;    // Finish's worker
        std::string madeIn;

        // The drafts (after the Source page): written on a worker with the showroom scene, then looked at
        // in it until Finish or Cancel.
        struct DraftsDone
        {
            ImportResult result;
            Showroom room;
            std::string scenePath;     // the showroom's, Assets-relative ("" if it couldn't be written)
        };
        std::future<DraftsDone> drafting;
        // A file split or joined on the Prefabs page (whatever the guess was), and its prefabs drafted again.
        std::set<std::string> splitChosen, joinChosen, partsChosen;   // (Parts: one prefab, a part per object)
        std::future<DraftsDone> redrafting;
        std::optional<std::pair<std::string, FileAs>> pendingSplit;
        // One copy (2026-11-22): an edit to a draft's instance in the preview goes into its prefab as one undo
        // step (Editor::BakeShowroomEdits): the history's steps since `bakeMark` are replaced by it. `clean`: each
        // draft's instance as it was at the mark (no edits of its own), what that step's undo puts back.
        size_t bakeMark = 0;
        std::optional<uint64_t> bakeGeneration;   // (the scene generation the mark belongs to)
        std::map<std::string, CleanInstance> clean;   // by instance ID
        bool carrying = false;
        enum class Tab { Selected, Source, Textures, Tidy };
        Tab tab = Tab::Selected;   // the Assistant's tab shown; tabChosen: switched to it by Next, this frame
        bool tabChosen = false;
        float footerHeight = 0.f;   // the Assistant at the Hierarchy's bottom: its height (0: half), folded to a line
        bool footerFolded = false;                        // a remake running carries materials set before
        std::set<std::string> edited;                 // drafts changed in the preview or prefab mode (GUID text)
        std::future<std::vector<std::string>> cancelling;
        bool drafted = false;
        ImportPlan plan;               // as drafted (its names with their prefixes)
        ImportResult drafts;           // what was made, and the mesh sidecars as they were
        std::string showroom;          // the showroom scene
        std::string previousScene;     // the scene open before it, opened again at the end
        Showroom room;
        std::map<std::string, size_t> materialGuessOf;   // a drafted material's name -> its MaterialGuess
        std::map<std::string, size_t> prefabGuessOf;     // a drafted prefab's name -> its Prefab
        std::set<std::string> reviewed;   // drafts marked Looks right (GUID text)
        std::set<std::string> leftOut;    // drafts to leave out at Finish (GUID text)
        std::string selected;             // the draft selected in the preview, shown under Selected (GUID text)
        std::string lastSceneSelection;   // the scene's selection last seen (a click in the showroom selects its row)
        bool preloading = false;          // the drafts' textures loading in the background, then the preview opens
        bool docked = false;
        bool scanned = false;
        PackScan scan;
        ImportGuesses guesses;

        AssetSource source;
        bool inherited = false;             // the source came from a folder above (shown, still editable)

        std::vector<MaterialGuess> materials;   // as the user has changed them
        int selectedMaterial = 0;
        struct Prefab
        {
            PrefabGuess guess;
            bool make = true;
            bool pivotBottomCentre = false;
            donut::math::box3 bounds = donut::math::box3::empty();
        };
        std::vector<Prefab> prefabs;

        std::string materialPrefix = "M_";   // put before every made material's name
        std::string prefabPrefix;            // put before every made prefab's name (none by default: the author)

        // The Textures page (phase 2): a texel density target, each texture's measured density and size,
        // and the size chosen (its longer side; 0 as it is), applied at Finish as a Max Size or, ticked,
        // by making the files smaller.
        bool setTexelDensity = false;   // off: the textures left as they are (2026-11-21)
        float texelTarget = 1024.f;
        float sizedFor = -1.f;                         // the target `sizing` was made for
        std::vector<TextureSizing> sizing;
        std::map<std::string, uint32_t> textureSize;   // by path, as the pack's files are now
        bool resizeFiles = false;
        bool convertToPng = false;   // TGA and BMP rewritten as PNG at Finish (lossless)

        std::vector<TidyItem> tidy;         // made when the Tidy page first opens, from the materials then
        bool tidyMade = false;
        bool layout = true;

        // Kept in the pack's folder until Finish or Cancel, so a run left half way (the editor closed)
        // can be taken up again (ImportState.h).
        std::optional<ImportState> resume;   // being taken up again: applied once the pack is read
        bool resumed = false;
        ImportState saved;                   // as last written
        bool stateWritten = false;
        double stateCheckedAt = 0.0;
    };
}
