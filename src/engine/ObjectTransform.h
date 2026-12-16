#pragma once
#include "../../sdk/Vector3.h"
class GameObject;

// Non-owning view over the same local TRS used by rendering, physics and the Inspector.
class Transform
{
    GameObject& node;
    friend class GameObject;
    explicit Transform(GameObject& object) : node(object) {}
public:
    Transform(const Transform&)=delete;
    Vector3 GetLocalPosition() const;
    Vector3 GetLocalRotation() const;
    Vector3 GetLocalScale() const;
    void SetLocalPosition(Vector3 value);
    void SetLocalRotation(Vector3 value);
    void SetLocalScale(Vector3 value);
    Vector3 GetPosition() const;
    Vector3 GetRotation() const;
    Vector3 GetWorldScale() const;
    bool SetPosition(Vector3 world);
    void SetRotation(Vector3 degrees);
    Vector3 Forward() const;
    Vector3 Right() const;
    Vector3 Up() const;
    void Translate(Vector3 delta);
    void Rotate(Vector3 degrees);
    bool LookAt(Vector3 target);
    bool RotateAround(Vector3 pivot,Vector3 axis,float degrees);
    Vector3 TransformPoint(Vector3 local) const;
    bool TryInverseTransformPoint(Vector3 world,Vector3& local) const;
    Vector3 InverseTransformPoint(Vector3 world) const;
};
