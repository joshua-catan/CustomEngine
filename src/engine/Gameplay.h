#pragma once
#include "Scene.h"
#include "../../sdk/Frame.h"
class ScriptRuntime;
#include <glm/glm.hpp>
#include <functional>

glm::vec3 BoxHalfSize(const GameObject& object);
glm::vec2 CapsuleSize(const GameObject& object);

struct RaycastHit
{
    GameObject* object;
    GameObject* pickupTarget;
    glm::vec3 point;
    float distance;
};

class Gameplay
{
public:
    explicit Gameplay(Scene& scene, ScriptRuntime* scripts=nullptr);
    ~Gameplay();
    bool HasLook() const;
    // Query an enabled Raycast component against the current play scene.
    std::optional<RaycastHit> Raycast(const GameObject& source) const;
    bool Update(float seconds, glm::vec2 mouse, const std::function<bool(int)>& held, bool movedByScript = false,
                const scripting::Devices* devices=nullptr);
private:
    struct Simulation;
    std::unique_ptr<Simulation> simulation;
};
