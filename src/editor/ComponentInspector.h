#pragma once
#include "engine/Scene.h"

struct GLFWwindow;
class ProjectPanel;

namespace ComponentInspector
{
    bool Header(GameObject& object, Scene& scene, Component type, const char* name, bool& changed);
    bool Draw(GameObject& object, Scene& scene, ProjectPanel& project);
    void ResetTextureTarget();
    bool DropTexture(double x, double y, int count, const char** paths, Scene& scene, ProjectPanel& project, bool& dirty);
    bool Binding();
    void PollBinding(GLFWwindow* window, GameObject* selected);
}
