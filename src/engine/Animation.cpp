#include "Animation.h"
#include "Transform.h"
#include "Scene.h"
#include <unordered_map>
#include <glm/gtc/quaternion.hpp>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <stdexcept>

namespace fs = std::filesystem;

TransformKey TransformKey::Read(const GameObject& o) { return {o.position, o.rotation, o.scale}; }
void TransformKey::Apply(GameObject& o) const
{
    o.position = position;
    o.rotation = rotation;
    o.scale = scale;
}

AnimationTargets AnimationPaths(const Scene& scene, const GameObject& root)
{
    std::unordered_map<const GameObject*,std::vector<GameObject*>> children;
    for (const auto& item : scene.GetObjects())
        if (item->parent && !item->ui) children[item->parent].push_back(item.get());
    AnimationTargets paths;
    std::vector<std::pair<const GameObject*,std::string>> stack{{&root,""}};
    while (!stack.empty())
    {
        auto [parent,prefix] = std::move(stack.back());
        stack.pop_back();
        auto found = children.find(parent);
        if (found == children.end()) continue;
        std::map<std::string,int> occurrences;
        for (auto* object : found->second)
        {
            std::string name;
            for (char c : object->name)
            {
                if (c=='%') name += "%25";
                else if (c=='/') name += "%2F";
                else if (c=='#') name += "%23";
                else name += c;
            }
            const int ordinal = ++occurrences[name];
            if (name.empty() || ordinal>1) name += "#" + std::to_string(ordinal);
            auto path = prefix + name;
            paths.emplace(path,object->id);
            if (children.count(object)) stack.emplace_back(object,path+"/");
        }
    }
    return paths;
}

const AnimationClip::Track& AnimationClip::ReadKeys(const std::string& path) const
{
    static const Track empty;
    if (path.empty()) return keys;
    auto it=children.find(path);
    return it==children.end() ? empty : it->second;
}

size_t AnimationClip::MarkerCount() const
{
    size_t count = keys.size()+events.size();
    for (const auto& [path,track] : children) count += track.size();
    return count;
}

bool AnimationClip::Sample(GameObject& o, double frame) const
{
    return SampleTrack(keys,o,frame);
}

bool AnimationClip::SampleTrack(const Track& keys, GameObject& o, double frame)
{
    if (keys.empty() || !o.HasTransform()) return false;
    const auto before = TransformKey::Read(o);
    auto b = keys.upper_bound(int(frame));
    if (b == keys.begin()) b->second.Apply(o);
    else if (b == keys.end()) keys.rbegin()->second.Apply(o);
    else
    {
        auto a = std::prev(b);
        const float t = float((frame - a->first) / (b->first - a->first));
        auto mix = [t](Vector3 x, Vector3 y) { return Components(glm::mix(Vec(x), Vec(y), t)); };
        // Local Euler angles preserve turns such as 0 -> 360.
        o.position = mix(a->second.position, b->second.position);
        o.rotation = mix(a->second.rotation, b->second.rotation);
        o.scale = mix(a->second.scale, b->second.scale);
    }
    return Vec(o.position) != Vec(before.position) || Vec(o.rotation) != Vec(before.rotation) ||
        Vec(o.scale) != Vec(before.scale);
}

int AnimationClip::LastMarker() const
{
    int end = std::max(keys.empty() ? 0 : keys.rbegin()->first, events.empty() ? 0 : events.rbegin()->first);
    for (const auto& [path,track] : children)
        if (!track.empty()) end = std::max(end,track.rbegin()->first);
    return end;
}

void AnimationClip::Save(const fs::path& path) const
{
    auto temp = path;
    temp += ".tmp-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    try
    {
        std::ofstream out(temp, std::ios::binary);
        out.exceptions(std::ios::failbit | std::ios::badbit);
        out.imbue(std::locale::classic());
        size_t tracks=0;
        for (const auto& [name,track] : children) if (!track.empty()) ++tracks;
        out << "MESTANIM " << (tracks ? 2 : 1) << '\n' << fps << ' ' << LastMarker() << ' ' << loop
            << ' ' << keys.size() << ' ' << events.size() << '\n' << std::setprecision(9);
        auto writeTrack = [&](const Track& values) {
            for (auto& [frame, k] : values)
            {
                out << frame;
                for (auto v : {k.position, k.rotation, k.scale})
                    out << ' ' << v.x << ' ' << v.y << ' ' << v.z;
                out << '\n';
            }
        };
        writeTrack(keys);
        for (auto& [frame, event] : events) out << frame << ' ' << std::quoted(event) << '\n';
        if (tracks)
        {
            out << tracks << '\n';
            for (auto& [name,track] : children)
            {
                if (track.empty()) continue;
                out << std::quoted(name) << ' ' << track.size() << '\n';
                writeTrack(track);
            }
        }
        out.close();
        fs::rename(temp, path);
    }
    catch (...)
    {
        std::error_code ignored;
        fs::remove(temp, ignored);
        throw std::runtime_error("Cannot save clip. Check the folder and file permissions.");
    }
}

AnimationClip AnimationClip::Load(const fs::path& path)
{
    const std::runtime_error invalid("Invalid or unsupported mestEngine animation.");
    if (fs::file_size(path) > 64 * 1024 * 1024) throw invalid;
    std::ifstream in(path, std::ios::binary);
    in.imbue(std::locale::classic());
    AnimationClip clip;
    std::string magic;
    int version, n, m, lastFrame;
    if (!(in >> magic >> version >> clip.fps >> lastFrame >> clip.loop >> n >> m) ||
        magic != "MESTANIM" || (version != 1 && version != 2) || clip.fps < 1 || clip.fps > 120 ||
        lastFrame < 0 || lastFrame > MaxFrame || n < 0 || m < 0 || n > lastFrame+1 || m > lastFrame+1)
        throw invalid;
    auto readFrame = [&] {
        int f;
        if (!(in >> f) || f < 0 || f > lastFrame) throw invalid;
        return f;
    };
    auto readTrack = [&](Track& track,int count) {
        for (int i=0; i<count; ++i)
        {
            int f = readFrame();
            TransformKey k;
            for (auto* v : {&k.position, &k.rotation, &k.scale})
                if (!(in >> v->x >> v->y >> v->z) || !std::isfinite(v->x) ||
                    !std::isfinite(v->y) || !std::isfinite(v->z)) throw invalid;
            if (!track.emplace(f,k).second) throw invalid;
        }
    };
    readTrack(clip.keys,n);
    for (int i = 0; i < m; ++i)
    {
        int f = readFrame();
        std::string event;
        if (!(in >> std::quoted(event)) || event.empty() || event.size() > 127 ||
            !clip.events.emplace(f, event).second) throw invalid;
    }
    if (version==2)
    {
        int tracks;
        if (!(in >> tracks) || tracks<0) throw invalid;
        for (int i=0; i<tracks; ++i)
        {
            std::string name;
            int count;
            if (!(in >> std::quoted(name) >> count) || name.empty() || name.find('\0')!=std::string::npos ||
                count<1 || count>lastFrame+1 || clip.children.count(name)) throw invalid;
            readTrack(clip.children[name],count);
        }
    }
    if (!(in >> std::ws).eof()) throw invalid;
    clip.file = std::make_shared<fs::path>(path);
    clip.name = path.stem().u8string();
    return clip;
}

void Animator::RemoveClip(int index)
{
    clips.erase(clips.begin()+index);
    if (entry == index) entry = 0;
    else if (entry > index) --entry;
    transitions.erase(std::remove_if(transitions.begin(), transitions.end(), [index](Transition& t) {
        if (t.from == index || t.to == index) return true;
        if (t.from > index) --t.from;
        if (t.to > index) --t.to;
        return false;
    }), transitions.end());
}

void Animator::RemoveParameter(int index)
{
    parameters.erase(parameters.begin()+index);
    transitions.erase(std::remove_if(transitions.begin(), transitions.end(), [index](Transition& t) {
        for (auto& c : t.conditions)
        {
            if (c.parameter == index) return true;
            if (c.parameter > index) --c.parameter;
        }
        return false;
    }), transitions.end());
}

static bool Matches(const Condition& t, const AnimationParameter& p)
{
    if (p.type == ParameterType::Trigger) return p.value != 0;
    switch (t.comparison)
    {
    case Comparison::Equal: return p.value == t.threshold;
    case Comparison::NotEqual: return p.value != t.threshold;
    case Comparison::Above: return p.value > t.threshold;
    case Comparison::Below: return p.value < t.threshold;
    }
    return false;
}

void AnimationPlayer::Bind(const Scene& world, GameObject& root, const std::map<int,TransformKey>& originals)
{
    scene = &world;
    children.clear();
    if (!root.animator) return;
    AnimationTargets targets;
    bool indexed = false;
    for (const auto& clip : root.animator->clips)
        for (const auto& [path,track] : clip.children)
        {
            if (track.empty() || children.count(path)) continue;
            if (!indexed) { targets=AnimationPaths(world,root); indexed=true; }
            const auto target=targets.find(path);
            if (target==targets.end()) continue;
            auto* node=world.Find(target->second);
            auto pose=originals.find(node->id);
            const auto rest=pose==originals.end() ? TransformKey::Read(*node) : pose->second;
            children.emplace(path,ChildPose{node->id,rest,rest});
        }
}

static void BlendPose(GameObject& object,const TransformKey& from,float t)
{
    object.position = Components(glm::mix(Vec(from.position),Vec(object.position),t));
    object.scale = Components(glm::mix(Vec(from.scale),Vec(object.scale),t));
    const auto start = glm::quat_cast(ObjectRotation(from.rotation));
    const auto end = glm::quat_cast(ObjectRotation(object.rotation));
    object.rotation = EulerDegrees(glm::mat4_cast(glm::slerp(start,end,t)));
}

static bool Changed(const GameObject& object,const TransformKey& before)
{
    return object.position != before.position || object.rotation != before.rotation || object.scale != before.scale;
}

bool AnimationPlayer::Advance(GameObject& object, double seconds, bool evaluate)
{
    if (!object.animator || !object.Enabled(ComponentKind::Animator) || !object.HasTransform()) return false;
    auto& animator = *object.animator;
    if (state < 0 || state >= int(animator.clips.size())) return false;
    auto fire = [&](const std::string& name) {
        lastEvent = name;
        ++eventCount;
        if (evaluate)
            for (auto& p : animator.parameters)
                if (p.type == ParameterType::Trigger && p.name == name) p.value = 1;
    };
    auto enter = [&] {
        const auto& events = animator.clips[state].events;
        if (auto it = events.find(0); it != events.end()) fire(it->second);
    };
    auto& clip = animator.clips[state];
    if (!started && frame == 0) enter();
    started = true;
    const int lastFrame = clip.LastMarker();
    frame = std::min(frame,double(lastFrame));
    bool finished = lastFrame == 0 && seconds > 0;
    const auto before = TransformKey::Read(object);
    bool transitioned=false;
    double outgoingFrame=0;
    bool sampleOutgoing=false;
    blendTime += seconds;
    double remaining = seconds * animator.speed * clip.stateSpeed * clip.fps;
    while (lastFrame && remaining > 0)
    {
        double next = std::min(double(lastFrame), frame + remaining);
        for (auto it = clip.events.upper_bound(int(frame)); it != clip.events.end() && it->first <= next; ++it)
            fire(it->second);
        remaining -= next - frame;
        frame = next;
        if (frame < lastFrame) break;
        finished = true;
        if (!clip.loop) break;
        if (evaluate && std::any_of(animator.transitions.begin(),animator.transitions.end(),
            [&](const auto& t){ return t.from == state && t.conditions.empty(); })) break;
        frame = 0;
        enter();
    }
    if (evaluate)
        for (auto& t : animator.transitions)
        {
            const bool any=t.from==Transition::AnyState;
            if (any ? t.conditions.empty() : t.from!=state) continue;
            if (t.conditions.empty() && !finished) continue;
            if (!std::all_of(t.conditions.begin(),t.conditions.end(),[&](const Condition& c) {
                return Matches(c,animator.parameters[c.parameter]);
            })) continue;
            for (const auto& c : t.conditions)
            {
                auto& p = animator.parameters[c.parameter];
                if (p.type == ParameterType::Trigger) p.value = 0;
            }
            // Repeated movement input must not restart the active animation.
            if (any && t.to==state) continue;
            // Freeze the outgoing pose, even when interrupting an existing blend.
            transitioned=true;
            outgoingFrame=frame;
            sampleOutgoing=blendTime>=blendDuration;
            if (sampleOutgoing) clip.Sample(object,frame);
            blendFrom = TransformKey::Read(object);
            blendTime = 0;
            blendDuration = t.blend;
            state = t.to;
            frame = 0;
            enter();
            break;
        }
    const auto& current=animator.clips[state];
    current.Sample(object,frame);
    const float t=blendTime<blendDuration ? glm::smoothstep(0.f,1.f,float(blendTime/blendDuration)) : 1.f;
    if (t<1) BlendPose(object,blendFrom,t);
    bool changed=Changed(object,before);
    for (auto& [path,binding] : children)
    {
        const auto& track=current.ReadKeys(path);
        if (track.empty() && !binding.driven && !(transitioned && !clip.ReadKeys(path).empty())) continue;
        auto* node=scene->Find(binding.id);
        if (!node || !node->HasAncestor(&object) || !node->HasTransform() || !node->ActiveInHierarchy()) continue;
        const auto previous=TransformKey::Read(*node);
        if (transitioned)
        {
            if (sampleOutgoing) AnimationClip::SampleTrack(clip.ReadKeys(path),*node,outgoingFrame);
            binding.from=TransformKey::Read(*node);
        }
        if (track.empty()) binding.rest.Apply(*node);
        else AnimationClip::SampleTrack(track,*node,frame);
        if (t<1) BlendPose(*node,binding.from,t);
        binding.driven=!track.empty() || t<1;
        changed |= Changed(*node,previous);
    }
    return changed;
}
