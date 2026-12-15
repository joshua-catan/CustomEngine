#pragma once
#include "engine/Animation.h"
#include <imgui.h>

// Interaction state belongs to the editor, never to a saved controller.
struct AnimatorGraph
{
    bool fit = true;
    int edge = -1;
    int dragging = -1;
    int linking = -1;
    int context = -1;
    bool awaitingClick = false, moved = false;
    ImVec2 pan{}, lastSize{};
    float zoom = 1;
    int focusedFrame = -2;

    struct Action
    {
        int select = -1;
        int remove = -1;
        bool edit = false;
        bool changed = false;
    };
    Action Draw(Animator& animator, int selected, bool preview, double frame);
};
