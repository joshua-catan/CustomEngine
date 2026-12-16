#pragma once
#include "engine/AnimationImport.h"
#include "AnimatorGraph.h"
#include "AnimationTimeline.h"
#include "engine/Scene.h"
#include <future>
#include <optional>

class ProjectPanel;
class SceneHistory;

class AnimationEditor
{
public:
    AnimationEditor(SceneHistory& history, Scene& world) : history(history), world(world) {}
    const auto& ChildPoses() const { return childOriginals; }
    int TakeRowSelection()
    {
        const int id = timeline.selectObject;
        timeline.selectObject=0;
        return id;
    }
    void Menu(const GameObject* selected);
    bool EditingKeysOrGraph() const
    {
        const int last = ImGui::GetFrameCount()-1;
        return (tab == Tab::States && graph.focusedFrame == last) ||
               (tab == Tab::Animation && timeline.focusedFrame == last);
    }
    void TransformEdited() { if (recording) pendingKey = true; }
    bool Recording() const { return recording; }
    bool TransitionInspector(GameObject& object);
    void Inspector(GameObject& object, Scene& scene, ProjectPanel& project, bool& dirty);
    void Draw(Scene& scene, GameObject* selected, ProjectPanel& project, float dt, bool& dirty);
    bool Playing() const { return playing; }
    void Restore(Scene& scene, bool& dirty);
    int PreviewOwner() const { return owner; }
    const TransformKey* OriginalPose() const { return original ? &*original : nullptr; }
    void ResetForHistory(Scene& scene, bool& dirty);
private:
    SceneHistory& history;
    Scene& world;
    int editTarget=0;
    std::map<int,TransformKey> childOriginals;
    AnimationTargets targets;
    void RestoreChildren(bool& dirty);
    void PrepareRows(GameObject& root, const AnimationClip& clip);
    void RememberTarget(GameObject& root);
    void InsertKey(GameObject& root, AnimationClip& clip, bool automatic);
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
    bool focusTransition = false, addingParameter = false, createCondition = false;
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
    AnimationTimeline timeline;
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
