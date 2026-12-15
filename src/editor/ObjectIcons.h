#pragma once

#include "engine/GameObject.h"
#include "EditorTheme.h"

namespace ObjectIcons
{
inline ImU32 Color(ObjectKind kind)
{
    if (kind == ObjectKind::Camera)
        return IM_COL32(116, 207, 255, 255);
    if (kind >= ObjectKind::Directional && kind <= ObjectKind::Area)
        return IM_COL32(255, 208, 100, 255);
    if (kind >= ObjectKind::Canvas)
        return IM_COL32(110, 226, 191, 255);
    return EditorTheme::Icon;
}

// Coordinates are in a 16-unit square, with the origin at its center.
inline void Draw(ImDrawList& draw, ImVec2 center, float size, ObjectKind kind, Primitive primitive)
{
    const ImU32 color = Color(kind);
    const float scale = size / 16;
    const float stroke = 1.45f * scale;
    const auto point = [&](float x, float y)
    {
        return ImVec2(center.x + x * scale, center.y + y * scale);
    };
    const auto line = [&](float x, float y, float u, float v)
    {
        draw.AddLine(point(x,y), point(u,v), color, stroke);
    };
    const auto rect = [&](float x, float y, float u, float v, float rounding = 1)
    {
        draw.AddRect(point(x,y), point(u,v), color, rounding * scale, stroke);
    };
    const auto circle = [&](float x, float y, float radius)
    {
        draw.AddCircle(point(x,y), radius * scale, color, 16, stroke);
    };
    switch (kind)
    {
    case ObjectKind::Camera:
        draw.AddRectFilled(point(-7,-4.5f), point(2,4.5f), color, 1.6f * scale);
        draw.AddQuadFilled(point(3.5f,-2), point(7,-4.5f), point(7,4.5f), point(3.5f,2), color);
        return;
    case ObjectKind::Directional:
        circle(0,0,3.5f);
        for (float sign : {-1.f, 1.f})
        {
            line(0,5.5f*sign,0,7.5f*sign);
            line(5.5f*sign,0,7.5f*sign,0);
            line(4*sign,4,5.5f*sign,5.5f);
            line(4*sign,-4,5.5f*sign,-5.5f);
        }
        return;
    case ObjectKind::Point:
        draw.PathArcTo(point(0,-2), 4.7f*scale, 2.15f, 7.28f, 20);
        draw.PathStroke(color, stroke);
        line(-2.5f,2,-2,4);
        line(2.5f,2,2,4);
        line(-2,4,2,4);
        line(-1.5f,6.5f,1.5f,6.5f);
        return;
    case ObjectKind::Spot:
        draw.AddRectFilled(point(-3,-7), point(3,-3), color, scale);
        line(-2,-1.5f,-6,5);
        line(2,-1.5f,6,5);
        draw.AddEllipse(point(0,5), {6*scale,1.7f*scale}, color, 0, 16, stroke);
        return;
    case ObjectKind::Area:
        rect(-7,-6,7,0);
        line(-4,2,-6,6);
        line(0,2,0,7);
        line(4,2,6,6);
        return;
    case ObjectKind::Canvas:
        rect(-6,-5,6,5);
        for (float x : {-6.f, 6.f})
            for (float y : {-5.f, 5.f})
                draw.AddRectFilled(point(x-1.5f,y-1.5f), point(x+1.5f,y+1.5f), color);
        return;
    case ObjectKind::Panel:
        rect(-7,-6,7,6);
        line(-7,-2,7,-2);
        line(-2,-2,-2,6);
        return;
    case ObjectKind::Text:
        line(-6,-6,6,-6);
        line(-6,-6,-6,-3);
        line(6,-6,6,-3);
        line(0,-6,0,6);
        line(-3,6,3,6);
        return;
    case ObjectKind::Image:
        rect(-7,-6,7,6);
        draw.AddCircleFilled(point(3,-2.5f), 1.5f*scale, color);
        line(-7,4,-2,-1);
        line(-2,-1,2,3);
        line(2,3,4,1);
        line(4,1,7,4);
        return;
    case ObjectKind::Button:
        rect(-7,-5,7,5,4);
        line(-3,0,3,0);
        return;
    case ObjectKind::Spatial:
        break;
    }

    switch (primitive)
    {
    case Primitive::Cube:
        draw.AddNgon(center, 7.3f*scale, color, 6, stroke);
        line(-7,0,0,0);
        line(0,0,3.5f,-6);
        line(0,0,3.5f,6);
        break;
    case Primitive::Sphere:
        circle(0,0,6.6f);
        draw.AddEllipse(center, {3*scale,6.5f*scale}, color, 0, 16, stroke);
        break;
    case Primitive::Cylinder:
        draw.AddEllipse(point(0,-4.5f), {5.5f*scale,2*scale}, color, 0, 16, stroke);
        line(-5.5f,-4.5f,-5.5f,4.5f);
        line(5.5f,-4.5f,5.5f,4.5f);
        draw.AddBezierQuadratic(point(-5.5f,4.5f), point(0,9), point(5.5f,4.5f), color, stroke);
        break;
    case Primitive::Capsule:
        rect(-4.5f,-7,4.5f,7,4.5f);
        break;
    case Primitive::Plane:
        draw.AddQuad(point(-7,4), point(-3,-4), point(7,-4), point(3,4), color, stroke);
        break;
    case Primitive::Cone:
        line(-6,5,0,-7);
        line(0,-7,6,5);
        draw.AddEllipse(point(0,5), {6*scale,1.7f*scale}, color, 0, 16, stroke);
        break;
    case Primitive::Model:
        draw.AddTriangle(point(0,-7), point(7,6), point(-7,6), color, stroke);
        line(0,-7,0,2);
        line(0,2,-7,6);
        line(0,2,7,6);
        break;
    case Primitive::Empty:
        line(0,-7,0,1);
        line(0,1,-6,5);
        line(0,1,6,5);
        circle(0,1,1.5f);
        break;
    case Primitive::Count:
        break;
    }
}

inline std::string MenuLabel(const char* label)
{
    const float space = ImGui::CalcTextSize(" ").x;
    const int count = space > 0 ? int(21.f / space) + 1 : 6;
    return std::string(count, ' ') + label;
}

inline bool MenuItem(const char* label, ObjectKind kind, Primitive primitive = Primitive::Empty)
{
    const auto start = ImGui::GetCursorScreenPos();
    const float height = ImGui::GetTextLineHeight();
    const auto padded = MenuLabel(label);
    const bool clicked = ImGui::MenuItem(padded.c_str());
    Draw(*ImGui::GetWindowDrawList(), {start.x + height / 2, start.y + height / 2}, height, kind, primitive);
    return clicked;
}
}
