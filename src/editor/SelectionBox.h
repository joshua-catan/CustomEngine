#pragma once
#include <imgui.h>
#include <algorithm>

// Recompute from the press-time selection so shrinking a box reverses its effects.
template<class Set>
class SelectionBox
{
    Set initial;
    ImVec2 origin{}, low{}, high{};
    bool toggle = false, pending = false;
    int frame = -1;

public:
    bool Pending() const { return pending && frame + 1 >= ImGui::GetFrameCount(); }

    void Begin(const Set& selection)
    {
        pending = true;
        frame = ImGui::GetFrameCount();
        origin = ImGui::GetMousePos();
        toggle = ImGui::GetIO().KeyCtrl;
        initial = toggle || ImGui::GetIO().KeyShift ? selection : Set{};
    }

    bool Update(ImVec2 min, ImVec2 max)
    {
        if (!pending) return false;
        if (frame + 1 < ImGui::GetFrameCount() || ImGui::GetDragDropPayload() ||
            ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsMouseClicked(1))
        {
            pending = false;
            return false;
        }
        frame = ImGui::GetFrameCount();
        pending = ImGui::IsMouseDown(0);
        if (!pending && !ImGui::IsMouseReleased(0)) return false;
        const auto delta = ImGui::GetMouseDragDelta(0);
        if (delta.x == 0 && delta.y == 0 && !ImGui::IsMouseDragging(0)) return false;
        const auto point = ImGui::GetMousePos();
        low = {std::max(min.x,std::min(origin.x,point.x)),std::max(min.y,std::min(origin.y,point.y))};
        high = {std::min(max.x,std::max(origin.x,point.x)),std::min(max.y,std::max(origin.y,point.y))};
        if (pending)
        {
            auto* draw = ImGui::GetForegroundDrawList();
            draw->AddRectFilled(low,high,IM_COL32(100,170,240,42));
            draw->AddRect(low,high,IM_COL32(120,185,250,225));
        }
        return true;
    }

    bool Intersects(ImVec2 a, ImVec2 b) const
    {
        return a.x <= high.x && b.x >= low.x && a.y <= high.y && b.y >= low.y;
    }

    Set Result() const { return initial; }
    void Include(Set& result, const typename Set::value_type& item) const
    {
        if (toggle && initial.count(item)) result.erase(item);
        else result.insert(item);
    }
};
