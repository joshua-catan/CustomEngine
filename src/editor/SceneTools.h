#pragma once

#include "TransformGizmo.h"
#include "EditorTheme.h"

inline void DrawToolIcon(ImDrawList& draw, ImVec2 center, TransformTool tool, ImU32 color)
{
    const auto point = [center](float x, float y) { return ImVec2(center.x + x, center.y + y); };
    const auto line = [&](float x, float y, float xx, float yy)
    {
        draw.AddLine(point(x, y), point(xx, yy), color, 1.8f);
    };
    switch (tool)
    {
    case TransformTool::Hand:
    {
        const ImVec2 outline[] = {
            point(-5, 1), point(-5, -6), point(-4, -7), point(-3, -7), point(-2, -6),
            point(-2, -1), point(-2, -8), point(-1, -9), point(0, -9), point(1, -8),
            point(1, -1), point(1, -7), point(2, -8), point(3, -8), point(4, -7),
            point(4, 0), point(4, -4), point(5, -5), point(6, -5), point(7, -4),
            point(7, 3), point(5, 8), point(-3, 8), point(-9, 0), point(-9, -1), point(-8, -2)
        };
        draw.AddPolyline(outline, IM_ARRAYSIZE(outline), color, 1.5f, ImDrawFlags_Closed);
        break;
    }
    case TransformTool::Move:
        line(-9, 0, 9, 0);
        line(0, -9, 0, 9);
        for (float sign : {-1.0f, 1.0f})
        {
            line(9 * sign, 0, 5 * sign, -4);
            line(9 * sign, 0, 5 * sign, 4);
            line(0, 9 * sign, -4, 5 * sign);
            line(0, 9 * sign, 4, 5 * sign);
        }
        break;
    case TransformTool::Rotate:
        draw.PathArcTo(center, 7.5f, -2.35f, 2.85f, 26);
        draw.PathStroke(color, 1.9f);
        line(-6, -5, -6, -10);
        line(-6, -5, -1, -5);
        break;
    case TransformTool::Scale:
        draw.AddRect(point(-8, 1), point(-1, 8), color, 1, 1.7f);
        line(-1, 1, 8, -8);
        line(8, -8, 1, -8);
        line(8, -8, 8, -1);
        break;
    }
}

inline void DrawSceneTools(TransformGizmo& gizmo)
{
    struct Button
    {
        TransformTool tool;
        const char* label;
        const char* hint;
    };
    constexpr Button buttons[] = {
        {TransformTool::Hand, "##Hand", "Hand"},
        {TransformTool::Move, "##Move", "Move"},
        {TransformTool::Rotate, "##Rotate", "Rotate"},
        {TransformTool::Scale, "##Scale", "Scale"}
    };
    for (const auto& button : buttons)
    {
        const bool active = gizmo.GetTool() == button.tool;
        ImGui::PushStyleColor(ImGuiCol_Button, active ? EditorTheme::Selection : EditorTheme::Clear);
        if (ImGui::Button(button.label, {34, 32}))
            gizmo.SetTool(button.tool);
        ImGui::PopStyleColor();
        const ImVec2 start = ImGui::GetItemRectMin();
        DrawToolIcon(*ImGui::GetWindowDrawList(), {start.x + 17, start.y + 16}, button.tool,
            active ? IM_COL32_WHITE : EditorTheme::Icon);
        ImGui::SetItemTooltip("%s", button.hint);
        if (button.tool != TransformTool::Scale)
            ImGui::SameLine(0, 4);
    }
}

inline bool DrawViewportTabs(bool ui)
{
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - 150) * .5f);
    bool result = ui;
    for (bool tab : {false, true})
    {
        ImGui::PushStyleColor(ImGuiCol_Button, tab == ui ? EditorTheme::Header : EditorTheme::Clear);
        ImGui::PushStyleColor(ImGuiCol_Text, tab == ui ? EditorTheme::Text : EditorTheme::Muted);
        if (ImGui::Button(tab ? "UI Editor" : "Scene", {tab ? 86.f : 60.f, 32}))
            result = tab;
        if (tab == ui) EditorTheme::UnderlineTab();
        ImGui::PopStyleColor(2);
        if (!tab) ImGui::SameLine(0,4);
    }
    return result;
}

struct SceneDisplay
{
    bool allColliders = false;
    bool shadows = true;
    bool icons = true;
};

inline bool DrawSceneDisplay(SceneDisplay& display, int& quality)
{
    constexpr float width = 32, gap = 4;
    ImGui::SetCursorPosX(ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x - (4*width + 3*gap));
    auto& draw = *ImGui::GetWindowDrawList();
    const auto button = [](const char* id, const char* hint, bool active, bool& clicked)
    {
        ImGui::PushStyleColor(ImGuiCol_Button, active ? EditorTheme::Header : EditorTheme::Clear);
        clicked = ImGui::Button(id, {width,32});
        ImGui::PopStyleColor();
        const auto start = ImGui::GetItemRectMin();
        ImGui::SetItemTooltip("%s", hint);
        return ImVec2(start.x + width/2, start.y + 16);
    };
    bool clicked = false;
    const auto capsule = button("##Colliders", "Show all colliders", display.allColliders, clicked);
    bool dirty = clicked;
    if (clicked)
        display.allColliders = !display.allColliders;
    const auto green = ImGui::GetColorU32(display.allColliders ? EditorTheme::Accent : EditorTheme::Icon);
    draw.AddRect({capsule.x-7,capsule.y-9},{capsule.x+7,capsule.y+9},green,7,1.5f);
    draw.AddEllipse(capsule,{7,2.5f},green,0,16,1.4f);

    ImGui::SameLine(0,gap);
    const auto shadow = button("##Shadows", "Scene shadows", display.shadows, clicked);
    if (clicked)
    {
        display.shadows = !display.shadows;
        dirty = true;
    }
    const auto white = ImGui::GetColorU32(EditorTheme::Icon);
    draw.AddEllipseFilled({shadow.x+3,shadow.y+6},{8,3},EditorTheme::Divider,0,20);
    draw.AddCircleFilled({shadow.x-2,shadow.y-2},6.5f,white,24);
    draw.AddCircleFilled({shadow.x-4,shadow.y-4},2,IM_COL32_WHITE,12);

    ImGui::SameLine(0,gap);
    const auto eye = button("##SceneIcons", "Scene icons and camera guides", display.icons, clicked);
    if (clicked)
        display.icons = !display.icons;
    draw.AddEllipse(eye,{10,6},white,0,24,1.6f);
    draw.AddCircleFilled(eye,3,white,16);
    if (!display.icons)
        draw.AddLine({eye.x-8,eye.y+8},{eye.x+8,eye.y-8},white,2);

    ImGui::SameLine(0,gap);
    const char* levels[] = {"Low", "Balanced", "High"};
    const auto bars = button("##Quality", "Viewport quality", false, clicked);
    for (int i = 0; i < 3; ++i)
    {
        const float x = bars.x - 8 + i * 6;
        draw.AddRectFilled({x,bars.y+1-i*5}, {x+4,bars.y+7},
            i <= quality ? white : EditorTheme::Hover,1);
    }
    if (clicked)
        ImGui::OpenPopup("Viewport quality");
    if (ImGui::BeginPopup("Viewport quality"))
    {
        ImGui::TextDisabled("Quality");
        ImGui::Separator();
        for (int i = 0; i < 3; ++i)
            if (ImGui::MenuItem(levels[i], nullptr, quality == i))
            {
                quality = i;
                dirty = true;
            }
        ImGui::EndPopup();
    }
    return dirty;
}
