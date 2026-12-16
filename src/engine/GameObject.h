
#pragma once

#include "Animation.h"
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

enum class Component { Transform, Camera, Light, Collider, RigidBody, Player, Look, UI, Material, Animator, MeshRenderer, Pickable, Raycast, Script, Count };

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

class GameObject
{
public:
    int id = 0;
    std::string name;
    Primitive primitive = Primitive::Cube;
    ObjectKind kind = ObjectKind::Spatial;
    std::bitset<static_cast<size_t>(Component::Count)> disabled;
    bool activeSelf = true;
    bool ActiveInHierarchy() const
    {
        for (auto* node = this; node; node = node->parent)
            if (!node->activeSelf) return false;
        return true;
    }
    bool Enabled(Component type) const { return !disabled.test(static_cast<size_t>(type)); }
    bool transform = true;
    bool HasTransform() const { return transform && Enabled(Component::Transform); }
    bool camera = false;
    bool HasCamera() const { return camera || kind == ObjectKind::Camera; }
    bool CameraActive() const { return HasCamera() && Enabled(Component::Camera) && ActiveInHierarchy(); }
    bool LightActive() const { return light && Enabled(Component::Light) && ActiveInHierarchy(); }
    bool BodyActive() const { return rigidBody && Enabled(Component::RigidBody) && HasTransform() && ActiveInHierarchy(); }
    bool PlayerActive() const { return player && Enabled(Component::Player) && BodyActive(); }
    Collider ActiveCollider() const { return collider != Collider::None && Enabled(Component::Collider) && ActiveInHierarchy() ? collider : Collider::None; }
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
        return !stowed && primitive != Primitive::Empty && meshRenderer && Enabled(Component::MeshRenderer) && ActiveInHierarchy();
    }
    bool VisibleMesh() const
    {
        return RendersMesh() && meshRenderer->shadows != ShadowMode::Only && meshRenderer->opacity > 0;
    }
    const Material* ActiveMaterial() const
    {
        return material && Enabled(Component::Material) ? &*material : nullptr;
    }
    bool CastsShadows() const
    {
        const auto* surface = ActiveMaterial();
        return RendersMesh() && (meshRenderer->shadows == ShadowMode::Only ||
            (meshRenderer->shadows == ShadowMode::On && meshRenderer->opacity > 0 && (!surface || surface->castShadows)));
    }
    std::optional<RigidBody> rigidBody;
    std::optional<PlayerController> player;
    std::optional<LookController> look;
    std::optional<LightSettings> light;
    std::optional<UISettings> ui;

    const char* KindName() const { return kindNames[static_cast<size_t>(kind)]; }
    bool IsWidget() const { return ui && kind != ObjectKind::Canvas; }
    GameObject* Canvas()
    {
        for (auto* node = this; node; node = node->parent)
            if (node->kind == ObjectKind::Canvas)
                return node;
        return nullptr;
    }

    std::shared_ptr<Model> model;
    std::shared_ptr<std::filesystem::path> asset;
    std::vector<ScriptComponent> scripts;

    bool AddScript(std::shared_ptr<std::filesystem::path> file)
    {
        if (!file) return false;
        for (const auto& script : scripts)
            if (*script.file == *file) return false;
        scripts.push_back({std::move(file)});
        return true;
    }
    GameObject* parent = nullptr;

    bool HasAncestor(const GameObject* ancestor) const
    {
        for (auto* current = parent; current; current = current->parent)
            if (current == ancestor)
                return true;
        return false;
    }

    Vector3 position;
    Vector3 rotation;
    Vector3 scale = { 1.0f, 1.0f, 1.0f };

    GameObject(int objectId, const std::string& objectName)
        : id(objectId), name(objectName)
    {
    }
};
