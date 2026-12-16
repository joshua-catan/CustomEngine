#pragma once

#include "engine/Model.h"
#include "AssetPreviews.h"
#include "SelectionBox.h"
#include <unordered_map>
#include <deque>
#include <future>
#include <functional>
#include <set>

class ProjectPanel
{
public:
    explicit ProjectPanel(std::filesystem::path directory);

    void Draw();
    const std::filesystem::path& Root() const { return root; }
    static bool IsScript(const std::filesystem::path& path);
    std::shared_ptr<std::filesystem::path> CreateScript(bool rename = false);
    void EditScript(const std::filesystem::path& path);
    void ReleasePreviews() { previews.Clear(); }
    bool HasKeyboardFocus() const;
    const std::filesystem::path& Directory() const { return current; }
    unsigned MoveRevision() const { return moveRevision; }
    void RequestRefresh() { refresh = true; }
    bool IsModel(const std::filesystem::path& path) const;
    std::shared_ptr<std::filesystem::path> Reference(const std::filesystem::path& path);
    using Placement = std::function<void(const std::filesystem::path&, std::shared_ptr<Model>)>;
    void Import(int count, const char** paths, Placement onModel = {});
    void Place(const std::filesystem::path& path, Placement callback);
    void UpdateImports();
    bool Busy() const { return !requests.empty(); }
    std::filesystem::path AcceptSceneDrop();

private:
    struct Entry
    {
        std::filesystem::path path;
        bool folder;
        bool model;
        bool controller;
        bool animation;
        bool image;
        std::string name;
        std::filesystem::file_time_type modified;
    };

    struct Request
    {
        std::shared_ptr<std::filesystem::path> asset;
        Placement placement;
        std::vector<std::filesystem::path> sources;
        Placement onModel;
        bool internalCopy = false;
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
        const std::vector<std::filesystem::path>& sources, const std::filesystem::path& projectRoot);
    void PickFiles();

    std::filesystem::path root, current;
    AssetPreviews previews;
    std::vector<Entry> entries;
    std::vector<std::filesystem::path> breadcrumbs;
    std::unordered_map<std::filesystem::path, std::weak_ptr<Model>> cache;
    std::vector<std::weak_ptr<std::filesystem::path>> references;
    std::filesystem::path contextItem, renameItem, anchor;
    std::set<std::filesystem::path> selection;
    SelectionBox<decltype(selection)> selectionBox;
    using AssetRef = std::shared_ptr<std::filesystem::path>;
    std::vector<AssetRef> clipboard;
    bool cut = false;
    struct Deleted
    {
        std::filesystem::path file;
        AssetRef parent;
    };
    std::vector<std::vector<Deleted>> trashHistory;
    int focusedFrame = -2;
    void Shortcuts();
    void StoreSelection(bool move);
    void Paste();
    void CopyTo(const std::set<std::filesystem::path>& sources, const std::filesystem::path& destination);
    void DeleteSelection();
    void RestoreDeleted();
    void Select(size_t index, bool ctrl, bool shift);
    void ClearSelection();
    void MoveSelection(const std::filesystem::path& destination);
    unsigned moveRevision = 0;
    bool refresh = true;
    float iconSize = 64;
    bool focusRename = false;
    char folderName[1024]{};
    std::string message;

    void Refresh();
    void CreateFolder();
    void BeginRename(std::filesystem::path path);
    void SaveName();
    bool Move(const std::filesystem::path& source, const std::filesystem::path& target);
    void DrawContextMenu();
    void DrawBreadcrumbs();
    void FolderTarget(const std::filesystem::path& destination);
    std::filesystem::path AcceptDrop(bool folders);
};
