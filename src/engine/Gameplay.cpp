#include "Gameplay.h"
#include "ScriptRuntime.h"
#include "../../sdk/Time.h"
#include <stdexcept>
#include "Transform.h"
#include "PrimitiveMeshes.h"
#include <glm/gtc/type_ptr.hpp>
#include <btBulletDynamicsCommon.h>
#include <BulletCollision/Gimpact/btGImpactCollisionAlgorithm.h>
#include <BulletCollision/Gimpact/btGImpactShape.h>
#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace
{
btVector3 PhysicsVector(glm::vec3 v) { return {v.x, v.y, v.z}; }

glm::mat3 ShapeBasis(const GameObject& object)
{
    return glm::transpose(glm::mat3(WorldRotation(&object))) * glm::mat3(WorldMatrix(&object));
}

btTransform Pose(const GameObject& object)
{
    auto matrix = WorldRotation(&object);
    matrix[3] = glm::vec4(WorldPosition(object), 1);
    btTransform pose;
    pose.setFromOpenGLMatrix(glm::value_ptr(matrix));
    return pose;
}

struct Body
{
    GameObject* object;
    std::unique_ptr<btTriangleMesh> triangles;
    std::unique_ptr<btCollisionShape> shape;
    std::unique_ptr<btRigidBody> rigid;
    int depth = 0;
    bool suspended = false;

    void BuildShape(bool dynamic)
    {
        if (object->ActiveCollider() == Collider::Capsule)
        {
            const auto size = CapsuleSize(*object);
            shape = std::make_unique<btCapsuleShape>(size.x, std::max(0.f, size.y - 2 * size.x));
        }
        else if (object->ActiveCollider() == Collider::Mesh && object->primitive != Primitive::Empty)
        {
            const auto [vertices, mesh] = ObjectMesh(*object);
            const auto basis = ShapeBasis(*object);
            triangles = std::make_unique<btTriangleMesh>();
            triangles->preallocateVertices(mesh.count);
            triangles->preallocateIndices(mesh.count);
            const auto& points = vertices;
            auto vertex = [&](int i) { return PhysicsVector(basis * glm::vec3(points[i])); };
            for (int i = mesh.first; i < mesh.first + mesh.count; i += 3)
                triangles->addTriangle(vertex(i), vertex(i+1), vertex(i+2), false);
            if (dynamic)
            {
                auto moving = std::make_unique<btGImpactMeshShape>(triangles.get());
                moving->setMargin(0.005f);
                moving->updateBound();
                shape = std::move(moving);
            }
            else
                shape = std::make_unique<btBvhTriangleMeshShape>(triangles.get(), true);
        }
        else if (object->ActiveCollider() == Collider::Box)
            shape = std::make_unique<btBoxShape>(PhysicsVector(BoxHalfSize(*object)));
        else
            shape = std::make_unique<btEmptyShape>();
    }
};

struct Look
{
    GameObject* view;
    GameObject* body;
    LookController settings;
};
}

glm::vec3 BoxHalfSize(const GameObject& object)
{
    const glm::vec3 half = object.primitive == Primitive::Empty ?
        glm::vec3(0.5f) : ObjectMesh(object).mesh.bounds;
    const auto basis = ShapeBasis(object);
    // A plane needs a thin volume to be a valid box.
    return glm::max(glm::vec3(0.01f), glm::abs(basis[0]) * half.x +
        glm::abs(basis[1]) * half.y + glm::abs(basis[2]) * half.z);
}

glm::vec2 CapsuleSize(const GameObject& object)
{
    const auto basis = ShapeBasis(object);
    const float radius = std::max(0.01f, object.capsuleRadius * std::max(glm::length(basis[0]), glm::length(basis[2])));
    return {radius, std::max(2 * radius, object.capsuleHeight * glm::length(basis[1]))};
}

struct Gameplay::Simulation
{
    btDefaultCollisionConfiguration config;
    btCollisionDispatcher dispatcher{&config};
    btDbvtBroadphase broadphase;
    btSequentialImpulseConstraintSolver solver;
    btDiscreteDynamicsWorld world{&dispatcher, &broadphase, &solver, &config};
    std::vector<Body> bodies;
    std::vector<Look> looks;
    std::vector<std::pair<GameObject*, AnimationPlayer>> animations;
    struct Carrier
    {
        GameObject* player;
        GameObject* view;
        GameObject* item = nullptr;
        GameObject* anchor = nullptr;
        const PickableObject* settings = nullptr;
    };
    struct KeyState { bool down = false, pressed = false, pickup = false; };
    std::unordered_map<int, KeyState> keys;
    std::vector<Carrier> carriers;
    std::unordered_map<int, const PickableObject*> pickups;
    Scene& scene;
    float elapsed = 0;
    bool hasDynamics = false;

    ScriptRuntime* scripts;
    scripting::Frame nativeFrame;
    scripting::Frame& clock;

    Simulation(Scene& source,ScriptRuntime* runtime)
        : scene(source),scripts(runtime),clock(runtime ? runtime->Frame() : nativeFrame)
    {
        scripting::FrameScope scope(clock);
        world.setGravity({0,-9.81f,0});
        btGImpactCollisionAlgorithm::registerAlgorithm(&dispatcher);
        if (scene.Playing()) throw std::logic_error("Gameplay requires a stopped scene");
        scene.simulationLocked=true;
        try { scene.BeginPlay(); }
        catch (...) { scene.simulationLocked=false; throw; }
    }

    ~Simulation()
    {
        scripting::FrameScope scope(clock);
        scene.EndPlay();
        scene.simulationLocked=false;
        for (auto& body : bodies)
            if (!body.suspended)
                world.removeRigidBody(body.rigid.get());
    }

    bool Fixed()
    {
        scripting::FixedScope fixed(clock);
        bool changed=scripts && scripts->Run(ScriptRuntime::Phase::Fixed);
        return scene.FixedUpdate(clock.dt) || changed;
    }

    bool Late()
    {
        bool changed=scene.LateUpdate(clock.dt);
        return (scripts && scripts->Run(ScriptRuntime::Phase::Late)) || changed;
    }

    void AddBody(GameObject& object)
    {
        auto& entry = bodies.emplace_back();
        entry.object = &object;
        for (auto* p = object.parent; p; p = p->parent)
            ++entry.depth;
        const auto* settings = object.BodyActive() ? &*object.rigidBody : nullptr;
        const float mass = settings ? settings->mass : 0;
        entry.BuildShape(mass > 0);
        btVector3 inertia(0,0,0);
        if (mass > 0 && !object.PlayerActive() && !settings->lockRotation && object.ActiveCollider() != Collider::None)
            entry.shape->calculateLocalInertia(mass, inertia);
        auto& rigid = entry.rigid;
        rigid = std::make_unique<btRigidBody>(mass, nullptr, entry.shape.get(), inertia);
        rigid->setUserPointer(&object);
        rigid->setWorldTransform(Pose(object));
        if (object.PlayerActive())
        {
            rigid->setFriction(0);
            rigid->setAngularFactor(0);
            rigid->setActivationState(DISABLE_DEACTIVATION);
        }
        if (mass > 0 && (object.ActiveCollider() == Collider::Box || object.ActiveCollider() == Collider::Capsule))
        {
            const auto half = object.ActiveCollider() == Collider::Box ? BoxHalfSize(object) : glm::vec3(CapsuleSize(object).x);
            const float radius = std::min({half.x,half.y,half.z}) * 0.8f;
            rigid->setCcdMotionThreshold(radius);
            rigid->setCcdSweptSphereRadius(radius);
        }
        world.addRigidBody(rigid.get());
        if (settings && !settings->gravity)
            rigid->setGravity({0,0,0});
        hasDynamics |= mass > 0;
    }

    bool Carried(const GameObject& object) const
    {
        for (const auto& carrier : carriers)
            if (carrier.item && (&object == carrier.item || object.HasAncestor(carrier.item)))
                return true;
        return false;
    }

    std::optional<RaycastHit> Cast(const GameObject& source, const GameObject* player,
                                   const GameObject& defaultOrigin, float reach) const
    {
        const auto* ray = source.raycast ? &*source.raycast : nullptr;
        if (ray && !source.Enabled(ComponentKind::Raycast)) return {};
        const auto* from = ray && ray->origin ? scene.Find(ray->origin) : &defaultOrigin;
        if (!source.ActiveInHierarchy() || !from || !from->ActiveInHierarchy() || !from->HasTransform()) return {};
        const auto origin = WorldPosition(*from);
        const auto direction = -glm::vec3(WorldRotation(from)[2]);
        float distance = ray ? ray->distance : reach;
        if (distance <= 0) return {};

        struct Query : btCollisionWorld::ClosestRayResultCallback
        {
            using ClosestRayResultCallback::ClosestRayResultCallback;
            const GameObject* root = nullptr;
            const GameObject* emitter = nullptr;
            bool Ignore(const GameObject* node) const
            {
                return node == root || node == emitter || node->HasAncestor(root) || node->HasAncestor(emitter);
            }
            bool needsCollision(btBroadphaseProxy* proxy) const override
            {
                const auto* body = static_cast<const btCollisionObject*>(proxy->m_clientObject);
                return !Ignore(static_cast<GameObject*>(body->getUserPointer())) &&
                    ClosestRayResultCallback::needsCollision(proxy);
            }
        };
        const auto a = PhysicsVector(origin), b = PhysicsVector(origin + direction * distance);
        Query query(a,b);
        query.root = player ? player : &source;
        query.emitter = from;
        world.rayTest(a,b,query);
        GameObject* hit = nullptr;
        if (query.hasHit())
        {
            hit = static_cast<GameObject*>(query.m_collisionObject->getUserPointer());
            distance *= query.m_closestHitFraction;
        }
        // Optional fallback for visible geometry without a physics shape.
        if (!ray || ray->includeMeshes)
        {
            for (const auto& node : scene.GetObjects())
            {
                if (!node->VisibleMesh() || node->ActiveCollider() != Collider::None ||
                    query.Ignore(node.get()) || Carried(*node))
                    continue;
                const auto matrix = WorldMatrix(node.get());
                if (glm::determinant(glm::mat3(matrix)) == 0) continue;
                const auto inverse = glm::inverse(matrix);
                if (ObjectMesh(*node).Intersect(glm::vec3(inverse * glm::vec4(origin, 1)),
                    glm::mat3(inverse) * direction, glm::vec3(1), distance))
                    hit = node.get();
            }
        }
        if (!hit) return {};
        auto* target = hit;
        while (target && !pickups.count(target->id))
            target = target->parent;
        return RaycastHit{hit, target, origin + direction * distance, distance};
    }

    GameObject* Aim(Carrier& carrier) const
    {
        const auto* player = carrier.player->player ? &*carrier.player->player : nullptr;
        const auto& source = carrier.player->raycast ? *carrier.player : *carrier.view;
        const auto hit = Cast(source, carrier.player, *carrier.view, player ? player->reach : 3.f);
        auto* target = hit ? hit->pickupTarget : nullptr;
        if (!target || !target->ActiveInHierarchy() || !target->HasTransform() || target->player ||
            target == carrier.view || carrier.view->HasAncestor(target))
            return nullptr;
        const auto& pickup = *pickups.at(target->id);
        if (!keys.at(pickup.keys[PickableObject::Pickup]).pressed) return nullptr;
        auto* anchor = scene.Find(pickup.hand ? pickup.hand : (player ? player->holdObject : 0));
        if (!anchor || !anchor->ActiveInHierarchy() || !anchor->HasTransform() || anchor->ui || anchor == target || anchor->HasAncestor(target))
            return nullptr;
        for (const auto& other : carriers)
            if (other.player->HasAncestor(target) || (other.item && other.item->HasAncestor(target)))
                return nullptr;
        carrier.anchor = anchor;
        carrier.settings = &pickup;
        return target;
    }

    void SetHeld(GameObject& item, bool holding)
    {
        for (auto& body : bodies)
        {
            if (body.object != &item && !body.object->HasAncestor(&item))
                continue;
            body.suspended = holding;
            auto* rigid = body.rigid.get();
            if (holding)
                world.removeRigidBody(rigid);
            else
            {
                rigid->setCenterOfMassTransform(Pose(*body.object));
                rigid->setInterpolationWorldTransform(rigid->getWorldTransform());
                rigid->setLinearVelocity({0,0,0});
                rigid->setAngularVelocity({0,0,0});
                rigid->clearForces();
                world.addRigidBody(rigid);
                if (body.object->BodyActive() && !body.object->rigidBody->gravity)
                    rigid->setGravity({0,0,0});
                rigid->activate(true);
            }
        }
    }

    void Stow(GameObject& item, bool hidden)
    {
        for (const auto& node : scene.GetObjects())
            if (node.get() == &item || node->HasAncestor(&item))
                node->stowed = hidden;
    }

    bool Interact(const std::function<bool(int)>& held)
    {
        if (pickups.empty()) return false;
        bool tryPickup = false;
        for (auto& [key, state] : keys)
        {
            const bool down = held(key);
            state.pressed = down && !state.down;
            state.down = down;
            tryPickup |= state.pickup && state.pressed;
        }
        bool changed = false;
        for (auto& carrier : carriers)
        {
            if (carrier.item)
            {
                const auto& binding = carrier.settings->keys;
                if (keys.at(binding[PickableObject::Drop]).pressed)
                {
                    Stow(*carrier.item, false);
                    SetHeld(*carrier.item, false);
                    carrier.item = nullptr;
                    changed = true;
                }
                else if (carrier.settings->manualEquip && keys.at(binding[PickableObject::Equip]).pressed)
                {
                    Stow(*carrier.item, !carrier.item->stowed);
                    changed = true;
                }
            }
            else if (tryPickup)
            {
                if (auto* item = Aim(carrier))
                {
                    carrier.item = item;
                    SetHeld(*item, true);
                    Stow(*item, carrier.settings->manualEquip);
                    changed = true;
                }
            }
        }
        return changed;
    }

    bool FollowAnchors()
    {
        bool changed = false;
        for (const auto& carrier : carriers)
        {
            if (!carrier.item)
                continue;
            auto& item = *carrier.item;
            const auto offset = glm::mat3(WorldRotation(carrier.anchor)) * Vec(carrier.settings->offset);
            const auto local = LocalPoint(item.parent, WorldPosition(*carrier.anchor) + offset);
            const auto rotation = EulerDegrees(glm::transpose(WorldRotation(item.parent)) * WorldRotation(carrier.anchor));
            changed |= Vec(item.position) != local || Vec(item.rotation) != Vec(rotation);
            item.position = Components(local);
            item.rotation = rotation;
        }
        return changed;
    }

    bool Rotate(glm::vec2 mouse)
    {
        if (mouse == glm::vec2(0))
            return false;
        bool changed = false;
        for (auto& look : looks)
        {
            const auto& s = look.settings;
            if (look.body && mouse.x)
            {
                look.body->rotation.y = std::remainder(look.body->rotation.y - mouse.x * s.sensitivity, 360.f);
                changed = true;
            }
            if (look.view && mouse.y)
            {
                auto& pitch = look.view->rotation.x;
                pitch = std::clamp(std::remainder(pitch, 360.f) + mouse.y * s.sensitivity *
                    (s.invertY ? 1 : -1), -s.pitchLimit, s.pitchLimit);
                changed = true;
            }
        }
        return changed;
    }

    void Move(Body& body, const std::function<bool(int)>& held)
    {
        const auto& player = *body.object->player;
        const auto& keys = player.keys;
        glm::vec3 forward = -glm::vec3(WorldRotation(body.object)[2]);
        forward.y = 0;
        forward = glm::length(forward) > 0.0001f ? glm::normalize(forward) : glm::vec3(0,0,-1);
        const auto right = glm::cross(forward, glm::vec3(0,1,0));
        glm::vec3 velocity = forward * float(held(keys[0]) - held(keys[1])) +
            right * float(held(keys[3]) - held(keys[2]));
        if (glm::length(velocity) > 0)
            velocity = glm::normalize(velocity) * player.speed;
        velocity.y = body.rigid->getLinearVelocity().y();
        body.rigid->setLinearVelocity(PhysicsVector(velocity));
    }
};

Gameplay::Gameplay(Scene& scene,ScriptRuntime* runtime) : simulation(std::make_unique<Simulation>(scene,runtime))
{
    for (const auto& item : scene.GetObjects())
    {
        if (!item->ActiveInHierarchy()) continue;
        if (item->animator && item->animator->autoPlay && item->Enabled(ComponentKind::Animator) &&
            !item->animator->clips.empty() && !item->BodyActive())
        {
            AnimationPlayer player;
            player.state = item->animator->entry;
            player.Bind(scene,*item);
            player.Advance(*item, 0);
            simulation->animations.emplace_back(item.get(), player);
        }
        if (item->ActiveCollider() != Collider::None || item->BodyActive())
            simulation->AddBody(*item);
        if (item->pickable && item->Enabled(ComponentKind::Pickable))
        {
            const auto& pickup = *item->pickable;
            // Explicit bindings take precedence over a target's own default component.
            if (pickup.target > 0)
                simulation->pickups[pickup.target] = &pickup;
            else if (pickup.target == 0)
                simulation->pickups.emplace(item->id, &pickup);
        }
        if (item->PlayerActive())
        {
            auto* camera = scene.Camera();
            simulation->carriers.push_back({item.get(), camera ? camera : item.get()});
        }
        if (item->look && item->Enabled(ComponentKind::Look))
        {
            const auto& settings = *item->look;
            auto* view = scene.Find(settings.view);
            auto* body = scene.Find(settings.body);
            // Horizontal input belongs exclusively to the body, never the camera.
            if (!view && !item->player && item.get() != body)
                view = item.get();
            if (view && (!view->ActiveInHierarchy() || !view->HasTransform()))
                view = nullptr;
            if (body && (!body->ActiveInHierarchy() || body->HasCamera() || body == view || !body->HasTransform()))
                body = nullptr;
            if (view || body)
                simulation->looks.push_back({view, body, settings});
        }
    }
    if (simulation->carriers.empty())
    {
        auto* camera = scene.Camera();
        if (camera && camera->raycast && camera->Enabled(ComponentKind::Raycast))
            simulation->carriers.push_back({camera, camera});
    }
    for (const auto& [id, pickup] : simulation->pickups)
    {
        for (int key : pickup->keys)
            simulation->keys.try_emplace(key);
        simulation->keys.at(pickup->keys[PickableObject::Pickup]).pickup = true;
    }
    // Resolve world-space simulation results back to parents before their children.
    auto& bodies = simulation->bodies;
    std::stable_sort(bodies.begin(), bodies.end(), [](const Body& a, const Body& b){ return a.depth < b.depth; });
}

Gameplay::~Gameplay() = default;
bool Gameplay::HasLook() const { return !simulation->looks.empty(); }

std::optional<RaycastHit> Gameplay::Raycast(const GameObject& source) const
{
    if (!source.raycast) return {};
    const auto* player = &source;
    while (player && !player->PlayerActive()) player = player->parent;
    const auto* camera = source.PlayerActive() ? simulation->scene.Camera() : nullptr;
    return simulation->Cast(source, player, camera ? *camera : source, source.raycast->distance);
}

bool Gameplay::Update(float seconds, glm::vec2 mouse, const std::function<bool(int)>& held, bool movedByScript,
                      const scripting::Devices* devices)
{
    auto& sim = *simulation;
    if (!std::isfinite(seconds) || seconds<0) throw std::invalid_argument("Invalid frame duration");
    scripting::FrameScope scope(sim.clock);
    scripting::Devices fallback;
    if (!devices)
    {
        for (int key=32;key<=348;++key) fallback.keys[key]=held(key);
        fallback.motion={mouse.x,mouse.y,0};
        devices=&fallback;
    }
    sim.clock.Advance(seconds,*devices);
    seconds=sim.clock.dt;
    bool changed=sim.scripts && sim.scripts->Run(ScriptRuntime::Phase::Update);
    changed |= sim.scene.Update(seconds);
    if (seconds==0) return sim.Late() || changed || movedByScript;
    changed |= sim.Rotate(mouse) || movedByScript;
    bool animated = false;
    for (auto& [object, player] : sim.animations)
        if (!sim.Carried(*object))
            animated |= player.Advance(*object, seconds);
    changed |= sim.FollowAnchors();
    changed |= sim.Interact(held);
    constexpr float step=Time::GetFixedDeltaTime();
    sim.elapsed += std::min(seconds, 0.1f);
    if (!sim.hasDynamics)
    {
        while (sim.elapsed >= step)
        {
            changed |= sim.Fixed();
            sim.elapsed -= step;
        }
        changed |= sim.FollowAnchors();
        changed |= sim.Late();
        return changed || animated;
    }
    for (auto& body : sim.bodies)
    {
        if (body.suspended) continue;
        if (!body.object->BodyActive() && !body.object->parent && !changed && !animated)
            continue;
        if (!body.object->BodyActive() || changed || (animated && body.object->parent))
        {
            const auto pose = Pose(*body.object);
            body.rigid->setWorldTransform(pose);
            sim.world.updateSingleAabb(body.rigid.get());
        }
    }
    changed |= animated;
    while (sim.elapsed >= step)
    {
        changed |= sim.Fixed();
        for (auto& body : sim.bodies)
            if (!body.suspended && body.object->PlayerActive())
                sim.Move(body, held);
        sim.world.stepSimulation(step, 0);
        sim.elapsed -= step;
        for (auto& body : sim.bodies)
        {
            auto& object = *body.object;
            if (body.suspended || !object.BodyActive() || !body.rigid->isActive())
                continue;
            glm::mat4 result(1);
            body.rigid->getWorldTransform().getOpenGLMatrix(glm::value_ptr(result));
            const auto local = LocalPoint(object.parent, glm::vec3(result[3]));
            changed |= Vec(object.position) != local;
            object.position = Components(local);
            if (!object.PlayerActive() && !object.rigidBody->lockRotation)
            {
                result[3] = glm::vec4(0,0,0,1);
                const auto rotation = EulerDegrees(glm::transpose(WorldRotation(object.parent)) * result);
                changed |= Vec(object.rotation) != Vec(rotation);
                object.rotation = rotation;
            }
        }
    }
    changed |= sim.FollowAnchors();
    changed |= sim.Late();
    return changed;
}
