#define IMGUI_DEFINE_MATH_OPERATORS
#include "EditorTheme.h"
#include "AnimatorGraph.h"
#include <algorithm>
#include <cmath>

namespace
{
constexpr int Entry = -2;
constexpr int None = -1;
constexpr float HalfWidth = 73, HalfHeight = 19;

float Length(ImVec2 v) { return std::sqrt(v.x*v.x+v.y*v.y); }
float Dot(ImVec2 a, ImVec2 b) { return a.x*b.x+a.y*b.y; }

void Arrow(ImDrawList& draw, ImVec2 a, ImVec2 b, ImU32 color, float width)
{
    const auto delta = b-a;
    if (Length(delta)<2) return;
    const auto d = delta/Length(delta);
    const auto n = ImVec2(-d.y,d.x);
    draw.AddLine(a,b,color,width);
    auto middle = a+delta*.55f;
    draw.AddTriangleFilled(middle+d*6,middle-d*4+n*4,middle-d*4-n*4,color);
}
}

AnimatorGraph::Action AnimatorGraph::Draw(Animator& a, int selected, bool preview, double frame)
{
    Action result;
    auto& io = ImGui::GetIO();
    auto& draw = *ImGui::GetWindowDrawList();
    const auto origin = ImGui::GetCursorScreenPos();
    const auto space = ImGui::GetContentRegionAvail();
    const ImVec2 size(std::max(space.x,100.f),std::max(space.y,92.f));
    ImGui::InvisibleButton("##stateCanvas",size,ImGuiButtonFlags_MouseButtonLeft |
        ImGuiButtonFlags_MouseButtonMiddle | ImGuiButtonFlags_MouseButtonRight);
    const bool hover = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    const auto mouse = io.MousePos;
    if (ImGui::IsWindowFocused()) focusedFrame = ImGui::GetFrameCount();
    if (lastSize.x!=size.x || lastSize.y!=size.y) fit=true;
    lastSize=size;
    std::vector<int> incoming(a.clips.size(),None);
    for (int i=0;i<int(a.transitions.size());++i)
        if (a.transitions[i].from==Transition::AnyState) incoming[a.transitions[i].to]=i;
    if (fit)
    {
        float left=-238,right=78,top=-62,bottom=22;
        for (const auto& s : a.clips)
        {
            left=std::min(left,s.x-HalfWidth); right=std::max(right,s.x+HalfWidth);
            top=std::min(top,s.y-HalfHeight); bottom=std::max(bottom,s.y+HalfHeight);
        }
        if (std::any_of(incoming.begin(),incoming.end(),[](int i){return i>=0;})) bottom+=26;
        zoom=std::clamp(std::min((size.x-32)/(right-left),(size.y-18)/(bottom-top)),.025f,1.25f);
        pan=size*.5f-ImVec2(left+right,top+bottom)*(.5f*zoom);
        fit=false;
    }
    if (hover && io.MouseWheel)
    {
        float old=zoom;
        zoom=std::clamp(zoom*std::pow(1.12f,io.MouseWheel),.025f,2.f);
        pan=mouse-origin-(mouse-origin-pan)*(zoom/old);
    }
    const auto center=[&](int i) {
        return origin+pan+(i==Entry ? ImVec2(-184,-42) : ImVec2(a.clips[i].x,a.clips[i].y))*zoom;
    };
    const auto half=[&](int i) {
        return (i==Entry ? ImVec2(48,15) : ImVec2(HalfWidth,HalfHeight))*zoom;
    };
    const auto port=[&](int i){ return center(i)+ImVec2(half(i).x,0); };
    int hit=None;
    bool onPort=false;
    for (int i=Entry; i<int(a.clips.size()); ++i)
    {
        if (i==None) continue;
        auto dist=mouse-center(i);
        bool socket=Length(mouse-port(i))<std::min(9.f,half(i).x*.45f);
        if (socket || (std::abs(dist.x)<=half(i).x && std::abs(dist.y)<=half(i).y))
        {
            hit=i;
            onPort=socket;
        }
    }
    draw.PushClipRect(origin,origin+size,true);
    draw.AddRectFilled(origin,origin+size,EditorTheme::Recess,5);
    float grid=32*zoom;
    while (grid<13) grid*=2;
    for (float x=std::fmod(pan.x,grid);x<size.x;x+=grid)
        draw.AddLine(origin+ImVec2(x,0),origin+ImVec2(x,size.y),EditorTheme::Section);
    for (float y=std::fmod(pan.y,grid);y<size.y;y+=grid)
        draw.AddLine(origin+ImVec2(0,y),origin+ImVec2(size.x,y),EditorTheme::Section);

    int hoveredEdge=None;
    float closestEdge=8;
    auto connect=[&](int from,int to,int index) {
        const auto v=center(to)-center(from);
        if (Length(v)<1) return;
        const auto unit=v/Length(v);
        const auto normal=ImVec2(-unit.y,unit.x);
        // Opposite directions occupy opposite sides of the same line.
        auto offset=normal*(from==Entry ? 0.f : 5.f*zoom);
        auto border=[&](int id, ImVec2 direction) {
            auto h=half(id);
            return center(id)+offset+direction/std::max(std::abs(direction.x)/h.x,std::abs(direction.y)/h.y);
        };
        auto start=border(from,unit),end=border(to,unit*-1);
        if (Dot(end-start,unit)<1) return;
        auto near=start+unit*std::clamp(Dot(mouse-start,unit),0.f,Length(end-start));
        const float distance = Length(mouse-near);
        bool over=hover && hit==None && index>=0 && distance<closestEdge;
        if (over) { hoveredEdge=index; closestEdge=distance; }
        bool highlight=over || edge==index;
        Arrow(draw,start,end,from==Entry ? IM_COL32(255,183,72,255) :
            highlight ? EditorTheme::Accent : EditorTheme::Icon,highlight ? 2.8f : 1.6f);
    };
    connect(Entry,a.entry,Entry);
    for (int i=0; i<int(a.transitions.size()); ++i)
        if (a.transitions[i].from!=Transition::AnyState)
            connect(a.transitions[i].from,a.transitions[i].to,i);

    // Keep global links at the destination so crossing lines never hide other states.
    for (int i=0;i<int(incoming.size());++i)
    {
        int index=incoming[i];
        if (index<0) continue;
        auto c=center(i),h=half(i);
        ImVec2 lo(c.x-h.x,c.y+h.y+1),hi(c.x+h.x,c.y+h.y+25*zoom);
        if (hi.y<=lo.y || h.x<10) continue;
        if (hover && hit==None && mouse.x>=lo.x && mouse.x<=hi.x && mouse.y>=lo.y && mouse.y<=hi.y)
            hoveredEdge=index;
        const auto& conditions=a.transitions[index].conditions;
        std::string label=conditions.empty() ? "Add condition" : a.parameters[conditions.front().parameter].name;
        if (conditions.size()>1) label+=" +"+std::to_string(conditions.size()-1);
        bool lit=hoveredEdge==index || edge==index;
        draw.AddRectFilled(lo,hi,lit ? EditorTheme::Selection : EditorTheme::Section,4);
        draw.PushClipRect(lo,hi,true);
        auto mid=(lo+hi)*.5f;
        Arrow(draw,{lo.x+6,mid.y},{lo.x+23,mid.y},EditorTheme::Accent,1.5f);
        float px=std::clamp(14*zoom,11.f,16.f);
        draw.AddText(ImGui::GetFont(),px,{lo.x+26,mid.y-px*.5f},EditorTheme::Accent,label.c_str());
        draw.PopClipRect();
    }

    if (hoveredEdge>=0 && !active)
    {
        const auto& link=a.transitions[hoveredEdge];
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::BeginTooltip();
        ImGui::Text("%s  ->  %s",link.from==Transition::AnyState ? "Any State" : a.clips[link.from].name.c_str(),a.clips[link.to].name.c_str());
        ImGui::TextDisabled("Blend %.2f s",link.blend);
        if (link.conditions.empty()) ImGui::TextUnformatted(link.from==Transition::AnyState ? "Add a condition to enable" : "On clip finish");
        for (const auto& condition : link.conditions)
        {
            const auto& p=a.parameters[condition.parameter];
            const char* operators[]={"==","!=",">","<"};
            if (p.type==ParameterType::Trigger) ImGui::TextUnformatted(p.name.c_str());
            else ImGui::Text("%s %s %g",p.name.c_str(),operators[int(condition.comparison)],condition.threshold);
        }
        ImGui::EndTooltip();
    }

    auto node=[&](int i) {
        const bool entry=i==Entry, start=i==a.entry;
        const auto c=center(i), h=half(i), lo=c-h, hi=c+h;
        bool pointed=hit==i && (hover || active);
        const auto bg=entry ? IM_COL32(58,191,132,255) : start ? IM_COL32(246,171,66,255) :
            pointed ? EditorTheme::Pressed : EditorTheme::Control;
        draw.AddRectFilled(lo+ImVec2(0,3),hi+ImVec2(0,3),IM_COL32(0,0,0,85),5);
        draw.AddRectFilled(lo,hi,bg,5);
        if ((selected==i && edge<0) || pointed || linking==i)
            draw.AddRect(lo-ImVec2(2,2),hi+ImVec2(2,2),EditorTheme::Accent,6.f,2.f);
        const char* text=entry ? "Entry" : a.clips[i].name.c_str();
        auto font=ImGui::GetFont();
        float pixels=std::clamp(15*zoom,11.f,17.f);
        auto dims=font->CalcTextSizeA(pixels,FLT_MAX,0,text);
        if (h.x<7) return;
        draw.PushClipRect(lo+ImVec2(5,0),hi-ImVec2(6,0),true);
        draw.AddText(font,pixels,{std::max(lo.x+6,c.x-dims.x/2),c.y-dims.y/2},
            entry || start ? EditorTheme::Divider : IM_COL32_WHITE,text);
        draw.PopClipRect();
        if (preview && selected==i)
            draw.AddRectFilled({lo.x,hi.y-3},{lo.x+2*h.x*float(frame/std::max(1,a.clips[i].LastMarker())),hi.y},EditorTheme::Accent);
        draw.AddCircleFilled(port(i),5.5f,EditorTheme::Divider);
        draw.AddCircleFilled(port(i),pointed && onPort ? 5.f : 3.3f,EditorTheme::Accent);
    };
    node(Entry);
    for (int i=0;i<int(a.clips.size());++i) node(i);
    if (linking!=None) Arrow(draw,port(linking),mouse,EditorTheme::Accent,2);
    draw.PopClipRect();

    auto finishLink=[&] {
        if (hit>=0 && linking!=hit && mouse.x>=origin.x && mouse.x<=origin.x+size.x &&
            mouse.y>=origin.y && mouse.y<=origin.y+size.y)
        {
            if (linking==Entry) { a.entry=hit; edge=None; }
            else edge=a.Connect(linking,hit);
            result.changed=true;
        }
        linking=None;
        awaitingClick=false;
    };
    if (hover && hit!=None && !preview && !active)
    {
        if (onPort) ImGui::SetItemTooltip("Drag to another state");
        else if (hit>=0) ImGui::SetItemTooltip("%s",a.clips[hit].file->filename().u8string().c_str());
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape,false) || (hover && ImGui::IsMouseClicked(1)))
    {
        linking=None;
        awaitingClick=false;
    }
    if (hover && !preview && ImGui::IsMouseClicked(0))
    {
        if (awaitingClick) finishLink();
        else if (hit!=None && (onPort || hit==Entry)) linking=hit;
        else if (hit>=0)
        {
            edge=None;
            result.select=hit;
            result.edit=ImGui::IsMouseDoubleClicked(0);
            dragging=result.edit ? None : hit;
        }
        else edge=hoveredEdge>=0 ? hoveredEdge : None;
    }
    if (active && ImGui::IsMouseDragging(2)) pan+=io.MouseDelta;
    if (active && !preview && ImGui::IsMouseDragging(0))
    {
        if (dragging>=0)
        {
            moved=true;
            auto& state=a.clips[dragging];
            state.x+=io.MouseDelta.x/zoom;
            state.y+=io.MouseDelta.y/zoom;
        }
        else if (linking==None && edge==None) pan+=io.MouseDelta;
    }
    if (ImGui::IsMouseReleased(0))
    {
        if (dragging>=0 && moved) result.changed=true;
        moved=false;
        dragging=None;
        if (linking!=None && !awaitingClick) finishLink();
    }
    if (hover && hit>=0 && !preview && ImGui::IsMouseClicked(1))
    {
        context=hit;
        edge=None;
        result.select=hit;
        ImGui::OpenPopup("State actions");
    }
    if (ImGui::BeginPopup("State actions"))
    {
        if (ImGui::MenuItem("Make transition",nullptr,false,a.clips.size()>1))
        {
            linking=context;
            awaitingClick=true;
        }
        if (ImGui::MenuItem("Any State transition"))
        {
            edge=a.Connect(Transition::AnyState,context);
            result.changed=true;
        }
        if (ImGui::MenuItem("Set as default",nullptr,a.entry==context))
        {
            a.entry=context;
            result.changed=true;
        }
        if (ImGui::MenuItem("Edit animation")) result.edit=true;
        if (ImGui::MenuItem("Remove state")) result.remove=context;
        ImGui::EndPopup();
    }
    return result;
}
