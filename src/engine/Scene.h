
#pragma once

#include "GameObject.h"

#include <memory>
#include <vector>
#include <string>

class Scene
{
private:
    std::vector<std::unique_ptr<GameObject>> objects;
    int nextId = 1;

public:
    Scene Clone() const;
    GameObject* CreateObject(const std::string& name);
    GameObject* CreateSpecial(ObjectKind kind, GameObject* context = nullptr);
    GameObject* Find(int id) const;
    GameObject* Camera() const;
    int mainCamera = 0;
    bool SetParent(GameObject& object, GameObject* parent, bool keepWorld = true);
    void RemoveComponent(GameObject& object, Component type);
    bool DeleteObject(int id);

    std::vector<std::unique_ptr<GameObject>>& GetObjects();
    const std::vector<std::unique_ptr<GameObject>>& GetObjects() const;
};