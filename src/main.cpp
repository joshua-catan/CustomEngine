#define GLM_ENABLE_EXPERIMENTAL
#include "editor/TransformSelection.h"
#include "editor/SnapMove.h"
#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_opengl3.h>

#include "editor/CanvasEditor.h"
#include "editor/GameWindow.h"
#include "editor/ComponentInspector.h"
#include "editor/SceneTools.h"
#include "editor/ObjectIcons.h"
#include <objbase.h>
#include <glm/gtx/euler_angles.hpp>
#include "editor/ProjectPanel.h"
#include "engine/Scene.h"
#include "engine/PrimitiveMeshes.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <optional>

namespace
{
Scene scene;
CanvasEditor canvas;
GameWindow game;
ProjectPanel project(std::filesystem::u8path(ENGINE_ASSETS_DIR));
Renderer renderer;
TransformGizmo gizmo;
Hierarchy hierarchy;
GameObject*& selectedObject = hierarchy.active;
TransformSelection dragSelection;
SnapMove snapMove;
ImVec2 sceneMin{}, sceneMax{};
ImVec2 hierarchyMin{}, hierarchyMax{};
bool cameraReframed = false;
int renameId = 0;
bool focusName = false;
bool revealActive = false;
bool sceneDirty = true;

Vector3 cameraPosition{2.6f, 2.4f, 6.5f};
float cameraYaw = -112.0f;
float cameraPitch = -18.0f;
bool cameraCaptured = false;
double previousMouseX = 0.0;
double previousMouseY = 0.0;

enum ViewportQuality { Low, Balanced, High };
int viewportQuality = Balanced;

constexpr QualitySetting qualitySettings[] = {
    {0.50f, 960, 540, 192}, {0.75f, 1280, 720, 320}, {1.0f, 0, 0, 512}
};
constexpr ImU32 inspectorAxisColors[] = {
    IM_COL32(248, 101, 112, 255), IM_COL32(115, 220, 138, 255), IM_COL32(99, 165, 255, 255)
};

ImVec2 ToImVec(const glm::vec2& point)
{
    return {point.x, point.y};
}

void SelectObject(GameObject* object, bool toggle = false, bool range = false)
{
    if (snapMove.Active())
        snapMove.End(true);
    hierarchy.Refresh(scene);
    hierarchy.Select(object, toggle, range);
    gizmo.EndDrag();
    renameId = 0;
    focusName = false;
    sceneDirty = true;
}

void DeleteSelected()
{
    std::vector<GameObject*> deleted(hierarchy.selected.begin(), hierarchy.selected.end());
    // Remove selected widgets before their canvas so only surviving widgets need a new parent.
    std::stable_partition(deleted.begin(), deleted.end(), [](GameObject* object)
        { return object->kind != ObjectKind::Canvas; });
    SelectObject(nullptr);
    for (auto* object : deleted)
    {
        hierarchy.collapsed.erase(object);
        scene.DeleteObject(object->id);
    }
    hierarchy.dirty = true;
}

void AddEmpty(bool group)
{
    const auto roots = hierarchy.Roots();
    auto* empty = scene.CreateObject(group ? "Group" : "Empty");
    empty->primitive = Primitive::Empty;
    if (group && !roots.empty())
    {
        GameObject* parent = roots.front()->parent;
        for (auto* object : roots)
        {
            if (object->parent != parent)
                parent = nullptr;
        }
        glm::vec3 center(0);
        for (auto* object : roots)
            center += parent ? Vec(object->position) : WorldPosition(*object);
        empty->position = Components(center / float(roots.size()));
        scene.SetParent(*empty, parent, false);
        hierarchy.Reparent(scene, empty);
    }
    hierarchy.dirty = true;
    SelectObject(empty);
}

void RevealActive()
{
    for (auto* parent = selectedObject->parent; parent; parent = parent->parent)
        hierarchy.collapsed.erase(parent);
    hierarchy.dirty = true;
    revealActive = true;
}

void DuplicateSelected()
{
    // Collect before appending so growing the scene cannot invalidate iteration.
    std::vector<GameObject*> originals;
    std::unordered_set<std::string> names;
    for (const auto& object : scene.GetObjects())
    {
        names.insert(object->name);
        if (hierarchy.Covered(object.get()))
            originals.push_back(object.get());
    }

    std::unordered_map<GameObject*, GameObject*> copies;
    for (auto* source : originals)
    {
        const std::string base = source->name.substr(0, 231) + " Copy";
        std::string name = base;
        for (int suffix = 2; !names.insert(name).second; ++suffix)
            name = base + " " + std::to_string(suffix);
        GameObject* copy = scene.CreateObject(name);
        copy->kind = source->kind;
        copy->ui = source->ui;
        copy->light = source->light;
        copy->material = source->material;
        copy->disabled = source->disabled;
        copy->transform = source->transform;
        copy->capsuleHeight = source->capsuleHeight;
        copy->capsuleRadius = source->capsuleRadius;
        copy->camera = source->camera;
        copy->fieldOfView = source->fieldOfView;
        copy->viewDistance = source->viewDistance;
        copy->collider = source->collider;
        copy->rigidBody = source->rigidBody;
        copy->player = source->player;
        copy->look = source->look;
        copy->primitive = source->primitive;
        copy->model = source->model;
        copy->asset = source->asset;
        copy->position = source->position;
        if (!copy->ui && !hierarchy.Covered(source->parent))
            copy->position = Components(LocalPoint(source->parent, WorldPosition(*source) + glm::vec3(1.25f,0,0)));
        else if (copy->IsWidget() && !hierarchy.Covered(source->parent))
            copy->ui->offset[0] += 24;
        copy->rotation = source->rotation;
        copy->scale = source->scale;
        copies.emplace(source, copy);
    }

    for (auto* source : originals)
    {
        const auto parent = copies.find(source->parent);
        auto* copy = copies.at(source);
        copy->parent = parent == copies.end() ? source->parent : parent->second;
        if (copy->look)
        {
            for (int* id : {&copy->look->view, &copy->look->body})
            {
                const auto target = copies.find(scene.Find(*id));
                if (target != copies.end())
                    *id = target->second->id;
            }
        }
        if (copy->ui && copy->ui->toggleTarget)
        {
            auto target = copies.find(scene.Find(copy->ui->toggleTarget));
            if (target != copies.end())
                copy->ui->toggleTarget = target->second->id;
        }
    }
    const auto previous = hierarchy.selected;
    GameObject* activeCopy = copies.at(selectedObject);
    SelectObject(activeCopy);
    for (auto* original : previous)
        hierarchy.selected.insert(copies.at(original));
    RevealActive();
}

void BeginRename()
{
    renameId = selectedObject->id;
    focusName = true;
    RevealActive();
}

bool DrawNameField(GameObject& object, bool focus)
{
    char buffer[256];
    std::snprintf(buffer, sizeof(buffer), "%s", object.name.c_str());
    if (focus)
        ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::InputText("##name", buffer, sizeof(buffer), ImGuiInputTextFlags_AutoSelectAll))
        object.name = buffer;
    if (focus || ImGui::IsItemActive())
        ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
            IM_COL32(107, 180, 255, 255), 4.0f, 2.0f);
    return ImGui::IsItemDeactivated();
}

void HandleObjectShortcuts()
{
    const auto& io = ImGui::GetIO();
    if (ComponentInspector::Binding() || !selectedObject || snapMove.Active() || cameraCaptured || gizmo.IsDragging() || io.WantTextInput ||
        ImGui::IsAnyItemActive() || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup))
        return;
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D, false))
        DuplicateSelected();
    else if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_G, false))
        AddEmpty(true);
    else if (ImGui::IsKeyPressed(ImGuiKey_F2, false))
        BeginRename();
    else if (!io.KeyCtrl && !io.KeyAlt &&
        (ImGui::IsKeyPressed(ImGuiKey_X, false) || ImGui::IsKeyPressed(ImGuiKey_Delete, false)))
        DeleteSelected();
}

void DrawPrimitiveMenu(GameObject* parent = nullptr);

void DrawSelectionMenu()
{
    if (!selectedObject)
        return;
    ImGui::Separator();
    if (ImGui::BeginMenu("Add child"))
    {
        DrawPrimitiveMenu(selectedObject);
        ImGui::EndMenu();
    }
    if (ImGui::MenuItem("Rename active", "F2"))
        BeginRename();
    if (ImGui::MenuItem("Duplicate", "Ctrl+D"))
        DuplicateSelected();
    if (ImGui::MenuItem("Group under empty", "Ctrl+G"))
        AddEmpty(true);
    if (ImGui::MenuItem("Move to root"))
    {
        hierarchy.Reparent(scene, nullptr);
        sceneDirty = true;
    }
    if (ImGui::MenuItem("Delete selected", "X / Delete"))
        DeleteSelected();
}

void SetCameraCapture(GLFWwindow* window, bool capture)
{
    if (cameraCaptured == capture)
        return;
    cameraCaptured = capture;
    glfwSetInputMode(window, GLFW_CURSOR, capture ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
    glfwGetCursorPos(window, &previousMouseX, &previousMouseY);
}

bool HandleCamera(GLFWwindow* window, float deltaTime)
{
    if (!cameraCaptured)
        return false;

    double mouseX, mouseY;
    glfwGetCursorPos(window, &mouseX, &mouseY);
    constexpr float sensitivity = 0.12f;
    const bool turned = mouseX != previousMouseX || mouseY != previousMouseY;
    cameraYaw = std::remainder(cameraYaw + static_cast<float>(mouseX - previousMouseX) * sensitivity, 360.0f);
    cameraPitch = std::clamp(cameraPitch - static_cast<float>(mouseY - previousMouseY) * sensitivity, -89.0f, 89.0f);
    previousMouseX = mouseX;
    previousMouseY = mouseY;

    const auto held = [window](int key) { return glfwGetKey(window, key) == GLFW_PRESS ? 1.0f : 0.0f; };
    const float ahead = held(GLFW_KEY_W) - held(GLFW_KEY_S);
    const float across = held(GLFW_KEY_D) - held(GLFW_KEY_A);
    const float vertical = held(GLFW_KEY_E) - held(GLFW_KEY_Q);
    if (ahead == 0.0f && across == 0.0f && vertical == 0.0f)
        return turned;

    const float yaw = glm::radians(cameraYaw);
    const float pitch = glm::radians(cameraPitch);
    const glm::vec3 forward(std::cos(yaw) * std::cos(pitch), std::sin(pitch), std::sin(yaw) * std::cos(pitch));
    const glm::vec3 right(-std::sin(yaw), 0.0f, std::cos(yaw));
    const glm::vec3 move = (forward * ahead + right * across + glm::vec3(0, vertical, 0)) * (5.0f * deltaTime);
    cameraPosition.x += move.x;
    cameraPosition.y += move.y;
    cameraPosition.z += move.z;
    return true;
}

GameObject* PickObject(const SceneRay& ray)
{
    GameObject* closest = nullptr;
    float closestDistance = std::numeric_limits<float>::infinity();
    for (const auto& object : scene.GetObjects())
    {
        if (object->primitive == Primitive::Empty)
            continue;
        const auto world = WorldMatrix(object.get());
        if (glm::determinant(glm::mat3(world)) == 0)
            continue;
        const auto inverse = glm::inverse(world);
        const auto origin = glm::vec3(inverse * glm::vec4(ray.origin, 1));
        // Keep the ray parameter in world units for nearest-hit comparisons.
        const auto direction = glm::mat3(inverse) * ray.direction;
        float distance = closestDistance;
        if (!ObjectMesh(*object).Intersect(origin, direction, glm::vec3(1), distance))
            continue;
        glm::vec2 screen;
        float depth;
        if (!renderer.Project(ray.origin + ray.direction * distance, screen, depth))
            continue;
        closest = object.get();
        closestDistance = distance;
    }
    return closest;
}

void ApplyEditorStyle()
{
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.FontSizeBase = 14.0f;
    ImGui::GetIO().Fonts->AddFontDefaultVector();
    style.WindowPadding = {12, 12};
    style.FramePadding = {9, 6};
    style.ItemSpacing = {8, 9};
    style.ItemInnerSpacing = {6, 5};
    style.WindowRounding = 8.0f;
    style.ChildRounding = 5.0f;
    style.FrameRounding = 5.0f;
    style.PopupRounding = 6.0f;
    style.ScrollbarRounding = 8.0f;
    style.GrabRounding = 4.0f;
    style.SelectableTextAlign = {0.0f, 0.5f};

    ImVec4* colors = style.Colors;
    colors[ImGuiCol_Text] = {0.91f, 0.94f, 0.98f, 1.0f};
    colors[ImGuiCol_TextDisabled] = {0.62f, 0.68f, 0.76f, 1.0f};
    colors[ImGuiCol_WindowBg] = {0.094f, 0.114f, 0.15f, 1.0f};
    colors[ImGuiCol_PopupBg] = {0.11f, 0.14f, 0.19f, 1.0f};
    colors[ImGuiCol_MenuBarBg] = {0.088f, 0.107f, 0.14f, 1.0f};
    colors[ImGuiCol_Border] = {0.18f, 0.22f, 0.29f, 1.0f};
    colors[ImGuiCol_Separator] = colors[ImGuiCol_Border];
    colors[ImGuiCol_FrameBg] = {0.13f, 0.16f, 0.21f, 1.0f};
    colors[ImGuiCol_Button] = colors[ImGuiCol_FrameBg];
    colors[ImGuiCol_FrameBgHovered] = {0.19f, 0.25f, 0.35f, 1.0f};
    colors[ImGuiCol_ButtonHovered] = colors[ImGuiCol_FrameBgHovered];
    colors[ImGuiCol_HeaderHovered] = colors[ImGuiCol_FrameBgHovered];
    colors[ImGuiCol_Header] = {0.19f, 0.29f, 0.46f, 1.0f};
    colors[ImGuiCol_HeaderActive] = {0.24f, 0.38f, 0.60f, 1.0f};
    colors[ImGuiCol_ButtonActive] = colors[ImGuiCol_HeaderActive];
}

Vector3 FreeGridPosition(const glm::vec3& bounds)
{
    const auto& objects = scene.GetObjects();
    // Try nearby grid slots first. The center of the view is the fallback for crowded scenes.
    Vector3 position{0, bounds.y - 0.5f, 0};
    constexpr int slots[] = {0, 1, -1, 2, -2};
    for (int row : slots)
    {
        bool placed = false;
        for (int column : slots)
        {
            const float x = column * 1.75f;
            const float z = row * 1.75f;
            const bool occupied = std::any_of(objects.begin(), objects.end(), [&](const auto& object)
            {
                if (object->primitive == Primitive::Empty)
                    return false;
                const auto other = ObjectMesh(*object).mesh.bounds;
                const auto world = WorldMatrix(object.get());
                const auto extent = glm::abs(world[0]) * other.x + glm::abs(world[1]) * other.y +
                    glm::abs(world[2]) * other.z;
                return std::abs(world[3].x - x) < bounds.x + extent.x + 0.05f &&
                    std::abs(world[3].z - z) < bounds.z + extent.z + 0.05f;
            });
            if (!occupied)
            {
                position.x = x;
                position.z = z;
                placed = true;
                break;
            }
        }
        if (placed)
            break;
    }
    return position;
}

void AddPrimitive(Primitive primitive)
{
    const auto& meshes = GetPrimitiveMeshes();
    const glm::vec3 bounds = meshes.Range(primitive).bounds;
    const std::string baseName = primitiveNames[static_cast<size_t>(primitive)];
    std::string name = baseName;
    const auto& objects = scene.GetObjects();
    int suffix = 2;
    while (std::any_of(objects.begin(), objects.end(), [&](const auto& object) { return object->name == name; }))
        name = baseName + " " + std::to_string(suffix++);

    const Vector3 position = FreeGridPosition(bounds);
    GameObject* object = scene.CreateObject(name);
    hierarchy.dirty = true;
    object->primitive = primitive;
    object->position = position;
    SelectObject(object);
}

void MatchEditorView(GameObject& camera)
{
    camera.position = Components(LocalPoint(camera.parent, Vec(cameraPosition)));
    const float yaw = glm::radians(cameraYaw);
    const float pitch = glm::radians(cameraPitch);
    const glm::vec3 forward(std::cos(yaw) * std::cos(pitch), std::sin(pitch), std::sin(yaw) * std::cos(pitch));
    const auto transform = glm::inverse(glm::lookAt(glm::vec3(0), forward, glm::vec3(0, 1, 0)));
    camera.rotation = EulerDegrees(glm::transpose(WorldRotation(camera.parent)) * transform);
}

void AddSpecial(ObjectKind kind, GameObject* parent)
{
    if (kind > ObjectKind::Canvas && !parent)
    {
        parent = selectedObject;
        if (parent && parent->IsWidget() && parent->kind != ObjectKind::Panel)
            parent = parent->parent;
    }
    if (kind == ObjectKind::Canvas && parent && parent->Canvas())
        parent = nullptr;
    auto* object = scene.CreateSpecial(kind, parent);
    if (parent && !object->ui)
        object->position = {};
    else if (kind == ObjectKind::Camera)
        MatchEditorView(*object);
    if (object->IsWidget())
    {
        int siblings = 0;
        for (const auto& other : scene.GetObjects())
            if (other.get() != object && other->IsWidget() && other->parent == object->parent)
                ++siblings;
        if (siblings)
        {
            const int row = (siblings + 1) / 2;
            object->ui->offset[1] = (siblings % 2 ? 1 : -1) * std::min(row * 72, 200);
        }
    }
    hierarchy.dirty = true;
    SelectObject(object);
    RevealActive();
}

void DrawSpecialMenu(GameObject* parent)
{
    if (ObjectIcons::MenuItem("Camera", ObjectKind::Camera))
        AddSpecial(ObjectKind::Camera, parent);
    if (ImGui::BeginMenu("Lights"))
    {
        for (auto kind : {ObjectKind::Spot, ObjectKind::Point, ObjectKind::Directional, ObjectKind::Area})
            if (ObjectIcons::MenuItem(kindNames[static_cast<int>(kind)], kind))
                AddSpecial(kind, parent);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("UI"))
    {
        for (auto kind : {ObjectKind::Canvas, ObjectKind::Panel, ObjectKind::Text, ObjectKind::Image, ObjectKind::Button})
            if (ObjectIcons::MenuItem(kindNames[static_cast<int>(kind)], kind))
                AddSpecial(kind, parent);
        ImGui::EndMenu();
    }
}

void DrawPrimitiveMenu(GameObject* parent)
{
    GameObject* before = selectedObject;
    if (ObjectIcons::MenuItem("Empty GameObject", ObjectKind::Spatial))
        AddEmpty(false);
    ImGui::TextDisabled("Add 3D object");
    ImGui::Separator();
    for (size_t index = 0; index < primitiveNames.size(); ++index)
    {
        if (ObjectIcons::MenuItem(primitiveNames[index], ObjectKind::Spatial, static_cast<Primitive>(index)))
            AddPrimitive(static_cast<Primitive>(index));
    }
    if (parent && selectedObject != before)
    {
        selectedObject->position = {};
        scene.SetParent(*selectedObject, parent, false);
        RevealActive();
    }
    ImGui::Separator();
    DrawSpecialMenu(parent);
}

enum class PlayControl { Scene, Game, Pause };

constexpr float controlWidth = 36;
constexpr float controlGap = 5;
constexpr float controlPadding = 5;

bool PlayButton(PlayControl control, const char* id, const char* hint, bool active)
{
    ImGui::SetCursorPosY(controlPadding);
    if (active)
        ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(52, 100, 169, 255));
    const bool clicked = ImGui::Button(id, {controlWidth, ImGui::GetWindowHeight() - 2 * controlPadding});
    if (active)
        ImGui::PopStyleColor();

    auto& draw = *ImGui::GetWindowDrawList();
    const auto start = ImGui::GetItemRectMin();
    const auto size = ImGui::GetItemRectSize();
    const float x = start.x + size.x * 0.5f, y = start.y + size.y * 0.5f;
    const auto color = ImGui::GetColorU32(ImGuiCol_Text);
    switch (control)
    {
    case PlayControl::Scene:
        ObjectIcons::Draw(draw, {x, y}, 18, ObjectKind::Spatial, Primitive::Cube);
        break;
    case PlayControl::Game:
        draw.AddTriangleFilled({x-5,y-7}, {x+7,y}, {x-5,y+7}, color);
        break;
    case PlayControl::Pause:
        draw.AddRectFilled({x-6,y-7}, {x-2,y+7}, color, 1);
        draw.AddRectFilled({x+2,y-7}, {x+6,y+7}, color, 1);
        break;
    }
    ImGui::SetItemTooltip("%s", hint);
    return clicked;
}

void DrawMenu(GLFWwindow* window)
{
    const auto padding = ImGui::GetStyle().FramePadding;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(padding.x, padding.y + 8));
    const bool visible = ImGui::BeginMainMenuBar();
    ImGui::PopStyleVar();
    if (!visible)
        return;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("mestEngine");
    if (ImGui::BeginMenu("File"))
    {
        if (ImGui::MenuItem("New Empty GameObject"))
            AddEmpty(false);
        if (ImGui::MenuItem("Exit"))
            glfwSetWindowShouldClose(window, GLFW_TRUE);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Object"))
    {
        DrawPrimitiveMenu();
        DrawSelectionMenu();
        ImGui::EndMenu();
    }
    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(),
        (ImGui::GetWindowWidth() - 3 * controlWidth - 2 * controlGap) * 0.5f));
    if (PlayButton(PlayControl::Scene, "##Scene", game.Running() ? "Stop and return to Scene" : "Scene", !game.Running()))
        game.Stop(window);
    ImGui::SameLine(0, controlGap);
    if (PlayButton(PlayControl::Game, "##Game", game.Paused() ? "Resume" : "Play Game", game.Running() && !game.Paused()))
    {
        SetCameraCapture(window, false);
        if (!game.Play(window, scene, cameraPosition, cameraYaw, cameraPitch))
            ImGui::OpenPopup("Game unavailable");
    }
    ImGui::SameLine(0, controlGap);
    ImGui::BeginDisabled(!game.Running());
    if (PlayButton(PlayControl::Pause, "##Pause", game.Paused() ? "Resume" : "Pause", game.Paused()))
        game.Pause(!game.Paused());
    ImGui::EndDisabled();
    if (ImGui::BeginPopup("Game unavailable"))
    {
        ImGui::TextUnformatted("Could not open the game window.");
        ImGui::EndPopup();
    }
    ImGui::EndMainMenuBar();
}

void BeginPanel(const char* label, const glm::vec2& position, const glm::vec2& size, ImGuiWindowFlags flags = 0)
{
    ImGui::SetNextWindowPos(ToImVec(position));
    ImGui::SetNextWindowSize(ToImVec(size));
    ImGui::Begin(label, nullptr, flags | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);
}

void FrameHierarchyModel(const GameObject& object)
{
    const float width = sceneMax.x - sceneMin.x;
    const float height = sceneMax.y - sceneMin.y;
    const float aspect = height > 0 ? width / height : 1.0f;
    const float halfFov = glm::radians(30.0f);
    const float narrowAngle = std::atan(std::tan(halfFov) * std::min(1.0f, aspect));
    const auto world = WorldMatrix(&object);
    const auto bounds = object.model->bounds;
    const float radius = std::max(0.01f, glm::length(glm::abs(world[0]) * bounds.x +
        glm::abs(world[1]) * bounds.y + glm::abs(world[2]) * bounds.z));
    const float distance = 1.4f * radius / std::sin(narrowAngle);
    const auto p = WorldPosition(object);
    const auto front = renderer.Ray({0.5f, 0.5f}).direction;
    const auto eye = glm::vec3(p.x, p.y, p.z) - front * distance;
    cameraPosition = {eye.x, eye.y, eye.z};
    cameraReframed = true;
}

void AssignImage(const std::filesystem::path& path, GameObject* image, GameObject* parent)
{
    auto texture = LoadImageTexture(path);
    if (!texture)
    {
        canvas.imageError = "Could not read image: " + path.filename().u8string();
        return;
    }
    canvas.imageError.clear();
    if (!image)
    {
        AddSpecial(ObjectKind::Image, parent);
        image = selectedObject;
        image->name = path.stem().u8string();
    }
    image->asset = project.Reference(path);
    image->ui->image = texture;
    image->ui->size[0] = 200 * std::min(1.0f, texture->aspect);
    image->ui->size[1] = 200 / std::max(1.0f, texture->aspect);
}

void FinishPlacement(const std::filesystem::path& path, std::shared_ptr<Model> model,
    int parentId, const std::optional<SceneRay>& ray)
{
    GameObject* parent = nullptr;
    if (parentId)
    {
        for (const auto& object : scene.GetObjects())
            if (object->id == parentId)
                parent = object.get();
        if (!parent)
            return;
    }
    const float ground = model ? model->bounds.y - 0.5f : 0.0f;
    Vector3 position{0, ground, 0};
    if (ray)
    {
        const float distance = std::abs(ray->direction.y) > 0.001f ?
            (ground - ray->origin.y) / ray->direction.y : -1.0f;
        const glm::vec3 point = ray->origin + ray->direction *
            (distance > 0.1f && distance < 50.0f ? distance : 7.0f);
        position = {point.x, point.y, point.z};
    }
    else if (parent)
        position = {};
    else if (model)
        position = FreeGridPosition(model->bounds);

    auto* object = scene.CreateObject((model ? path.stem() : path.filename()).u8string());
    object->primitive = model ? Primitive::Model : Primitive::Empty;
    object->model = model;
    object->asset = project.Reference(path);
    object->position = position;
    scene.SetParent(*object, parent, false);
    hierarchy.dirty = true;
    SelectObject(object);
    RevealActive();
    if (model && !ray)
        FrameHierarchyModel(*object);
}

void PlaceAsset(const std::filesystem::path& path, GameObject* parent, const SceneRay* ray)
{
    if (IsImageFile(path))
    {
        AssignImage(path, parent && parent->kind == ObjectKind::Image ? parent : nullptr, parent);
        return;
    }
    // A parent may be deleted and the camera may move while the mesh is being decoded.
    const int parentId = parent ? parent->id : 0;
    const std::optional<SceneRay> dropRay = ray ? std::optional<SceneRay>(*ray) : std::nullopt;
    project.Place(path, [parentId, dropRay](const auto& asset, auto model)
    {
        FinishPlacement(asset, std::move(model), parentId, dropRay);
    });
}

void DrawHierarchy(const glm::vec2& position, const glm::vec2& size)
{
    hierarchyMin = ToImVec(position);
    hierarchyMax = ToImVec(position + size);
    BeginPanel("Hierarchy", position, size, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const char* addLabel = "+ Add";
    const ImGuiStyle& style = ImGui::GetStyle();
    const float buttonWidth = ImGui::CalcTextSize(addLabel).x + style.FramePadding.x * 2.0f;
    const bool fitsOnHeader = ImGui::GetContentRegionAvail().x >=
        ImGui::CalcTextSize("Hierarchy").x + style.ItemSpacing.x + buttonWidth;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Hierarchy");
    if (fitsOnHeader)
    {
        ImGui::SameLine();
        ImGui::SetCursorPosX(ImGui::GetWindowWidth() - style.WindowPadding.x - buttonWidth);
    }
    if (ImGui::Button(addLabel, {fitsOnHeader ? 0.0f : -1.0f, 0.0f}))
        ImGui::OpenPopup("Add primitive");

    ImGui::Separator();

    std::filesystem::path dropped;
    GameObject* dropParent = nullptr;
    ImGui::BeginChild("Scene objects");
    hierarchy.Refresh(scene);
    const auto& rows = hierarchy.rows;
    if (rows.empty())
        ImGui::TextDisabled("No objects");

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(3, 3));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    constexpr float arrowWidth = 14;
    constexpr float labelOffset = arrowWidth + 19;
    const float rowHeight = ImGui::GetFrameHeight();
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(rows.size()), rowHeight);
    if ((revealActive || renameId) && selectedObject)
    {
        const auto found = std::find_if(rows.begin(), rows.end(), [](const Hierarchy::Row& row)
            { return row.object == selectedObject; });
        if (found != rows.end())
            clipper.IncludeItemByIndex(static_cast<int>(found - rows.begin()));
        else
            renameId = 0;
    }
    while (clipper.Step())
    {
        for (int index = clipper.DisplayStart; index < clipper.DisplayEnd; ++index)
        {
            const auto row = rows[index];
            GameObject* object = row.object;
            ImGui::PushID(object->id);
            const float indent = std::min(row.depth * 14.0f, std::max(0.0f, ImGui::GetContentRegionAvail().x - 78));
            const ImVec2 start = ImGui::GetCursorScreenPos();
            const float left = start.x + indent;
            const float middle = start.y + rowHeight * 0.5f;
            const auto& io = ImGui::GetIO();
            const bool renaming = renameId == object->id;
            const bool closed = hierarchy.collapsed.count(object);
            if (revealActive && object == selectedObject)
            {
                if (!ImGui::IsRectVisible({1, rowHeight}))
                    ImGui::SetScrollHereY(0.5f);
                revealActive = false;
            }
            // Keep the entire row selectable, including the indent and empty arrow slot.
            if (!renaming && ImGui::Selectable("##object", hierarchy.selected.count(object), ImGuiSelectableFlags_None, {0, rowHeight}))
            {
                if (row.hasChildren && ImGui::IsMouseReleased(ImGuiMouseButton_Left) &&
                    io.MousePos.x >= left && io.MousePos.x < left + arrowWidth)
                {
                    if (closed)
                        hierarchy.collapsed.erase(object);
                    else
                        hierarchy.collapsed.insert(object);
                    hierarchy.dirty = true;
                }
                else
                    SelectObject(object, io.KeyCtrl, io.KeyShift);
            }
            ImDrawList* draw = ImGui::GetWindowDrawList();
            if (row.hasChildren)
            {
                const float x = left + arrowWidth * 0.5f;
                const ImU32 tint = IM_COL32(185, 198, 216, 255);
                if (closed)
                    draw->AddTriangleFilled({x-2,middle-4}, {x+3,middle}, {x-2,middle+4}, tint);
                else
                    draw->AddTriangleFilled({x-4,middle-2}, {x+4,middle-2}, {x,middle+3}, tint);
            }
            ObjectIcons::Draw(*draw, {left + arrowWidth + 7, middle}, 14, object->kind, object->primitive);
            if (renaming)
            {
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + indent + labelOffset - style.FramePadding.x);
                if (DrawNameField(*object, focusName))
                    renameId = 0;
                focusName = false;
                ImGui::PopID();
                continue;
            }
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
            {
                if (!hierarchy.selected.count(object))
                    SelectObject(object);
                else
                    hierarchy.active = hierarchy.anchor = object;
            }
            const ImVec2 end = ImGui::GetItemRectMax();
            draw->PushClipRect(start, end, true);
            const char* label = object->name.empty() ? "Unnamed object" : object->name.c_str();
            const ImU32 color = object->primitive == Primitive::Empty ?
                IM_COL32(143, 211, 247, 255) : ImGui::GetColorU32(ImGuiCol_Text);
            draw->AddText({left + labelOffset, start.y + style.FramePadding.y}, color, label);
            draw->PopClipRect();
            if (ImGui::IsItemHovered() && ImGui::CalcTextSize(label).x > end.x - left - labelOffset)
                ImGui::SetItemTooltip("%s", label);
            if (ImGui::BeginDragDropSource())
            {
                if (!hierarchy.selected.count(object))
                    SelectObject(object);
                ImGui::SetDragDropPayload("HIERARCHY", &object->id, sizeof(object->id));
                ImGui::Text("Parent %zu selected", hierarchy.selected.size());
                ImGui::EndDragDropSource();
            }
            if (auto file = project.AcceptSceneDrop(); !file.empty())
            {
                dropped = file;
                dropParent = object;
            }
            if (ImGui::GetDragDropPayload() && !hierarchy.Covered(object) && ImGui::BeginDragDropTarget())
            {
                if (ImGui::AcceptDragDropPayload("HIERARCHY"))
                {
                    hierarchy.Reparent(scene, object);
                    sceneDirty = true;
                }
                ImGui::EndDragDropTarget();
            }
            ImGui::PopID();
        }
    }
    ImGui::PopStyleVar(2);
    ImGui::EndChild();
    if (dropped.empty())
        dropped = project.AcceptSceneDrop();
    // The list child excludes the header, borders and padding. Treat those as root drops too.
    const auto* payload = ImGui::GetDragDropPayload();
    if (dropped.empty() && payload && payload->IsDataType("ASSET_FILE") &&
        ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
        ImGui::IsMouseReleased(ImGuiMouseButton_Left))
    {
        dropped = std::filesystem::u8path(static_cast<const char*>(payload->Data));
    }
    if (!dropped.empty())
        PlaceAsset(dropped, dropParent, nullptr);
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) &&
        ImGui::IsMouseClicked(ImGuiMouseButton_Right))
        ImGui::OpenPopup("Add primitive");
    if (ImGui::BeginPopup("Add primitive"))
    {
        DrawPrimitiveMenu();
        DrawSelectionMenu();
        ImGui::EndPopup();
    }
    ImGui::End();
}

void DrawVectorControl(const char* label, Vector3& value, float resetValue, float speed)
{
    ImGui::PushID(label);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x -
        ImGui::CalcTextSize("Reset").x - ImGui::GetStyle().FramePadding.x * 2.0f);
    if (ImGui::SmallButton("Reset"))
    {
        value = {resetValue, resetValue, resetValue};
        sceneDirty = true;
    }

    const float width = (ImGui::GetContentRegionAvail().x - 2 * ImGui::GetStyle().ItemSpacing.x) / 3;
    float* components[] = {&value.x, &value.y, &value.z};
    for (int axis = 0; axis < 3; ++axis)
    {
        if (axis) ImGui::SameLine();
        ImGui::PushID(axis);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(inspectorAxisColors[axis]), "%c", 'X' + axis);
        ImGui::SameLine(0, 2);
        ImGui::SetNextItemWidth(width - ImGui::CalcTextSize("X").x - 2);
        if (ImGui::DragFloat("##value", components[axis], speed, 0, 0, "%.2f"))
            sceneDirty = true;
        ImGui::PopID();
    }
    ImGui::PopID();
}

void DrawSpecialInspector(GameObject& object)
{
    if (object.HasCamera() && ComponentInspector::Header(object, scene, Component::Camera, "Camera", sceneDirty))
    {
        if (scene.Camera() == &object)
            ImGui::TextDisabled("Active camera");
        else if (ImGui::Button("Make active"))
        {
            scene.mainCamera = object.id;
            sceneDirty = true;
        }
        if (ImGui::SliderFloat("FOV", &object.fieldOfView, 15, 120, "%.0f deg", ImGuiSliderFlags_AlwaysClamp))
            sceneDirty = true;
        ImGui::TextUnformatted("View distance");
        ImGui::SetNextItemWidth(-1);
        sceneDirty |= ImGui::DragFloat("##distance", &object.viewDistance, 1, 0.1f, 10000, "%.1f", ImGuiSliderFlags_AlwaysClamp);
        if (object.HasTransform() && ImGui::Button("Match Scene view"))
        {
            TransformSelection edit;
            edit.Capture(hierarchy, object.position, object.rotation, object.scale);
            MatchEditorView(object);
            edit.Apply(*selectedObject);
            sceneDirty = true;
        }
    }
    if (object.light && ComponentInspector::Header(object, scene, Component::Light, object.KindName(), sceneDirty))
    {
        auto& light = *object.light;
        bool changed = ImGui::ColorEdit3("Color", light.color, ImGuiColorEditFlags_NoInputs);
        const auto flags = ImGuiSliderFlags_AlwaysClamp;
        ImGui::PushItemWidth(std::max(50.0f, ImGui::GetContentRegionAvail().x - 84));
        changed |= ImGui::DragFloat("Intensity", &light.intensity, 0.02f, 0, 20, "%.2f", flags);
        if (object.kind != ObjectKind::Directional)
            changed |= ImGui::DragFloat("Range", &light.range, 0.1f, 0.1f, 1000, "%.1f", flags);
        if (object.kind == ObjectKind::Spot)
            changed |= ImGui::DragFloat("Cone", &light.cone, 1, 1, 175, "%.0f deg", flags);
        if (object.kind == ObjectKind::Area)
        {
            changed |= ImGui::DragFloat("Width", &light.size[0], 0.05f, 0.01f, 100, "%.2f", flags);
            changed |= ImGui::DragFloat("Height", &light.size[1], 0.05f, 0.01f, 100, "%.2f", flags);
        }
        ImGui::PopItemWidth();
        changed |= ImGui::Checkbox("Shadows", &light.shadows);
        sceneDirty |= changed;
        int count = 0;
        for (const auto& item : scene.GetObjects())
        {
            if (item->LightActive())
                ++count;
            if (item.get() == &object)
                break;
        }
        if (count > Renderer::MaxLights)
            ImGui::TextWrapped("Only the first %d lights render.", Renderer::MaxLights);
    }
}

void DrawInspector(const glm::vec2& position, const glm::vec2& size)
{
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4, 3));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4, 3));
    ComponentInspector::ResetTextureTarget();
    BeginPanel("Inspector", position, size);
    ImGui::TextUnformatted("Inspector");
    if (!canvas.imageError.empty())
    {
        if (ImGui::SmallButton("x##image"))
            canvas.imageError.clear();
        ImGui::TextWrapped("%s", canvas.imageError.c_str());
    }
    ImGui::Separator();
    if (selectedObject)
    {
        GameObject& object = *selectedObject;
        ImGui::PushID(object.id);
        if (hierarchy.selected.size() > 1)
            ImGui::TextDisabled("%zu selected | Active", hierarchy.selected.size());
        const auto nameStart = ImGui::GetCursorScreenPos();
        ObjectIcons::Draw(*ImGui::GetWindowDrawList(), {nameStart.x + 9, nameStart.y + ImGui::GetFrameHeight()/2},
            18, object.kind, object.primitive);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 24);
        DrawNameField(*selectedObject, false);
        if (object.asset)
        {
            ImGui::TextDisabled("%s", object.asset->filename().u8string().c_str());
            ImGui::SetItemTooltip("%s", object.asset->u8string().c_str());
        }
        ImGui::Separator();
        if (object.ui)
        {
            if (ComponentInspector::Header(object, scene, Component::UI, object.KindName(), sceneDirty))
            {
                canvas.Inspector(object, scene);
                if (object.kind == ObjectKind::Image)
                {
                    ImGui::Button("Drop image here", {-1, 0});
                    const auto file = project.AcceptSceneDrop();
                    if (!file.empty())
                        AssignImage(file, selectedObject, nullptr);
                }
            }
            if (!object.ui)
                hierarchy.dirty = true;
        }
        else
        {
            if (object.transform && ComponentInspector::Header(object, scene, Component::Transform, "Transform", sceneDirty))
            {
                const Vector3 oldPosition = object.position;
                const Vector3 oldRotation = object.rotation;
                const Vector3 oldScale = object.scale;
                DrawVectorControl(object.parent ? "Local Position" : "Position", selectedObject->position, 0.0f, 0.05f);
                DrawVectorControl(object.parent ? "Local Rotation" : "Rotation", selectedObject->rotation, 0.0f, 0.5f);
                DrawVectorControl(object.parent ? "Local Scale" : "Scale", selectedObject->scale, 1.0f, 0.02f);
                const auto changed = [](Vector3 a, Vector3 b)
                {
                    return a.x != b.x || a.y != b.y || a.z != b.z;
                };
                if (changed(oldPosition, object.position) || changed(oldRotation, object.rotation) ||
                    changed(oldScale, object.scale))
                {
                    TransformSelection edit;
                    edit.Capture(hierarchy, oldPosition, oldRotation, oldScale);
                    edit.Apply(*selectedObject);
                }
            }
            DrawSpecialInspector(object);
            sceneDirty |= ComponentInspector::Draw(*selectedObject, scene, project);
        }
        ImGui::PopID();
    }
    else
        ImGui::TextWrapped("Select an object in the scene or Hierarchy to edit it.");
    ImGui::End();
    ImGui::PopStyleVar(2);
}

bool PanCamera(float viewportHeight)
{
    if (gizmo.GetTool() != TransformTool::Hand || cameraCaptured || snapMove.Active())
        return false;
    if (ImGui::IsItemHovered() || ImGui::IsItemActive())
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (!ImGui::IsItemActive() || !ImGui::IsMouseDragging(ImGuiMouseButton_Left))
        return false;

    const auto delta = ImGui::GetIO().MouseDelta;
    const float yaw = glm::radians(cameraYaw);
    const float pitch = glm::radians(cameraPitch);
    const glm::vec3 right(-std::sin(yaw), 0, std::cos(yaw));
    const glm::vec3 up(-std::cos(yaw) * std::sin(pitch), std::cos(pitch), -std::sin(yaw) * std::sin(pitch));
    const glm::vec3 offset = (up * delta.y - right * delta.x) * (8.0f / viewportHeight);
    cameraPosition.x += offset.x;
    cameraPosition.y += offset.y;
    cameraPosition.z += offset.z;
    return delta.x != 0 || delta.y != 0;
}

constexpr float markerRadius = 13.0f;

bool MarkerCenter(const GameObject& object, glm::vec2 origin, glm::vec2 size, glm::vec2& center)
{
    if (!object.LightActive() && !object.CameraActive())
        return false;
    const auto p = WorldPosition(object);
    glm::vec2 projected;
    float depth;
    if (!renderer.Project({p.x, p.y, p.z}, projected, depth))
        return false;
    center = origin + projected * size;
    return true;
}

GameObject* PickMarker(glm::vec2 origin, glm::vec2 size, glm::vec2 mouse)
{
    const auto& objects = scene.GetObjects();
    for (auto it = objects.rbegin(); it != objects.rend(); ++it)
    {
        glm::vec2 center;
        if (MarkerCenter(**it, origin, size, center) && glm::distance(center, mouse) <= markerRadius)
            return it->get();
    }
    return nullptr;
}

void DrawCameraFrustum(ImDrawList& draw, const GameObject& camera, glm::vec2 origin,
    glm::vec2 size, bool selected)
{
    // Show a short slice of the Game view so the far plane doesn't fill the scene.
    const float distance = std::min(2.5f, camera.viewDistance);
    const auto eye = WorldPosition(camera);
    const glm::mat3 rotation(WorldRotation(&camera));
    const float halfHeight = distance * std::tan(glm::radians(camera.fieldOfView * 0.5f));
    const auto center = eye - rotation[2] * distance;
    const auto right = rotation[0] * (halfHeight * size.x / size.y);
    const auto up = rotation[1] * halfHeight;
    const glm::vec3 corners[] = {center - right + up, center + right + up,
        center + right - up, center - right - up};
    const auto color = ObjectIcons::Color(ObjectKind::Camera);
    auto edge = [&](glm::vec3 a, glm::vec3 b)
    {
        glm::vec2 from, to;
        if (renderer.ProjectSegment(a, b, from, to))
            draw.AddLine(ToImVec(origin + from * size), ToImVec(origin + to * size),
                selected ? color : ImGui::GetColorU32(color, 0.65f), selected ? 2.0f : 1.25f);
    };
    for (int i = 0; i < 4; ++i)
    {
        edge(eye, corners[i]);
        edge(corners[i], corners[(i + 1) % 4]);
    }
    const auto top = center + up;
    edge(top - right * 0.12f, top + up * 0.20f);
    edge(top + right * 0.12f, top + up * 0.20f);
}

void DrawSceneMarkers(ImDrawList& draw, glm::vec2 origin, glm::vec2 size, glm::vec2 mouse)
{
    for (const auto& item : scene.GetObjects())
    {
        if (item->CameraActive())
            DrawCameraFrustum(draw, *item, origin, size, hierarchy.selected.count(item.get()) != 0);
        glm::vec2 center;
        if (!MarkerCenter(*item, origin, size, center))
            continue;
        const auto markerKind = item->CameraActive() ? ObjectKind::Camera : item->kind;
        const auto color = ObjectIcons::Color(markerKind);
        const auto p = WorldPosition(*item);
        const auto rotation = glm::mat3(WorldRotation(item.get()));
        glm::vec2 projected;
        float depth;
        if (item->LightActive() && item->kind != ObjectKind::Point &&
            renderer.Project(glm::vec3(p.x,p.y,p.z) - rotation[2], projected, depth))
            draw.AddLine(ToImVec(center), ToImVec(origin + projected * size), color, 2);
        const auto point = ToImVec(center);
        draw.AddCircleFilled(point, markerRadius, IM_COL32(18, 23, 33, 245), 24);
        const bool hovered = glm::distance(center, mouse) <= markerRadius;
        if (hierarchy.selected.count(item.get()) || hovered)
            draw.AddCircle(point, markerRadius, color, 24, 1.5f);
        ObjectIcons::Draw(draw, point, 18, markerKind, item->primitive);
        if (hovered)
            ImGui::SetTooltip("%s", item->name.c_str());
    }
}

void DrawSceneViewport(GLFWwindow* window, float deltaTime,
    const glm::vec2& position, const glm::vec2& size)
{
    BeginPanel("Scene", position, size, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    DrawSceneTools(gizmo);
    static SceneDisplay display;
    sceneDirty |= DrawSceneDisplay(display, viewportQuality);
    const ImVec2 area = ImGui::GetContentRegionAvail();
    const ImVec2 topLeft = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("Scene viewport", area,
        ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    const bool hovered = ImGui::IsItemHovered();
    const auto dropped = project.AcceptSceneDrop();
    const glm::vec2 origin(topLeft.x, topLeft.y);
    const glm::vec2 viewportSize(area.x, area.y);
    const glm::vec2 end = origin + viewportSize;
    sceneMin = topLeft;
    sceneMax = ToImVec(end);
    const ImVec2 cursor = ImGui::GetMousePos();
    const glm::vec2 mouse(cursor.x, cursor.y);

    if (cameraCaptured && (!ImGui::IsMouseDown(ImGuiMouseButton_Right) ||
        !glfwGetWindowAttrib(window, GLFW_FOCUSED)))
        SetCameraCapture(window, false);
    if (hovered && !snapMove.Active() && !gizmo.IsDragging() && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
        SetCameraCapture(window, true);

    if (!ComponentInspector::Binding() && !cameraCaptured && !snapMove.Active() && !gizmo.IsDragging() && !ImGui::GetIO().WantTextInput)
    {
        if (ImGui::IsKeyPressed(ImGuiKey_Q, false))
            gizmo.SetTool(TransformTool::Hand);
        if (ImGui::IsKeyPressed(ImGuiKey_W, false))
            gizmo.SetTool(TransformTool::Move);
        if (ImGui::IsKeyPressed(ImGuiKey_E, false))
            gizmo.SetTool(TransformTool::Rotate);
        if (ImGui::IsKeyPressed(ImGuiKey_R, false))
            gizmo.SetTool(TransformTool::Scale);
    }

    static float previousAspect = 0.0f;
    const float aspect = area.x / area.y;
    const bool navigated = (HandleCamera(window, deltaTime) || PanCamera(area.y));
    if (navigated || cameraReframed || aspect != previousAspect)
    {
        renderer.SetView(aspect, cameraPosition, cameraYaw, cameraPitch);
        previousAspect = aspect;
        cameraReframed = false;
        sceneDirty = true;
    }

    if (!dropped.empty())
    {
        const SceneRay ray = renderer.Ray((mouse - origin) / viewportSize);
        PlaceAsset(dropped, nullptr, &ray);
    }

    const bool windowFocused = glfwGetWindowAttrib(window, GLFW_FOCUSED);
    if (gizmo.IsDragging() && !windowFocused)
        gizmo.EndDrag();

    const auto& input = ImGui::GetIO();
    const bool leftClick = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    canvas.Layout(scene, topLeft, area);
    auto* widget = hovered && !cameraCaptured ? canvas.Hit(cursor) : nullptr;
    const bool editUI = gizmo.GetTool() != TransformTool::Hand &&
        !snapMove.Active() && !gizmo.IsDragging();
    if (editUI && widget && leftClick)
        SelectObject(widget);
    canvas.Interact(widget, selectedObject, leftClick && editUI);

    if (selectedObject && selectedObject->HasTransform() && !selectedObject->ui && !snapMove.Active() && !gizmo.IsDragging() && !cameraCaptured &&
        windowFocused && !input.WantTextInput && !input.KeyCtrl && !input.KeyAlt &&
        !ImGui::IsAnyItemActive() && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) &&
        ImGui::IsKeyPressed(ImGuiKey_B, false))
    {
        gizmo.SetTool(TransformTool::Move);
        if (snapMove.Begin(scene, hierarchy, renderer) && hovered)
            snapMove.Grab(renderer.Ray((mouse - origin) / viewportSize));
    }

    if (snapMove.Active())
    {
        const bool cancel = !windowFocused || ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
            ImGui::IsMouseClicked(ImGuiMouseButton_Right);
        if (cancel)
        {
            snapMove.End(true);
            sceneDirty = true;
        }
        else
        {
            if (hovered && !snapMove.Tracking() && leftClick)
                snapMove.Grab(renderer.Ray((mouse - origin) / viewportSize));
            if (snapMove.Tracking() && hovered && (input.MouseDelta.x != 0 || input.MouseDelta.y != 0))
            {
                const SceneRay ray = renderer.Ray((mouse - origin) / viewportSize);
                if (snapMove.Update(renderer, ray, viewportSize))
                    sceneDirty = true;
            }
            if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
                (snapMove.Tracking() && ImGui::IsMouseReleased(ImGuiMouseButton_Left)))
                snapMove.End(false);
        }
    }
    else if (editUI && !widget && hovered && !cameraCaptured && leftClick)
    {
        const auto& io = ImGui::GetIO();
        if (selectedObject && selectedObject->HasTransform() && !selectedObject->ui && !io.KeyCtrl && !io.KeyShift)
        {
            gizmo.UpdateGeometry(renderer, *selectedObject, origin, viewportSize);
            if (gizmo.BeginDrag(renderer, *selectedObject, mouse))
                dragSelection.Capture(hierarchy, selectedObject->position, selectedObject->rotation, selectedObject->scale);
        }
        if (!gizmo.IsDragging())
        {
            auto* picked = display.icons ? PickMarker(origin, viewportSize, mouse) : nullptr;
            if (!picked)
                picked = PickObject(renderer.Ray((mouse - origin) / viewportSize));
            if (picked || (!io.KeyCtrl && !io.KeyShift))
                SelectObject(picked, io.KeyCtrl, io.KeyShift);
        }
    }

    if (selectedObject && gizmo.IsDragging())
    {
        if (gizmo.ApplyDrag(renderer, *selectedObject, mouse))
        {
            dragSelection.Apply(*selectedObject);
            sceneDirty = true;
        }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
            gizmo.EndDrag();
    }

    const QualitySetting& quality = qualitySettings[viewportQuality];
    const ImVec2 pixelScale = ImGui::GetIO().DisplayFramebufferScale;
    const glm::vec2 pixels = viewportSize * glm::vec2(pixelScale.x, pixelScale.y);
    const auto resolution = quality.Resolution(pixels);
    const int renderWidth = resolution.x;
    const int renderHeight = resolution.y;

    static int lastRenderWidth = 0;
    static int lastRenderHeight = 0;
    static bool sceneAvailable = false;
    if (sceneDirty || renderWidth != lastRenderWidth || renderHeight != lastRenderHeight)
    {
        sceneAvailable = renderer.BeginScene(renderWidth, renderHeight);
        if (sceneAvailable)
        {
            renderer.DrawGrid();
            renderer.SetLights(scene, display.shadows ? quality.shadowSize : 0);
            std::vector<GameObject*> outlines;
            for (const auto& object : scene.GetObjects())
            {
                const bool selected = hierarchy.selected.count(object.get());
                renderer.DrawObject(*object, selected);
                if ((selected || display.allColliders) && object->ActiveCollider() != Collider::None)
                    outlines.push_back(object.get());
            }
            renderer.DrawColliders(outlines);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
        }
        lastRenderWidth = renderWidth;
        lastRenderHeight = renderHeight;
        sceneDirty = false;
    }

    ImDrawList& draw = *ImGui::GetWindowDrawList();
    draw.PushClipRect(topLeft, ToImVec(end), true);
    if (sceneAvailable)
    {
        draw.AddImage(static_cast<ImTextureID>(renderer.GetSceneTexture()), topLeft, ToImVec(end), {0, 1}, {1, 0});
        if (display.icons)
            DrawSceneMarkers(draw, origin, viewportSize, mouse);
        if (snapMove.Active())
        {
            glm::vec2 projected;
            float depth;
            if (snapMove.snapped && renderer.Project(snapMove.contact, projected, depth))
            {
                const auto point = ToImVec(origin + projected * viewportSize);
                draw.AddCircleFilled(point, 6, IM_COL32(24, 34, 43, 255));
                draw.AddCircle(point, 5, IM_COL32(96, 255, 193, 255), 16, 2);
            }
        }
        else if (selectedObject && selectedObject->HasTransform() && !selectedObject->ui && gizmo.GetTool() != TransformTool::Hand)
        {
            gizmo.UpdateGeometry(renderer, *selectedObject, origin, viewportSize);
            gizmo.Draw(draw, mouse, hovered && !cameraCaptured);
        }

        canvas.Draw(draw, selectedObject, cursor);
    }
    else
        ImGui::SetItemTooltip("The scene render target could not be created. Try a lower viewport quality.");
    draw.PopClipRect();
    ImGui::End();
}

void DrawEditor(GLFWwindow* window, float deltaTime)
{
    if (snapMove.Active() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
        !ImGui::IsMouseHoveringRect(sceneMin, sceneMax, false))
    {
        snapMove.End(true);
        sceneDirty = true;
    }
    if (!gizmo.IsDragging() && !snapMove.Active() && !ImGui::IsAnyItemActive() &&
        !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup))
        project.UpdateImports();
    ComponentInspector::PollBinding(window, selectedObject);
    HandleObjectShortcuts();
    DrawMenu(window);
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    constexpr float gap = 8.0f;
    const glm::vec2 start(viewport->WorkPos.x + gap, viewport->WorkPos.y + gap);
    const float width = viewport->WorkSize.x;
    const float hierarchyWidth = std::clamp(width * 0.18f, 156.0f, 224.0f);
    const float inspectorWidth = std::clamp(width * 0.22f, 224.0f, 300.0f);
    const float sceneWidth = width - hierarchyWidth - inspectorWidth - gap * 4.0f;
    const float panelHeight = viewport->WorkSize.y - gap * 2.0f;
    const float projectHeight = std::clamp(panelHeight * 0.31f, std::max(project.MinimumHeight(), 168.0f), 280.0f);
    const float upperHeight = panelHeight - projectHeight - gap;
    DrawHierarchy(start, {hierarchyWidth, upperHeight});
    DrawInspector({start.x + hierarchyWidth + sceneWidth + gap * 2.0f, start.y}, {inspectorWidth, panelHeight});
    DrawSceneViewport(window, deltaTime, {start.x + hierarchyWidth + gap, start.y}, {sceneWidth, upperHeight});
    BeginPanel("Project Window", {start.x, start.y + upperHeight + gap},
        {hierarchyWidth + sceneWidth + gap, projectHeight}, ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoScrollbar);
    project.Draw();
    ImGui::End();

}

void ReportGlfwError(int, const char* description)
{
    std::fprintf(stderr, "GLFW: %s\n", description);
}
}

int main()
{
    glfwSetErrorCallback(ReportGlfwError);
    if (!glfwInit())
        return 1;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
    glfwWindowHint(GLFW_SAMPLES, 0);

    GLFWwindow* window = glfwCreateWindow(1120, 720, "mestEngine", nullptr, nullptr);
    if (!window)
    {
        glfwTerminate();
        return 1;
    }
    glfwSetWindowSizeLimits(window, 760, 460, GLFW_DONT_CARE, GLFW_DONT_CARE);
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    glewExperimental = GL_TRUE;
    if (glewInit() != GLEW_OK || !GLEW_VERSION_3_0)
    {
        std::fprintf(stderr, "mestEngine requires an OpenGL 3.0 graphics driver.\n");
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }
    glGetError();

    if (!renderer.Initialize())
    {
        renderer.Shutdown();
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }

    const HRESULT comStatus = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;
    ApplyEditorStyle();
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 130");
    glfwSetDropCallback(window, [](GLFWwindow* target, int count, const char** paths)
    {
        double x, y;
        glfwGetCursorPos(target, &x, &y);
        if (ComponentInspector::DropTexture(x, y, count, paths, scene, project, sceneDirty))
            return;
        const bool overHierarchy = x >= hierarchyMin.x && x < hierarchyMax.x &&
            y >= hierarchyMin.y && y < hierarchyMax.y;
        ProjectPanel::Placement onModel;
        if (overHierarchy)
            onModel = [](const auto& path, auto model)
            {
                if (IsImageFile(path))
                    AssignImage(path, nullptr, nullptr);
                else
                    FinishPlacement(path, std::move(model), 0, std::nullopt);
            };
        project.Import(count, paths, onModel);
    });

    SelectObject(scene.CreateObject("Cube"));
    double previousTime = glfwGetTime();
    while (!glfwWindowShouldClose(window))
    {
        glfwPollEvents();
        game.CheckClose(window);
        int displayWidth, displayHeight;
        glfwGetFramebufferSize(window, &displayWidth, &displayHeight);
        if (glfwGetWindowAttrib(window, GLFW_ICONIFIED) || displayWidth == 0 || displayHeight == 0)
        {
            SetCameraCapture(window, false);
            gizmo.EndDrag();
            if (snapMove.Active())
            {
                snapMove.End(true);
                sceneDirty = true;
            }
            game.Draw(window, qualitySettings[viewportQuality], 1.0f / 30);
            glfwWaitEventsTimeout(game.Running() ? 1.0 / 30 : 0.25);
            continue;
        }

        const double frameStart = glfwGetTime();
        const float deltaTime = std::min(static_cast<float>(frameStart - previousTime), 0.05f);
        previousTime = frameStart;
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        DrawEditor(window, deltaTime);
        ImGui::Render();

        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, displayWidth, displayHeight);
        glClearColor(0.061f, 0.075f, 0.101f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window);
        game.Draw(window, qualitySettings[viewportQuality], deltaTime);

        if ((!game.Running() || game.Paused()) && !cameraCaptured && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
            glfwWaitEventsTimeout(0.05);
        if (viewportQuality == Low)
        {
            double remaining = frameStart + 1.0 / 30.0 - glfwGetTime();
            while (remaining > 0.0 && !glfwWindowShouldClose(window))
            {
                glfwWaitEventsTimeout(remaining);
                remaining = frameStart + 1.0 / 30.0 - glfwGetTime();
            }
        }
    }

    game.Stop(window);
    scene.GetObjects().clear();
    if (SUCCEEDED(comStatus))
        CoUninitialize();
    renderer.Shutdown();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
