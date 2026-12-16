#pragma once
#include "Scene.h"
#include "../../sdk/Frame.h"
#include <map>
#include <unordered_set>

// Named, in-memory scene snapshots and one active native simulation.
class SceneManager
{
    std::map<std::string,Scene> snapshots;
    std::unordered_set<int> persistent;
    std::string current;
    float elapsed=0;
    scripting::Frame frame;
    Scene world;
    bool Keep(const GameObject& object) const;
    void Switch(const std::string& name,const Scene& source);
public:
    ~SceneManager();
    Scene& ActiveScene() { return world; }
    const std::string& ActiveName() const { return current; }
    Scene* CreateScene(const std::string& name);
    bool SaveScene(const std::string& name);
    bool LoadScene(const std::string& name);
    bool UnloadScene(const std::string& name);
    bool SetPersistent(GameObject& root,bool keep=true);
    void Tick(float seconds,const scripting::Devices& input={});
};
