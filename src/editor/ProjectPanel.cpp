#define NOMINMAX
#include "ProjectPanel.h"
#include "CanvasEditor.h"
#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>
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
        breadcrumbs = {root};
        if (current != root)
            for (const auto& part : current.lexically_relative(root))
                breadcrumbs.push_back(breadcrumbs.back() / part);
        for (const auto& item : fs::directory_iterator(current))
        {
            if (item.is_symlink())
                continue;
            const bool folder = item.is_directory();
            if (folder || item.is_regular_file())
                entries.push_back({item.path(), folder, !folder && IsModel(item.path()), item.path().filename().u8string()});
        }
        std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b)
        {
            if (a.folder != b.folder)
                return a.folder;
            return a.path < b.path;
        });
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

ProjectPanel::Result ProjectPanel::CopyFiles(const fs::path& directory, const std::vector<fs::path>& sources)
{
    Result result;
    for (const auto& source : sources)
    {
        try
        {
            if (!fs::is_regular_file(source))
                continue;
            auto destination = directory / source.filename();
            if (fs::exists(destination) && fs::equivalent(source, destination))
            {
                result.copied.push_back(destination);
                continue;
            }
            for (int suffix = 2; fs::exists(destination); ++suffix)
                destination = directory / fs::u8path(source.stem().u8string() + " " +
                    std::to_string(suffix) + source.extension().u8string());
            fs::copy_file(source, destination);
            result.copied.push_back(destination);
        }
        catch (const fs::filesystem_error&)
        {
            continue;
        }
    }
    if (result.copied.size() != sources.size())
        result.error = "Imported " + std::to_string(result.copied.size()) + " of " +
            std::to_string(sources.size()) + " files.";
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
                worker = std::async(std::launch::async, CopyFiles, path, std::move(request.sources));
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

void ProjectPanel::BeginRename(const fs::path& path)
{
    renameItem = path;
    std::snprintf(folderName, sizeof(folderName), "%s", path.filename().u8string().c_str());
    focusRename = true;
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
    Move(renameItem, renameItem.parent_path() / fs::u8path(name));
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
    ImGui::EndDragDropTarget();
    if (source.empty() || source == destination)
        return;
    Move(source, destination / source.filename());
}

void ProjectPanel::Move(const fs::path& source, const fs::path& target)
{
    try
    {
        if (worker.valid() && Inside(*requests.front().asset, source))
        {
            message = "This item is being imported.";
            return;
        }
        const auto destination = target.parent_path();
        if (source.parent_path() != current || !Inside(source, root) ||
            !Inside(destination, root) || fs::exists(target) || Inside(destination, source))
        {
            message = "Cannot move here. Check the folder or file name.";
            return;
        }
        fs::rename(source, target);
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
    }
    catch (const fs::filesystem_error& e)
    {
        message = "Cannot move item. " + e.code().message();
    }
}

void ProjectPanel::DrawContextMenu()
{
    if (ImGui::BeginPopup("Project actions"))
    {
        if (ImGui::MenuItem("New Folder"))
            CreateFolder();
#ifdef _WIN32
        if (ImGui::MenuItem("Import Files..."))
            PickFiles();
#endif
        if (!contextItem.empty())
        {
            if (ImGui::MenuItem("Rename"))
            {
                BeginRename(contextItem);
            }
            if (current != root && ImGui::MenuItem("Move up one folder"))
                Move(contextItem, current.parent_path() / contextItem.filename());
        }
        if (ImGui::MenuItem("Refresh"))
        {
            refresh = true;
            message.clear();
            cache.clear();
        }
        ImGui::EndPopup();
    }
}

static void DrawAssetIcon(ImDrawList& draw, ImVec2 center, float size, bool folder, bool model)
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
        const ImU32 paper = IM_COL32(186,203,227,255);
        draw.AddRectFilled(point(-0.33f,-0.43f), point(0.1f,0.42f), paper);
        draw.AddRectFilled(point(0.1f,-0.2f), point(0.33f,0.42f), paper);
        draw.AddTriangleFilled(point(0.1f,-0.43f), point(0.33f,-0.2f), point(0.1f,-0.2f), IM_COL32(116,145,186,255));
        for (float y : {-0.06f, 0.08f, 0.22f})
            draw.AddLine(point(-0.2f,y), point(0.2f,y), IM_COL32(93,116,147,255), 1.6f);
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

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {4, 6});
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
            ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(151, 199, 255, 255));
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
    const bool resetScroll = refresh && (breadcrumbs.empty() || current != breadcrumbs.back());
    if (refresh)
        Refresh();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Project Window");
    if (Busy())
    {
        ImGui::SameLine();
        ImGui::TextColored({0.55f,0.78f,1,1}, "%s (%zu)", requests.front().placement ? "Loading" : "Importing", requests.size());
    }
    ImGui::SameLine();
    DrawBreadcrumbs();

    if (!message.empty())
    {
        if (ImGui::SmallButton("x##clear"))
            message.clear();
        ImGui::SameLine();
        ImGui::TextUnformatted(message.c_str());
        ImGui::SetItemTooltip("%s", message.c_str());
    }

    fs::path clicked;
    ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(76, 98, 128, 255));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {8, 8});
    if (resetScroll)
        ImGui::SetNextWindowScroll({0, 0});
    ImGui::BeginChild("Files", {0, 0}, ImGuiChildFlags_Borders);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    const auto& io = ImGui::GetIO();
    if (ImGui::IsWindowHovered() && io.KeyCtrl && io.MouseWheel != 0)
        iconSize = std::clamp(iconSize + 6 * io.MouseWheel, 24.0f, 96.0f);

    const auto& style = ImGui::GetStyle();
    const float available = ImGui::GetContentRegionAvail().x;
    const int columns = std::max(1, static_cast<int>((available + style.ItemSpacing.x) / (iconSize + 56)));
    const float width = (available + style.ItemSpacing.x) / columns - style.ItemSpacing.x;
    const float height = iconSize + ImGui::GetFrameHeight() + 8;
    const float stride = height + style.ItemSpacing.y;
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
                const ImVec2 pos(start.x + col * (width + style.ItemSpacing.x), start.y + row * stride);
                ImGui::SetCursorScreenPos(pos);
                const bool editing = renameItem == item.path;
                const bool pressed = ImGui::InvisibleButton("##asset", {width, editing ? iconSize + 8 : height});
                if (pressed && item.folder && !editing)
                {
                    current = item.path;
                    refresh = true;
                    message.clear();
                    ImGui::SetScrollY(0);
                }
                auto& draw = *ImGui::GetWindowDrawList();
                if (ImGui::IsItemHovered() || editing)
                    draw.AddRectFilled(pos, {pos.x+width, pos.y+height}, ImGui::GetColorU32(ImGuiCol_HeaderHovered), 5);
                DrawAssetIcon(draw, {pos.x + width/2, pos.y + 4 + iconSize/2}, iconSize, item.folder, item.model);
                if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
                    clicked = item.path;

                if (!editing && ImGui::BeginDragDropSource())
                {
                    const auto path = item.path.u8string();
                    ImGui::SetDragDropPayload(item.folder ? "ASSET_FOLDER" : "ASSET_FILE",
                        path.c_str(), path.size() + 1);
                    ImGui::TextUnformatted(item.name.c_str());
                    ImGui::EndDragDropSource();
                }
                if (item.folder)
                    FolderTarget(item.path);

                const float labelY = pos.y + iconSize + 8;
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
                    if (enter || ImGui::IsItemDeactivated())
                    {
                        if (!ImGui::IsKeyPressed(ImGuiKey_Escape))
                            SaveName();
                        renameItem.clear();
                    }
                }
                else
                {
                    const float textWidth = ImGui::CalcTextSize(item.name.c_str()).x;
                    const float x = pos.x + std::max(2.0f, (width - textWidth) / 2);
                    draw.PushClipRect(pos, {pos.x + width - 2, pos.y + height}, true);
                    draw.AddText({x, labelY + 2}, ImGui::GetColorU32(ImGuiCol_Text), item.name.c_str());
                    draw.PopClipRect();
                    if (textWidth > width - 4)
                        ImGui::SetItemTooltip("%s", item.name.c_str());
                }
                ImGui::PopID();
            }
        }
    }
    ImGui::EndChild();
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
    {
        contextItem = clicked;
        ImGui::OpenPopup("Project actions");
    }
    DrawContextMenu();
}
