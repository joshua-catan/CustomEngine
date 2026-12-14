#pragma once

#include <filesystem>
#include <memory>

struct ImageTexture
{
    unsigned int id = 0;
    float aspect = 1;
    std::shared_ptr<std::filesystem::path> source;
    ~ImageTexture();
};

bool IsMaterialImage(const std::filesystem::path& path);
bool IsImageFile(const std::filesystem::path& path);
std::shared_ptr<ImageTexture> LoadImageTexture(const std::filesystem::path& path, bool material = false);
