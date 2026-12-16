#pragma once
#include <array>
#include <bitset>
#include <cmath>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include "Vector3.h"

// Numeric values match the editor's GLFW keyboard and standard gamepad layout.
enum class KeyCode : int
{
    NoneKey=-1,Space=32, Apostrophe=39, Comma=44, Minus, Period, Slash,
    Alpha0=48, Alpha1, Alpha2, Alpha3, Alpha4, Alpha5, Alpha6, Alpha7, Alpha8, Alpha9,
    A=65,B,C,D,E,F,G,H,I,J,K,L,M,N,O,P,Q,R,S,T,U,V,W,X,Y,Z,
    Escape=256,Enter,Tab,Backspace,Insert,Delete,Right,Left,Down,Up,PageUp,PageDown,Home,End,
    F1=290,F2,F3,F4,F5,F6,F7,F8,F9,F10,F11,F12,
    LeftShift=340,LeftControl,LeftAlt,LeftSuper,RightShift,RightControl,RightAlt,RightSuper,Menu
};
enum class PadButton { A,B,X,Y,LeftBumper,RightBumper,Back,Start,Guide,LeftStick,RightStick,Up,Right,Down,Left };
enum class PadAxis { LeftX,LeftY,RightX,RightY,LeftTrigger,RightTrigger };
enum class TouchPhase { Began,Moved,Stationary,Ended };
struct Touch { unsigned id=0; float x=0,y=0; TouchPhase phase=TouchPhase::Stationary; };

namespace scripting
{
struct Devices
{
    std::bitset<349> keys,keyPress,keyRelease;
    std::bitset<8> mouse,mousePress,mouseRelease;
    std::bitset<15> pad;
    std::array<float,6> axes{};
    bool connected=false;
    Vector3 cursor{},motion{};
    float scroll=0;
    std::array<Touch,16> touches{};
    int count=0;
};

struct Action
{
    int key=-1,mouse=-1,pad=-1;
};
struct Axis
{
    int negative,positive;
    int analog=-1;
};

struct Frame
{
    Devices now,previous;
    float dt=0,unscaled=0,scale=1,sensitivity=1;
    double elapsed=0;
    static constexpr float fixed=1.f/60;
    std::map<std::string,Action,std::less<>> actions;
    std::map<std::string,Axis,std::less<>> axes{
        {"Horizontal",{'A','D',0}},{"Vertical",{'S','W'}}
    };

    void Advance(float seconds,const Devices& input)
    {
        previous=now;
        now=input;
        now.keyPress |= now.keys & ~previous.keys;
        now.keyRelease |= previous.keys & ~now.keys;
        now.mousePress |= now.mouse & ~previous.mouse;
        now.mouseRelease |= previous.mouse & ~now.mouse;
        unscaled=seconds;
        dt=seconds*scale;
        elapsed+=dt;
    }
};

// The host installs a scope during native calls. Each script DLL binds its own
// module-local pointer to this same play session at construction.
inline Frame* current=nullptr;
struct FrameScope
{
    Frame* old;
    explicit FrameScope(Frame& value) : old(std::exchange(current,&value)) {}
    ~FrameScope() { current=old; }
    FrameScope(const FrameScope&)=delete;
};
struct FixedScope
{
    Frame& frame;
    float old;
    explicit FixedScope(Frame& f) : frame(f),old(std::exchange(f.dt,Frame::fixed)) {}
    ~FixedScope() { frame.dt=old; }
};
}
