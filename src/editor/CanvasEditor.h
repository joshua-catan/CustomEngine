#pragma once

#include "engine/Scene.h"
#include "engine/ImageTexture.h"
#include <imgui.h>
#include <unordered_set>

class CanvasEditor
{
public:
    bool preview = false;
    std::string imageError;
    void Layout(const Scene& scene, ImVec2 origin, ImVec2 size);
    GameObject* Hit(ImVec2 mouse) const;
    void Interact(GameObject* hit, GameObject* selected, bool clicked);
    void Draw(ImDrawList& draw, GameObject* selected, ImVec2 mouse) const;
    void Inspector(GameObject& object, const Scene& scene);
    void SetPreview(bool enabled);
    void CancelPress() { pressed = 0; }

private:
    struct Item
    {
        GameObject* object;
        ImVec2 center;
        ImVec2 half;
        ImVec2 scale;
    };
    std::vector<Item> items;
    std::unordered_set<int> toggled;
    int pressed = 0;
};
