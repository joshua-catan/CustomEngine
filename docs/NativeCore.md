# Native core and scene runtime

The native API extends the existing editor scene. Include `engine/Scene.h` in code compiled into the engine or a native test target. The sample in [CoreTests.cpp](../tests/CoreTests.cpp) runs without a window. Project Window scripts still use the separate `sdk/Script.h` API.

## Example

```cpp
#include "engine/Scene.h"

struct Drift : Component
{
    float speed = 2.0f;
    void Update(float dt) override
    {
        if (auto* t = GetTransform()) t->Translate({speed * dt, 0, 0});
    }
};

void Example()
{
    Scene scene;
    auto* root = scene.CreateGameObject("Player");
    root->SetTag("Player");
    root->SetLayer(1);
    root->SetPosition(Vector3(3, 0, 0));
    auto* hand = scene.CreateGameObject("Hand");
    scene.SetParent(*hand, root, false);
    hand->GetTransform()->SetLocalPosition({0, 1, 0});

    auto* drift = root->AddComponent<Drift>();
    drift->speed = 3;
    scene.BeginPlay();
    scene.Update(1.0f / 60);
    scene.FixedUpdate(1.0f / 60);
    scene.LateUpdate(1.0f / 60);
    auto* twin = scene.Instantiate(*root);
    auto handle = twin->Handle();
    twin->ReplaceComponent<Drift>()->speed = 4;
    twin->RemoveComponent<Drift>();
    scene.Destroy(handle);
    scene.EndPlay();
}
```

The example manually ticks the native scene. The editor Game window drives these phases automatically through Gameplay. See [Stage 2](SceneRuntime.md) for registration and scene management. Use constructors for values and RAII for resource cleanup. The owner becomes available after construction. Avoid depending on the owner in a destructor.

## Ownership and components

- **Scene** owns its objects through unique pointers. IDs are unique within a scene. Use the scene instance to create or destroy objects before starting simulation. Structural edits during a live physics or script update are unsupported. The existing gameplay runtime caches object addresses. Standalone native scenes support structural changes between phases.
- **GameObject** combines engine data, one transform view and a compact native component store. **ObjectData** carries the values used by existing rendering, gameplay and editor code. Use setters and Scene::SetParent for changes. The legacy data fields remain public for compatibility. Layers accept 0 through 31 and currently hold metadata only.
- **ObjectHandle** provides a weak reference. Check `if (auto* object = handle.Get())` each time. Deletion, scene teardown and undo/redo scene replacement invalidate old handles. Pointer results are borrowed. Component pointers expire on removal, replacement or owner destruction. Use these APIs on the owning thread.
- **Component** defines virtual lifecycle hooks and owner access. **ComponentStore** owns one copy-constructible component per concrete type. GetComponent and TryGetComponent check that object's entries only. AddComponent returns the existing instance for duplicates. ReplaceComponent constructs a replacement before releasing the original. Use explicit copy constructors for custom resources. Object references inside arbitrary user fields retain normal C++ copy semantics.
- **ComponentKind** is the new name for the former built-in Component enum. Engine integrations using `Component::Animator` now use `ComponentKind::Animator`. Existing Project Window scripts keep their original API.
- Typed access to Transform, RigidBody, Animator, Material, LightSettings, MeshRenderer, LookController and RaycastSettings uses existing storage. Use `scene.RemoveComponent(*object, ComponentKind::Animator)` or the Transform equivalent for reference cleanup. Other specialized built-ins retain their existing creation paths.
- **Scene::Instantiate** clones a subtree with new IDs and retains its external parent. **CloneObjects** copies an explicit selection. Both rebind component owners and remap internal engine and script references. Scene::Clone preserves IDs in a separate scene. Destroy follows editor deletion behavior and reparents surviving children. Custom component values copy into scene snapshots. Detecting arbitrary edits to those fields for undo requires future metadata support.

## Transform conventions

The Transform view reads and writes the same local position, Euler rotation in degrees and scale as the Inspector. Translate and Rotate add local deltas. SetPosition and SetRotation use world coordinates. SetScale sets local scale. GetWorldScale reports positive transformed axis lengths under nonuniform parent scaling. A single TRS cannot represent arbitrary shear. LookAt and RotateAround use world coordinates. Forward is negative Z, right is positive X and up is positive Y.

SetParent preserves world pose by default. Pass false to keep local values. SetPosition and TryInverseTransformPoint return false for a singular transform without overwriting the destination. InverseTransformPoint throws std::domain_error in that case. Check LookAt and RotateAround for invalid directions.

## Build and verify

Use the Windows toolchain and dependencies in the [README](../README.md). From the repository root run

```sh
cmake -S . -B build/release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/release --parallel 3 --target MyEngine CoreTests GameplayTests
ctest --test-dir build/release --output-on-failure
```

For the core alone with C++17 and GLM on the include path, compile directly with

```sh
c++ -std=c++17 -Isrc tests/CoreTests.cpp src/engine/Scene.cpp src/engine/SceneRuntime.cpp src/engine/SceneManager.cpp src/engine/ObjectTransform.cpp -o CoreTests.exe
./CoreTests.exe
```

The core case exercises hierarchy math, failed inversion, ownership, activation, component replacement, cloning with reference remapping, copy failure and handle expiration. GameplayTests covers the existing editor history, script compilation, animation and physics behavior.
