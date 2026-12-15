#include "Scene.h"
#include "PrimitiveMeshes.h"
#include "Renderer.h"
#include "Gameplay.h"
#include "Model.h"
#include "ImageTexture.h"

#include <GL/glew.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>

static constexpr int gridRadius = 10;
static constexpr int gridVertexCount = (2 * gridRadius + 1) * 4;

static const char* vertexShaderSource = R"(
#version 130
in vec4 aPosition;
in vec2 aUV;
out vec2 uv;
out float vShade;
out vec3 world;

uniform vec2 tiling;
uniform mat4 uModel;
uniform mat4 uViewProjection;

void main()
{
    world = (uModel * vec4(aPosition.xyz, 1.0)).xyz;
    gl_Position = uViewProjection * vec4(world, 1.0);
    vShade = aPosition.w;
    // WIC supplies rows from the top, while the mesh V axis starts at the bottom.
    uv = vec2(aUV.x, 1.0 - aUV.y) * tiling;
}
)";

static const char* fragmentShaderSource = R"(
#version 130
in vec2 uv;
uniform sampler2D baseMap;
uniform bool textured;
uniform vec3 uColor;
uniform float opacity;
uniform vec3 eyePosition;
// A negative smoothness selects the original baked/default shading.
uniform vec3 surface; // smoothness, metallic, receive shadows
in float vShade;
in vec3 world;
uniform int lightCount;
// Five vectors per light: position/type, radiance/range, forward/cone and two half-axes.
uniform vec4 lights[40];
uniform sampler2DArrayShadow shadowMap;
uniform mat4 shadowMatrix[48];
out vec4 FragColor;

float visibility(int j)
{
    int layer = int(lights[j + 3].w);
    if (layer < 0)
        return 1.0;
    if (lights[j + 4].w > 0.5)
    {
        // Point lights and the center of area lights use six 90-degree views.
        vec3 d = world - lights[j].xyz;
        vec3 a = abs(d);
        if (a.x >= max(a.y, a.z))
            layer += d.x > 0.0 ? 0 : 1;
        else if (a.y >= a.z)
            layer += d.y > 0.0 ? 2 : 3;
        else
            layer += d.z > 0.0 ? 4 : 5;
    }
    vec4 clip = shadowMatrix[layer] * vec4(world, 1.0);
    if (clip.w <= 0.0 || any(greaterThan(abs(clip.xyz), vec3(clip.w))))
        return 1.0;
    vec3 uv = clip.xyz / clip.w * 0.5 + 0.5;
    return texture(shadowMap, vec4(uv.xy, float(layer), uv.z));
}

void main()
{
    bool material = surface.x >= 0.0;
    if (!material && lightCount == 0)
    {
        FragColor = vec4(uColor * vShade, opacity);
        return;
    }
    vec3 normal = normalize(cross(dFdx(world), dFdy(world)));
    vec3 color = uColor * 0.22;
    vec3 albedo = uColor;
    if (textured)
    {
        vec4 sampleColor = texture(baseMap, uv);
        if (sampleColor.a < 0.5) discard;
        albedo *= sampleColor.rgb;
    }
    vec3 diffuse = albedo;
    vec3 view = vec3(0.0);
    vec3 specular = vec3(0.0);
    float exponent = 1.0;
    if (material)
    {
        view = normalize(eyePosition - world);
        float gloss = surface.x * surface.x;
        exponent = 4.0 + 188.0 * gloss;
        diffuse *= 1.0 - surface.y;
        specular = mix(vec3(0.04), albedo, surface.y);
        // Approximate sky and ground reflections without a cubemap.
        float sky = reflect(-view, normal).y * 0.5 + 0.5;
        float environment = mix(0.36, 0.12 + sky * 0.72, surface.x);
        color = diffuse * 0.22 + specular * environment;
        if (lightCount == 0)
        {
            // Studio light keeps the material editable before any lights are added.
            vec3 key = normalize(vec3(0.4, 0.8, 0.6));
            float shine = max(dot(normal, normalize(view + key)), 0.0);
            color += diffuse * vShade * 0.72 + specular * pow(shine, exponent) * (0.5 + gloss);
        }
    }
    for (int i = 0; i < lightCount; ++i)
    {
        int j = i * 5;
        vec4 source = lights[j];
        vec4 power = lights[j + 1];
        vec4 axis = lights[j + 2];
        vec3 direction = -axis.xyz;
        float weight = 1.0;
        if (source.w > 0.5)
        {
            vec3 delta = source.xyz - world;
            if (source.w > 2.5)
            {
                // Approximate a rectangular emitter with its closest point.
                vec3 u = lights[j + 3].xyz;
                vec3 v = lights[j + 4].xyz;
                delta -= u * clamp(dot(delta,u) / dot(u,u), -1.0, 1.0);
                delta -= v * clamp(dot(delta,v) / dot(v,v), -1.0, 1.0);
            }
            float distance = max(length(delta), 0.0001);
            direction = delta / distance;
            weight = pow(max(1.0 - distance / power.w, 0.0), 2.0);
            float facing = dot(-direction, axis.xyz);
            if (source.w > 2.5)
                weight *= max(facing, 0.0);
            else if (source.w > 1.5)
                weight *= smoothstep(axis.w, mix(axis.w, 1.0, 0.25), facing);
        }
        weight *= max(dot(normal, direction), 0.0);
        if (weight > 0.0)
        {
            if (surface.z > 0.5)
                weight *= visibility(j);
            vec3 response = diffuse;
            if (material)
            {
                float shine = max(dot(normal, normalize(view + direction)), 0.0);
                response += specular * pow(shine, exponent) * (0.5 + surface.x * 2.0);
            }
            color += power.rgb * weight * response;
        }
    }
    FragColor = vec4(color, opacity);
}
)";

static const char* shadowFragmentSource = R"(
#version 130
in vec2 uv;
uniform sampler2D baseMap;
uniform bool textured;
void main()
{
    if (textured && texture(baseMap, uv).a < 0.5) discard;
}
)";

static bool LinkShader(unsigned int& shaderProgram, const char* fragmentShaderSource)
{
    unsigned int vertexShader = glCreateShader(GL_VERTEX_SHADER);
    glShaderSource(vertexShader, 1, &vertexShaderSource, nullptr);
    glCompileShader(vertexShader);

    int success = 0;

    glGetShaderiv(vertexShader, GL_COMPILE_STATUS, &success);

    if (!success)
    {
        char info[1024] = {};
        glGetShaderInfoLog(vertexShader, sizeof(info), nullptr, info);
        std::cerr << "Vertex shader error:\n" << info << '\n';
        glDeleteShader(vertexShader);
        return false;
    }

    unsigned int fragmentShader = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(fragmentShader, 1, &fragmentShaderSource, nullptr);
    glCompileShader(fragmentShader);

    glGetShaderiv(fragmentShader, GL_COMPILE_STATUS, &success);

    if (!success)
    {
        char info[1024] = {};
        glGetShaderInfoLog(fragmentShader, sizeof(info), nullptr, info);
        std::cerr << "Fragment shader error:\n" << info << '\n';
        glDeleteShader(vertexShader);
        glDeleteShader(fragmentShader);
        return false;
    }

    shaderProgram = glCreateProgram();

    glAttachShader(shaderProgram, vertexShader);
    glAttachShader(shaderProgram, fragmentShader);
    glBindAttribLocation(shaderProgram, 0, "aPosition");
    glBindAttribLocation(shaderProgram, 1, "aUV");
    glBindFragDataLocation(shaderProgram, 0, "FragColor");
    glLinkProgram(shaderProgram);

    glGetProgramiv(shaderProgram, GL_LINK_STATUS, &success);

    glDeleteShader(vertexShader);
    glDeleteShader(fragmentShader);

    if (!success)
    {
        char info[1024] = {};
        glGetProgramInfoLog(shaderProgram, sizeof(info), nullptr, info);
        std::cerr << "Shader link error:\n" << info << '\n';
        glDeleteProgram(shaderProgram);
        shaderProgram = 0;
        return false;
    }

    return true;
}

bool Renderer::CreateShader()
{
    if (!LinkShader(shaderProgram, fragmentShaderSource) ||
        !LinkShader(shadowProgram, shadowFragmentSource))
        return false;
    glUseProgram(shaderProgram);
    glUniform1i(glGetUniformLocation(shaderProgram, "shadowMap"), 1);
    glUniform1i(glGetUniformLocation(shaderProgram, "baseMap"), 2);
    tilingLocation = glGetUniformLocation(shaderProgram, "tiling");
    texturedLocation = glGetUniformLocation(shaderProgram, "textured");
    glUseProgram(shadowProgram);
    glUniform1i(glGetUniformLocation(shadowProgram, "baseMap"), 2);
    shadowTilingLocation = glGetUniformLocation(shadowProgram, "tiling");
    shadowTexturedLocation = glGetUniformLocation(shadowProgram, "textured");
    glUseProgram(0);
    shadowMatrixLocation = glGetUniformLocation(shaderProgram, "shadowMatrix[0]");
    shadowModelLocation = glGetUniformLocation(shadowProgram, "uModel");
    shadowViewLocation = glGetUniformLocation(shadowProgram, "uViewProjection");
    modelLocation = glGetUniformLocation(shaderProgram, "uModel");
    viewProjectionLocation = glGetUniformLocation(shaderProgram, "uViewProjection");
    lightsLocation = glGetUniformLocation(shaderProgram, "lights[0]");
    countLocation = glGetUniformLocation(shaderProgram, "lightCount");
    opacityLocation = glGetUniformLocation(shaderProgram, "opacity");
    colorLocation = glGetUniformLocation(shaderProgram, "uColor");
    materialLocation = glGetUniformLocation(shaderProgram, "surface");
    eyeLocation = glGetUniformLocation(shaderProgram, "eyePosition");

    return true;
}

bool Renderer::CreateFramebuffer(int width, int height)
{
    if (framebufferWidth == width && framebufferHeight == height)
        return true;

    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glBindTexture(GL_TEXTURE_2D, colorTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0,
        GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glBindRenderbuffer(GL_RENDERBUFFER, depthBuffer);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, width, height);

    bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (!complete)
    {
        framebufferWidth = framebufferHeight = 0;
        std::cerr << "Scene framebuffer is incomplete.\n";
        return false;
    }
    framebufferWidth = width;
    framebufferHeight = height;
    return true;
}

bool Renderer::Initialize()
{
    if (!CreateShader())
        return false;

    const auto& vertices = GetPrimitiveMeshes().vertices;
    const auto meshBytes = vertices.size() * sizeof(glm::vec4);
    std::array<glm::vec4, gridVertexCount> grid;
    int vertex = 0;
    for (int line = -gridRadius; line <= gridRadius; ++line)
    {
        const float y = -0.501f;
        grid[vertex++] = {line, y, -gridRadius, 1};
        grid[vertex++] = {line, y, gridRadius, 1};
        grid[vertex++] = {-gridRadius, y, line, 1};
        grid[vertex++] = {gridRadius, y, line, 1};
    }

    glGenVertexArrays(1, &VAO);
    glGenBuffers(1, &VBO);
    glBindVertexArray(VAO);
    glBindBuffer(GL_ARRAY_BUFFER, VBO);
    // The grid shares this VAO, so reserve valid UV entries for its vertices too.
    const auto uvOffset = meshBytes + sizeof(grid);
    const auto& uv = GetPrimitiveMeshes().texcoords;
    glBufferData(GL_ARRAY_BUFFER, uvOffset + (uv.size()+grid.size()) * sizeof(glm::vec2), nullptr, GL_STATIC_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, uvOffset, uv.size() * sizeof(glm::vec2), uv.data());
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(glm::vec2), reinterpret_cast<void*>(uvOffset));
    glEnableVertexAttribArray(1);
    glBufferSubData(GL_ARRAY_BUFFER, 0, meshBytes, vertices.data());
    glBufferSubData(GL_ARRAY_BUFFER, meshBytes, sizeof(grid), grid.data());
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(glm::vec4), nullptr);
    glEnableVertexAttribArray(0);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    glGenFramebuffers(1, &shadowFramebuffer);
    glGenFramebuffers(1, &framebuffer);
    glGenTextures(1, &colorTexture);
    glGenRenderbuffers(1, &depthBuffer);
    glBindTexture(GL_TEXTURE_2D, colorTexture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorTexture, 0);
    glBindRenderbuffer(GL_RENDERBUFFER, depthBuffer);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depthBuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return true;
}

void Renderer::SetView(float aspect, const Vector3& cameraPosition, float yaw, float pitch)
{
    const glm::vec3 position(cameraPosition.x, cameraPosition.y, cameraPosition.z);
    eyePosition = position;
    yaw = glm::radians(yaw);
    pitch = glm::radians(pitch);
    const glm::vec3 front(
        std::cos(yaw) * std::cos(pitch),
        std::sin(pitch),
        std::sin(yaw) * std::cos(pitch)
    );
    const glm::mat4 view = glm::lookAt(position, position + front, glm::vec3(0, 1, 0));
    viewProjection = glm::perspective(glm::radians(60.0f), aspect, 0.05f, 1000.0f) * view;
    inverseViewProjection = glm::inverse(viewProjection);
}

void Renderer::SetCamera(float aspect, const GameObject& camera)
{
    auto transform = WorldRotation(&camera);
    eyePosition = WorldPosition(camera);
    transform[3] = glm::vec4(eyePosition, 1);
    viewProjection = glm::perspective(glm::radians(camera.fieldOfView), aspect, 0.05f, camera.viewDistance) *
        glm::inverse(transform);
    inverseViewProjection = glm::inverse(viewProjection);
}

static glm::mat4 DirectionalProjection(const Scene& scene, const glm::mat3& rotation)
{
    // Fit the orthographic volume to the scene in light space, independent of the viewer.
    const glm::mat4 view(glm::transpose(rotation));
    glm::vec3 low(1e30f), high(-1e30f);
    for (const auto& item : scene.GetObjects())
    {
        if (!item->VisibleMesh() && !item->CastsShadows())
            continue;
        const auto transform = view * WorldMatrix(item.get());
        const auto bounds = ObjectMesh(*item).mesh.bounds;
        const auto extent = glm::abs(glm::vec3(transform[0])) * bounds.x +
            glm::abs(glm::vec3(transform[1])) * bounds.y + glm::abs(glm::vec3(transform[2])) * bounds.z;
        low = glm::min(low, glm::vec3(transform[3]) - extent);
        high = glm::max(high, glm::vec3(transform[3]) + extent);
    }
    if (low.x > high.x)
        return glm::mat4(1);
    low -= 0.05f;
    high += 0.05f;
    return glm::ortho(low.x, high.x, low.y, high.y, -high.z, -low.z) * view;
}

static void AddShadowViews(std::vector<glm::mat4>& views, const GameObject& source,
    const glm::mat3& rotation, const Scene& scene)
{
    const auto& light = *source.light;
    const auto eye = WorldPosition(source);
    if (source.kind == ObjectKind::Directional)
        views.push_back(DirectionalProjection(scene, rotation));
    else if (source.kind == ObjectKind::Spot)
        views.push_back(glm::perspective(glm::radians(light.cone), 1.0f, 0.025f, light.range) *
            glm::lookAt(eye, eye - rotation[2], rotation[1]));
    else
    {
        const glm::vec3 faces[] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
        const float reach = light.range + (source.kind == ObjectKind::Area ?
            0.5f * std::hypot(light.size[0], light.size[1]) : 0.0f);
        const auto projection = glm::perspective(glm::radians(90.0f), 1.0f, 0.025f, reach);
        for (const auto& direction : faces)
        {
            const glm::vec3 up = direction.y == 0 ? glm::vec3(0,1,0) : glm::vec3(0,0,1);
            views.push_back(projection * glm::lookAt(eye, eye + direction, up));
        }
    }
}

// Test the local mesh box against each clip plane before submitting its triangles.
static bool InShadowView(const glm::mat4& clip, const glm::vec3& bounds)
{
    const auto rows = glm::transpose(clip);
    for (int axis = 0; axis < 3; ++axis)
        for (float sign : {-1.0f, 1.0f})
        {
            const auto plane = rows[3] + sign * rows[axis];
            if (plane.w + glm::dot(glm::abs(glm::vec3(plane)), bounds) < 0)
                return false;
        }
    return true;
}

static GLuint BaseTexture(const GameObject& object)
{
    const auto* material = object.ActiveMaterial();
    return material && material->texture ? material->texture->id : 0;
}

static void BindBaseTexture(GLuint texture, GLint location)
{
    glUniform1i(location, texture != 0);
    if (texture)
    {
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D, texture);
        glActiveTexture(GL_TEXTURE0);
    }
}

bool Renderer::UpdateShadows(const Scene& scene, int size, const std::vector<glm::mat4>& projections)
{
    const int layers = static_cast<int>(projections.size());
    if (layers == 0)
    {
        if (shadowTexture)
        {
            glBindFramebuffer(GL_FRAMEBUFFER, shadowFramebuffer);
            glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, 0, 0, 0);
            glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
            glDeleteTextures(1, &shadowTexture);
            shadowTexture = 0;
            shadowLayers = 0;
            cachedProjections.clear();
        }
        return false;
    }
    std::vector<glm::mat4> models;
    std::vector<ShadowCaster> objects;
    for (const auto& item : scene.GetObjects())
    {
        if (!item->CastsShadows())
            continue;
        models.push_back(WorldMatrix(item.get()));
        const auto* surface = item->ActiveMaterial();
        objects.emplace_back(item->id, BaseTexture(*item), surface ? surface->tiling[0] : 1.f,
            surface ? surface->tiling[1] : 1.f, item->primitive, item->model ? item->model->vao : 0);
    }
    if (objects.empty())
        return false;

    glActiveTexture(GL_TEXTURE1);
    if (size != shadowSize || layers != shadowLayers)
    {
        glDeleteTextures(1, &shadowTexture);
        glGenTextures(1, &shadowTexture);
        glBindTexture(GL_TEXTURE_2D_ARRAY, shadowTexture);
        glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_DEPTH_COMPONENT16, size, size, layers, 0,
            GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT, nullptr);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
        cachedProjections.clear();
        shadowSize = size;
        shadowLayers = layers;
    }
    else
        glBindTexture(GL_TEXTURE_2D_ARRAY, shadowTexture);
    glActiveTexture(GL_TEXTURE0);
    const bool moved = models != cachedModels || objects != cachedObjects;
    if (!moved && projections == cachedProjections)
        return true;

    glBindFramebuffer(GL_FRAMEBUFFER, shadowFramebuffer);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, shadowTexture, 0, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    {
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        return false;
    }
    glViewport(0, 0, size, size);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.5f, 2.0f);
    glUseProgram(shadowProgram);
    for (int i = 0; i < layers; ++i)
    {
        if (!moved && !cachedProjections.empty() && projections[i] == cachedProjections[i])
            continue;
        glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, shadowTexture, 0, i);
        glClear(GL_DEPTH_BUFFER_BIT);
        glUniformMatrix4fv(shadowViewLocation, 1, GL_FALSE, glm::value_ptr(projections[i]));
        size_t index = 0;
        for (const auto& item : scene.GetObjects())
        {
            if (!item->CastsShadows())
                continue;
            const auto& model = models[index];
            if (InShadowView(projections[i] * model, ObjectMesh(*item).mesh.bounds))
            {
                const auto& [id, texture, x, y, primitive, vao] = objects[index];
                BindBaseTexture(texture, shadowTexturedLocation);
                if (texture) glUniform2f(shadowTilingLocation, x, y);
                DrawMesh(*item, model, shadowModelLocation);
            }
            ++index;
        }
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glViewport(0, 0, framebufferWidth, framebufferHeight);
    glUseProgram(shaderProgram);
    glUniformMatrix4fv(shadowMatrixLocation, layers, GL_FALSE, glm::value_ptr(projections.front()));
    cachedProjections = projections;
    cachedModels = std::move(models);
    cachedObjects = std::move(objects);
    return true;
}

void Renderer::SetLights(const Scene& scene, int shadowSize)
{
    std::vector<glm::mat4> projections;
    std::array<glm::vec4, MaxLights * 5> data;
    int count = 0;
    for (const auto& object : scene.GetObjects())
    {
        if (!object->LightActive())
            continue;
        const auto& light = *object->light;
        const auto p = WorldPosition(*object);
        const auto rotation = glm::mat3(WorldRotation(object.get()));
        const int index = 5 * count;
        const int type = static_cast<int>(object->kind) - static_cast<int>(ObjectKind::Directional);
        data[index] = {p.x, p.y, p.z, type};
        data[index + 1] = glm::vec4(glm::make_vec3(light.color) * light.intensity, light.range);
        data[index + 2] = glm::vec4(-rotation[2], std::cos(glm::radians(light.cone * 0.5f)));
        data[index + 3] = glm::vec4(rotation[0] * (light.size[0] * 0.5f), -1);
        data[index + 4] = glm::vec4(rotation[1] * (light.size[1] * 0.5f), 0);
        if (light.shadows && light.intensity > 0 && shadowSize > 0)
        {
            data[index + 3].w = static_cast<float>(projections.size());
            data[index + 4].w = object->kind == ObjectKind::Point || object->kind == ObjectKind::Area;
            AddShadowViews(projections, *object, rotation, scene);
        }
        if (++count == MaxLights)
            break;
    }
    if (!UpdateShadows(scene, shadowSize, projections))
        for (int i = 0; i < count; ++i)
            data[i * 5 + 3].w = -1;
    glUniform1i(countLocation, count);
    if (count)
        glUniform4fv(lightsLocation, count * 5, glm::value_ptr(data.front()));
}

bool Renderer::BeginScene(int width, int height, glm::vec3 background)
{
    if (!CreateFramebuffer(width, height))
        return false;

    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glViewport(0, 0, width, height);
    glEnable(GL_DEPTH_TEST);
    glClearColor(background.r, background.g, background.b, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glUseProgram(shaderProgram);
    glUniform1f(opacityLocation, 1);
    transparent.clear();
    glBindVertexArray(VAO);
    glUniform1i(countLocation, 0);
    glUniform3fv(eyeLocation, 1, glm::value_ptr(eyePosition));
    glUniform3f(materialLocation, -1, 0, 1);
    glUniform1i(texturedLocation, 0);
    glUniformMatrix4fv(viewProjectionLocation, 1, GL_FALSE, glm::value_ptr(viewProjection));
    return true;
}

void Renderer::DrawGrid()
{
    const glm::mat4 identity(1.0f);
    glUniformMatrix4fv(modelLocation, 1, GL_FALSE, glm::value_ptr(identity));
    glUniform3f(colorLocation, .213f, .218f, .223f);
    glDepthMask(GL_FALSE);
    glDrawArrays(GL_LINES, static_cast<int>(GetPrimitiveMeshes().vertices.size()), gridVertexCount);
    glDepthMask(GL_TRUE);
}

// Match the physics dimensions, including parent scale. Batch simple outlines
// and reuse the original GPU geometry for triangle mesh colliders.
void Renderer::DrawColliders(const std::vector<GameObject*>& objects)
{
    if (objects.empty()) return;
    glUniform1i(countLocation, 0);
    glUniform3f(materialLocation, -1, 0, 1);
    glUniform1i(texturedLocation, 0);
    glUniform3f(colorLocation, 0.2f, 1.f, 0.58f);
    glDepthMask(GL_FALSE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    glEnable(GL_POLYGON_OFFSET_LINE);
    glPolygonOffset(-1, -2);
    std::vector<glm::vec4> lines;
    for (auto* item : objects)
    {
        const auto shape = item->ActiveCollider();
        if (shape == Collider::Mesh)
        {
            if (item->primitive != Primitive::Empty)
                DrawMesh(*item, WorldMatrix(item), modelLocation);
            continue;
        }
        const auto center = WorldPosition(*item);
        const auto rotation = glm::mat3(WorldRotation(item));
        const auto line = [&](glm::vec3 a, glm::vec3 b)
        {
            lines.emplace_back(center + rotation * a, 1);
            lines.emplace_back(center + rotation * b, 1);
        };
        if (shape == Collider::Box)
        {
            const auto half = BoxHalfSize(*item);
            for (int i = 0; i < 8; ++i)
            {
                const glm::vec3 corner = half * glm::vec3(i & 1 ? 1 : -1, i & 2 ? 1 : -1, i & 4 ? 1 : -1);
                for (int axis = 0; axis < 3; ++axis)
                    if (!(i & (1 << axis)))
                    {
                        auto end = corner;
                        end[axis] *= -1;
                        line(corner, end);
                    }
            }
        }
        else if (shape == Collider::Capsule)
        {
            const auto size = CapsuleSize(*item);
            const float r = size.x, h = size.y * .5f - r;
            const glm::vec3 up(0,1,0);
            for (float sign : {-1.f,1.f})
            {
                const auto cap = up * (sign * h);
                for (int i = 0; i < 24; ++i)
                {
                    const float a = glm::radians(i * 15.f), b = glm::radians((i+1) * 15.f);
                    line(cap + r * glm::vec3(std::cos(a),0,std::sin(a)),
                        cap + r * glm::vec3(std::cos(b),0,std::sin(b)));
                }
                for (auto axis : {glm::vec3(1,0,0), glm::vec3(0,0,1)})
                {
                    line(axis * (sign*r) - up*h, axis * (sign*r) + up*h);
                    for (int i = 0; i < 12; ++i)
                    {
                        const float a = glm::radians(i * 15.f), b = glm::radians((i+1) * 15.f);
                        line(cap + r * (axis*std::cos(a) + up*(sign*std::sin(a))),
                            cap + r * (axis*std::cos(b) + up*(sign*std::sin(b))));
                    }
                }
            }
        }
    }
    glDisable(GL_POLYGON_OFFSET_LINE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    if (!lines.empty())
    {
        if (!lineVAO)
        {
            glGenVertexArrays(1, &lineVAO);
            glGenBuffers(1, &lineVBO);
            glBindVertexArray(lineVAO);
            glBindBuffer(GL_ARRAY_BUFFER, lineVBO);
            glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(glm::vec4), nullptr);
            glEnableVertexAttribArray(0);
        }
        glBindVertexArray(lineVAO);
        glBindBuffer(GL_ARRAY_BUFFER, lineVBO);
        glBufferData(GL_ARRAY_BUFFER, lines.size() * sizeof(glm::vec4), lines.data(), GL_STREAM_DRAW);
        glUniformMatrix4fv(modelLocation, 1, GL_FALSE, glm::value_ptr(glm::mat4(1)));
        glDisable(GL_DEPTH_TEST);
        glDrawArrays(GL_LINES, 0, static_cast<int>(lines.size()));
        glEnable(GL_DEPTH_TEST);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }
    glBindVertexArray(VAO);
    glDepthMask(GL_TRUE);
}

void Renderer::DrawObject(const GameObject& object, bool selected)
{
    if (!object.VisibleMesh())
        return;
    if (object.meshRenderer->opacity < 1)
    {
        const float depth = (viewProjection * glm::vec4(WorldPosition(object), 1)).w;
        transparent.push_back({&object, selected, depth});
        return;
    }
    DrawSurface(object, selected);
}

void Renderer::DrawTransparent()
{
    if (transparent.empty())
        return;
    std::sort(transparent.begin(), transparent.end(), [](const auto& a, const auto& b) { return a.depth > b.depth; });
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    for (const auto& item : transparent)
    {
        glUniform1f(opacityLocation, item.object->meshRenderer->opacity);
        DrawSurface(*item.object, item.selected);
    }
    glUniform1f(opacityLocation, 1);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    transparent.clear();
}

void Renderer::DrawSurface(const GameObject& object, bool selected)
{
    if (const auto* material = object.ActiveMaterial())
    {
        glUniform3fv(colorLocation, 1, material->color);
        if (material->texture) glUniform2fv(tilingLocation, 1, material->tiling);
        glUniform3f(materialLocation, material->smoothness, material->metallic, material->receiveShadows ? 1.f : 0.f);
    }
    else
    {
        glUniform3f(materialLocation, -1, 0, 1);
        if (selected)
            glUniform3f(colorLocation, 0.58f, 0.74f, 0.95f);
        else
            glUniform3f(colorLocation, 0.68f, 0.73f, 0.81f);
    }
    BindBaseTexture(BaseTexture(object), texturedLocation);
    const auto model = WorldMatrix(&object);
    if (object.meshRenderer->cullBackFaces)
    {
        glEnable(GL_CULL_FACE);
        glFrontFace(glm::determinant(glm::mat3(model)) < 0 ? GL_CW : GL_CCW);
    }
    DrawMesh(object, model, modelLocation);
    if (object.meshRenderer->cullBackFaces)
    {
        glFrontFace(GL_CCW);
        glDisable(GL_CULL_FACE);
    }
}

void Renderer::DrawMesh(const GameObject& object, const glm::mat4& model, int location)
{
    glUniformMatrix4fv(location, 1, GL_FALSE, glm::value_ptr(model));
    const auto mesh = ObjectMesh(object).mesh;
    glBindVertexArray(object.model ? object.model->vao : VAO);
    glDrawArrays(GL_TRIANGLES, mesh.first, mesh.count);
}

static glm::vec2 ScreenPoint(const glm::vec4& clip)
{
    return glm::vec2(0.5f) + glm::vec2(0.5f, -0.5f) * glm::vec2(clip) / clip.w;
}

bool Renderer::Project(const glm::vec3& world, glm::vec2& screen, float& viewDepth) const
{
    const glm::vec4 clip = viewProjection * glm::vec4(world, 1.0f);
    viewDepth = clip.w;
    if (clip.w <= 0.0f || std::abs(clip.z) > clip.w)
        return false;

    screen = ScreenPoint(clip);
    return true;
}

bool Renderer::ProjectSegment(glm::vec3 start, glm::vec3 end, glm::vec2& from, glm::vec2& to) const
{
    auto a = viewProjection * glm::vec4(start, 1);
    auto b = viewProjection * glm::vec4(end, 1);
    // Clip before dividing by w so edges crossing the editor camera stay visible.
    for (int axis = 0; axis < 3; ++axis)
    {
        for (float sign : {-1.0f, 1.0f})
        {
            const float da = a.w + sign * a[axis];
            const float db = b.w + sign * b[axis];
            if (da < 0 && db < 0)
                return false;
            if ((da < 0) != (db < 0))
            {
                const auto hit = glm::mix(a, b, da / (da - db));
                if (da < 0)
                    a = hit;
                else
                    b = hit;
            }
        }
    }
    if (a.w <= 0 || b.w <= 0)
        return false;
    from = ScreenPoint(a);
    to = ScreenPoint(b);
    return true;
}

SceneRay Renderer::Ray(const glm::vec2& screen) const
{
    const glm::vec2 ndc = screen * glm::vec2(2.0f, -2.0f) + glm::vec2(-1.0f, 1.0f);
    const glm::vec4 nearPoint = inverseViewProjection * glm::vec4(ndc, -1.0f, 1.0f);
    const glm::vec4 midPoint = inverseViewProjection * glm::vec4(ndc, 0.0f, 1.0f);
    const glm::vec3 origin = glm::vec3(nearPoint) / nearPoint.w;
    return {origin, glm::normalize(glm::vec3(midPoint) / midPoint.w - origin)};
}

void Renderer::Shutdown()
{
    glDeleteBuffers(1, &lineVBO);
    glDeleteVertexArrays(1, &lineVAO);
    glDeleteBuffers(1, &VBO);
    glDeleteVertexArrays(1, &VAO);
    glDeleteFramebuffers(1, &framebuffer);
    glDeleteTextures(1, &colorTexture);
    glDeleteRenderbuffers(1, &depthBuffer);
    glDeleteProgram(shaderProgram);
    glDeleteProgram(shadowProgram);
    glDeleteFramebuffers(1, &shadowFramebuffer);
    glDeleteTextures(1, &shadowTexture);
}
