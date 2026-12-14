#include "PrimitiveMeshes.h"

#include <glm/gtc/constants.hpp>
#include <algorithm>
#include <cmath>

void ProjectTriangleUV(const glm::vec4* triangle, glm::vec3 bounds, glm::vec2* uv)
{
    const auto normal = glm::cross(glm::vec3(triangle[1] - triangle[0]), glm::vec3(triangle[2] - triangle[0]));
    const auto n = glm::abs(normal);
    const auto extent = glm::max(bounds, glm::vec3(0.000001f));
    for (int i = 0; i < 3; ++i)
    {
        const auto p = glm::vec3(triangle[i]) / extent;
        glm::vec2 plane;
        if (n.y >= n.x && n.y >= n.z)
            plane = {p.x, normal.y > 0 ? -p.z : p.z};
        else if (n.x >= n.z)
            plane = {normal.x > 0 ? -p.z : p.z, p.y};
        else
            plane = {normal.z > 0 ? p.x : -p.x, p.y};
        uv[i] = plane * .5f + .5f;
    }
}

namespace
{
using Vertex = glm::vec4;

void AddQuad(std::vector<Vertex>& vertices, Vertex a, Vertex b, Vertex c, Vertex d)
{
    vertices.insert(vertices.end(), {a, b, c, c, d, a});
}

void AddCube(std::vector<Vertex>& vertices)
{
    constexpr float shades[] = {0.74f, 0.80f, 0.59f, 1.0f, 0.71f, 0.88f};
    const glm::mat3 axes(1.0f);
    for (int face = 0; face < 6; ++face)
    {
        const int axis = face / 2;
        const float side = face % 2 == 0 ? -0.5f : 0.5f;
        const Vertex center(axes[axis] * side, shades[face]);
        const Vertex u(axes[(axis + 1) % 3] * side, 0);
        const Vertex v(axes[(axis + 2) % 3] * 0.5f, 0);
        AddQuad(vertices, center - u - v, center + u - v, center + u + v, center - u + v);
    }
}

// Revolve a profile in the radius/height plane around Y.
struct Ring
{
    float radius;
    float height;
    float normalRadius;
    float normalY;
};

void AddRoundShape(std::vector<Vertex>& vertices, std::vector<glm::vec2>& uv, Primitive primitive)
{
    constexpr int slices = 20;
    constexpr int hemisphereSteps = 5;
    std::vector<Ring> rings;
    if (primitive == Primitive::Cylinder || primitive == Primitive::Cone)
    {
        rings = {{0, -0.5f, 0, -1}, {0.5f, -0.5f, 0, -1}};
        if (primitive == Primitive::Cylinder)
            rings.insert(rings.end(), {{0.5f, -0.5f, 1, 0}, {0.5f, 0.5f, 1, 0},
                {0.5f, 0.5f, 0, 1}, {0, 0.5f, 0, 1}});
        else
            rings.insert(rings.end(), {{0.5f, -0.5f, 0.8944f, 0.4472f}, {0, 0.5f, 0.8944f, 0.4472f}});
    }
    else
    {
        const float offset = primitive == Primitive::Capsule ? 0.5f : 0.0f;
        for (int step = -hemisphereSteps; step <= hemisphereSteps; ++step)
        {
            const float angle = glm::half_pi<float>() * step / hemisphereSteps;
            const float radial = std::abs(step) == hemisphereSteps ? 0.0f : std::cos(angle);
            const float vertical = std::sin(angle);
            rings.push_back({0.5f * radial, 0.5f * vertical + (step <= 0 ? -offset : offset), radial, vertical});
            if (step == 0 && offset > 0)
                rings.push_back({0.5f, offset, 1, 0});
        }
    }

    const auto vertex = [](const Ring& ring, int slice)
    {
        const float angle = glm::two_pi<float>() * (slice % slices) / slices;
        const float x = std::cos(angle);
        const float z = std::sin(angle);
        const float light = ring.normalRadius * (0.3f * x + 0.45f * z) + 0.75f * ring.normalY;
        return Vertex(ring.radius * x, ring.height, ring.radius * z, 0.74f + 0.28f * light);
    };
    for (size_t i = 1; i < rings.size(); ++i)
    {
        const Ring& lower = rings[i - 1];
        const Ring& upper = rings[i];
        if (lower.radius == upper.radius && lower.height == upper.height)
            continue;
        for (int slice = 0; slice < slices; ++slice)
        {
            const Vertex a = vertex(lower, slice);
            const Vertex b = vertex(upper, slice);
            const Vertex c = vertex(upper, slice + 1);
            const Vertex d = vertex(lower, slice + 1);
            // Use separate UVs on either side of the wrap seam and at the poles.
            const float u = 1.f - float(slice) / slices, next = 1.f - float(slice+1) / slices;
            const auto coord = [&](const Vertex& v, float longitude) -> glm::vec2 {
                if (lower.height == upper.height)
                    return {v.x + .5f, .5f - v.z * (v.y > 0 ? 1 : -1)};
                const float height = primitive == Primitive::Capsule ? 2.f : 1.f;
                return {longitude, .5f + v.y / height};
            };
            const auto ta = coord(a, lower.radius == 0 ? (u+next)*.5f : u);
            const auto tc = coord(c, upper.radius == 0 ? (u+next)*.5f : next);
            if (upper.radius > 0)
            {
                vertices.insert(vertices.end(), {a, b, c});
                uv.insert(uv.end(), {ta, coord(b,u), tc});
            }
            if (lower.radius > 0)
            {
                vertices.insert(vertices.end(), {c, d, a});
                uv.insert(uv.end(), {tc, coord(d,next), ta});
            }
        }
    }
}

PrimitiveMeshes BuildMeshes()
{
    PrimitiveMeshes meshes;
    auto& vertices = meshes.vertices;
    for (size_t index = 0; index < meshes.ranges.size(); ++index)
    {
        const auto primitive = static_cast<Primitive>(index);
        const int first = static_cast<int>(vertices.size());
        if (primitive == Primitive::Cube)
            AddCube(vertices);
        else if (primitive == Primitive::Plane)
            AddQuad(vertices, {-1, 0, -1, 1}, {-1, 0, 1, 1}, {1, 0, 1, 1}, {1, 0, -1, 1});
        else
            AddRoundShape(vertices, meshes.texcoords, primitive);

        glm::vec3 bounds(0);
        for (size_t i = first; i < vertices.size(); ++i)
            bounds = glm::max(bounds, glm::abs(glm::vec3(vertices[i])));
        if (primitive == Primitive::Cube || primitive == Primitive::Plane)
        {
            meshes.texcoords.resize(vertices.size());
            for (size_t i = first; i < vertices.size(); i += 3)
                ProjectTriangleUV(vertices.data()+i, bounds, meshes.texcoords.data()+i);
        }
        meshes.ranges[index] = {first, static_cast<int>(vertices.size()) - first, bounds};
    }
    return meshes;
}
}

const PrimitiveMeshes& GetPrimitiveMeshes()
{
    static const PrimitiveMeshes meshes = BuildMeshes();
    return meshes;
}

bool PrimitiveMeshes::Intersect(Primitive primitive, const glm::vec3& origin,
    const glm::vec3& direction, const glm::vec3& scale, float& closest) const
{
    if (primitive >= Primitive::Count)
        return false;
    return MeshView{vertices, Range(primitive)}.Intersect(origin, direction, scale, closest);
}

bool MeshView::Intersect(const glm::vec3& origin, const glm::vec3& direction,
    const glm::vec3& scale, float& closest) const
{
    const glm::vec3 bounds = mesh.bounds * glm::abs(scale);
    float entry = 0.0f;
    float exit = closest;
    for (int axis = 0; axis < 3; ++axis)
    {
        if (std::abs(direction[axis]) < 0.000001f)
        {
            if (std::abs(origin[axis]) > bounds[axis])
                return false;
            continue;
        }
        const float first = (-bounds[axis] - origin[axis]) / direction[axis];
        const float second = (bounds[axis] - origin[axis]) / direction[axis];
        entry = std::max(entry, std::min(first, second));
        exit = std::min(exit, std::max(first, second));
        if (entry > exit)
            return false;
    }

    // Test only triangles inside candidate bounds. Both sides of a plane are selectable.
    bool hit = false;
    for (int i = mesh.first; i < mesh.first + mesh.count; i += 3)
    {
        const glm::vec3 a = glm::vec3(vertices[i]) * scale;
        const glm::vec3 ab = glm::vec3(vertices[i + 1]) * scale - a;
        const glm::vec3 ac = glm::vec3(vertices[i + 2]) * scale - a;
        const glm::vec3 p = glm::cross(direction, ac);
        const float determinant = glm::dot(ab, p);
        if (determinant == 0.0f)
            continue;
        const glm::vec3 offset = origin - a;
        const float u = glm::dot(offset, p) / determinant;
        if (u < -0.00001f || u > 1.00001f)
            continue;
        const glm::vec3 q = glm::cross(offset, ab);
        const float v = glm::dot(direction, q) / determinant;
        if (v < -0.00001f || u + v > 1.00001f)
            continue;
        const float distance = glm::dot(ac, q) / determinant;
        if (distance >= 0 && distance < closest)
        {
            closest = distance;
            hit = true;
        }
    }
    return hit;
}
