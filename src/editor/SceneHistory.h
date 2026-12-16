#pragma once

#include "Hierarchy.h"
#include <deque>
#include <tuple>

// Scene edits only. Project files and controller contents have their own lifetimes.
// Store one copy of each changed object and share unchanged records between steps.
class SceneHistory
{
    static int Id(const GameObject* o) { return o ? o->id : 0; }

    static auto Fields(const Vector3& v) { return std::tie(v.x,v.y,v.z); }
    static auto Fields(const RigidBody& v) { return std::tie(v.mass,v.gravity,v.lockRotation); }
    static auto Fields(const PlayerController& v) { return std::tie(v.speed,v.holdObject,v.reach,v.keys); }
    static auto Fields(const LookController& v) { return std::tie(v.view,v.body,v.sensitivity,v.pitchLimit,v.invertY); }
    static auto Fields(const MeshRenderer& v) { return std::tie(v.shadows,v.opacity,v.cullBackFaces); }
    static auto Fields(const RaycastSettings& v) { return std::tie(v.origin,v.distance,v.includeMeshes); }
    static auto Fields(const Animator& v) { return std::tie(v.controller,v.autoPlay,v.speed); }
    static auto Fields(const PickableObject& v)
    {
        return std::tie(v.target,v.hand,v.offset.x,v.offset.y,v.offset.z,v.manualEquip,v.keys);
    }
    static auto Fields(const LightSettings& v)
    {
        return std::tie(v.color[0],v.color[1],v.color[2],v.intensity,v.range,v.cone,v.shadows,v.size[0],v.size[1]);
    }
    static auto Fields(const Material& v)
    {
        return std::tie(v.color[0],v.color[1],v.color[2],v.texture,v.tiling[0],v.tiling[1],
                        v.metallic,v.smoothness,v.castShadows,v.receiveShadows);
    }
    static auto Fields(const UISettings& v)
    {
        return std::tie(v.offset[0],v.offset[1],v.size[0],v.size[1],v.color[0],v.color[1],v.color[2],
                        v.color[3],v.fontSize,v.text,v.image,v.tiling[0],v.tiling[1],v.toggleTarget,v.visible);
    }
    static auto Fields(const GameObject& v)
    {
        return std::tie(v.id,v.name,v.tag,v.layer,v.activeSelf,v.primitive,v.kind,v.disabled,v.transform,v.camera,v.capsuleHeight,
                        v.capsuleRadius,v.fieldOfView,v.viewDistance,v.collider,v.model,v.asset,v.scripts);
    }

    template<typename T>
    static bool Same(const std::optional<T>& a, const std::optional<T>& b)
    {
        return a && b ? Fields(*a) == Fields(*b) : bool(a) == bool(b);
    }

    // Keep one graph per referenced controller. A saved file change must also
    // reach objects currently present only in the undo/redo stack.
    using Controllers = std::unordered_map<const std::filesystem::path*, std::weak_ptr<Animator>>;
    Controllers controllers;

    struct Record
    {
        GameObject object;
        int parent;

        std::shared_ptr<Animator> graph;

        Record(const GameObject& source, const TransformKey* original, Controllers& assets)
            : object(source), parent(Id(source.parent))
        {
            object.parent = nullptr;
            if (original) original->Apply(object);
            if (object.animator && object.animator->controller)
            {
                auto& binding = *object.animator;
                auto& cached = assets[binding.controller.get()];
                graph = cached.lock();
                if (!graph)
                {
                    graph = std::make_shared<Animator>(std::move(binding));
                    cached = graph;
                }
                binding.clips.clear();
                binding.transitions.clear();
                binding.parameters.clear();
                binding.controller = graph->controller;
            }
        }

        std::unique_ptr<GameObject> Restore() const
        {
            auto node = std::make_unique<GameObject>(object);
            if (graph)
            {
                node->animator = *graph;
                node->animator->speed = object.animator->speed;
                node->animator->autoPlay = object.animator->autoPlay;
            }
            return node;
        }

        bool Matches(const GameObject& b, const TransformKey* original) const
        {
            const auto& a = object;
            return parent == Id(b.parent) && Fields(a) == Fields(b) &&
                Fields(a.position) == Fields(original ? original->position : b.position) &&
                Fields(a.rotation) == Fields(original ? original->rotation : b.rotation) &&
                Fields(a.scale) == Fields(original ? original->scale : b.scale) &&
                Same(a.rigidBody,b.rigidBody) && Same(a.player,b.player) && Same(a.look,b.look) &&
                Same(a.light,b.light) && Same(a.ui,b.ui) && Same(a.material,b.material) &&
                Same(a.meshRenderer,b.meshRenderer) && Same(a.pickable,b.pickable) &&
                Same(a.raycast,b.raycast) && Same(a.animator,b.animator);
        }
    };

    struct State
    {
        std::vector<std::shared_ptr<const Record>> records;
        int camera = 0, active = 0, anchor = 0;
        std::vector<int> selected, collapsed;

        void Selection(const Hierarchy& h)
        {
            active = Id(h.active);
            anchor = Id(h.anchor);
            selected.clear();
            collapsed.clear();
            for (auto* o : h.selected) selected.push_back(o->id);
            for (auto* o : h.collapsed) collapsed.push_back(o->id);
        }
    };
    std::deque<State> states;
    size_t cursor = 0;

public:
    void ControllerSaved(const Animator& animator)
    {
        auto it = controllers.find(animator.controller.get());
        if (it != controllers.end())
            if (auto graph = it->second.lock()) *graph = animator;
    }

    void ClipSaved(const AnimationClip& clip)
    {
        for (auto& entry : controllers)
            if (auto graph = entry.second.lock())
                for (auto& state : graph->clips)
                    if (state.file == clip.file) state.SetMotion(clip);
    }

    bool Empty() const { return states.empty(); }
    bool CanUndo() const { return cursor > 0; }
    bool CanRedo() const { return cursor + 1 < states.size(); }

    void Commit(const Scene& scene, const Hierarchy& h, int previewId = 0, const TransformKey* original = nullptr,
                const std::map<int,TransformKey>& children = {})
    {
        const auto poseFor = [&](int id) -> const TransformKey* {
            if (id==previewId) return original;
            auto found=children.find(id);
            return found==children.end() ? nullptr : &found->second;
        };
        const auto& objects = scene.GetObjects();
        auto* previous = Empty() ? nullptr : &states[cursor];
        size_t first = 0;
        if (previous)
        {
            const auto& old = previous->records;
            while (first < objects.size() && first < old.size())
            {
                const auto& o = *objects[first];
                if (!old[first]->Matches(o, poseFor(o.id))) break;
                ++first;
            }
            if (first == objects.size() && first == old.size() && previous->camera == scene.mainCamera)
            {
                previous->Selection(h);
                return;
            }
        }

        State next;
        next.camera = scene.mainCamera;
        next.Selection(h);
        next.records.reserve(objects.size());
        // Scene objects stay in creation order, even when reparented.
        size_t index = 0;
        for (const auto& object : objects)
        {
            const auto* pose = poseFor(object->id);
            if (previous)
            {
                const auto& old = previous->records;
                while (index < old.size() && old[index]->object.id < object->id) ++index;
                if (index < old.size() && (index < first || old[index]->Matches(*object, pose)))
                {
                    next.records.push_back(old[index++]);
                    continue;
                }
            }
            next.records.push_back(std::make_shared<Record>(*object, pose, controllers));
        }
        while (CanRedo()) states.pop_back();
        states.push_back(std::move(next));
        if (states.size() > 51) states.pop_front();
        cursor = states.size() - 1;
        for (auto it = controllers.begin(); it != controllers.end();)
            if (it->second.expired()) it = controllers.erase(it);
            else ++it;
    }

    bool Step(Scene& scene, Hierarchy& h, bool redo)
    {
        if (redo ? !CanRedo() : !CanUndo()) return false;
        if (redo) ++cursor;
        else --cursor;
        const auto& state = states[cursor];
        std::unordered_map<int, GameObject*> nodes;
        std::vector<std::unique_ptr<GameObject>> restored;
        restored.reserve(state.records.size());
        for (const auto& record : state.records)
        {
            auto& node = restored.emplace_back(record->Restore());
            nodes.emplace(node->id,node.get());
        }
        for (const auto& record : state.records)
            if (record->parent)
                nodes.at(record->object.id)->parent = nodes.at(record->parent);

        // Keep the live ID allocator monotonic, including when branching after undo.
        scene.RestoreObjects(std::move(restored));
        scene.mainCamera = state.camera;
        h = {};
        for (int id : state.selected) h.selected.insert(nodes.at(id));
        for (int id : state.collapsed) h.collapsed.insert(nodes.at(id));
        if (state.active) h.active = nodes.at(state.active);
        if (state.anchor) h.anchor = nodes.at(state.anchor);
        h.Refresh(scene);
        return true;
    }
};
