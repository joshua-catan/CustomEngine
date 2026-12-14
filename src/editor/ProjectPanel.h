#pragma once

#include "engine/Model.h"
#include <unordered_map>
#include <deque>
#include <future>
#include <functional>

class ProjectPanel
{
public:
    explicit ProjectPanel(std::filesystem::path directory);

    void Draw();
    bool IsModel(const std::filesystem::path& path) const;
    std::shared_ptr<std::filesystem::path> Reference(const std::filesystem::path& path);
    using Placement = std::function<void(const std::filesystem::path&, std::shared_ptr<Model>)>;
    void Import(int count, const char** paths, Placement onModel = {});
    void Place(const std::filesystem::path& path, Placement callback);
    void UpdateImports();
    float MinimumHeight() const { return iconSize + 120.0f; }
    bool Busy() const { return !requests.empty(); }
    std::filesystem::path AcceptSceneDrop();

private:
    struct Entry
    {
        std::filesystem::path path;
        bool folder;
        bool model;
        std::string name;
    };

    struct Request
    {
        std::shared_ptr<std::filesystem::path> asset;
        Placement placement;
        std::vector<std::filesystem::path> sources;
        Placement onModel;
    };
    struct Result
    {
        std::shared_ptr<Model> model;
        std::string error;
        std::vector<std::filesystem::path> copied;
    };
    std::deque<Request> requests;
    std::future<Result> worker;
    static Result CopyFiles(const std::filesystem::path& destination,
        const std::vector<std::filesystem::path>& sources);
    void PickFiles();

    std::filesystem::path root, current;
    std::vector<Entry> entries;
    std::vector<std::filesystem::path> breadcrumbs;
    std::unordered_map<std::filesystem::path, std::weak_ptr<Model>> cache;
    std::vector<std::weak_ptr<std::filesystem::path>> references;
    std::filesystem::path contextItem, renameItem;
    bool refresh = true;
    float iconSize = 48;
    bool focusRename = false;
    char folderName[1024]{};
    std::string message;

    void Refresh();
    void CreateFolder();
    void BeginRename(const std::filesystem::path& path);
    void SaveName();
    void Move(const std::filesystem::path& source, const std::filesystem::path& target);
    void DrawContextMenu();
    void DrawBreadcrumbs();
    void FolderTarget(const std::filesystem::path& destination);
    std::filesystem::path AcceptDrop(bool folders);
};
