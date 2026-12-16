#include "engine/Gameplay.h"
#include "engine/ScriptRuntime.h"
#include "engine/ScriptSource.h"
#include "editor/SceneHistory.h"
#include "engine/Model.h"
#include "engine/Transform.h"
#include <cmath>
#include <chrono>
#include <fstream>
#include "engine/AnimationImport.h"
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

struct NativeProbe : Component
{
    int fixed=0,updates=0,late=0,starts=0,stops=0;
    void Start() override { ++starts; }
    void Update(float) override { ++updates; }
    void FixedUpdate(float) override { ++fixed; }
    void LateUpdate(float) override { ++late; }
    void OnDestroy() override { ++stops; }
};

static void TestNativeGameplay()
{
    for (bool dynamic : {false,true})
    {
        Scene scene;
        auto* probe=scene.CreateObject("Probe");
        if (dynamic)
        {
            probe->collider=Collider::Box;
            probe->rigidBody.emplace();
        }
        auto* c=probe->AddComponent<NativeProbe>();
        {
            Gameplay game(scene);
            Check(c->starts==1,"Begin native play");
            game.Update(1.f/30,{},[](int){ return false; });
            Check(c->updates==1 && c->fixed==2 && c->late==1,"Native and physics fixed steps");
        }
        Check(c->stops==1 && !scene.Playing(),"End native play");
    }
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
    body->disabled.set(size_t(ComponentKind::Player));
    view->disabled.set(size_t(ComponentKind::Look));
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
    view->disabled.set(size_t(ComponentKind::Camera));
    Check(!scene.Camera(), "Disabled camera");
    scene.RemoveComponent(*body, ComponentKind::Player);
    Check(!body->player && body->ActiveCollider() == Collider::Capsule && body->BodyActive(),
        "Deleting the controller preserves the collider and rigid body");
    scene.RemoveComponent(*body, ComponentKind::RigidBody);
    Check(!body->BodyActive() && body->ActiveCollider() == Collider::Capsule, "Independent collider");
    scene.RemoveComponent(*body, ComponentKind::Collider);
    Check(body->ActiveCollider() == Collider::None, "Delete collider");
    scene.RemoveComponent(*body, ComponentKind::Transform);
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
    material.tiling[0] = 3;
    material.tiling[1] = .5f;
    material.metallic = .8f;
    material.smoothness = .35f;
    material.castShadows = false;
    material.receiveShadows = false;
    auto game = scene.Clone();
    auto* copy = game.Find(box->id);
    Check(!copy->CastsShadows() && !copy->ActiveMaterial()->receiveShadows &&
        copy->ActiveMaterial()->smoothness == .35f, "Game keeps the material");
    Check(copy->material->tiling[0] == 3 && copy->material->tiling[1] == .5f, "Game keeps material tiling");
    copy->material->metallic = 0;
    Check(box->material->metallic == .8f, "Independent material copies");
    box->disabled.set(size_t(ComponentKind::Material));
    Check(!box->ActiveMaterial() && box->CastsShadows(), "Disabled material restores defaults");
    scene.RemoveComponent(*box, ComponentKind::Material);
    Check(!box->material && box->Enabled(ComponentKind::Material), "Material removal clears disabled state");
}

static void TestChildAnimation()
{
    Scene scene;
    auto* root=scene.CreateObject("Root");
    auto* arm=scene.CreateObject("Arm");
    auto* hand=scene.CreateObject("Hand");
    auto* sibling=scene.CreateObject("Arm");
    arm->parent=sibling->parent=root;
    hand->parent=arm;
    arm->position.y=1;
    hand->position.z=2;
    sibling->position.y=5;
    const auto paths=AnimationPaths(scene,*root);
    Check(paths.at("Arm/Hand")==hand->id && paths.at("Arm#2")==sibling->id,"Child path binding");
    AnimationClip clip;
    clip.fps=20;
    clip.loop=false;
    clip.keys[0]={};
    clip.keys[10].position.x=4;
    clip.children["Arm/Hand"][0]=TransformKey::Read(*hand);
    clip.children["Arm/Hand"][20].position.z=6;
    clip.events[5]="Start";
    auto file=std::filesystem::temp_directory_path()/("child-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count())+".mestanim");
    clip.Save(file);
    auto loaded=AnimationClip::Load(file);
    std::filesystem::remove(file);
    Check(loaded.LastMarker()==20 && loaded.MarkerCount()==5 && loaded.events.at(5)=="Start",
        "Child track extends clip and preserves events");
    auto& animator=root->animator.emplace();
    animator.clips.emplace_back(loaded);
    auto game=scene.Clone();
    Gameplay gameplay(game);
    gameplay.Update(.5f,{},[](int){return false;});
    Check(glm::distance(WorldPosition(*game.Find(hand->id)),glm::vec3(4,1,4))<.001f &&
        game.Find(sibling->id)->position.y==5 && hand->position.z==2,"Local keys and unkeyed sibling");
    animator.clips.emplace_back(AnimationClip{});
    animator.transitions.push_back({0,1,{},.2f});
    AnimationPlayer player;
    player.Bind(scene,*root);
    player.Advance(*root,1);
    Check(hand->position.z==6 && player.state==1,"Child track at transition");
    player.Advance(*root,.1);
    Check(std::abs(hand->position.z-4)<.001f,"Child blend");
    player.Advance(*root,.2);
    Check(hand->position.z==2,"Unkeyed state restores local pose");
}

static void TestAnimationHierarchy()
{
    Scene scene;
    auto* parent = scene.CreateObject("Root");
    auto* child = scene.CreateObject("Child");
    auto* leaf = scene.CreateObject("Leaf");
    child->parent = parent;
    leaf->parent = child;
    child->position.x = leaf->position.x = 1;
    auto& a = parent->animator.emplace();
    AnimationClip clip;
    clip.fps = 25;
    clip.loop = false;
    clip.keys[0] = {};
    clip.keys[9] = {{2,0,0},{0,90,0},{2,2,2}};
    a.clips.emplace_back(clip);
    Gameplay play(scene);
    play.Update(.36f,{},[](int){return false;});
    Check(glm::distance(WorldPosition(*leaf),glm::vec3(2,0,-4)) < .001f &&
        child->position.x == 1 && leaf->position.x == 1, "Nested animation keeps local offsets at 0.36 s");
    clip.keys.clear();
    clip.keys[0] = {{10,0,0}};
    a.clips.emplace_back(clip);
    a.parameters = {{"Move",ParameterType::Bool,1},{"Direction",ParameterType::Float,0}};
    a.transitions.push_back({0,1,{{0},{1,Comparison::Below,0}},.2f});
    AnimationPlayer player;
    player.Advance(*parent,.36);
    Check(player.state==0,"All transition conditions required");
    a.parameters[1].value = -1;
    player.Advance(*parent,.01);
    Check(player.state==1 && parent->position.x==2,"Smooth transition starts at outgoing pose");
    player.Advance(*parent,.1);
    Check(std::abs(parent->position.x-6)<.001,"Smooth midpoint");
    player.Advance(*parent,.2);
    Check(parent->position.x==10 && player.frame==0,"Blend to static pose");
    a.RemoveParameter(1);
    Check(a.transitions.empty(),"Remove dependent multi-condition links");
}

static void TestAnimation()
{
    Scene scene;
    auto* obj = scene.CreateObject("Animated");
    Check(!obj->animator, "Animation is opt-in");
    auto& a = obj->animator.emplace();
    AnimationClip clip;
    clip.fps = 10;
    clip.keys[0] = TransformKey::Read(*obj);
    clip.keys[10] = {{4,0,0},{0,360,0},{3,1,1}};
    clip.events = {{0,"Start"},{3,"Step"},{10,"Done"}};
    a.clips.push_back(clip);
    AnimationPlayer player;
    player.Advance(*obj,.5);
    Check(obj->position.x == 2 && obj->rotation.y == 180 && obj->scale.x == 2 &&
        player.lastEvent == "Step" && player.eventCount == 2, "Animation interpolation and skipped events");
    player.Advance(*obj,1.6);
    Check(player.eventCount == 7 && player.lastEvent == "Start", "Loop events including endpoints");
    auto second = clip;
    second.keys[0].position.x = 17;
    second.loop = false;
    a.clips.push_back(second);
    a.parameters.push_back({"Step",ParameterType::Trigger});
    a.transitions.push_back({0,1,{{0}},0});
    player.Advance(*obj,.25);
    Check(player.state == 1 && obj->position.x == 17 && a.parameters[0].value == 0, "Event trigger consumed");
    player.Advance(*obj,2);
    Check(player.frame == 10 && obj->position.x == 4, "Nonlooping animation holds the last frame");
    a.parameters[0].value = 0;
    auto slow = scene.Clone();
    auto* slower = slow.Find(obj->id);
    slower->animator->clips[0].stateSpeed = .5f;
    Gameplay slowGame(slow);
    slowGame.Update(.4f,{},[](int){return false;});
    Check(std::abs(slower->position.x-.8f)<.001f && a.clips[0].stateSpeed==1,
        "State playback speed applies to one object before its trigger");
    slowGame.Update(.25f,{},[](int){return false;});
    Check(slower->position.x==17, "Slowed state fires its event at the adjusted time");
    auto game = scene.Clone();
    Gameplay gameplay(game);
    gameplay.Update(.4f,{},[](int){return false;});
    Check(game.Find(obj->id)->position.x == 17 && obj->position.x == 4, "Game runs isolated animation");
    obj->disabled.set(size_t(ComponentKind::Animator));
    Check(!player.Advance(*obj,.5) && obj->position.x == 4, "Disabled animator");
    a.RemoveParameter(0);
    Check(a.transitions.empty(), "Remove dependent transitions");
    a.entry = 1;
    a.RemoveClip(0);
    Check(a.entry == 0, "Repair entry index");
    scene.RemoveComponent(*obj,ComponentKind::Animator);
    Check(!obj->animator && obj->Enabled(ComponentKind::Animator), "Remove animator");

    namespace fs = std::filesystem;
    auto file = fs::temp_directory_path() / ("mest-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".mestanim");
    struct Cleanup { fs::path path; ~Cleanup() { std::error_code ec; fs::remove(path, ec); } } cleanup{file};
    clip.Save(file);
    clip.events[5] = "Event with \"quotes\"";
    clip.Save(file);
    auto loaded = AnimationClip::Load(file);
    Check(loaded.keys.at(10).rotation.y == 360 && loaded.events == clip.events && loaded.fps == 10,
        "Animation save and reload");
    auto controller = file;
    controller.replace_extension(".mestcontroller");
    Cleanup removeController{controller};
    Animator saved;
    saved.controller = std::make_shared<fs::path>(controller);
    saved.clips.emplace_back(loaded);
    saved.clips.emplace_back(loaded);
    saved.clips[1].name = "Walk forward";
    saved.clips[1].x = 210;
    saved.clips[1].y = -45;
    saved.clips[1].stateSpeed = .5f;
    saved.entry = 1;
    saved.parameters.push_back({"Moving",ParameterType::Bool,1});
    Check(saved.Connect(1,0)==0 && saved.Connect(1,0)==0 && saved.Connect(1,1)<0, "Unique directed state links");
    saved.Connect(0,1);
    saved.transitions[1].conditions.push_back({0});
    saved.SaveController();
    auto restored = Animator::LoadController(controller);
    Check(restored.transitions.at(1).conditions.at(0).parameter == 0 &&
        restored.transitions[1].blend == .15f, "Transition duration and conditions survive saving");
    Check(restored.entry==1 && restored.clips.size()==2 && restored.clips[1].x==210 &&
        restored.clips[1].y==-45 && restored.clips[1].name=="Walk forward" &&
        restored.clips[1].stateSpeed==.5f && restored.clips[1].events==clip.events &&
        restored.parameters[0].name=="Moving" && restored.transitions.size()==2, "Controller round trip");
    GameObject walker(35,"Walker");
    walker.animator=restored;
    AnimationPlayer playback{restored.entry};
    playback.Advance(walker,1.9);
    Check(playback.state==1,"Wait for slowed animation");
    playback.Advance(walker,.2);
    Check(playback.state==0,"Finish links fire on loop boundary");
    playback.Advance(walker,.01);
    Check(playback.state==1,"Parameter link returns to first state");
    Animator movement;
    movement.controller=saved.controller;
    for (auto name : {"Idle","Walk","Backward","Left","Right"})
    {
        movement.clips.emplace_back(loaded);
        movement.clips.back().name=name;
        int i=int(movement.clips.size())-1;
        Check(movement.AddStateTrigger(i)==i && movement.AddStateTrigger(i)==i,"Unique state triggers");
    }
    movement.SaveController();
    walker.animator=Animator::LoadController(controller);
    AnimationPlayer moving;
    for (int i : {1,3,4,2,0})
    {
        auto& p=walker.animator->parameters[i];
        p.value=1;
        moving.Advance(walker,.02);
        Check(moving.state==i && !p.value,"Trigger from any state");
        p.value=1;
        moving.Advance(walker,.02);
        Check(moving.frame>0 && !p.value,"Current trigger does not restart or queue");
    }
    walker.animator->RemoveParameter(2);
    Check(walker.animator->transitions.size()==4,"Removed movement trigger");
    Animator large;
    large.controller = saved.controller;
    large.clips.assign(1025,loaded);
    large.SaveController();
    Check(Animator::LoadController(controller).clips.size()==1025, "Large controller round trip");
    std::ofstream(controller) << "MESTCONTROLLER 1\n2 0 1 0\nA " << std::quoted(file.filename().string()) <<
        " 1 0 0\nB " << std::quoted(file.filename().string()) << " 1 100 0\n0 1 -1 0 1\n";
    auto legacy = Animator::LoadController(controller);
    Check(legacy.transitions[0].conditions.empty() && legacy.transitions[0].blend == 0, "Legacy controller");
    std::ofstream(controller)<<"MESTCONTROLLER 1 0 0 1 0 3 4 -1 0 0";
    bool badLink=false;
    try { Animator::LoadController(controller); } catch(const std::exception&) { badLink=true; }
    Check(badLink,"Reject links outside the graph");
    std::ofstream(file) << "MESTANIM 1\n30 -1 1 1 1";
    bool rejected = false;
    try { AnimationClip::Load(file); } catch (const std::exception&) { rejected = true; }
    Check(rejected, "Reject invalid clips");

    file.replace_extension(".bvh");
    fs::remove(cleanup.path);
    cleanup.path = file;
    std::ofstream(file) << "HIERARCHY\nROOT Body\n{\n OFFSET 0 0 0\n"
        " CHANNELS 6 Xposition Yposition Zposition Zrotation Xrotation Yrotation\n"
        " End Site\n {\n OFFSET 0 1 0\n }\n}\nMOTION\nFrames: 2\nFrame Time: 0.1\n"
        "0 0 0 0 0 0\n3 0 0 0 0 0\n";
    AnimationImport imported(file);
    auto baked = imported.tracks.at(0).Bake({});
    Check(std::abs(baked.keys.rbegin()->second.position.x-3) < .001f, "Import BVH node motion");
}


static void TestPickup()
{
    Scene scene;
    auto* player = scene.CreateObject("Player");
    player->rigidBody.emplace().gravity = false;
    player->player.emplace();
    auto* camera = scene.CreateSpecial(ObjectKind::Camera);
    camera->parent = player;
    camera->position = {0,1,0};
    auto* hand = scene.CreateObject("Hold");
    hand->primitive = Primitive::Empty;
    hand->parent = camera;
    hand->position = {.3f,-.2f,-1};
    player->player->holdObject = hand->id;
    auto* item = scene.CreateObject("Item");
    item->position = {0,1,-2};
    item->AddPickable();
    item->pickable->offset = {.1f,0,0};
    item->pickable->keys[PickableObject::Pickup] = 'F';
    Check(item->BodyActive() && item->ActiveCollider() == Collider::Box, "Pickup adds physics");
    auto* wall = scene.CreateObject("Wall");
    wall->position = {0,1,-1};
    {
        Gameplay game(scene);
        Advance(game,1,'F');
        Check(item->position.z == -2, "Wall blocks pickup");
        wall->position.x = 5;
        Advance(game,1);
        Advance(game,1,'E');
        Check(item->position.z == -2, "Custom pickup binding");
        Advance(game,1,'F');
        Check(std::abs(item->position.x-.4f)<.001f, "Pick up at anchor plus offset");
        camera->rotation.x = 25;
        const auto grip = glm::mat3(WorldRotation(hand)) * Vec(item->pickable->offset);
        Advance(game,10,'F');
        Check(glm::distance(WorldPosition(*item), WorldPosition(*hand) + grip)<.001f, "Holding key keeps item at rotated anchor");
        Advance(game,1);
        const float height = item->position.y;
        Advance(game,10,'G');
        Check(item->position.y < height-.05f, "Drop restores physics");
    }
    scene.DeleteObject(hand->id);
    Check(!player->player->holdObject, "Clear deleted hold reference");
}

static void TestPickupReferences()
{
    Scene scene;
    auto* player = scene.CreateObject("Player");
    player->player.emplace();
    player->rigidBody.emplace().gravity = false;
    auto* item = scene.CreateObject("Item");
    item->position.z = -2;
    auto* hand = scene.CreateObject("Hand");
    hand->primitive = Primitive::Empty;
    hand->parent = player;
    hand->position = {.4f,.2f,-1};
    hand->rotation.y = 90;
    auto& binding = player->pickable.emplace();
    binding.target = item->id;
    binding.hand = hand->id;
    binding.offset.x = .1f;
    auto play = scene.Clone();
    auto* held = play.Find(item->id);
    {
        Gameplay game(play);
        Advance(game, 1, 'E');
        Check(glm::distance(WorldPosition(*held),glm::vec3(.4f,.2f,-1.1f)) < .001f,
            "External pickup uses assigned hand and local offset without a player default");
        Check(std::abs(held->rotation.y - 90) < .01f, "Hand rotation controls held item");
        Advance(game, 1);
        Advance(game, 1, 'G');
        play.Find(hand->id)->position.x = 3;
        Advance(game, 1);
        Check(std::abs(held->position.x - .4f) < .001f, "Dropped item stops following hand");
    }
    player->disabled.set(size_t(ComponentKind::Pickable));
    {
        Gameplay game(scene);
        Advance(game, 1, 'E');
        Check(item->position.z == -2, "Disabled external binding cannot pick up");
    }
    scene.DeleteObject(hand->id);
    Check(binding.hand == 0, "Deleted hand resets to player default");
    scene.DeleteObject(item->id);
    Check(binding.target == -1, "Deleted target does not redirect to owner");
}

static void TestEquipAndRaycast()
{
    Scene scene;
    auto* view = scene.CreateSpecial(ObjectKind::Camera);
    view->position = {};
    auto& ray = view->raycast.emplace();
    auto* hand = scene.CreateObject("Hand");
    hand->parent = view;
    hand->position = {.4f, -.2f, -1};
    hand->primitive = Primitive::Empty;
    auto* item = scene.CreateObject("Item");
    item->position.z = -2;
    item->rigidBody.emplace().gravity = false;
    item->collider = Collider::Mesh;
    item->AddPickable();
    Check(item->collider == Collider::Mesh && !item->rigidBody->gravity, "Keep existing pickup physics");
    auto& pickup = *item->pickable;
    pickup.hand = hand->id;
    pickup.manualEquip = true;
    pickup.keys = {'F','J','2'};
    auto* child = scene.CreateObject("Detail");
    child->parent = item;
    child->scale = {.5f,.5f,.5f};
    auto* wall = scene.CreateObject("Invisible wall");
    wall->primitive = Primitive::Empty;
    wall->position = {2,0,-1};
    wall->collider = Collider::Box;
    auto* probe = scene.CreateObject("Probe");
    probe->position.x = 2;
    probe->primitive = Primitive::Empty;
    Gameplay game(scene);
    ray.origin = probe->id;
    auto hit = game.Raycast(*view);
    Check(hit && hit->object == wall && !hit->pickupTarget, "Custom ray origin can query non-pickable colliders");
    Advance(game,1,'F');
    Check(!item->stowed, "Non-pickable collider blocks pickup");
    Advance(game,1);
    ray.origin = 0;
    ray.distance = 1;
    Check(!game.Raycast(*view), "Ray distance limits pickup");
    ray.distance = 4;
    ray.includeMeshes = false;
    hit = game.Raycast(*view);
    Check(hit && hit->object == item && hit->pickupTarget == item &&
          std::abs(hit->distance-1.5f)<.05f && std::abs(hit->point.z+1.5f)<.05f, "Ray hit details");
    view->disabled.set(size_t(ComponentKind::Raycast));
    Check(!game.Raycast(*view), "Disabled raycast");
    view->disabled.reset(size_t(ComponentKind::Raycast));
    Advance(game,1,'F');
    Check(!item->VisibleMesh() && !child->CastsShadows() && !game.Raycast(*view), "Stow entire item on pickup");
    hand->position.x = .7f;
    Advance(game,2);
    Check(std::abs(item->position.x-.7f)<.001f, "Hidden item follows hand");
    Advance(game,4,'2');
    Check(item->VisibleMesh() && child->VisibleMesh(), "Equip once per key press");
    Advance(game,1);
    Advance(game,1,'2');
    Check(item->stowed, "Hide equipped item");
    Advance(game,1,'G');
    Check(item->stowed, "Respect rebound drop key");
    Advance(game,1,'J');
    hand->position.x = 2;
    Advance(game,2);
    Check(item->VisibleMesh() && child->VisibleMesh() && std::abs(item->position.x-.7f)<.001f,
          "Dropping hidden item restores visibility and detaches");
}

static void TestMeshRenderer()
{
    Scene scene;
    auto* cube = scene.CreateObject("Cube");
    Check(cube->VisibleMesh() && cube->CastsShadows(), "Default mesh renderer");
    cube->meshRenderer->shadows = ShadowMode::Only;
    Check(!cube->VisibleMesh() && cube->CastsShadows(), "Shadows only");
    cube->meshRenderer->shadows = ShadowMode::Off;
    Check(cube->VisibleMesh() && !cube->CastsShadows(), "Shadow off");
    cube->meshRenderer->opacity = 0;
    Check(!cube->VisibleMesh(), "Zero opacity");
    cube->meshRenderer->opacity = .5f;
    cube->meshRenderer->shadows = ShadowMode::On;
    cube->disabled.set(size_t(ComponentKind::MeshRenderer));
    Check(!cube->VisibleMesh() && !cube->CastsShadows(), "Renderer disabled");
    scene.RemoveComponent(*cube, ComponentKind::MeshRenderer);
    Check(!cube->VisibleMesh() && !cube->meshRenderer, "Renderer removed");
}

static void TestObjectActivation()
{
    Scene scene;
    SceneHistory history;
    Hierarchy hierarchy;
    auto* parent = scene.CreateObject("Group");
    auto* child = scene.CreateObject("Cube");
    child->parent = parent;
    child->AddPickable();
    child->AddScript(std::make_shared<std::filesystem::path>("Missing.cpp"));
    auto* camera = scene.CreateSpecial(ObjectKind::Camera,parent);
    auto* light = scene.CreateSpecial(ObjectKind::Point,parent);
    const int id = child->id;
    history.Commit(scene,hierarchy);
    parent->activeSelf = false;
    history.Commit(scene,hierarchy);
    Check(child->activeSelf && !child->ActiveInHierarchy() && !child->VisibleMesh() &&
        !child->CastsShadows() && !child->BodyActive() && child->ActiveCollider() == Collider::None &&
        !light->LightActive() && !camera->CameraActive() && !scene.Camera(), "Inactive parent suppresses children");
    Check(ScriptRuntime::Collect(scene).empty(), "Skip scripts under inactive parent");
    auto copy = scene.Clone();
    Gameplay game(copy);
    game.Update(.05f,{},[](int){return false;});
    Check(!copy.Find(id)->ActiveInHierarchy() && copy.Find(id)->position.y == 0, "Inactive in Play");
    Check(history.Step(scene,hierarchy,false) && scene.Find(id)->ActiveInHierarchy(), "Undo object activation");
    Check(history.Step(scene,hierarchy,true) && !scene.Find(id)->ActiveInHierarchy(), "Redo object activation");
    child = scene.Find(id);
    child->activeSelf = false;
    child->parent->activeSelf = true;
    Check(!child->VisibleMesh(), "Child retains its local state");
}

static void TestSceneHistory()
{
    Scene scene;
    SceneHistory history;
    Hierarchy hierarchy;
    auto* parent = scene.CreateObject("Parent");
    auto* child = scene.CreateSpecial(ObjectKind::Camera, parent);
    const int rootId = parent->id, cameraId = child->id;
    auto& animator = parent->animator.emplace();
    animator.controller = std::make_shared<std::filesystem::path>("Test.mestcontroller");
    animator.speed = .75f;
    animator.clips.emplace_back(AnimationClip{});
    animator.clips[0].file = std::make_shared<std::filesystem::path>("Walk.mestanim");
    parent->raycast.emplace().origin = cameraId;
    hierarchy.Select(parent);
    hierarchy.Select(child, true);
    history.Commit(scene,hierarchy);
    const auto pose = TransformKey::Read(*child);
    child->position.z = 42;
    history.Commit(scene,hierarchy,cameraId,&pose);
    Check(!history.CanUndo(), "Preview poses do not create undo steps");
    pose.Apply(*child);
    animator.clips[0].name = "Walk";
    history.ControllerSaved(animator);
    animator.clips[0].keys[9] = pose;
    history.ClipSaved(animator.clips[0]);
    parent->name = "Renamed";
    parent->position.x = 5;
    parent->AddPickable();
    history.Commit(scene,hierarchy);
    hierarchy.Select(nullptr);
    scene.DeleteObject(cameraId);
    history.Commit(scene,hierarchy);
    Check(history.Step(scene,hierarchy,false), "Undo delete");
    Check(scene.Find(cameraId)->parent == scene.Find(rootId) && scene.mainCamera == cameraId &&
        scene.Find(rootId)->raycast->origin == cameraId && hierarchy.selected.size() == 2 &&
        hierarchy.active == scene.Find(cameraId), "Undo restores references, selection and main camera");
    Check(history.Step(scene,hierarchy,false) && !scene.Find(rootId)->pickable &&
        scene.Find(rootId)->name == "Parent" && scene.Find(rootId)->position.x == 0, "Undo component and transform");
    const auto& restored = *scene.Find(rootId)->animator;
    Check(restored.speed == .75f && restored.clips[0].name == "Walk" && restored.clips[0].keys.count(9),
          "Scene undo preserves saved graph and clip edits");
    Check(history.Step(scene,hierarchy,true) && scene.Find(rootId)->pickable &&
        scene.Find(rootId)->position.x == 5, "Redo component and transform");
    history.Commit(scene,hierarchy);
    Check(history.CanRedo(), "Unchanged scene retains redo");
    scene.Find(rootId)->pickable->manualEquip = true;
    history.Commit(scene,hierarchy);
    Check(!history.CanRedo(), "Editing after undo starts a branch");
    for (int i = 1; i <= 60; ++i)
    {
        scene.Find(rootId)->position.z = float(i);
        history.Commit(scene,hierarchy);
    }
    int count = 0;
    while (history.Step(scene,hierarchy,false)) ++count;
    Check(count == 50 && scene.Find(rootId)->position.z == 10, "Bounded scene history");
}

static void TestFrameScript(const std::filesystem::path& root)
{
    namespace fs=std::filesystem;
    auto file=std::make_shared<fs::path>(root/"FrameProbe.cpp");
    std::ofstream(*file)<<R"cpp(#include <Script.h>
class FrameProbe : public Component
{
public:
    Text label;
    int step=0;
    void Awake() override { label.text="A"; }
    void OnEnable() override { label.text+="E"; }
    void Start() override
    {
        label.text+="S";
        Input::BindAction("Jump",KeyCode::Space,0,int(PadButton::A));
        Input::BindAxis("Horizontal",KeyCode::J,KeyCode::L);
        Input::SetMouseSensitivity(2);
        Time::SetTimeScale(.5f);
        if (FindWithTag("Hero")!=GetGameObject() || !GetComponentInChildren<Animation>()) throw 1;
        auto& child=Find("Model")->transform;
        Vector3 local;
        if (!child.SetPosition({0,7,0}) || !child.TryInverseTransformPoint({0,8,0},local) ||
            local.y!=1 || child.position.y!=5 || child.Forward().z!=-1) throw 4;
        Invoke([this]{ label.text+="I"; },1.f/60);
        auto id=Invoke([this]{ label.text+="BAD"; },0);
        CancelInvoke(id);
        StartCoroutine([this]{
            ++step;
            label.text+="C";
            return step==1 ? WaitForFrames(2) : Finished();
        });
    }
    void Update(float dt) override
    {
        if (dt!=Time::GetDeltaTime() || dt!=deltaTime) throw 2;
        label.text+="U";
        if (Input::GetButtonDown("Jump")) label.text+="+";
        if (Input::GetButtonUp("Jump")) label.text+="-";
        if (Input::GetKeyDown(KeyCode::Space) && Input::GetMouseButtonDown(0) &&
            Input::GamepadConnected() && Input::GetGamepadButtonDown(PadButton::A) &&
            Input::GetTouchCount()==1 && Input::GetTouch(0).id==42 && Input::GetMouseDelta().x==6 &&
            Input::GetAxis("Horizontal")==1 && Time::GetUnscaledDeltaTime()==dt*2) label.text+="P";
        if (Input::GetKeyUp(KeyCode::Space) && Input::GetGamepadButtonUp(PadButton::A) &&
            Input::GetMouseButtonUp(0)) label.text+="R";
        if (Input::GetKeyDown(KeyCode::P)) Time::SetTimeScale(0);
        if (Input::GetKeyDown(KeyCode::R)) Time::SetTimeScale(1);
        GetTransform()->Translate({dt,0,0});
    }
    void FixedUpdate(float dt) override
    {
        if (dt!=Time::GetFixedDeltaTime() || dt!=Time::GetDeltaTime()) throw 3;
        label.text+="F";
    }
    void LateUpdate() override { label.text+="L"; }
    void OnDisable() override { label.text+="D"; }
    void OnDestroy() override { label.text+="X"; }
};
SCRIPT(FrameProbe)
)cpp";
    Scene scene;
    auto* node=scene.CreateObject("Test");
    node->SetTag("Hero");
    node->position.y=2;
    auto* child=scene.CreateObject("Model");
    scene.SetParent(*child,node);
    child->animator.emplace();
    auto* label=scene.CreateSpecial(ObjectKind::Text);
    node->AddScript(file);
    node->scripts.front().references[{ScriptType::Text,"label"}]=label->id;
    auto& log=label->ui->text;
    {
        ScriptRuntime runtime(ScriptRuntime::Collect(scene),root);
        runtime.Start(scene);
        Gameplay game(scene,&runtime);
        scripting::Devices input;
        auto tick=[&] { game.Update(1.f/30,{},[](int){return false;},false,&input); };
        input.keys.set(32).set('L');
        input.mouse.set(0);
        input.connected=true;
        input.pad.set(0);
        input.count=1;
        input.touches[0].id=42;
        input.motion.x=3;
        tick();
        Check(log=="AESICU+PFL","Component SDK, scaled time, bindings, input and callback order");
        tick();
        Check(log=="AESICU+PFLUFL","Held input produces no repeated edge");
        input={};
        input.keys.set('P');
        tick();
        Check(log=="AESICU+PFLUFLCU-RFL","Release edges and coroutine resumption");
        auto before=node->position.x;
        input={};
        input.keys.set('R');
        tick();
        Check(node->position.x==before && log.substr(log.size()-2)=="UL","Zero time scale keeps controls alive");
        node->SetActive(false);
        tick();
        node->SetActive(true);
        tick();
        Check(log.substr(log.size()-6)=="DEUFFL","Enable without duplicate Start");
    }
    Check(log.substr(log.size()-2)=="DX","Script teardown before DLL unload");
    std::ofstream(*file)<<R"cpp(
extern "C" __declspec(dllexport) unsigned long long ScriptAbi() { return 0; }
extern "C" __declspec(dllexport) void* CreateScriptInstance() { return nullptr; }
)cpp";
    bool rejected=false;
    try
    {
        ScriptRuntime incompatible(ScriptRuntime::Collect(scene),root);
        incompatible.Start(scene);
    }
    catch (const std::runtime_error& e) { rejected=std::string(e.what()).find("different Script SDK")!=std::string::npos; }
    Check(rejected,"Reject a mismatched SDK before calling the factory");
    fs::remove(*file);
}

static void TestScripts()
{
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / ("mest script test " +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Check(fs::create_directory(root), "Create script fixture");
    TestFrameScript(root);
    auto file = std::make_shared<fs::path>(root / "Spin object.cpp");
    std::ofstream(*file) << R"cpp(#include <Script.h>
class Spin : public Script
{
    int frames = 0;
    GameObject* ignored = nullptr;
public:
    using Script::Script;
    // GameObject comment;
    public GameObject cube;
    Transform position;
    Image picture;
    Text label;
    Transform* pointer = nullptr;
    animation playerAnim;
    Animation missing;
    /* Text unused; */
    void Start() override
    {
        gameObject.transform.position.y += 1;
        if (label) label.text = "Ready";
        SetBool("Moving", true);
        if (picture) picture.visible = false;
    }
    void Update() override
    {
        GameObject* local = Find("Other");
        transform.Rotate({0, ++frames * deltaTime, 0});
        if (cube && local && cube.id == local->id && GetKey('W')) cube.transform.position.x += 2;
        if (position) position.scale.z += 1;
        if (pointer) pointer->position.z += 2;
        if (picture) picture.color[3] = .25f;
        if (label) label.fontSize = 42;
        if (playerAnim && !playerAnim("Walk",GetKey('W'))) throw 1;
        if (missing("Walk",true) || playerAnim("Jump",true) || playerAnim("Unknown",true)) throw 2;
    }
};
SCRIPT(Spin)
)cpp";
    Scene editor;
    auto* a = editor.CreateObject("First");
    auto* b = editor.CreateObject("Other");
    auto* text = editor.CreateSpecial(ObjectKind::Text);
    auto* image = editor.CreateSpecial(ObjectKind::Image);
    auto fields = ReadScript(*file).fields;
    Check(fields == std::vector<ScriptField>{{ScriptType::GameObject,"cube"},{ScriptType::Transform,"position"},
        {ScriptType::Image,"picture"},{ScriptType::Text,"label"},{ScriptType::Transform,"pointer"},
        {ScriptType::Animation,"playerAnim"},{ScriptType::Animation,"missing"}},
        "Discover only public script fields");
    Check(!AcceptsScriptField(ScriptType::Image,*b) && !AcceptsScriptField(ScriptType::Text,*image) &&
        AcceptsScriptField(ScriptType::Text,*text) && AcceptsScriptField(ScriptType::GameObject,*image),
        "Typed script fields");
    a->AddScript(file);
    a->animator.emplace().parameters.push_back({"Moving",ParameterType::Bool});
    Check(!AcceptsScriptField(ScriptType::Animation,*b),"Reject objects without Animator");
    b->animator.emplace().parameters={{"Walk",ParameterType::Bool},{"Jump",ParameterType::Trigger}};
    b->animator->clips={AnimationClip{},AnimationClip{}};
    b->animator->clips[0].name="Idle";
    b->animator->clips[1].name="Walk";
    // Switch immediately so blending does not overwrite the script's rotation under test.
    b->animator->transitions={{0,1,{{0}},0},{1,0,{{0,Comparison::Equal,0}},0}};
    Check(AcceptsScriptField(ScriptType::Animation,*b),"Accept Animator target");
    auto& refs = a->scripts.front().references;
    refs[fields[5]]=b->id;
    refs[fields[0]] = refs[fields[1]] = refs[fields[4]] = b->id;
    refs[fields[2]] = image->id;
    refs[fields[3]] = text->id;
    b->AddScript(file);
    b->scripts.front().references[fields[2]] = text->id;
    b->scripts.push_back({std::make_shared<fs::path>(root / "missing.cpp"),{},false});
    auto files = ScriptRuntime::Collect(editor);
    Check(files.size() == 1, "Only unique enabled scripts compile");
    {
        Scene world = editor.Clone();
        ScriptRuntime runtime(files, root);
        runtime.Start(world);
        auto* first = world.Find(a->id);
        auto* other = world.Find(b->id);
        Check(first->animator->parameters[0].value == 1, "Script drives Animator");
        Check(first->position.y == 1 && other->position.y == 1, "Start per attachment");
        Check(runtime.Update(.5f, [](int key){ return key == 'W'; }), "Script dirties scene");
        Check(other->animator->parameters[0].value==1 && !other->animator->parameters[1].value,
              "Animation field drives only the assigned Bool");
        AnimationPlayer movement;
        movement.Advance(*other,.1);
        Check(movement.state==1,"Walk while W is held");
        runtime.Update(.5f, [](int){ return false; });
        Check(!other->animator->parameters[0].value,"Release animation Bool");
        movement.Advance(*other,.1);
        Check(movement.state==0,"Return to Idle on release");
        Check(first->position.y == 1 && first->rotation.y == 1.5f && other->rotation.y == 1.5f,
              "Independent instances and frame timing");
        Check(other->position.x == 2 && other->scale.z == 3, "Script object and transform references");
        auto& picture = *world.Find(image->id)->ui;
        auto& label = *world.Find(text->id)->ui;
        Check(!picture.visible && picture.color[3] == .25f && label.text == "Ready" && label.fontSize == 42 &&
              label.visible && other->position.z == 4, "Typed script UI fields and Transform pointer");
        Check(a->position.y == 0 && b->scale.z == 1 && image->ui->visible && text->ui->text != "Ready",
              "Scripts are isolated to Play");
    }
    editor.RemoveComponent(*b,ComponentKind::Animator);
    Check(!refs.count(fields[5]) && refs.count(fields[0]),"Removing Animator clears only Animation references");
    editor.DeleteObject(b->id);
    Check(refs.size() == 2, "Clear typed script references");
    editor.RemoveComponent(*image,ComponentKind::UI);
    Check(refs.size() == 1 && refs.count(fields[3]), "Clear removed UI component references");
    std::ofstream(*file) << "invalid C++";
    bool failed = false;
    try { ScriptRuntime bad(files,root); }
    catch (const std::runtime_error& e) { failed = std::string(e.what()).find("Spin object.cpp") != std::string::npos; }
    Check(failed, "Compilation errors report the script name");
    fs::remove(*file);
    fs::remove(root);
}

int main()
{
    TestNativeGameplay();
    TestScripts();
    TestObjectActivation();
    TestSceneHistory();
    TestPickup();
    TestPickupReferences();
    TestEquipAndRaycast();
    TestMeshRenderer();
    TestChildAnimation();
    TestAnimationHierarchy();
    TestAnimation();
    TestTextureCoordinates();
    TestMaterial();
    TestComponentState();
    TestBody(Collider::Box);
    TestBody(Collider::Mesh);
    TestOpening();
    TestController();
    std::cout << "Gameplay tests passed.\n";
}
