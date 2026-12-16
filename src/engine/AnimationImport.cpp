#include "AnimationImport.h"
#include "Transform.h"
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <glm/gtc/quaternion.hpp>
#include <algorithm>
#include <cmath>
#include <stdexcept>

AnimationImport::AnimationImport(const std::filesystem::path& path)
    : importer(std::make_shared<Assimp::Importer>())
{
    if (std::filesystem::file_size(path) > 128 * 1024 * 1024)
        throw std::runtime_error("Animation import limit is 128 MiB.");
    auto* scene = importer->ReadFile(path.u8string(), 0);
    if (!scene) throw std::runtime_error(importer->GetErrorString());
    for (unsigned i = 0; i < scene->mNumAnimations; ++i)
    {
        auto* anim = scene->mAnimations[i];
        for (unsigned j = 0; j < anim->mNumChannels; ++j)
        {
            auto* node = anim->mChannels[j];
            if (!node->mNumPositionKeys && !node->mNumRotationKeys && !node->mNumScalingKeys) continue;
            tracks.push_back({std::to_string(i+1) + " " + anim->mName.C_Str() + " / " +
                node->mNodeName.C_Str(), anim, node});
        }
    }
    if (tracks.empty()) throw std::runtime_error("No animated transform tracks in this file.");
}

template<class Key, class Mix>
static auto Evaluate(const Key* keys, unsigned count, double time, Mix mix)
{
    auto next = std::upper_bound(keys, keys+count, time,
        [](double t, const Key& k) { return t < k.mTime; });
    if (next == keys) return keys->mValue;
    if (next == keys+count) return keys[count-1].mValue;
    const auto& prev = next[-1];
    return mix(prev.mValue, next->mValue, float((time - prev.mTime)/(next->mTime - prev.mTime)));
}

AnimationClip AnimationImport::Track::Bake(const TransformKey& fallback) const
{
    AnimationClip clip;
    double rate = animation->mTicksPerSecond > 0 ? animation->mTicksPerSecond : 25;
    double length = animation->mDuration * clip.fps / rate;
    if (!std::isfinite(length) || length < 0 || length > AnimationClip::MaxFrame)
        throw std::runtime_error("Invalid or too long animation track.");
    const int lastFrame = std::max(1, int(std::ceil(length)));
    auto mix = [](aiVector3D a, aiVector3D b, float t) { return a + (b-a)*t; };
    auto slerp = [](aiQuaternion a, aiQuaternion b, float t) {
        aiQuaternion result;
        aiQuaternion::Interpolate(result,a,b,t);
        result.Normalize();
        return result;
    };
    auto& n = *channel;
    for (int f = 0; f <= lastFrame; ++f)
    {
        const double t = f * rate / clip.fps;
        auto k = fallback;
        if (n.mNumPositionKeys)
        {
            auto v = Evaluate(n.mPositionKeys,n.mNumPositionKeys,t,mix);
            k.position = {v.x,v.y,v.z};
        }
        if (n.mNumScalingKeys)
        {
            auto v = Evaluate(n.mScalingKeys,n.mNumScalingKeys,t,mix);
            k.scale = {v.x,v.y,v.z};
        }
        if (n.mNumRotationKeys)
        {
            auto q = Evaluate(n.mRotationKeys,n.mNumRotationKeys,t,slerp);
            auto angles = Vec(EulerDegrees(glm::mat4_cast(glm::normalize(glm::quat(q.w,q.x,q.y,q.z)))));
            if (f)
            {
                auto last = Vec(clip.keys.rbegin()->second.rotation);
                angles += glm::round((last-angles)/360.f)*360.f;
            }
            k.rotation = Components(angles);
        }
        for (auto v : {k.position,k.rotation,k.scale})
            if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z))
                throw std::runtime_error("Track contains invalid transforms.");
        clip.keys.emplace_hint(clip.keys.end(),f,k);
    }
    return clip;
}
