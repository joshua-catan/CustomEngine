#pragma once

#include "engine/Renderer.h"

#include <array>

struct ImDrawList;

enum class TransformTool { Move, Rotate, Scale, Hand };

class TransformGizmo
{
public:
    void SetTool(TransformTool nextTool);
    TransformTool GetTool() const { return tool; }
    bool IsDragging() const { return activeHandle >= 0; }
    void EndDrag() { activeHandle = -1; }

    void UpdateGeometry(const Renderer& renderer, const GameObject& object,
        const glm::vec2& origin, const glm::vec2& size);
    void Draw(ImDrawList& draw, const glm::vec2& mouse, bool hovered) const;
    bool BeginDrag(const Renderer& renderer, const GameObject& object, const glm::vec2& mouse);
    bool ApplyDrag(const Renderer& renderer, GameObject& object, const glm::vec2& mouse);

private:
    static constexpr int ringSegments = 40;
    static constexpr int uniformHandle = 3;

    struct Handle
    {
        glm::vec3 axis{};
        float endDepth = 0.0f;
        std::array<glm::vec2, ringSegments + 1> points{};
        bool visible = false;
    };

    struct Hit
    {
        int handle = -1;
        int segment = 0;
    };

    Hit HitTest(const glm::vec2& mouse) const;
    bool RingDirection(const SceneRay& ray, glm::vec3& direction) const;

    TransformTool tool = TransformTool::Move;
    std::array<Handle, 3> handles;
    glm::vec2 viewportOrigin{};
    glm::vec2 viewportSize{};
    glm::vec2 center{};
    glm::vec3 pivot{};
    float centerDepth = 0.0f;
    float worldSize = 0.0f;
    bool visible = false;

    int activeHandle = -1;
    glm::vec2 startMouse{};
    glm::vec2 startScreenAxis{};
    glm::vec3 startAxis{};
    glm::vec3 localAxis{};
    Vector3 startPosition{};
    Vector3 startRotation{};
    Vector3 startScale{};
    float startWorldSize = 0.0f;
    float startCenterDepth = 0.0f;
    float startEndDepth = 0.0f;
    glm::vec3 previousRingDirection{};
    float angle = 0.0f;
    bool useRingPlane = false;
};
