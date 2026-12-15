#pragma once
#include <imgui.h>

// Shared by ImGui controls and custom-drawn editor panels.
namespace EditorTheme
{
constexpr ImU32 Divider   = IM_COL32(25, 26, 27, 255);
constexpr ImU32 Recess    = IM_COL32(33, 34, 35, 255);
constexpr ImU32 Panel     = IM_COL32(40, 41, 42, 255);
constexpr ImU32 Section   = IM_COL32(45, 46, 47, 255);
constexpr ImU32 Header    = IM_COL32(53, 54, 56, 255);
constexpr ImU32 Control   = IM_COL32(59, 60, 62, 255);
constexpr ImU32 Border    = IM_COL32(66, 67, 69, 255);
constexpr ImU32 Hover     = IM_COL32(72, 74, 77, 255);
constexpr ImU32 Pressed   = IM_COL32(82, 85, 89, 255);
constexpr ImU32 Text      = IM_COL32(232, 233, 234, 255);
constexpr ImU32 Muted     = IM_COL32(172, 175, 179, 255);
constexpr ImU32 Icon      = IM_COL32(201, 204, 208, 255);
constexpr ImU32 Accent    = IM_COL32(139, 188, 231, 255);
constexpr ImU32 Selection = IM_COL32(62, 84, 104, 255);
constexpr ImU32 Clear     = IM_COL32(0, 0, 0, 0);

inline void Apply()
{
    ImGui::StyleColorsDark();
    auto& style = ImGui::GetStyle();
    style.FontSizeBase = 16;
    style.WindowPadding = {9, 8};
    style.FramePadding = {8, 4};
    style.ItemSpacing = {6, 6};
    style.ItemInnerSpacing = {5, 4};
    style.WindowRounding = 3;
    style.WindowBorderSize = 0;
    style.ChildRounding = 3;
    style.FrameRounding = 3;
    style.PopupRounding = 4;
    style.ScrollbarSize = 11;
    style.ScrollbarRounding = 4;
    style.GrabRounding = 2;
    style.SelectableTextAlign = {0, .5f};

    auto set = [&](ImGuiCol key, ImU32 color) { style.Colors[key] = ImGui::ColorConvertU32ToFloat4(color); };
    set(ImGuiCol_Text, Text);
    set(ImGuiCol_TextDisabled, Muted);
    set(ImGuiCol_WindowBg, Panel);
    set(ImGuiCol_PopupBg, Section);
    set(ImGuiCol_MenuBarBg, Panel);
    set(ImGuiCol_Border, Border);
    set(ImGuiCol_Separator, Border);
    set(ImGuiCol_SeparatorHovered, Hover);
    set(ImGuiCol_SeparatorActive, Accent);
    set(ImGuiCol_FrameBg, Control);
    set(ImGuiCol_FrameBgHovered, Hover);
    set(ImGuiCol_FrameBgActive, Pressed);
    set(ImGuiCol_Button, Control);
    set(ImGuiCol_ButtonHovered, Hover);
    set(ImGuiCol_ButtonActive, Pressed);
    set(ImGuiCol_Header, Selection);
    set(ImGuiCol_HeaderHovered, Hover);
    set(ImGuiCol_HeaderActive, Selection);
    set(ImGuiCol_ScrollbarBg, Clear);
    set(ImGuiCol_ScrollbarGrab, Pressed);
    set(ImGuiCol_ScrollbarGrabHovered, IM_COL32(109,111,114,255));
    set(ImGuiCol_ScrollbarGrabActive, Muted);
    set(ImGuiCol_CheckboxSelectedBg, Selection);
    set(ImGuiCol_CheckMark, Accent);
    set(ImGuiCol_SliderGrab, IM_COL32(97,131,159,255));
    set(ImGuiCol_SliderGrabActive, Accent);
    set(ImGuiCol_NavCursor, Accent);
    set(ImGuiCol_TextSelectedBg, Selection);
    set(ImGuiCol_DragDropTarget, Accent);
    set(ImGuiCol_DragDropTargetBg, IM_COL32(139,188,231,30));
}

inline ImFont* headingFont = nullptr;

inline void Heading(const char* text)
{
    ImGui::PushFont(headingFont, 0);
    ImGui::TextUnformatted(text);
    ImGui::PopFont();
}

inline void UnderlineTab()
{
    const auto a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    ImGui::GetWindowDrawList()->AddRectFilled({a.x+5,b.y-2}, {b.x-5,b.y}, Accent, 1);
}
}
