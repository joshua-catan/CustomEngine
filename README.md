# mestEngine

**mestEngine** is a Windows 3D editor by **mestStudios**, built with C++17, OpenGL and Dear ImGui. Assemble a scene from primitives or imported models, apply textures, add lights and physics, and play through it in a separate Game window.

> **Early development.** Files and folders in `Assets/` persist on disk. Scene saving is unavailable, so closing the editor discards scene objects, component settings and material assignments.

See the [native core guide](docs/NativeCore.md) for C++ ownership and transforms, and the [Stage 2 scene runtime guide](docs/SceneRuntime.md) for lifecycle callbacks, registration, searches and in-memory scenes.

[Stage 3 scripting](docs/Scripting.md) covers Project Window components, input bindings, time scaling, timers and lifecycle callbacks.

## Build and run on Windows

Use a graphics driver with OpenGL 3.0 support and CMake 3.20 or newer. The editor uses Windows Imaging Component for image decoding. Dear ImGui is bundled in `src/external/imgui/`.

Open the **MSYS2 UCRT64** terminal. Install the compiler, build tools, graphics libraries, Assimp model importer and Bullet physics libraries together.

```bash
pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,glfw,glew,glm,assimp,bullet}
```

From the repository root, configure a Release build, compile both targets and run the tests. Launch the editor from the same terminal so Windows can find the UCRT64 runtime DLLs.

```bash
cmake -S . -B build/release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/release --parallel 2 --target MyEngine GameplayTests
./build/release/GameplayTests.exe
./build/release/MyEngine.exe
```

- **PowerShell** users can add the toolchain to the current session with `$env:Path = "C:\msys64\ucrt64\bin;$env:Path"` after installing the packages. Adjust the path if MSYS2 is installed elsewhere.
- **Bullet** can also be supplied separately. Append `-DBULLET_ROOT=C:/path/to/ucrt64` to the configure command, pointing to the directory containing `include/bullet` and `lib`.
- **Blender** is optional for opening modern `.blend` files. The editor creates `Assets/` automatically. Git ignores this directory so local imports stay out of engine commits.

## Try a textured scene

1. Right-click the **Hierarchy** to add a Cube, or select an existing one. Add a Plane beneath it and increase the plane's X and Z scale.
2. Drag a PNG or JPEG from File Explorer into the **Project Window**.
3. Drag its thumbnail onto the cube in the Scene or onto the cube's Hierarchy row. The Inspector shows the new **Material**. Adjust **Metallic** and **Smoothness**.
4. Add a **Directional** light under **Lights** and rotate it toward the plane. Toggle **Cast shadows** on the cube to check the result.
5. Frame the scene and add a **Camera**. Click **Game** to open the preview. Close the Game window to return to editing.

For a walkable scene, follow the [first-person setup](#inspector-components-and-first-person-controls).

## Editor controls

| Action | Input |
| --- | --- |
| Pan, move, rotate, scale | Q, W, E, R |
| Snap selection to nearby bounds | B |
| Select a range or toggle one object | Shift-click or Ctrl-click |
| Rename, duplicate, group | F2, Ctrl+D, Ctrl+G |
| Delete selected objects | X or Delete |
| Look around and fly in Scene | Hold right mouse, move with WASD and use Q/E for down/up |
| Resize Project Window thumbnails | Ctrl + mouse wheel |
| Release the mouse in Game | Escape |

### Scene tools

- Right-click an object in the Hierarchy and choose a type to create a child. Right-click blank space or use **+ Add** to create a root object, even when a row is selected. New objects are selected automatically. Click an object in the Scene or Hierarchy to select it again.
- Press **B** with the pointer in the Scene to move the selection freely across the view. If the pointer is over the Hierarchy, press **B** and then drag in the Scene. A green marker shows when the selection snaps to a nearby object. Move away to release the snap. Click, release a drag, or press Enter to place. Escape or right-click cancels.
- Snap move uses world-aligned bounds for the entire selection, including descendants. Rotated or curved shapes can have gaps between their visible surfaces even when their bounds touch.
- The top-left Scene toolbar contains Hand, Move, Rotate, and Scale. Choose **Hand (Q)** and drag with the left mouse button to pan the camera while keeping the selection fixed.
- Press **W** for Move and drag an arrow. Press **E** for Rotate and drag a ring. Both tools use world axes.
- Press **R** for Scale and drag an axis square along the object's local axis. Drag the center square diagonally to scale all three axes together.
- Enter exact values in the Inspector. Rotation values are in degrees.
- Hold the right mouse button in the Scene to look around. While holding it, use **WASD** to fly and **Q** or **E** to move down or up.

### Inspector components and first-person controls

The checkbox beside the object name enables or disables the selection. Disabling a parent also hides its descendants and suspends their components. Each child keeps its own checkbox setting. Disabled objects remain selectable in the Hierarchy. Restart Play to apply changes to a running game.

Drag a Hierarchy row into a reference slot to assign an object. Click **x** beside an assigned slot to clear it. Slots accept only compatible objects.

Right-click the Inspector with a 3D object selected. Components are added to the active object. Scroll to see additional sections. Click a section header to expand or collapse it. The three-dot menu lets you disable, enable, or delete that component. Disabling keeps its settings. An inactive or missing Transform uses the parent pivot with no local rotation and unit scale. Right-click to restore a deleted Transform. Player movement needs an enabled Transform and Rigid Body.

The Scene shows enabled colliders on selected objects in green. Use the capsule icon at the top right of Scene view to show all colliders. These outlines stay out of Game view.

1. Move any existing objects away from the spawn point. Add a Plane at Y = 0 and increase its X and Z scale. Right-click its Inspector and choose **Box Collider** or **Mesh Collider**. The Scene grid has no physics.
2. Add a Capsule at Y = 1.1 with unit scale. Choose **Player Controller**. This sets a capsule collider and adds a 75 kg rigid body if needed. Adjust **Height**, **Radius**, **Walk speed**, and **Mass (kg)**. Height includes both rounded ends. These dimensions control collision and leave the visual mesh unchanged.
3. Right-click the player in the Hierarchy and choose **Camera**. Set the camera's local position to (0, 0.7, 0) and local rotation to (0, 0, 0). Choose **Make active** if needed. The Camera component also works on an existing object and includes FOV and view distance.
4. Add **Look Controller** once, to the camera or player. Check **View** and **Player body** in the Look Controller section. Drag Hierarchy objects into those fields. A child pivot can be used as the view if the camera is beneath it. Vertical mouse input tilts the view. Horizontal mouse input turns only the player body, changing the walking direction. A child camera inherits the turn without changing its local Y rotation.
5. Click Play. Move with W, S, A and D. To rebind, click a movement key in the Inspector and press its replacement. Escape cancels rebinding. In Game, Escape releases the mouse for UI interaction. Click empty game space to capture it again. Pause stops physics and input. Restart play to apply editor changes.

A collider alone is stationary. Add **Rigid Body** for gravity and collision response. Box colliders fit the mesh bounds and inherited scale. Mesh colliders use the actual triangles, including openings. They work on primitives and imported models. Prefer boxes for large moving objects on slower computers. Each object has one collision shape. Switching a player to Box or Mesh replaces its capsule. Choose Capsule again to edit height and radius.

### C++ behaviour scripts

**Only press Play with scripts you trust.** Scripts run as native code inside the editor process. They have the same permissions as the editor and can crash it. Importing or attaching a script does not execute it.

1. Right-click in the **Project Window** and choose **New C++ Script**. Name the file and drag it onto a Hierarchy row, a mesh in the Scene, or the selected object's name in the Inspector. Alternatively, right-click the **Inspector** and choose **New C++ Script** to create and attach a file in the current Project folder.
2. Double-click the file or click **Edit script**. Each file defines one behaviour. You can rename the file independently of the class. If you rename the class, update `SCRIPT` too.
3. Save your code and press **Play**. Stop and play again after edits. The three-dot menu disables or removes an attachment. Removing it keeps the file. The script files survive editor restarts, but scene attachments currently last only for the editing session.

Declare public reference fields in the script. After saving, assign objects from the Hierarchy to the new Inspector slots. The editor discovers fields without executing your script. Each attachment keeps its own assignments by field name and type.

```cpp
#include <Script.h>

class Spinner : public Script
{
public:
    using Script::Script;
    GameObject cube;
    Transform position;
    Image picture;
    Text label;

    void Start() override
    {
        if (cube && position)
            cube.transform.position = position.position;
        if (picture) picture.visible = true;
        if (label) label.text = "Ready";
    }

    void Update() override
    {
        if (cube) cube.transform.rotation.y += 90.0f * deltaTime;
    }
};

SCRIPT(Spinner)
```

| Field | Accepted Hierarchy object | Available values |
| --- | --- | --- |
| `GameObject` | Any object | `id`, `name`, `transform` |
| `Transform` | Object with a Transform | Local `position`, `rotation`, `scale` |
| `Image` | Image widget | `visible`, RGBA `color[0..3]` |
| `Text` | Text widget | `text`, `fontSize`, `visible`, RGBA `color[0..3]` |
| `Animation` or `animation` | Object with an Animator | `playerAnim("Walk", true)` sets a Bool parameter |

Use one declaration per statement directly inside the script class. Standard C++ uses `public:` above the fields. The editor also accepts `public GameObject cube;` as shorthand when building a temporary copy. External C++ tools may flag that shorthand. Check a field with `if (cube)` before use. Pointer declarations such as `Transform* hand = nullptr;` also work. Other types, arrays, macros and fields in included files are outside the Inspector's supported declarations.

- Each attachment gets its own instance. All enabled scripts run `Start()` once before physics initializes. `Update()` runs before gameplay while the Game window is focused and unpaused. `deltaTime` is in seconds. `GetKey` takes GLFW key codes, including uppercase letters.
- `gameObject` is the owner. `transform` refers to its local position, rotation in degrees and scale. Copying local positions lines objects up when they share the same parent. Canvas widgets use separate layout settings.
- Use `GameObject* player = Find("Player");` to find the first matching name.
- The editor builds each distinct enabled script once per Play session in the background with the configured MSYS2 UCRT64 C++17 compiler. Keep the compiler and the entire `sdk` directory at their configured paths. Rebuild the engine after changing SDK headers. Add the repository's `sdk` directory to your code editor's include path for completion. Build errors appear in the editor.

### Cameras and lights

- Use **+ Add** or right-click in the Hierarchy. **Camera** starts at the current Scene view. **Game** opens a separate, resizable window using the active camera. With no camera, it uses the editor view at launch.
- **Pause** suspends game interaction. Press it again or click **Game** to resume. **Scene** or the game window's close button ends play and returns focus to the editor. Play uses a copy of the scene. Restart play to pick up edits.
- Select a camera to change its vertical field of view, match the editor view, or make it active.
- Choose **Lights** to add a Point, Directional, Spot, or Area light. The Inspector controls color, intensity, range, spot cone, and rectangular area size as applicable. Rotate a light to aim its local negative Z axis.
- Up to eight lights render at once in scene creation order. The renderer uses diffuse shading and approximates rectangular emitters using the nearest point on the light. Each light has a **Shadows** checkbox. To see a cast shadow, place a mesh such as a Plane beneath a Cube and add a Directional light. The editor grid itself cannot receive shadows.
- Point and area lights render six shadow views each. Area shadows use the emitter center. Spot and directional lights use one view each and cost less to update. Shadow maps are reused when only the viewing camera moves.

### Pick up and drop objects

1. Create an empty child of the player camera named **Right Hand**. Try local position (0.35, -0.25, -1). Move and rotate it to customize the grip.
2. Right-click the item's Inspector and add **Pickable Object**. This adds a missing **Rigid Body** and **Box Collider** to ordinary items and keeps existing physics settings. Make sure the floor has a collider. Leave **Pickup target** on **This object**, or drag a different item into the slot to assign pickup behavior to it.
3. Drag **Right Hand** into **Hand transform**. For a shared grip, assign it to **Player Controller > Hold Object** and leave **Hand transform** on **Player default**. Keep the hand outside the item's hierarchy. **Hold offset** adjusts position along the hand's local axes.
4. Aim at the item and press **E** to pick it up. By default it appears immediately. Enable **Manual equip** to start hidden and press **1** to show or hide it. Physics pauses while the item follows the hand, even when hidden. Press **G** to drop it visibly and resume physics.
5. Click **Pick up**, **Drop**, or **Show / hide** on the item to rebind a key. Escape cancels. One item can be held at a time per player.

### Raycast

Add **Raycast** to the player or active camera. Set **Distance** and optionally drag a transform into **Origin** to aim along its local negative Z axis. A player Raycast takes priority over the camera's. Without either component, players use the camera and **Player Controller > Reach**. A camera with Raycast can also pick up items without a Player Controller when the item has an assigned hand.

The nearest collider blocks the ray. **Include meshes** also checks visible geometry without colliders. Turn this off for cheaper collider-only checks. For other C++ gameplay logic, call `gameplay.Raycast(source)` on an object with an enabled Raycast component. The optional hit reports the object, world point, distance, and pickup target if present. Pickup queries run on key presses.

### Canvas UI

- Switch to **UI Editor** in the viewport toolbar to work on a grid without 3D objects. Click **+ UI** or right-click the grid to add widgets. Drag to move them, scroll to zoom, middle-drag to pan, and click **Fit** to reset the view. **Scene** returns to 3D.

- **UI** contains Canvas, Panel, Text, Image, and Button. Right-click a Canvas or Panel to add a widget inside it. Widgets always need a Canvas. Creating a widget from a non-UI row adds a Canvas underneath that row if needed. From blank space, widgets use the first Canvas or create one.
- Positions are relative to the parent's center. Positive X moves right and positive Y moves down. Drag widgets in Scene view or edit their size, offsets, visibility and color in the Inspector. Canvas reference size controls scaling.
- Drag a PNG, JPEG, BMP, GIF or TIFF from the Project Window to the UI Editor, empty Scene space or a Canvas row to create an Image. Drop onto an existing Image row or its Inspector slot to replace its source. The Windows decoder uses the first frame and scales images to at most 2048 pixels on the longest side.
- Select a Button, edit its label, and drag another UI object into **Click toggles**. Click it in Game view to show or hide the target. Returning to Scene resets preview changes.

### Project Window

- Image tiles show the file contents. Models use Windows thumbnails when available. For models up to 32 MiB without Windows thumbnails, the editor tries a shaded mesh preview. Browsing never launches Blender, so BLEND previews depend on Windows. Other assets use Explorer thumbnails or file icons.
- Only visible tiles request background previews. The cache holds up to 192 previews at 96 pixels each. Hold **Ctrl** and scroll over the grid to zoom. Hover over a small image or model thumbnail for a larger view. Use **Refresh** after changing files outside the editor.
- Right-click and choose **New Folder**. The folder appears immediately with its name selected. Type a name and press Enter, or click away to keep the default. Existing names get a number, such as **New Folder 2**.
- Choose **Import Files...** from the right-click menu on Windows or drag files from Explorer. The editor copies them into the open folder under `Assets`. Name conflicts receive numbered copies.
- Click a file to select it. **Ctrl-click** toggles files and folders. **Shift-click** selects a range in grid order. **Ctrl+Shift-click** adds a range. Use **Ctrl+A** to select everything in the focused grid, or press **Escape** or click empty space to clear.
- **Ctrl+C** copies the selection. **Ctrl+X** cuts it. Open the destination folder and press **Ctrl+V** to paste. This clipboard is local to the Project Window. Escape cancels a pending cut.
- **Ctrl+D** duplicates files and folders, including their contents. Copies receive numbered names where needed. **F2** renames one item.
- Drag a selection onto a folder or breadcrumb to move it. Hold **Ctrl** when dropping to copy instead. Moves skip conflicting names. Single-file drop targets such as material slots still take one file at a time.
- **Delete** or **X** moves selected assets to project trash. Press **Ctrl+Z** in the Project Window to restore the latest deletion from this session. After restarting, files remain recoverable in Explorer under `Assets/.mest-trash/`, grouped by deletion and original folder. Trash continues to occupy disk space until manually cleared.
- Click a folder to open it. In **Assets / MyFolder / Objects**, click **Assets** or **MyFolder** to jump back. Drag an item onto a parent folder in the path to move it there. The **...** menu lists hidden folders when space is limited. Right-click an item to rename it.
- File copying, model parsing and Blender conversion run in the background. The Project Window shows the pending count. Placed models share mesh data while in use.
- Drop a model into the Scene to place it, onto a Hierarchy row to add it as a child, or into empty Hierarchy space to add it at the root. Drop a PNG or JPEG onto a mesh to apply a texture, or onto empty space to create a Canvas image. Other files create an empty object with a file reference in the Inspector. Deleting an object leaves its asset on disk.
- The loader uses Assimp for static meshes, including OBJ, FBX, GLB, glTF, STL, PLY and DAE. Keep glTF buffer files alongside the model. For modern BLEND files, install Blender in its standard Windows Program Files location. The editor launches Blender with script auto-execution disabled and converts the model to a temporary GLB. Large files can take time to convert.
- Models are centered and fitted to two grid units with built-in shading. The importer supports static triangle geometry up to 128 MiB per model file and one million triangles. Source materials, embedded textures and animation are not imported automatically. Project files and folders persist between sessions. Scene objects last for the current session.

### Scene undo and redo

- Use **Edit > Undo** (**Ctrl+Z**) and **Edit > Redo** (**Ctrl+Y** or **Ctrl+Shift+Z**) for the last 50 scene edits. Creating, deleting, grouping, reparenting, renaming, changing components and moving widgets are included. A continuous drag counts as one step.
- A new scene edit after undo clears the redo branch. Selecting objects and playing animation previews do not create steps.
- Text fields use their own undo while editing. In the Project Window, **Ctrl+Z** restores deleted files. Scene history does not rewrite Project files, clips or controllers, and resets when the editor closes.

### Selection and parenting

Drag a selection rectangle in the Scene with Move, Rotate or Scale active, or start on empty space in the Hierarchy or Project Window. Hold **Shift** to add items or **Ctrl** to toggle them. The Hand tool still pans the Scene. You can also start a rectangle to the right of a Hierarchy name. Dragging a file or Hierarchy label still moves or assigns it.

- **Shift-click** selects a range in visible Hierarchy order. **Ctrl-click** toggles individual objects. Both modifiers also work when clicking shapes in the Scene.
- **F2** opens an inline name field in the Hierarchy. You can also click the name in the Inspector. A blue outline marks the field being edited. Press Enter to finish or Escape to cancel.
- **Ctrl+D** duplicates selected objects and their descendants, preserving their hierarchy. The selected copies are offset 1.25 units along world X.
- **X** or **Delete** deletes the selected objects. Unselected children move to the nearest surviving ancestor or the scene root.
- **Ctrl+G** creates an empty parent at the center of the selected roots and selects it. Use **+ Add** to create a standalone empty GameObject.
- Drag selected rows onto any other object to parent them. Right-click a row and choose an object type directly to create a child, or choose **Move to root** to detach the selection.
- Root objects use world coordinates. Child positions, rotations and scales are relative to their parent. **Reset** beside **Local Position** places the child at the parent's pivot. Moving, rotating or scaling the parent carries the entire subtree with it.
- Creating a child places new 3D objects at the parent's pivot. Reparenting existing objects keeps their world position. A parent with zero scale on any axis cannot accept a world-preserving reparent. Rotated objects under uneven scales can change shape when reparented because the Inspector has no shear transform.

### Animation

The bottom panel has **Project Window** and **Animation** tabs. **Animation States** appears for animated objects. Drag the grip on its top edge to resize it. The **Window** menu and Animator Inspector buttons also switch tabs.

1. Select a 3D object and click **Animation**. Click **Create Animation**, choose a folder and save a `.mestanim` file. The dialog starts in the current Project Window folder. Creating a clip or adding one through Animation States adds **Animator** automatically. You can also right-click the Inspector and add **Animator** yourself.
2. Click **Record**. Move the playhead to frame 30, then drag a Scene handle or edit the Transform in the Inspector. Finishing the edit creates or updates one key at frame 30. On an empty clip, the original pose also gets a key at frame 0. Move to another frame and repeat. Scrubbing alone never adds keys.
3. Click **Recording** to disarm automatic keying. For manual keys, use **Add Key**, **Update Key** or press **I** with the timeline focused.
4. Press **Play** to preview. Drag the ruler to scrub, or use the previous and next key icons to jump between keys. Drag a gold diamond or blue event flag to an unused frame on its track to retime it. **Stop** restores the pose from before preview or scrubbing.
5. Set **FPS** and **Loop**. Playback ends at the last key or event. Frame 9 at 25 FPS gives a 0.36 second clip. Moving or deleting the last marker adjusts that duration. To hold a pose longer, paste its key at a later frame. Edits save automatically to the clip file. The **...** menu beside the clip name offers **Create Animation**, **Save** and **Save As**. **Save As** creates another clip and attaches it to the same object. Objects using the same file share edits. Removing a state leaves the clip on disk.

Hold **Ctrl** and scroll over the timeline to zoom around the pointer. Scroll without Ctrl or middle-drag to pan. **Fit** returns to the whole clip. Click anywhere on the ruler or type a **Frame** up to 100,000, even beyond the last key. The two times show the playhead and clip duration in seconds.

Click a key or event to select it. **Shift-click** adds markers and **Ctrl-click** toggles them. Drag selected markers together, or use **Ctrl+C**, move the playhead and press **Ctrl+V**. Pasting replaces markers on matching tracks at the destination. Dragging onto an unrelated existing marker cancels the move. **Delete** or **X** removes the selection when the timeline has focus. Right-click a marker for the same editing commands.

#### Animate a child in the parent clip

1. Select the parent, create or open its clip and click **Record**.
2. Select a child in the Hierarchy. The parent clip and playhead stay open. A highlighted row shows the object you are editing. A child without keys simply follows the parent with its existing local offset.
3. Choose a frame and change the child's local Transform in the Inspector or with the Scene handles. You can also click **Add Key** without recording. The child's keys appear on its own row. It needs no additional Animator.
4. Click a row name to select the object. Scroll over the names to see more tracks. Drag, copy and delete child keys the same way as parent keys. A single copied track pastes onto the selected row. Removing every key on a child restores its original local pose.
5. Click **Stop** to restore the parent and children. Graph transitions blend keyed child transforms as well as the root. A state without that child track returns the child to its original local pose.

The clip stores child paths relative to the parent, so a duplicate hierarchy with matching names can use the same file. Keep the names and hierarchy consistent. Renamed or moved tracks can show as **Missing**. Use distinct sibling names, since duplicates are matched by sibling order. Root-only clips retain the original file format. Clips with child tracks use version 2.

Click **Add Event** at the playhead. Flags appear along the upper time ruler. Drag a flag to retime it, double-click to edit it or select it and press **Delete**. Events belong to the clip and are shared by all rows.

Keys store local position, Euler rotation in degrees and scale together. Interpolation is linear, so a rotation from 0 to 360 makes a full turn. The Animator Inspector controls the entry clip, playback speed and **Play on start** in Game. Physics controls active rigid bodies in Game. Animate a child if you need both.

#### Animator controllers and Animation States

The first clip on an object creates a matching `.mestcontroller` file beside the `.mestanim` file. An existing controller with the same name is preserved by choosing a numbered filename. Each additional clip created on the object adds a state to that controller. The Project Window shows the controller and clip filenames with their extensions.

**Animation States** appears when the selected 3D object has an enabled Animator with at least one state. To reuse a graph, add **Animator** in the Inspector and drag a `.mestcontroller` from the Project Window onto **Controller**. The graph opens with its saved states and transitions. Objects using the same controller share graph edits. Each object has its own global speed and play-on-start setting.

- Use **+ State** to add an existing animation or create another clip. Each distinct clip has a state.
- The green **Entry** arrow points to the orange default state. Drag from Entry to change it or right-click a state and choose **Set as default**.
- Drag a node to arrange the graph. Drag empty space to pan, use the mouse wheel to zoom and click **Fit** to frame all nodes. Double-click a state to edit its animation.
- Drag a node's right-hand circle onto another node to create a one-way transition. Alternatively, right-click and choose **Make transition**, then click the destination. Connect the reverse direction separately to return.
- Click an arrow to open its transition in the Inspector. Set **Blend time** in seconds. New arrows default to 0.15 seconds. Zero switches immediately. With no conditions the arrow fires at the end of the clip, including a loop boundary. **+ Add condition** lets you choose or create a parameter. All conditions on that arrow must match. The first matching outgoing transition runs each update.
- Select a state to rename it, change **State speed** or replace its **Motion** with a `.mestanim` from the Project Window. Right-click **Remove state** to detach it and remove its links. The motion file stays on disk.
- Add Bool, Int, Float or Trigger parameters in **Parameters**. Click **Preview** to run the graph and change values to test transitions. Stopping restores the original pose and parameter values.

### Control a Bool on another object's Animator

Set **Idle** as the default and add **Walk** as a second state. In **Animation States**, choose **+ Parameter**, name it `Walk`, select **Bool**, and leave it unchecked. If a Trigger already uses that name, choose a different name such as `IsWalking` in both conditions and the script.

Click the **Idle to Walk** arrow, choose **+ Add condition**, and set `Walk` to **True**. Create a separate **Walk to Idle** arrow with `Walk` set to **False**. A Bool keeps its value until changed. Test both directions by toggling the checkbox during **Preview**.

```cpp
#include <Script.h>

class Movement : public Script
{
public:
    using Script::Script;
    animation playerAnim;

    void Update() override
    {
        playerAnim("Walk", GetKey('W'));
    }
};

SCRIPT(Movement)
```

Attach this script and drag the object with the Animator from the Hierarchy onto **playerAnim (Animation)** in the Inspector. The script can be on a different object. The call returns false if the slot is empty, the Animator is disabled, or the parameter is missing or has a different type.

### Play movement states by name

1. Add clips named **Idle**, **Walk**, **Backward**, **Left** and **Right**. Set Idle as the default.
2. Choose **State triggers** then **Create for all states**. Each state gets a matching Trigger and an **Any State** transition. Existing global links are preserved. Use distinct names up to 63 bytes without conflicts with other parameter types.
3. Click the blue arrow under a state to edit its conditions and blend time. Open **...** and choose **Remove transition** to delete the link. Right-click a state and choose **Any State transition** to build a custom global link. Global links without conditions stay inactive.
4. Click **Preview** and use **Fire** beside a trigger. A matching trigger is consumed once. Triggering the active state keeps its playback position.
5. Call `SetTrigger("Walk");` when forward movement starts and `SetTrigger("Idle");` when it ends. Send one movement trigger per change of direction. Renaming a state leaves existing parameter names intact.

For directional walking with a single number, add an Int parameter named `Direction`. Connect Idle to Forward, Left and Back with **Equals** values 1, 2 and 3. Add return arrows to Idle when the value equals 0, plus direct links for switching directions. In a script on the animated object or its child, set the parameter in `Update()`.

```cpp
SetInteger("Direction", GetKey('W') ? 1 : GetKey('A') ? 2 : GetKey('S') ? 3 : 0);
```

`SetBool`, `SetFloat`, `SetInteger` and `SetTrigger` use the nearest Animator on the owner or its ancestors. They return false for missing or mismatched parameters. Controllers with Any State transitions use format 3. Other controllers use format 2. Existing version 1 files load with zero blend time until edited.

For an event-driven transition, add a Trigger named `Done` and choose it as an arrow's condition. Open the source clip, move to a frame, click **Add Event**, type `Done` and choose **Apply**. Graph preview and Game fire the matching Trigger and consume it on transition. Single-clip preview displays events without changing states.

Controller edits save automatically. Controllers reference the separate clip files, so keep both when sharing a project. Paths are relative where possible. Moves in the Project Window update loaded controllers. Scene objects and component assignments still need to be recreated after restarting.

#### Importing animation

Import files through **Project Window**. Drag a `.mestanim` onto **Animation States** to add a motion to an existing controller. For an empty Animator, use **Drop first clip**. For animated model files, select a local transform track and use **Save Track** to bake a separate editable clip at 30 FPS. The source file stays unchanged. Compatible files include animated FBX, glTF/GLB, DAE and BVH. Support depends on the tracks exposed by the installed Assimp importer. Source transforms use their original units and may need adjustment for normalized models.

The importer handles one transform track at a time, up to 128 MiB per source file and 100,000 frames per clip. Skeletal skinning, morph targets and other engines' proprietary animation controllers are unsupported.

### Materials and Scene display

Drag a PNG or JPEG from the Project Window or File Explorer onto a primitive or imported model in the Scene or Hierarchy. The editor adds a **Material** with white base color if needed. Dropping a new texture onto an existing material preserves tint, tiling, metallic and smoothness settings. Use **Ctrl+Z** to undo a drop.

To add a material manually, select the mesh, right-click the Inspector and choose **Material**. Click the **Base color** swatch to choose a color. **Metallic** tints the highlights with the base color and reduces diffuse lighting. **Smoothness** sharpens highlights. Reflections use a simple sky and ground approximation. Each object has its own material settings. A duplicate starts with a copy. Disabling or deleting the component restores the default shading.

Drag one **PNG or JPEG** (.png, .jpg, .jpeg) from the Project Window or File Explorer onto **Material > Texture**. The slot shows a thumbnail and filename. Drop another image to replace it, or click **Clear**. Base color tints the image, so choose white for a neutral tint. PNG pixels below 50% opacity are cut out of both the surface and its shadow. Partial transparency uses this cutoff. Large images are scaled to 2048 pixels on their longest side.

**Material** and Canvas **Image** both have a thumbnail slot and X/Y **Tiling** controls. Set both values to 1 for one copy, or use X = 3 and Y = 2 for three columns and two rows. Fractional repeats crop the last tile. Click **Base color** on a material or **Tint** on an Image to edit its color. Image tint also controls opacity. Replacing an image through its Inspector slot preserves the widget's size.

Imported meshes use their first UV set. Meshes without UVs use a planar projection per triangle, which can create seams. The six built-in shapes have their own texture coordinates.

Primitives and imported models start with a **Mesh Renderer**. Right-click **Mesh** to choose a primitive, drag a model from the Project Window, or drag another object from the Hierarchy to copy its mesh. This leaves the target's transform and material in place. Use **Opacity** for the whole mesh and **Cull back faces** to hide triangles facing away from the camera. Transparent meshes are sorted by their centers, so overlapping surfaces can show ordering artifacts.

**Mesh Renderer > Cast shadows** supports **On**, **Off**, and **Shadows only**. Shadows only hides the mesh while keeping its shadow. Partial opacity still casts a solid shadow in On mode. Fully transparent objects cast no shadow in On mode. **Receive shadows** controls whether other objects can shade it. Both apply in Scene and Game. The Scene toolbar's shadow button only changes the Scene preview. The eye hides camera and light icons and their guides. The bars open the quality menu, which affects both windows.

### Viewport quality

The editor starts in **Balanced**, which renders the 3D viewport at up to 75% of its display resolution and caps the render target at 1280 × 720. **Low** uses at most half resolution and targets 30 FPS. **High** renders at the viewport's display resolution. Shadow maps use 192, 320, or 512 pixels per side for Low, Balanced, or High respectively. The interface and transform handles stay sharp in all three modes. The editor reuses the last 3D frame while the scene and camera are idle.

On an older PC, start with the Release build and **Low** viewport quality. Viewport performance also depends on the CPU, GPU, graphics driver, and scene size.

## Development and testing

| Path | Contents |
| --- | --- |
| `sdk/Script.h` | Public C++ behaviour API |
| `src/main.cpp` | Application startup, editor loop and input |
| `src/editor/` | Hierarchy, Inspector, Project Window, Canvas, Game window and transform tools |
| `src/engine/` | Scene objects, transforms, rendering, models, image textures and Bullet gameplay |
| `src/external/imgui/` | Dear ImGui and its GLFW and OpenGL backends |
| `tests/GameplayTests.cpp` | Native script compilation and execution, collision, player controls, component state, material copies and texture coordinates |

After changing gameplay code, rebuild and run `GameplayTests` using the commands above. A successful run prints `Gameplay tests passed.` The tests do not exercise the editor UI or GPU rendering. Use the textured scene walkthrough to check drag-and-drop, lighting and Game preview manually.

## Current limitations and roadmap

- Scene save/load and standalone game packaging are pending.
- Model import currently handles static geometry. Assign materials and textures in the Inspector.
- The engine does not yet support skeletal animation or audio.
- The bottom panel is resizable. Freeform window docking is unavailable.

## Contributing

Bug reports and suggestions are welcome. Include your Windows version, compiler and CMake versions, steps to reproduce, and any error messages. For rendering problems, include the GPU, driver and viewport quality setting.

## License

mestStudios has not selected a project license yet. Third-party libraries retain their own licenses. See the [Dear ImGui license](src/external/imgui/LICENSE.txt) for the bundled UI library.
