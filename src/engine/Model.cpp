#define NOMINMAX
#include <algorithm>
#ifdef _WIN32
#include <windows.h>
#endif
#include <limits>
#include <cctype>
#include "Model.h"
#include <GL/glew.h>
#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <fstream>
#include <stdexcept>

MeshView ObjectMesh(const GameObject& object)
{
    if (object.model)
    {
        const auto& model = *object.model;
        return {model.vertices, {0, static_cast<int>(model.vertices.size()), model.bounds}};
    }
    const auto& meshes = GetPrimitiveMeshes();
    return {meshes.vertices, meshes.Range(object.primitive)};
}

Model::~Model()
{
    if (vao)
        glDeleteVertexArrays(1, &vao);
    if (vbo)
        glDeleteBuffers(1, &vbo);
}

#ifdef _WIN32
namespace
{
namespace fs = std::filesystem;

fs::path BlenderExecutable()
{
    const auto* programs = _wgetenv(L"ProgramFiles");
    if (!programs)
        return {};
    const fs::path foundation = fs::path(programs) / "Blender Foundation";
    std::error_code error;
    fs::path result;
    for (const auto& item : fs::directory_iterator(foundation, error))
    {
        const auto exe = item.path() / "blender.exe";
        if (exe > result && fs::is_regular_file(exe, error))
            result = exe;
    }
    return result;
}

std::shared_ptr<Model> ConvertBlend(const fs::path& file, const fs::path& blender)
{
    // Pass paths as process arguments, never as Python code. Disable scripts in the source file.
    const auto temp = fs::temp_directory_path();
    wchar_t unique[MAX_PATH]{};
    if (!GetTempFileNameW(temp.c_str(), L"mst", 0, unique))
        throw std::runtime_error("Cannot create temporary Blender export.");
    struct TemporaryExport
    {
        fs::path marker, output;
        ~TemporaryExport()
        {
            std::error_code ignored;
            fs::remove(output, ignored);
            fs::remove(marker, ignored);
        }
    } files{unique, std::wstring(unique) + L".glb"};

    std::wstring command = L"\"" + blender.wstring() +
        L"\" --background --factory-startup --disable-autoexec \"" + file.wstring() +
        L"\" --python-exit-code 1 --python-expr \"import bpy,sys; "
        L"bpy.ops.export_scene.gltf(filepath=sys.argv[-1],export_format='GLB',"
        L"export_materials='NONE',export_animations=False,export_apply=True)\" -- \"" +
        files.output.wstring() + L"\"";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(blender.c_str(), command.data(), nullptr, nullptr, FALSE,
        CREATE_NO_WINDOW, nullptr, blender.parent_path().c_str(), &startup, &process))
        throw std::runtime_error("Could not start Blender.");
    CloseHandle(process.hThread);
    const DWORD wait = WaitForSingleObject(process.hProcess, 120000);
    if (wait == WAIT_TIMEOUT)
    {
        TerminateProcess(process.hProcess, 1);
        WaitForSingleObject(process.hProcess, 5000);
    }
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hProcess);
    if (code != 0 || !fs::exists(files.output))
        throw std::runtime_error("Blender could not convert this file to a mesh.");
    return LoadModel(files.output);
}
}
#endif

std::shared_ptr<Model> LoadModel(const std::filesystem::path& file)
{
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    const auto bytes = input.tellg();
    if (bytes <= 0)
        throw std::runtime_error("Cannot read model or file is empty.");
    if (bytes > 128 * 1024 * 1024)
        throw std::runtime_error("Model exceeds the 128 MB import limit.");
#ifdef _WIN32
    if (_wcsicmp(file.extension().c_str(), L".blend") == 0)
    {
        const auto blender = BlenderExecutable();
        if (!blender.empty())
            return ConvertBlend(file, blender);
    }
#endif
    Assimp::Importer importer;
    constexpr unsigned flags = aiProcess_Triangulate | aiProcess_PreTransformVertices |
        aiProcess_SortByPType | aiProcess_ValidateDataStructure;
    auto extension = file.extension().u8string().substr(1);
    std::transform(extension.begin(), extension.end(), extension.begin(),
        [](unsigned char ch) { return std::tolower(ch); });
    const aiScene* scene = nullptr;
    if (extension == "gltf")
    {
        // External buffers are resolved relative to the glTF in the project folder.
        scene = importer.ReadFile(file.u8string(), flags);
    }
    else
    {
        std::vector<char> data(static_cast<size_t>(bytes));
        input.seekg(0);
        if (!input.read(data.data(), bytes))
            throw std::runtime_error("Cannot read the complete model.");
        scene = importer.ReadFileFromMemory(data.data(), data.size(), flags, extension.c_str());
    }
    if (!scene || !scene->HasMeshes())
        throw std::runtime_error(std::string("Cannot import model. ") + importer.GetErrorString());

    auto model = std::make_shared<Model>();
    auto& vertices = model->vertices;
    auto& uv = model->texcoords;
    std::vector<size_t> unwrapped;
    glm::vec3 low(std::numeric_limits<float>::max());
    glm::vec3 high(std::numeric_limits<float>::lowest());
    for (unsigned i = 0; i < scene->mNumMeshes; ++i)
    {
        const aiMesh& mesh = *scene->mMeshes[i];
        if (!(mesh.mPrimitiveTypes & aiPrimitiveType_TRIANGLE))
            continue;
        if (mesh.mNumFaces > 1000000 - vertices.size() / 3)
            throw std::runtime_error("Model exceeds one million triangles.");
        for (unsigned j = 0; j < mesh.mNumFaces; ++j)
        {
            const aiFace& face = mesh.mFaces[j];
            if (face.mNumIndices != 3)
                continue;
            glm::vec3 points[3];
            for (int k = 0; k < 3; ++k)
            {
                const auto& p = mesh.mVertices[face.mIndices[k]];
                if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
                    throw std::runtime_error("Invalid model coordinates.");
                points[k] = {p.x, p.y, p.z};
                low = glm::min(low, points[k]);
                high = glm::max(high, points[k]);
            }
            const auto normal = glm::cross(points[1] - points[0], points[2] - points[0]);
            const float length = glm::length(normal);
            if (length == 0 || !std::isfinite(length))
                continue;
            const float shade = 0.73f + 0.27f * glm::dot(normal / length, glm::vec3(0.3f, 0.75f, 0.45f));
            const size_t first = vertices.size();
            uv.resize(first + 3);
            bool valid = mesh.HasTextureCoords(0);
            for (int k = 0; valid && k < 3; ++k)
            {
                const auto& t = mesh.mTextureCoords[0][face.mIndices[k]];
                valid = std::isfinite(t.x) && std::isfinite(t.y);
                uv[first+k] = {t.x,t.y};
            }
            if (!valid) unwrapped.push_back(first);
            for (auto point : points)
                vertices.emplace_back(point, shade);
        }
    }
    if (vertices.empty())
        throw std::runtime_error("Model contains no usable triangles.");

    // Center geometry around its pivot and fit it to two grid units.
    const glm::vec3 extent = high - low;
    const float largest = std::max({extent.x, extent.y, extent.z});
    if (!std::isfinite(largest) || largest <= 0)
        throw std::runtime_error("Invalid model size.");
    model->bounds = extent / largest;
    for (auto& vertex : vertices)
        vertex = glm::vec4(((glm::vec3(vertex) - low) / largest) * 2.0f - model->bounds, vertex.w);

    for (size_t first : unwrapped)
        ProjectTriangleUV(vertices.data()+first, model->bounds, uv.data()+first);
    return model;
}

// Only the editor thread owns the GL context.
void Model::Upload()
{
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    const auto meshBytes = vertices.size() * sizeof(glm::vec4);
    const auto uvBytes = texcoords.size() * sizeof(glm::vec2);
    glBufferData(GL_ARRAY_BUFFER, meshBytes + uvBytes, nullptr, GL_STATIC_DRAW);
    GLint size = 0;
    glGetBufferParameteriv(GL_ARRAY_BUFFER, GL_BUFFER_SIZE, &size);
    if (size)
    {
        glBufferSubData(GL_ARRAY_BUFFER, 0, meshBytes, vertices.data());
        if (uvBytes)
        {
            glBufferSubData(GL_ARRAY_BUFFER, meshBytes, uvBytes, texcoords.data());
            glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(glm::vec2), reinterpret_cast<void*>(meshBytes));
            glEnableVertexAttribArray(1);
            std::vector<glm::vec2>().swap(texcoords);
        }
    }
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(glm::vec4), nullptr);
    glEnableVertexAttribArray(0);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    if (!size)
        throw std::runtime_error("Insufficient GPU memory for model.");
}
