#pragma once

#include <filesystem>
#include <memory>
#include <vector>

struct ImagePixels
{
    unsigned width = 0, height = 0;
    std::vector<unsigned char> rgba;
};

struct ImageTexture
{
    unsigned int id = 0;
    float aspect = 1;
    std::shared_ptr<std::filesystem::path> source;
    ~ImageTexture();
};

ImagePixels DecodeImage(const std::filesystem::path& path, unsigned maxSide, bool material = false);
std::shared_ptr<ImageTexture> UploadImage(const ImagePixels& image, bool material = false);
bool IsMaterialImage(const std::filesystem::path& path);
bool IsImageFile(const std::filesystem::path& path);
std::shared_ptr<ImageTexture> LoadImageTexture(const std::filesystem::path& path, bool material = false);
