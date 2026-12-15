#define NOMINMAX
#include "EditorTheme.h"
#include "AnimationEditor.h"
#include "SceneHistory.h"
#include "ComponentInspector.h"
#include "ProjectPanel.h"
#include <windows.h>
#include <commdlg.h>
#include <imgui.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <stdexcept>

namespace fs = std::filesystem;
namespace
{
fs::path Pick(ProjectPanel& project)
{
    wchar_t buffer[32768]{};
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = GetActiveWindow();
    dialog.lpstrInitialDir = project.Directory().c_str();
    dialog.lpstrTitle = L"Save animation";
    dialog.lpstrFilter = L"mestEngine animation\0*.mestanim\0";
    dialog.lpstrFile = buffer;
    dialog.nMaxFile = 32768;
    dialog.lpstrDefExt = L"mestanim";
    dialog.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_OVERWRITEPROMPT;
    if (!GetSaveFileNameW(&dialog))
    {
        if (CommDlgExtendedError()) throw std::runtime_error("Could not open the file dialog.");
        return {};
    }
    if (_wcsicmp(fs::path(buffer).extension().c_str(),L".mestanim"))
        throw std::runtime_error("Use .mestanim for editable clips.");
    return buffer;
}

template<class Items>
bool Choose(const char* id, int& index, const Items& items, float width)
{
    bool changed = false;
    ImGui::SetNextItemWidth(width);
    if (ImGui::BeginCombo(id,items[index].name.c_str()))
    {
        for (int i=0; i<int(items.size()); ++i)
        {
            ImGui::PushID(i);
            if (ImGui::Selectable(items[i].name.c_str(),i == index))
            {
                index = i;
                changed = true;
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s",items[index].name.c_str());
    return changed;
}

enum class Symbol { Folder, Film, States, Record, Play, Pause, Stop, Previous, Next, Key, Event, Delete, More };

bool Tool(Symbol icon, const char* hint, const char* label = "", bool active = false)
{
    const float h = ImGui::GetFrameHeight()+2;
    float w = *label ? ImGui::CalcTextSize(label).x+36 : h+3;
    const bool pressed = ImGui::InvisibleButton(hint,{w,h});
    auto& draw = *ImGui::GetWindowDrawList();
    auto a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    bool hover = ImGui::IsItemHovered();
    bool rec = icon == Symbol::Record;
    auto color = ImGui::GetColorU32(active ? EditorTheme::Text : EditorTheme::Icon);
    auto accent = ImGui::GetColorU32(rec ? IM_COL32(255,94,110,255) : EditorTheme::Accent);
    const bool tab = icon == Symbol::Folder || icon == Symbol::Film || icon == Symbol::States;
    auto bg = active ? (rec ? IM_COL32(104,39,54,255) : EditorTheme::Header) :
        hover ? EditorTheme::Hover : tab ? EditorTheme::Clear : EditorTheme::Control;
    draw.AddRectFilled(a,b,ImGui::GetColorU32(bg),4);
    if (tab && active) EditorTheme::UnderlineTab();
    else if (active) draw.AddLine({a.x+3,b.y-1},{b.x-3,b.y-1},accent,2);
    auto p = [&](float x,float y){ return ImVec2(a.x+13+x,a.y+h*.5f+y); };
    auto line = [&](float x,float y,float u,float v){ draw.AddLine(p(x,y),p(u,v),color,1.6f); };
    if (tab) accent = color;
    switch (icon)
    {
    case Symbol::Folder:
        draw.AddRectFilled(p(-7,-4),p(7,5),color,2);
        draw.AddRectFilled(p(-7,-6),p(-1,-2),color,1);
        break;
    case Symbol::Film:
        draw.AddRect(p(-7,-6),p(7,6),accent,2,0,1.5f);
        draw.AddTriangleFilled(p(-2,-3),p(3,0),p(-2,3),accent);
        break;
    case Symbol::States:
        line(-5,0,0,0); line(0,-5,0,5); line(0,-5,4,-5); line(0,5,4,5);
        for (auto c : {p(-5,0),p(5,-5),p(5,5)}) draw.AddCircleFilled(c,2.7f,accent);
        break;
    case Symbol::Record: draw.AddCircleFilled(p(0,0),5.5f,accent); break;
    case Symbol::Play: draw.AddTriangleFilled(p(-4,-6),p(6,0),p(-4,6),color); break;
    case Symbol::Pause:
        draw.AddRectFilled(p(-5,-6),p(-2,6),color); draw.AddRectFilled(p(2,-6),p(5,6),color); break;
    case Symbol::Stop: draw.AddRectFilled(p(-5,-5),p(5,5),color,1); break;
    case Symbol::Previous: case Symbol::Next:
    {
        int s = icon == Symbol::Next ? 1 : -1;
        draw.AddTriangleFilled(p(-4*s,-5),p(3*s,0),p(-4*s,5),color);
        line(5*s,-5,5*s,5); break;
    }
    case Symbol::Key: draw.AddQuadFilled(p(0,-6),p(6,0),p(0,6),p(-6,0),ImGui::GetColorU32(IM_COL32(251,191,90,255))); break;
    case Symbol::Event: line(-4,-6,-4,6); draw.AddTriangleFilled(p(-4,-6),p(6,-2),p(-4,2),accent); break;
    case Symbol::Delete: line(-4,-4,4,4); line(-4,4,4,-4); break;
    case Symbol::More: for (int i : {-5,0,5}) draw.AddCircleFilled(p(i,0),1.5f,color); break;
    }
    if (*label) draw.AddText(p(12,-ImGui::GetFontSize()/2),color,label);
    if (hover) ImGui::SetItemTooltip("%s",hint);
    return pressed;
}

int Ruler(AnimationClip& clip, double frame, int& dragFrame, bool& dragEvent, bool& save)
{
    auto p = ImGui::GetCursorScreenPos();
    float w = std::max(220.f,ImGui::GetContentRegionAvail().x);
    const float h = std::clamp(ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeight() - 10,66.f,120.f);
    const float row = (h-18)*.5f;
    const float keyY = p.y+18+row*.5f, eventY = keyY+row;
    ImGui::InvisibleButton("##tracks",{w,h});
    auto* draw = ImGui::GetWindowDrawList();
    const auto text = EditorTheme::Muted;
    const auto gold = IM_COL32(251,191,90,255);
    const auto blue = EditorTheme::Accent;
    draw->AddRectFilled(p,{p.x+w,p.y+h},EditorTheme::Recess,5);
    draw->AddText({p.x+8,keyY-7},text,"Transform");
    draw->AddText({p.x+8,eventY-7},text,"Events");
    float x0 = p.x+90, spacing = (w-115)/clip.end;
    auto x = [&](double f){return x0+float(f)*spacing;};
    int step = 1;
    while (spacing*step < 44) step *= 2;
    for (int f=0; f<=clip.end; f+=step)
    {
        draw->AddLine({x(f),p.y+19},{x(f),p.y+h-4},EditorTheme::Border);
        draw->AddText({x(f)-3,p.y+3},text,std::to_string(f).c_str());
    }
    draw->AddLine({x0,p.y+18+row},{x(clip.end),p.y+18+row},EditorTheme::Border);
    float last = -10;
    for (auto& [f,key] : clip.keys)
    {
        float a = x(f), b = keyY;
        if (a-last < 2) continue;
        draw->AddQuadFilled({a,b-5},{a+5,b},{a,b+5},{a-5,b},gold);
        last = a;
    }
    for (auto& [f,name] : clip.events)
    {
        float a = x(f), b = eventY;
        draw->AddTriangleFilled({a-5,b-5},{a+5,b-5},{a,b+5},blue);
        if (ImGui::IsItemHovered() && ImGui::IsMouseHoveringRect({a-5,b-7},{a+5,b+7}))
            ImGui::SetTooltip("%d   %s",f,name.c_str());
    }
    draw->AddLine({x(frame),p.y+18},{x(frame),p.y+h-2},blue,2);
    draw->AddCircleFilled({x(frame),p.y+18},4,blue);
    auto mouse = ImGui::GetMousePos();
    int target = int(std::round(std::clamp((mouse.x-x0)/spacing,0.f,float(clip.end))));
    if (ImGui::IsItemActivated())
    {
        dragFrame = -1;
        if (std::abs(mouse.x-x(target)) <= 6)
        {
            dragEvent = mouse.y >= p.y + 18 + row;
            if ((dragEvent && clip.events.count(target)) ||
                (std::abs(mouse.y-keyY) < 9 && clip.keys.count(target))) dragFrame = target;
        }
    }
    if (dragFrame >= 0 && ImGui::IsItemDeactivated())
    {
        auto move = [&](auto& markers) {
            if (markers.count(target) || !markers.count(dragFrame)) return;
            auto node = markers.extract(dragFrame);
            node.key() = target;
            markers.insert(std::move(node));
            save = true;
        };
        if (ImGui::IsItemHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
        {
            if (dragEvent) move(clip.events);
            else move(clip.keys);
        }
        dragFrame = -1;
        return save ? target : -1;
    }
    return ImGui::IsItemActive() ? target : -1;
}
}

namespace { bool Animated(const GameObject* o); }

void AnimationEditor::Menu(const GameObject* selected)
{
    if (ImGui::BeginMenu("Window"))
    {
        if (ImGui::MenuItem("Project Window",nullptr,tab == Tab::Project)) tab = Tab::Project;
        if (ImGui::MenuItem("Animation",nullptr,tab == Tab::Animation)) tab = Tab::Animation;
        if (Animated(selected) && ImGui::MenuItem("Animation States",nullptr,tab == Tab::States)) tab = Tab::States;
        ImGui::EndMenu();
    }
}

void AnimationEditor::Tabs(ProjectPanel& project, bool animated)
{
    if (Tool(Symbol::Folder,"Project Window","Project Window",tab == Tab::Project)) tab = Tab::Project;
    ImGui::SameLine();
    if (Tool(Symbol::Film,"Edit animation clips","Animation",tab == Tab::Animation)) tab = Tab::Animation;
    if (animated)
    {
        ImGui::SameLine();
        const auto* payload = ImGui::GetDragDropPayload();
        bool dragging = payload && payload->IsDataType("ASSET_FILE");
        if (Tool(Symbol::States,"Drop animation here or edit states","Animation States",tab == Tab::States || dragging))
            tab = Tab::States;
        if (auto path = project.AcceptSceneDrop(); !path.empty())
        {
            tab = Tab::States;
            drop = path;
        }
    }
    if (tab == Tab::Animation && !status.empty() && ImGui::GetContentRegionAvail().x > 620)
    {
        ImGui::SameLine(0,14);
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s",status.c_str());
        ImGui::SetItemTooltip("%s",status.c_str());
    }
    ImGui::Separator();
}

static void StateSpeed(AnimationState& clip, const char* label)
{
    ImGui::PushID(label);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    ImGui::SliderFloat("##rate",&clip.stateSpeed,.05f,4.f,"%.2fx",ImGuiSliderFlags_AlwaysClamp);
    ImGui::SetItemTooltip("Playback rate for this state. 0.50x is half speed.");
    ImGui::PopID();
}

namespace
{
bool Animated(const GameObject* o)
{
    return o && !o->ui && o->animator && o->Enabled(Component::Animator) && !o->animator->clips.empty();
}
bool IsController(const fs::path& path)
{
    return !_wcsicmp(path.extension().c_str(),L".mestcontroller");
}
void ParameterValue(ParameterType type, float& value);
}

static std::vector<fs::path> ControllerPaths(const Animator& a)
{
    std::vector<fs::path> files{*a.controller};
    for (const auto& state : a.clips) files.push_back(*state.file);
    return files;
}

void AnimationEditor::UpdatePaths(Scene& scene)
{
    for (auto it=paths.begin();it!=paths.end();)
        if (it->first.expired()) it=paths.erase(it);
        else ++it;

    for (auto& item : scene.GetObjects())
    {
        if (!item->animator || !item->animator->controller) continue;
        auto& a=*item->animator;
        auto it=paths.find(a.controller);
        if (it==paths.end()) continue;
        auto files=ControllerPaths(a);
        if (files==it->second) continue;
        // Trash and undo are temporary moves. Keep the original links on disk.
        if (std::any_of(files.begin(),files.end(),[](auto& file){
            return std::find(file.begin(),file.end(),fs::path(".mest-trash"))!=file.end();
        })) continue;
        try
        {
            if (simulate && item->id==owner)
            {
                auto copy=a;
                copy.parameters=previewDefaults;
                copy.SaveController();
            }
            else a.SaveController();
            it->second=std::move(files);
        }
        catch (const std::exception& e) { controllerError=e.what(); }
    }
}

void AnimationEditor::AssignController(GameObject& o, ProjectPanel& project, const fs::path& path, bool& dirty)
{
    // Load every dependency before replacing the current graph.
    Animator loaded=Animator::LoadController(path);
    loaded.controller=project.Reference(path);
    paths[loaded.controller]=ControllerPaths(loaded);
    for (auto& clip : loaded.clips) clip.file=project.Reference(*clip.file);
    if (o.animator)
    {
        loaded.autoPlay=o.animator->autoPlay;
        loaded.speed=o.animator->speed;
    }
    if (owner==o.id) Stop(o,dirty);
    o.animator=std::move(loaded);
    o.disabled.reset(size_t(Component::Animator));
    pendingController=0;
    controllerError.clear();
    player=AnimationPlayer{o.animator->entry};
    graph={};
    imported.reset();
    loadingFor=0;
    status.clear();
    tab=Animated(&o) ? Tab::States : Tab::Animation;
}

void AnimationEditor::Commit(Scene& scene, ProjectPanel& project)
{
    auto* o=scene.Find(pendingController);
    pendingController=0;
    if (!o || !o->animator || !o->animator->controller) return;
    auto& a=*o->animator;
    try
    {
        a.SaveController();
        history.ControllerSaved(a);
        paths[a.controller]=ControllerPaths(a);
        controllerError.clear();
        for (auto& item : scene.GetObjects())
        {
            if (item.get()==o || !item->animator || item->animator->controller!=a.controller) continue;
            auto& other=*item->animator;
            other.clips=a.clips;
            other.transitions=a.transitions;
            other.parameters=a.parameters;
            other.entry=a.entry;
        }
        project.RequestRefresh();
    }
    catch (const std::exception& e) { controllerError=e.what(); }
}

void AnimationEditor::TransitionInspector(GameObject& o)
{
    auto& a=*o.animator;
    auto& t=a.transitions[graph.edge];
    ImGui::SeparatorText("Transition");
    ImGui::TextWrapped("%s  ->  %s",a.clips[t.from].name.c_str(),a.clips[t.to].name.c_str());
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##rule",t.parameter<0 ? "On finish" : a.parameters[t.parameter].name.c_str()))
    {
        for (int i=-1;i<int(a.parameters.size());++i)
        {
            ImGui::PushID(i);
            if (ImGui::Selectable(i<0 ? "On finish" : a.parameters[i].name.c_str(),i==t.parameter))
            {
                t.parameter=i;
                t.comparison=Comparison::Equal;
                t.threshold=1;
                Mark(o);
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    if (t.parameter>=0)
    {
        auto type=a.parameters[t.parameter].type;
        if (type==ParameterType::Trigger) ImGui::TextDisabled("On trigger");
        else
        {
            const char* ops[]={"==","!=",">","<"};
            int op=int(t.comparison);
            ImGui::SetNextItemWidth(68);
            if (ImGui::Combo("##op",&op,ops,type==ParameterType::Bool ? 2 : 4))
            {
                t.comparison=Comparison(op);
                Mark(o);
            }
            ImGui::SameLine();
            float before=t.threshold;
            ParameterValue(type,t.threshold);
            if (before!=t.threshold) Mark(o);
        }
    }
    if (ImGui::Button("Remove transition"))
    {
        a.transitions.erase(a.transitions.begin()+graph.edge);
        graph.edge=-1;
        Mark(o);
    }
}

void AnimationEditor::Inspector(GameObject& o, Scene& scene, ProjectPanel& project, bool& dirty)
{
    auto* payload=ImGui::GetDragDropPayload();
    bool controllerDrag=payload && payload->IsDataType("ASSET_FILE") &&
        IsController(fs::u8path(static_cast<const char*>(payload->Data)));
    if (!o.animator && !controllerDrag && controllerError.empty()) return;
    const bool hasAnimator = o.animator.has_value();
    ComponentInspector::Section section{o, scene, Component::Animator, "Animator", dirty, hasAnimator};
    if (hasAnimator && !section) return;
    if (!o.animator && !controllerDrag)
    {
        if (owner==o.id) ImGui::TextWrapped("%s",controllerError.c_str());
        return;
    }
    ImGui::TextDisabled("Controller");
    auto label=o.animator && o.animator->controller ? o.animator->controller->filename().u8string() : "Drop Animator file";
    if (ImGui::Button((label+"###controller").c_str(),{-1,0}) && Animated(&o)) tab=Tab::States;
    if (auto path=project.AcceptSceneDrop(); !path.empty())
    {
        try
        {
            if (!IsController(path)) throw std::runtime_error("Choose a .mestcontroller file.");
            AssignController(o,project,path,dirty);
        }
        catch (const std::exception& e) { controllerError=e.what(); }
    }
    if (!controllerError.empty())
    {
        ImGui::TextWrapped("%s",controllerError.c_str());
        if (ImGui::SmallButton("Dismiss")) controllerError.clear();
    }
    if (!o.animator) return;
    auto& a=*o.animator;
    if (a.controller) ImGui::SetItemTooltip("%s",a.controller->u8string().c_str());
    ImGui::Checkbox("Play on start",&a.autoPlay);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Global speed");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    ImGui::SliderFloat("##globalSpeed",&a.speed,.05f,4.f,"%.2fx",ImGuiSliderFlags_AlwaysClamp);
    if (ImGui::Button("Animation")) tab=Tab::Animation;
    if (!a.clips.empty())
    {
        if (ImGui::GetContentRegionAvail().x>225) ImGui::SameLine();
        if (ImGui::Button("Animation States")) tab=Tab::States;
    }
    if (o.BodyActive()) ImGui::TextWrapped("Physics controls this body in Game. Animate a child instead.");
    if (o.id!=owner) return;
    if (a.clips.empty())
    {
        ImGui::Button("Drop first clip",{-1,0});
        if (auto path=project.AcceptSceneDrop(); !path.empty()) { drop=path; tab=Tab::Animation; }
        return;
    }
    if (player.state>=int(a.clips.size())) return;
    ImGui::BeginDisabled(simulate);
    if (tab==Tab::States && graph.edge>=0 && graph.edge<int(a.transitions.size()))
        TransitionInspector(o);
    else
    {
        auto& state=a.clips[player.state];
        ImGui::SeparatorText("State");
        char name[1025]{};
        std::snprintf(name,sizeof(name),"%s",state.name.c_str());
        ImGui::SetNextItemWidth(-1);
        if (ImGui::InputText("##stateName",name,sizeof(name),ImGuiInputTextFlags_EnterReturnsTrue) ||
            ImGui::IsItemDeactivatedAfterEdit())
        {
            if (*name) { state.name=name; Mark(o); }
        }
        ImGui::TextDisabled("Motion");
        auto motion=state.file->filename().u8string();
        ImGui::Button((motion+"###motion").c_str(),{-1,0});
        ImGui::SetItemTooltip("%s",state.file->u8string().c_str());
        if (auto path=project.AcceptSceneDrop(); !path.empty() && !simulate)
        {
            try
            {
                if (_wcsicmp(path.extension().c_str(),L".mestanim")) throw std::runtime_error("Motion requires a .mestanim clip.");
                auto replacement=AnimationClip::Load(path);
                replacement.file=project.Reference(path);
                Select(o,player.state,dirty);
                state.SetMotion(std::move(replacement));
                Mark(o);
            }
            catch (const std::exception& e) { controllerError=e.what(); }
        }
        StateSpeed(state,"State speed");
        if (ImGui::IsItemDeactivatedAfterEdit()) Mark(o);
        if (ImGui::RadioButton("Default state",a.entry==player.state))
        {
            a.entry=player.state;
            Mark(o);
        }
    }
    ImGui::EndDisabled();
}


void AnimationEditor::Stop(GameObject& o, bool& dirty)
{
    if (simulate && o.animator) o.animator->parameters=previewDefaults;
    previewDefaults.clear();
    if (original && o.transform)
    {
        original->Apply(o);
        dirty = true;
    }
    recording = pendingKey = false;
    original.reset();
    playing = simulate = false;
    player = AnimationPlayer{player.state};
    dragFrame = -1;
}

void AnimationEditor::Restore(Scene& scene, bool& dirty)
{
    if (auto* previous = scene.Find(owner)) Stop(*previous,dirty);
    recording = pendingKey = false;
    original.reset();
    playing = simulate = false;
}

void AnimationEditor::ResetForHistory(Scene& scene, bool& dirty)
{
    Restore(scene, dirty);
    owner = loadingFor = pendingController = 0;
    graph = {};
    player = {};
    imported.reset();
    changedFile.reset();
    drop.clear();
    controllerError.clear();
}

void AnimationEditor::Select(GameObject& o, int index, bool& dirty)
{
    Stop(o,dirty);
    player.state = index;
    eventName[0] = 0;
}

void AnimationEditor::Seek(GameObject& o, int frame, bool& dirty)
{
    playing = simulate = false;
    if (!original) original = TransformKey::Read(o);
    auto& clip = o.animator->clips[player.state];
    player.frame = std::clamp(frame,0,clip.end);
    player.started = false;
    dirty |= clip.Sample(o,player.frame);
}

void AnimationEditor::Start(GameObject& o, bool machine, bool& dirty)
{
    recording = pendingKey = false;
    if (machine)
    {
        Select(o,o.animator->entry,dirty);
        previewDefaults=o.animator->parameters;
    }
    if (!original) original = TransformKey::Read(o);
    auto& clip = o.animator->clips[player.state];
    if (player.frame >= clip.end) player = AnimationPlayer{player.state};
    playing = true;
    simulate = machine;
}

void AnimationEditor::Attach(GameObject& o, ProjectPanel& project, AnimationClip clip,
    const fs::path& path, bool& dirty)
{
    if (path.empty()) return;
    if (!clip.file) clip.Save(path);
    clip.file = project.Reference(path);
    clip.name = path.stem().u8string();
    if (!o.animator) o.animator.emplace();
    auto& clips = o.animator->clips;
    int index = 0;
    while (index < int(clips.size()) && *clips[index].file != path) ++index;
    auto& a=*o.animator;
    if (!a.controller)
    {
        auto file=path;
        file.replace_extension(".mestcontroller");
        for (int n=2; fs::exists(file); ++n)
            file=path.parent_path()/fs::u8path(path.stem().u8string()+" "+std::to_string(n)+".mestcontroller");
        a.controller=project.Reference(file);
    }
    if (index==int(clips.size()))
    {
        AnimationState node(std::move(clip));
        if (index)
        {
            for (int slot=0;;++slot)
            {
                node.x=220.f*(1+slot/2);
                node.y=94.f*(slot%2)-47.f;
                if (std::none_of(clips.begin(),clips.end(),[&](const AnimationState& other){
                    return std::abs(other.x-node.x)<160 && std::abs(other.y-node.y)<52;
                })) break;
            }
        }
        clips.push_back(std::move(node));
    }
    else clips[index].SetMotion(std::move(clip));
    Select(o,index,dirty);
    graph={};
    Mark(o);
    imported.reset();
    project.RequestRefresh();
    changedFile = clips[index].file;
    status = "Opened " + path.filename().u8string();
}

void AnimationEditor::Save(AnimationClip& clip, ProjectPanel& project)
{
    if (_wcsicmp(clip.file->extension().c_str(),L".mestanim"))
        throw std::runtime_error("The file was renamed. Use Save As.");
    clip.Save(*clip.file);
    history.ClipSaved(clip);
    changedFile = clip.file;
    status = "Saved " + clip.file->filename().u8string();
    project.RequestRefresh();
}


void AnimationEditor::Timeline(GameObject& o, ProjectPanel& project, bool& dirty)
{
    bool create = false, saveAs = false, save = false;
    const bool empty = !o.animator || o.animator->clips.empty();
    ImGui::BeginDisabled(loading.valid());
    if (empty)
    {
        ImGui::Spacing();
        ImGui::TextDisabled("%s",o.name.c_str());
        if (ImGui::Button("Create Animation")) create = true;
    }
    else
    {
        int index = player.state;
        if (Choose("##clip",index,o.animator->clips,135)) Select(o,index,dirty);

        ImGui::SameLine();
        if (Tool(Symbol::More,"Clip options")) ImGui::OpenPopup("Clip options");
        if (ImGui::BeginPopup("Clip options"))
        {
            create = ImGui::MenuItem("Create Animation");
            ImGui::Separator();
            save = ImGui::MenuItem("Save");
            saveAs = ImGui::MenuItem("Save As");
            ImGui::EndPopup();
        }
    }
    ImGui::EndDisabled();
    if (saveAs)
    {
        auto target = Pick(project);
        if (!target.empty())
        {
            auto copy = o.animator->clips[player.state];
            copy.file.reset();
            Attach(o,project,std::move(copy),target,dirty);
        }
    }
    if (create) Attach(o,project,{},Pick(project),dirty);
    if (!o.animator || o.animator->clips.empty()) return;
    auto& c = o.animator->clips[player.state];
    if (!empty) ImGui::SameLine(0,12);
    if (Tool(Symbol::Record,"Auto-key transform edits on the current frame",recording ? "Recording" : "Record",recording))
    {
        recording = !recording;
        if (recording)
        {
            playing = false;
            if (!original) original = TransformKey::Read(o);
            player.frame = int(player.frame);
        }
    }
    ImGui::SameLine();
    if (Tool(Symbol::Previous,"Previous key"))
    {
        auto it = c.keys.lower_bound(int(player.frame));
        Seek(o,it == c.keys.begin() ? 0 : std::prev(it)->first,dirty);
    }
    ImGui::SameLine();
    if (Tool(playing ? Symbol::Pause : Symbol::Play,playing ? "Pause" : "Play", "",playing))
    {
        if (playing) playing = false;
        else Start(o,false,dirty);
    }
    ImGui::SameLine();
    if (Tool(Symbol::Stop,"Stop and restore pose")) Stop(o,dirty);
    ImGui::SameLine();
    if (Tool(Symbol::Next,"Next key"))
    {
        auto it = c.keys.upper_bound(int(player.frame));
        Seek(o,it == c.keys.end() ? c.end : it->first,dirty);
    }
    if (ImGui::GetContentRegionAvail().x > 765) ImGui::SameLine(0,14);
    int frame = int(player.frame);
    ImGui::SetNextItemWidth(58);
    if (ImGui::InputInt("Frame",&frame,0)) Seek(o,frame,dirty);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(58);
    if (ImGui::InputInt("End",&c.end,0))
    {
        c.end = std::clamp(c.end,std::max(1,c.LastMarker()),AnimationClip::MaxFrame);
        if (player.frame > c.end) Seek(o,c.end,dirty);
        save = true;
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(42);
    if (ImGui::InputInt("FPS",&c.fps,0))
    {
        c.fps = std::clamp(c.fps,1,120);
        save = true;
    }
    ImGui::SameLine();
    save |= ImGui::Checkbox("Loop",&c.loop);
    int seek = Ruler(c,player.frame,dragFrame,dragEvent,save);
    if (seek >= 0) Seek(o,seek,dirty);
    frame = int(player.frame);
    ImGui::BeginDisabled(playing);
    const bool keyed = c.keys.count(frame);
    bool insert = ImGui::IsWindowFocused() && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_I,false);
    if (Tool(Symbol::Key,"Insert or update keyframe (I)",keyed ? "Update Key" : "Add Key") || (!playing && insert))
    {
        c.keys[frame] = TransformKey::Read(o);
        save = true;
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!keyed);
    if (Tool(Symbol::Delete,"Delete keyframe"))
    {
        c.keys.erase(frame);
        save = true;
    }
    ImGui::EndDisabled();
    ImGui::SameLine(0,12);
    auto event = c.events.find(frame);
    if (Tool(Symbol::Event,"Add or edit event",event == c.events.end() ? "Add Event" : "Edit Event"))
    {
        std::snprintf(eventName,sizeof(eventName),"%s",event == c.events.end() ? "" : event->second.c_str());
        ImGui::OpenPopup("Event");
    }
    if (ImGui::BeginPopup("Event"))
    {
        ImGui::Text("Event at frame %d",frame);
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        bool enter = ImGui::InputTextWithHint("##event","Event name",eventName,sizeof(eventName),ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::BeginDisabled(!eventName[0]);
        if ((ImGui::Button("Apply") || enter) && eventName[0])
        {
            c.events[frame] = eventName;
            save = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        if (event != c.events.end())
        {
            ImGui::SameLine();
            if (ImGui::Button("Delete Event"))
            {
                c.events.erase(event);
                save = true;
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndPopup();
    }
    ImGui::EndDisabled();
    ImGui::SameLine(0,12);
    ImGui::AlignTextToFramePadding();
    if (player.eventCount) ImGui::TextDisabled("Last event   %s",player.lastEvent.c_str());
    else if (c.events.count(frame)) ImGui::TextDisabled("%s",c.events.at(frame).c_str());
    else ImGui::TextDisabled("%zu keys   %zu events",c.keys.size(),c.events.size());
    if (save) Save(c,project);
}

namespace
{
void ParameterValue(ParameterType type, float& value)
{
    ImGui::SetNextItemWidth(85);
    if (type == ParameterType::Bool)
    {
        bool on = value != 0;
        if (ImGui::Checkbox("##value",&on)) value = on;
    }
    else if (type == ParameterType::Trigger)
    {
        if (ImGui::Button(value ? "Reset" : "Fire")) value = !value;
    }
    else if (type == ParameterType::Int)
    {
        int number = int(value);
        if (ImGui::InputInt("##value",&number,0)) value = float(std::clamp(number,-1000000,1000000));
    }
    else ImGui::InputFloat("##value",&value);
}
}

void AnimationEditor::ImportState(GameObject& o, ProjectPanel& project, bool& dirty)
{
    const auto path = drop;
    drop.clear();
    if (!path.empty() && loading.valid())
        throw std::runtime_error("Wait for the current track to finish loading.");
    if (!path.empty())
    {
        if (IsController(path)) AssignController(o,project,path,dirty);
        else if (!_wcsicmp(path.extension().c_str(),L".mestanim"))
            Attach(o,project,AnimationClip::Load(path),path,dirty);
        else
        {
            imported.reset();
            loadingFor = o.id;
            loading = std::async(std::launch::async,[path]{ return AnimationImport(path); });
            status = "Reading animation tracks...";
        }
    }
    if (imported)
    {
        auto& tracks = imported->tracks;
        ImGui::SetNextItemWidth(-170);
        if (ImGui::BeginCombo("##track",tracks[track].label.c_str()))
        {
            for (int i=0; i<int(tracks.size()); ++i)
            {
                ImGui::PushID(i);
                if (ImGui::Selectable(tracks[i].label.c_str(),i == track)) track = i;
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        bool bake = ImGui::Button("Save Track");
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) imported.reset();
        else if (bake)
        {
            auto target = Pick(project);
            if (!target.empty()) Attach(o,project,tracks[track].Bake(TransformKey::Read(o)),target,dirty);
        }
    }
}

void AnimationEditor::Parameters(GameObject& o)
{
    auto& a=*o.animator;
    auto& params=a.parameters;
    static const char* types[]={"Bool","Int","Float","Trigger"};
    ImGui::BeginDisabled(simulate);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x-116);
    ImGui::InputTextWithHint("##param","Name",paramName,sizeof(paramName));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(76);
    ImGui::Combo("##type",&paramType,types,4);
    ImGui::SameLine();
    bool duplicate=std::any_of(params.begin(),params.end(),[&](auto& p){return p.name==paramName;});
    ImGui::BeginDisabled(!paramName[0] || duplicate);
    if (ImGui::Button("+",{26,0}))
    {
        params.push_back({paramName,ParameterType(paramType)});
        paramName[0]=0;
        Mark(o);
    }
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    ImGui::Separator();
    for (int i=0; i<int(params.size()); ++i)
    {
        auto& p=params[i];
        ImGui::PushID(i);
        const float start=ImGui::GetCursorPosX();
        const float width=ImGui::GetContentRegionAvail().x;
        ImGui::AlignTextToFramePadding();
        auto left=ImGui::GetCursorScreenPos();
        ImGui::PushClipRect(left,{left.x+width-128,left.y+ImGui::GetFrameHeight()},true);
        ImGui::TextUnformatted(p.name.c_str());
        ImGui::PopClipRect();
        ImGui::SetItemTooltip("%s (%s)",p.name.c_str(),types[int(p.type)]);
        ImGui::SameLine();
        ImGui::SetCursorPosX(start+width-124);
        auto before=p.value;
        ParameterValue(p.type,p.value);
        if (!simulate && before!=p.value && p.type!=ParameterType::Trigger) Mark(o);
        ImGui::SameLine();
        ImGui::SetCursorPosX(start+width-30);
        ImGui::BeginDisabled(simulate);
        bool remove=Tool(Symbol::Delete,"Remove parameter and dependent transitions");
        ImGui::EndDisabled();
        ImGui::PopID();
        if (remove)
        {
            graph.edge=-1;
            a.RemoveParameter(i);
            Mark(o);
            break;
        }
    }
}

void AnimationEditor::States(GameObject& o, ProjectPanel& project, bool& dirty)
{
    auto& a=*o.animator;
    if (Tool(playing ? Symbol::Stop : Symbol::Play,"Preview states",playing ? "Stop" : "Preview",playing))
    {
        if (playing) Stop(o,dirty);
        else { graph.edge=-1; Start(o,true,dirty); }
    }
    ImGui::SameLine();
    if (Tool(Symbol::States,"Show parameters","Parameters",showParameters))
    {
        showParameters=!showParameters;
        graph.fit=true;
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(playing);
    if (ImGui::Button("+ Clip"))
    {
        try { Attach(o,project,{},Pick(project),dirty); }
        catch (const std::exception& e) { controllerError=e.what(); }
    }
    ImGui::SameLine();
    if (ImGui::Button("Edit clip")) tab=Tab::Animation;
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Fit")) graph.fit=true;
    if (a.controller && ImGui::GetContentRegionAvail().x>650)
    {
        ImGui::SameLine(0,14);
        ImGui::TextDisabled("%s",a.controller->filename().u8string().c_str());
    }
    if (showParameters)
    {
        ImGui::BeginChild("Parameters",{226,0});
        Parameters(o);
        ImGui::EndChild();
        ImGui::SameLine();
    }
    auto action=graph.Draw(a,player.state,simulate,player.frame);
    if (action.select>=0) Select(o,action.select,dirty);
    if (action.edit) tab=Tab::Animation;
    if (action.remove>=0)
    {
        Select(o,0,dirty);
        a.RemoveClip(action.remove);
        player.state=a.entry;
        graph={};
        if (a.clips.empty()) tab=Tab::Animation;
        action.changed=true;
    }
    if (action.changed) Mark(o);
}


void AnimationEditor::Draw(Scene& scene, GameObject* selected, ProjectPanel& project, float dt, bool& dirty)
{
    if (tab==Tab::States && !Animated(selected)) tab=Tab::Animation;
    Tabs(project,Animated(selected));
    if (selected && selected->ui) selected = nullptr;
    if (owner != (selected ? selected->id : 0))
    {
        Restore(scene,dirty);
        owner = selected ? selected->id : 0;
        graph={};
        controllerError.clear();
        player = AnimationPlayer{};
        if (selected && selected->animator) player.state = selected->animator->entry;
        imported.reset();
        status.clear();
        eventName[0] = paramName[0] = 0;
    }
    if (loading.valid() && loading.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
    {
        try
        {
            auto result = loading.get();
            if (owner == loadingFor)
            {
                imported.emplace(std::move(result));
                track = 0;
                status = "Select a local transform track.";
            }
        }
        catch (const std::exception& e) { if (owner == loadingFor) status = e.what(); }
    }
    bool usable = selected && selected->HasTransform() && selected->Enabled(Component::Animator);
    if (selected && (!usable || !selected->animator || player.state >= int(selected->animator->clips.size())))
    {
        if (original || playing) Stop(*selected,dirty);
        player.state = 0;
    }
    if (!Animated(selected) && graph.lastSize.x>0) graph={};
    if (moveRevision!=project.MoveRevision())
    {
        moveRevision=project.MoveRevision();
        UpdatePaths(scene);
    }
    if (tab == Tab::Project)
    {
        if (pendingController) Commit(scene,project);
        if (original) Restore(scene,dirty);
        project.Draw();
        return;
    }
    if (original && simulate != (tab == Tab::States)) Restore(scene,dirty);
    if (playing)
    {
        dirty |= player.Advance(*selected,dt,simulate);
        auto& clip = selected->animator->clips[player.state];
        if (!clip.loop && player.frame >= clip.end && !simulate) playing = false;
    }

    ImGui::BeginChild(tab == Tab::Animation ? "Timeline" : "StateMachine");
    if (!usable)
    {
        drop.clear();
        ImGui::TextDisabled("%s",selected ? "Enable Transform and Animator in the Inspector." : "Select a 3D object.");
    }
    else if (tab == Tab::Animation)
    {
        try
        {
            // Write once per gesture. Seeking and preview sampling never mark an edit.
            if (pendingKey && recording && !ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::GetIO().WantTextInput)
            {
                pendingKey = false;
                auto& clip = selected->animator->clips[player.state];
                if (clip.keys.empty() && player.frame > 0) clip.keys.emplace(0,*original);
                clip.keys[int(player.frame)] = TransformKey::Read(*selected);
                Save(clip,project);
            }
            if (!status.empty() && status.rfind("Saved ",0) != 0 && status.rfind("Opened ",0) != 0 &&
                ImGui::GetContentRegionAvail().x <= 620) ImGui::TextWrapped("%s",status.c_str());
            if (!drop.empty() || imported) ImportState(*selected,project,dirty);
            Timeline(*selected,project,dirty);
        }
        catch (const std::exception& e)
        {
            status = e.what();
            ImGui::OpenPopup("Animation error");
        }
        if (ImGui::BeginPopup("Animation error"))
        {
            ImGui::TextWrapped("%s",status.c_str());
            if (ImGui::Button("Close")) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    }
    else
    {
        try { ImportState(*selected,project,dirty); }
        catch (const std::exception& e) { status = e.what(); }
        if (!status.empty() && status.rfind("Saved ",0) != 0 && status.rfind("Opened ",0) != 0 && !imported)
            ImGui::TextWrapped("%s",status.c_str());
        if (Animated(selected)) States(*selected,project,dirty);
    }
    ImGui::EndChild();
    if (pendingController) Commit(scene,project);
    // Keep duplicate objects and other users of this file in sync after a successful write.
    if (changedFile && Animated(selected))
    {
        auto& states=selected->animator->clips;
        auto source=std::find_if(states.begin(),states.end(),[&](auto& c){return c.file==changedFile;});
        if (source!=states.end())
            for (auto& item : scene.GetObjects())
                if (item->animator)
                    for (auto& clip : item->animator->clips)
                        if (&clip!=&*source && clip.file==changedFile) clip.SetMotion(*source);
        changedFile.reset();
    }
}
