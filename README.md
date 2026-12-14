# mestEngine

**mestEngine** is a Windows 3D editor by **mestStudios**, built with C++17, OpenGL and Dear ImGui. Assemble a scene from primitives or imported models, apply textures, add lights and physics, and play through it in a separate Game window.

> **Early development.** Files and folders in `Assets/` persist on disk. Scene saving is unavailable, so closing the editor discards scene objects, component settings and material assignments.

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
2. Drag a PNG or JPEG from File Explorer into the **Project Window**. Select the cube, right-click the **Inspector** and choose **Material**.
3. Drag the image from the Project Window onto **Material > Texture**. Set **Base color** to white to preserve the image colors, then adjust **Metallic** and **Smoothness**.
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
| Resize Project Window icons | Ctrl + mouse wheel |
| Release the mouse in Game | Escape |

### Scene tools

- Right-click anywhere in the Hierarchy or click **+ Add** to create a Cube, Sphere, Capsule, Cylinder, Plane, or Cone. New objects are selected automatically. Click an object in the Scene or Hierarchy to select it again.
- Press **B** with the pointer in the Scene to move the selection freely across the view. If the pointer is over the Hierarchy, press **B** and then drag in the Scene. A green marker shows when the selection snaps to a nearby object. Move away to release the snap. Click, release a drag, or press Enter to place. Escape or right-click cancels.
- Snap move uses world-aligned bounds for the entire selection, including descendants. Rotated or curved shapes can have gaps between their visible surfaces even when their bounds touch.
- The top-left Scene toolbar contains Hand, Move, Rotate, and Scale. Choose **Hand (Q)** and drag with the left mouse button to pan the camera while keeping the selection fixed.
- Press **W** for Move and drag an arrow. Press **E** for Rotate and drag a ring. Both tools use world axes.
- Press **R** for Scale and drag an axis square along the object's local axis. Drag the center square diagonally to scale all three axes together.
- Enter exact values in the Inspector. Rotation values are in degrees.
- Hold the right mouse button in the Scene to look around. While holding it, use **WASD** to fly and **Q** or **E** to move down or up.

### Inspector components and first-person controls

Right-click the Inspector with a 3D object selected. Components are added to the active object. Scroll to see additional sections. Click a section header to expand or collapse it. The three-dot menu lets you disable, enable, or delete that component. Disabling keeps its settings. An inactive or missing Transform uses the parent pivot with no local rotation and unit scale. Right-click to restore a deleted Transform. Player movement needs an enabled Transform and Rigid Body.

The Scene shows enabled colliders on selected objects in green. Use the capsule icon at the top right of Scene view to show all colliders. These outlines stay out of Game view.

1. Move any existing objects away from the spawn point. Add a Plane at Y = 0 and increase its X and Z scale. Right-click its Inspector and choose **Box Collider** or **Mesh Collider**. The Scene grid has no physics.
2. Add a Capsule at Y = 1.1 with unit scale. Choose **Player Controller**. This sets a capsule collider and adds a 75 kg rigid body if needed. Adjust **Height**, **Radius**, **Walk speed**, and **Mass (kg)**. Height includes both rounded ends. These dimensions control collision and leave the visual mesh unchanged.
3. Use **Add child > Camera** on the player. Set the camera's local position to (0, 0.7, 0) and local rotation to (0, 0, 0). Choose **Make active** if needed. The Camera component also works on an existing object and includes FOV and view distance.
4. Add **Look Controller** once, to the camera or player. Check **View** and **Player body** in the Look Controller section. Use the dropdowns or drag Hierarchy objects into those fields. A child pivot can be used as the view if the camera is beneath it. Vertical mouse input tilts the view. Horizontal mouse input turns only the player body, changing the walking direction. A child camera inherits the turn without changing its local Y rotation.
5. Click Play. Move with W, S, A and D. To rebind, click a movement key in the Inspector and press its replacement. Escape cancels rebinding. In Game, Escape releases the mouse for UI interaction. Click empty game space to capture it again. Pause stops physics and input. Restart play to apply editor changes.

A collider alone is stationary. Add **Rigid Body** for gravity and collision response. Box colliders fit the mesh bounds and inherited scale. Mesh colliders use the actual triangles, including openings. They work on primitives and imported models. Prefer boxes for large moving objects on slower computers. Each object has one collision shape. Switching a player to Box or Mesh replaces its capsule. Choose Capsule again to edit height and radius.

### Cameras and lights

- Use **+ Add** or right-click in the Hierarchy. **Camera** starts at the current Scene view. **Game** opens a separate, resizable window using the active camera. With no camera, it uses the editor view at launch.
- **Pause** suspends game interaction. Press it again or click **Game** to resume. **Scene** or the game window's close button ends play and returns focus to the editor. Play uses a copy of the scene. Restart play to pick up edits.
- Select a camera to change its vertical field of view, match the editor view, or make it active.
- Choose **Lights** to add a Point, Directional, Spot, or Area light. The Inspector controls color, intensity, range, spot cone, and rectangular area size as applicable. Rotate a light to aim its local negative Z axis.
- Up to eight lights render at once in scene creation order. The renderer uses diffuse shading and approximates rectangular emitters using the nearest point on the light. Each light has a **Shadows** checkbox. To see a cast shadow, place a mesh such as a Plane beneath a Cube and add a Directional light. The editor grid itself cannot receive shadows.
- Point and area lights render six shadow views each. Area shadows use the emitter center. Spot and directional lights use one view each and cost less to update. Shadow maps are reused when only the viewing camera moves.

### Canvas UI

- **UI** contains Canvas, Panel, Text, Image, and Button. Adding a widget uses the selected Canvas or Panel, then falls back to the first Canvas or creates one. Use **Add child** for explicit parenting.
- Positions are relative to the parent's center. Positive X moves right and positive Y moves down. Drag widgets in Scene view or edit their size, offsets, visibility and color in the Inspector. Canvas reference size controls scaling.
- Drag a PNG, JPEG, BMP, GIF or TIFF from the Project Window to the Scene or Hierarchy to create an Image. Drop onto an existing Image row or its Inspector slot to replace its source. The Windows decoder uses the first frame and scales images to at most 2048 pixels on the longest side.
- Select a Button, edit its label, and choose a UI target under **Click toggles**. Click it in Game view to show or hide the target. Returning to Scene resets preview changes.

### Project Window

- Hold **Ctrl** and scroll over the icon grid to zoom in or out. Hover over a clipped filename to see the full name.
- Right-click and choose **New Folder**. The folder appears immediately with its name selected. Type a name and press Enter, or click away to keep the default. Existing names get a number, such as **New Folder 2**.
- Choose **Import Files...** from the right-click menu on Windows or drag files from Explorer. The editor copies them into the open folder under `Assets`. Name conflicts receive numbered copies.
- Click a folder to open it. In **Assets / MyFolder / Objects**, click **Assets** or **MyFolder** to jump back. Drag an item onto a parent folder in the path to move it there. The **...** menu lists hidden folders when space is limited. Right-click an item to rename it.
- File copying, model parsing and Blender conversion run in the background. The Project Window shows the pending count. Models load on first placement and share mesh data while in use.
- Drop a model into the Scene to place it, onto a Hierarchy row to add it as a child, or into empty Hierarchy space to add it at the root. Images become Canvas elements. Other files create an empty object with a file reference in the Inspector. Deleting an object leaves its asset on disk.
- The loader uses Assimp for static meshes, including OBJ, FBX, GLB, glTF, STL, PLY and DAE. Keep glTF buffer files alongside the model. For modern BLEND files, install Blender in its standard Windows Program Files location. The editor launches Blender with script auto-execution disabled and converts the model to a temporary GLB. Large files can take time to convert.
- Models are centered and fitted to two grid units with built-in shading. The importer supports static triangle geometry up to 128 MiB per model file and one million triangles. Source materials, embedded textures and animation are not imported automatically. Project files and folders persist between sessions. Scene objects last for the current session.

### Selection and parenting

- **Shift-click** selects a range in visible Hierarchy order. **Ctrl-click** toggles individual objects. Both modifiers also work when clicking shapes in the Scene.
- **F2** opens an inline name field in the Hierarchy. You can also click the name in the Inspector. A blue outline marks the field being edited. Press Enter to finish or Escape to cancel.
- **Ctrl+D** duplicates selected objects and their descendants, preserving their hierarchy. The selected copies are offset 1.25 units along world X.
- **X** or **Delete** deletes the selected objects. Unselected children move to the nearest surviving ancestor or the scene root.
- **Ctrl+G** creates an empty parent at the center of the selected roots and selects it. Use **+ Add** to create a standalone empty GameObject.
- Drag selected rows onto any other object to parent them. Right-click a row and choose **Add child** to create a child directly, or **Move to root** to detach the selection.
- Root objects use world coordinates. Child positions, rotations and scales are relative to their parent. **Reset** beside **Local Position** places the child at the parent's pivot. Moving, rotating or scaling the parent carries the entire subtree with it.
- **Add child** places new 3D objects at the parent's pivot. Reparenting existing objects keeps their world position. A parent with zero scale on any axis cannot accept a world-preserving reparent. Rotated objects under uneven scales can change shape when reparented because the Inspector has no shear transform.

### Materials and Scene display

Select a primitive or imported model, right-click the Inspector and choose **Material**. Click the **Base color** swatch to choose a color. **Metallic** tints the highlights with the base color and reduces diffuse lighting. **Smoothness** sharpens highlights. Reflections use a simple sky and ground approximation. Each object has its own material settings. A duplicate starts with a copy. Disabling or deleting the component restores the default shading.

Drag one **PNG or JPEG** (.png, .jpg, .jpeg) from the Project Window or File Explorer onto **Material > Texture**. The slot shows a thumbnail and filename. Drop another image to replace it, or click **Clear**. Base color tints the image, so choose white for a neutral tint. PNG pixels below 50% opacity are cut out of both the surface and its shadow. Partial transparency uses this cutoff. Large images are scaled to 2048 pixels on their longest side.

Imported meshes use their first UV set. Meshes without UVs use a planar projection per triangle, which can create seams. The six built-in shapes have their own texture coordinates.

**Cast shadows** controls whether the object blocks light. **Receive shadows** controls whether other objects can shade it. Both apply in Scene and Game. The Scene toolbar's shadow button only changes the Scene preview. The eye hides camera and light icons and their guides. The bars open the quality menu, which affects both windows.

### Viewport quality

The editor starts in **Balanced**, which renders the 3D viewport at up to 75% of its display resolution and caps the render target at 1280 × 720. **Low** uses at most half resolution and targets 30 FPS. **High** renders at the viewport's display resolution. Shadow maps use 192, 320, or 512 pixels per side for Low, Balanced, or High respectively. The interface and transform handles stay sharp in all three modes. The editor reuses the last 3D frame while the scene and camera are idle.

On an older PC, start with the Release build and **Low** viewport quality. Viewport performance also depends on the CPU, GPU, graphics driver, and scene size.

## Development and testing

| Path | Contents |
| --- | --- |
| `src/main.cpp` | Application startup, editor loop and input |
| `src/editor/` | Hierarchy, Inspector, Project Window, Canvas, Game window and transform tools |
| `src/engine/` | Scene objects, transforms, rendering, models, image textures and Bullet gameplay |
| `src/external/imgui/` | Dear ImGui and its GLFW and OpenGL backends |
| `tests/GameplayTests.cpp` | Collision, player controls, component state, material copies and texture coordinates |

After changing gameplay code, rebuild and run `GameplayTests` using the commands above. A successful run prints `Gameplay tests passed.` The tests do not exercise the editor UI or GPU rendering. Use the textured scene walkthrough to check drag-and-drop, lighting and Game preview manually.

## Current limitations and roadmap

- Scene save/load and standalone game packaging are pending.
- Model import currently handles static geometry. Assign materials and textures in the Inspector.
- The engine does not yet support scripting, animation playback or audio.
- Editor panels currently have a fixed layout.

## Contributing

Bug reports and suggestions are welcome. Include your Windows version, compiler and CMake versions, steps to reproduce, and any error messages. For rendering problems, include the GPU, driver and viewport quality setting.

## License

mestStudios has not selected a project license yet. Third-party libraries retain their own licenses. See the [Dear ImGui license](src/external/imgui/LICENSE.txt) for the bundled UI library.
