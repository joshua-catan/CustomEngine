
#define GLM_ENABLE_EXPERIMENTAL
#include "Scene.h"
#include "Transform.h"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/euler_angles.hpp>
#include <unordered_map>

glm::mat4 ObjectRotation(const Vector3& degrees)
{
    glm::mat4 rotation(1.0f);
    rotation = glm::rotate(rotation, glm::radians(degrees.x), glm::vec3(1, 0, 0));
    rotation = glm::rotate(rotation, glm::radians(degrees.y), glm::vec3(0, 1, 0));
    return glm::rotate(rotation, glm::radians(degrees.z), glm::vec3(0, 0, 1));
}

Vector3 EulerDegrees(const glm::mat4& rotation)
{
    glm::vec3 angles;
    glm::extractEulerAngleXYZ(rotation, angles.x, angles.y, angles.z);
    return Components(glm::degrees(angles));
}

// Compose local transforms from the leaf up. A null parent is the world origin.
glm::mat4 WorldMatrix(const GameObject* object)
{
    glm::mat4 world(1);
    for (auto* node = object; node; node = node->parent)
    {
        if (!node->HasTransform()) continue;
        auto local = glm::scale(ObjectRotation(node->rotation), Vec(node->scale));
        local[3] = glm::vec4(Vec(node->position), 1);
        world = local * world;
    }
    return world;
}

glm::mat4 WorldRotation(const GameObject* object)
{
    glm::mat4 rotation(1);
    for (auto* node = object; node; node = node->parent)
        if (node->HasTransform())
            rotation = ObjectRotation(node->rotation) * rotation;
    return rotation;
}

glm::vec3 WorldPosition(const GameObject& object)
{
    return glm::vec3(WorldMatrix(object.parent) * glm::vec4(object.HasTransform() ? Vec(object.position) : glm::vec3(0), 1));
}

glm::vec3 LocalPoint(const GameObject* parent, glm::vec3 world)
{
    if (!parent)
        return world;
    const auto matrix = WorldMatrix(parent);
    if (glm::determinant(glm::mat3(matrix)) == 0)
        return glm::vec3(0);
    return glm::vec3(glm::inverse(matrix) * glm::vec4(world, 1));
}

static glm::vec3 ScaleSigns(const GameObject* node)
{
    glm::vec3 signs(1);
    for (; node; node = node->parent)
        if (node->HasTransform())
            signs *= glm::sign(Vec(node->scale));
    return signs;
}

Scene Scene::Clone() const
{
    Scene copy;
    copy.nextId = nextId;
    copy.mainCamera = mainCamera;
    std::unordered_map<GameObject*, GameObject*> nodes;
    for (const auto& object : objects)
    {
        copy.objects.push_back(std::make_unique<GameObject>(*object));
        nodes.emplace(object.get(), copy.objects.back().get());
    }
    for (auto& object : copy.objects)
        if (object->parent)
            object->parent = nodes.at(object->parent);
    return copy;
}

GameObject* Scene::CreateObject(const std::string& name)
{
    auto object = std::make_unique<GameObject>(nextId++, name);

    GameObject* result = object.get();
    objects.push_back(std::move(object));

    return result;
}

GameObject* Scene::Find(int id) const
{
    for (const auto& object : objects)
        if (object->id == id)
            return object.get();
    return nullptr;
}

GameObject* Scene::Camera() const
{
    GameObject* first = nullptr;
    for (const auto& object : objects)
    {
        if (!object->CameraActive())
            continue;
        if (object->id == mainCamera)
            return object.get();
        if (!first)
            first = object.get();
    }
    return first;
}

GameObject* Scene::CreateSpecial(ObjectKind kind, GameObject* context)
{
    const char* label = kindNames[static_cast<size_t>(kind)];
    GameObject* parent = context;
    if (kind > ObjectKind::Canvas && (!parent || !parent->Canvas()))
    {
        parent = nullptr;
        for (const auto& item : objects)
            if (item->kind == ObjectKind::Canvas)
            {
                parent = item.get();
                break;
            }
        if (!parent)
            parent = CreateSpecial(ObjectKind::Canvas);
    }
    int count = 0;
    for (const auto& item : objects)
        if (item->kind == kind)
            ++count;
    auto* object = CreateObject(count ? std::string(label) + " " + std::to_string(count + 1) : label);
    object->kind = kind;
    object->primitive = Primitive::Empty;
    object->meshRenderer.reset();
    object->parent = parent;
    if (kind == ObjectKind::Camera)
    {
        object->position = {0, 1, 6};
        if (!mainCamera)
            mainCamera = object->id;
    }
    else if (kind >= ObjectKind::Directional && kind <= ObjectKind::Area)
    {
        object->light.emplace();
        int lights = 0;
        for (const auto& item : objects)
            if (item->light && item.get() != object)
                ++lights;
        const float x = (lights % 2 == 0 ? -1 : 1) * ((lights + 1) / 2) * 1.2f;
        object->position = {x, 2.2f, 2.2f};
        object->rotation = {-45, 0, 0};
    }
    else if (kind >= ObjectKind::Canvas)
    {
        auto& ui = object->ui.emplace();
        if (kind == ObjectKind::Canvas)
        {
            ui.size[0] = 960;
            ui.size[1] = 540;
        }
        if (kind == ObjectKind::Text || kind == ObjectKind::Button)
            ui.text = label;
        if (kind == ObjectKind::Button || kind == ObjectKind::Panel)
        {
            ui.color[0] = 0.16f;
            ui.color[1] = kind == ObjectKind::Button ? 0.43f : 0.21f;
            ui.color[2] = kind == ObjectKind::Button ? 0.8f : 0.3f;
        }
        if (kind == ObjectKind::Panel)
        {
            ui.size[0] = 420;
            ui.size[1] = 260;
            ui.color[3] = 0.9f;
        }
        if (kind == ObjectKind::Image)
            ui.size[0] = ui.size[1] = 128;
    }
    return object;
}

bool Scene::SetParent(GameObject& object, GameObject* parent, bool keepWorld)
{
    if (parent == &object || (parent && parent->HasAncestor(&object)))
        return false;
    if (object.IsWidget() && (!parent || !parent->Canvas()))
        return false;
    if (object.parent == parent)
        return true;
    if (keepWorld && !object.ui && object.HasTransform())
    {
        const auto destination = WorldMatrix(parent);
        if (glm::determinant(glm::mat3(destination)) == 0)
            return false;
        const auto world = WorldMatrix(&object);
        const auto local = glm::inverse(destination) * world;
        const auto rotation = glm::transpose(WorldRotation(parent)) * WorldRotation(&object);
        // Preserve each world axis length even if the new parent scales unevenly.
        const auto basis = destination * rotation;
        glm::vec3 scale = ScaleSigns(&object) * ScaleSigns(parent);
        for (int i = 0; i < 3; ++i)
            scale[i] *= glm::length(glm::vec3(world[i])) / glm::length(glm::vec3(basis[i]));
        object.position = Components(glm::vec3(local[3]));
        object.rotation = EulerDegrees(rotation);
        object.scale = Components(scale);
    }
    object.parent = parent;
    return true;
}

void Scene::RemoveComponent(GameObject& object, Component type)
{
    if (type == Component::Transform || type == Component::UI || type == Component::Animator)
        for (auto& owner : objects)
            for (auto& script : owner->scripts)
                for (auto it = script.references.begin(); it != script.references.end(); )
                {
                    const auto field = it->first.type;
                    const bool removed = (type == Component::Transform && field == ScriptType::Transform) ||
                        (type == Component::Animator && field == ScriptType::Animation) ||
                        (type == Component::UI && (field == ScriptType::Text || field == ScriptType::Image));
                    if (it->second == object.id && removed)
                        it = script.references.erase(it);
                    else ++it;
                }
    object.disabled.reset(static_cast<size_t>(type));
    switch (type)
    {
    case Component::Transform:
        object.transform = false;
        object.position = object.rotation = {};
        object.scale = {1,1,1};
        break;
    case Component::Camera:
        if (mainCamera == object.id) mainCamera = 0;
        if (object.kind == ObjectKind::Camera) object.kind = ObjectKind::Spatial;
        object.camera = false;
        object.fieldOfView = 60;
        object.viewDistance = 1000;
        break;
    case Component::Light:
        object.light.reset();
        object.kind = ObjectKind::Spatial;
        break;
    case Component::Collider:
        object.collider = Collider::None;
        object.capsuleHeight = 2;
        object.capsuleRadius = 0.5f;
        break;
    case Component::MeshRenderer: object.meshRenderer.reset(); break;
    case Component::Script: object.scripts.clear(); break;
    case Component::Raycast: object.raycast.reset(); break;
    case Component::Pickable: object.pickable.reset(); break;
    case Component::Animator: object.animator.reset(); break;
    case Component::Material: object.material.reset(); break;
    case Component::RigidBody: object.rigidBody.reset(); break;
    case Component::Player: object.player.reset(); break;
    case Component::Look: object.look.reset(); break;
    case Component::UI:
    {
        // Keep the object and its children. Widgets still need a canvas for layout.
        bool needsCanvas = false;
        if (object.kind == ObjectKind::Canvas)
        {
            for (const auto& child : objects)
                if (child->IsWidget() && child->Canvas() == &object)
                {
                    needsCanvas = true;
                    break;
                }
        }
        object.ui.reset();
        object.kind = ObjectKind::Spatial;
        if (needsCanvas)
        {
            auto* canvas = CreateSpecial(ObjectKind::Canvas, &object);
            for (const auto& child : objects)
                if (child->IsWidget() && child->HasAncestor(&object) && !child->Canvas())
                    child->parent = canvas;
        }
        for (const auto& item : objects)
            if (item->ui && item->ui->toggleTarget == object.id)
                item->ui->toggleTarget = 0;
        break;
    }
    case Component::Count: break;
    }
}

bool Scene::DeleteObject(int id)
{
    for (auto it = objects.begin(); it != objects.end(); ++it)
    {
        if (*it && (*it)->id == id)
        {
            if (mainCamera == id)
                mainCamera = 0;
            for (auto& child : objects)
            {
                if (child->parent == it->get() && !SetParent(*child, (*it)->parent))
                    child->parent = (*it)->parent;
                if (child->raycast && child->raycast->origin == id)
                    child->raycast->origin = 0;
                for (auto& script : child->scripts)
                    for (auto it = script.references.begin(); it != script.references.end(); )
                        if (it->second == id) it = script.references.erase(it);
                        else ++it;
                if (child->pickable)
                {
                    // A deleted target must not silently make its owner pickable.
                    if (child->pickable->target == id) child->pickable->target = -1;
                    if (child->pickable->hand == id) child->pickable->hand = 0;
                }
                if (child->player && child->player->holdObject == id)
                    child->player->holdObject = 0;
                if (child->look)
                {
                    if (child->look->body == id) child->look->body = 0;
                    if (child->look->view == id) child->look->view = 0;
                }
                if (child->ui && child->ui->toggleTarget == id)
                    child->ui->toggleTarget = 0;
            }
            const bool removedCanvas = (*it)->kind == ObjectKind::Canvas;
            objects.erase(it);
            if (!removedCanvas)
                return true;
            std::vector<GameObject*> orphans;
            for (auto& child : objects)
                if (child->IsWidget() && !child->Canvas() && (!child->parent || !child->parent->IsWidget()))
                    orphans.push_back(child.get());
            if (!orphans.empty())
            {
                auto* canvas = CreateSpecial(ObjectKind::Canvas);
                for (auto* child : orphans)
                    child->parent = canvas;
            }
            return true;
        }
    }

    return false;
}

std::vector<std::unique_ptr<GameObject>>& Scene::GetObjects()
{
    return objects;
}

const std::vector<std::unique_ptr<GameObject>>& Scene::GetObjects() const
{
    return objects;
}