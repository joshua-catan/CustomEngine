#include "CanvasEditor.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <unordered_map>

void CanvasEditor::SetPreview(bool enabled)
{
    preview = enabled;
    toggled.clear();
    pressed = 0;
}

void CanvasEditor::Layout(const Scene& scene, ImVec2 origin, ImVec2 size)
{
    items.clear();
    std::unordered_map<GameObject*, std::vector<GameObject*>> children;
    for (const auto& object : scene.GetObjects())
    {
        if (!object->ui)
            continue;
        auto* parent = object->parent;
        while (parent && !parent->ui)
            parent = parent->parent;
        children[object->IsWidget() ? parent : nullptr].push_back(object.get());
    }

    const auto append = [&](auto&& self, GameObject* parent, ImVec2 center, ImVec2 scale) -> void
    {
        const auto found = children.find(parent);
        if (found == children.end())
            return;
        for (GameObject* object : found->second)
        {
            const auto& ui = *object->ui;
            const bool visible = toggled.count(object->id) ? !ui.visible : ui.visible;
            if (!visible || !object->Enabled(Component::UI))
                continue;
            if (object->kind == ObjectKind::Canvas)
            {
                const float factor = std::min(size.x / ui.size[0], size.y / ui.size[1]);
                self(self, object, center, {factor, factor});
                continue;
            }
            const ImVec2 position(center.x + ui.offset[0] * scale.x, center.y + ui.offset[1] * scale.y);
            const ImVec2 half(ui.size[0] * scale.x / 2, ui.size[1] * scale.y / 2);
            items.push_back({object, position, half, scale});
            self(self, object, position, scale);
        }
    };
    append(append, nullptr, {origin.x + size.x / 2, origin.y + size.y / 2}, {1,1});
}

GameObject* CanvasEditor::Hit(ImVec2 mouse) const
{
    for (auto it = items.rbegin(); it != items.rend(); ++it)
    {
        if (preview && it->object->kind != ObjectKind::Button)
            continue;
        if (std::abs(mouse.x - it->center.x) <= it->half.x &&
            std::abs(mouse.y - it->center.y) <= it->half.y)
            return it->object;
    }
    return nullptr;
}

void CanvasEditor::Interact(GameObject* hit, GameObject* selected, bool clicked)
{
    if (clicked)
        pressed = hit ? hit->id : 0;
    if (!pressed)
        return;
    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
    {
        if (preview && hit && hit->id == pressed && hit->ui->toggleTarget)
        {
            const int target = hit->ui->toggleTarget;
            if (!toggled.erase(target))
                toggled.insert(target);
        }
        pressed = 0;
    }
    else if (!preview && selected && selected->id == pressed && ImGui::IsMouseDragging(0))
    {
        for (const auto& item : items)
            if (item.object == selected)
            {
                const auto delta = ImGui::GetIO().MouseDelta;
                selected->ui->offset[0] += delta.x / item.scale.x;
                selected->ui->offset[1] += delta.y / item.scale.y;
                break;
            }
    }
}

void CanvasEditor::Draw(ImDrawList& draw, GameObject* selected, ImVec2 mouse) const
{
    const auto* hovered = Hit(mouse);
    for (const auto& item : items)
    {
        const auto& object = *item.object;
        const auto& ui = *object.ui;
        const ImVec2 a(item.center.x - item.half.x, item.center.y - item.half.y);
        const ImVec2 b(item.center.x + item.half.x, item.center.y + item.half.y);
        ImVec4 color(ui.color[0], ui.color[1], ui.color[2], ui.color[3]);
        if (preview && hovered == &object)
        {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            const float brightness = pressed == object.id ? 0.7f : 1.25f;
            color.x *= brightness;
            color.y *= brightness;
            color.z *= brightness;
        }
        const ImU32 tint = ImGui::ColorConvertFloat4ToU32(color);
        if (object.kind == ObjectKind::Image && ui.image)
        {
            // ImGui can override texture wrap with a clamp sampler. Batch tiles under one texture.
            const float nx = std::clamp(ui.tiling[0], .1f, 32.f);
            const float ny = std::clamp(ui.tiling[1], .1f, 32.f);
            const int cols = int(std::ceil(nx)), rows = int(std::ceil(ny));
            const float w = (b.x-a.x)/nx, h = (b.y-a.y)/ny;
            draw.PushTexture(static_cast<ImTextureID>(ui.image->id));
            draw.PrimReserve(cols*rows*6,cols*rows*4);
            for (int y=0; y<rows; ++y)
                for (int x=0; x<cols; ++x)
                    draw.PrimRectUV({a.x+x*w,a.y+y*h},
                        {std::min(b.x,a.x+(x+1)*w),std::min(b.y,a.y+(y+1)*h)},
                        {0,0},{std::min(1.f,nx-x),std::min(1.f,ny-y)},tint);
            draw.PopTexture();
        }
        else if (object.kind != ObjectKind::Text)
            draw.AddRectFilled(a, b, tint, object.kind == ObjectKind::Button ? 5.0f : 0.0f);
        if (object.kind == ObjectKind::Button || object.kind == ObjectKind::Text)
        {
            const float size = std::clamp(ui.fontSize * item.scale.y, 6.0f, 128.0f);
            auto* font = ImGui::GetIO().Fonts->Fonts[0];
            const auto textSize = font->CalcTextSizeA(size, FLT_MAX, 0, ui.text.c_str());
            draw.PushClipRect(a, b, true);
            draw.AddText(font, size, {item.center.x - textSize.x / 2, item.center.y - textSize.y / 2},
                object.kind == ObjectKind::Button ? IM_COL32_WHITE : tint, ui.text.c_str());
            draw.PopClipRect();
        }
        if (!preview && selected == &object)
            draw.AddRect(a, b, IM_COL32(84,201,255,255), 0, 2.0f);
    }
}

void CanvasEditor::Inspector(GameObject& object, const Scene& scene)
{
    auto& ui = *object.ui;
    ImGui::Checkbox("Visible", &ui.visible);
    if (object.IsWidget())
    {
        ImGui::TextDisabled("Offset X / Y");
        ImGui::SetNextItemWidth(-1);
        ImGui::DragFloat2("##offset", ui.offset, 1, 0, 0, "%.0f");
    }
    ImGui::TextDisabled(object.IsWidget() ? "Width / Height" : "Reference size");
    ImGui::SetNextItemWidth(-1);
    ImGui::DragFloat2("##size", ui.size, 1, object.IsWidget() ? 1.f : 100.f, 8192, "%.0f", ImGuiSliderFlags_AlwaysClamp);
    if (!object.IsWidget())
        return;
    if (object.kind == ObjectKind::Image) return;
    ImGui::SetNextItemWidth(-1);
    ImGui::ColorEdit4("##color", ui.color, ImGuiColorEditFlags_NoInputs);
    ImGui::SameLine();
    ImGui::TextUnformatted("Color");
    if (object.kind == ObjectKind::Text || object.kind == ObjectKind::Button)
    {
        char buffer[1024];
        std::snprintf(buffer, sizeof(buffer), "%s", ui.text.c_str());
        if (ImGui::InputTextMultiline("##text", buffer, sizeof(buffer), {-1, 60}))
            ui.text = buffer;
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 82);
        ImGui::DragFloat("Font size", &ui.fontSize, 0.5f, 6, 160, "%.0f", ImGuiSliderFlags_AlwaysClamp);
    }
    if (object.kind == ObjectKind::Button)
    {
        ImGui::TextDisabled("Click toggles");
        auto* target = scene.Find(ui.toggleTarget);
        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##target", target ? target->name.c_str() : "None"))
        {
            if (ImGui::Selectable("None", !target))
                ui.toggleTarget = 0;
            for (const auto& candidate : scene.GetObjects())
            {
                if (!candidate->ui || candidate.get() == &object)
                    continue;
                ImGui::PushID(candidate->id);
                if (ImGui::Selectable(candidate->name.c_str(), target == candidate.get()))
                    ui.toggleTarget = candidate->id;
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
    }
}
