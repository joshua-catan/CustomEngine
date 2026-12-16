
#pragma once

#include "GameObject.h"

#include <memory>
#include <functional>
#include <unordered_map>
#include <vector>
#include <string>

class Scene
{
private:
    std::vector<std::unique_ptr<GameObject>> objects;
    int nextId = 1;
    friend class GameObject;
    friend class SceneManager;
    friend class Gameplay;
    std::unordered_map<int,GameObject*> ids;
    mutable std::unordered_map<std::string,std::vector<GameObject*>> names,tags;
    mutable std::unordered_map<const GameObject*,std::vector<GameObject*>> children;
    mutable std::unordered_map<std::type_index,std::vector<Component*>> types;
    mutable bool dirty=true;
    void Index() const;
    void Adopt(GameObject& object);
    bool playing=false, dispatching=false, simulationLocked=false, componentsDirty=true;
    std::vector<Component*> native;
    std::vector<std::function<void(Scene&)>> pending;
    enum class Phase { Begin, Update, Fixed, Late };
    void CheckEdit(bool nativeOnly=false) const;
    void RefreshComponents();
    bool Dispatch(Phase phase,float dt);
    void Detach(Component* item) noexcept;
    void Flush();
    void ResetIndexes();
    std::unordered_map<GameObject*,GameObject*> CopyFrom(const Scene& sourceScene,
        const std::vector<GameObject*>& sources);

public:
    Scene()=default;
    ~Scene();
    Scene(Scene&& other);
    Scene& operator=(Scene&& other);
    void RestoreObjects(std::vector<std::unique_ptr<GameObject>> restored);
    void BeginPlay();
    void EndPlay() noexcept;
    bool Playing() const { return playing; }
    bool Update(float dt) { return Dispatch(Phase::Update,dt); }
    bool FixedUpdate(float dt) { return Dispatch(Phase::Fixed,dt); }
    bool LateUpdate(float dt) { return Dispatch(Phase::Late,dt); }
    void Defer(std::function<void(Scene&)> action);
    GameObject* Find(const std::string& name) const;
    GameObject* FindWithTag(const std::string& tag) const;
    std::vector<GameObject*> FindGameObjectsWithTag(const std::string& tag) const;
    template<class T> std::vector<T*> FindObjectsOfType() const
    {
        std::vector<T*> result;
        if constexpr (std::is_base_of_v<Component,T>)
        {
            Index();
            auto it=types.find(typeid(T));
            if (it!=types.end())
            {
                result.reserve(it->second.size());
                for (auto* value : it->second) result.push_back(static_cast<T*>(value));
            }
        }
        else
        {
            for (const auto& node : objects)
                if (auto* item=node->GetComponent<T>()) result.push_back(item);
        }
        return result;
    }
    Scene Clone() const;
    GameObject* CreateGameObject(const std::string& name) { return CreateObject(name); }
    GameObject* Instantiate(const GameObject& source);
    std::unordered_map<GameObject*,GameObject*> CloneObjects(const std::vector<GameObject*>& sources);
    std::vector<GameObject*> Children(const GameObject& parent) const;
    bool Destroy(ObjectHandle handle);
    GameObject* CreateObject(const std::string& name);
    GameObject* CreateSpecial(ObjectKind kind, GameObject* context = nullptr);
    GameObject* Find(int id) const;
    GameObject* Camera() const;
    int mainCamera = 0;
    bool SetParent(GameObject& object, GameObject* parent, bool keepWorld = true);
    void RemoveComponent(GameObject& object, ComponentKind type);
    bool DeleteObject(int id);

    const std::vector<std::unique_ptr<GameObject>>& GetObjects() const;
};