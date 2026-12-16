#pragma once
#include "GameObject.h"

// Shared by individual deletions and whole-level unloads.
template<class Removed>
void ClearObjectReferences(GameObject& object,Removed removed)
{
    auto clear=[&](int& id) { if (removed(id)) id=0; };
    if (object.raycast) clear(object.raycast->origin);
    for (auto& script : object.scripts)
        for (auto it=script.references.begin(); it!=script.references.end(); )
            if (removed(it->second)) it=script.references.erase(it);
            else ++it;
    if (object.pickable)
    {
        // A deleted target must not silently make its owner pickable.
        if (removed(object.pickable->target)) object.pickable->target=-1;
        clear(object.pickable->hand);
    }
    if (object.player) clear(object.player->holdObject);
    if (object.look)
    {
        clear(object.look->body);
        clear(object.look->view);
    }
    if (object.ui) clear(object.ui->toggleTarget);
}
