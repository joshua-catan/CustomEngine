#pragma once
#include "engine/Scene.h"
#include <imgui.h>
#include <algorithm>

inline void DrawDropSlot(const char* id, const char* text, bool filled, float reserve = 0)
{
    const float width = std::max(1.f, ImGui::GetContentRegionAvail().x - reserve);
    ImGui::InvisibleButton(id, {width, ImGui::GetFrameHeight()});
    auto& draw = *ImGui::GetWindowDrawList();
    const auto lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
    draw.AddRectFilled(lo, hi, ImGui::GetColorU32(ImGuiCol_FrameBg), 3);
    draw.PushClipRect(lo, hi, true);
    draw.AddText({lo.x + 6, lo.y + ImGui::GetStyle().FramePadding.y},
        ImGui::GetColorU32(filled ? ImGuiCol_Text : ImGuiCol_TextDisabled), text);
    draw.PopClipRect();
}

template<class Accept>
void ReferenceSlot(const Scene& scene, int& id, const char* fallback, Accept valid, const char* type = nullptr)
{
    const bool showClear = id != 0;
    const auto* target = scene.Find(id);
    const bool assigned = target && valid(*target);
    const float side = ImGui::GetFrameHeight();
    DrawDropSlot("##reference", assigned ? target->name.c_str() : (id ? "Missing" : fallback),
        assigned, id ? side + 3 : 0);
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
            else if (type) ImGui::SetTooltip("Requires %s", type);
        }
        ImGui::EndDragDropTarget();
    }
    if (showClear)
    {
        ImGui::SameLine(0,3);
        if (ImGui::Button("x##clear", {side,side})) id = 0;
        ImGui::SetItemTooltip("Clear");
    }
}
