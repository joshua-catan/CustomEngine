#pragma once

#include "engine/Scene.h"
#include <unordered_map>
#include <unordered_set>
#include <algorithm>

class Hierarchy
{
public:
    struct Row
    {
        GameObject* object;
        int depth;
        bool hasChildren;
    };

    std::unordered_set<GameObject*> selected;
    std::unordered_set<GameObject*> collapsed;
    std::vector<Row> rows;
    GameObject* active = nullptr;
    GameObject* anchor = nullptr;
    bool dirty = true;

    void Refresh(const Scene& scene)
    {
        if (!dirty)
            return;
        dirty = false;
        rows.clear();
        std::unordered_map<GameObject*, std::vector<GameObject*>> children;
        for (const auto& object : scene.GetObjects())
            children[object->parent].push_back(object.get());

        std::vector<Row> pending;
        auto append = [&](GameObject* parent, int depth)
        {
            auto found = children.find(parent);
            if (found == children.end())
                return;
            for (auto it = found->second.rbegin(); it != found->second.rend(); ++it)
                pending.push_back({*it, depth, children.count(*it) != 0});
        };
        append(nullptr, 0);
        while (!pending.empty())
        {
            const Row row = pending.back();
            pending.pop_back();
            rows.push_back(row);
            if (!collapsed.count(row.object))
                append(row.object, row.depth + 1);
        }
    }

    void Select(GameObject* object, bool toggle = false, bool range = false)
    {
        if (range && object && anchor)
        {
            auto findRow = [&](GameObject* target)
            {
                return std::find_if(rows.begin(), rows.end(), [target](const Row& row)
                    { return row.object == target; });
            };
            auto first = findRow(anchor);
            auto last = findRow(object);
            if (first != rows.end() && last != rows.end())
            {
                if (last < first)
                    std::swap(first, last);
                if (!toggle)
                    selected.clear();
                for (auto it = first; it <= last; ++it)
                    selected.insert(it->object);
                active = object;
                return;
            }
        }

        if (!toggle)
            selected.clear();
        if (object && !selected.erase(object))
        {
            selected.insert(object);
            active = object;
        }
        else if (!selected.count(active))
        {
            active = nullptr;
            for (auto* remaining : selected)
                if (!active || remaining->id > active->id)
                    active = remaining;
        }
        anchor = active;
    }

    bool Covered(GameObject* object) const
    {
        for (auto* current = object; current; current = current->parent)
            if (selected.count(current))
                return true;
        return false;
    }

    std::vector<GameObject*> Roots() const
    {
        std::vector<GameObject*> roots;
        for (auto* object : selected)
            if (!Covered(object->parent))
                roots.push_back(object);
        return roots;
    }

    void Reparent(Scene& scene, GameObject* parent)
    {
        if (Covered(parent))
            return;
        for (auto* object : Roots())
            scene.SetParent(*object, parent);
        collapsed.erase(parent);
        dirty = true;
    }
};
