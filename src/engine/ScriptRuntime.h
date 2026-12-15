#pragma once
#include "Scene.h"
#include <functional>
#include <set>

class ScriptRuntime
{
public:
    using Sources = std::set<std::filesystem::path>;
    static Sources Collect(const Scene& scene);
    // Compile on a worker. Load and run native code only on the game thread.
    ScriptRuntime(const Sources& files, const std::filesystem::path& root);
    ~ScriptRuntime();
    void Start(Scene& world);
    bool Update(float dt, const std::function<bool(int)>& held);
private:
    struct State;
    std::unique_ptr<State> state;
};
