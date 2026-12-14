#pragma once

#include "GameObject.h"
#include <glm/glm.hpp>

inline glm::vec3 Vec(Vector3 v) { return {v.x, v.y, v.z}; }
inline Vector3 Components(glm::vec3 v) { return {v.x, v.y, v.z}; }

glm::mat4 ObjectRotation(const Vector3& degrees);
Vector3 EulerDegrees(const glm::mat4& rotation);
glm::mat4 WorldMatrix(const GameObject* object);
glm::mat4 WorldRotation(const GameObject* object);
glm::vec3 WorldPosition(const GameObject& object);
glm::vec3 LocalPoint(const GameObject* parent, glm::vec3 world);
