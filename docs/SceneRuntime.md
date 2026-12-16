# Stage 2 native components and scenes

## Integration

Include `engine/ComponentRegistry.h` and `engine/SceneManager.h` in a native target. The editor and tests already compile SceneRuntime.cpp and SceneManager.cpp. See [the core guide](NativeCore.md) for build commands. [CoreTests.cpp](../tests/CoreTests.cpp) contains runnable examples and [GameplayTests.cpp](../tests/GameplayTests.cpp) checks the physics integration.

The following code runs one native frame, saves an in-memory checkpoint and switches levels. Compile it with the same engine sources used by CoreTests.

```cpp
#include "engine/ComponentRegistry.h"
#include "engine/SceneManager.h"

struct Mover : Component
{
    float speed = 3;
    void Update(float seconds) override
    {
        if (auto* pose = GetTransform())
            pose->Translate({speed * seconds, 0, 0});
    }
};

int main()
{
    ComponentRegistry registry;
    registry.Register<Mover>("Mover");
    SceneManager levels;
    Scene* town = levels.CreateScene("Town");
    auto* player = town->CreateGameObject("Player");
    player->SetTag("Hero");
    registry.Attach(*player, "Mover");
    levels.CreateScene("Forest");

    levels.LoadScene("Town");
    auto& live = levels.ActiveScene();
    auto* hero = live.FindWithTag("Hero");
    levels.SetPersistent(*hero);
    levels.Tick(1.0f / 60);
    levels.SaveScene("Town checkpoint");
    levels.LoadScene("Forest");
    return live.Find("Player") == hero ? 0 : 1;
}
```

**ComponentRegistry** holds name-to-factory mappings scoped to a project. Register a default-constructible, copyable Component subclass once. Duplicate types or names return false. Attach returns null for unknown names. Unregister leaves existing instances alive. Direct AddComponent with constructor arguments remains available. This registry is for compiled engine modules. [Project Window scripts](Scripting.md) use the DLL SDK, which accepts both Script and Component as a base class.

## Callback order

**Scene** owns each object's component lifetime. BeginPlay invokes Awake once on objects active in the hierarchy, followed by OnEnable and Start for enabled components. An inactive object waits until activation. Each phase synchronizes changes made since the previous phase. Reactivation invokes OnEnable again without repeating Start. Stop, removal and destruction disable active components and invoke OnDestroy for every component that reached Awake. Exceptions in teardown callbacks are logged so cleanup can continue.

**Gameplay** starts the native scene when the game opens and stops it when the game closes. While focused and unpaused, it runs Update once per frame, FixedUpdate per 60 Hz physics step and LateUpdate after the simulation. Fixed updates continue without dynamic bodies. The accumulator accepts up to 0.1 seconds per frame. The editor scene is isolated from the gameplay copy.

**SceneManager** drives a standalone native scene through Tick. It does not run Bullet, the renderer or DLL scripts. Use one frame driver per scene. CreateScene returns an editable template. LoadScene copies a template into the live scene, remaps internal references and replaces the previous level. UnloadScene removes the active level and leaves persistent objects running. SaveScene captures the nonpersistent objects in memory under a name. Snapshots expire with the manager. Disk files, prefabs and editor scene-switching controls are future work.

Mark a live root as persistent to carry it and all descendants across switches. A persistent object retains its ID, instance and lifecycle state. Mark the root after loading and before saving a checkpoint. Links to removed objects are cleared for built-in references. Do not include duplicate persistent players in other templates. User components define their own copy semantics for arbitrary fields.

## Searching and safe changes

- Find by numeric ID uses the scene ID table. Find by name, FindWithTag, FindGameObjectsWithTag, Children and FindObjectsOfType for native components use lazy indexes. Queries include inactive objects and disabled components. Single results use scene order. Built-in FindObjectsOfType queries scan the scene on request. Cache frequent results with ObjectHandle.
- GetComponentInParent includes the current object and walks to the root. GetComponentInChildren checks the current object then searches breadth first. Use SetName, SetTag and Scene::SetParent for indexed changes. Direct writes to legacy fields bypass invalidation.
- Structural changes during a callback require Defer. Capture an ObjectHandle by value and check it before use. Queued work runs after the phase. Teardown at the end of play discards pending work.

```cpp
void RemoveMover(Component& sender)
{
    auto handle = sender.GetGameObject()->Handle();
    sender.GetScene()->Defer([handle](Scene&) {
        if (auto* object = handle.Get()) object->RemoveComponent<Mover>();
    });
}
```

Standalone scenes support creation, instantiation and destruction between phases. During Gameplay, Bullet and script bindings borrow addresses. Changes to the object list, hierarchy, names and built-in storage are blocked through the native structural APIs while those bindings are live. Native components can still be added or removed between callbacks. Use SceneManager for standalone level changes and stop Gameplay before replacing its scene.
