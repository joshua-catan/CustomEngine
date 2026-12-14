#include "ComponentInspector.h"
#include "ObjectIcons.h"
#include "ProjectPanel.h"
#include "engine/ImageTexture.h"
#include "engine/Gameplay.h"
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <algorithm>


namespace ComponentInspector
{
namespace
{
struct TextureTarget
{
    ImVec2 min{}, max{};
    int objectId = 0;
    int errorId = 0;
    std::string error;

    void Reject(int id, const char* reason)
    {
        errorId = id;
        error = reason;
    }
};
TextureTarget textureTarget;

bool AssignTexture(GameObject& object, ProjectPanel& project, const std::filesystem::path& path)
{
    if (!object.material)
        return false;
    if (!IsMaterialImage(path))
    {
        textureTarget.Reject(object.id, "Use a PNG or JPEG image.");
        return false;
    }
    // Share an existing upload across objects without keeping unused images alive.
    struct CachedTexture
    {
        std::weak_ptr<ImageTexture> texture;
        std::filesystem::file_time_type modified;
    };
    static std::vector<CachedTexture> cache;
    cache.erase(std::remove_if(cache.begin(), cache.end(),
        [](const auto& entry) { return entry.texture.expired(); }), cache.end());
    std::error_code error;
    const auto modified = std::filesystem::last_write_time(path, error);
    if (!error)
        for (const auto& entry : cache)
        {
            auto existing = entry.texture.lock();
            if (existing && *existing->source == path && entry.modified == modified)
            {
                object.material->texture = std::move(existing);
                textureTarget.errorId = 0;
                return true;
            }
        }
    auto texture = LoadImageTexture(path, true);
    if (!texture)
    {
        textureTarget.Reject(object.id, "Cannot read this file as PNG or JPEG.");
        return false;
    }
    texture->source = project.Reference(path);
    if (!error) cache.push_back({texture,modified});
    object.material->texture = std::move(texture);
    textureTarget.errorId = 0;
    return true;
}

bool DrawTextureSlot(GameObject& object, ProjectPanel& project)
{
    auto& texture = object.material->texture;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Texture");
    bool changed = false;
    if (texture)
    {
        ImGui::SameLine();
        if (ImGui::SmallButton("Clear##texture"))
        {
            texture.reset();
            textureTarget.errorId = 0;
            changed = true;
        }
    }
    const auto start = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##texture", {ImGui::GetContentRegionAvail().x, 40});
    const auto end = ImGui::GetItemRectMax();
    if (ImGui::IsItemVisible())
    {
        auto& draw = *ImGui::GetWindowDrawList();
        const auto lo = draw.GetClipRectMin(), hi = draw.GetClipRectMax();
        textureTarget.min = {std::max(start.x,lo.x), std::max(start.y,lo.y)};
        textureTarget.max = {std::min(end.x,hi.x), std::min(end.y,hi.y)};
        textureTarget.objectId = object.id;
        const auto file = project.AcceptSceneDrop();
        if (!file.empty())
            changed |= AssignTexture(object, project, file);
        const bool hover = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
        draw.AddRectFilled(start,end,ImGui::GetColorU32(ImGuiCol_FrameBg),4);
        draw.AddRect(start,end,hover ? IM_COL32(112,172,247,255) : IM_COL32(60,76,99,255),4);
        const float textY = start.y + (40 - ImGui::GetFontSize()) * .5f;
        if (texture)
        {
            const float w = std::min(32.f, 32.f * texture->aspect);
            const float h = std::min(32.f, 32.f / texture->aspect);
            draw.AddImage(static_cast<ImTextureID>(texture->id),
                {start.x+20-w/2,start.y+20-h/2},{start.x+20+w/2,start.y+20+h/2});
            const auto name = texture->source ? texture->source->filename().u8string() : "Texture";
            draw.PushClipRect(start,{end.x-5,end.y},true);
            draw.AddText({start.x+44,textY},ImGui::GetColorU32(ImGuiCol_Text),name.c_str());
            draw.PopClipRect();
            ImGui::SetItemTooltip("%s", name.c_str());
        }
        else
            draw.AddText({start.x+8,textY},ImGui::GetColorU32(ImGuiCol_TextDisabled),"Drop PNG or JPEG");
    }
    if (textureTarget.errorId == object.id)
    {
        ImGui::PushStyleColor(ImGuiCol_Text,IM_COL32(255,170,130,255));
        ImGui::TextWrapped("%s",textureTarget.error.c_str());
        ImGui::PopStyleColor();
    }
    return changed;
}

int bindingObject = 0;
int bindingAction = -1;
bool consumed = false;

std::string KeyLabel(int key)
{
    if (key >= GLFW_KEY_A && key <= GLFW_KEY_Z)
        return std::string(1, char(key));
    switch (key)
    {
    case GLFW_KEY_UP: return "Up";
    case GLFW_KEY_DOWN: return "Down";
    case GLFW_KEY_LEFT: return "Left";
    case GLFW_KEY_RIGHT: return "Right";
    case GLFW_KEY_SPACE: return "Space";
    case GLFW_KEY_LEFT_SHIFT: return "L Shift";
    case GLFW_KEY_LEFT_CONTROL: return "L Ctrl";
    case GLFW_KEY_ENTER: return "Enter";
    case GLFW_KEY_TAB: return "Tab";
    }
    if (auto* name = glfwGetKeyName(key, 0))
        return name;
    return "Key " + std::to_string(key);
}

bool Field(const char* label, float& value, float step, float low, float high)
{
    ImGui::PushID(label);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(ImGui::GetStyle().WindowPadding.x + ImGui::CalcTextSize("Sensitivity").x + 8);
    ImGui::SetNextItemWidth(-1);
    const bool changed = ImGui::DragFloat("##value", &value, step, low, high, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    ImGui::PopID();
    return changed;
}

void ObjectField(const char* label, Scene& scene, int& id, int excluded, bool body = false)
{
    ImGui::PushID(label);
    ImGui::TextUnformatted(label);
    const auto valid = [&](const GameObject& item) {
        return !item.ui && item.id != excluded && (!body || !item.HasCamera());
    };
    const auto* target = scene.Find(id);
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##object", target ? target->name.c_str() : "None"))
    {
        if (ImGui::Selectable("None", !target))
            id = 0;
        for (const auto& item : scene.GetObjects())
        {
            if (!valid(*item))
                continue;
            ImGui::PushID(item->id);
            if (ImGui::Selectable(item->name.c_str(), id == item->id))
                id = item->id;
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    if (ImGui::BeginDragDropTarget())
    {
        if (const auto* data = ImGui::AcceptDragDropPayload("HIERARCHY"))
        {
            auto* item = scene.Find(*static_cast<const int*>(data->Data));
            if (item && valid(*item))
                id = item->id;
        }
        ImGui::EndDragDropTarget();
    }
    ImGui::PopID();
}

void AddLook(GameObject& object, Scene& scene)
{
    auto& look = object.look.emplace();
    GameObject* view = &object;
    if (object.player && !object.HasCamera())
    {
        for (const auto& child : scene.GetObjects())
            if (child->HasCamera() && child->HasAncestor(&object))
            {
                view = child.get();
                break;
            }
        look.body = object.id;
        if (view != &object)
            look.view = view->id;
        return;
    }
    look.view = object.id;
    if (object.parent && !object.parent->HasCamera())
        look.body = object.parent->id;
    for (auto* parent = object.parent; parent; parent = parent->parent)
        if (parent->player && !parent->HasCamera())
        {
            look.body = parent->id;
            break;
        }
}

void ComponentIcon(ImDrawList& draw, ImVec2 c, Component type, ObjectKind kind, Primitive primitive, Collider shape)
{
    const auto blue = IM_COL32(125,202,255,255);
    const auto green = IM_COL32(106,230,177,255);
    const auto gold = IM_COL32(255,204,110,255);
    const auto purple = IM_COL32(200,164,255,255);
    const auto p = [c](float x,float y) { return ImVec2(c.x+x,c.y+y); };
    switch (type)
    {
    case Component::Transform:
        ObjectIcons::Draw(draw,c,15,ObjectKind::Spatial,Primitive::Empty);
        break;
    case Component::Light:
    case Component::UI:
        ObjectIcons::Draw(draw,c,15,kind,primitive);
        break;
    case Component::Camera:
        ObjectIcons::Draw(draw,c,15,ObjectKind::Camera,Primitive::Empty);
        break;
    case Component::Collider:
        if (shape == Collider::Capsule)
        {
            draw.AddRect(p(-5,-7),p(5,7),green,5,1.5f);
            draw.AddEllipse(c,{5,2},green,0,14,1);
        }
        else if (shape == Collider::Mesh)
        {
            draw.AddTriangle(p(-7,5),p(0,-7),p(7,5),green,1.5f);
            for (const auto point : {p(-7,5),p(0,-7),p(7,5)})
                draw.AddLine(p(0,1),point,green,1);
        }
        else
        {
            draw.AddRect(p(-6,-6),p(6,6),green,2,1.5f);
            draw.AddRect(p(-3,-3),p(3,3),green,1,1);
        }
        break;
    case Component::RigidBody:
        draw.AddCircle(p(0,-4),2.5f,gold,14,1.5f);
        draw.AddQuadFilled(p(-4,-2),p(4,-2),p(7,6),p(-7,6),gold);
        break;
    case Component::Player:
        draw.AddCircleFilled(p(0,-5),2.6f,green,16);
        draw.AddLine(p(-6,-1),p(6,-1),green,1.8f);
        draw.AddLine(p(0,-1),p(0,2),green,2);
        for (float side : {-1.f,1.f})
            draw.AddLine(p(0,2),p(side*4,7),green,1.8f);
        break;
    case Component::Look:
        draw.AddEllipse(c,{7,4.5f},blue,0,20,1.5f);
        draw.AddCircleFilled(c,2.3f,blue,12);
        break;
    case Component::Material:
        draw.AddCircleFilled(c,7,purple,20);
        draw.AddCircleFilled(p(-2,-2),3,IM_COL32(245,231,255,255),16);
        draw.AddLine(p(1,4),p(4,1),IM_COL32(116,76,167,255),1.6f);
        break;
    case Component::Count: break;
    }
}

bool ComponentMenuItem(Component type, const char* name, bool selected = false, bool enabled = true, Collider shape = Collider::None)
{
    const auto start = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::MenuItem((std::string("   ") + name).c_str(), nullptr, selected, enabled);
    ComponentIcon(*ImGui::GetWindowDrawList(), {start.x+8, start.y+ImGui::GetTextLineHeight()/2},
        type, ObjectKind::Spatial, Primitive::Empty, shape);
    return clicked;
}

bool AddMenu(GameObject& object, Scene& scene)
{
    if (!ImGui::BeginPopupContextWindow("Add component", ImGuiPopupFlags_MouseButtonRight))
        return false;
    ImGui::TextDisabled("Add component");
    ImGui::Separator();
    bool added = true;
    if (!object.transform && ComponentMenuItem(Component::Transform, "Transform"))
        object.transform = true;
    else if (ComponentMenuItem(Component::Material, "Material", false,
        !object.material && object.primitive != Primitive::Empty))
        object.material.emplace();
    else if (ComponentMenuItem(Component::Collider, "Box Collider", object.collider == Collider::Box, true, Collider::Box))
        object.collider = Collider::Box;
    else if (ComponentMenuItem(Component::Collider, "Mesh Collider", object.collider == Collider::Mesh, object.primitive != Primitive::Empty, Collider::Mesh))
        object.collider = Collider::Mesh;
    else if (ComponentMenuItem(Component::Collider, "Capsule Collider", object.collider == Collider::Capsule, true, Collider::Capsule))
        object.collider = Collider::Capsule;
    else if (ComponentMenuItem(Component::RigidBody, "Rigid Body", false, !object.rigidBody))
        object.rigidBody.emplace();
    else if (ComponentMenuItem(Component::Camera, "Camera", false, !object.HasCamera()))
    {
        object.camera = true;
        if (!scene.mainCamera)
            scene.mainCamera = object.id;
    }
    else if (ComponentMenuItem(Component::Player, "Player Controller", false, !object.player))
    {
        object.player.emplace();
        if (!object.rigidBody)
            object.rigidBody.emplace().mass = 75;
        object.collider = Collider::Capsule;
    }
    else if (ComponentMenuItem(Component::Look, "Look Controller", false, !object.look))
        AddLook(object, scene);
    else
        added = false;
    ImGui::EndPopup();
    return added;
}
}

void ResetTextureTarget()
{
    textureTarget.objectId = 0;
}

bool DropTexture(double x, double y, int count, const char** paths, Scene& scene, ProjectPanel& project, bool& dirty)
{
    const int id = textureTarget.objectId;
    if (!id || x < textureTarget.min.x || y < textureTarget.min.y ||
        x >= textureTarget.max.x || y >= textureTarget.max.y)
        return false;
    if (count != 1 || !IsMaterialImage(std::filesystem::u8path(paths[0])))
    {
        textureTarget.Reject(id, "Drop one PNG or JPEG image.");
        return true;
    }
    // The import can finish after selection changes or the original object is deleted.
    project.Import(count, paths, [id, &scene, &project, &dirty](const auto& path, auto)
    {
        if (auto* object = scene.Find(id))
            dirty |= AssignTexture(*object, project, path);
    });
    return true;
}

bool Header(GameObject& object, Scene& scene, Component type, const char* name, bool& changed)
{
    ImGui::PushID(static_cast<int>(type));
    const auto key = ImGui::GetID("expanded");
    auto* storage = ImGui::GetStateStorage();
    bool expanded = storage->GetBool(key, true);
    const float height = ImGui::GetFrameHeight() + 3;
    const float width = ImGui::GetContentRegionAvail().x;
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const float middle = start.y + height * .5f;
    if (ImGui::InvisibleButton("##expand", {width - height, height}))
    {
        expanded = !expanded;
        storage->SetBool(key, expanded);
    }
    const bool enabled = object.Enabled(type);
    auto& draw = *ImGui::GetWindowDrawList();
    const auto tint = ImGui::GetColorU32(enabled ? ImGuiCol_Text : ImGuiCol_TextDisabled);
    draw.AddRectFilled(start, {start.x + width, start.y + height},
        ImGui::IsItemHovered() ? IM_COL32(49,63,84,255) : IM_COL32(36,46,63,255), 4);
    const float x = start.x + 9;
    if (expanded && enabled)
        draw.AddTriangleFilled({x-4,middle-2}, {x+4,middle-2}, {x,middle+3}, tint);
    else
        draw.AddTriangleFilled({x-4,middle+2}, {x,middle-3}, {x+4,middle+2}, tint);
    draw.PushClipRect(start, {start.x + width - height, start.y + height}, true);
    ComponentIcon(draw, {x+16,middle}, type, object.kind, object.primitive, object.collider);
    const float available = width - height - 36;
    const float fontSize = ImGui::GetFontSize() * std::min(1.f, available / ImGui::CalcTextSize(name).x);
    draw.AddText(ImGui::GetFont(), fontSize, {start.x+36, middle - fontSize*.5f}, tint, name);
    draw.PopClipRect();
    if (!enabled)
        ImGui::SetItemTooltip("Disabled");
    ImGui::SameLine(0, 0);
    if (ImGui::InvisibleButton("##options", {height,height}))
        ImGui::OpenPopup("Actions");
    const auto dotColor = ImGui::IsItemHovered() ? IM_COL32_WHITE : IM_COL32(173,192,220,255);
    for (int i = -1; i <= 1; ++i)
        draw.AddCircleFilled({start.x + width - height * .5f + i * 5, middle}, 1.5f, dotColor, 8);
    bool deleted = false;
    if (ImGui::BeginPopup("Actions"))
    {
        if (ImGui::MenuItem(enabled ? "Disable" : "Enable"))
        {
            object.disabled.flip(static_cast<size_t>(type));
            storage->SetBool(key, true);
            changed = true;
        }
        if (ImGui::MenuItem("Delete"))
        {
            scene.RemoveComponent(object, type);
            storage->SetBool(key, true);
            deleted = changed = true;
        }
        ImGui::EndPopup();
    }
    ImGui::PopID();
    return !deleted && expanded && object.Enabled(type);
}

bool Binding() { return bindingAction >= 0 || consumed; }

void PollBinding(GLFWwindow* window, GameObject* selected)
{
    consumed = false;
    if (bindingAction < 0)
        return;
    if (!selected || selected->id != bindingObject || !selected->player || !selected->Enabled(Component::Player) ||
        ImGui::IsMouseClicked(0) || ImGui::IsMouseClicked(1) || glfwGetKey(window, GLFW_KEY_ESCAPE))
    {
        bindingAction = -1;
        return;
    }
    for (int key = GLFW_KEY_SPACE; key <= GLFW_KEY_LAST; ++key)
    {
        if (glfwGetKey(window, key) != GLFW_PRESS)
            continue;
        auto& keys = selected->player->keys;
        const auto existing = std::find(keys.begin(), keys.end(), key);
        if (existing != keys.end())
            std::swap(*existing, keys[bindingAction]);
        else
            keys[bindingAction] = key;
        consumed = true;
        bindingAction = -1;
        break;
    }
}

bool Draw(GameObject& object, Scene& scene, ProjectPanel& project)
{
    bool changed = AddMenu(object, scene);

    if (object.material && Header(object, scene, Component::Material, "Material", changed))
    {
        auto& material = *object.material;
        changed |= DrawTextureSlot(object, project);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Base color");
        ImGui::SameLine(108);
        ImGui::SetNextItemWidth(-1);
        changed |= ImGui::ColorEdit3("##baseColor", material.color, ImGuiColorEditFlags_NoInputs);
        const auto slider = [](const char* name, float& value)
        {
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(name);
            ImGui::SameLine(108);
            ImGui::PushID(name);
            ImGui::SetNextItemWidth(-1);
            const bool edited = ImGui::SliderFloat("##amount", &value, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::PopID();
            return edited;
        };
        changed |= slider("Metallic", material.metallic);
        changed |= slider("Smoothness", material.smoothness);
        changed |= ImGui::Checkbox("Cast shadows", &material.castShadows);
        changed |= ImGui::Checkbox("Receive shadows", &material.receiveShadows);
    }
    if (object.collider != Collider::None)
    {
        if (Header(object, scene, Component::Collider, "Collider", changed))
        {
            int shape = int(object.collider) - 1;
            const char* names[] = {"Box", "Mesh", "Capsule"};
            ImGui::SetNextItemWidth(-1);
            if (ImGui::BeginCombo("##shape", names[shape]))
            {
                for (int i = 0; i < 3; ++i)
                {
                    if (i == 1 && object.primitive == Primitive::Empty)
                        continue;
                    if (ImGui::Selectable(names[i], i == shape))
                    {
                        object.collider = Collider(i + 1);
                        changed = true;
                    }
                }
                ImGui::EndCombo();
            }
            if (object.collider == Collider::Box)
            {
                const auto size = BoxHalfSize(object) * 2.f;
                ImGui::TextDisabled("%.2f x %.2f x %.2f", size.x, size.y, size.z);
            }
            if (object.collider == Collider::Capsule)
            {
                changed |= Field("Height", object.capsuleHeight, .01f, object.capsuleRadius * 2, 100);
                changed |= Field("Radius", object.capsuleRadius, .01f, .01f, object.capsuleHeight * .5f);
            }
            if (object.collider == Collider::Mesh && object.BodyActive())
                ImGui::TextWrapped("Moving mesh colliders cost more than boxes.");
        }
    }
    if (object.rigidBody)
    {
        if (Header(object, scene, Component::RigidBody, "Rigid Body", changed))
        {
            auto& body = *object.rigidBody;
            Field("Mass (kg)", body.mass, 0.1f, 0.01f, 100000);
            ImGui::Checkbox("Gravity", &body.gravity);
            if (!object.PlayerActive())
                ImGui::Checkbox("Lock rotation", &body.lockRotation);
            if (object.ActiveCollider() == Collider::None)
                ImGui::TextWrapped("Add a collider for contact.");
        }
    }
    if (object.player)
    {
        if (Header(object, scene, Component::Player, "Player Controller", changed))
        {
            auto& player = *object.player;
            if (!object.BodyActive())
                ImGui::TextWrapped("Needs an active rigid body and transform.");
            Field("Walk speed", player.speed, .05f, 0, 100);
            const char* actions[] = {"Forward", "Backward", "Left", "Right"};
            for (int i = 0; i < 4; ++i)
            {
                ImGui::PushID(i);
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(actions[i]);
                ImGui::SameLine(ImGui::GetStyle().WindowPadding.x + ImGui::CalcTextSize("Sensitivity").x + 8);
                const bool waiting = bindingAction == i && bindingObject == object.id;
                const auto label = waiting ? "Press key" : KeyLabel(player.keys[i]);
                if (ImGui::Button(label.c_str(), {-1,0}))
                {
                    bindingObject = object.id;
                    bindingAction = i;
                }
                ImGui::PopID();
            }
        }
    }
    if (object.look)
    {
        if (Header(object, scene, Component::Look, "Look Controller", changed))
        {
            auto& look = *object.look;
            ObjectField("View", scene, look.view, look.body);
            ObjectField("Player body", scene, look.body, look.view, true);
            Field("Sensitivity", look.sensitivity, .005f, .01f, 3);
            Field("Pitch limit", look.pitchLimit, .5f, 1, 89);
            ImGui::Checkbox("Invert Y", &look.invertY);
        }
    }
    return changed;
}
}
