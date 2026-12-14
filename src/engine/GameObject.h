
#pragma once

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

struct Vector3
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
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

enum class Component { Transform, Camera, Light, Collider, RigidBody, Player, Look, UI, Material, Count };
enum class Collider { None, Box, Mesh, Capsule };

struct ImageTexture;
struct Material
{
    float color[3]{0.68f, 0.73f, 0.81f};
    std::shared_ptr<ImageTexture> texture;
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

struct PlayerController
{
    float speed = 5;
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
    bool Enabled(Component type) const { return !disabled.test(static_cast<size_t>(type)); }
    bool transform = true;
    bool HasTransform() const { return transform && Enabled(Component::Transform); }
    bool camera = false;
    bool HasCamera() const { return camera || kind == ObjectKind::Camera; }
    bool CameraActive() const { return HasCamera() && Enabled(Component::Camera); }
    bool LightActive() const { return light && Enabled(Component::Light); }
    bool BodyActive() const { return rigidBody && Enabled(Component::RigidBody) && HasTransform(); }
    bool PlayerActive() const { return player && Enabled(Component::Player) && BodyActive(); }
    Collider ActiveCollider() const { return Enabled(Component::Collider) ? collider : Collider::None; }
    float capsuleHeight = 2;
    float capsuleRadius = 0.5f;
    float fieldOfView = 60;
    float viewDistance = 1000;
    Collider collider = Collider::None;
    std::optional<Material> material;
    const Material* ActiveMaterial() const
    {
        return material && Enabled(Component::Material) ? &*material : nullptr;
    }
    bool CastsShadows() const
    {
        const auto* surface = ActiveMaterial();
        return primitive != Primitive::Empty && (!surface || surface->castShadows);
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
