#include "Animation.h"
#include <chrono>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <stdexcept>
#include <set>

namespace fs = std::filesystem;

namespace
{
constexpr std::uintmax_t MaxControllerBytes = 8 * 1024 * 1024;
constexpr size_t MaxMarkers = 2000000;
}

int Animator::Connect(int from, int to)
{
    if (from < Transition::AnyState || to < 0 || from >= int(clips.size()) || to >= int(clips.size()) || from == to)
        return -1;
    for (int i=0; i<int(transitions.size()); ++i)
        if (transitions[i].from == from && transitions[i].to == to) return i;
    transitions.push_back({from,to});
    return int(transitions.size())-1;
}

// Preserve user-authored conditions and existing parameters of other types.
int Animator::AddStateTrigger(int state)
{
    if (state<0 || state>=int(clips.size())) return -1;
    for (int i=0;i<int(transitions.size());++i)
        if (transitions[i].from==Transition::AnyState && transitions[i].to==state) return i;
    const auto& name=clips[state].name;
    if (name.empty() || name.size()>63 ||
        std::count_if(clips.begin(),clips.end(),[&](const auto& s){ return s.name==name; })!=1) return -1;
    int index=0;
    while (index<int(parameters.size()) && parameters[index].name!=name) ++index;
    if (index==int(parameters.size()))
    {
        if (index>=1024) return -1;
        parameters.push_back({name,ParameterType::Trigger});
    }
    else if (parameters[index].type!=ParameterType::Trigger) return -1;
    int edge=Connect(Transition::AnyState,state);
    transitions[edge].conditions.push_back({index});
    return edge;
}

void Animator::SaveController() const
{
    if (!controller || _wcsicmp(controller->extension().c_str(),L".mestcontroller"))
        throw std::runtime_error("Invalid Animator file name.");
    size_t markers = 0;
    for (const auto& clip : clips) markers += clip.MarkerCount();
    if (markers > MaxMarkers || parameters.size()>1024 ||
        std::any_of(transitions.begin(),transitions.end(),[](const Transition& t){return t.conditions.size()>1024;}))
        throw std::runtime_error("Too many keys or parameters to save this controller.");
    auto temp = *controller;
    temp += ".tmp-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    try
    {
        std::ofstream out(temp,std::ios::binary);
        out.exceptions(std::ios::failbit | std::ios::badbit);
        out.imbue(std::locale::classic());
        bool any=std::any_of(transitions.begin(),transitions.end(),[](const auto& t){ return t.from==Transition::AnyState; });
        out << "MESTCONTROLLER " << (any ? 3 : 2) << '\n'  << clips.size() << ' ' << parameters.size() << ' '
            << transitions.size() << ' ' << entry << '\n' << std::setprecision(9);
        for (const auto& state : clips)
        {
            if (!state.file || _wcsicmp(state.file->extension().c_str(),L".mestanim"))
                throw std::runtime_error("A state needs a .mestanim file.");
            auto relative = state.file->lexically_relative(controller->parent_path());
            if (relative.empty()) relative = *state.file; // Different Windows drives.
            out << std::quoted(state.name) << ' ' << std::quoted(relative.generic_u8string()) << ' '
                << state.stateSpeed << ' ' << state.x << ' ' << state.y << '\n';
        }
        for (const auto& p : parameters)
            out << std::quoted(p.name) << ' ' << int(p.type) << ' '
                << (p.type == ParameterType::Trigger ? 0.f : p.value) << '\n';
        for (const auto& t : transitions)
        {
            out << t.from << ' ' << t.to << ' ' << t.blend << ' ' << t.conditions.size();
            for (const auto& c : t.conditions)
                out << ' ' << c.parameter << ' ' << int(c.comparison) << ' ' << c.threshold;
            out << '\n';
        }
        out.close();
        if (fs::file_size(temp)>MaxControllerBytes)
            throw std::runtime_error("Controller exceeds the file size limit.");
        fs::rename(temp,*controller);
    }
    catch (...)
    {
        std::error_code ec;
        fs::remove(temp,ec);
        throw std::runtime_error("Cannot save Animator. Check the controller and clip paths.");
    }
}

Animator Animator::LoadController(const fs::path& path)
{
    const std::runtime_error invalid("Invalid or unsupported Animator file.");
    if (fs::file_size(path) > MaxControllerBytes) throw invalid;
    std::ifstream in(path,std::ios::binary);
    in.imbue(std::locale::classic());
    Animator result;
    result.controller = std::make_shared<fs::path>(path);
    std::string magic;
    int version, states, values, links;
    if (!(in >> magic >> version >> states >> values >> links >> result.entry) ||
        magic != "MESTCONTROLLER" || (version < 1 || version > 3) || states < 0 ||
        values < 0 || values > 1024 || links < 0 ||
        result.entry < 0 || result.entry >= (states ? states : 1)) throw invalid;
    size_t markers = 0;
    for (int i=0; i<states; ++i)
    {
        std::string name, motion;
        float speed, x, y;
        if (!(in >> std::quoted(name) >> std::quoted(motion) >> speed >> x >> y) ||
            name.empty() || name.size()>1024 || motion.empty() || motion.size()>32768 ||
            motion.find('\0') != std::string::npos || !std::isfinite(speed) || speed < .05f || speed > 4 ||
            !std::isfinite(x) || !std::isfinite(y) || std::abs(x)>1000000 || std::abs(y)>1000000) throw invalid;
        auto file = (path.parent_path()/fs::u8path(motion)).lexically_normal();
        if (_wcsicmp(file.extension().c_str(),L".mestanim") || file.root_name().wstring().size()>2) throw invalid;
        if (!fs::is_regular_file(file))
            throw std::runtime_error("Missing clip: "+file.filename().u8string());
        auto& state = result.clips.emplace_back(AnimationClip::Load(file));
        markers += state.MarkerCount();
        if (markers > MaxMarkers) throw invalid;
        state.name = name;
        state.stateSpeed = speed;
        state.x = x;
        state.y = y;
    }
    std::set<std::string> names;
    for (int i=0; i<values; ++i)
    {
        AnimationParameter p;
        int type;
        if (!(in >> std::quoted(p.name) >> type >> p.value) || type<0 || type>3 ||
            p.name.empty() || p.name.size()>63 || !names.insert(p.name).second ||
            !std::isfinite(p.value) || (type==int(ParameterType::Int) && std::abs(p.value)>1000000)) throw invalid;
        p.type = ParameterType(type);
        result.parameters.push_back(p);
    }
    std::set<std::pair<int,int>> edges;
    for (int i=0; i<links; ++i)
    {
        Transition t;
        if (!(in >> t.from >> t.to) || t.from<(version>=3 ? Transition::AnyState : 0) || t.from>=states || t.to<0 || t.to>=states ||
            t.from==t.to || !edges.emplace(t.from,t.to).second) throw invalid;
        int count = 1;
        if (version == 1) t.blend = 0;
        else if (!(in >> t.blend >> count) || !std::isfinite(t.blend) || t.blend<0 ||
                 t.blend>60 || count<0 || count>1024) throw invalid;
        for (int j=0; j<count; ++j)
        {
            Condition c;
            int op;
            if (!(in >> c.parameter >> op >> c.threshold) || op<0 || op>3 ||
                !std::isfinite(c.threshold)) throw invalid;
            if (version==1 && c.parameter == -1) continue;
            if (c.parameter<0 || c.parameter>=values ||
                (result.parameters[c.parameter].type==ParameterType::Int && std::abs(c.threshold)>1000000)) throw invalid;
            c.comparison = Comparison(op);
            t.conditions.push_back(c);
        }
        result.transitions.push_back(t);
    }
    if (!(in >> std::ws).eof()) throw invalid;
    return result;
}
