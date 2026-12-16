#pragma once
#include "Frame.h"

class Input
{
    template<size_t N> static bool Test(const std::bitset<N>& bits,int code)
    {
        return code>=0 && size_t(code)<N && bits[size_t(code)];
    }
    static const scripting::Devices& Now()
    {
        static const scripting::Devices empty;
        return scripting::current ? scripting::current->now : empty;
    }
    static bool ActionState(std::string_view name,int edge)
    {
        auto* f=scripting::current;
        if (!f) return false;
        auto it=f->actions.find(name);
        if (it==f->actions.end()) return false;
        const auto& a=it->second;
        auto held=[&](const auto& d){ return Test(d.keys,a.key)||Test(d.mouse,a.mouse)||Test(d.pad,a.pad); };
        bool now=held(f->now),before=held(f->previous);
        if (!edge) return now;
        if (edge>0) return !before && (now || GetKeyDown(a.key) || GetMouseButtonDown(a.mouse));
        return !now && (before || GetKeyUp(a.key) || GetMouseButtonUp(a.mouse));
    }
public:
    static bool GetKey(int key) { return Test(Now().keys,key); }
    static bool GetKeyDown(int key) { return Test(Now().keyPress,key); }
    static bool GetKeyUp(int key) { return Test(Now().keyRelease,key); }
    static bool GetKey(KeyCode key) { return GetKey(int(key)); }
    static bool GetKeyDown(KeyCode key) { return GetKeyDown(int(key)); }
    static bool GetKeyUp(KeyCode key) { return GetKeyUp(int(key)); }
    static bool GetMouseButton(int i) { return Test(Now().mouse,i); }
    static bool GetMouseButtonDown(int i) { return Test(Now().mousePress,i); }
    static bool GetMouseButtonUp(int i) { return Test(Now().mouseRelease,i); }
    static Vector3 GetMousePosition() { return Now().cursor; }
    static Vector3 GetMouseDelta() { return Now().motion*(scripting::current ? scripting::current->sensitivity : 1); }
    static float GetScroll() { return Now().scroll; }
    static void SetMouseSensitivity(float value)
    {
        if (scripting::current && std::isfinite(value) && value>=0) scripting::current->sensitivity=value;
    }
    static bool GamepadConnected() { return Now().connected; }
    static bool GetGamepadButton(PadButton button) { return Test(Now().pad,int(button)); }
    static bool GetGamepadButtonDown(PadButton button)
    {
        return GetGamepadButton(button) && !Test(scripting::current->previous.pad,int(button));
    }
    static bool GetGamepadButtonUp(PadButton button)
    {
        return scripting::current && Test(scripting::current->previous.pad,int(button)) && !GetGamepadButton(button);
    }
    static float GetGamepadAxis(PadAxis axis)
    {
        return size_t(axis)<Now().axes.size() ? Now().axes[size_t(axis)] : 0;
    }
    static int GetTouchCount() { return Now().count; }
    static Touch GetTouch(int i)
    {
        return i>=0 && i<GetTouchCount() && size_t(i)<Now().touches.size() ? Now().touches[i] : Touch{};
    }
    static void BindAction(const std::string& name,KeyCode key=KeyCode::NoneKey,int mouse=-1,int pad=-1)
    {
        if (scripting::current && !name.empty()) scripting::current->actions[name]={int(key),mouse,pad};
    }
    static void BindAxis(const std::string& name,KeyCode negative,KeyCode positive,int padAxis=-1)
    {
        if (scripting::current && !name.empty()) scripting::current->axes[name]={int(negative),int(positive),padAxis};
    }
    static bool GetButton(std::string_view name) { return ActionState(name,0); }
    static bool GetButtonDown(std::string_view name) { return ActionState(name,1); }
    static bool GetButtonUp(std::string_view name) { return ActionState(name,-1); }
    static float GetAxis(std::string_view name)
    {
        if (!scripting::current) return 0;
        auto it=scripting::current->axes.find(name);
        if (it==scripting::current->axes.end()) return 0;
        const auto& a=it->second;
        float value=float(GetKey(a.positive))-float(GetKey(a.negative));
        if (value || a.analog<0) return value;
        float stick=GetGamepadAxis(PadAxis(a.analog));
        return std::abs(stick)>.15f ? stick : 0;
    }
};
