#define NOMINMAX
#include "ImageTexture.h"
#include <GL/glew.h>
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <vector>

using Microsoft::WRL::ComPtr;

ImageTexture::~ImageTexture()
{
    if (id)
        glDeleteTextures(1, &id);
}

static std::string Extension(const std::filesystem::path& path)
{
    auto ext = path.extension().u8string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) { return std::tolower(ch); });
    return ext;
}

bool IsMaterialImage(const std::filesystem::path& path)
{
    const auto ext = Extension(path);
    return ext == ".png" || ext == ".jpg" || ext == ".jpeg";
}

bool IsImageFile(const std::filesystem::path& path)
{
    const auto ext = Extension(path);
    return IsMaterialImage(path) || ext == ".bmp" ||
        ext == ".gif" || ext == ".tif" || ext == ".tiff";
}

std::shared_ptr<ImageTexture> LoadImageTexture(const std::filesystem::path& path, bool material)
{
    return UploadImage(DecodeImage(path, 2048, material), material);
}

ImagePixels DecodeImage(const std::filesystem::path& path, unsigned maxSide, bool material)
{
    if (material && !IsMaterialImage(path))
        return {};
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> converter;
    UINT width = 0, height = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(factory.GetAddressOf()))) ||
        FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
            WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&width, &height)) ||
        !width || !height || width > 16384 || height > 16384 ||
        FAILED(factory->CreateFormatConverter(&converter)))
        return {};

    if (material)
    {
        GUID format;
        if (FAILED(decoder->GetContainerFormat(&format)) ||
            (format != GUID_ContainerFormatPng && format != GUID_ContainerFormatJpeg))
            return {};
    }

    ComPtr<IWICBitmapScaler> scaler;
    IWICBitmapSource* source = frame.Get();
    if (std::max(width, height) > maxSide)
    {
        const float ratio = float(maxSide) / std::max(width, height);
        width = std::max(1u, static_cast<UINT>(width * ratio));
        height = std::max(1u, static_cast<UINT>(height * ratio));
        if (FAILED(factory->CreateBitmapScaler(&scaler)) ||
            FAILED(scaler->Initialize(source, width, height, maxSide <= 96 ? WICBitmapInterpolationModeFant : WICBitmapInterpolationModeLinear)))
            return {};
        source = scaler.Get();
    }
    if (FAILED(converter->Initialize(source, GUID_WICPixelFormat32bppRGBA,
        WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)))
        return {};
    std::vector<unsigned char> pixels(width * height * 4);
    if (FAILED(converter->CopyPixels(nullptr, width * 4, static_cast<UINT>(pixels.size()), pixels.data())))
        return {};
    return {width, height, std::move(pixels)};
}

std::shared_ptr<ImageTexture> UploadImage(const ImagePixels& image, bool material)
{
    const auto& [width, height, pixels] = image;
    if (!width || !height || pixels.size() != size_t(width)*height*4) return {};
    auto texture = std::make_shared<ImageTexture>();
    texture->aspect = float(width) / height;
    GLint previous;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous);
    glGenTextures(1, &texture->id);
    glBindTexture(GL_TEXTURE_2D, texture->id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, material ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, material ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, material ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    GLint allocated = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &allocated);
    if (material && allocated)
        glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, previous);
    if (!allocated)
        return {};
    return texture;
}
