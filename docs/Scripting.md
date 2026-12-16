# Stage 3 scripting

Create a C++ script in the Project Window, replace its contents with this example and drag it onto a GameObject. Select Play to compile. Use a plain object without a dynamic body or a competing animation for this example.

```cpp
#include <Script.h>

class Walker : public Component
{
public:
    using Component::Component;
    Animation playerAnim;

    void Start() override
    {
        Input::BindAxis("Move", KeyCode::S, KeyCode::W);
        Input::BindAction("Slow", KeyCode::LeftShift);
    }

    void Update(float dt) override
    {
        float move = Input::GetAxis("Move");
        if (auto* pose = GetTransform())
            pose->Translate({0, 0, -move * 3 * dt});
        if (playerAnim) playerAnim("Walk", move != 0);
        Time::SetTimeScale(Input::GetButton("Slow") ? 0.5f : 1.0f);
    }
};

SCRIPT(Walker)
```

W and S move along the parent Z axis. Hold left Shift for slow motion. To animate a child, give it an Animator with a Walk Bool and assign it to the playerAnim slot. The movement also works with an empty slot.

## Script model

- Inside the SDK, Component is an alias for Script. Existing `class ... : public Script`, `using Script::Script;`, `Update()`, `GetKey('W')` and Inspector fields still work. Use a single exported SCRIPT macro and one public declaration per Inspector field. The editor can supply inherited constructors for simple Component declarations.
- Project scripts compile as native DLLs. Only play trusted source files. Keep sdk headers and the editor build in sync. A version and layout check rejects mismatched script factories before instantiation. Loading a native DLL can itself execute code.
- Enabled attachments on active objects at launch receive Awake, OnEnable and Start in order. Each focused, unpaused frame runs Update, zero or more 60 Hz FixedUpdates, then LateUpdate. Each update function can take a float delta or no arguments. Override one form per phase. Set `enabled` or `gameObject.SetActive(false)` to change activation. OnDisable and OnEnable follow changes at phase boundaries. Stopping play disables active instances and calls OnDestroy before the script modules unload. Attachments excluded at launch require a restart.
- Use GetGameObject, GetTransform, Find, FindWithTag and GetComponent. GetComponentInChildren and GetComponentInParent include the owner. SDK lookup supports Transform, Image, Text and Animation. Local Transform values and Translate/Rotate use the editor data. GetPosition, SetPosition, GetRotation, SetRotation, GetWorldScale, LookAt, Forward, Right, Up, RotateAround, TransformPoint and TryInverseTransformPoint use native hierarchy math. Object and component pointers are valid only for the current play session.
- Use the native registry for compiled engine components. Script DLLs do not expose arbitrary native types, physics storage or live structural edits. Tags currently come from native scene setup. Disk persistence and custom Inspector metadata remain separate work.

## Input and time

The Game window collects one snapshot per frame. Native gameplay and all active script modules read it. Bindings and time scale are shared within that play session. Later bindings of the same name replace earlier ones.

| API | Behavior |
| --- | --- |
| Input::GetKey, GetKeyDown, GetKeyUp | Held, pressed and released. Accept KeyCode or GLFW keyboard codes. |
| GetMousePosition, GetMouseDelta, GetScroll | Window coordinates and frame motion. SetMouseSensitivity scales the reported delta. |
| GetMouseButton, GetMouseButtonDown, GetMouseButtonUp | Left is 0, right is 1, middle is 2. |
| GamepadConnected, GetGamepadButton, GetGamepadButtonDown, GetGamepadButtonUp, GetGamepadAxis | First available GLFW standard gamepad using PadButton and PadAxis. |
| GetTouchCount, GetTouch | Windows touch contacts in client coordinates. Each Touch holds an ID, position and phase. Up to 16 simultaneous contacts. |
| BindAction, GetButton, GetButtonDown, GetButtonUp | For example, `Input::BindAction("Jump", KeyCode::Space, 0, int(PadButton::A))` accepts keyboard, mouse or gamepad. |
| BindAxis, GetAxis | Negative and positive keyboard keys and optional analog fallback. Horizontal defaults to A/D with left stick X. Vertical defaults to S/W. |
| Time::GetDeltaTime, GetFixedDeltaTime, GetTime | Scaled delta, 1/60 second fixed step and accumulated scaled time. |
| Time::GetUnscaledDeltaTime, GetTimeScale, SetTimeScale | Use finite scales from 0 through 100. Changes apply on the next frame. |

A scale of zero freezes simulation time. Update and LateUpdate continue so they can read input to resume. The editor Pause control suspends callbacks entirely. Fixed updates use the physics accumulator, capped at 0.1 seconds per rendered frame. Read input edges in Update because all fixed steps in a frame share one snapshot.

## Timers and resumable callbacks

Use these calls inside a script method such as Start. The example uses C++17 lambdas so callbacks are checked at compile time.

```cpp
Invoke([this] { transform.position.y += 1; }, 0.5f);
auto spin = InvokeRepeating([this] { transform.Rotate({0, 5, 0}); }, 1, 0.25f);
StartCoroutine([this, spin, step = 0]() mutable {
    if (step++ == 0) return WaitForSeconds(3);
    if (step == 2) return WaitForFrames(2);
    CancelInvoke(spin);
    return Finished();
});
```

Tasks advance before Update on enabled instances. Delays use scaled time and frame waits count enabled updates. A callback runs at most once per rendered frame. New tasks scheduled by a task begin on a later update. CancelInvoke and StopCoroutine take the returned task ID. CancelAll cancels every task on that script. Unloading the script releases the remaining callbacks.

## Verification

Run the CoreTests and GameplayTests commands in [NativeCore.md](NativeCore.md). GameplayTests compiles actual script DLLs for both syntax styles and injects device samples. This tests the API and scheduling independently of physical controller and touchscreen availability.
