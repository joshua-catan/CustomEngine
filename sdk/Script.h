#pragma once
#include "Vector3.h"
#include "Input.h"
#include "Time.h"
#include "Timers.h"
#include <type_traits>
#include <cstddef>
#include <cstring>
#include <string>

namespace scripting
{
struct Transform
{
    // Local to the parent. Rotation is in degrees.
    Vector3 &position, &rotation, &scale;
    bool assigned = true;
    explicit operator bool() const { return assigned; }
    // Native operations use the same hierarchy math as the editor.
    struct Operations
    {
        Vector3 (*position)(void*);
        Vector3 (*rotation)(void*);
        Vector3 (*scale)(void*);
        bool (*setPosition)(void*,Vector3);
        void (*setRotation)(void*,Vector3);
        Vector3 (*forward)(void*);
        Vector3 (*right)(void*);
        Vector3 (*up)(void*);
        bool (*lookAt)(void*,Vector3);
        bool (*rotateAround)(void*,Vector3,Vector3,float);
        Vector3 (*point)(void*,Vector3);
        bool (*inverse)(void*,Vector3,Vector3&);
    };
    void* target=nullptr;
    const Operations* ops=nullptr;
    Vector3 GetPosition() const { return target ? ops->position(target) : Vector3{}; }
    Vector3 GetRotation() const { return target ? ops->rotation(target) : Vector3{}; }
    Vector3 GetWorldScale() const { return target ? ops->scale(target) : Vector3{}; }
    bool SetPosition(Vector3 v) { return target && ops->setPosition(target,v); }
    void SetRotation(Vector3 v) { if (target) ops->setRotation(target,v); }
    Vector3 Forward() const { return target ? ops->forward(target) : Vector3{}; }
    Vector3 Right() const { return target ? ops->right(target) : Vector3{}; }
    Vector3 Up() const { return target ? ops->up(target) : Vector3{}; }
    bool LookAt(Vector3 v) { return target && ops->lookAt(target,v); }
    bool RotateAround(Vector3 p,Vector3 axis,float degrees)
    {
        return target && ops->rotateAround(target,p,axis,degrees);
    }
    Vector3 TransformPoint(Vector3 p) const { return target ? ops->point(target,p) : Vector3{}; }
    bool TryInverseTransformPoint(Vector3 p,Vector3& local) const
    {
        return target && ops->inverse(target,p,local);
    }
    Vector3 GetLocalPosition() const { return position; }
    Vector3 GetLocalRotation() const { return rotation; }
    Vector3 GetLocalScale() const { return scale; }
    void SetLocalPosition(Vector3 v) { position=v; }
    void SetLocalRotation(Vector3 v) { rotation=v; }
    void SetLocalScale(Vector3 v) { scale=v; }
    void Translate(Vector3 offset) { position += offset; }
    void Rotate(Vector3 degrees) { rotation += degrees; }
};

struct Image;
struct Text;
struct Animation;
struct GameObject
{
    const int id;
    const char* const name;
    Transform transform;
    GameObject* parent=nullptr;
    GameObject* firstChild=nullptr;
    GameObject* nextSibling=nullptr;
    Image* image=nullptr;
    Text* text=nullptr;
    Animation* animator=nullptr;
    bool* active=nullptr;
    const std::string* tag=nullptr;
    void SetActive(bool on) { if (active) *active=on; }
    bool ActiveInHierarchy() const
    {
        for (auto* item=this;item;item=item->parent)
            if (!item->active || !*item->active) return false;
        return true;
    }
    template<class T> T* GetComponent()
    {
        if constexpr (std::is_same_v<T,Transform>) return transform ? &transform : nullptr;
        else if constexpr (std::is_same_v<T,Image>) return image;
        else if constexpr (std::is_same_v<T,Text>) return text;
        else if constexpr (std::is_same_v<T,Animation>) return animator;
        else static_assert(std::is_same_v<T,Transform>,"Unsupported script component type");
    }
    template<class T> bool TryGetComponent(T*& result) { return (result=GetComponent<T>())!=nullptr; }
    template<class T> T* GetComponentInParent()
    {
        for (auto* item=this;item;item=item->parent)
            if (auto* c=item->GetComponent<T>()) return c;
        return nullptr;
    }
    template<class T> T* GetComponentInChildren()
    {
        if (auto* c=GetComponent<T>()) return c;
        for (auto* child=firstChild;child;child=child->nextSibling)
            if (auto* c=child->GetComponentInChildren<T>()) return c;
        return nullptr;
    }
    explicit operator bool() const { return id != 0; }
};

struct Image
{
    bool& visible;
    float (&color)[4];
    bool assigned = true;
    explicit operator bool() const { return assigned; }
};

struct Text
{
    std::string& text;
    float& fontSize;
    bool& visible;
    float (&color)[4];
    bool assigned = true;
    explicit operator bool() const { return assigned; }
};

struct Binding
{
    GameObject* object = nullptr;
    Transform* transform = nullptr;
    Image* image = nullptr;
    Text* text = nullptr;
    Animation* animation = nullptr;
};

enum class Parameter { Bool, Int, Float, Trigger };

struct Context
{
    Frame* frame;
    void* state;
    GameObject* (*find)(void*,const char*,bool);
    void* scene;
    bool (*set)(void*,int,const char*,Parameter,float);
};

struct Animation
{
    Context* context = nullptr;
    int id = 0;
    explicit operator bool() const { return context && id != 0; }
    bool operator()(const char* name, bool value) const
    {
        return *this && context->set(context->scene,id,name,Parameter::Bool,value);
    }
};
}

class Script : public ScriptTimers
{
    scripting::Context& context;
    const scripting::Binding* bindings;
    // Unassigned fields never refer to another script's data.
    Vector3 emptyPosition{}, emptyRotation{}, emptyScale{};
    bool hidden = false;
    float black[4]{}, size = 0;
    std::string emptyText;

protected:
    using GameObject = scripting::GameObject;
    using Transform = scripting::Transform;
    using Image = scripting::Image;
    using Text = scripting::Text;
    using Animation = scripting::Animation;
    using animation = Animation;

    const scripting::Binding& BindingAt(std::size_t i) const { return bindings[i]; }
    Transform Value(Transform* p) { return p ? *p : Transform{emptyPosition,emptyRotation,emptyScale,false}; }
    GameObject Value(GameObject* p) { return p ? *p : GameObject{0,"",Value(static_cast<Transform*>(nullptr))}; }
    Image Value(Image* p) { return p ? *p : Image{hidden,black,false}; }
    Animation Value(Animation* p) { return p ? *p : Animation{}; }
    Text Value(Text* p) { return p ? *p : Text{emptyText,size,hidden,black,false}; }

public:
    GameObject& gameObject;
    Transform& transform;
    float deltaTime = 0;

    Script(scripting::Context& scene, GameObject& self, const scripting::Binding* fields)
        : context(scene), bindings(fields), gameObject(self), transform(self.transform) {}
    virtual ~Script() = default;
    virtual void Awake() {}
    virtual void OnEnable() {}
    virtual void Start() {}
    virtual void Update() {}
    virtual void Update(float) { Update(); }
    virtual void FixedUpdate() {}
    virtual void FixedUpdate(float) { FixedUpdate(); }
    virtual void LateUpdate() {}
    virtual void LateUpdate(float) { LateUpdate(); }
    virtual void OnDisable() {}
    virtual void OnDestroy() {}
    bool enabled=true;

    GameObject* GetGameObject() { return &gameObject; }
    Transform* GetTransform() { return gameObject.GetComponent<Transform>(); }
    template<class T> T* GetComponent() { return gameObject.GetComponent<T>(); }
    template<class T> T* GetComponentInParent() { return gameObject.GetComponentInParent<T>(); }
    template<class T> T* GetComponentInChildren() { return gameObject.GetComponentInChildren<T>(); }

    GameObject* Find(const char* name) const
    {
        return name ? context.find(context.state,name,false) : nullptr;
    }
    GameObject* FindObject(const char* name) const { return Find(name); }
    GameObject* FindWithTag(const char* tag) const
    {
        return tag ? context.find(context.state,tag,true) : nullptr;
    }
    GameObject* FindObjectWithTag(const char* tag) const { return FindWithTag(tag); }
    bool SetBool(const char* name, bool value)
    {
        return context.set(context.scene,gameObject.id,name,scripting::Parameter::Bool,value);
    }
    bool SetInteger(const char* name, int value)
    {
        return context.set(context.scene,gameObject.id,name,scripting::Parameter::Int,float(value));
    }
    bool SetFloat(const char* name, float value)
    {
        return context.set(context.scene,gameObject.id,name,scripting::Parameter::Float,value);
    }
    bool SetTrigger(const char* name)
    {
        return context.set(context.scene,gameObject.id,name,scripting::Parameter::Trigger,1);
    }

    bool GetKey(int key) const
    {
        return Input::GetKey(key);
    }
};

namespace scripting
{
using Factory = Script* (*)(Context&, GameObject&, const Binding*);
// Increment the version for changes to callbacks or layouts with unchanged sizes.
inline constexpr std::uint64_t AbiVersion=3;
inline constexpr std::uint64_t Abi=AbiVersion*1000000007ULL+sizeof(Script)*1000003ULL+
    sizeof(GameObject)*1009ULL+sizeof(Context)*31ULL+sizeof(Binding)+sizeof(Frame)*65537ULL;
}

#ifndef MEST_SCRIPT_HOST
using Component = Script;
#endif

#define SCRIPT(Type) \
    extern "C" __declspec(dllexport) std::uint64_t ScriptAbi() { return scripting::Abi; } \
    extern "C" __declspec(dllexport) Script* CreateScriptInstance( \
        scripting::Context& scene, scripting::GameObject& self, const scripting::Binding* fields) \
    { scripting::current=scene.frame; return new Type(scene, self, fields); }
