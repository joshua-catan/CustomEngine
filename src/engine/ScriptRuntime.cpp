#define NOMINMAX
#include "ScriptRuntime.h"
#include "ScriptSource.h"
#define MEST_SCRIPT_HOST
#include "../../sdk/Script.h"
#include <windows.h>
#include <fstream>
#include <cmath>
#include <stdexcept>
#include <unordered_map>

namespace fs = std::filesystem;
namespace
{
const scripting::Transform::Operations transformOps{
    [](void* p){ return static_cast<Transform*>(p)->GetPosition(); },
    [](void* p){ return static_cast<Transform*>(p)->GetRotation(); },
    [](void* p){ return static_cast<Transform*>(p)->GetWorldScale(); },
    [](void* p,Vector3 v){ return static_cast<Transform*>(p)->SetPosition(v); },
    [](void* p,Vector3 v){ static_cast<Transform*>(p)->SetRotation(v); },
    [](void* p){ return static_cast<Transform*>(p)->Forward(); },
    [](void* p){ return static_cast<Transform*>(p)->Right(); },
    [](void* p){ return static_cast<Transform*>(p)->Up(); },
    [](void* p,Vector3 v){ return static_cast<Transform*>(p)->LookAt(v); },
    [](void* p,Vector3 v,Vector3 a,float d){ return static_cast<Transform*>(p)->RotateAround(v,a,d); },
    [](void* p,Vector3 v){ return static_cast<Transform*>(p)->TransformPoint(v); },
    [](void* p,Vector3 v,Vector3& out){ return static_cast<Transform*>(p)->TryInverseTransformPoint(v,out); }
};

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
        bool awake=false,active=false,started=false;
    };
    fs::path directory;
    std::map<fs::path, Module> modules;
    std::vector<scripting::GameObject> objects;
    std::map<int,scripting::Image> images;
    std::map<int,scripting::Text> texts;
    std::map<int,scripting::Animation> animations;
    scripting::Frame frame;
    std::unordered_map<int,scripting::GameObject*> byId;
    std::vector<TransformKey> before;
    std::vector<unsigned char> activeBefore;
    scripting::Context context{};
    std::vector<Instance> instances;

    ~State()
    {
        // Destruct scripts while their DLL, bindings and world are all still alive.
        for (auto& instance : instances)
        {
            if (instance.active)
                try { instance.script->OnDisable(); }
                catch (...) { std::fprintf(stderr,"%s OnDisable failed\n",instance.name.c_str()); }
            if (instance.awake)
                try { instance.script->OnDestroy(); }
                catch (...) { std::fprintf(stderr,"%s OnDestroy failed\n",instance.name.c_str()); }
        }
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

    template<class Fn> void Each(const char* phase,Fn fn)
    {
        for (auto& item : instances)
        {
            try { fn(item,*item.script); }
            catch (const std::exception& e)
            {
                throw std::runtime_error(item.name+" "+phase+"(): "+e.what());
            }
            catch (...) { throw std::runtime_error(item.name+" "+phase+"() failed"); }
        }
    }

    void Invoke(Phase phase)
    {
        Each("Awake",[&](Instance& item,Script& script) {
            script.deltaTime=frame.dt;
            if (item.awake || !script.gameObject.ActiveInHierarchy()) return;
            item.awake=true;
            script.Awake();
        });
        Each("Enable/Disable",[](Instance& item,Script& script) {
            bool active=item.awake && script.enabled && script.gameObject.ActiveInHierarchy();
            if (active==item.active) return;
            item.active=active;
            if (active) script.OnEnable(); else script.OnDisable();
        });
        Each("Start",[](Instance& item,Script& script) {
            if (item.started || !item.active || !script.enabled || !script.gameObject.ActiveInHierarchy()) return;
            item.started=true;
            script.Start();
        });
        if (phase==Phase::Begin) return;
        Each(phase==Phase::Update ? "Update" : phase==Phase::Fixed ? "FixedUpdate" : "LateUpdate",
            [&](Instance& item,Script& script) {
            if (!item.started || !item.active || !script.enabled || !script.gameObject.ActiveInHierarchy()) return;
            if (phase==Phase::Update)
            {
                script.AdvanceTimers(frame.dt);
                if (script.enabled && script.gameObject.ActiveInHierarchy()) script.Update(frame.dt);
            }
            else if (phase==Phase::Fixed) script.FixedUpdate(frame.dt);
            else script.LateUpdate(frame.dt);
        });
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
        auto abi=reinterpret_cast<std::uint64_t(*)()>(GetProcAddress(module.handle,"ScriptAbi"));
        if (!abi || abi()!=scripting::Abi)
            throw std::runtime_error(file.u8string()+" uses a different Script SDK. Rebuild and restart the editor.");
    }
    // Gameplay keeps the object list fixed for the duration of Play.
    s.objects.reserve(world.GetObjects().size());
    auto& byId=s.byId;
    for (auto& object : world.GetObjects())
    {
        s.objects.push_back({object->id, object->name.c_str(), {object->position,object->rotation,object->scale}});
        auto& view=s.objects.back();
        view.active=&object->activeSelf;
        view.tag=&object->tag;
        view.transform.assigned=object->transform;
        view.transform.target=object->GetTransform();
        view.transform.ops=&transformOps;
        byId.emplace(object->id,&view);
        if (object->animator)
            view.animator=&s.animations.emplace(object->id,scripting::Animation{&s.context,object->id}).first->second;
        if (object->ui)
        {
            auto& ui = *object->ui;
            if (object->kind == ObjectKind::Image)
                view.image=&s.images.emplace(object->id,scripting::Image{ui.visible,ui.color}).first->second;
            if (object->kind == ObjectKind::Text)
                view.text=&s.texts.emplace(object->id,scripting::Text{ui.text,ui.fontSize,ui.visible,ui.color}).first->second;
        }
    }
    for (auto it=world.GetObjects().rbegin();it!=world.GetObjects().rend();++it)
        if (auto* parent=(*it)->parent)
        {
            auto* child=byId.at((*it)->id);
            child->parent=byId.at(parent->id);
            child->nextSibling=child->parent->firstChild;
            child->parent->firstChild=child;
        }
    s.before.resize(s.objects.size());
    s.activeBefore.resize(s.objects.size());
    s.context = {&s.frame,&s,[](void* runtime,const char* name,bool tag)->scripting::GameObject* {
        auto& state=*static_cast<State*>(runtime);
        auto& source=*static_cast<Scene*>(state.context.scene);
        auto* object=tag ? source.FindWithTag(name) : source.Find(name);
        return object ? state.byId.at(object->id) : nullptr;
    }, &world, [](void* scene,int id,const char* name,scripting::Parameter type,float value) {
        if (!name || !std::isfinite(value)) return false;
        auto* node = static_cast<Scene*>(scene)->Find(id);
        while (node && !node->animator) node = node->parent;
        if (!node || !node->Enabled(ComponentKind::Animator)) return false;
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
                    slot.animation = byId.at(id)->animator;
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
    s.Invoke(Phase::Begin);
}

scripting::Frame& ScriptRuntime::Frame() { return state->frame; }

bool ScriptRuntime::Run(Phase phase)
{
    auto& s=*state;
    for (size_t i=0;i<s.objects.size();++i)
    {
        const auto& t=s.objects[i].transform;
        s.before[i]={t.position,t.rotation,t.scale};
        s.activeBefore[i]=*s.objects[i].active;
    }
    s.Invoke(phase);
    for (size_t i=0;i<s.objects.size();++i)
    {
        const auto& t=s.objects[i].transform;
        const auto& old=s.before[i];
        if (t.position!=old.position || t.rotation!=old.rotation || t.scale!=old.scale ||
            *s.objects[i].active!=s.activeBefore[i]) return true;
    }
    return false;
}

bool ScriptRuntime::Update(float dt,const std::function<bool(int)>& held)
{
    scripting::Devices input;
    for (int key=32;key<=348;++key) input.keys[key]=held(key);
    Frame().Advance(dt,input);
    return Run(Phase::Update);
}
