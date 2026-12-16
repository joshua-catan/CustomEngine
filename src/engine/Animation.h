#pragma once
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "../../sdk/Vector3.h"

class GameObject;
class Scene;

// Paths are relative to the Animator so a clip can be reused on duplicate hierarchies.
using AnimationTargets = std::map<std::string,int>;
AnimationTargets AnimationPaths(const Scene& scene, const GameObject& root);

struct TransformKey
{
    Vector3 position, rotation, scale{1,1,1};
    static TransformKey Read(const GameObject& object);
    void Apply(GameObject& object) const;
};

struct AnimationClip
{
    static constexpr int MaxFrame = 100000;
    std::shared_ptr<std::filesystem::path> file;
    std::string name;
    int fps = 30;
    bool loop = true;
    using Track = std::map<int,TransformKey>;
    Track keys;
    std::map<std::string,Track> children;
    Track& Keys(const std::string& path) { return path.empty() ? keys : children[path]; }
    const Track& ReadKeys(const std::string& path) const;
    size_t MarkerCount() const;
    static bool SampleTrack(const Track& track, GameObject& object, double frame);
    std::map<int, std::string> events;

    bool Sample(GameObject& object, double frame) const;
    int LastMarker() const;
    void Save(const std::filesystem::path& path) const;
    static AnimationClip Load(const std::filesystem::path& path);
};

struct AnimationState : AnimationClip
{
    AnimationState(AnimationClip clip) : AnimationClip(std::move(clip)) {}
    float stateSpeed = 1;
    float x = 0, y = 0;
    void SetMotion(AnimationClip clip)
    {
        clip.name = name;
        static_cast<AnimationClip&>(*this) = std::move(clip);
    }
};

enum class ParameterType { Bool, Int, Float, Trigger };
struct AnimationParameter
{
    std::string name;
    ParameterType type;
    float value = 0;
};
enum class Comparison { Equal, NotEqual, Above, Below };
struct Condition
{
    int parameter;
    Comparison comparison = Comparison::Equal;
    float threshold = 1;
};
struct Transition
{
    static constexpr int AnyState = -1;
    int from, to;
    // Empty conditions mean the end of the clip. Otherwise all must match.
    std::vector<Condition> conditions;
    float blend = .15f;
};
struct Animator
{
    std::shared_ptr<std::filesystem::path> controller;
    std::vector<AnimationState> clips;
    void SaveController() const;
    static Animator LoadController(const std::filesystem::path& path);
    int Connect(int from, int to);
    int AddStateTrigger(int state);
    std::vector<AnimationParameter> parameters;
    std::vector<Transition> transitions;
    int entry = 0;
    bool autoPlay = true;
    float speed = 1;
    void RemoveClip(int index);
    void RemoveParameter(int index);
};

struct AnimationPlayer
{
    int state = 0;
    double frame = 0;
    bool started = false;
    std::string lastEvent;
    unsigned eventCount = 0;
    struct ChildPose
    {
        int id;
        TransformKey rest, from;
        bool driven = false;
    };
    std::map<std::string,ChildPose> children;
    const Scene* scene = nullptr;
    void Bind(const Scene& world, GameObject& root, const std::map<int,TransformKey>& originals = {});
    TransformKey blendFrom;
    double blendTime = 0, blendDuration = 0;
    // Events named after Trigger parameters can drive transitions in the same tick.
    bool Advance(GameObject& object, double seconds, bool evaluateTransitions = true);
};
