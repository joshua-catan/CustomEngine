#include "Transform.h"
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <stdexcept>

namespace
{
bool InversePoint(const GameObject* node,Vector3 world,Vector3& local)
{
    const auto matrix=WorldMatrix(node);
    const float det=glm::determinant(glm::mat3(matrix));
    if (!std::isfinite(det) || det==0) return false;
    const auto p=glm::inverse(matrix)*glm::vec4(Vec(world),1);
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) return false;
    local={p.x,p.y,p.z};
    return true;
}
}

Vector3 Transform::GetLocalPosition() const { return node.position; }
Vector3 Transform::GetLocalRotation() const { return node.rotation; }
Vector3 Transform::GetLocalScale() const { return node.scale; }
void Transform::SetLocalPosition(Vector3 v) { node.position=v; }
void Transform::SetLocalRotation(Vector3 v) { node.rotation=v; }
void Transform::SetLocalScale(Vector3 v) { node.scale=v; }
Vector3 Transform::GetPosition() const { return Components(WorldPosition(node)); }
Vector3 Transform::GetRotation() const { return EulerDegrees(WorldRotation(&node)); }
Vector3 Transform::GetWorldScale() const
{
    const auto m=glm::mat3(WorldMatrix(&node));
    return {glm::length(m[0]),glm::length(m[1]),glm::length(m[2])};
}
bool Transform::SetPosition(Vector3 world) { return InversePoint(node.parent,world,node.position); }
void Transform::SetRotation(Vector3 degrees)
{
    node.rotation=EulerDegrees(glm::transpose(WorldRotation(node.parent))*ObjectRotation(degrees));
}
Vector3 Transform::Right() const { return Components(glm::vec3(WorldRotation(&node)[0])); }
Vector3 Transform::Up() const { return Components(glm::vec3(WorldRotation(&node)[1])); }
Vector3 Transform::Forward() const { return Components(-glm::vec3(WorldRotation(&node)[2])); }
void Transform::Translate(Vector3 delta) { node.position+=delta; }
void Transform::Rotate(Vector3 degrees) { node.rotation+=degrees; }
Vector3 Transform::TransformPoint(Vector3 local) const
{
    return Components(glm::vec3(WorldMatrix(&node)*glm::vec4(Vec(local),1)));
}
bool Transform::TryInverseTransformPoint(Vector3 world,Vector3& local) const
{
    return InversePoint(&node,world,local);
}
Vector3 Transform::InverseTransformPoint(Vector3 world) const
{
    Vector3 local;
    if (!TryInverseTransformPoint(world,local)) throw std::domain_error("Non-invertible transform");
    return local;
}
bool Transform::LookAt(Vector3 target)
{
    auto dir=Vec(target-GetPosition());
    if (!(glm::dot(dir,dir)>1e-12f)) return false;
    dir=glm::normalize(dir);
    const auto up=std::abs(dir.y)>.9999f ? glm::vec3(0,0,1) : glm::vec3(0,1,0);
    const auto world=glm::transpose(glm::lookAtRH(glm::vec3(0),dir,up));
    node.rotation=EulerDegrees(glm::transpose(WorldRotation(node.parent))*world);
    return true;
}
bool Transform::RotateAround(Vector3 pivot,Vector3 axis,float degrees)
{
    auto v=Vec(axis);
    if (!(glm::dot(v,v)>1e-12f)) return false;
    const auto turn=glm::rotate(glm::mat4(1),glm::radians(degrees),glm::normalize(v));
    const auto point=pivot+Components(glm::mat3(turn)*Vec(GetPosition()-pivot));
    if (!SetPosition(point)) return false;
    node.rotation=EulerDegrees(glm::transpose(WorldRotation(node.parent))*turn*WorldRotation(&node));
    return true;
}
