#define NOMINMAX
#include "ScriptRuntime.h"
#include "ScriptSource.h"
#include "../../sdk/Script.h"
#include <windows.h>
#include <fstream>
#include <cmath>
#include <stdexcept>
#include <unordered_map>

namespace fs = std::filesystem;
namespace
{
void Compile(const fs::path& source, const fs::path& output, const std::string& code)
{
    const fs::path compiler = fs::u8path(MEST_CXX);
    const fs::path sdk = fs::u8path(MEST_SDK);
    const auto directory = output.parent_path();
    const auto log = directory / "build.log";
    const auto generated = directory / "script.cpp";
    std::ofstream unit(generated);
    unit << "#line 1 \"" << source.generic_u8string() << "\"\n" << code;
    unit.close();
    if (!unit) throw std::runtime_error("Cannot write the script build file.");
    std::wstring command = L"\"" + compiler.wstring() +
        L"\" -std=c++17 -shared -O1 -fmax-errors=6 -fdiagnostics-color=never -I\"" +
        sdk.wstring() + L"\" -iquote \"" + source.parent_path().wstring() + L"\" \"" + generated.wstring() + L"\" -o \"" + output.wstring() + L"\"";

    SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE diagnostics = CreateFileW(log.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &security,
                                     CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (diagnostics == INVALID_HANDLE_VALUE)
        throw std::runtime_error("Cannot create the C++ build log.");
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdOutput = startup.hStdError = diagnostics;
    PROCESS_INFORMATION process{};
    const bool started = CreateProcessW(compiler.c_str(), command.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW, nullptr, directory.c_str(), &startup, &process);
    CloseHandle(diagnostics);
    if (!started)
        throw std::runtime_error("Cannot start the C++ compiler at " + compiler.u8string());
    CloseHandle(process.hThread);
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(process.hProcess, &exitCode);
    CloseHandle(process.hProcess);
    if (exitCode != 0)
    {
        std::ifstream input(log);
        std::string message(16384, '\0');
        input.read(message.data(), message.size());
        message.resize(input.gcount());
        throw std::runtime_error("Failed to build " + source.filename().u8string() + "\n" + message);
    }
}
}

struct ScriptRuntime::State
{
    struct Module
    {
        fs::path binary;
        std::vector<ScriptField> fields;
        HMODULE handle = nullptr;
        scripting::Factory create = nullptr;
    };
    struct Instance
    {
        std::string name;
        std::vector<scripting::Binding> bindings;
        std::unique_ptr<Script> script;
    };
    fs::path directory;
    std::map<fs::path, Module> modules;
    std::vector<scripting::GameObject> objects;
    std::map<int,scripting::Image> images;
    std::map<int,scripting::Text> texts;
    std::map<int,scripting::Animation> animations;
    std::vector<TransformKey> before;
    scripting::Context context{};
    std::vector<Instance> instances;

    ~State()
    {
        instances.clear();
        std::error_code ec;
        for (auto& [file, module] : modules)
        {
            if (module.handle) FreeLibrary(module.handle);
            fs::remove(module.binary, ec);
        }
        if (!directory.empty())
        {
            fs::remove(directory / "script.cpp", ec);
            fs::remove(directory / "build.log", ec);
            fs::remove(directory, ec);
        }
    }

    void Invoke(bool starting, float dt)
    {
        for (auto& instance : instances)
        {
            try
            {
                instance.script->deltaTime = dt;
                if (starting) instance.script->Start();
                else instance.script->Update();
            }
            catch (const std::exception& e)
            {
                throw std::runtime_error(instance.name + (starting ? " Start(): " : " Update(): ") + e.what());
            }
            catch (...)
            {
                throw std::runtime_error(instance.name + " threw an unknown exception.");
            }
        }
    }
};

ScriptRuntime::~ScriptRuntime() = default;

ScriptRuntime::Sources ScriptRuntime::Collect(const Scene& scene)
{
    Sources files;
    for (const auto& object : scene.GetObjects())
    {
        if (object->scripts.empty() || !object->ActiveInHierarchy()) continue;
        for (const auto& script : object->scripts)
            if (script.enabled && script.file) files.insert(*script.file);
    }
    return files;
}

ScriptRuntime::ScriptRuntime(const Sources& files, const fs::path& root)
    : state(std::make_unique<State>())
{
    const auto assets = fs::canonical(root);
    for (unsigned i = 0; ; ++i)
    {
        auto path = fs::temp_directory_path() / ("mest-scripts-" + std::to_string(GetCurrentProcessId())
            + "-" + std::to_string(i));
        if (fs::create_directory(path))
        {
            state->directory = path;
            break;
        }
    }
    for (const auto& file : files)
    {
        const auto source = fs::weakly_canonical(file);
        const auto relative = source.lexically_relative(assets);
        if (relative.empty() || *relative.begin() == ".." || !_wcsicmp(relative.begin()->c_str(), L".mest-trash")
            || _wcsicmp(source.extension().c_str(), L".cpp") || !fs::is_regular_file(source))
            throw std::runtime_error("Missing or invalid C++ script in Assets: " + file.u8string());
        auto& module = state->modules[file];
        module.binary = state->directory / ("mest-behaviour-" + std::to_string(state->modules.size()) + ".dll");
        auto parsed = ReadScript(source);
        module.fields = std::move(parsed.fields);
        Compile(source, module.binary, parsed.code);
    }
}

void ScriptRuntime::Start(Scene& world)
{
    auto& s = *state;
    for (auto& [file, module] : s.modules)
    {
        module.handle = LoadLibraryW(module.binary.c_str());
        if (!module.handle) throw std::runtime_error("Cannot load " + file.u8string());
        module.create = reinterpret_cast<scripting::Factory>(GetProcAddress(module.handle, "CreateScriptInstance"));
        if (!module.create) throw std::runtime_error(file.u8string() + " needs SCRIPT(ClassName).");
    }
    // Gameplay keeps the object list fixed for the duration of Play.
    s.objects.reserve(world.GetObjects().size());
    std::unordered_map<int, scripting::GameObject*> byId;
    for (auto& object : world.GetObjects())
    {
        s.objects.push_back({object->id, object->name.c_str(), {object->position,object->rotation,object->scale}});
        byId.emplace(object->id, &s.objects.back());
        if (object->ui)
        {
            auto& ui = *object->ui;
            if (object->kind == ObjectKind::Image)
                s.images.emplace(object->id,scripting::Image{ui.visible,ui.color});
            if (object->kind == ObjectKind::Text)
                s.texts.emplace(object->id,scripting::Text{ui.text,ui.fontSize,ui.visible,ui.color});
        }
    }
    s.before.resize(s.objects.size());
    s.context = {s.objects.data(), s.objects.size(), nullptr, [](const void* input, int key) {
        return (*static_cast<const std::function<bool(int)>*>(input))(key);
    }, &world, [](void* scene,int id,const char* name,scripting::Parameter type,float value) {
        if (!name || !std::isfinite(value)) return false;
        auto* node = static_cast<Scene*>(scene)->Find(id);
        while (node && !node->animator) node = node->parent;
        if (!node || !node->Enabled(Component::Animator)) return false;
        for (auto& parameter : node->animator->parameters)
            if (parameter.name == name && int(parameter.type) == int(type))
            {
                parameter.value = value;
                return true;
            }
        return false;
    }};
    for (auto& object : world.GetObjects())
    {
        if (object->scripts.empty() || !object->ActiveInHierarchy()) continue;
        for (auto& binding : object->scripts)
        {
            if (!binding.enabled || !binding.file) continue;
            auto& module = s.modules.at(*binding.file);
            const auto name = binding.file->filename().u8string();
            State::Instance instance{name,{},{}};
            for (const auto& field : module.fields)
            {
                auto& slot = instance.bindings.emplace_back();
                auto found = binding.references.find(field);
                if (found == binding.references.end()) continue;
                const int id = found->second;
                const auto* target = world.Find(id);
                if (!target || !AcceptsScriptField(field.type,*target)) continue;
                switch (field.type)
                {
                case ScriptType::GameObject: slot.object = byId.at(id); break;
                case ScriptType::Transform: slot.transform = &byId.at(id)->transform; break;
                case ScriptType::Image: slot.image = &s.images.at(id); break;
                case ScriptType::Text: slot.text = &s.texts.at(id); break;
                case ScriptType::Animation:
                    slot.animation = &s.animations.try_emplace(id,scripting::Animation{&s.context,id}).first->second;
                    break;
                }
            }
            try
            {
                instance.script.reset(module.create(s.context, *byId.at(object->id),instance.bindings.data()));
                if (!instance.script) throw std::runtime_error("Invalid script");
                s.instances.push_back(std::move(instance));
            }
            catch (...) { throw std::runtime_error("Cannot construct " + name); }
        }
    }
    s.Invoke(true, 0);
}

bool ScriptRuntime::Update(float dt, const std::function<bool(int)>& held)
{
    auto& s = *state;
    for (size_t i = 0; i < s.objects.size(); ++i)
    {
        const auto& t = s.objects[i].transform;
        s.before[i] = {t.position, t.rotation, t.scale};
    }
    s.context.input = &held;
    try { s.Invoke(false, dt); }
    catch (...) { s.context.input = nullptr; throw; }
    s.context.input = nullptr;
    for (size_t i = 0; i < s.objects.size(); ++i)
    {
        const auto& t = s.objects[i].transform;
        const auto& old = s.before[i];
        if (t.position != old.position || t.rotation != old.rotation || t.scale != old.scale)
            return true;
    }
    return false;
}
