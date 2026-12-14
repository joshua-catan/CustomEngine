#include "Gameplay.h"
#include "Transform.h"
#include "PrimitiveMeshes.h"
#include <glm/gtc/type_ptr.hpp>
#include <btBulletDynamicsCommon.h>
#include <BulletCollision/Gimpact/btGImpactCollisionAlgorithm.h>
#include <BulletCollision/Gimpact/btGImpactShape.h>
#include <algorithm>
#include <cmath>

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
    float elapsed = 0;
    bool hasDynamics = false;

    Simulation()
    {
        world.setGravity({0,-9.81f,0});
        btGImpactCollisionAlgorithm::registerAlgorithm(&dispatcher);
    }

    ~Simulation()
    {
        for (auto& body : bodies)
            world.removeRigidBody(body.rigid.get());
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

Gameplay::Gameplay(Scene& scene) : simulation(std::make_unique<Simulation>())
{
    for (const auto& item : scene.GetObjects())
    {
        if (item->ActiveCollider() != Collider::None || item->BodyActive())
            simulation->AddBody(*item);
        if (item->look && item->Enabled(Component::Look))
        {
            const auto& settings = *item->look;
            auto* view = scene.Find(settings.view);
            auto* body = scene.Find(settings.body);
            // Horizontal input belongs exclusively to the body, never the camera.
            if (!view && !item->player && item.get() != body)
                view = item.get();
            if (view && !view->HasTransform())
                view = nullptr;
            if (body && (body->HasCamera() || body == view || !body->HasTransform()))
                body = nullptr;
            if (view || body)
                simulation->looks.push_back({view, body, settings});
        }
    }
    // Resolve world-space simulation results back to parents before their children.
    auto& bodies = simulation->bodies;
    std::stable_sort(bodies.begin(), bodies.end(), [](const Body& a, const Body& b){ return a.depth < b.depth; });
}

Gameplay::~Gameplay() = default;
bool Gameplay::HasLook() const { return !simulation->looks.empty(); }

bool Gameplay::Update(float seconds, glm::vec2 mouse, const std::function<bool(int)>& held)
{
    auto& sim = *simulation;
    bool changed = sim.Rotate(mouse);
    if (!sim.hasDynamics)
        return changed;
    constexpr float step = 1.f / 60;
    sim.elapsed += std::min(seconds, 0.1f);
    for (auto& body : sim.bodies)
    {
        if (!body.object->BodyActive() && !body.object->parent && !changed)
            continue;
        if (!body.object->BodyActive() || changed)
        {
            const auto pose = Pose(*body.object);
            body.rigid->setWorldTransform(pose);
            sim.world.updateSingleAabb(body.rigid.get());
        }
    }
    while (sim.elapsed >= step)
    {
        for (auto& body : sim.bodies)
            if (body.object->PlayerActive())
                sim.Move(body, held);
        sim.world.stepSimulation(step, 0);
        sim.elapsed -= step;
        for (auto& body : sim.bodies)
        {
            auto& object = *body.object;
            if (!object.BodyActive() || !body.rigid->isActive())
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
    return changed;
}
