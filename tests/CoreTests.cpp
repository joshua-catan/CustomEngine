#include "engine/Scene.h"
#include "engine/ComponentRegistry.h"
#include "engine/SceneManager.h"
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace
{
void Check(bool pass,const char* message)
{
    if (!pass) throw std::runtime_error(message);
}

bool Near(Vector3 a, Vector3 b)
{
    const auto d=a-b;
    return std::abs(d.x)+std::abs(d.y)+std::abs(d.z)<.001f;
}

struct Health : Component
{
    explicit Health(int initial) : points(initial) {}
    int points;
    void Update(float dt) override
    {
        Transform* pose=GetTransform();
        pose->Translate({dt,0,0});
    }
};

struct ThrowOnCopy : Component
{
    ThrowOnCopy()=default;
    ThrowOnCopy(const ThrowOnCopy&) { throw std::runtime_error("copy failed"); }
};

void Objects()
{
    Scene scene;
    auto* player=scene.CreateGameObject("Player");
    auto* hand=scene.CreateGameObject("Hand");
    player->SetTag("Friendly");
    Check(player->SetLayer(5) && !player->SetLayer(32) && player->layer==5,"Layer bounds");
    Check(scene.SetParent(*hand,player,false) && !scene.SetParent(*player,hand),"Reject cycles");
    auto* health=hand->AddComponent<Health>(100);
    Check(health==hand->AddComponent<Health>(50) && health->points==100,"One component per type");
    Check(health->GetGameObject()==hand && health->GetTransform()==hand->GetComponent<Transform>(),"Owner");
    player->SetActive(false);
    Check(!health->IsActiveAndEnabled(),"Parent activation");
    player->SetActive(true);
    health->SetEnabled(false);
    Check(!health->IsActiveAndEnabled(),"Individual enable");
    health->SetEnabled(true);
    Component* base=health;
    base->Update(.25f);
    Check(health->IsActiveAndEnabled() && hand->position.x==.25f,"Polymorphic transform");
    RigidBody* body=nullptr;
    Check(!hand->TryGetComponent(body),"Absent built-in");
    hand->AddComponent<RigidBody>()->mass=7;
    Check(hand->TryGetComponent(body) && body==&*hand->rigidBody && body->mass==7,"Shared engine data");
    Check(hand->RemoveComponent<RigidBody>() && !hand->rigidBody,"Remove built-in");
    player->raycast.emplace().origin=hand->id;
    auto* copy=scene.Instantiate(*player);
    Check(copy && copy->id!=player->id && copy->tag==player->tag && copy->layer==5,"Clone metadata");
    auto* other=scene.Children(*copy).at(0);
    auto* copied=other->GetComponent<Health>();
    Check(copied && copied!=health && copied->GetGameObject()==other && copy->raycast->origin==other->id,"Clone references");
    auto* replacement=other->ReplaceComponent<Health>(1);
    Check(replacement->points==1 && replacement->GetGameObject()==other,"Replace component");
    Check(health->points==100 && other->RemoveComponent<Health>() && !other->GetComponent<Health>(),"Independent copy");
    auto handle=hand->Handle();
    auto play=scene.Clone();
    auto* twin=play.Find(hand->id);
    Check(twin->GetComponent<Health>()->GetGameObject()==twin && !play.Destroy(handle),"Scene isolation");
    Check(!scene.SetParent(*hand,twin) && !scene.Instantiate(*twin),"Foreign owner");
    Check(scene.Destroy(handle) && !handle && !scene.Destroy(handle),"Expired handle");
    Check(!player->raycast->origin && copy->raycast->origin==other->id,"Reference cleanup");
    other->AddComponent<ThrowOnCopy>();
    auto count=scene.GetObjects().size();
    bool threw=false;
    try { scene.Instantiate(*copy); } catch (const std::runtime_error&) { threw=true; }
    Check(threw && scene.GetObjects().size()==count,"Transactional clone");
}

struct Monitor : Component
{
    std::shared_ptr<std::string> events=std::make_shared<std::string>();
    bool removeSelf=false;
    void Awake() override { *events+="A"; }
    void OnEnable() override { *events+="E"; }
    void Start() override { *events+="S"; }
    void Update(float) override
    {
        *events+="U";
        if (removeSelf)
        {
            auto handle=GetGameObject()->Handle();
            GetScene()->Defer([handle](Scene&) {
                if (auto* item=handle.Get()) item->RemoveComponent<Monitor>();
            });
        }
    }
    void FixedUpdate(float) override { *events+="F"; }
    void LateUpdate(float) override { *events+="L"; }
    void OnDisable() override { *events+="D"; }
    void OnDestroy() override { *events+="X"; }
};

void Lifecycle()
{
    ComponentRegistry types;
    Check(types.Register<Monitor>("Monitor") && !types.Register<Monitor>("Duplicate"),"Unique native registration");
    Scene s;
    auto* parent=s.CreateObject("Root");
    auto* child=s.CreateObject("Child");
    auto* leaf=s.CreateObject("Leaf");
    s.SetParent(*child,parent);
    s.SetParent(*leaf,child);
    auto* observer=types.Attach(*leaf,"Monitor");
    auto events=leaf->GetComponent<Monitor>()->events;
    Check(observer && !types.Attach(*leaf,"Unknown") && types.Names().size()==1,"Named factory");
    auto* health=parent->AddComponent<Health>(12);
    Check(observer->GetComponentInParent<Health>()==health && health->GetComponentInChildren<Monitor>()==observer,
          "Native search through nested hierarchy");
    Check(s.FindObjectsOfType<Monitor>().size()==1 && s.Find("Leaf")==leaf,"Component and name search");
    leaf->SetName("Sensor");
    leaf->SetTag("Enemy");
    child->SetTag("Enemy");
    Check(!s.Find("Leaf") && s.Find("Sensor")==leaf && s.FindWithTag("Enemy")==child &&
          s.FindGameObjectsWithTag("Enemy").size()==2,"Refresh name and tag indexes");
    s.SetParent(*leaf,nullptr);
    Check(!parent->GetComponentInChildren<Monitor>(),"Refresh hierarchy index");
    s.SetParent(*leaf,child);
    parent->SetActive(false);
    s.BeginPlay();
    Check(events->empty(),"Wait for active hierarchy");
    parent->SetActive(true);
    s.Update(.1f);
    s.FixedUpdate(.02f);
    s.LateUpdate(.1f);
    Check(*events=="AESUFL","Ordered lifecycle phases");
    parent->SetActive(false);
    s.Update(.1f);
    parent->SetActive(true);
    s.Update(.1f);
    observer->SetEnabled(false);
    s.Update(.1f);
    observer->SetEnabled(true);
    s.Update(.1f);
    Check(*events=="AESUFLDEUDEU","Enable and disable without restarting");
    leaf->GetComponent<Monitor>()->removeSelf=true;
    s.Update(.1f);
    s.LateUpdate(.1f);
    Check(*events=="AESUFLDEUDEUUDX" && !leaf->GetComponent<Monitor>(),"Deferred self removal");
    Check(s.FindObjectsOfType<Monitor>().empty(),"Invalidate removed component index");
    auto* added=leaf->AddComponent<Monitor>();
    Check(s.FindObjectsOfType<Monitor>().at(0)==added,"Refresh new component index");
    events=added->events;
    s.Update(.1f);
    auto handle=leaf->Handle();
    Check(s.Destroy(handle) && !handle && *events=="AESUDX","Live destruction callbacks");
    s.EndPlay();
    Check(types.Unregister("Monitor") && !types.Attach(*child,"Monitor"),"Factory removal");
}

void Scenes()
{
    SceneManager manager;
    auto* menu=manager.CreateScene("Menu");
    Check(menu && !manager.CreateScene("Menu"),"Named scene creation");
    menu->CreateObject("Menu UI");
    menu->CreateSpecial(ObjectKind::Button);
    auto* level=manager.CreateScene("Level");
    auto* actor=level->CreateObject("Actor");
    auto* tool=level->CreateObject("Tool");
    level->SetParent(*tool,actor);
    actor->raycast.emplace().origin=tool->id;
    auto* view=level->CreateSpecial(ObjectKind::Camera);
    level->mainCamera=view->id;
    auto& world=manager.ActiveScene();
    Check(manager.LoadScene("Menu"),"Load menu");
    auto ui=world.Find("Menu UI")->Handle();
    auto* persistent=world.CreateObject("Session");
    auto token=persistent->Handle();
    persistent->raycast.emplace().origin=ui.Get()->id;
    auto events=persistent->AddComponent<Monitor>()->events;
    Check(manager.SetPersistent(*persistent),"Persistent root");
    manager.Tick(1.f/60);
    Check(*events=="AESUFL","Managed tick");
    Check(!manager.LoadScene("Unknown") && ui && manager.LoadScene("Level") && !ui,"Switch with invalid name guard");
    Check(world.GetObjects().size()==4 && persistent->raycast->origin==0,"Remove UI subtree and clear surviving links");
    Check(token.Get()==persistent && *events=="AESUFL" && world.Camera() && world.mainCamera==world.Camera()->id,
          "Preserve instance without restarting and remap camera");
    auto* player=world.Find("Actor");
    Check(world.Find(player->raycast->origin)==world.Find("Tool") && world.Find("Tool")->parent==player,
          "Remap destination hierarchy");
    player->position.x=5;
    Check(manager.SaveScene("Checkpoint"),"In-memory save");
    player->position.x=9;
    Check(manager.LoadScene("Checkpoint") && world.Find("Actor")->position.x==5 &&
          world.GetObjects().size()==4 && token,"Independent saved state");
    Check(manager.UnloadScene("Checkpoint") && world.GetObjects().size()==1 && token,"Unload with persistent root");
    manager.SetPersistent(*persistent,false);
    manager.LoadScene("Menu");
    Check(!token && *events=="AESUFLDX","Release persistent object");
}

void Transforms()
{
    Scene scene;
    auto* root=scene.CreateObject("Root");
    auto* node=scene.CreateObject("Child");
    root->SetPosition(Vector3(10,0,0));
    root->SetRotation({0,90,0});
    root->SetScale({2,3,4});
    scene.SetParent(*node,root,false);
    auto* t=node->GetTransform();
    t->SetLocalPosition({0,0,1});
    Check(Near(t->GetPosition(),{14,0,0}) && Near(t->Forward(),{-1,0,0}),"Parent rotation and scale");
    Check(Near(t->GetWorldScale(),{2,3,4}),"World axis lengths");
    Check(t->SetPosition({10,6,0}) && Near(t->GetLocalPosition(),{0,2,0}),"World setter");
    t->SetRotation({0,0,0});
    Check(Near(t->Right(),{1,0,0}) && Near(t->Up(),{0,1,0}),"World rotation");
    t->Rotate({15,30,2});
    Vector3 p{1,2,3};
    Check(Near(t->InverseTransformPoint(t->TransformPoint(p)),p),"Inverse point");
    Check(!t->LookAt(t->GetPosition()) && t->LookAt({10,9,0}) && Near(t->Forward(),{0,1,0}),"Vertical LookAt");
    t->SetPosition({1,0,0});
    Check(t->RotateAround({}, {0,1,0},90) && Near(t->GetPosition(),{0,0,-1}),"Orbit");
    auto before=t->GetLocalPosition();
    root->SetScale({0,1,1});
    Check(!t->SetPosition({}) && Near(before,t->GetLocalPosition()) && !root->GetTransform()->TryInverseTransformPoint({},p),
          "Singular transform leaves position intact");
}
}

int main()
{
    Lifecycle();
    Scenes();
    Objects();
    Transforms();
    std::cout<<"Core tests passed.\n";
}
