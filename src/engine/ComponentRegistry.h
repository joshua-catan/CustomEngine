#pragma once
#include "GameObject.h"
#include <map>

// Explicit per-project factories avoid global initialization order and DLL lifetime dependencies.
class ComponentRegistry
{
    struct Factory
    {
        std::type_index type;
        Component* (*attach)(GameObject&);
    };
    std::map<std::string,Factory> entries;
public:
    template<class T> bool Register(const std::string& name)
    {
        static_assert(std::is_base_of_v<Component,T> && std::is_default_constructible_v<T>);
        if (name.empty()) return false;
        for (const auto& pair : entries)
            if (pair.second.type==typeid(T)) return false;
        return entries.emplace(name,Factory{typeid(T),[](GameObject& object)->Component* {
            return object.AddComponent<T>();
        }}).second;
    }
    Component* Attach(GameObject& object,const std::string& name) const
    {
        auto it=entries.find(name);
        return it==entries.end() ? nullptr : it->second.attach(object);
    }
    std::vector<std::string> Names() const
    {
        std::vector<std::string> result;
        for (const auto& pair : entries) result.push_back(pair.first);
        return result;
    }
    bool Unregister(const std::string& name) { return entries.erase(name)!=0; }
};
