#pragma once
#include "Frame.h"

class Time
{
public:
    static float GetDeltaTime() { return scripting::current ? scripting::current->dt : 0; }
    static float GetUnscaledDeltaTime() { return scripting::current ? scripting::current->unscaled : 0; }
    static constexpr float GetFixedDeltaTime() { return scripting::Frame::fixed; }
    static double GetTime() { return scripting::current ? scripting::current->elapsed : 0; }
    static float GetTimeScale() { return scripting::current ? scripting::current->scale : 1; }
    static bool SetTimeScale(float scale)
    {
        if (!scripting::current || !std::isfinite(scale) || scale<0 || scale>100) return false;
        scripting::current->scale=scale;
        return true;
    }
};
