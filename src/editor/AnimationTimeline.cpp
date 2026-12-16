#include "AnimationTimeline.h"
#include "EditorTheme.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

void AnimationTimeline::Reset()
{
    selection.clear();
    drag = -1;
    scrubbing = false;
    fit = true;
    firstRow = 0;
    current.clear();
}

AnimationTimeline::Clipboard AnimationTimeline::Copy(const AnimationClip& clip) const
{
    Clipboard data;
    for (auto m : selection)
    {
        const int offset = m.frame - selection.begin()->frame;
        if (m.event && clip.events.count(m.frame)) data.events[offset] = clip.events.at(m.frame);
        const auto& keys=clip.ReadKeys(m.path);
        if (!m.event && keys.count(m.frame)) data.keys[m.path][offset]=keys.at(m.frame);
    }
    return data;
}

bool AnimationTimeline::Erase(AnimationClip& clip)
{
    bool changed = false;
    for (auto m : selection)
    {
        if (m.event) changed |= clip.events.erase(m.frame)!=0;
        else
        {
            auto& keys=clip.Keys(m.path);
            changed |= keys.erase(m.frame)!=0;
            if (keys.empty() && !m.path.empty()) clip.children.erase(m.path);
        }
    }
    selection.clear();
    drag = -1;
    return changed;
}

bool AnimationTimeline::Paste(AnimationClip& clip, const Clipboard& data, int frame, bool move)
{
    if (frame < 0 || data.Empty()) return false;
    const auto destination=[&](const std::string& path) -> const std::string& {
        return !move && data.keys.size()==1 ? current : path;
    };
    auto valid = [&](const auto& values, const auto& track, bool event, const std::string& path) {
        for (auto& [offset,value] : values)
        {
            const int dest = frame + offset;
            if (dest > AnimationClip::MaxFrame) return false;
            if (move && track.count(dest) && !selection.count({dest,event,path})) return false;
        }
        return true;
    };
    // Validate both tracks before moving anything. A paste explicitly replaces matching keys.
    for (const auto& [path,track] : data.keys)
        if (!valid(track,clip.ReadKeys(destination(path)),false,destination(path))) return false;
    if (!valid(data.events,clip.events,true,"")) return false;
    if (move) Erase(clip);
    selection.clear();
    for (const auto& [path,track] : data.keys)
    {
        const auto& dest=destination(path);
        for (const auto& [offset,key] : track)
        {
            clip.Keys(dest)[frame+offset]=key;
            selection.insert({frame+offset,false,dest});
        }
    }
    for (auto& [offset,name] : data.events)
    {
        clip.events[frame+offset] = name;
        selection.insert({frame+offset,true});
    }
    return true;
}

int AnimationTimeline::Draw(AnimationClip& clip, double frame, bool playing, bool& save)
{
    const auto p = ImGui::GetCursorScreenPos();
    const float width = std::max(220.f,ImGui::GetContentRegionAvail().x);
    const float height = std::max(70.f,ImGui::GetContentRegionAvail().y-ImGui::GetFrameHeight()-10);
    const float left = p.x+std::min(158.f,width*.32f), right = p.x+width-12, span = right-left;
    const float top=p.y+32, bottom=p.y+height, eventsY=p.y+24;
    const int capacity=std::max(1,int((bottom-top)/24));
    const float rowHeight=std::min(34.f,(bottom-top)/std::min(capacity,std::max(1,int(rows.size()))));
    const auto rowY=[&](int i){return top+(i-firstRow+.5f)*rowHeight;};
    editEvent=false;
    const auto& io = ImGui::GetIO();
    const auto mouse = io.MousePos;
    ImGui::InvisibleButton("##timeline",{width,height},ImGuiButtonFlags_MouseButtonLeft |
        ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    const bool hover = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    if (ImGui::IsWindowFocused()) focusedFrame = ImGui::GetFrameCount();
    if (fit)
    {
        first = 0;
        seconds = std::max(1.f,clip.LastMarker()*1.05f/clip.fps);
        fit = false;
    }
    const float limit = AnimationClip::MaxFrame;
    float visible = std::clamp(seconds*clip.fps,2.f,limit);
    if (hover && io.MouseWheel && io.KeyCtrl)
    {
        const float fraction = std::clamp((mouse.x-left)/span,0.f,1.f);
        float next = std::clamp(visible*std::pow(1.25f,-io.MouseWheel),2.f,limit);
        first += (visible-next)*fraction;
        visible = next;
        seconds = visible/clip.fps;
    }
    const int maxScroll=std::max(0,int(rows.size())-capacity);
    if (hover && !io.KeyCtrl && io.MouseWheel)
    {
        if (mouse.x<left && maxScroll) firstRow-=int(io.MouseWheel);
        else first -= io.MouseWheel*visible*.12f;
    }
    if (revealRow)
    {
        for (int i=0;i<int(rows.size());++i)
            if (rows[i].path==current)
                firstRow=std::clamp(firstRow,i-capacity+1,i);
        revealRow=false;
    }
    firstRow=std::clamp(firstRow,0,maxScroll);
    if (active && ImGui::IsMouseDragging(2)) first -= io.MouseDelta.x*visible/span;
    if ((reveal || playing) && (frame<first || frame>first+visible))
        first = float(frame)-visible*.2f;
    reveal = false;
    first = std::clamp(first,0.f,limit-visible);
    const auto x = [&](double f){ return left+(float(f)-first)*span/visible; };
    const float under = first+(mouse.x-left)*visible/span;
    const int target = int(std::round(std::clamp(under,0.f,limit)));
    int seek = -1;
    int row = mouse.y>=top ? firstRow+int((mouse.y-top)/rowHeight) : -1;
    if (row>=int(rows.size()) || row>=firstRow+capacity) row=-1;
    const bool event = mouse.y>=p.y+16 && mouse.y<top;
    const bool press = hover && (ImGui::IsMouseClicked(0) || ImGui::IsMouseClicked(1));
    if (press && row>=0 && rows[row].id)
    {
        if (current!=rows[row].path && !io.KeyCtrl && !io.KeyShift) selection.clear();
        current=rows[row].path;
        selectObject=rows[row].id;
    }
    const std::string path=row<0 ? "" : rows[row].path;
    int hit = -1;
    float nearest = 8;
    auto find = [&](const auto& track) {
        auto it = track.lower_bound(target);
        auto check = [&](auto key) {
            float distance = std::abs(x(key->first)-mouse.x);
            if (distance < nearest) { nearest=distance; hit=key->first; }
        };
        if (it!=track.end()) check(it);
        if (it!=track.begin()) check(std::prev(it));
        if (it!=track.end() && ++it!=track.end()) check(it);
    };
    if (hover && event) find(clip.events);
    else if (hover && row>=0 && std::abs(mouse.y-rowY(row))<10) find(clip.ReadKeys(path));
    if (hover && row>=0 && mouse.x<left-8) ImGui::SetTooltip("%s",rows[row].label.c_str());
    if (hover && hit>=0)
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::SetTooltip("%s   %d   %.3f s",event ? clip.events.at(hit).c_str() : "Key",hit,double(hit)/clip.fps);
    }
    if (press && mouse.x>=left-7)
    {
        drag = -1;
        scrubbing = false;
        if (hit>=0)
        {
            Marker m{hit,event,path};
            editEvent=event && ImGui::IsMouseDoubleClicked(0);
            if (!io.KeyCtrl || !selection.erase(m))
            {
                if (!io.KeyCtrl && !io.KeyShift && !selection.count(m)) selection.clear();
                selection.insert(m);
                if (ImGui::IsMouseClicked(0)) drag=hit;
            }
            seek=hit;
        }
        else
        {
            selection.clear();
            seek=target;
            scrubbing=ImGui::IsMouseClicked(0);
        }
        if (ImGui::IsMouseClicked(1)) ImGui::OpenPopup("Key actions");
    }
    if (active && scrubbing) seek=target;
    if (!active) scrubbing=false;

    const bool shortcuts = ImGui::IsWindowFocused() && !io.WantTextInput && !playing &&
        !ImGui::IsAnyItemActive() && !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup);
    bool copy = shortcuts && io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C,false);
    bool paste = shortcuts && io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_V,false);
    bool remove = shortcuts && (ImGui::IsKeyPressed(ImGuiKey_Delete,false) || ImGui::IsKeyPressed(ImGuiKey_X,false));
    if (ImGui::BeginPopup("Key actions"))
    {
        copy |= ImGui::MenuItem("Copy","Ctrl+C",false,!selection.empty());
        paste |= ImGui::MenuItem("Paste","Ctrl+V",false,!clipboard.Empty());
        remove |= ImGui::MenuItem("Delete","Del",false,!selection.empty());
        ImGui::EndPopup();
    }
    if (copy && !selection.empty()) clipboard=Copy(clip);
    if (paste && Paste(clip,clipboard,int(frame),false)) { save=true; seek=int(frame); }
    if (remove && Erase(clip)) { save=true; seek=int(frame); }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) { selection.clear(); drag=-1; }
    const auto delta = ImGui::GetMouseDragDelta(0);
    int shift = drag>=0 && !selection.empty() && std::abs(delta.x)>0 ?
        std::max(-selection.begin()->frame,target-drag) : 0;
    if (drag>=0 && ImGui::IsMouseReleased(0))
    {
        const int draggedTo = drag + shift;
        if (hover && shift && Paste(clip,Copy(clip),selection.begin()->frame+shift,true))
        {
            save=true;
            seek=draggedTo;
        }
        drag=-1;
        shift=0;
    }
    if (!ImGui::IsMouseDown(0)) drag=-1;

    auto& draw=*ImGui::GetWindowDrawList();
    draw.AddRectFilled(p,{p.x+width,bottom},EditorTheme::Recess,4);
    draw.AddRectFilled(p,{p.x+width,top},EditorTheme::Header,4);
    draw.AddText({p.x+8,p.y+3},EditorTheme::Muted,"Seconds");
    for (int i=firstRow; i<std::min(int(rows.size()),firstRow+capacity); ++i)
    {
        const auto& item=rows[i];
        const float y=rowY(i);
        const float start=y-rowHeight/2;
        if (item.path==current)
            draw.AddRectFilled({p.x,start},{p.x+width,start+rowHeight},IM_COL32(56,76,95,150));
        draw.AddLine({p.x,start},{p.x+width,start},EditorTheme::Border);
        draw.PushClipRect({p.x,start},{left-10,start+rowHeight},true);
        const auto color=!item.id ? IM_COL32(238,138,116,255) :
            item.path==current ? EditorTheme::Text : EditorTheme::Muted;
        float x0=p.x+8;
        if (!item.path.empty())
        {
            draw.AddLine({x0+4,y-5},{x0+4,y+1},color);
            draw.AddLine({x0+4,y+1},{x0+10,y+1},color);
            x0+=16;
        }
        draw.AddText({x0,y-8},color,item.label.c_str());
        draw.PopClipRect();
    }
    if (maxScroll)
    {
        const float unit=(bottom-top)/rows.size();
        draw.AddRectFilled({left-12,top+unit*firstRow},{left-9,top+unit*(firstRow+capacity)},EditorTheme::Muted,1);
    }
    draw.PushClipRect({left-8,p.y},{p.x+width,bottom},true);
    const float end=x(clip.LastMarker());
    if (end>=left) draw.AddRectFilled({left,top-2},{std::min(right,end),top},EditorTheme::Accent);
    const float minTick=visible/clip.fps*64/span;
    float step=std::pow(10.f,std::floor(std::log10(minTick)));
    for (float factor : {1.f,2.f,5.f,10.f})
        if (step*factor>=minTick) { step*=factor; break; }
    const float tick=std::max(1.f,step*clip.fps);
    for (int i=int(std::ceil(first/tick)); i*tick<=first+visible+.001f; ++i)
    {
        float pos=x(i*tick);
        char text[32];
        std::snprintf(text,sizeof(text),tick/clip.fps < .01f ? "%.3f" : "%.2f",i*tick/clip.fps);
        draw.AddText({std::min(pos-3,right-ImGui::CalcTextSize(text).x+8),p.y+3},EditorTheme::Text,text);
        draw.AddLine({pos,top},{pos,bottom},EditorTheme::Border);
    }
    auto marker=[&](int f,float b,bool isEvent,bool selected,bool ghost) {
        const float a=x(f);
        if (a<left-6 || a>right+6) return;
        auto color=ghost ? EditorTheme::Accent : selected ? IM_COL32_WHITE :
            isEvent ? EditorTheme::Accent : IM_COL32(248,188,91,255);
        if (selected) draw.AddCircleFilled({a,b},9,EditorTheme::Selection);
        if (isEvent)
        {
            draw.AddLine({a,b-6},{a,b+6},color,1.5f);
            draw.AddTriangleFilled({a,b-6},{a+8,b-3},{a,b+1},color);
        }
        else draw.AddQuadFilled({a,b-6},{a+6,b},{a,b+6},{a-6,b},color);
    };
    auto track=[&](const auto& values,float y,bool isEvent,const std::string& trackPath) {
        float last=left-10;
        for (auto it=values.lower_bound(int(first)); it!=values.end() && it->first<=first+visible; ++it)
        {
            bool selected=selection.count({it->first,isEvent,trackPath});
            if (!selected && x(it->first)-last<2) continue;
            marker(it->first,y,isEvent,selected,false);
            last=x(it->first);
        }
    };
    const float head=x(seek>=0 ? seek : frame);
    draw.AddLine({head,p.y+19},{head,bottom},EditorTheme::Accent,1.5f);
    draw.AddTriangleFilled({head-5,p.y+16},{head+5,p.y+16},{head,p.y+23},EditorTheme::Accent);
    track(clip.events,eventsY,true,"");
    for (int i=firstRow; i<std::min(int(rows.size()),firstRow+capacity); ++i)
        track(clip.ReadKeys(rows[i].path),rowY(i),false,rows[i].path);
    if (shift)
        for (const auto& m : selection)
        {
            if (m.event) marker(m.frame+shift,eventsY,true,false,true);
            else for (int i=firstRow; i<std::min(int(rows.size()),firstRow+capacity); ++i)
                if (rows[i].path==m.path) marker(m.frame+shift,rowY(i),false,false,true);
        }
    draw.PopClipRect();
    return seek;
}
