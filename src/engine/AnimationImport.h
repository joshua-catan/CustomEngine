#pragma once
#include "Animation.h"
namespace Assimp { class Importer; }
struct aiAnimation;
struct aiNodeAnim;

struct AnimationImport
{
    struct Track
    {
        std::string label;
        const aiAnimation* animation;
        const aiNodeAnim* channel;
        AnimationClip Bake(const TransformKey& fallback) const;
    };
    std::shared_ptr<Assimp::Importer> importer;
    std::vector<Track> tracks;
    explicit AnimationImport(const std::filesystem::path& path);
};
