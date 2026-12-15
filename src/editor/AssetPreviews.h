#pragma once
#include "engine/ImageTexture.h"
#include <future>
#include <unordered_map>

// Only visible tiles request work. Decoding runs off-thread, uploads stay on the GL thread.
class AssetPreviews
{
    using Path = std::filesystem::path;
    using Stamp = std::filesystem::file_time_type;
    struct Tile
    {
        Stamp modified;
        std::shared_ptr<ImageTexture> texture;
        int lastFrame;
    };
    std::unordered_map<Path, Tile> tiles;
    std::future<ImagePixels> worker;
    Path pending;
    Stamp pendingStamp{};
    int frame = 0;

public:
    void BeginFrame();
    const ImageTexture* Get(const Path& path, Stamp modified, bool model, bool image, bool busy);
    void Clear() { tiles.clear(); }
};
