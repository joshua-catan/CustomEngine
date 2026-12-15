#include "EditorTheme.h"
#include "ComponentInspector.h"
#include "ObjectIcons.h"
#include "ProjectPanel.h"
#include "engine/ImageTexture.h"
#include "engine/Gameplay.h"
#include "engine/ScriptSource.h"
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
    bool image = false;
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
    if (object.kind == ObjectKind::Image && object.ui)
    {
        auto image = IsImageFile(path) ? LoadImageTexture(path) : nullptr;
        if (!image)
        {
            textureTarget.Reject(object.id, "Choose a valid image file.");
            return false;
        }
        object.asset = image->source = project.Reference(path);
        object.ui->image = std::move(image);
        textureTarget.errorId = 0;
        return true;
    }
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
    const bool image = object.kind == ObjectKind::Image && object.ui;
    auto& texture = image ? object.ui->image : object.material->texture;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(image ? "Source image" : "Texture");
    bool changed = false;
    if (texture)
    {
        ImGui::SameLine();
        if (ImGui::SmallButton("Clear##texture"))
        {
            texture.reset();
            if (image) object.asset.reset();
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
        textureTarget.image = image;
        const auto file = project.AcceptSceneDrop();
        if (!file.empty())
            changed |= AssignTexture(object, project, file);
        const bool hover = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
        draw.AddRectFilled(start,end,ImGui::GetColorU32(ImGuiCol_FrameBg),4);
        draw.AddRect(start,end,hover ? EditorTheme::Accent : EditorTheme::Hover,4);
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
        {
            const auto accent = EditorTheme::Icon;
            const auto p = [&](float x,float y) { return ImVec2(start.x+x,start.y+y); };
            draw.AddRect(p(8,10),p(32,30),accent,4,0,1.5f);
            draw.AddCircleFilled(p(15,16),2.5f,accent);
            draw.AddPolyline(std::array<ImVec2,5>{p(9,26),p(16,21),p(19,24),p(25,17),p(31,25)}.data(),
                5,accent,1.5f);
            draw.AddText(p(42,textY-start.y),ImGui::GetColorU32(ImGuiCol_TextDisabled),
                image ? "Drop image" : "Drop PNG or JPEG");
        }
    }
    if (textureTarget.errorId == object.id)
    {
        ImGui::PushStyleColor(ImGuiCol_Text,IM_COL32(255,170,130,255));
        ImGui::TextWrapped("%s",textureTarget.error.c_str());
        ImGui::PopStyleColor();
    }
    return changed;
}

bool SurfaceControls(float* color, bool alpha, float* tiling)
{
    bool changed = false;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(alpha ? "Tint" : "Base color");
    ImGui::SameLine(102);
    ImVec4 tint{color[0],color[1],color[2],alpha ? color[3] : 1.f};
    if (ImGui::ColorButton("##swatch",tint,alpha ? ImGuiColorEditFlags_AlphaPreviewHalf : ImGuiColorEditFlags_NoAlpha,
        {ImGui::GetContentRegionAvail().x,ImGui::GetFrameHeight()}))
        ImGui::OpenPopup("Color");
    if (ImGui::BeginPopup("Color"))
    {
        ImGui::SetNextItemWidth(212);
        changed |= alpha ? ImGui::ColorPicker4("##tint",color,ImGuiColorEditFlags_AlphaBar)
                         : ImGui::ColorPicker3("##base",color);
        ImGui::EndPopup();
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Tiling");
    ImGui::SameLine(78);
    const float width = (ImGui::GetContentRegionAvail().x-34)*.5f;
    for (int axis=0; axis<2; ++axis)
    {
        if (axis) ImGui::SameLine();
        ImGui::TextColored(axis ? ImVec4(.46f,.89f,.63f,1) : ImVec4(1,.52f,.51f,1),axis ? "Y" : "X");
        ImGui::SameLine(0,3);
        ImGui::SetNextItemWidth(width);
        changed |= ImGui::DragFloat(axis ? "##tileY" : "##tileX",tiling+axis,.025f,.1f,32.f,"%.2f",ImGuiSliderFlags_AlwaysClamp);
        ImGui::SetItemTooltip(axis ? "Vertical repeats" : "Horizontal repeats");
    }
    return changed;
}

int bindingObject = 0;
int bindingAction = -1;
Component bindingComponent = Component::Player;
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

void KeyField(GameObject& object, Component component, const char* action, int index, int key)
{
    ImGui::PushID(index);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(action);
    ImGui::SameLine(ImGui::GetStyle().WindowPadding.x + ImGui::CalcTextSize("Sensitivity").x + 8);
    const bool waiting = bindingAction == index && bindingObject == object.id && bindingComponent == component;
    const auto label = waiting ? "Press key" : KeyLabel(key);
    if (ImGui::Button(label.c_str(), {-1,0}))
    {
        bindingComponent = component;
        bindingObject = object.id;
        bindingAction = index;
    }
    ImGui::PopID();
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

void ObjectField(const char* label, Scene& scene, int& id, int excluded, bool body = false,
                 const char* fallback = "None", const GameObject* excludeTree = nullptr, const ScriptField* field = nullptr)
{
    ImGui::PushID(label);
    ImGui::TextUnformatted(label);
    const auto valid = [&](const GameObject& item) {
        if (field) return AcceptsScriptField(field->type,item);
        return !item.ui && item.id != excluded && (!body || !item.HasCamera()) &&
            (!excludeTree || (&item != excludeTree && !item.HasAncestor(excludeTree)));
    };
    const auto* target = scene.Find(id);
    if (field && target && !valid(*target)) target = nullptr;
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##object", target ? target->name.c_str() : (id ? "Missing" : fallback)))
    {
        if (ImGui::Selectable(fallback, id == 0))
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
        const auto* data = ImGui::GetDragDropPayload();
        if (data && data->IsDataType("HIERARCHY"))
        {
            auto* item = scene.Find(*static_cast<const int*>(data->Data));
            if (item && valid(*item))
            {
                if (ImGui::AcceptDragDropPayload("HIERARCHY")) id = item->id;
            }
            else if (field) ImGui::SetTooltip("Requires %s", ScriptTypeName(field->type));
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
    case Component::MeshRenderer:
        ObjectIcons::Draw(draw,c,15,ObjectKind::Spatial,Primitive::Cube);
        break;
    case Component::Script:
        draw.AddLine(p(-3,-4),p(-7,0),blue,1.5f);
        draw.AddLine(p(-7,0),p(-3,4),blue,1.5f);
        draw.AddLine(p(3,-4),p(7,0),blue,1.5f);
        draw.AddLine(p(7,0),p(3,4),blue,1.5f);
        draw.AddLine(p(1,-6),p(-1,6),green,1.5f);
        break;
    case Component::Raycast:
        draw.AddCircleFilled(p(-6,5), 2, blue);
        draw.AddLine(p(-5,4),p(5,-4),blue,1.5f);
        draw.AddCircle(p(5,-4),3,gold,12,1.5f);
        break;
    case Component::Pickable:
        draw.AddRect(p(-5,-7),p(5,2),gold,2);
        draw.AddPolyline(std::array<ImVec2,4>{p(-7,2),p(-5,6),p(5,6),p(7,2)}.data(),4,green,1.5f);
        break;
    case Component::Animator:
        draw.AddRect(p(-7,-6),p(7,6),purple,2);
        draw.AddTriangleFilled(p(-2,-4),p(4,0),p(-2,4),purple);
        break;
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
    const bool clicked = ImGui::MenuItem(ObjectIcons::MenuLabel(name).c_str(), nullptr, selected, enabled);
    ComponentIcon(*ImGui::GetWindowDrawList(), {start.x+8, start.y+ImGui::GetTextLineHeight()/2},
        type, ObjectKind::Spatial, Primitive::Empty, shape);
    return clicked;
}

bool AddMenu(GameObject& object, Scene& scene, ProjectPanel& project)
{
    if (!ImGui::BeginPopupContextWindow("Add component", ImGuiPopupFlags_MouseButtonRight))
        return false;
    ImGui::TextDisabled("Add component");
    ImGui::Separator();
    bool added = true;
    if (ComponentMenuItem(Component::Script, "New C++ Script"))
        added = object.AddScript(project.CreateScript());
    else if (object.ui)
        added = false;
    else if (!object.transform && ComponentMenuItem(Component::Transform, "Transform"))
        object.transform = true;
    else if (ComponentMenuItem(Component::MeshRenderer, "Mesh Renderer", false, !object.meshRenderer))
        object.meshRenderer.emplace();
    else if (ComponentMenuItem(Component::Pickable, "Pickable Object", false, !object.pickable))
        object.AddPickable();
    else if (ComponentMenuItem(Component::Raycast, "Raycast", false, !object.raycast))
        object.raycast.emplace();
    else if (ComponentMenuItem(Component::Animator, "Animator", false, !object.animator))
        object.animator.emplace();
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

bool ApplyMaterialImage(GameObject& object, ProjectPanel& project, const std::filesystem::path& path)
{
    if (object.ui || object.primitive == Primitive::Empty || !IsMaterialImage(path)) return false;
    const bool create = !object.material;
    if (create)
    {
        auto& surface = object.material.emplace();
        for (float& channel : surface.color) channel = 1.f;
    }
    if (!AssignTexture(object, project, path))
    {
        if (create) object.material.reset();
        return false;
    }
    object.disabled.reset(size_t(Component::Material));
    return true;
}

bool DrawImage(GameObject& object, ProjectPanel& project)
{
    bool changed = DrawTextureSlot(object,project);
    changed |= SurfaceControls(object.ui->color,true,object.ui->tiling);
    return changed;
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
    if (count != 1 || !(textureTarget.image ? IsImageFile(std::filesystem::u8path(paths[0]))
                                           : IsMaterialImage(std::filesystem::u8path(paths[0]))))
    {
        textureTarget.Reject(id, textureTarget.image ? "Drop one image file." : "Drop one PNG or JPEG image.");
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

Section::Section(GameObject& object, Scene& scene, Component type, const char* name, bool& changed, bool present, ScriptComponent* script)
{
    if (!present)
        return;
    visible = true;
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4);
    ImGui::PushID(static_cast<int>(type));
    const auto key = ImGui::GetID("expanded");
    auto* storage = ImGui::GetStateStorage();
    bool expanded = storage->GetBool(key, true);
    const float height = ImGui::GetFrameHeight() + 6;
    const float width = ImGui::GetContentRegionAvail().x;
    const ImVec2 start = ImGui::GetCursorScreenPos();
    left = start.x;
    top = start.y;
    right = left + width;
    headerBottom = top + height;
    const float middle = start.y + height * .5f;
    if (ImGui::InvisibleButton("##expand", {width - height, height}))
    {
        expanded = !expanded;
        storage->SetBool(key, expanded);
    }
    const bool enabled = script ? script->enabled : object.Enabled(type);
    auto& draw = *ImGui::GetWindowDrawList();
    const auto tint = ImGui::GetColorU32(enabled ? ImGuiCol_Text : ImGuiCol_TextDisabled);
    draw.AddRectFilled(start, {start.x + width, start.y + height},
        ImGui::IsItemHovered() ? EditorTheme::Hover : EditorTheme::Header, 3,
        expanded && enabled ? ImDrawFlags_RoundCornersTop : ImDrawFlags_RoundCornersAll);
    const float x = start.x + 9;
    if (expanded && enabled)
        draw.AddTriangleFilled({x-4,middle-2}, {x+4,middle-2}, {x,middle+3}, tint);
    else
        draw.AddTriangleFilled({x-2,middle-4}, {x+3,middle}, {x-2,middle+4}, tint);
    draw.PushClipRect(start, {start.x + width - height, start.y + height}, true);
    ComponentIcon(draw, {x+16,middle}, type, object.kind, object.primitive, object.collider);
    ImGui::PushFont(EditorTheme::headingFont, 0);
    const float available = width - height - 36;
    const float fontSize = ImGui::GetFontSize() * std::min(1.f, available / ImGui::CalcTextSize(name).x);
    draw.AddText(ImGui::GetFont(), fontSize, {start.x+36, middle - fontSize*.5f}, tint, name);
    if (!enabled && available > ImGui::CalcTextSize(name).x + 38)
        draw.AddText({right - height - 29, middle - fontSize*.5f}, tint, "Off");
    ImGui::PopFont();
    draw.PopClipRect();
    if (!enabled)
        ImGui::SetItemTooltip("Disabled");
    ImGui::SameLine(0, 0);
    if (ImGui::InvisibleButton("##options", {height,height}))
        ImGui::OpenPopup("Actions");
    const auto dotColor = ImGui::IsItemHovered() ? IM_COL32_WHITE : EditorTheme::Muted;
    for (int i = -1; i <= 1; ++i)
        draw.AddCircleFilled({start.x + width - height * .5f + i * 5, middle}, 1.5f, dotColor, 8);
    bool deleted = false;
    if (ImGui::BeginPopup("Actions"))
    {
        if (ImGui::MenuItem(enabled ? "Disable" : "Enable"))
        {
            if (script) script->enabled = !enabled;
            else object.disabled.flip(static_cast<size_t>(type));
            storage->SetBool(key, true);
            changed = true;
        }
        if (ImGui::MenuItem("Delete"))
        {
            if (script) script->file.reset();
            else scene.RemoveComponent(object, type);
            storage->SetBool(key, true);
            deleted = changed = true;
        }
        ImGui::EndPopup();
    }
    if (deleted || !expanded || !enabled || (script && !script->enabled))
        return;

    // A single padded cell keeps full-width controls inside the border
    // and lets the Inspector handle scrolling and context menus.
    ImGui::SetCursorScreenPos({left, headerBottom});
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {8, 6});
    open = ImGui::BeginTable("##body", 1, ImGuiTableFlags_NoSavedSettings | ImGuiTableFlags_PadOuterX);
    if (open)
    {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, EditorTheme::Section);
    }
    ImGui::PopStyleVar();
}

Section::~Section()
{
    if (!visible)
        return;
    auto& draw = *ImGui::GetWindowDrawList();
    float bottom = headerBottom;
    if (open)
    {
        ImGui::EndTable();
        bottom = ImGui::GetItemRectMax().y;
        draw.AddLine({left, headerBottom}, {right, headerBottom}, EditorTheme::Border);
    }
    draw.AddRect({left, top}, {right, bottom}, EditorTheme::Border, 3);
    ImGui::PopID();
}

bool Binding() { return bindingAction >= 0 || consumed; }

void PollBinding(GLFWwindow* window, GameObject* selected)
{
    consumed = false;
    if (bindingAction < 0)
        return;
    if (!selected || selected->id != bindingObject || !selected->Enabled(bindingComponent) ||
        (bindingComponent == Component::Player ? !selected->player : !selected->pickable) ||
        ImGui::IsMouseClicked(0) || ImGui::IsMouseClicked(1) || glfwGetKey(window, GLFW_KEY_ESCAPE))
    {
        bindingAction = -1;
        return;
    }
    for (int key = GLFW_KEY_SPACE; key <= GLFW_KEY_LAST; ++key)
    {
        if (glfwGetKey(window, key) != GLFW_PRESS)
            continue;
        const auto bind = [&](auto& keys) {
            const auto existing = std::find(keys.begin(), keys.end(), key);
            if (existing != keys.end())
                std::swap(*existing, keys[bindingAction]);
            else
                keys[bindingAction] = key;
        };
        if (bindingComponent == Component::Player) bind(selected->player->keys);
        else bind(selected->pickable->keys);
        consumed = true;
        bindingAction = -1;
        break;
    }
}

void DrawMeshRenderer(GameObject& object, Scene& scene, ProjectPanel& project, bool& dirty)
{
    Section section{object, scene, Component::MeshRenderer, "Mesh Renderer", dirty, object.meshRenderer.has_value()};
    if (!section) return;
    auto& settings = *object.meshRenderer;
    const auto assign = [&](Primitive primitive, std::shared_ptr<Model> model = {},
                            std::shared_ptr<std::filesystem::path> asset = {}) {
        object.primitive = primitive;
        object.model = std::move(model);
        object.asset = std::move(asset);
        dirty = true;
    };
    ImGui::TextDisabled("Mesh");
    const auto label = object.primitive == Primitive::Model && object.asset ? object.asset->filename().u8string() :
        std::string(object.primitive < Primitive::Count ? primitiveNames[size_t(object.primitive)] : "Drop mesh");
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##mesh", label.c_str()))
    {
        for (size_t i = 0; i < primitiveNames.size(); ++i)
            if (ImGui::Selectable(primitiveNames[i], object.primitive == Primitive(i)))
                assign(Primitive(i));
        ImGui::EndCombo();
    }
    ImGui::SetItemTooltip("Drop a model, Hierarchy mesh or PNG/JPEG texture");
    if (ImGui::BeginDragDropTarget())
    {
        if (auto* data = ImGui::AcceptDragDropPayload("HIERARCHY"))
        {
            auto* source = scene.Find(*static_cast<const int*>(data->Data));
            if (source && source->primitive != Primitive::Empty)
                assign(source->primitive, source->model, source->asset);
        }
        if (auto* data = ImGui::AcceptDragDropPayload("ASSET_FILE"))
        {
            const auto file = std::filesystem::u8path(static_cast<const char*>(data->Data));
            if (IsMaterialImage(file))
                dirty |= ApplyMaterialImage(object, project, file);
            else if (project.IsModel(file))
                project.Place(file, [id = object.id, &scene, &project, &dirty](const auto& path, auto model) {
                    auto* target = scene.Find(id);
                    if (!model || !target || !target->meshRenderer) return;
                    target->primitive = Primitive::Model;
                    target->model = std::move(model);
                    target->asset = project.Reference(path);
                    dirty = true;
                });
        }
        ImGui::EndDragDropTarget();
    }
    ImGui::TextDisabled("Cast shadows");
    const char* modes[] = {"On", "Off", "Shadows only"};
    int mode = int(settings.shadows);
    ImGui::SetNextItemWidth(-1);
    if (ImGui::Combo("##shadows", &mode, modes, 3))
    {
        settings.shadows = ShadowMode(mode);
        dirty = true;
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Opacity");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    dirty |= ImGui::SliderFloat("##opacity", &settings.opacity, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    dirty |= ImGui::Checkbox("Cull back faces", &settings.cullBackFaces);
}

struct FieldCache
{
    std::filesystem::file_time_type modified{};
    double nextCheck = 0;
    std::vector<ScriptField> fields;
    std::string error;
};

static const FieldCache& ScriptFields(const std::filesystem::path& file)
{
    static std::map<std::filesystem::path,FieldCache> cache;
    auto& entry = cache[file];
    const auto now = ImGui::GetTime();
    if (now < entry.nextCheck) return entry;
    entry.nextCheck = now + 0.3;
    std::error_code ec;
    const auto modified = std::filesystem::last_write_time(file,ec);
    if (ec)
    {
        entry.fields.clear();
        entry.error = "Script file unavailable";
    }
    else if (modified != entry.modified || !entry.error.empty())
    {
        try
        {
            entry.fields = ReadScript(file).fields;
            entry.modified = modified;
            entry.error.clear();
        }
        catch (const std::exception& e)
        {
            entry.fields.clear();
            entry.error = e.what();
        }
    }
    return entry;
}

bool DrawScripts(GameObject& object, Scene& scene, ProjectPanel& project)
{
    bool changed = object.ui && AddMenu(object, scene, project);
    for (auto& script : object.scripts)
    {
        ImGui::PushID(script.file.get());
        const auto title = script.file->stem().u8string();
        if (Section section{object,scene,Component::Script,title.c_str(),changed,true,&script})
        {
            if (ImGui::Button("Edit script", {-1,0})) project.EditScript(*script.file);
            ImGui::SetItemTooltip("%s", script.file->u8string().c_str());
            const auto& source = ScriptFields(*script.file);
            if (!source.error.empty()) ImGui::TextWrapped("%s",source.error.c_str());
            for (const auto& field : source.fields)
            {
                const auto found = script.references.find(field);
                const int previous = found == script.references.end() ? 0 : found->second;
                int id = previous;
                const auto label = field.name + " (" + ScriptTypeName(field.type) + ")";
                ObjectField(label.c_str(),scene,id,0,false,"None",nullptr,&field);
                if (id != previous)
                {
                    if (id) script.references[field] = id;
                    else script.references.erase(field);
                    changed = true;
                }
            }
        }
        ImGui::PopID();
    }
    if (changed)
        object.scripts.erase(std::remove_if(object.scripts.begin(),object.scripts.end(),
            [](const ScriptComponent& script){ return !script.file; }),object.scripts.end());
    return changed;
}

bool Draw(GameObject& object, Scene& scene, ProjectPanel& project)
{
    bool changed = AddMenu(object, scene, project);

    if (Section section{object, scene, Component::Material, "Material", changed, object.material.has_value()})
    {
        auto& material = *object.material;
        changed |= DrawTextureSlot(object, project);
        changed |= SurfaceControls(material.color,false,material.tiling);
        const auto slider = [](const char* name, float& value)
        {
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(name);
            ImGui::SameLine(102);
            ImGui::PushID(name);
            ImGui::SetNextItemWidth(-1);
            const bool edited = ImGui::SliderFloat("##amount", &value, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::PopID();
            return edited;
        };
        changed |= slider("Metallic", material.metallic);
        changed |= slider("Smoothness", material.smoothness);
        changed |= ImGui::Checkbox("Receive shadows", &material.receiveShadows);
    }
    if (Section section{object, scene, Component::Raycast, "Raycast", changed, object.raycast.has_value()})
    {
        auto& ray = *object.raycast;
        ObjectField("Origin", scene, ray.origin, 0, false, object.player ? "Player view" : "This object");
        Field("Distance", ray.distance, .05f, .01f, 10000.f);
        ImGui::Checkbox("Include meshes", &ray.includeMeshes);
        ImGui::SetItemTooltip("Also check visible meshes without colliders");
    }
    if (Section section{object, scene, Component::Pickable, "Pickable Object", changed, object.pickable.has_value()})
    {
        auto& pickup = *object.pickable;
        const int previous = pickup.target;
        ObjectField("Pickup target", scene, pickup.target, object.id, false, "This object");
        auto* target = pickup.target ? scene.Find(pickup.target) : &object;
        if (target && previous != pickup.target)
        {
            target->EnsurePickupPhysics();
            changed = true;
        }
        ObjectField("Hand transform", scene, pickup.hand, 0, false, "Player default", target);
        const auto* hand = scene.Find(pickup.hand);
        if (!target || target->player || !target->HasTransform())
            ImGui::TextWrapped("Choose an item with an active Transform.");
        else if (hand && (!hand->HasTransform() || hand == target || hand->HasAncestor(target)))
            ImGui::TextWrapped("Choose a hand outside the item's hierarchy.");
        ImGui::TextDisabled("Hold offset");
        float offset[] = {pickup.offset.x, pickup.offset.y, pickup.offset.z};
        ImGui::SetNextItemWidth(-1);
        if (ImGui::DragFloat3("##offset", offset, .01f, 0, 0, "%.2f"))
            pickup.offset = {offset[0],offset[1],offset[2]};
        const auto action = [&](const char* label, PickableObject::Action index) {
            KeyField(object, Component::Pickable, label, index, pickup.keys[index]);
        };
        action("Pick up", PickableObject::Pickup);
        action("Drop", PickableObject::Drop);
        ImGui::Checkbox("Manual equip", &pickup.manualEquip);
        if (pickup.manualEquip) action("Show / hide", PickableObject::Equip);
    }
    if (object.collider != Collider::None)
    {
        if (Section section{object, scene, Component::Collider, "Collider", changed})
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
        if (Section section{object, scene, Component::RigidBody, "Rigid Body", changed})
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
        if (Section section{object, scene, Component::Player, "Player Controller", changed})
        {
            auto& player = *object.player;
            if (!object.BodyActive())
                ImGui::TextWrapped("Needs an active rigid body and transform.");
            Field("Walk speed", player.speed, .05f, 0, 100);
            ObjectField("Hold Object", scene, player.holdObject, object.id);
            Field("Reach", player.reach, .05f, .1f, 100);
            const char* actions[] = {"Forward", "Backward", "Left", "Right"};
            for (int i = 0; i < int(player.keys.size()); ++i)
                KeyField(object, Component::Player, actions[i], i, player.keys[i]);
        }
    }
    if (object.look)
    {
        if (Section section{object, scene, Component::Look, "Look Controller", changed})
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
