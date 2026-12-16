#pragma once
#include <cmath>
#include <cstdint>
#include <functional>
#include <list>
#include <utility>

struct Wait
{
    float seconds=0;
    unsigned frames=0;
    bool done=false;
};
inline Wait WaitForSeconds(float seconds) { return {seconds,0,false}; }
inline Wait WaitForFrames(unsigned frames) { return {0,frames,false}; }
inline Wait Finished() { return {0,0,true}; }

// A C++17 coroutine is a stateful callback returning the next wait.
// Timers belong to one script instance and never outlive its bindings.
class ScriptTimers
{
public:
    using Timer=std::uint64_t;
    Timer StartCoroutine(std::function<Wait()> step)
    {
        return Schedule(std::move(step),0);
    }
    Timer Invoke(std::function<void()> action,float delay)
    {
        if (!action) return 0;
        return Schedule([fn=std::move(action)] { fn(); return Finished(); },delay);
    }
    Timer InvokeRepeating(std::function<void()> action,float delay,float period)
    {
        if (!action || !std::isfinite(period) || period<=0) return 0;
        return Schedule([fn=std::move(action),period] { fn(); return WaitForSeconds(period); },delay);
    }
    void CancelInvoke(Timer id)
    {
        for (auto& task : tasks)
            if (task.id==id) task.cancelled=true;
    }
    void StopCoroutine(Timer id) { CancelInvoke(id); }
    void CancelAll()
    {
        for (auto& task : tasks) task.cancelled=true;
    }

private:
    friend class ScriptRuntime;
    struct Task
    {
        Timer id;
        std::function<Wait()> step;
        Wait wait;
        bool cancelled=false;
    };
    std::list<Task> tasks;
    Timer nextId=1;

    Timer Schedule(std::function<Wait()> step,float delay)
    {
        if (!step || !std::isfinite(delay) || delay<0) return 0;
        tasks.push_back({nextId++,std::move(step),WaitForSeconds(delay)});
        return tasks.back().id;
    }

    void AdvanceTimers(float dt)
    {
        const Timer limit=nextId;
        for (auto it=tasks.begin();it!=tasks.end() && it->id<limit;)
        {
            auto& task=*it;
            if (!task.cancelled)
            {
                if (task.wait.frames) --task.wait.frames;
                task.wait.seconds-=dt;
                if (!task.wait.frames && task.wait.seconds<=0)
                {
                    task.wait=task.step();
                    if (task.wait.done || !std::isfinite(task.wait.seconds)) task.cancelled=true;
                }
            }
            if (task.cancelled) it=tasks.erase(it);
            else ++it;
        }
    }
};
