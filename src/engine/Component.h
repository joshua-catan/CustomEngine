#pragma once

#include <memory>
#include <typeindex>
#include <type_traits>
#include <utility>
#include <vector>

class GameObject;
class Transform;
class Scene;

enum class ComponentKind { Transform, Camera, Light, Collider, RigidBody, Player, Look, UI, Material, Animator, MeshRenderer, Pickable, Raycast, Script, Count };

// Native component contract. Owner binding happens after construction.
class Component
{
    GameObject* owner = nullptr;
    bool enabled = true;
    bool awake = false, active = false, started = false;
    friend class Scene;
    friend class GameObject;
protected:
    Component() = default;
    Component(const Component& other) : enabled(other.enabled) {}
    Component& operator=(const Component&) = delete;
public:
    virtual ~Component() = default;
    GameObject* GetGameObject() const { return owner; }
    Transform* GetTransform() const;
    Scene* GetScene() const;
    template<class T> T* GetComponent() const;
    template<class T> T* GetComponentInChildren() const;
    template<class T> T* GetComponentInParent() const;
    bool IsEnabled() const { return enabled; }
    void SetEnabled(bool value) { enabled=value; }
    bool IsActiveAndEnabled() const;
    virtual void Awake() {}
    virtual void Start() {}
    virtual void Update(float) {}
    virtual void FixedUpdate(float) {}
    virtual void LateUpdate(float) {}
    virtual void OnEnable() {}
    virtual void OnDisable() {}
    virtual void OnDestroy() {}
};

// Small, per-object, exact-type store. The typed copy function avoids slicing on scene copies.
class ComponentStore
{
    struct Entry
    {
        std::type_index type;
        std::unique_ptr<Component> value;
        std::unique_ptr<Component> (*copy)(const Component&);
    };
    std::vector<Entry> entries;
    friend class Scene;
    friend class GameObject;
public:
    ComponentStore() = default;
    ComponentStore(const ComponentStore& source)
    {
        entries.reserve(source.entries.size());
        for (const auto& e : source.entries)
            entries.push_back({e.type,e.copy(*e.value),e.copy});
    }
    template<class T> T* Find() const
    {
        for (const auto& e : entries)
            if (e.type==typeid(T)) return static_cast<T*>(e.value.get());
        return nullptr;
    }
    template<class T, class... Args> T* Add(Args&&... args)
    {
        if (auto* existing=Find<T>()) return existing;
        auto value=std::make_unique<T>(std::forward<Args>(args)...);
        auto* result=value.get();
        entries.push_back({typeid(T),std::move(value),[](const Component& c)->std::unique_ptr<Component> {
            return std::make_unique<T>(static_cast<const T&>(c));
        }});
        return result;
    }
    template<class T,class... Args> T* Replace(Args&&... args)
    {
        for (auto& e : entries)
            if (e.type==typeid(T))
            {
                e.value=std::make_unique<T>(std::forward<Args>(args)...);
                return static_cast<T*>(e.value.get());
            }
        return Add<T>(std::forward<Args>(args)...);
    }
    template<class T> bool Remove()
    {
        for (auto it=entries.begin();it!=entries.end();++it)
            if (it->type==typeid(T)) { entries.erase(it); return true; }
        return false;
    }
};
