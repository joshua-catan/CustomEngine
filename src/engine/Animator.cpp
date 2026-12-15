#include "Animation.h"
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <stdexcept>
#include <set>

namespace fs = std::filesystem;

int Animator::Connect(int from, int to)
{
    if (from < 0 || to < 0 || from >= int(clips.size()) || to >= int(clips.size()) || from == to)
        return -1;
    for (int i=0; i<int(transitions.size()); ++i)
        if (transitions[i].from == from && transitions[i].to == to) return i;
    transitions.push_back({from,to});
    return int(transitions.size())-1;
}

void Animator::SaveController() const
{
    if (!controller || _wcsicmp(controller->extension().c_str(),L".mestcontroller"))
        throw std::runtime_error("Invalid Animator file name.");
    auto temp = *controller;
    temp += ".tmp-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    try
    {
        std::ofstream out(temp,std::ios::binary);
        out.exceptions(std::ios::failbit | std::ios::badbit);
        out.imbue(std::locale::classic());
        out << "MESTCONTROLLER 1\n" << clips.size() << ' ' << parameters.size() << ' '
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
            out << t.from << ' ' << t.to << ' ' << t.parameter << ' ' << int(t.comparison)
                << ' ' << t.threshold << '\n';
        out.close();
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
    if (fs::file_size(path) > 8*1024*1024) throw invalid;
    std::ifstream in(path,std::ios::binary);
    in.imbue(std::locale::classic());
    Animator result;
    result.controller = std::make_shared<fs::path>(path);
    std::string magic;
    int version, states, values, links;
    if (!(in >> magic >> version >> states >> values >> links >> result.entry) ||
        magic != "MESTCONTROLLER" || version != 1 || states < 0 || states > 1024 ||
        values < 0 || values > 1024 || links < 0 || links > 16384 ||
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
        markers += state.keys.size()+state.events.size();
        if (markers > 2000000) throw invalid;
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
        int op;
        if (!(in >> t.from >> t.to >> t.parameter >> op >> t.threshold) ||
            t.from<0 || t.from>=states || t.to<0 || t.to>=states || t.from==t.to ||
            !edges.emplace(t.from,t.to).second || t.parameter < -1 || t.parameter>=values ||
            op<0 || op>3 || !std::isfinite(t.threshold)) throw invalid;
        if (t.parameter>=0 && result.parameters[t.parameter].type==ParameterType::Int &&
            std::abs(t.threshold)>1000000) throw invalid;
        t.comparison = Comparison(op);
        result.transitions.push_back(t);
    }
    if (!(in >> std::ws).eof()) throw invalid;
    return result;
}
