#pragma once
#include "GameObject.h"

struct ScriptSource
{
    std::vector<ScriptField> fields;
    std::string code;
};

// The Inspector and compiler must see exactly the same declarations.
ScriptSource ReadScript(const std::filesystem::path& path);
const char* ScriptTypeName(ScriptType type);
bool AcceptsScriptField(ScriptType type, const GameObject& object);
