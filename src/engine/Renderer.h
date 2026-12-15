#pragma once

#include "Transform.h"

#include <glm/glm.hpp>
#include <vector>
#include <utility>
#include <tuple>

class Scene;

struct SceneRay
{
    glm::vec3 origin;
    glm::vec3 direction;
};

class Renderer
{
public:
    bool Initialize();
    void Shutdown();

    void SetView(float aspect, const Vector3& cameraPosition, float yaw, float pitch);
    void SetCamera(float aspect, const GameObject& camera);
    void SetLights(const Scene& scene, int shadowSize = 384);
    static constexpr int MaxLights = 8;
    bool BeginScene(int width, int height, glm::vec3 background = {.085f,.102f,.130f});
    void DrawGrid();
    void DrawColliders(const std::vector<GameObject*>& objects);
    void DrawObject(const GameObject& object, bool selected);
    void DrawTransparent();

    // Coordinates are normalized to the viewport with the origin at its top left.
    bool Project(const glm::vec3& world, glm::vec2& screen, float& viewDepth) const;
    bool ProjectSegment(glm::vec3 start, glm::vec3 end, glm::vec2& from, glm::vec2& to) const;
    SceneRay Ray(const glm::vec2& screen) const;
    unsigned int GetSceneTexture() const { return colorTexture; }

private:
    struct TransparentItem { const GameObject* object; bool selected; float depth; };
    std::vector<TransparentItem> transparent;
    void DrawSurface(const GameObject& object, bool selected);
    int opacityLocation = -1;
    bool CreateFramebuffer(int width, int height);
    bool CreateShader();

    bool UpdateShadows(const Scene& scene, int size, const std::vector<glm::mat4>& projections);
    void DrawMesh(const GameObject& object, const glm::mat4& model, int location);
    unsigned int shadowProgram = 0;
    unsigned int shadowFramebuffer = 0;
    unsigned int shadowTexture = 0;
    int shadowSize = 0;
    int shadowLayers = 0;
    int shadowMatrixLocation = -1;
    int shadowModelLocation = -1;
    int shadowViewLocation = -1;
    std::vector<glm::mat4> cachedProjections;
    std::vector<glm::mat4> cachedModels;
    using ShadowCaster = std::tuple<int, unsigned int, float, float, Primitive, unsigned int>;
    std::vector<ShadowCaster> cachedObjects;
    int tilingLocation = -1;
    int shadowTilingLocation = -1;

    unsigned int shaderProgram = 0;
    unsigned int VAO = 0;
    unsigned int VBO = 0;
    unsigned int lineVAO = 0, lineVBO = 0;
    unsigned int framebuffer = 0;
    unsigned int colorTexture = 0;
    unsigned int depthBuffer = 0;
    int framebufferWidth = 0;
    int framebufferHeight = 0;
    int modelLocation = -1;
    int viewProjectionLocation = -1;
    int lightsLocation = -1;
    int countLocation = -1;
    int colorLocation = -1;
    int texturedLocation = -1;
    int shadowTexturedLocation = -1;
    int materialLocation = -1;
    int eyeLocation = -1;
    glm::vec3 eyePosition{0};
    glm::mat4 viewProjection{1.0f};
    glm::mat4 inverseViewProjection{1.0f};
};
