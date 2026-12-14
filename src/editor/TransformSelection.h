#pragma once

#include "Hierarchy.h"
#include "engine/Transform.h"

// Propagate the active edit to other selected roots. Descendants inherit it automatically.
class TransformSelection
{
    struct State
    {
        GameObject* object;
        glm::vec3 position;
        Vector3 rotation;
        glm::vec3 scale;
    };

    std::vector<State> others;
    Vector3 position{}, angles{}, size{};
    glm::mat4 parentMatrix{1}, parentRotation{1};
    bool inherited = false;

public:
    void Capture(const Hierarchy& hierarchy, Vector3 start, Vector3 rotation, Vector3 scale)
    {
        others.clear();
        if (hierarchy.selected.size() < 2)
            return;
        position = start;
        angles = rotation;
        size = scale;
        auto* parent = hierarchy.active->parent;
        parentMatrix = WorldMatrix(parent);
        parentRotation = WorldRotation(parent);
        inherited = hierarchy.Covered(parent);
        for (auto* root : hierarchy.Roots())
            if (root != hierarchy.active && root->HasTransform())
                others.push_back({root, WorldPosition(*root), root->rotation, Vec(root->scale)});
    }

    void Apply(GameObject& active) const
    {
        if (others.empty())
            return;
        const glm::vec3 pivot(parentMatrix * glm::vec4(Vec(position), 1));
        const glm::vec3 origin(parentMatrix * glm::vec4(Vec(active.position), 1));
        const glm::mat3 basis(parentRotation * ObjectRotation(angles));
        const glm::mat3 delta = glm::mat3(parentRotation * ObjectRotation(active.rotation)) * glm::transpose(basis);
        const bool rotate = Vec(active.rotation) != Vec(angles);
        const auto initial = Vec(size);
        glm::vec3 factor(1);
        for (int i = 0; i < 3; ++i)
            if (initial[i] != 0)
                factor[i] = Vec(active.scale)[i] / initial[i];

        if (inherited)
        {
            active.position = position;
            active.rotation = angles;
            active.scale = size;
        }
        for (const State& start : others)
        {
            auto& target = *start.object;
            glm::vec3 offset = start.position - pivot;
            if (factor != glm::vec3(1))
                offset = basis * (factor * (glm::transpose(basis) * offset));
            target.position = Components(LocalPoint(target.parent, origin + (rotate ? delta * offset : offset)));
            target.scale = Components(start.scale * factor);
            target.rotation = start.rotation;
            if (rotate)
            {
                const auto parent = WorldRotation(target.parent);
                target.rotation = EulerDegrees(glm::transpose(parent) * glm::mat4(delta) *
                    parent * ObjectRotation(start.rotation));
            }
        }
    }
};
