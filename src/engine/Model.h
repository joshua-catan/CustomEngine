#pragma once

#include "PrimitiveMeshes.h"
#include <filesystem>

struct Model
{
    Model() = default;
    Model(const Model&) = delete;
    Model& operator=(const Model&) = delete;
    ~Model();
    void Upload();

    std::vector<glm::vec4> vertices;
    std::vector<glm::vec2> texcoords;
    glm::vec3 bounds{};
    unsigned int vao = 0;
    unsigned int vbo = 0;
};

std::shared_ptr<Model> LoadModel(const std::filesystem::path& file);
