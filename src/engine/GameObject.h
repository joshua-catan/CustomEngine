
#pragma once

#include "Animation.h"
#include "Component.h"
#include "ObjectTransform.h"
#include <string>
#include <array>
#include <bitset>
#include <memory>
#include <filesystem>
#include <optional>

struct Model;

enum class Primitive { Cube, Sphere, Capsule, Cylinder, Plane, Cone, Count, Empty, Model };
inline constexpr std::array<const char*, static_cast<size_t>(Primitive::Count)> primitiveNames{
    "Cube", "Sphere", "Capsule", "Cylinder", "Plane", "Cone"
};

enum class ObjectKind { Spatial, Camera, Directional, Point, Spot, Area, Canvas, Panel, Text, Image, Button };

inline constexpr const char* kindNames[] = {
    "Object", "Camera", "Directional Light", "Point Light", "Spot Light", "Area Light",
    "Canvas", "Panel", "Text", "Image", "Button"
};

struct LightSettings
{
    float color[3]{1, 1, 1};
    float intensity = 1.5f;
    float range = 12;
    float cone = 55;
    bool shadows = true;
    float size[2]{3, 2};
};

enum class ScriptType { GameObject, Transform, Image, Text, Animation };

struct ScriptField
{
    ScriptType type;
    std::string name;
    bool operator<(const ScriptField& other) const
    {
        return type == other.type ? name < other.name : type < other.type;
    }
    bool operator==(const ScriptField& other) const { return type == other.type && name == other.name; }
};

struct ScriptComponent
{
    std::shared_ptr<std::filesystem::path> file;
    std::map<ScriptField, int> references;
    bool enabled = true;

    bool operator==(const ScriptComponent& other) const
    {
        return file == other.file && references == other.references && enabled == other.enabled;
    }
};
enum class Collider { None, Box, Mesh, Capsule };

enum class ShadowMode { On, Off, Only };

struct MeshRenderer
{
    ShadowMode shadows = ShadowMode::On;
    float opacity = 1;
    bool cullBackFaces = false;
};

struct ImageTexture;
struct Material
{
    float color[3]{0.68f, 0.73f, 0.81f};
    std::shared_ptr<ImageTexture> texture;
    float tiling[2]{1,1};
    float metallic = 0;
    float smoothness = 0.45f;
    bool castShadows = true;
    bool receiveShadows = true;
};

struct RigidBody
{
    float mass = 1;
    bool gravity = true;
    bool lockRotation = false;
};

struct PickableObject
{
    int target = 0; // Zero uses the component owner.
    int hand = 0;   // Zero uses the player's hold transform.
    Vector3 offset;
    bool manualEquip = false;
    enum Action { Pickup, Drop, Equip };
    std::array<int, 3> keys{'E', 'G', '1'};
};

struct RaycastSettings
{
    int origin = 0;
    float distance = 3;
    bool includeMeshes = true;
};

struct PlayerController
{
    float speed = 5;
    int holdObject = 0;
    float reach = 3;
    std::array<int, 4> keys{'W', 'S', 'A', 'D'};
};

struct LookController
{
    int view = 0;
    int body = 0;
    float sensitivity = 0.12f;
    float pitchLimit = 85;
    bool invertY = false;
};

struct UISettings
{
    float offset[2]{};
    float size[2]{180, 56};
    float color[4]{1, 1, 1, 1};
    float fontSize = 26;
    std::string text;
    std::shared_ptr<ImageTexture> image;
    float tiling[2]{1,1};
    int toggleTarget = 0;
    bool visible = true;
};

// Value state shared by editor history, scene cloning and duplication.
struct ObjectData
{
    int id = 0;
    std::string name;
    Primitive primitive = Primitive::Cube;
    ObjectKind kind = ObjectKind::Spatial;
    std::bitset<static_cast<size_t>(ComponentKind::Count)> disabled;
    bool activeSelf = true;
    bool transform = true;
    bool camera = false;
    float capsuleHeight = 2;
    float capsuleRadius = 0.5f;
    float fieldOfView = 60;
    float viewDistance = 1000;
    Collider collider = Collider::None;
    std::optional<Animator> animator;
    std::optional<Material> material;
    std::optional<MeshRenderer> meshRenderer{MeshRenderer{}};
    std::optional<PickableObject> pickable;
    std::optional<RaycastSettings> raycast;
    bool stowed = false; // Runtime only, also hides child meshes and their shadows.
    std::optional<RigidBody> rigidBody;
    std::optional<PlayerController> player;
    std::optional<LookController> look;
    std::optional<LightSettings> light;
    std::optional<UISettings> ui;
    std::shared_ptr<Model> model;
    std::shared_ptr<std::filesystem::path> asset;
    std::vector<ScriptComponent> scripts;
    GameObject* parent = nullptr;
    Vector3 position;
    Vector3 rotation;
    Vector3 scale = { 1.0f, 1.0f, 1.0f };
    std::string tag = "Untagged";
    unsigned layer = 0;
};

// A borrowed reference that expires on deletion or editor scene replacement.
class ObjectHandle
{
    std::weak_ptr<GameObject*> token;
    friend class GameObject;
public:
    GameObject* Get() const
    {
        auto locked=token.lock();
        return locked ? *locked : nullptr;
    }
    explicit operator bool() const { return Get()!=nullptr; }
};

class GameObject : public ObjectData
{
    friend class Scene;
    Scene* scene=nullptr;
    void Editing(bool native);
    void Detach(Component* component);
    void MetadataChanged();
    std::vector<GameObject*> DirectChildren() const;
    Transform view{*this};
    ComponentStore components;
    std::shared_ptr<GameObject*> lifetime;
public:
    GameObject(int objectId,const std::string& objectName) { id=objectId; name=objectName; }
    GameObject(const GameObject& other) : ObjectData(other),components(other.components)
    {
        for (auto& e : components.entries) e.value->owner=this;
    }
    ObjectHandle Handle()
    {
        if (!lifetime) lifetime=std::make_shared<GameObject*>(this);
        ObjectHandle result;
        result.token=lifetime;
        return result;
    }
    Scene* GetScene() const { return scene; }
    void SetName(const std::string& value);
    void SetTag(const std::string& value) { if (tag!=value) { tag=value; MetadataChanged(); } }
    template<class T> T* GetComponentInParent()
    {
        for (auto* item=this;item;item=item->parent)
            if (auto* found=item->GetComponent<T>()) return found;
        return nullptr;
    }
    template<class T> T* GetComponentInChildren()
    {
        if (auto* found=GetComponent<T>()) return found;
        auto queue=DirectChildren();
        for (size_t i=0;i<queue.size();++i)
        {
            if (auto* found=queue[i]->GetComponent<T>()) return found;
            auto children=queue[i]->DirectChildren();
            queue.insert(queue.end(),children.begin(),children.end());
        }
        return nullptr;
    }
    bool SetLayer(unsigned value) { if (value>=32) return false; layer=value; return true; }
    void SetActive(bool value) { activeSelf=value; }
    Transform* GetTransform() { return transform ? &view : nullptr; }
    bool SetPosition(Vector3 value) { return transform && view.SetPosition(value); }
    void SetRotation(Vector3 value) { if (transform) view.SetRotation(value); }
    void SetScale(Vector3 value) { if (transform) view.SetLocalScale(value); }

    template<class T> T* GetComponent()
    {
        if constexpr (std::is_same_v<T,Transform>) return GetTransform();
        else if constexpr (std::is_base_of_v<Component,T>) return components.Find<T>();
        else { auto& slot=*Slot<T>().first; return slot ? &*slot : nullptr; }
    }
    template<class T> bool TryGetComponent(T*& out) { out=GetComponent<T>(); return out!=nullptr; }
    template<class T,class... Args> T* AddComponent(Args&&... args)
    {
        if constexpr (std::is_same_v<T,Transform>)
        {
            if (!transform) Editing(false);
            transform=true;
            return &view;
        }
        else if constexpr (std::is_base_of_v<Component,T>)
        {
            if (auto* existing=components.Find<T>()) return existing;
            Editing(true);
            auto* result=components.Add<T>(std::forward<Args>(args)...);
            static_cast<Component*>(result)->owner=this;
            return result;
        }
        else
        {
            auto& slot=*Slot<T>().first;
            if (!slot) { Editing(false); slot.emplace(std::forward<Args>(args)...); }
            return &*slot;
        }
    }
    template<class T,class... Args> T* ReplaceComponent(Args&&... args)
    {
        static_assert(std::is_base_of_v<Component,T>,"ReplaceComponent expects a native component");
        Editing(true);
        Detach(components.Find<T>());
        auto* result=components.Replace<T>(std::forward<Args>(args)...);
        static_cast<Component*>(result)->owner=this;
        return result;
    }
    template<class T> bool RemoveComponent()
    {
        if constexpr (std::is_base_of_v<Component,T>)
        {
            auto* value=components.Find<T>();
            if (!value) return false;
            Editing(true);
            Detach(value);
            return components.Remove<T>();
        }
        else
        {
            static_assert(!std::is_same_v<T,Transform> && !std::is_same_v<T,Animator>,
                "Use Scene::RemoveComponent for built-in reference cleanup");
            auto& slot=*Slot<T>().first;
            if (!slot) return false;
            Editing(false);
            slot.reset();
            disabled.reset(static_cast<size_t>(Slot<T>().second));
            return true;
        }
    }
private:
    // Pair each optional with its editor enable flag in one place.
    template<class T> auto Slot()
    {
        using K=ComponentKind;
        if constexpr (std::is_same_v<T,RigidBody>) return std::make_pair(&rigidBody,K::RigidBody);
        else if constexpr (std::is_same_v<T,MeshRenderer>) return std::make_pair(&meshRenderer,K::MeshRenderer);
        else if constexpr (std::is_same_v<T,Material>) return std::make_pair(&material,K::Material);
        else if constexpr (std::is_same_v<T,Animator>) return std::make_pair(&animator,K::Animator);
        else if constexpr (std::is_same_v<T,LightSettings>) return std::make_pair(&light,K::Light);
        else if constexpr (std::is_same_v<T,RaycastSettings>) return std::make_pair(&raycast,K::Raycast);
        else if constexpr (std::is_same_v<T,LookController>) return std::make_pair(&look,K::Look);
        else static_assert(std::is_base_of_v<Component,T>,"Unsupported built-in component");
    }
public:
    bool ActiveInHierarchy() const
    {
        for (auto* node = this; node; node = node->parent)
            if (!node->activeSelf) return false;
        return true;
    }
    bool Enabled(ComponentKind type) const { return !disabled.test(static_cast<size_t>(type)); }
    bool HasTransform() const { return transform && Enabled(ComponentKind::Transform); }
    bool HasCamera() const { return camera || kind == ObjectKind::Camera; }
    bool CameraActive() const { return HasCamera() && Enabled(ComponentKind::Camera) && ActiveInHierarchy(); }
    bool LightActive() const { return light && Enabled(ComponentKind::Light) && ActiveInHierarchy(); }
    bool BodyActive() const { return rigidBody && Enabled(ComponentKind::RigidBody) && HasTransform() && ActiveInHierarchy(); }
    bool PlayerActive() const { return player && Enabled(ComponentKind::Player) && BodyActive(); }
    Collider ActiveCollider() const { return collider != Collider::None && Enabled(ComponentKind::Collider) && ActiveInHierarchy() ? collider : Collider::None; }
    void EnsurePickupPhysics()
    {
        if (player || ui || HasCamera()) return;
        if (!rigidBody) rigidBody.emplace();
        if (collider == Collider::None) collider = Collider::Box;
    }
    void AddPickable()
    {
        if (!pickable) pickable.emplace();
        EnsurePickupPhysics();
    }
    bool RendersMesh() const
    {
        return !stowed && primitive != Primitive::Empty && meshRenderer && Enabled(ComponentKind::MeshRenderer) && ActiveInHierarchy();
    }
    bool VisibleMesh() const
    {
        return RendersMesh() && meshRenderer->shadows != ShadowMode::Only && meshRenderer->opacity > 0;
    }
    const Material* ActiveMaterial() const
    {
        return material && Enabled(ComponentKind::Material) ? &*material : nullptr;
    }
    bool CastsShadows() const
    {
        const auto* surface = ActiveMaterial();
        return RendersMesh() && (meshRenderer->shadows == ShadowMode::Only ||
            (meshRenderer->shadows == ShadowMode::On && meshRenderer->opacity > 0 && (!surface || surface->castShadows)));
    }

    const char* KindName() const { return kindNames[static_cast<size_t>(kind)]; }
    bool IsWidget() const { return ui && kind != ObjectKind::Canvas; }
    GameObject* Canvas()
    {
        for (auto* node = this; node; node = node->parent)
            if (node->kind == ObjectKind::Canvas)
                return node;
        return nullptr;
    }

    bool AddScript(std::shared_ptr<std::filesystem::path> file)
    {
        if (!file) return false;
        for (const auto& script : scripts)
            if (*script.file == *file) return false;
        scripts.push_back({std::move(file)});
        return true;
    }

    bool HasAncestor(const GameObject* ancestor) const
    {
        for (auto* current = parent; current; current = current->parent)
            if (current == ancestor)
                return true;
        return false;
    }

};

inline Transform* Component::GetTransform() const { return owner ? owner->GetTransform() : nullptr; }
inline bool Component::IsActiveAndEnabled() const { return owner && enabled && owner->ActiveInHierarchy(); }

inline Scene* Component::GetScene() const { return owner ? owner->GetScene() : nullptr; }
template<class T> T* Component::GetComponent() const { return owner ? owner->GetComponent<T>() : nullptr; }
template<class T> T* Component::GetComponentInChildren() const { return owner ? owner->GetComponentInChildren<T>() : nullptr; }
template<class T> T* Component::GetComponentInParent() const { return owner ? owner->GetComponentInParent<T>() : nullptr; }
