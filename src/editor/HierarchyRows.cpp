// RayEngine - the Hierarchy's rows.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/HierarchyRows.h"

#include <algorithm>
#include <cctype>
#include <numeric>
#include <unordered_map>

namespace ray
{
    namespace
    {
        std::string Lower(const std::string& text)
        {
            std::string lower = text;
            std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            return lower;
        }

        bool Contains(const std::string& text, const std::string& lowerNeedle)
        {
            return Lower(text).find(lowerNeedle) != std::string::npos;
        }
    }

    HierarchyRows BuildHierarchyRows(const std::vector<HierarchyEntry>& entries, const std::string& filter,
        const std::unordered_set<std::string>& collapsed, bool grouped)
    {
        HierarchyRows result;
        const std::string needle = Lower(filter);
        const bool searching = !needle.empty();

        // Groups in order of first appearance, with each group's matching entries in file order.
        std::unordered_map<std::string, size_t> groupIndex;
        std::vector<std::vector<int>> members;
        for (size_t i = 0; i < entries.size(); ++i)
        {
            const HierarchyEntry& entry = entries[i];
            auto [it, inserted] = groupIndex.try_emplace(entry.groupKey, result.groups.size());
            if (inserted)
            {
                HierarchyGroup group;
                group.key = entry.groupKey;
                group.label = entry.groupLabel;
                group.missing = entry.missing;
                result.groups.push_back(std::move(group));
                members.emplace_back();
            }
            HierarchyGroup& group = result.groups[it->second];
            ++group.total;
            const bool matches = !searching || Contains(entry.name, needle) || Contains(entry.groupLabel, needle)
                || Contains(entry.id, needle);
            if (matches)
                members[it->second].push_back(int(i));
        }

        // Sorted by name, case aside (then by key, so equal names keep a stable order); missing
        // prefabs last.
        std::vector<size_t> order(result.groups.size());
        std::iota(order.begin(), order.end(), size_t(0));
        std::vector<std::string> lowerLabels;
        lowerLabels.reserve(result.groups.size());
        for (const HierarchyGroup& group : result.groups)
            lowerLabels.push_back(Lower(group.label));
        std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
            const HierarchyGroup& ga = result.groups[a];
            const HierarchyGroup& gb = result.groups[b];
            if (ga.missing != gb.missing)
                return !ga.missing;
            if (lowerLabels[a] != lowerLabels[b])
                return lowerLabels[a] < lowerLabels[b];
            return ga.key < gb.key;
        });
        std::vector<HierarchyGroup> sorted;
        std::vector<std::vector<int>> sortedMembers;
        sorted.reserve(order.size());
        sortedMembers.reserve(order.size());
        for (size_t index : order)
        {
            sorted.push_back(std::move(result.groups[index]));
            sortedMembers.push_back(std::move(members[index]));
        }
        result.groups = std::move(sorted);

        if (!grouped)
        {
            // One list in the file's order: each matching instance, no headers.
            std::unordered_map<std::string, int> sortedIndex;
            for (size_t g = 0; g < result.groups.size(); ++g)
            {
                sortedIndex.emplace(result.groups[g].key, int(g));
                result.groups[g].shown = sortedMembers[g].size();
            }
            std::vector<bool> shown(entries.size(), false);
            for (const std::vector<int>& members : sortedMembers)
                for (int entry : members)
                    shown[size_t(entry)] = true;
            for (size_t i = 0; i < entries.size(); ++i)
                if (shown[i])
                    result.rows.push_back({ sortedIndex[entries[i].groupKey], int(i) });
            return result;
        }

        for (size_t g = 0; g < result.groups.size(); ++g)
        {
            HierarchyGroup& group = result.groups[g];
            group.shown = sortedMembers[g].size();
            if (searching && group.shown == 0)
                continue;   // nothing here matches: the whole group is hidden
            group.open = searching || !collapsed.count(group.key);
            result.rows.push_back({ int(g), -1 });
            if (group.open)
                for (int entry : sortedMembers[g])
                    result.rows.push_back({ int(g), entry });
        }
        return result;
    }

    const HierarchyEntry* RowEntry(const HierarchyRows& rows, const std::vector<HierarchyEntry>& entries, const HierarchyRow& row)
    {
        if (row.part >= 0)
            return &rows.parts[size_t(row.part)];
        if (row.entry >= 0)
            return &entries[size_t(row.entry)];
        return nullptr;
    }

    std::vector<std::string> VisibleInstanceIds(const HierarchyRows& rows, const std::vector<HierarchyEntry>& entries)
    {
        std::vector<std::string> ids;
        ids.reserve(rows.rows.size());
        for (const HierarchyRow& row : rows.rows)
            if (const HierarchyEntry* entry = RowEntry(rows, entries, row))
                ids.push_back(entry->id);
        return ids;
    }

    HierarchyRows BuildHierarchyTree(const std::vector<HierarchyEntry>& entries, const std::string& filter,
        const std::unordered_set<std::string>& expanded, const HierarchyParts& partsOf)
    {
        HierarchyRows result;
        const std::string needle = Lower(filter);
        if (!needle.empty())
        {
            // Searching: the matches as one flat list, as Unity's search shows them.
            for (size_t i = 0; i < entries.size(); ++i)
            {
                const HierarchyEntry& entry = entries[i];
                if (Contains(entry.name, needle) || Contains(entry.groupLabel, needle) || Contains(entry.id, needle))
                    result.rows.push_back({ 0, int(i), -1, 0, false });
            }
            return result;
        }

        // The instances hung under each address, in file order (the entries' order).
        std::unordered_map<std::string, std::vector<int>> children;
        std::vector<int> top;
        for (size_t i = 0; i < entries.size(); ++i)
            (entries[i].parent.empty() ? top : children[entries[i].parent]).push_back(int(i));

        // Depth first, without recursion (deep trees).
        struct Item
        {
            int entry;
            int part;
            int depth;
        };
        std::vector<Item> stack;
        for (auto it = top.rbegin(); it != top.rend(); ++it)
            stack.push_back({ *it, -1, 0 });
        while (!stack.empty())
        {
            const Item item = stack.back();
            stack.pop_back();
            const HierarchyEntry& entry = item.part >= 0 ? result.parts[size_t(item.part)] : entries[size_t(item.entry)];
            // Instances hung under it count as children even if the caller only knew about parts.
            const bool open = (entry.hasChildren || children.count(entry.id) != 0) && expanded.count(entry.id) != 0;
            result.rows.push_back({ 0, item.entry, item.part, item.depth, open });
            if (!open)
                continue;
            const std::string address = entry.id;   // copied: adding parts below can move `entry`
            // Pushed in reverse, so they come out in order: the prefab's parts, then hung instances.
            std::vector<Item> under;
            if (partsOf)
                for (HierarchyEntry& part : partsOf(address))
                {
                    part.part = true;
                    result.parts.push_back(std::move(part));
                    under.push_back({ -1, int(result.parts.size() - 1), item.depth + 1 });
                }
            if (const auto hung = children.find(address); hung != children.end())
                for (int child : hung->second)
                    under.push_back({ child, -1, item.depth + 1 });
            for (auto it = under.rbegin(); it != under.rend(); ++it)
                stack.push_back(*it);
        }
        return result;
    }

    std::string StepThrough(const std::vector<std::string>& ids, const std::string& current, int step)
    {
        if (ids.empty())
            return {};
        const auto it = current.empty() ? ids.end() : std::find(ids.begin(), ids.end(), current);
        if (it == ids.end())
            return step > 0 ? ids.front() : ids.back();
        const ptrdiff_t index = std::clamp<ptrdiff_t>((it - ids.begin()) + step, 0, ptrdiff_t(ids.size()) - 1);
        return ids[size_t(index)];
    }
}
