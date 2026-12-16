#pragma once
#include "Vector3.h"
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
    void Translate(Vector3 offset) { position += offset; }
    void Rotate(Vector3 degrees) { rotation += degrees; }
};

struct GameObject
{
    const int id;
    const char* const name;
    Transform transform;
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

struct Animation;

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
    GameObject* objects;
    std::size_t count;
    const void* input;
    bool (*held)(const void*, int);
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

class Script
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
    virtual void Start() {}
    virtual void Update() {}

    GameObject* Find(const char* name) const
    {
        for (std::size_t i = 0; i < context.count; ++i)
            if (std::strcmp(context.objects[i].name, name) == 0)
                return &context.objects[i];
        return nullptr;
    }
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
        return context.input && context.held(context.input, key);
    }
};

namespace scripting
{
using Factory = Script* (*)(Context&, GameObject&, const Binding*);
}

#define SCRIPT(Type) \
    extern "C" __declspec(dllexport) Script* CreateScriptInstance( \
        scripting::Context& scene, scripting::GameObject& self, const scripting::Binding* fields) \
    { return new Type(scene, self, fields); }
