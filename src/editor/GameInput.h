#pragma once
#include "../../sdk/Frame.h"

struct GLFWwindow;

// Input owned by the Game window. Keep taps between frames, including a
// press and release delivered in the same GLFW event pump.
class GameInput
{
    scripting::Devices state;
    bool moved=false;
    int controller=-1;
    double nextScan=0;
public:
    void Attach(GLFWwindow* window);
    void Key(int key,int action);
    void Button(int button,int action);
    void Scroll(float amount) { state.scroll+=amount; }
    void Reset();
    scripting::Devices Sample(GLFWwindow* window,float x,float y,float dx,float dy);
};
