#pragma once
#include "Scene.h"
#include <glm/glm.hpp>
#include <functional>

glm::vec3 BoxHalfSize(const GameObject& object);
glm::vec2 CapsuleSize(const GameObject& object);

class Gameplay
{
public:
    explicit Gameplay(Scene& scene);
    ~Gameplay();
    bool HasLook() const;
    bool Update(float seconds, glm::vec2 mouse, const std::function<bool(int)>& held);
private:
    struct Simulation;
    std::unique_ptr<Simulation> simulation;
};
