#include "Animation.h"
#include "Transform.h"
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

bool AnimationClip::Sample(GameObject& o, double frame) const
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
    return std::max(keys.empty() ? 0 : keys.rbegin()->first, events.empty() ? 0 : events.rbegin()->first);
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
        out << "MESTANIM 1\n" << fps << ' ' << end << ' ' << loop << ' ' << keys.size()
            << ' ' << events.size() << '\n' << std::setprecision(9);
        for (auto& [frame, k] : keys)
        {
            out << frame;
            for (auto v : {k.position, k.rotation, k.scale})
                out << ' ' << v.x << ' ' << v.y << ' ' << v.z;
            out << '\n';
        }
        for (auto& [frame, event] : events) out << frame << ' ' << std::quoted(event) << '\n';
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
    int version, n, m;
    if (!(in >> magic >> version >> clip.fps >> clip.end >> clip.loop >> n >> m) ||
        magic != "MESTANIM" || version != 1 || clip.fps < 1 || clip.fps > 120 ||
        clip.end < 1 || clip.end > MaxFrame || n < 0 || m < 0 || n > clip.end+1 || m > clip.end+1)
        throw invalid;
    auto readFrame = [&] {
        int f;
        if (!(in >> f) || f < 0 || f > clip.end) throw invalid;
        return f;
    };
    for (int i = 0; i < n; ++i)
    {
        int f = readFrame();
        TransformKey k;
        for (auto* v : {&k.position, &k.rotation, &k.scale})
            if (!(in >> v->x >> v->y >> v->z) || !std::isfinite(v->x) ||
                !std::isfinite(v->y) || !std::isfinite(v->z)) throw invalid;
        if (!clip.keys.emplace(f, k).second) throw invalid;
    }
    for (int i = 0; i < m; ++i)
    {
        int f = readFrame();
        std::string event;
        if (!(in >> std::quoted(event)) || event.empty() || event.size() > 127 ||
            !clip.events.emplace(f, event).second) throw invalid;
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
        if (t.parameter == index) return true;
        if (t.parameter > index) --t.parameter;
        return false;
    }), transitions.end());
}

static bool Matches(const Transition& t, const AnimationParameter& p)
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

bool AnimationPlayer::Advance(GameObject& object, double seconds, bool evaluate)
{
    if (!object.animator || !object.Enabled(Component::Animator) || !object.HasTransform()) return false;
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
    bool finished = false;
    double remaining = seconds * animator.speed * clip.stateSpeed * clip.fps;
    while (remaining > 0)
    {
        double next = std::min(double(clip.end), frame + remaining);
        for (auto it = clip.events.upper_bound(int(frame)); it != clip.events.end() && it->first <= next; ++it)
            fire(it->second);
        remaining -= next - frame;
        frame = next;
        if (frame < clip.end) break;
        finished = true;
        if (!clip.loop) break;
        if (evaluate && std::any_of(animator.transitions.begin(),animator.transitions.end(),
            [&](const auto& t){ return t.from == state && t.parameter == Transition::OnFinish; })) break;
        frame = 0;
        enter();
    }
    if (evaluate)
        for (auto& t : animator.transitions)
        {
            if (t.from != state) continue;
            if (t.parameter == Transition::OnFinish)
            {
                if (!finished) continue;
            }
            else
            {
                auto& p = animator.parameters[t.parameter];
                if (!Matches(t,p)) continue;
                if (p.type == ParameterType::Trigger) p.value = 0;
            }
            state = t.to;
            frame = 0;
            enter();
            break;
        }
    return animator.clips[state].Sample(object, frame);
}
