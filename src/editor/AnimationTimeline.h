#pragma once
#include "engine/Animation.h"
#include <set>

struct AnimationTimeline
{
    struct Marker
    {
        int frame;
        bool event;
        std::string path;
        bool operator<(const Marker& b) const
        {
            if (frame!=b.frame) return frame<b.frame;
            return event!=b.event ? event<b.event : path<b.path;
        }
    };
    struct Clipboard
    {
        std::map<std::string,AnimationClip::Track> keys;
        std::map<int,std::string> events;
        bool Empty() const { return keys.empty() && events.empty(); }
    };
    struct Row
    {
        std::string path, label;
        int id;
    };
    std::vector<Row> rows;
    std::string current;
    int firstRow = 0, selectObject = 0;
    bool editEvent = false, revealRow = false;
    std::set<Marker> selection;
    Clipboard clipboard;
    float first = 0, seconds = 1;
    int drag = -1, focusedFrame = -2;
    bool scrubbing = false, fit = true, reveal = false;

    void Reset();
    int Draw(AnimationClip& clip, double frame, bool playing, bool& save);
    Clipboard Copy(const AnimationClip& clip) const;
    bool Erase(AnimationClip& clip);
    bool Paste(AnimationClip& clip, const Clipboard& data, int frame, bool move);
};
