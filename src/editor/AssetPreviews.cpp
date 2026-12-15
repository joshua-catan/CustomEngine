#define NOMINMAX
#include "AssetPreviews.h"
#include "engine/Model.h"
#include <windows.h>
#include <shobjidl.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>

namespace
{
constexpr unsigned side = 96;

ImagePixels ShellImage(const std::filesystem::path& path, SIIGBF flags)
{
    Microsoft::WRL::ComPtr<IShellItemImageFactory> factory;
    HBITMAP bitmap = nullptr;
    if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(factory.GetAddressOf()))) ||
        FAILED(factory->GetImage({side,side}, flags, &bitmap)) || !bitmap) return {};
    BITMAP info{};
    GetObjectW(bitmap, sizeof(info), &info);
    const unsigned w = info.bmWidth, h = info.bmHeight;
    ImagePixels image;
    if (w && h && w <= side && h <= side)
    {
        BITMAPINFO format{};
        format.bmiHeader = {sizeof(BITMAPINFOHEADER), LONG(w), -LONG(h), 1, 32, BI_RGB};
        image = {w,h,std::vector<unsigned char>(w*h*4)};
        HDC dc = GetDC(nullptr);
        const int rows = GetDIBits(dc, bitmap, 0, h, image.rgba.data(), &format, DIB_RGB_COLORS);
        ReleaseDC(nullptr, dc);
        if (rows != int(h)) image = {};
    }
    DeleteObject(bitmap);
    // Shell bitmaps are premultiplied BGRA. ImGui uses straight RGBA.
    auto& pixels = image.rgba;
    bool alpha = false;
    for (size_t i=0; i<pixels.size(); i+=4)
    {
        std::swap(pixels[i], pixels[i+2]);
        const int a = pixels[i+3];
        alpha |= a != 0;
        if (a && a < 255)
            for (int c=0; c<3; ++c)
                pixels[i+c] = static_cast<unsigned char>(std::min(255, pixels[i+c]*255/a));
    }
    if (!alpha)
        for (size_t i=3; i<pixels.size(); i+=4) pixels[i] = 255;
    return image;
}

// Rasterize a small orthographic view when Windows has no model thumbnail provider.
// The importer's vertices are centered and normalized. No editor GL state is touched.
ImagePixels MeshImage(const Model& model)
{
    const auto front = glm::normalize(glm::vec3(.55f,.45f,1));
    const auto right = glm::normalize(glm::cross(glm::vec3(0,1,0),front));
    const auto up = glm::cross(front,right);
    const glm::mat3 view = glm::transpose(glm::mat3(right,-up,front));
    const float extent = std::max(glm::dot(glm::abs(right),model.bounds), glm::dot(glm::abs(up),model.bounds));
    if (!(extent > 0)) return {};
    const auto project = [&](const glm::vec4& point) {
        return view * glm::vec3(point) * (.47f*side/extent) + glm::vec3(side*.5f,side*.5f,0);
    };
    ImagePixels result{side,side,std::vector<unsigned char>(side*side*4)};
    std::vector<float> depth(side*side,-1e10f);
    // Limit work even on meshes containing many overlapping, screen-sized faces.
    int pixelBudget = 32000000;
    const auto& vertices = model.vertices;
    for (size_t i=0; i+2<vertices.size(); i+=3)
    {
        const auto a = project(vertices[i]), b = project(vertices[i+1]), c = project(vertices[i+2]);
        const auto ab = b-a, ac = c-a;
        const auto normal = glm::cross(ab, ac);
        if (std::abs(normal.z)<1e-6f) continue;
        const auto low = glm::min(a,glm::min(b,c)), high = glm::max(a,glm::max(b,c));
        const float shade = .38f + .62f * std::abs(glm::dot(glm::normalize(normal),glm::vec3(-.4f,-.7f,.58f)));
        const int lastX = std::min(int(side)-1,int(high.x)), lastY = std::min(int(side)-1,int(high.y));
        const int firstX = std::max(0,int(low.x)), firstY = std::max(0,int(low.y));
        pixelBudget -= (lastX-firstX+1)*(lastY-firstY+1);
        if (pixelBudget < 0) return {};
        for (int y=firstY; y<=lastY; ++y)
            for (int x=firstX; x<=lastX; ++x)
            {
                const float dx=x+.5f-a.x, dy=y+.5f-a.y;
                const float u=(dx*ac.y-dy*ac.x)/normal.z, v=(ab.x*dy-ab.y*dx)/normal.z;
                if (u<0 || v<0 || u+v>1) continue;
                const float z = a.z + u*ab.z + v*ac.z;
                const unsigned index = y*side+x;
                if (z <= depth[index]) continue;
                depth[index] = z;
                auto* pixel = result.rgba.data() + index*4;
                pixel[0] = 195*shade;
                pixel[1] = 220*shade;
                pixel[2] = 250*shade;
                pixel[3] = 255;
            }
    }
    return result;
}

ImagePixels ReadPreview(const std::filesystem::path& path, bool model, bool image)
{
    struct Apartment
    {
        HRESULT status = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        ~Apartment() { if (SUCCEEDED(status)) CoUninitialize(); }
    } apartment;
    if (FAILED(apartment.status)) return {};
    if (image)
    {
        auto pixels = DecodeImage(path,side);
        if (!pixels.rgba.empty()) return pixels;
    }
    if (model)
    {
        auto pixels = ShellImage(path, SIIGBF_THUMBNAILONLY);
        if (!pixels.rgba.empty()) return pixels;
        // Browsing should never start Blender or import a large model just for a tile.
        std::error_code error;
        if (_wcsicmp(path.extension().c_str(), L".blend") &&
            std::filesystem::file_size(path,error) <= 32*1024*1024)
        {
            try
            {
                pixels = MeshImage(*LoadModel(path));
                if (!pixels.rgba.empty()) return pixels;
            }
            catch (const std::exception&) { /* Fall back to the file's associated icon. */ }
        }
        return ShellImage(path, SIIGBF_ICONONLY);
    }
    return ShellImage(path, SIIGBF_RESIZETOFIT);
}
}

void AssetPreviews::BeginFrame()
{
    ++frame;
    if (!worker.valid() || worker.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    ImagePixels image;
    try { image = worker.get(); }
    catch (const std::exception&) { /* Cache failures too, so a corrupt asset isn't retried every frame. */ }
    if (tiles.size() >= 192)
    {
        auto oldest = std::min_element(tiles.begin(),tiles.end(),
            [](const auto& a,const auto& b){return a.second.lastFrame < b.second.lastFrame;});
        tiles.erase(oldest);
    }
    tiles[pending] = {pendingStamp,UploadImage(image),frame};
}

const ImageTexture* AssetPreviews::Get(const Path& path, Stamp modified, bool model, bool image, bool busy)
{
    auto it = tiles.find(path);
    if (it != tiles.end() && it->second.modified == modified)
    {
        it->second.lastFrame = frame;
        return it->second.texture.get();
    }
    if (!worker.valid() && !busy)
    {
        pending = path;
        pendingStamp = modified;
        try { worker = std::async(std::launch::async, ReadPreview, path, model, image); }
        catch (const std::system_error&) { return nullptr; }
    }
    return nullptr;
}
