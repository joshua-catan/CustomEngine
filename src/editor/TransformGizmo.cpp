#define GLM_ENABLE_EXPERIMENTAL
#include "TransformGizmo.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/euler_angles.hpp>
#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace
{
constexpr float handlePixels = 76.0f;
constexpr float axisHitRadius = 8.0f;
constexpr float ringHitRadius = 6.0f;
constexpr float uniformHalfSize = 6.0f;
constexpr float headLength = 16.0f;
constexpr float headHalfWidth = 6.0f;
constexpr ImU32 axisColors[] = {
    IM_COL32(248, 101, 112, 255), IM_COL32(115, 220, 138, 255), IM_COL32(99, 165, 255, 255)
};
constexpr ImU32 activeColor = IM_COL32(255, 217, 123, 255);
constexpr ImU32 handleOutline = IM_COL32(22, 27, 38, 255);

ImVec2 ToImVec(const glm::vec2& point)
{
    return {point.x, point.y};
}

float SegmentDistanceSquared(const glm::vec2& mouse, const glm::vec2& a, const glm::vec2& b)
{
    const glm::vec2 segment = b - a;
    const float lengthSquared = glm::dot(segment, segment);
    const float along = lengthSquared > 0.0f
        ? std::clamp(glm::dot(mouse - a, segment) / lengthSquared, 0.0f, 1.0f)
        : 0.0f;
    const glm::vec2 delta = mouse - (a + segment * along);
    return glm::dot(delta, delta);
}

float ScaleComponent(float value, float factor)
{
    // A zero-size component can be pulled away from zero. Mirrored axes keep their sign.
    if (value == 0.0f)
        return std::max(0.0f, factor - 1.0f);
    return value * factor;
}
}

void TransformGizmo::SetTool(TransformTool nextTool)
{
    if (tool != nextTool)
        EndDrag();
    tool = nextTool;
}

void TransformGizmo::UpdateGeometry(const Renderer& renderer, const GameObject& object,
    const glm::vec2& origin, const glm::vec2& size)
{
    viewportOrigin = origin;
    viewportSize = size;
    pivot = WorldPosition(object);
    glm::vec2 projected;
    visible = renderer.Project(pivot, projected, centerDepth);
    if (!visible)
        return;

    center = origin + projected * size;
    // Convert the desired on-screen size into world units at the pivot depth.
    worldSize = handlePixels * (2.0f * std::tan(glm::radians(30.0f))) * centerDepth / size.y;
    const glm::mat3 basis = tool == TransformTool::Scale
        ? glm::mat3(WorldRotation(&object))
        : glm::mat3(1.0f);

    static const auto unitCircle = []
    {
        std::array<glm::vec2, ringSegments> points;
        for (int i = 0; i < ringSegments; ++i)
        {
            const float angle = glm::two_pi<float>() * i / ringSegments;
            points[i] = {std::cos(angle), std::sin(angle)};
        }
        return points;
    }();

    for (int axis = 0; axis < 3; ++axis)
    {
        auto& handle = handles[axis];
        handle.axis = basis[axis];
        handle.visible = true;
        if (tool == TransformTool::Rotate)
        {
            const glm::vec3 u = basis[(axis + 1) % 3];
            const glm::vec3 v = basis[(axis + 2) % 3];
            for (int i = 0; i < ringSegments; ++i)
            {
                const glm::vec3 point = pivot + worldSize * (u * unitCircle[i].x + v * unitCircle[i].y);
                float depth;
                if (!renderer.Project(point, projected, depth))
                {
                    handle.visible = false;
                    break;
                }
                handle.points[i] = origin + projected * size;
            }
            if (handle.visible)
                handle.points.back() = handle.points.front();
            continue;
        }

        if (renderer.Project(pivot + handle.axis * worldSize, projected, handle.endDepth))
        {
            handle.points[0] = origin + projected * size;
            handle.visible = glm::length(handle.points[0] - center) >= 15.0f;
        }
        else
            handle.visible = false;
    }
}

TransformGizmo::Hit TransformGizmo::HitTest(const glm::vec2& mouse) const
{
    if (!visible)
        return {};
    const glm::vec2 fromCenter = glm::abs(mouse - center);
    if (tool == TransformTool::Scale && std::max(fromCenter.x, fromCenter.y) <= uniformHalfSize + 2)
        return {uniformHandle, 0};

    Hit hit;
    const float radius = tool == TransformTool::Rotate ? ringHitRadius : axisHitRadius;
    float best = radius * radius;
    for (int axis = 0; axis < 3; ++axis)
    {
        const auto& handle = handles[axis];
        if (!handle.visible)
            continue;

        const int segments = tool == TransformTool::Rotate ? ringSegments : 1;
        for (int i = 0; i < segments; ++i)
        {
            const glm::vec2 endpoint = tool == TransformTool::Rotate
                ? handle.points[i + 1] : handle.points[0];
            const glm::vec2 start = tool == TransformTool::Rotate
                ? handle.points[i] : center + glm::normalize(endpoint - center) * 7.0f;
            const float distance = SegmentDistanceSquared(mouse, start, endpoint);
            if (distance < best)
            {
                best = distance;
                hit = {axis, i};
            }
        }
    }
    return hit;
}

void TransformGizmo::Draw(ImDrawList& draw, const glm::vec2& mouse, bool hovered) const
{
    if (!visible)
        return;
    const int highlight = IsDragging() ? activeHandle : (hovered ? HitTest(mouse).handle : -1);
    for (int pass = 0; pass < 2; ++pass)
    {
        for (int axis = 0; axis < 3; ++axis)
        {
            const auto& handle = handles[axis];
            const bool emphasized = axis == highlight;
            if (!handle.visible || emphasized != (pass == 1))
                continue;

            const ImU32 color = emphasized ? activeColor : axisColors[axis];
            if (tool == TransformTool::Rotate)
            {
                std::array<ImVec2, ringSegments> points;
                for (int i = 0; i < ringSegments; ++i)
                    points[i] = ToImVec(handle.points[i]);
                draw.AddPolyline(points.data(), ringSegments, handleOutline, 5.0f, ImDrawFlags_Closed);
                draw.AddPolyline(points.data(), ringSegments, color, emphasized ? 3.5f : 2.5f, ImDrawFlags_Closed);
                continue;
            }

            const glm::vec2 endpoint = handle.points[0];
            const glm::vec2 direction = glm::normalize(endpoint - center);
            const glm::vec2 start = center + direction * 7.0f;
            draw.AddLine(ToImVec(start), ToImVec(endpoint), handleOutline, 6.0f);
            draw.AddLine(ToImVec(start), ToImVec(endpoint), color, 3.0f);

            if (tool == TransformTool::Move)
            {
                const glm::vec2 headBase = endpoint - direction * headLength;
                const glm::vec2 side = glm::vec2(-direction.y, direction.x) * headHalfWidth;
                draw.AddTriangleFilled(ToImVec(endpoint), ToImVec(headBase + side), ToImVec(headBase - side), color);
            }
            else
            {
                draw.AddRectFilled(ToImVec(endpoint - glm::vec2(6)), ToImVec(endpoint + glm::vec2(6)),
                    handleOutline, 2.0f);
                draw.AddRectFilled(ToImVec(endpoint - glm::vec2(4)), ToImVec(endpoint + glm::vec2(4)),
                    color, 1.5f);
            }
        }
    }

    if (tool == TransformTool::Scale)
    {
        draw.AddRectFilled(ToImVec(center - glm::vec2(uniformHalfSize + 1)),
            ToImVec(center + glm::vec2(uniformHalfSize + 1)), handleOutline, 2.0f);
        draw.AddRectFilled(ToImVec(center - glm::vec2(uniformHalfSize)),
            ToImVec(center + glm::vec2(uniformHalfSize)),
            highlight == uniformHandle ? activeColor : IM_COL32(221, 229, 243, 255), 2.0f);
    }
}

bool TransformGizmo::RingDirection(const SceneRay& ray, glm::vec3& direction) const
{
    const float facing = glm::dot(ray.direction, startAxis);
    if (std::abs(facing) < 0.001f)
        return false;
    const glm::vec3 origin(startPosition.x, startPosition.y, startPosition.z);
    const float distance = glm::dot(origin - ray.origin, startAxis) / facing;
    const glm::vec3 radial = ray.origin + ray.direction * distance - origin;
    if (distance <= 0.0f || glm::length(radial) < startWorldSize * 0.08f)
        return false;
    direction = glm::normalize(radial);
    return true;
}

bool TransformGizmo::BeginDrag(const Renderer& renderer, const GameObject& object, const glm::vec2& mouse)
{
    const Hit hit = HitTest(mouse);
    if (hit.handle < 0)
        return false;

    activeHandle = hit.handle;
    startMouse = mouse;
    startPosition = object.position;
    startRotation = object.rotation;
    startScale = object.scale;
    startWorldSize = worldSize;
    startCenterDepth = centerDepth;
    angle = 0.0f;
    if (activeHandle == uniformHandle)
        return true;

    const Handle& handle = handles[activeHandle];
    startAxis = handle.axis;
    // Handles operate in world space, but the stored values belong to the parent.
    if (tool == TransformTool::Move)
    {
        const glm::mat3 parent(WorldMatrix(object.parent));
        localAxis = glm::determinant(parent) == 0 ? glm::vec3(0) : glm::inverse(parent) * startAxis;
    }
    else if (tool == TransformTool::Rotate)
        localAxis = glm::transpose(glm::mat3(WorldRotation(object.parent))) * startAxis;
    startEndDepth = handle.endDepth;
    if (tool == TransformTool::Rotate)
    {
        const SceneRay ray = renderer.Ray((mouse - viewportOrigin) / viewportSize);
        useRingPlane = std::abs(glm::dot(ray.direction, startAxis)) > 0.20f &&
            RingDirection(ray, previousRingDirection);
        // Near edge-on, use the tangent of the grabbed ring segment.
        const glm::vec2 tangent = handle.points[hit.segment + 1] - handle.points[hit.segment];
        const float length = glm::length(tangent);
        startScreenAxis = length > 0.0001f ? tangent / length : glm::vec2(1.0f, 0.0f);
    }
    else
        startScreenAxis = handle.points[0] - center;
    return true;
}

bool TransformGizmo::ApplyDrag(const Renderer& renderer, GameObject& object, const glm::vec2& mouse)
{
    const glm::vec2 delta = mouse - startMouse;
    if (tool == TransformTool::Rotate)
    {
        float nextAngle;
        if (useRingPlane)
        {
            glm::vec3 radial;
            if (!RingDirection(renderer.Ray((mouse - viewportOrigin) / viewportSize), radial))
                return false;
            nextAngle = angle + std::atan2(glm::dot(startAxis, glm::cross(previousRingDirection, radial)),
                glm::dot(previousRingDirection, radial));
            previousRingDirection = radial;
        }
        else
            nextAngle = glm::dot(delta, startScreenAxis) / handlePixels;

        if (angle == nextAngle)
            return false;
        angle = nextAngle;
        if (angle == 0.0f)
        {
            object.rotation = startRotation;
            return true;
        }

        object.rotation = EulerDegrees(glm::rotate(glm::mat4(1), angle, localAxis) * ObjectRotation(startRotation));
        return true;
    }

    if (tool == TransformTool::Move)
    {
        const float ratio = glm::dot(delta, startScreenAxis) / glm::dot(startScreenAxis, startScreenAxis);
        // Invert the perspective projection along this axis using the two endpoint depths.
        const float weight = startEndDepth - ratio * (startEndDepth - startCenterDepth);
        const float distance = ratio * startCenterDepth * startWorldSize /
            std::max(weight, startEndDepth * 0.15f);
        const glm::vec3 position = Vec(startPosition) + localAxis * distance;
        if (object.position.x == position.x && object.position.y == position.y && object.position.z == position.z)
            return false;
        object.position = {position.x, position.y, position.z};
        return true;
    }

    const float ratio = activeHandle == uniformHandle
        ? (delta.x - delta.y) / (handlePixels * std::sqrt(2.0f))
        : glm::dot(delta, startScreenAxis) / glm::dot(startScreenAxis, startScreenAxis);
    const float factor = std::max(0.01f, 1.0f + ratio);
    Vector3 scale = startScale;
    if (activeHandle == uniformHandle || activeHandle == 0)
        scale.x = ScaleComponent(startScale.x, factor);
    if (activeHandle == uniformHandle || activeHandle == 1)
        scale.y = ScaleComponent(startScale.y, factor);
    if (activeHandle == uniformHandle || activeHandle == 2)
        scale.z = ScaleComponent(startScale.z, factor);
    if (object.scale.x == scale.x && object.scale.y == scale.y && object.scale.z == scale.z)
        return false;
    object.scale = scale;
    return true;
}
