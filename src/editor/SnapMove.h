#pragma once

#include "Hierarchy.h"
#include "engine/PrimitiveMeshes.h"
#include "engine/Renderer.h"
#include <algorithm>
#include <limits>

// Cache the moving set and stationary bounds once per placement.
class SnapMove
{
    struct Bounds
    {
        glm::vec3 low{std::numeric_limits<float>::max()};
        glm::vec3 high{std::numeric_limits<float>::lowest()};

        void Include(glm::vec3 point)
        {
            low = glm::min(low, point);
            high = glm::max(high, point);
        }
    };

    struct MovingObject
    {
        GameObject* object;
        glm::vec3 start;
        Vector3 localStart;
    };

    struct Target
    {
        Bounds bounds;
        GameObject* object;
    };

    std::vector<MovingObject> moving;
    std::vector<Target> targets;
    glm::vec3 center{}, halfSize{}, normal{}, grab{}, lastOffset{};
    bool tracking = false;

    static Bounds WorldBounds(const GameObject& object, glm::vec3 position)
    {
        const auto [vertices, mesh] = ObjectMesh(object);
        const glm::mat3 basis(WorldMatrix(&object));
        Bounds bounds;
        for (int i = mesh.first; i < mesh.first + mesh.count; ++i)
            bounds.Include(position + basis * glm::vec3(vertices[i]));
        return bounds;
    }

    glm::vec3 OnDragPlane(const SceneRay& ray) const
    {
        const float distance = glm::dot(center - ray.origin, normal) / glm::dot(ray.direction, normal);
        return ray.origin + ray.direction * distance;
    }

    void Translate(glm::vec3 offset)
    {
        for (const auto& item : moving)
        {
            item.object->position = offset == glm::vec3(0) ? item.localStart :
                Components(LocalPoint(item.object->parent, item.start + offset));
        }
        lastOffset = offset;
    }

public:
    GameObject* snapped = nullptr;
    glm::vec3 contact{};
    bool Active() const { return !moving.empty(); }
    bool Tracking() const { return tracking; }

    bool Begin(const Scene& scene, const Hierarchy& hierarchy, const Renderer& renderer)
    {
        Bounds selection;
        bool hasGeometry = false;
        for (const auto& item : scene.GetObjects())
        {
            if (!item->ActiveInHierarchy()) continue;
            const auto position = WorldPosition(*item);
            const bool moves = hierarchy.Covered(item.get());
            if (moves && item->HasTransform() && !hierarchy.Covered(item->parent))
                moving.push_back({item.get(), position, item->position});
            if (item->primitive == Primitive::Empty)
                continue;
            const Bounds bounds = WorldBounds(*item, position);
            if (moves)
            {
                hasGeometry = true;
                selection.Include(bounds.low);
                selection.Include(bounds.high);
            }
            else
                targets.push_back({bounds, item.get()});
        }
        if (!hasGeometry)
            for (const auto& item : moving)
                selection.Include(item.start);
        center = (selection.low + selection.high) * 0.5f;
        halfSize = (selection.high - selection.low) * 0.5f;
        normal = renderer.Ray({0.5f, 0.5f}).direction;
        glm::vec2 screen;
        float depth;
        if (!renderer.Project(center, screen, depth))
        {
            End(false);
            return false;
        }
        return true;
    }

    void Grab(const SceneRay& ray)
    {
        grab = OnDragPlane(ray);
        tracking = true;
    }

    bool Update(const Renderer& renderer, const SceneRay& ray, glm::vec2 viewport)
    {
        const glm::vec3 freeOffset = OnDragPlane(ray) - grab;
        const glm::vec3 desired = center + freeOffset;
        glm::vec3 offset = freeOffset;
        snapped = nullptr;
        glm::vec2 screen;
        float depth;
        if (!renderer.Project(desired, screen, depth))
            return false;

        // Prefer centered face contact. On large surfaces also allow sliding
        // along the face while keeping the moving bounds flush against it.
        constexpr float radius = 16.0f;
        float best = radius * radius;
        for (const auto& target : targets)
        {
            const glm::vec3 targetCenter = (target.bounds.low + target.bounds.high) * 0.5f;
            const glm::vec3 extent = (target.bounds.high - target.bounds.low) * 0.5f;
            const glm::vec3 reach = extent + halfSize;
            const float tolerance = depth * 0.8f * radius / viewport.y;
            const glm::vec3 gap = glm::max(glm::abs(desired - targetCenter) - reach, glm::vec3(0));
            if (glm::length(gap) > tolerance + glm::length(reach) * 0.6f)
                continue;

            for (int axis = 0; axis < 3; ++axis)
            {
                for (int sign : {-1, 1})
                {
                    glm::vec3 candidate = targetCenter;
                    for (int other = 0; other < 3; ++other)
                    {
                        const float span = std::max(0.0f, extent[other] - halfSize[other]);
                        const float shift = desired[other] - targetCenter[other];
                        if (std::abs(shift) > tolerance)
                            candidate[other] += std::clamp(shift, -span, span);
                    }
                    candidate[axis] = targetCenter[axis] + sign * reach[axis];
                    glm::vec2 projected;
                    float candidateDepth;
                    if (!renderer.Project(candidate, projected, candidateDepth))
                        continue;
                    const glm::vec2 pixels = (projected - screen) * viewport;
                    const float score = glm::dot(pixels, pixels);
                    if (score >= best)
                        continue;
                    best = score;
                    offset = candidate - center;
                    snapped = target.object;
                    contact = candidate;
                    contact[axis] -= sign * halfSize[axis];
                }
            }
        }
        if (offset == lastOffset)
            return false;
        Translate(offset);
        return true;
    }

    void End(bool cancel)
    {
        if (cancel)
            Translate(glm::vec3(0));
        moving.clear();
        targets.clear();
        tracking = false;
        snapped = nullptr;
        lastOffset = {};
    }
};
