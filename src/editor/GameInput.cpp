#define NOMINMAX
#define GLFW_EXPOSE_NATIVE_WIN32
#include "GameInput.h"
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>
#include <commctrl.h>
#include <algorithm>

namespace
{
LRESULT CALLBACK TouchInput(HWND window,UINT message,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR user)
{
    if (message==WM_NCDESTROY) RemoveWindowSubclass(window,TouchInput,id);
    if (message!=WM_TOUCH) return DefSubclassProc(window,message,w,l);
    auto& input=*reinterpret_cast<scripting::Devices*>(user);
    auto handle=reinterpret_cast<HTOUCHINPUT>(l);
    TOUCHINPUT events[32]{};
    const UINT count=LOWORD(w);
    if (count<=32 && GetTouchInputInfo(handle,count,events,sizeof(TOUCHINPUT)))
    {
        for (UINT i=0;i<count;++i)
        {
            const auto& event=events[i];
            int n=0;
            while (n<input.count && input.touches[n].id!=event.dwID) ++n;
            if (n==input.count)
            {
                if ((event.dwFlags&TOUCHEVENTF_UP) || n>=int(input.touches.size())) continue;
                ++input.count;
            }
            POINT pos{TOUCH_COORD_TO_PIXEL(event.x),TOUCH_COORD_TO_PIXEL(event.y)};
            ScreenToClient(window,&pos);
            const auto phase=(event.dwFlags&TOUCHEVENTF_UP) ? TouchPhase::Ended :
                (event.dwFlags&TOUCHEVENTF_DOWN) ? TouchPhase::Began : TouchPhase::Moved;
            input.touches[n]={event.dwID,float(pos.x),float(pos.y),phase};
        }
    }
    CloseTouchInputHandle(handle);
    return 0;
}
}

void GameInput::Attach(GLFWwindow* window)
{
    HWND hwnd=glfwGetWin32Window(window);
    if (RegisterTouchWindow(hwnd,0) &&
        !SetWindowSubclass(hwnd,TouchInput,1,reinterpret_cast<DWORD_PTR>(&state)))
        UnregisterTouchWindow(hwnd);
}

void GameInput::Key(int key,int action)
{
    if (key<0 || key>GLFW_KEY_LAST || action==GLFW_REPEAT) return;
    state.keys[key]=action==GLFW_PRESS;
    (action==GLFW_PRESS ? state.keyPress : state.keyRelease).set(key);
}

void GameInput::Button(int button,int action)
{
    if (button<0 || button>GLFW_MOUSE_BUTTON_LAST) return;
    state.mouse[button]=action==GLFW_PRESS;
    (action==GLFW_PRESS ? state.mousePress : state.mouseRelease).set(button);
}

void GameInput::Reset()
{
    state={};
    moved=false;
}

scripting::Devices GameInput::Sample(GLFWwindow* window,float x,float y,float dx,float dy)
{
    // Callbacks track brief taps. Recheck held buttons once after focus or pause changes.
    if (!moved)
    {
        for (int key=GLFW_KEY_SPACE;key<=GLFW_KEY_LAST;++key)
            if (glfwGetKey(window,key)==GLFW_PRESS) state.keys.set(key);
        for (int button=0;button<=GLFW_MOUSE_BUTTON_LAST;++button)
            if (glfwGetMouseButton(window,button)==GLFW_PRESS) state.mouse.set(button);
    }
    state.cursor={x,y,0};
    state.motion=moved ? Vector3{dx,dy,0} : Vector3{};
    moved=true;
    GLFWgamepadstate pad{};
    if (controller>=0 && !glfwGetGamepadState(controller,&pad)) controller=-1;
    if (controller<0 && glfwGetTime()>=nextScan)
    {
        nextScan=glfwGetTime()+.5;
        for (int i=GLFW_JOYSTICK_1;i<=GLFW_JOYSTICK_LAST;++i)
            if (glfwJoystickPresent(i) && glfwGetGamepadState(i,&pad)) { controller=i; break; }
    }
    state.connected=controller>=0;
    for (int i=0;i<=GLFW_GAMEPAD_BUTTON_LAST;++i) state.pad[i]=state.connected && pad.buttons[i]==GLFW_PRESS;
    for (int i=0;i<=GLFW_GAMEPAD_AXIS_LAST;++i) state.axes[i]=state.connected ? pad.axes[i] : 0;
    auto snapshot=state;
    state.keyPress.reset();
    state.keyRelease.reset();
    state.mousePress.reset();
    state.mouseRelease.reset();
    state.scroll=0;
    int live=0;
    for (int i=0;i<state.count;++i)
        if (state.touches[i].phase!=TouchPhase::Ended)
        {
            state.touches[i].phase=TouchPhase::Stationary;
            state.touches[live++]=state.touches[i];
        }
    state.count=live;
    return snapshot;
}
