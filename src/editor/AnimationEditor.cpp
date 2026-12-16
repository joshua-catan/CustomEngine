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
fs::path Pick(ProjectPanel& project, bool open = false)
{
    wchar_t buffer[32768]{};
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = GetActiveWindow();
    dialog.lpstrInitialDir = project.Directory().c_str();
    dialog.lpstrTitle = open ? L"Add animation" : L"Save animation";
    dialog.lpstrFilter = L"mestEngine animation\0*.mestanim\0";
    dialog.lpstrFile = buffer;
    dialog.nMaxFile = 32768;
    dialog.lpstrDefExt = L"mestanim";
    dialog.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | (open ? OFN_FILEMUSTEXIST : OFN_OVERWRITEPROMPT);
    if (!(open ? GetOpenFileNameW(&dialog) : GetSaveFileNameW(&dialog)))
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
    if (tab == Tab::Animation && !status.empty() && status.rfind("Saved ",0)!=0 && status.rfind("Opened ",0)!=0 && ImGui::GetContentRegionAvail().x > 620)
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
    return o && !o->ui && o->animator && o->Enabled(ComponentKind::Animator) && !o->animator->clips.empty();
}
bool IsController(const fs::path& path)
{
    return !_wcsicmp(path.extension().c_str(),L".mestcontroller");
}
constexpr const char* ParameterTypes[]={"Bool","Int","Float","Trigger"};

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
    o.disabled.reset(size_t(ComponentKind::Animator));
    pendingController=0;
    controllerError.clear();
    timeline.Reset();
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

bool AnimationEditor::TransitionInspector(GameObject& o)
{
    if (tab!=Tab::States || owner!=o.id || !Animated(&o) || simulate ||
        graph.edge<0 || graph.edge>=int(o.animator->transitions.size())) return false;
    if (focusTransition) { ImGui::SetScrollY(0); focusTransition=false; }
    auto& a=*o.animator;
    auto& t=a.transitions[graph.edge];
    ImGui::PushID(graph.edge);
    if (ImGui::SmallButton("< Back")) graph.edge=-1;
    ImGui::SameLine();
    ImGui::TextDisabled("Transition");
    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX()+std::max(0.f,ImGui::GetContentRegionAvail().x-30));
    if (ImGui::SmallButton("...")) ImGui::OpenPopup("Transition actions");
    ImGui::SetItemTooltip("Transition actions");
    bool removeTransition=false;
    if (ImGui::BeginPopup("Transition actions"))
    {
        removeTransition=ImGui::MenuItem("Remove transition");
        ImGui::EndPopup();
    }
    const bool any=t.from==Transition::AnyState;
    ImGui::Spacing();
    ImGui::TextWrapped("%s  ->  %s",any ? "Any State" : a.clips[t.from].name.c_str(),a.clips[t.to].name.c_str());
    ImGui::Spacing();
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("Blend time");
    if (ImGui::GetContentRegionAvail().x>165) ImGui::SameLine(0,12);
    ImGui::SetNextItemWidth(-1);
    if (ImGui::DragFloat("##blend",&t.blend,.01f,0,60,"%.2f s",ImGuiSliderFlags_AlwaysClamp))
        Mark(o);
    ImGui::SeparatorText("Play when");
    if (t.conditions.empty()) ImGui::TextWrapped("%s",any ? "Add a condition to enable this transition." : "The current clip ends.");
    for (int i=0; i<int(t.conditions.size()); ++i)
    {
        ImGui::PushID(i);
        auto& c=t.conditions[i];
        if (i) ImGui::SeparatorText("AND");
        int parameter=c.parameter;
        const float width=ImGui::GetContentRegionAvail().x;
        const float gap=ImGui::GetStyle().ItemSpacing.x;
        const float available=width-ImGui::GetFrameHeight()-5-gap;
        const bool inlineBool=a.parameters[parameter].type==ParameterType::Bool && width>=190;
        if (Choose("##parameter",parameter,a.parameters,available-(inlineBool ? 78+gap : 0)))
        {
            c=Condition{parameter};
            Mark(o);
        }
        auto type=a.parameters[c.parameter].type;
        const bool paired=inlineBool && type==ParameterType::Bool;
        ImGui::SameLine();
        bool remove=!paired && Tool(Symbol::Delete,"Remove condition");
        if (type==ParameterType::Bool)
        {
            int index=(c.threshold!=0) != (c.comparison==Comparison::NotEqual);
            const char* values[]={"False","True"};
            ImGui::SetNextItemWidth(paired ? 78 : -1);
            if (ImGui::Combo("##bool",&index,values,2))
            {
                c.comparison=Comparison::Equal;
                c.threshold=float(index);
                Mark(o);
            }
        }
        else if (type!=ParameterType::Trigger)
        {
            const char* ops[]={"Equals","Not equal","Greater","Less"};
            int op=int(c.comparison);
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x-93);
            if (ImGui::Combo("##op",&op,ops,4))
            {
                c.comparison=Comparison(op);
                Mark(o);
            }
            ImGui::SameLine();
            float before=c.threshold;
            ImGui::SetNextItemWidth(85);
            ParameterValue(type,c.threshold);
            if (before!=c.threshold) Mark(o);
        }
        if (paired)
        {
            ImGui::SameLine();
            remove=Tool(Symbol::Delete,"Remove condition");
        }
        ImGui::PopID();
        ImGui::Spacing();
        if (remove)
        {
            t.conditions.erase(t.conditions.begin()+i);
            Mark(o);
            break;
        }
    }
    if (ImGui::Button("+ Add condition",{-1,0})) ImGui::OpenPopup("Choose parameter");
    if (ImGui::BeginPopup("Choose parameter"))
    {
        for (int i=0;i<int(a.parameters.size());++i)
        {
            ImGui::PushID(i);
            if (ImGui::MenuItem(a.parameters[i].name.c_str(),ParameterTypes[int(a.parameters[i].type)]))
            {
                t.conditions.push_back({i});
                Mark(o);
            }
            ImGui::PopID();
        }
        if (!a.parameters.empty()) ImGui::Separator();
        if (ImGui::MenuItem("+ New parameter"))
        {
            showParameters=true;
            addingParameter=createCondition=true;
        }
        ImGui::EndPopup();
    }
    if (removeTransition && graph.edge>=0)
    {
        a.transitions.erase(a.transitions.begin()+graph.edge);
        graph.edge=-1;
        Mark(o);
    }
    if (!controllerError.empty()) ImGui::TextWrapped("%s",controllerError.c_str());
    ImGui::PopID();
    return true;
}

void AnimationEditor::Inspector(GameObject& o, Scene& scene, ProjectPanel& project, bool& dirty)
{
    auto* payload=ImGui::GetDragDropPayload();
    bool controllerDrag=payload && payload->IsDataType("ASSET_FILE") &&
        IsController(fs::u8path(static_cast<const char*>(payload->Data)));
    if (!o.animator && !controllerDrag && controllerError.empty()) return;
    const bool hasAnimator = o.animator.has_value();
    ComponentInspector::Section section{o, scene, ComponentKind::Animator, "Animator", dirty, hasAnimator};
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


void AnimationEditor::RestoreChildren(bool& dirty)
{
    for (const auto& [id,pose] : childOriginals)
        if (auto* node=world.Find(id); node && node->transform)
        {
            pose.Apply(*node);
            dirty=true;
        }
    childOriginals.clear();
}

void AnimationEditor::RememberTarget(GameObject& root)
{
    if (!original) original=TransformKey::Read(root);
    if (auto* item=world.Find(editTarget); item && item!=&root && item->HasAncestor(&root))
        childOriginals.try_emplace(item->id,TransformKey::Read(*item));
}

void AnimationEditor::PrepareRows(GameObject& root,const AnimationClip& clip)
{
    targets.clear();
    if (editTarget!=root.id || !clip.children.empty()) targets=AnimationPaths(world,root);
    timeline.rows.clear();
    timeline.rows.push_back({"",root.name,root.id});
    std::string selected;
    for (const auto& [path,id] : targets)
    {
        if (id==editTarget) selected=path;
        if (id==editTarget || clip.children.count(path))
            timeline.rows.push_back({path,path,id});
    }
    for (const auto& [path,keys] : clip.children)
        if (!targets.count(path) && !keys.empty())
            timeline.rows.push_back({path,"Missing  "+path,0});
    if (timeline.current!=selected)
    {
        timeline.current=selected;
        timeline.selection.clear();
        timeline.drag=-1;
        timeline.revealRow=true;
    }
}

void AnimationEditor::InsertKey(GameObject& root,AnimationClip& clip,bool automatic)
{
    auto* node=world.Find(editTarget);
    if (!node || !node->HasTransform() || (node!=&root && !node->HasAncestor(&root))) return;
    if (node!=&root && timeline.current.empty()) return;
    RememberTarget(root);
    auto& keys=clip.Keys(timeline.current);
    const int frame=int(player.frame);
    if (automatic && frame>0 && keys.empty())
        keys.emplace(0,node==&root ? *original : childOriginals.at(node->id));
    keys[frame]=TransformKey::Read(*node);
    timeline.selection={{frame,false,timeline.current}};
}

void AnimationEditor::Stop(GameObject& o, bool& dirty)
{
    if (simulate && o.animator) o.animator->parameters=previewDefaults;
    previewDefaults.clear();
    RestoreChildren(dirty);
    if (original && o.transform)
    {
        original->Apply(o);
        dirty = true;
    }
    recording = pendingKey = false;
    original.reset();
    playing = simulate = false;
    player = AnimationPlayer{player.state};
    timeline.selection.clear();
    timeline.drag = -1;
}

void AnimationEditor::Restore(Scene& scene, bool& dirty)
{
    if (auto* previous = scene.Find(owner)) Stop(*previous,dirty);
    else RestoreChildren(dirty);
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
    timeline.Reset();
    player.state = index;
    eventName[0] = 0;
}

void AnimationEditor::Seek(GameObject& o, int frame, bool& dirty)
{
    playing = simulate = false;
    RememberTarget(o);
    auto& clip = o.animator->clips[player.state];
    player.frame = std::clamp(frame,0,AnimationClip::MaxFrame);
    player.started = false;
    if (clip.keys.empty())
    {
        original->Apply(o);
        dirty=true;
    }
    else dirty |= clip.Sample(o,player.frame);
    if (!clip.children.empty() || !childOriginals.empty())
    {
        targets=AnimationPaths(world,o);
        for (const auto& [path,id] : targets)
        {
            const auto& keys=clip.ReadKeys(path);
            if (keys.empty())
            {
                if (auto saved=childOriginals.find(id); saved!=childOriginals.end())
                {
                    saved->second.Apply(*world.Find(id));
                    dirty=true;
                }
                continue;
            }
            auto* child=world.Find(id);
            childOriginals.try_emplace(id,TransformKey::Read(*child));
            dirty |= AnimationClip::SampleTrack(keys,*child,player.frame);
        }
    }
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
    if (player.frame >= clip.LastMarker()) player = AnimationPlayer{player.state};
    player.Bind(world,o,childOriginals);
    for (const auto& [path,child] : player.children)
        childOriginals.try_emplace(child.id,child.rest);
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
            // Grow the grid in both directions while respecting manually moved states.
            const int rows = std::max(2,int(std::sqrt(float(index)/2)));
            std::set<std::pair<int,int>> occupied;
            for (const auto& other : clips)
            {
                int col=int(std::floor(other.x/220.f)), row=int(std::floor(other.y/94.f+.5f));
                for (int x=col; x<=col+1; ++x)
                    for (int y=row; y<=row+1; ++y)
                        if (std::abs(x*220.f-other.x)<160 && std::abs(y*94.f-47.f-other.y)<52)
                            occupied.emplace(x,y);
            }
            for (int slot=0;;++slot)
            {
                const int x=1+slot/rows, y=slot%rows-(rows-2)/2;
                if (occupied.count({x,y})) continue;
                node.x=220.f*x;
                node.y=94.f*y-47.f;
                break;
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
    PrepareRows(o,c);
    if (!empty) ImGui::SameLine(0,12);
    if (Tool(Symbol::Record,"Auto-key transform edits on the current frame",recording ? "Recording" : "Record",recording))
    {
        recording = !recording;
        if (recording)
        {
            playing = false;
            RememberTarget(o);
            player.frame = int(player.frame);
        }
    }
    ImGui::SameLine();
    const auto& trackKeys=c.ReadKeys(timeline.current);
    if (Tool(Symbol::Previous,"Previous key"))
    {
        auto it = trackKeys.lower_bound(int(player.frame));
        timeline.reveal = true;
        timeline.selection.clear();
        Seek(o,it == trackKeys.begin() ? 0 : std::prev(it)->first,dirty);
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
        auto it = trackKeys.upper_bound(int(player.frame));
        timeline.reveal = true;
        timeline.selection.clear();
        Seek(o,it == trackKeys.end() ? c.LastMarker() : it->first,dirty);
    }
    if (ImGui::GetWindowWidth() > 645) ImGui::SameLine(0,14);
    int frame = int(player.frame);
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("Frame");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(64);
    if (ImGui::InputInt("##frame",&frame,0))
    {
        timeline.reveal = true;
        timeline.selection.clear();
        Seek(o,frame,dirty);
    }
    ImGui::SameLine();
    ImGui::Text("%.3f / %.3f s",player.frame/c.fps,double(c.LastMarker())/c.fps);
    if (ImGui::GetWindowWidth()>720 || ImGui::GetWindowWidth()<=645)
    {
        ImGui::SameLine();
        if (ImGui::Button("Fit")) timeline.fit = true;
    }
    int seek = timeline.Draw(c,player.frame,playing,save);
    if (timeline.selectObject) editTarget=timeline.selectObject;
    if (seek >= 0) Seek(o,seek,dirty);
    frame = int(player.frame);
    ImGui::BeginDisabled(playing);
    const bool keyed = c.ReadKeys(timeline.current).count(frame);
    bool insert = ImGui::IsWindowFocused() && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_I,false);
    if (Tool(Symbol::Key,"Insert or update keyframe (I)",keyed ? "Update Key" : "Add Key") || (!playing && insert))
    {
        InsertKey(o,c,false);
        save = true;
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!keyed && timeline.selection.empty());
    if (Tool(Symbol::Delete,"Delete selected keys or events (Delete)"))
    {
        if (timeline.selection.empty()) timeline.selection.insert({frame,false,timeline.current});
        save |= timeline.Erase(c);
        Seek(o,frame,dirty);
    }
    ImGui::EndDisabled();
    ImGui::SameLine(0,12);
    auto event = c.events.find(frame);
    if (Tool(Symbol::Event,"Add or edit event",event == c.events.end() ? "Add Event" : "Edit Event") || timeline.editEvent)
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
            timeline.selection = {{frame,true}};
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
                timeline.selection.erase({frame,true});
                save = true;
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndPopup();
    }
    ImGui::EndDisabled();
    ImGui::SameLine(0,16);
    save |= ImGui::Checkbox("Loop",&c.loop);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(46);
    if (ImGui::InputInt("FPS",&c.fps,0))
    {
        c.fps = std::clamp(c.fps,1,120);
        timeline.reveal = true;
        save = true;
    }
    if (ImGui::GetWindowWidth()>580)
    {
        ImGui::SameLine(0,16);
        if (player.eventCount) ImGui::TextDisabled("%s",player.lastEvent.c_str());
        else if (c.events.count(frame)) ImGui::TextDisabled("%s",c.events.at(frame).c_str());
        else if (!timeline.selection.empty()) ImGui::TextDisabled("%zu selected",timeline.selection.size());
    }
    if (save) Save(c,project);
}

namespace
{
void ParameterValue(ParameterType type, float& value)
{
    if (type == ParameterType::Bool)
    {
        bool on = value != 0;
        if (ImGui::Checkbox("##value",&on)) value = on;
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
    const auto& types=ParameterTypes;
    ImGui::BeginDisabled(simulate);
    if (ImGui::Button("+ Parameter",{-1,0}) || addingParameter)
    {
        ImGui::OpenPopup("New parameter");
        addingParameter=false;
    }
    if (ImGui::BeginPopup("New parameter"))
    {
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(175);
        bool enter=ImGui::InputTextWithHint("##param","Name",paramName,sizeof(paramName),ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SetNextItemWidth(175);
        ImGui::Combo("##type",&paramType,types,4);
        bool duplicate=std::any_of(params.begin(),params.end(),[&](auto& p){return p.name==paramName;});
        if (duplicate) ImGui::TextDisabled("Name already used");
        bool valid=paramName[0] && !duplicate && params.size()<1024;
        ImGui::BeginDisabled(!valid);
        if ((ImGui::Button("Add",{-1,0}) || enter) && valid)
        {
            params.push_back({paramName,ParameterType(paramType)});
            if (createCondition && graph.edge>=0 && graph.edge<int(a.transitions.size()))
                a.transitions[graph.edge].conditions.push_back({int(params.size())-1});
            paramName[0]=0;
            Mark(o);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::EndPopup();
    }
    else createCondition=false;
    ImGui::EndDisabled();
    if (params.empty()) ImGui::TextWrapped("Use State triggers to play animations by name.");
    for (int i=0; i<int(params.size()); ++i)
    {
        auto& p=params[i];
        ImGui::PushID(i);
        const float start=ImGui::GetCursorPosX();
        const float width=ImGui::GetContentRegionAvail().x;
        ImGui::AlignTextToFramePadding();
        auto left=ImGui::GetCursorScreenPos();
        ImGui::PushClipRect(left,{left.x+width-142,left.y+ImGui::GetFrameHeight()},true);
        ImGui::TextUnformatted(p.name.c_str());
        ImGui::PopClipRect();
        ImGui::SetItemTooltip("%s (%s)",p.name.c_str(),types[int(p.type)]);
        ImGui::SameLine();
        ImGui::SetCursorPosX(start+width-140);
        ImGui::TextDisabled("%s",types[int(p.type)]);
        ImGui::SameLine();
        ImGui::SetCursorPosX(start+width-86);
        auto before=p.value;
        if (p.type==ParameterType::Trigger)
        {
            ImGui::BeginDisabled(!simulate);
            if (ImGui::Button(p.value ? "Reset" : "Fire")) p.value=!p.value;
            ImGui::SetItemTooltip("Fire during Preview");
            ImGui::EndDisabled();
        }
        else
        {
            ImGui::PushItemWidth(52);
            ParameterValue(p.type,p.value);
            ImGui::PopItemWidth();
        }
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
    if (ImGui::Button("+ State")) ImGui::OpenPopup("Add state");
    if (ImGui::BeginPopup("Add state"))
    {
        try
        {
            if (ImGui::MenuItem("Existing animation...")) drop=Pick(project,true);
            if (ImGui::MenuItem("Create animation...")) Attach(o,project,{},Pick(project),dirty);
        }
        catch (const std::exception& e) { controllerError=e.what(); }
        ImGui::EndPopup();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(playing);
    if (ImGui::Button("State triggers")) ImGui::OpenPopup("State triggers");
    ImGui::SetItemTooltip("Create a Trigger and an Any State transition for each animation");
    bool skipped=false;
    if (ImGui::BeginPopup("State triggers"))
    {
        ImGui::TextDisabled("Play from any state by name");
        bool all=ImGui::MenuItem("Create for all states");
        bool single=ImGui::MenuItem("Create for selected state");
        if (all || single)
        {
            for (int i=0;i<int(a.clips.size());++i)
            {
                if (!all && i!=player.state) continue;
                int id=a.AddStateTrigger(i);
                if (id<0) skipped=true;
                else if (i==player.state) graph.edge=id;
            }
            showParameters=graph.fit=focusTransition=true;
            timeline.selectObject=o.id;
            Mark(o);
        }
        ImGui::EndPopup();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (skipped) ImGui::OpenPopup("Skipped states");
    if (ImGui::BeginPopup("Skipped states"))
    {
        ImGui::TextUnformatted("Some triggers could not be created.");
        ImGui::TextDisabled("Use unique state names up to 63 bytes.");
        ImGui::TextDisabled("Check parameter types and the 1024 parameter limit.");
        if (ImGui::Button("OK")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (ImGui::Button("Fit")) graph.fit=true;
    if (ImGui::GetWindowWidth()>630)
    {
        ImGui::SameLine(0,12);
        ImGui::TextDisabled("%s  %s",simulate ? "Playing" : "Default",a.clips[simulate ? player.state : a.entry].name.c_str());
    }
    if (showParameters)
    {
        ImGui::BeginChild("Parameters",{248,0});
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{5,2});
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{4,2});
        Parameters(o);
        ImGui::PopStyleVar(2);
        ImGui::EndChild();
        ImGui::SameLine();
    }
    const int previousEdge=graph.edge;
    auto action=graph.Draw(a,player.state,simulate,player.frame);
    if (graph.edge>=0 && graph.edge!=previousEdge) focusTransition=true;
    if (action.select>=0) Select(o,action.select,dirty);
    if (action.select>=0 || (graph.edge>=0 && graph.edge!=previousEdge)) timeline.selectObject=o.id;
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
    // The hierarchy selection chooses the track, while the Animator owns the clip.
    editTarget=selected ? selected->id : 0;
    if (selected && !selected->ui)
    {
        auto* previous=scene.Find(owner);
        if ((playing || recording) && selected->HasAncestor(previous) && Animated(previous))
            selected=previous;
        else if (!selected->animator)
        {
            for (auto* ancestor=selected->parent; ancestor; ancestor=ancestor->parent)
                if (Animated(ancestor)) { selected=ancestor; break; }
        }
    }
    if (tab==Tab::States && !Animated(selected)) tab=Tab::Animation;
    Tabs(project,Animated(selected));
    if (selected && selected->ui) selected = nullptr;
    if (owner != (selected ? selected->id : 0))
    {
        Restore(scene,dirty);
        owner = selected ? selected->id : 0;
        timeline.Reset();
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
    bool usable = selected && selected->ActiveInHierarchy() && selected->HasTransform() && selected->Enabled(ComponentKind::Animator);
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
        if ((!clip.loop || !clip.LastMarker()) && player.frame >= clip.LastMarker() && !simulate) playing = false;
    }

    ImGui::BeginChild(tab == Tab::Animation ? "Timeline" : "StateMachine",{0,0},0,ImGuiWindowFlags_NoScrollWithMouse);
    if (!usable)
    {
        drop.clear();
        ImGui::TextDisabled("%s",selected ? "Enable the object, Transform and Animator to preview." : "Select a 3D object.");
    }
    else if (tab == Tab::Animation)
    {
        try
        {
            if (recording) RememberTarget(*selected);
            // Write once per gesture. Seeking and preview sampling never mark an edit.
            if (pendingKey && recording && !ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::GetIO().WantTextInput)
            {
                pendingKey = false;
                auto& clip = selected->animator->clips[player.state];
                PrepareRows(*selected,clip);
                InsertKey(*selected,clip,true);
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
