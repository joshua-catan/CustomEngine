#pragma once

#include "GameObject.h"
#include <glm/glm.hpp>
#include <vector>

struct MeshRange
{
    int first;
    int count;
    glm::vec3 bounds;
};

struct MeshView
{
    const std::vector<glm::vec4>& vertices;
    MeshRange mesh;
    bool Intersect(const glm::vec3& origin, const glm::vec3& direction,
        const glm::vec3& scale, float& closest) const;
};

MeshView ObjectMesh(const GameObject& object);

// Generate a planar UV for each triangle corner, using the most face-on axis.
void ProjectTriangleUV(const glm::vec4* triangle, glm::vec3 bounds, glm::vec2* uv);

struct PrimitiveMeshes
{
    // XYZ position and a baked lighting factor, shared by every instance.
    std::vector<glm::vec4> vertices;
    std::vector<glm::vec2> texcoords;
    std::array<MeshRange, primitiveNames.size()> ranges{};

    const MeshRange& Range(Primitive primitive) const
    {
        return ranges[static_cast<size_t>(primitive)];
    }

    bool Intersect(Primitive primitive, const glm::vec3& origin, const glm::vec3& direction,
        const glm::vec3& scale, float& closest) const;
};

const PrimitiveMeshes& GetPrimitiveMeshes();
