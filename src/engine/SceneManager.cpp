#include "SceneManager.h"
#include "ObjectReferences.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

SceneManager::~SceneManager()
{
    scripting::FrameScope scope(frame);
    world.EndPlay();
}

Scene* SceneManager::CreateScene(const std::string& name)
{
    if (name.empty()) return nullptr;
    auto [it,added]=snapshots.try_emplace(name);
    return added ? &it->second : nullptr;
}

bool SceneManager::Keep(const GameObject& object) const
{
    auto* root=&object;
    while (root->parent) root=root->parent;
    return persistent.count(root->id)!=0;
}

bool SceneManager::SetPersistent(GameObject& root,bool keep)
{
    if (root.GetScene()!=&world || root.parent) return false;
    if (keep) persistent.insert(root.id);
    else persistent.erase(root.id);
    return true;
}

bool SceneManager::SaveScene(const std::string& name)
{
    if (name.empty() || current.empty() || world.dispatching) return false;
    // Persistent roots are already alive in the destination. Do not duplicate them.
    Scene copy;
    std::vector<GameObject*> saved;
    for (const auto& item : world.GetObjects())
        if (!Keep(*item)) saved.push_back(item.get());
    const auto copies=copy.CopyFrom(world,saved);
    auto camera=copies.find(world.Find(world.mainCamera));
    if (camera!=copies.end()) copy.mainCamera=camera->second->id;
    snapshots.insert_or_assign(name,std::move(copy));
    return true;
}

void SceneManager::Switch(const std::string& name,const Scene& source)
{
    scripting::FrameScope scope(frame);
    world.CheckEdit();
    std::unordered_set<int> outgoing;
    for (const auto& node : world.GetObjects())
        if (!Keep(*node)) outgoing.insert(node->id);
    std::vector<GameObject*> incoming;
    for (const auto& node : source.GetObjects()) incoming.push_back(node.get());
    // Finish all potentially throwing component copies before removing the old level.
    const auto copies=world.CopyFrom(source,incoming);
    // Remove entire trees together, avoiding per-object reparenting and orphan UI canvases.
    auto removed=[&](int id) { return outgoing.count(id)!=0; };
    world.RefreshComponents();
    for (auto* item : world.native)
        if (removed(item->GetGameObject()->id)) world.Detach(item);
    auto& nodes=world.objects;
    for (const auto& node : nodes)
        if (!removed(node->id)) ClearObjectReferences(*node,removed);
    nodes.erase(std::remove_if(nodes.begin(),nodes.end(),
        [&](const auto& node){ return removed(node->id); }),nodes.end());
    if (removed(world.mainCamera)) world.mainCamera=0;
    world.ResetIndexes();
    for (auto it=persistent.begin();it!=persistent.end();)
        if (!world.Find(*it)) it=persistent.erase(it);
        else ++it;
    if (auto* camera=source.Find(source.mainCamera)) world.mainCamera=copies.at(camera)->id;
    current=name;
    elapsed=0;
    if (!world.Playing()) world.BeginPlay();
    else world.Dispatch(Scene::Phase::Begin,0);
}

bool SceneManager::LoadScene(const std::string& name)
{
    auto it=snapshots.find(name);
    if (it==snapshots.end()) return false;
    Switch(name,it->second);
    return true;
}

bool SceneManager::UnloadScene(const std::string& name)
{
    if (name.empty() || current!=name) return false;
    Switch("",Scene{});
    return true;
}

void SceneManager::Tick(float seconds,const scripting::Devices& input)
{
    if (!world.Playing()) return;
    if (!std::isfinite(seconds) || seconds<0) throw std::invalid_argument("Invalid frame duration");
    scripting::FrameScope scope(frame);
    frame.Advance(seconds,input);
    seconds=frame.dt;
    world.Update(seconds);
    constexpr float step=scripting::Frame::fixed;
    elapsed+=std::min(.1f,seconds);
    while (elapsed>=step)
    {
        scripting::FixedScope fixed(frame);
        world.FixedUpdate(step);
        elapsed-=step;
    }
    world.LateUpdate(seconds);
}
