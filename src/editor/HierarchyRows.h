// RayEngine - the Hierarchy's rows: instances grouped by prefab, filtered by the search box. The
// panel (EditorPanels.cpp) draws only the rows on screen; this works out which rows there are, so
// it is covered by tests without a window.
//
// The default view (Group Hierarchy by Prefab off, 2026-10-11) is a tree, as in Unity (step
// 7): top-level instances in the scene file's order; an instance with children has an arrow, closed
// until opened; open, it lists its prefab's parts (a wall's torch) and then the instances hung under
// it. Searching shows the matches as a flat list, as Unity's search does. (BuildHierarchyTree.)
//
// Groups are sorted by prefab name (instances of a missing prefab last); inside a group,
// instances keep the scene file's order. A collapsed group shows only its header. While searching,
// every group with a match is open and shows only the matching instances.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "editor/IconKinds.h"

#include <cstddef>
#include <functional>
#include <string>
#include <unordered_set>
#include <vector>

namespace ray
{
    // One instance (a scene line, in the scene file's order) or, in the tree, a part of one.
    struct HierarchyEntry
    {
        std::string id;             // its address: the scene ID ("a91f03c7"), or for a part "a91f03c7/5e7a91c0"
        std::string name;           // its name (its own, or the prefab's)
        std::string groupKey;       // which group it belongs to: its prefab's GUID
        std::string groupLabel;     // the group's name: the prefab's name
        bool missing = false;       // the prefab is missing (such groups go last)
        bool builtinGroup = false;  // a Group (the built-in empty prefab): white text, not prefab blue
        bool overridden = false;    // the instance overrides something of its prefab
        bool inactive = false;      // switched off, itself or what it hangs under (drawn greyed)
        // The tree (step 7):
        std::string parent;         // the address it hangs under ("" = the top level); not for parts
        bool part = false;          // a part of a prefab instance (can't be moved or deleted)
        bool hasChildren = false;   // parts or instances under it: it gets an arrow (instances hung
                                    // under it by `parent` are counted by BuildHierarchyTree anyway)
        bool added = false;         // hung under a prefab instance by the scene (Unity's "+"), not a Group's content
        Icon icon = Icon::None;     // its icon, from its components (IconKinds.h's ObjectIcon)
    };

    struct HierarchyGroup
    {
        std::string key;
        std::string label;
        bool missing = false;
        size_t total = 0;           // instances in the group
        size_t shown = 0;           // of those, the ones the search matches (all, without a search)
        bool open = true;
    };

    // A row: a group's header (entry < 0 and part < 0), one of the instances, or (in the tree) a
    // part of one.
    struct HierarchyRow
    {
        int group = 0;              // index into the groups
        int entry = -1;             // index into the entries; -1: a group's header or a part
        int part = -1;              // the tree: index into HierarchyRows::parts
        int depth = 0;              // the tree: how far in it is drawn
        bool open = false;          // the tree: its children are shown
    };

    struct HierarchyRows
    {
        std::vector<HierarchyGroup> groups;
        std::vector<HierarchyRow> rows;
        std::vector<HierarchyEntry> parts;   // the tree: parts on open rows
    };

    // The entry a row shows (an instance or a part); for a group's header, null.
    const HierarchyEntry* RowEntry(const HierarchyRows& rows, const std::vector<HierarchyEntry>& entries, const HierarchyRow& row);

    // The parts directly under an instance or part (by address), in the prefab's order.
    using HierarchyParts = std::function<std::vector<HierarchyEntry>(const std::string& address)>;

    // The tree view. `expanded`: the addresses whose children are shown. While searching (`filter`
    // not empty): the matching instances as a flat list (names, prefab names, IDs).
    HierarchyRows BuildHierarchyTree(const std::vector<HierarchyEntry>& entries, const std::string& filter,
        const std::unordered_set<std::string>& expanded, const HierarchyParts& partsOf);

    // `filter`: the search text (case doesn't matter; it matches an instance's name, its prefab's
    // name or its ID). `collapsed`: the keys of the groups the user closed. `grouped` false: one flat
    // list in file order (the groups are still worked out, for the counts).
    HierarchyRows BuildHierarchyRows(const std::vector<HierarchyEntry>& entries, const std::string& filter,
        const std::unordered_set<std::string>& collapsed, bool grouped = true);

    // The instance after or before `current` among `ids` (the rows shown), for the arrow keys:
    // `step` +1 is down, -1 up. With no current row (or it isn't shown), Down goes to the first and
    // Up to the last. Stays put at either end. "" if there are no rows.
    std::string StepThrough(const std::vector<std::string>& ids, const std::string& current, int step);

    // The addresses on the rows, top to bottom, parts included (for Shift+click ranges: they run
    // over what is shown, as in Unity).
    std::vector<std::string> VisibleInstanceIds(const HierarchyRows& rows, const std::vector<HierarchyEntry>& entries);
}
