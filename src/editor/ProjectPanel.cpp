#define NOMINMAX
#include "EditorTheme.h"
#include "ProjectPanel.h"
#include "CanvasEditor.h"
#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#endif
#include <imgui.h>
#include <algorithm>
#include <assimp/Importer.hpp>
#include <cctype>
#include <cstdio>
#include <stdexcept>

namespace fs = std::filesystem;

namespace
{
bool IsLink(const fs::path& path)
{
    const auto attributes = GetFileAttributesW(path.c_str());
    return attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT);
}

bool Inside(const fs::path& path, const fs::path& root)
{
    const auto relative = fs::weakly_canonical(path).lexically_relative(root);
    return !relative.empty() && *relative.begin() != "..";
}
}

ProjectPanel::ProjectPanel(fs::path directory) : root(std::move(directory)), current(root) {}

bool ProjectPanel::IsModel(const fs::path& path) const
{
    static const Assimp::Importer formats;
    auto ext = path.extension().u8string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) { return std::tolower(ch); });
    return ext.size() > 1 && formats.IsExtensionSupported(ext);
}

std::shared_ptr<fs::path> ProjectPanel::Reference(const fs::path& path)
{
    references.erase(std::remove_if(references.begin(), references.end(),
        [](const auto& item) { return item.expired(); }), references.end());
    for (auto& weak : references)
        if (auto existing = weak.lock(); existing && *existing == path)
            return existing;
    auto reference = std::make_shared<fs::path>(path);
    references.emplace_back(reference);
    return reference;
}

bool ProjectPanel::HasKeyboardFocus() const
{
    return focusedFrame == ImGui::GetFrameCount() - 1;
}

void ProjectPanel::ClearSelection()
{
    anchor.clear();
    selection.clear();
}

void ProjectPanel::Select(size_t index, bool ctrl, bool shift)
{
    const auto& path = entries[index].path;
    if (!ctrl) selection.clear();
    if (shift && !anchor.empty())
    {
        auto start = std::find_if(entries.begin(),entries.end(),[&](const Entry& e){return e.path == anchor;});
        if (start != entries.end())
        {
            const auto first = size_t(start - entries.begin());
            for (auto i = std::min(first,index); i <= std::max(first,index); ++i)
                selection.insert(entries[i].path);
            return;
        }
    }
    anchor = path;
    if (!ctrl || shift || !selection.erase(path)) selection.insert(path);
}

void ProjectPanel::Refresh()
{
    refresh = false;
    entries.clear();
    try
    {
        fs::create_directories(root);
        root = fs::canonical(root);
        if (!Inside(current, root) || !fs::is_directory(current))
            current = root;
        current = fs::canonical(current);
        if (breadcrumbs.empty() || breadcrumbs.back() != current) ClearSelection();
        breadcrumbs = {root};
        if (current != root)
            for (const auto& part : current.lexically_relative(root))
                breadcrumbs.push_back(breadcrumbs.back() / part);
        for (const auto& item : fs::directory_iterator(current))
        {
            if ((current == root && !_wcsicmp(item.path().filename().c_str(),L".mest-trash")) || IsLink(item.path()))
                continue;
            const bool folder = item.is_directory();
            if (folder || item.is_regular_file())
            {
                const auto ext = item.path().extension().wstring();
                const bool animation = !folder && (!_wcsicmp(ext.c_str(),L".mestanim") || !_wcsicmp(ext.c_str(),L".bvh") ||
                    !_wcsicmp(ext.c_str(),L".md5anim"));
                std::error_code error;
                entries.push_back({item.path(), folder, !folder && IsModel(item.path()),
                    !folder && !_wcsicmp(ext.c_str(),L".mestcontroller"), animation,
                    !folder && IsImageFile(item.path()), item.path().filename().u8string(), item.last_write_time(error)});
            }
        }
        std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b)
        {
            if (a.folder != b.folder)
                return a.folder;
            return a.path < b.path;
        });
        // A refresh may reorder entries while an import finishes.
        if (!selection.empty() || !anchor.empty())
        {
            std::set<fs::path> retained;
            bool foundAnchor = false;
            for (const auto& e : entries)
            {
                if (selection.count(e.path)) retained.insert(e.path);
                foundAnchor |= e.path == anchor;
            }
            selection.swap(retained);
            if (!foundAnchor) anchor.clear();
        }
    }
    catch (const fs::filesystem_error& e)
    {
        message = "Cannot open Assets. " + e.code().message();
    }
}

void ProjectPanel::Import(int count, const char** paths, Placement onModel)
{
    if (refresh)
        Refresh();
    Request request{Reference(current), {}, {}};
    request.onModel = std::move(onModel);
    for (int i = 0; i < count; ++i)
        request.sources.emplace_back(fs::u8path(paths[i]));
    if (!request.sources.empty())
        requests.push_back(std::move(request));
}

void ProjectPanel::PickFiles()
{
#ifdef _WIN32
    std::vector<wchar_t> buffer(65536);
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = GetActiveWindow();
    dialog.lpstrFilter = L"All files\0*.*\0";
    dialog.lpstrFile = buffer.data();
    dialog.nMaxFile = static_cast<DWORD>(buffer.size());
    dialog.Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&dialog))
        return;
    const fs::path first(buffer.data());
    const wchar_t* name = buffer.data() + first.native().size() + 1;
    Request request{Reference(current), {}, {}};
    if (!*name)
        request.sources.push_back(first);
    while (*name)
    {
        request.sources.push_back(first / name);
        name += std::wcslen(name) + 1;
    }
    requests.push_back(std::move(request));
#endif
}

ProjectPanel::Result ProjectPanel::CopyFiles(const fs::path& directory, const std::vector<fs::path>& sources,
    const fs::path& projectRoot)
{
    Result result;
    for (const auto& source : sources)
    {
        try
        {
            const bool internal = !projectRoot.empty();
            const bool folder = internal && fs::is_directory(source);
            if (internal && (IsLink(source) || !Inside(source,projectRoot) || !Inside(directory,projectRoot) ||
                source == projectRoot || (folder && Inside(directory,source)))) continue;
            if (!folder && !fs::is_regular_file(source)) continue;
            auto destination = directory / source.filename();
            if (!internal && fs::exists(destination) && fs::equivalent(source, destination))
            {
                result.copied.push_back(destination);
                continue;
            }
            const auto stem = folder ? source.filename() : source.stem();
            const auto ext = folder ? fs::path{} : source.extension();
            for (int suffix = 2; fs::exists(destination); ++suffix)
                destination = directory / fs::u8path(stem.u8string()+" "+std::to_string(suffix)+ext.u8string());
            if (folder)
            {
                // Do not follow links or merge with a pre-existing destination.
                if (!fs::create_directory(destination)) continue;
                for (const auto& child : fs::recursive_directory_iterator(source))
                {
                    if (IsLink(child.path()) || !Inside(child.path(),source))
                        throw std::runtime_error("Cannot copy linked folders.");
                    const auto target = destination / child.path().lexically_relative(source);
                    if (child.is_directory())
                    {
                        if (!fs::create_directory(target)) throw std::runtime_error("Copy conflict.");
                    }
                    else fs::copy_file(child.path(),target);
                }
            }
            else fs::copy_file(source, destination);
            result.copied.push_back(destination);
        }
        catch (const std::exception&)
        {
            continue;
        }
    }
    if (result.copied.size() != sources.size())
        result.error = (projectRoot.empty() ? "Imported " : "Copied ") + std::to_string(result.copied.size()) +
            " of " + std::to_string(sources.size()) + " items. Check the destination.";
    return result;
}

void ProjectPanel::Place(const fs::path& path, Placement callback)
{
    if (!IsModel(path))
    {
        callback(path, {});
        return;
    }
    requests.push_back({Reference(path), std::move(callback), {}});
}

void ProjectPanel::UpdateImports()
{
    if (requests.empty())
        return;
    auto& request = requests.front();
    const auto& path = *request.asset;
    try
    {
        if (!worker.valid())
        {
            if (!Inside(path, root))
                throw std::runtime_error("File is outside Assets.");
            if (!request.placement)
            {
                worker = std::async(std::launch::async, CopyFiles, path, std::move(request.sources),
                    request.internalCopy ? root : fs::path{});
                return;
            }
            if (auto model = cache[path].lock())
            {
                request.placement(path, model);
                requests.pop_front();
                return;
            }
            // Serialize loads to limit peak memory and avoid parallel Blender processes.
            worker = std::async(std::launch::async, [file = path] { return Result{LoadModel(file), {}}; });
            return;
        }
        if (worker.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        auto result = worker.get();
        message = result.error;
        if (result.model)
        {
            result.model->Upload();
            cache[path] = result.model;
            request.placement(path, result.model);
        }
        else
        {
            refresh = true;
            if (request.internalCopy && current == path && !result.copied.empty())
            {
                selection = {result.copied.begin(),result.copied.end()};
                anchor = result.copied.front();
            }
            if (request.onModel)
                for (const auto& file : result.copied)
                    if (IsModel(file) || IsImageFile(file))
                        Place(file, request.onModel);
        }
    }
    catch (const std::exception& e)
    {
        message = e.what();
    }
    requests.pop_front();
}

void ProjectPanel::BeginRename(fs::path path)
{
    selection = {path};
    anchor = renameItem = path;
    std::snprintf(folderName, sizeof(folderName), "%s", path.filename().u8string().c_str());
    focusRename = true;
}

bool ProjectPanel::IsScript(const fs::path& path)
{
    return !_wcsicmp(path.extension().c_str(), L".cpp");
}

std::shared_ptr<fs::path> ProjectPanel::CreateScript(bool rename)
{
    static constexpr char source[] = R"cpp(#include <Script.h>

class NewBehaviour : public Script
{
public:
    using Script::Script;

    void Start() override
    {
        // if (label) label.text = "Ready";
    }

    void Update() override
    {
        // transform.rotation.y += 90.0f * deltaTime;
    }
};

SCRIPT(NewBehaviour)
)cpp";
    try
    {
        if (refresh) Refresh();
        if (!Inside(current, root)) throw std::runtime_error("Folder is outside Assets.");
        for (int n = 1; ; ++n)
        {
            auto path = current / ("NewBehaviour" + (n == 1 ? std::string{} : std::to_string(n)) + ".cpp");
            HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file == INVALID_HANDLE_VALUE)
            {
                if (GetLastError() == ERROR_FILE_EXISTS) continue;
                throw std::runtime_error("Cannot create script in this folder.");
            }
            DWORD bytes = 0;
            bool ok = WriteFile(file,source,sizeof(source)-1,&bytes,nullptr) && bytes == sizeof(source)-1;
            CloseHandle(file);
            if (!ok)
            {
                DeleteFileW(path.c_str());
                throw std::runtime_error("Cannot write script.");
            }
            message.clear();
            refresh = true;
            if (rename) BeginRename(path);
            else { selection = {path}; anchor = path; }
            return Reference(path);
        }
    }
    catch (const std::exception& e) { message = e.what(); return {}; }
}

void ProjectPanel::EditScript(const fs::path& path)
{
    std::error_code ec;
    if (!IsScript(path) || !fs::is_regular_file(path,ec)) { message = "Missing script."; return; }
    if (reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr,L"open",path.c_str(),nullptr,nullptr,SW_SHOW)) <= 32)
    {
        const auto argument = L"\"" + path.wstring() + L"\"";
        if (reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr,L"open",L"notepad.exe",argument.c_str(),nullptr,SW_SHOW)) <= 32)
            message = "Cannot open the script editor.";
    }
}

void ProjectPanel::CreateFolder()
{
    try
    {
        if (!Inside(current, root))
            throw std::runtime_error("Folder is outside Assets.");
        fs::path path = current / "New Folder";
        for (int suffix = 2; fs::exists(path) || !fs::create_directory(path); ++suffix)
            path = current / ("New Folder " + std::to_string(suffix));
        message.clear();
        refresh = true;
        BeginRename(path);
    }
    catch (const std::exception& e)
    {
        message = e.what();
    }
}

void ProjectPanel::SaveName()
{
    const std::string name(folderName);
    if (name.empty() || name == renameItem.filename().u8string())
        return;
    if (name.find_first_of("<>:\"/\\|?*") != std::string::npos || name.back() == '.' || name.back() == ' ')
    {
        message = "Enter a valid name.";
        return;
    }
    auto filename = fs::u8path(name);
    if (IsScript(renameItem) && !IsScript(filename) && !fs::is_directory(renameItem)) filename += ".cpp";
    Move(renameItem, renameItem.parent_path() / filename);
}

fs::path ProjectPanel::AcceptDrop(bool folders)
{
    const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("ASSET_FILE");
    if (!payload && folders)
        payload = ImGui::AcceptDragDropPayload("ASSET_FOLDER");
    return payload ? fs::u8path(static_cast<const char*>(payload->Data)) : fs::path{};
}

fs::path ProjectPanel::AcceptSceneDrop()
{
    if (!ImGui::BeginDragDropTarget())
        return {};
    const auto path = AcceptDrop(false);
    ImGui::EndDragDropTarget();
    return path;
}

void ProjectPanel::FolderTarget(const fs::path& destination)
{
    if (!ImGui::BeginDragDropTarget())
        return;
    const auto source = AcceptDrop(true);
    const bool group = ImGui::AcceptDragDropPayload("PROJECT_GROUP") != nullptr;
    ImGui::EndDragDropTarget();
    if (ImGui::GetIO().KeyCtrl && (group || !source.empty()))
    {
        if (group) CopyTo(selection,destination);
        else CopyTo({source},destination);
        return;
    }
    if (group)
    {
        MoveSelection(destination);
        return;
    }
    if (source.empty() || source == destination)
        return;
    Move(source, destination / source.filename());
}

void ProjectPanel::MoveSelection(const fs::path& destination)
{
    if (selection.count(destination))
    {
        message = "Choose a folder outside the selection.";
        return;
    }
    // Move updates selection. Keep failed items selected and never overwrite a conflict.
    const auto sources = selection;
    for (const auto& source : sources)
        Move(source, destination / source.filename());
    if (!selection.empty())
        message = "Could not move " + std::to_string(selection.size()) + " selected item(s). Check for duplicate names or active imports.";
}

void ProjectPanel::StoreSelection(bool move)
{
    clipboard.clear();
    for (const auto& path : selection)
        clipboard.push_back(Reference(path));
    cut = move;
    message.clear();
}

void ProjectPanel::CopyTo(const std::set<fs::path>& sources, const fs::path& destination)
{
    if (sources.empty()) return;
    if (sources.count(destination))
    {
        message = "Choose a folder outside the selection.";
        return;
    }
    Request request{Reference(destination), {}, {sources.begin(),sources.end()}};
    request.internalCopy = true;
    requests.push_back(std::move(request));
}

void ProjectPanel::Paste()
{
    if (clipboard.empty()) return;
    if (!cut)
    {
        std::set<fs::path> paths;
        for (const auto& item : clipboard) paths.insert(*item);
        CopyTo(paths,current);
        return;
    }

    std::vector<AssetRef> failed;
    ClearSelection();
    for (const auto& item : clipboard)
    {
        // Move also rewrites tracked paths, including the clipboard reference.
        const auto source = *item;
        const auto target = current / source.filename();
        if (source == target || Move(source,target))
            selection.insert(target);
        else
            failed.push_back(item);
    }
    if (!selection.empty()) anchor = *selection.begin();
    clipboard.swap(failed);
    cut = !clipboard.empty();
    if (cut) message = "Some items could not be moved. Check for duplicate names or nested folders.";
}

void ProjectPanel::DeleteSelection()
{
    if (selection.empty()) return;
    try
    {
        // Keep each batch recoverable even after the editor closes.
        const auto trash = root / ".mest-trash";
        fs::create_directory(trash);
        if (IsLink(trash) || !Inside(trash,root)) throw std::runtime_error("Invalid trash folder.");
        const auto batch = trash / std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
        if (!fs::create_directory(batch)) throw std::runtime_error("Cannot create trash folder.");
        const auto destination = batch / current.lexically_relative(root);
        fs::create_directories(destination);
        const auto parent = Reference(current);
        const auto sources = selection;
        std::vector<Deleted> deleted;
        for (const auto& source : sources)
        {
            const auto file = destination / source.filename();
            if (Move(source,file)) deleted.push_back({file,parent});
        }
        if (!deleted.empty())
        {
            trashHistory.push_back(std::move(deleted));
            clipboard.erase(std::remove_if(clipboard.begin(),clipboard.end(),[&](const AssetRef& item) {
                return Inside(*item,trash);
            }),clipboard.end());
            if (clipboard.empty()) cut = false;
            message = selection.empty() ? "Moved to trash. Ctrl+Z to restore." : "Some selected items could not be moved to trash.";
        }
    }
    catch (const std::exception& e) { message = e.what(); }
}

void ProjectPanel::RestoreDeleted()
{
    if (trashHistory.empty()) return;
    auto& batch = trashHistory.back();
    ClearSelection();
    batch.erase(std::remove_if(batch.begin(),batch.end(),[&](const Deleted& item) {
        const auto target = *item.parent / item.file.filename();
        if (!Move(item.file,target)) return false;
        if (*item.parent == current) selection.insert(target);
        return true;
    }),batch.end());
    if (!selection.empty()) anchor = *selection.begin();
    if (batch.empty()) trashHistory.pop_back();
    else message = "Some items could not be restored. Check their original folders for duplicate names.";
}

void ProjectPanel::Shortcuts()
{
    const auto& io = ImGui::GetIO();
    if (io.WantTextInput || io.KeyAlt || !renameItem.empty() || ImGui::GetDragDropPayload() ||
        ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup)) return;
    auto pressed = [](ImGuiKey key) { return ImGui::IsKeyPressed(key,false); };
    if (pressed(ImGuiKey_Escape))
    {
        ClearSelection();
        if (cut) { clipboard.clear(); cut = false; }
    }
    else if (io.KeyCtrl && pressed(ImGuiKey_A) && !entries.empty())
    {
        anchor = entries.front().path;
        for (const auto& entry : entries) selection.insert(entry.path);
    }
    else if (io.KeyCtrl && pressed(ImGuiKey_V)) Paste();
    else if (io.KeyCtrl && !io.KeyShift && pressed(ImGuiKey_Z)) RestoreDeleted();
    else if (!selection.empty())
    {
        if (io.KeyCtrl && pressed(ImGuiKey_C)) StoreSelection(false);
        else if (io.KeyCtrl && pressed(ImGuiKey_X)) StoreSelection(true);
        else if (io.KeyCtrl && pressed(ImGuiKey_D)) CopyTo(selection,current);
        else if (!io.KeyCtrl && (pressed(ImGuiKey_Delete) || pressed(ImGuiKey_X))) DeleteSelection();
        else if (pressed(ImGuiKey_F2) && selection.size() == 1) BeginRename(*selection.begin());
    }
}

bool ProjectPanel::Move(const fs::path& source, const fs::path& target)
{
    try
    {
        if (std::any_of(requests.begin(),requests.end(),[](const Request& r){return r.internalCopy;}) ||
            (worker.valid() && Inside(*requests.front().asset, source)))
        {
            message = "Wait for the current file operation to finish.";
            return false;
        }
        const auto destination = target.parent_path();
        if (source == root || IsLink(source) || !Inside(source, root) ||
            (destination == root && !_wcsicmp(target.filename().c_str(),L".mest-trash")) ||
            !fs::is_directory(destination) || IsLink(destination) ||
            !Inside(destination, root) || fs::exists(target) || Inside(destination, source))
        {
            message = "Cannot move here. Check the folder or file name.";
            return false;
        }
        fs::rename(source, target);
        ++moveRevision;
        if (selection.erase(source) && destination == current) selection.insert(target);
        if (anchor == source) anchor = destination == current ? target : fs::path{};
        std::unordered_map<fs::path, std::weak_ptr<Model>> updated;
        for (const auto& [path, model] : cache)
        {
            if (model.expired())
                continue;
            const auto relative = path.lexically_relative(source);
            if (path == source)
                updated[target] = model;
            else if (!relative.empty() && *relative.begin() != "..")
                updated[target / relative] = model;
            else
                updated[path] = model;
        }
        cache.swap(updated);
        for (auto& weak : references)
        {
            if (auto path = weak.lock())
            {
                const auto relative = path->lexically_relative(source);
                if (*path == source)
                    *path = target;
                else if (!relative.empty() && *relative.begin() != "..")
                    *path = target / relative;
            }
        }
        refresh = true;
        message.clear();
        return true;
    }
    catch (const fs::filesystem_error& e)
    {
        message = "Cannot move item. " + e.code().message();
    }
    return false;
}

void ProjectPanel::DrawContextMenu()
{
    if (ImGui::BeginPopup("Project actions"))
    {
        if (ImGui::MenuItem("New C++ Script"))
            CreateScript(true);
        if (ImGui::MenuItem("New Folder"))
            CreateFolder();
#ifdef _WIN32
        if (ImGui::MenuItem("Import Files..."))
            PickFiles();
#endif
        ImGui::Separator();
        if (!contextItem.empty())
        {
            if (ImGui::MenuItem("Cut","Ctrl+X")) StoreSelection(true);
            if (ImGui::MenuItem("Copy","Ctrl+C")) StoreSelection(false);
            if (ImGui::MenuItem("Duplicate","Ctrl+D")) CopyTo(selection,current);
            if (ImGui::MenuItem("Rename","F2",false,selection.size() == 1)) BeginRename(contextItem);
            if (current != root && ImGui::MenuItem("Move up one folder"))
                MoveSelection(current.parent_path());
            if (ImGui::MenuItem("Move to trash","Delete")) DeleteSelection();
        }
        if (ImGui::MenuItem("Paste","Ctrl+V",false,!clipboard.empty())) Paste();
        if (ImGui::MenuItem("Restore last deletion","Ctrl+Z",false,!trashHistory.empty())) RestoreDeleted();
        ImGui::Separator();
        if (ImGui::MenuItem("Refresh"))
        {
            refresh = true;
            message.clear();
            cache.clear();
        }
        ImGui::EndPopup();
    }
}

static void DrawAssetIcon(ImDrawList& draw, ImVec2 center, float size, bool folder, bool model, bool animation, bool image, bool controller)
{
    const auto point = [=](float x, float y)
    {
        return ImVec2(center.x + x * size, center.y + y * size);
    };
    if (folder)
    {
        draw.AddRectFilled(point(-0.48f,-0.34f), point(-0.06f,-0.15f), IM_COL32(223,155,61,255), size * 0.06f);
        draw.AddRectFilled(point(-0.48f,-0.24f), point(0.48f,0.35f), IM_COL32(223,155,61,255), size * 0.06f);
        draw.AddRectFilled(point(-0.42f,-0.19f), point(0.42f,0.14f), IM_COL32(255,237,190,255), size * 0.04f);
        draw.AddRectFilled(point(-0.48f,-0.12f), point(0.48f,0.36f), IM_COL32(255,202,97,255), size * 0.06f);
    }
    else if (controller)
    {
        const auto blue = IM_COL32(108,195,255,255);
        draw.AddLine(point(-.3f,0),point(.28f,-.24f),blue,size*.055f);
        draw.AddLine(point(-.3f,0),point(.28f,.24f),blue,size*.055f);
        for (const auto& p : {point(-.3f,0),point(.28f,-.24f),point(.28f,.24f)})
            draw.AddRectFilled({p.x-size*.17f,p.y-size*.11f},{p.x+size*.17f,p.y+size*.11f},blue,size*.04f);
    }
    else if (animation || image)
    {
        const auto accent = animation ? IM_COL32(189,156,255,255) : IM_COL32(108,216,195,255);
        draw.AddRectFilled(point(-.44f,-.35f),point(.44f,.35f),EditorTheme::Header,size*.08f);
        draw.AddRect(point(-.44f,-.35f),point(.44f,.35f),accent,size*.08f,0,size*.045f);
        if (animation)
            draw.AddTriangleFilled(point(-.12f,-.21f),point(.22f,0),point(-.12f,.21f),accent);
        else
        {
            draw.AddCircleFilled(point(-.21f,-.14f),size*.075f,accent);
            draw.AddTriangleFilled(point(-.36f,.24f),point(-.12f,-.03f),point(.12f,.24f),accent);
            draw.AddTriangleFilled(point(-.15f,.24f),point(.16f,-.16f),point(.36f,.24f),accent);
        }
    }
    else if (model)
    {
        const auto top = point(0,-0.47f);
        const auto left = point(-0.42f,-0.24f);
        const auto right = point(0.42f,-0.24f);
        const auto bottom = point(0,0.48f);
        draw.AddQuadFilled(top, right, center, left, IM_COL32(172,212,255,255));
        draw.AddQuadFilled(left, center, bottom, point(-0.42f,0.23f), IM_COL32(95,156,230,255));
        draw.AddQuadFilled(center, right, point(0.42f,0.23f), bottom, IM_COL32(62,111,180,255));
    }
    else
    {
        const ImU32 paper = EditorTheme::Icon;
        draw.AddRectFilled(point(-0.33f,-0.43f), point(0.1f,0.42f), paper);
        draw.AddRectFilled(point(0.1f,-0.2f), point(0.33f,0.42f), paper);
        draw.AddTriangleFilled(point(0.1f,-0.43f), point(0.33f,-0.2f), point(0.1f,-0.2f), IM_COL32(116,145,186,255));
        for (float y : {-0.06f, 0.08f, 0.22f})
            draw.AddLine(point(-0.2f,y), point(0.2f,y), EditorTheme::Hover, 1.6f);
    }
}

void ProjectPanel::DrawBreadcrumbs()
{
    if (breadcrumbs.empty())
        return;

    const auto label = [&](size_t index)
    {
        return index == 0 ? std::string("Assets") : breadcrumbs[index].filename().u8string();
    };
    const auto navigate = [&](size_t index)
    {
        current = breadcrumbs[index];
        refresh = true;
        message.clear();
    };

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {4, 2});
    ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(0, 0, 0, 0));
    const auto separator = []()
    {
        ImGui::SameLine(0, 2);
        ImGui::TextDisabled("/");
        ImGui::SameLine(0, 2);
    };
    const size_t last = breadcrumbs.size() - 1;
    const float divider = ImGui::CalcTextSize("/").x + 4;
    const auto width = [&](size_t i) { return ImGui::CalcTextSize(label(i).c_str(), nullptr, false).x + 8; };

    // Keep Assets and the current folder visible even on narrow windows.
    float space = ImGui::GetContentRegionAvail().x - width(0) - divider - width(last);
    size_t firstVisible = last;
    while (firstVisible > 1 && space >= width(firstVisible - 1) + divider)
    {
        --firstVisible;
        space -= width(firstVisible) + divider;
    }
    if (firstVisible > 1)
    {
        const float overflowWidth = ImGui::CalcTextSize("...").x + 8 + divider;
        while (firstVisible < last && space < overflowWidth)
        {
            space += width(firstVisible) + divider;
            ++firstVisible;
        }
    }

    for (size_t i = 0; i <= last; ++i)
    {
        if (i > 0)
            separator();
        if (i == 1 && firstVisible > 1)
        {
            if (ImGui::Button("..."))
                ImGui::OpenPopup("Parent folders");
            if (ImGui::BeginPopup("Parent folders"))
            {
                for (size_t hidden = 1; hidden < firstVisible; ++hidden)
                {
                    ImGui::PushID(static_cast<int>(hidden));
                    if (ImGui::MenuItem(label(hidden).c_str()))
                        navigate(hidden);
                    ImGui::PopID();
                }
                ImGui::EndPopup();
            }
            separator();
            i = firstVisible;
        }

        const auto name = label(i);
        if (i == last)
            ImGui::TextUnformatted(name.c_str());
        else
        {
            ImGui::PushID(static_cast<int>(i));
            ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Accent);
            if (ImGui::Button(name.c_str()))
                navigate(i);
            ImGui::PopStyleColor();
            FolderTarget(breadcrumbs[i]);
            ImGui::PopID();
        }
        ImGui::SetItemTooltip("%s", breadcrumbs[i].u8string().c_str());
    }
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
}

void ProjectPanel::Draw()
{
    previews.BeginFrame();
    const bool resetScroll = refresh && (breadcrumbs.empty() || current != breadcrumbs.back());
    if (refresh)
        Refresh();
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows))
    {
        focusedFrame = ImGui::GetFrameCount();
        Shortcuts();
    }
    if (Busy())
    {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored({0.55f,0.78f,1,1}, "%s (%zu)", requests.front().placement ? "Loading" : requests.front().internalCopy ? "Copying" : "Importing", requests.size());
        ImGui::SameLine();
    }
    DrawBreadcrumbs();
    if (selection.size() > 1)
    {
        ImGui::SameLine();
        ImGui::TextDisabled("%zu selected",selection.size());
    }

    if (!clipboard.empty())
    {
        ImGui::SameLine();
        ImGui::TextDisabled("%s %zu",cut ? "Cut" : "Copied",clipboard.size());
    }

    if (!message.empty())
    {
        if (ImGui::SmallButton("x##clear"))
            message.clear();
        ImGui::SameLine();
        ImGui::TextUnformatted(message.c_str());
        ImGui::SetItemTooltip("%s", message.c_str());
    }

    fs::path clicked;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, EditorTheme::Recess);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {5, 5});
    if (resetScroll)
        ImGui::SetNextWindowScroll({0, 0});
    ImGui::BeginChild("Files", {0, 0}, ImGuiChildFlags_Borders);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    const auto& io = ImGui::GetIO();
    bool overItem = false;
    if (ImGui::IsWindowHovered() && io.KeyCtrl && io.MouseWheel != 0)
        iconSize = std::clamp(iconSize + 6 * io.MouseWheel, 24.0f, 96.0f);

    // Keep the tiles close together as the window resizes. Reserve enough space
    // at the smallest zoom for the filename and inline rename field.
    constexpr float gap = 4, labelGap = 5;
    const float available = ImGui::GetContentRegionAvail().x;
    const float width = std::max(56.f, iconSize + 18);
    const int columns = std::max(1, int((available + gap) / (width + gap)));
    const float height = iconSize + labelGap + ImGui::GetFrameHeight();
    const float stride = height + gap;
    const ImVec2 start = ImGui::GetCursorScreenPos();
    ImGuiListClipper clipper;
    clipper.Begin((static_cast<int>(entries.size()) + columns - 1) / columns, stride);
    if (!renameItem.empty())
    {
        const auto found = std::find_if(entries.begin(), entries.end(), [&](const Entry& item)
            { return item.path == renameItem; });
        if (found == entries.end())
            renameItem.clear();
        else
            clipper.IncludeItemByIndex(static_cast<int>(found - entries.begin()) / columns);
    }
    while (clipper.Step())
    {
        for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
        {
            for (int col = 0; col < columns; ++col)
            {
                const int index = row * columns + col;
                if (index >= static_cast<int>(entries.size()))
                    break;
                const auto& item = entries[index];
                ImGui::PushID(item.name.c_str());
                const ImVec2 pos(start.x + col * (width + gap), start.y + row * stride);
                ImGui::SetCursorScreenPos(pos);
                const bool editing = renameItem == item.path;
                const bool pressed = ImGui::InvisibleButton("##asset", {width, editing ? iconSize + labelGap : height});
                const bool hovered = ImGui::IsItemHovered();
                overItem |= hovered;
                if (hovered && !editing && !item.folder && ImGui::IsMouseDoubleClicked(0) && IsScript(item.path))
                    EditScript(item.path);
                if (pressed && !editing && !ImGui::GetDragDropPayload())
                {
                    if (item.folder && !io.KeyCtrl && !io.KeyShift)
                    {
                        current = item.path;
                        refresh = true;
                        message.clear();
                        ImGui::SetScrollY(0);
                    }
                    else Select(index,io.KeyCtrl,io.KeyShift);
                }
                auto& draw = *ImGui::GetWindowDrawList();
                const bool selected = selection.count(item.path) != 0;
                const ImVec2 end{pos.x+width,pos.y+height};
                if (selected || hovered || editing)
                    draw.AddRectFilled(pos,end,selected ? EditorTheme::Selection : ImGui::GetColorU32(ImGuiCol_HeaderHovered),3);
                if (selected)
                    draw.AddRect(pos,end,item.path == anchor ? EditorTheme::Accent : EditorTheme::Selection,3);
                const auto* preview = ImGui::IsItemVisible() ?
                    previews.Get(item.path, item.modified, item.model, item.image, Busy()) : nullptr;
                const auto drawPreview = [&](ImDrawList& list, ImVec2 center, float size) {
                    if (!preview)
                    {
                        DrawAssetIcon(list,center,size,item.folder,item.model,item.animation,item.image,item.controller);
                        return;
                    }
                    const float w = size * .5f * std::min(1.f,preview->aspect);
                    const float h = size * .5f * std::min(1.f,1.f/preview->aspect);
                    list.AddImage(static_cast<ImTextureID>(preview->id),
                        {center.x-w,center.y-h},{center.x+w,center.y+h});
                };
                drawPreview(draw, {pos.x + width/2, pos.y + 3 + iconSize/2}, iconSize);
                if (cut && std::any_of(clipboard.begin(),clipboard.end(),[&](const AssetRef& ref){return *ref == item.path;}))
                    draw.AddRectFilled(pos,{end.x,pos.y+iconSize+labelGap},IM_COL32(30,30,30,125),3);
                if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
                    clicked = item.path;

                if (!editing && ImGui::BeginDragDropSource())
                {
                    if (!selected) Select(index,false,false);
                    const auto path = item.path.u8string();
                    const bool group = selection.size() > 1;
                    ImGui::SetDragDropPayload(group ? "PROJECT_GROUP" : item.folder ? "ASSET_FOLDER" : "ASSET_FILE",
                        path.c_str(), path.size() + 1);
                    auto center = ImGui::GetCursorScreenPos();
                    drawPreview(*ImGui::GetWindowDrawList(),{center.x+10,center.y+10},20);
                    ImGui::Dummy({20,20});
                    ImGui::SameLine();
                    if (group) ImGui::Text("%zu items",selection.size());
                    else ImGui::TextUnformatted(item.name.c_str());
                    ImGui::EndDragDropSource();
                }
                if (item.folder)
                    FolderTarget(item.path);

                const float labelY = pos.y + iconSize + labelGap;
                if (editing)
                {
                    ImGui::SetCursorScreenPos({pos.x, labelY});
                    if (focusRename)
                    {
                        ImGui::SetScrollHereY(0.5f);
                        ImGui::SetKeyboardFocusHere();
                        focusRename = false;
                    }
                    ImGui::SetNextItemWidth(width);
                    const bool enter = ImGui::InputText("##name", folderName, sizeof(folderName),
                        ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
                    overItem |= ImGui::IsItemHovered();
                    if (enter || ImGui::IsItemDeactivated())
                    {
                        if (!ImGui::IsKeyPressed(ImGuiKey_Escape))
                            SaveName();
                        renameItem.clear();
                    }
                }
                else
                {
                    const char* label = item.name.c_str();
                    float textWidth = ImGui::CalcTextSize(label).x;
                    const bool clipped = textWidth > width - 6;
                    std::string shortened;
                    if (clipped)
                    {
                        const char* endText = nullptr;
                        const float limit = width - 6 - ImGui::CalcTextSize("...").x;
                        ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize(), limit, 0, label, nullptr, &endText);
                        shortened.assign(label,endText);
                        shortened += "...";
                        label = shortened.c_str();
                        textWidth = ImGui::CalcTextSize(label).x;
                    }
                    const float x = pos.x + (width - textWidth) * .5f;
                    draw.AddText({x, labelY + 2}, ImGui::GetColorU32(ImGuiCol_Text), label);
                    if (preview && (item.image || item.model) && iconSize < 96 && ImGui::BeginItemTooltip())
                    {
                        const auto top = ImGui::GetCursorScreenPos();
                        drawPreview(*ImGui::GetWindowDrawList(), {top.x+48,top.y+48}, 96);
                        ImGui::Dummy({96,96});
                        ImGui::TextUnformatted(item.name.c_str());
                        ImGui::EndTooltip();
                    }
                    else if (clipped)
                        ImGui::SetItemTooltip("%s", item.name.c_str());
                }
                ImGui::PopID();
            }
        }
    }
    auto& grid = *ImGui::GetWindowDrawList();
    if (!overItem && ImGui::IsWindowHovered() && ImGui::IsMouseClicked(0) &&
        ImGui::IsMouseHoveringRect(grid.GetClipRectMin(),grid.GetClipRectMax()))
    {
        selectionBox.Begin(selection);
        if (!io.KeyCtrl && !io.KeyShift) ClearSelection();
    }
    if (selectionBox.Update(grid.GetClipRectMin(),grid.GetClipRectMax()))
    {
        auto result = selectionBox.Result();
        const int first = std::max(0,int((grid.GetClipRectMin().y-start.y)/stride));
        const int last = std::max(first,int((grid.GetClipRectMax().y-start.y)/stride)+1);
        for (int i = first*columns; i < last*columns && i < int(entries.size()); ++i)
        {
            const ImVec2 pos{start.x + (i%columns)*(width+gap),start.y + (i/columns)*stride};
            if (selectionBox.Intersects(pos,{pos.x+width,pos.y+height}))
                selectionBox.Include(result,entries[i].path);
        }
        selection = std::move(result);
        if (!selection.count(anchor)) anchor = selection.empty() ? fs::path{} : *selection.begin();
    }
    ImGui::EndChild();
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
    {
        if (clicked.empty()) ClearSelection();
        else if (!selection.count(clicked))
        {
            selection = {clicked};
            anchor = clicked;
        }
        contextItem = clicked;
        ImGui::OpenPopup("Project actions");
    }
    DrawContextMenu();
}
