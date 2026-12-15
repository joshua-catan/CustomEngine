#pragma once
#include "engine/AnimationImport.h"
#include "AnimatorGraph.h"
#include "engine/Scene.h"
#include <future>
#include <optional>

class ProjectPanel;
class SceneHistory;

class AnimationEditor
{
public:
    explicit AnimationEditor(SceneHistory& history) : history(history) {}
    void Menu(const GameObject* selected);
    bool GraphFocused() const { return tab == Tab::States && graph.focusedFrame==ImGui::GetFrameCount()-1; }
    void TransformEdited() { if (recording) pendingKey = true; }
    bool Recording() const { return recording; }
    void Inspector(GameObject& object, Scene& scene, ProjectPanel& project, bool& dirty);
    void Draw(Scene& scene, GameObject* selected, ProjectPanel& project, float dt, bool& dirty);
    bool Playing() const { return playing; }
    void Restore(Scene& scene, bool& dirty);
    int PreviewOwner() const { return owner; }
    const TransformKey* OriginalPose() const { return original ? &*original : nullptr; }
    void ResetForHistory(Scene& scene, bool& dirty);
private:
    SceneHistory& history;
    enum class Tab { Project, Animation, States };
    Tab tab = Tab::Project;
    bool playing = false, simulate = false;
    bool recording = false, pendingKey = false;
    std::filesystem::path drop;
    AnimatorGraph graph;
    int pendingController = 0;
    unsigned moveRevision = 0;
    std::map<std::weak_ptr<std::filesystem::path>,std::vector<std::filesystem::path>,std::owner_less<>> paths;
    std::vector<AnimationParameter> previewDefaults;
    bool showParameters = true;
    std::string controllerError;
    void Tabs(ProjectPanel& project, bool animated);
    void Commit(Scene& scene, ProjectPanel& project);
    void AssignController(GameObject& object, ProjectPanel& project, const std::filesystem::path& path, bool& dirty);
    void TransitionInspector(GameObject& object);
    void Parameters(GameObject& object);
    void Mark(GameObject& object) { pendingController = object.id; }
    int owner = 0, track = 0, paramType = 0;
    AnimationPlayer player;
    std::optional<TransformKey> original;
    std::string status;
    char eventName[128]{}, paramName[64]{};
    std::future<AnimationImport> loading;
    std::optional<AnimationImport> imported;
    int loadingFor = 0;
    int dragFrame = -1;
    bool dragEvent = false;
    std::shared_ptr<std::filesystem::path> changedFile;
    void Timeline(GameObject& object, ProjectPanel& project, bool& dirty);
    void ImportState(GameObject& object, ProjectPanel& project, bool& dirty);
    void States(GameObject& object, ProjectPanel& project, bool& dirty);
    void UpdatePaths(Scene& scene);
    void Select(GameObject& object, int index, bool& dirty);
    void Seek(GameObject& object, int frame, bool& dirty);
    void Attach(GameObject& object, ProjectPanel& project, AnimationClip clip,
        const std::filesystem::path& path, bool& dirty);
    void Save(AnimationClip& clip, ProjectPanel& project);
    void Stop(GameObject& object, bool& dirty);
    void Start(GameObject& object, bool machine, bool& dirty);
};
