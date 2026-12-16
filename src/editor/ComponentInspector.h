#pragma once
#include "engine/Scene.h"

struct GLFWwindow;
class ProjectPanel;

namespace ComponentInspector
{
    class Section
    {
    public:
        Section(GameObject& object, Scene& scene, ComponentKind type, const char* name, bool& changed, bool present = true, ScriptComponent* script = nullptr);
        ~Section();
        Section(const Section&) = delete;
        Section& operator=(const Section&) = delete;
        explicit operator bool() const { return open; }

    private:
        bool visible = false;
        bool open = false;
        float left = 0, top = 0, right = 0, headerBottom = 0;
    };

    void DrawMeshRenderer(GameObject& object, Scene& scene, ProjectPanel& project, bool& dirty);
    bool DrawScripts(GameObject& object, Scene& scene, ProjectPanel& project);
    bool Draw(GameObject& object, Scene& scene, ProjectPanel& project);
    bool ApplyMaterialImage(GameObject& object, ProjectPanel& project, const std::filesystem::path& path);
    bool DrawImage(GameObject& object, ProjectPanel& project);
    void ResetTextureTarget();
    bool DropTexture(double x, double y, int count, const char** paths, Scene& scene, ProjectPanel& project, bool& dirty);
    bool Binding();
    void PollBinding(GLFWwindow* window, GameObject* selected);
}
