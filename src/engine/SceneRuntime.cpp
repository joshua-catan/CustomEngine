#include "Scene.h"
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace
{
struct DispatchGuard
{
    bool& flag;
    explicit DispatchGuard(bool& value) : flag(value)
    {
        if (flag) throw std::logic_error("Nested scene callbacks are not allowed");
        flag=true;
    }
    ~DispatchGuard() { flag=false; }
};
}

void GameObject::Editing(bool nativeOnly)
{
    if (!scene) return;
    scene->CheckEdit(nativeOnly);
    scene->dirty=scene->componentsDirty=true;
}
void GameObject::MetadataChanged() { if (scene) scene->dirty=true; }
void GameObject::SetName(const std::string& value)
{
    if (name==value) return;
    // Legacy script GameObject views borrow name.c_str() for the duration of Play.
    if (scene && scene->simulationLocked)
        throw std::logic_error("Renaming objects requires stopped gameplay");
    name=value;
    MetadataChanged();
}
void GameObject::Detach(Component* c)
{
    if (!scene || !c) return;
    scene->Detach(c);
    // A teardown callback may have populated the index while this component was still present.
    scene->dirty=scene->componentsDirty=true;
}
std::vector<GameObject*> GameObject::DirectChildren() const
{
    return scene ? scene->Children(*this) : std::vector<GameObject*>{};
}

Scene::~Scene() { EndPlay(); }
Scene::Scene(Scene&& other) { *this=std::move(other); }
Scene& Scene::operator=(Scene&& other)
{
    if (this==&other) return *this;
    CheckEdit();
    other.CheckEdit();
    if (other.playing) throw std::logic_error("Stop play before moving a live scene");
    EndPlay();
    objects=std::move(other.objects);
    nextId=std::exchange(other.nextId,1);
    mainCamera=std::exchange(other.mainCamera,0);
    ResetIndexes();
    other.ResetIndexes();
    return *this;
}

void Scene::Adopt(GameObject& object)
{
    object.scene=this;
    ids[object.id]=&object;
    dirty=componentsDirty=true;
}
void Scene::ResetIndexes()
{
    ids.clear();
    native.clear();
    dirty=componentsDirty=true;
    for (auto& object : objects) Adopt(*object);
}
void Scene::RestoreObjects(std::vector<std::unique_ptr<GameObject>> restored)
{
    CheckEdit();
    if (playing) throw std::logic_error("History restore requires stopped playback");
    objects=std::move(restored);
    ResetIndexes();
}
void Scene::Index() const
{
    if (!dirty) return;
    names.clear();
    tags.clear();
    children.clear();
    types.clear();
    for (auto& node : objects)
    {
        for (const auto& entry : node->components.entries)
            types[entry.type].push_back(entry.value.get());
        names[node->name].push_back(node.get());
        tags[node->tag].push_back(node.get());
        if (node->parent) children[node->parent].push_back(node.get());
    }
    dirty=false;
}
GameObject* Scene::Find(const std::string& name) const
{
    Index();
    auto it=names.find(name);
    return it==names.end() ? nullptr : it->second.front();
}
GameObject* Scene::FindWithTag(const std::string& tag) const
{
    Index();
    auto it=tags.find(tag);
    return it==tags.end() ? nullptr : it->second.front();
}
std::vector<GameObject*> Scene::FindGameObjectsWithTag(const std::string& tag) const
{
    Index();
    auto it=tags.find(tag);
    return it==tags.end() ? std::vector<GameObject*>{} : it->second;
}

void Scene::CheckEdit(bool nativeOnly) const
{
    if (dispatching) throw std::logic_error("Use Scene::Defer for changes inside component callbacks");
    if (simulationLocked && !nativeOnly)
        throw std::logic_error("Stop gameplay before changing the physics or script object list");
}

void Scene::Defer(std::function<void(Scene&)> action)
{
    if (!action) return;
    if (dispatching && playing) pending.push_back(std::move(action));
    else if (dispatching) return;
    else action(*this);
}
void Scene::Flush()
{
    if (pending.empty()) return;
    auto batch=std::move(pending);
    pending.clear();
    for (auto& action : batch) action(*this);
}
void Scene::RefreshComponents()
{
    if (!componentsDirty) return;
    native.clear();
    for (auto& node : objects)
        for (auto& entry : node->components.entries)
            native.push_back(entry.value.get());
    componentsDirty=false;
}

void Scene::BeginPlay()
{
    if (playing || dispatching) throw std::logic_error("Scene already running");
    playing=true;
    try { Dispatch(Phase::Begin,0); }
    catch (...) { EndPlay(); throw; }
}

bool Scene::Dispatch(Phase phase,float dt)
{
    if (dispatching || !playing) throw std::logic_error("Scene not ready for another tick");
    if (!std::isfinite(dt) || dt<0) throw std::invalid_argument("Invalid frame duration");
    RefreshComponents();
    bool changed=false;
    {
        DispatchGuard guard(dispatching);
        // Complete each initialization phase before the next one starts.
        for (auto* c : native)
            if (!c->awake && c->owner->ActiveInHierarchy())
            {
                c->awake=true;
                c->Awake();
                changed=true;
            }
        for (auto* c : native)
        {
            bool next=c->awake && c->IsActiveAndEnabled();
            if (next==c->active) continue;
            c->active=next;
            if (next) c->OnEnable(); else c->OnDisable();
            changed=true;
        }
        for (auto* c : native)
            if (c->active && !c->started && c->IsActiveAndEnabled())
            {
                c->started=true;
                c->Start();
                changed=true;
            }
        for (auto* c : native)
        {
            if (!c->started || !c->active || !c->IsActiveAndEnabled()) continue;
            switch (phase)
            {
            case Phase::Begin: break;
            case Phase::Update: c->Update(dt); break;
            case Phase::Fixed: c->FixedUpdate(dt); break;
            case Phase::Late: c->LateUpdate(dt); break;
            }
            changed=true;
        }
    }
    Flush();
    return changed;
}

void Scene::Detach(Component* c) noexcept
{
    if (!c->awake) return;
    DispatchGuard guard(dispatching);
    if (c->active)
    {
        c->active=false;
        try { c->OnDisable(); }
        catch (...) { std::fputs("OnDisable failed during teardown\n",stderr); }
    }
    c->awake=c->started=false;
    try { c->OnDestroy(); }
    catch (...) { std::fputs("OnDestroy failed during teardown\n",stderr); }
}
void Scene::EndPlay() noexcept
{
    if (!playing || dispatching) return;
    playing=false;
    for (auto& node : objects)
        for (auto& entry : node->components.entries) Detach(entry.value.get());
    pending.clear();
}
