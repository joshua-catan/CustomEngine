#include "engine/Gameplay.h"
#include "engine/Model.h"
#include "engine/Transform.h"
#include <cmath>
#include <iostream>
#include <stdexcept>

static void Check(bool valid, const char* message)
{
    if (!valid)
        throw std::runtime_error(message);
}

static void Advance(Gameplay& game, int frames, int key = 0)
{
    for (int i = 0; i < frames; ++i)
        game.Update(1.f / 60, {}, [key](int k) { return k == key; });
}

static void TestBody(Collider shape)
{
    Scene scene;
    auto* ground = scene.CreateObject("Ground");
    ground->primitive = Primitive::Plane;
    ground->scale = {8,1,8};
    ground->collider = Collider::Mesh;
    auto* box = scene.CreateObject("Box");
    box->collider = shape;
    box->position = {0,4,0};
    box->scale = {1,2,1};
    box->rigidBody.emplace();
    Gameplay game(scene);
    Advance(game, 150);
    Check(std::abs(box->position.y - 1) < .08f, "Scaled rigid body should settle on the mesh floor");
}

static void TestOpening()
{
    Scene scene;
    auto* platform = scene.CreateObject("Two ledges");
    platform->primitive = Primitive::Model;
    platform->model = std::make_shared<Model>();
    platform->model->bounds = {3,0,2};
    auto& vertices = platform->model->vertices;
    for (float x : {-3.f,1.f})
        vertices.insert(vertices.end(), {{x,0,-2,1},{x,0,2,1},{x+2,0,2,1},
            {x,0,-2,1},{x+2,0,2,1},{x+2,0,-2,1}});
    platform->collider = Collider::Mesh;
    auto* falling = scene.CreateObject("Over opening");
    auto* resting = scene.CreateObject("Over ledge");
    for (auto* obj : {falling, resting})
    {
        obj->position.y = 2;
        obj->collider = Collider::Box;
        obj->rigidBody.emplace();
    }
    resting->position.x = 2;
    Gameplay game(scene);
    Advance(game, 100);
    Check(falling->position.y < -2 && std::abs(resting->position.y - .5f) < .04f,
        "Mesh collider should preserve the opening");
}

static void TestController()
{
    Scene scene;
    auto* floor = scene.CreateObject("Ground");
    floor->position.y = -.5f;
    floor->scale = {20,1,20};
    floor->collider = Collider::Box;
    auto* wall = scene.CreateObject("Wall");
    wall->position = {0,1,-3};
    wall->scale = {5,3,1};
    wall->collider = Collider::Box;
    auto* player = scene.CreateObject("Player");
    player->position.y = 2;
    player->player.emplace().keys[0] = 'I';
    player->collider = Collider::Capsule;
    player->rigidBody.emplace().mass = 75;
    auto* camera = scene.CreateSpecial(ObjectKind::Camera, player);
    camera->position = {0,.7f,0};
    auto& look = camera->look.emplace();
    look.view = camera->id;
    look.body = player->id;
    auto copy = scene.Clone();
    Gameplay game(copy);
    auto* body = copy.Find(player->id);
    Advance(game, 60, 'W');
    Check(std::abs(body->position.z) < .01f, "Old forward binding must be inactive");
    Advance(game, 90, 'I');
    Check(std::abs(body->position.y - 1) < .04f && std::abs(body->position.z + 2) < .08f,
        "Player should stop at the wall and stand on the floor");
    game.Update(.02f, {100,-1000}, [](int) { return false; });
    Check(body->rotation.y < -10 && body->rotation.x == 0 && copy.Camera()->rotation.x == 85 &&
        copy.Camera()->rotation.y == 0, "Independent body yaw and camera pitch");
    Check(player->position.z == 0 && camera->rotation.x == 0, "Play must isolate editor transforms");
}

static void TestComponentState()
{
    Scene scene;
    auto* body = scene.CreateObject("Body");
    auto* view = scene.CreateSpecial(ObjectKind::Camera, body);
    view->position = {0,.7f,0};
    auto& look = view->look.emplace();
    look.view = view->id;
    look.body = body->id;
    body->player.emplace();
    body->rigidBody.emplace().gravity = false;
    body->collider = Collider::Capsule;
    const auto forward = [](int key) { return key == 'W'; };
    {
        Gameplay game(scene);
        game.Update(1.f/60, {750,0}, forward);
        Check(std::abs(body->rotation.y + 90) < .001f && view->rotation.y == 0 &&
            body->position.x > .07f && std::abs(body->position.z) < .001f,
            "Horizontal input turns only the body and changes walking direction");
        game.Update(1.f/60, {0,-100}, forward);
        Check(view->rotation.x > 10 && body->rotation.x == 0 && body->position.y == 0,
            "Pitch must not tilt walking");
    }
    body->disabled.set(size_t(Component::Player));
    view->disabled.set(size_t(Component::Look));
    {
        Gameplay game(scene);
        const auto start = Vec(body->position);
        game.Update(.05f, {10,10}, forward);
        Check(!game.HasLook() && Vec(body->position) == start, "Disabled input components");
    }
    view->disabled.reset();
    look.body = view->id;
    {
        Gameplay game(scene);
        game.Update(.02f, {30,0}, forward);
        Check(view->rotation.y == 0, "Camera cannot be a yaw target");
    }
    view->disabled.set(size_t(Component::Camera));
    Check(!scene.Camera(), "Disabled camera");
    scene.RemoveComponent(*body, Component::Player);
    Check(!body->player && body->ActiveCollider() == Collider::Capsule && body->BodyActive(),
        "Deleting the controller preserves the collider and rigid body");
    scene.RemoveComponent(*body, Component::RigidBody);
    Check(!body->BodyActive() && body->ActiveCollider() == Collider::Capsule, "Independent collider");
    scene.RemoveComponent(*body, Component::Collider);
    Check(body->ActiveCollider() == Collider::None, "Delete collider");
    scene.RemoveComponent(*body, Component::Transform);
    Check(!body->HasTransform() && WorldPosition(*view) == Vec(view->position), "Identity without transform");
}

static void TestTextureCoordinates()
{
    const auto& shapes = GetPrimitiveMeshes();
    Check(shapes.texcoords.size() == shapes.vertices.size(), "UV count must match vertex count");
    for (const auto& mesh : shapes.ranges)
        for (int i = mesh.first; i < mesh.first + mesh.count; i += 3)
        {
            const auto a = shapes.texcoords[i];
            const auto u = shapes.texcoords[i+1] - a;
            const auto v = shapes.texcoords[i+2] - a;
            Check(std::abs(u.x*v.y - u.y*v.x) > 1e-8f, "Primitive must cover texture area");
        }
    const glm::vec4 triangle[] = {{-1,-1,0,1},{1,-1,0,1},{1,1,0,1}};
    glm::vec2 uv[3];
    ProjectTriangleUV(triangle, {1,1,0}, uv);
    Check(uv[0] == glm::vec2(0,0) && uv[1] == glm::vec2(1,0) && uv[2] == glm::vec2(1,1),
        "Fallback mapping on a flat mesh");
}

static void TestMaterial()
{
    Scene scene;
    auto* box = scene.CreateObject("Box");
    auto& material = box->material.emplace();
    material.metallic = .8f;
    material.smoothness = .35f;
    material.castShadows = false;
    material.receiveShadows = false;
    auto game = scene.Clone();
    auto* copy = game.Find(box->id);
    Check(!copy->CastsShadows() && !copy->ActiveMaterial()->receiveShadows &&
        copy->ActiveMaterial()->smoothness == .35f, "Game keeps the material");
    copy->material->metallic = 0;
    Check(box->material->metallic == .8f, "Independent material copies");
    box->disabled.set(size_t(Component::Material));
    Check(!box->ActiveMaterial() && box->CastsShadows(), "Disabled material restores defaults");
    scene.RemoveComponent(*box, Component::Material);
    Check(!box->material && box->Enabled(Component::Material), "Material removal clears disabled state");
}

int main()
{
    TestTextureCoordinates();
    TestMaterial();
    TestComponentState();
    TestBody(Collider::Box);
    TestBody(Collider::Mesh);
    TestOpening();
    TestController();
    std::cout << "Gameplay tests passed.\n";
}
