#pragma once

#include "CanvasEditor.h"
#include "GameInput.h"
#include "engine/Renderer.h"
#include "engine/Gameplay.h"
#include "engine/ScriptRuntime.h"
#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <backends/imgui_impl_opengl3.h>
#include <algorithm>

struct QualitySetting
{
    float resolutionScale;
    int maxWidth;
    int maxHeight;
    int shadowSize;

    glm::ivec2 Resolution(glm::vec2 pixels) const
    {
        float scale = resolutionScale;
        if (maxWidth > 0)
            scale = std::min({scale, maxWidth / pixels.x, maxHeight / pixels.y});
        return glm::max(glm::ivec2(1), glm::ivec2(pixels * scale));
    }
};

class GameWindow
{
public:
    std::string error;
    bool Running() const { return window != nullptr; }
    bool Paused() const { return paused; }

    void Pause(bool value)
    {
        paused = value;
        input.Reset();
        if (paused)
            Capture(false);
        else
            captureRequested = true;
        canvas.CancelPress();
        glfwSetWindowTitle(window, paused ? "mestEngine - Game (Paused)" : "mestEngine - Game");
    }

    bool Play(GLFWwindow* editor, const Scene& source, Vector3 position, float yaw, float pitch,
              std::unique_ptr<ScriptRuntime> compiled = {})
    {
        if (Running())
        {
            Pause(false);
            if (glfwGetWindowAttrib(window, GLFW_ICONIFIED))
                glfwRestoreWindow(window);
            glfwFocusWindow(window);
            return true;
        }

        window = glfwCreateWindow(960, 540, "mestEngine - Game", nullptr, editor);
        if (!window)
            return false;
        glfwSetWindowSizeLimits(window, 320, 180, GLFW_DONT_CARE, GLFW_DONT_CARE);
        if (!renderer.Initialize())
        {
            Stop(editor);
            return false;
        }
        world = source.Clone();
        scripts = std::move(compiled);
        if (scripts)
        {
            try { scripts->Start(world); }
            catch (const std::exception& e) { error = e.what(); }
            if (!error.empty())
            {
                Stop(editor);
                return false;
            }
        }
        try { gameplay = std::make_unique<Gameplay>(world,scripts.get()); }
        catch (const std::exception& e) { error=e.what(); Stop(editor); return false; }
        catch (...) { error="Native component initialization failed"; Stop(editor); return false; }
        captureRequested = true;
        cameraPosition = position;
        cameraYaw = yaw;
        cameraPitch = pitch;
        canvas.SetPreview(true);
        auto* previous = ImGui::GetCurrentContext();
        glfwMakeContextCurrent(window);
        glfwSwapInterval(0);
        context = ImGui::CreateContext();
        ImGui::SetCurrentContext(context);
        ImGui::GetIO().IniFilename = nullptr;
        const bool initialized = ImGui_ImplOpenGL3_Init("#version 130");
        ImGui::SetCurrentContext(previous);
        glfwMakeContextCurrent(editor);
        if (!initialized)
        {
            Stop(editor);
            return false;
        }
        glfwSetWindowUserPointer(window, this);
        input.Attach(window);
        glfwSetKeyCallback(window,[](GLFWwindow* w,int key,int,int action,int) {
            auto* game=static_cast<GameWindow*>(glfwGetWindowUserPointer(w));
            if (!game->paused) game->input.Key(key,action);
        });
        glfwSetWindowFocusCallback(window,[](GLFWwindow* w,int focused) {
            if (!focused) static_cast<GameWindow*>(glfwGetWindowUserPointer(w))->input.Reset();
        });
        glfwSetScrollCallback(window,[](GLFWwindow* w,double,double y) {
            auto* game=static_cast<GameWindow*>(glfwGetWindowUserPointer(w));
            if (!game->paused) game->input.Scroll(float(y));
        });
        glfwSetMouseButtonCallback(window, [](GLFWwindow* w, int button, int action, int)
        {
            auto* game = static_cast<GameWindow*>(glfwGetWindowUserPointer(w));
            if (!game->paused) game->input.Button(button,action);
            if (button != GLFW_MOUSE_BUTTON_LEFT || game->paused || game->captured)
                return;
            auto* previous = ImGui::GetCurrentContext();
            ImGui::SetCurrentContext(game->context);
            double x, y;
            glfwGetCursorPos(w, &x, &y);
            ImGui::GetIO().AddMousePosEvent(float(x), float(y));
            ImGui::GetIO().AddMouseButtonEvent(0, action == GLFW_PRESS);
            ImGui::SetCurrentContext(previous);
        });
        return true;
    }

    void Stop(GLFWwindow* editor)
    {
        if (!Running())
            return;
        Capture(false);
        if (context)
        {
            auto* previous = ImGui::GetCurrentContext();
            glfwMakeContextCurrent(window);
            ImGui::SetCurrentContext(context);
            if (ImGui::GetIO().BackendRendererUserData)
                ImGui_ImplOpenGL3_Shutdown();
            ImGui::DestroyContext(context);
            ImGui::SetCurrentContext(previous);
            glfwMakeContextCurrent(editor);
        }
        glfwDestroyWindow(window);
        renderer.Shutdown();
        gameplay.reset();
        scripts.reset();
        auto reason = std::move(error);
        *this = GameWindow{};
        error = std::move(reason);
        if (glfwGetWindowAttrib(editor, GLFW_ICONIFIED))
            glfwRestoreWindow(editor);
        if (glfwGetWindowAttrib(editor, GLFW_VISIBLE))
            glfwFocusWindow(editor);
    }

    void CheckClose(GLFWwindow* editor)
    {
        if (Running() && glfwWindowShouldClose(window))
            Stop(editor);
    }

    void Draw(GLFWwindow* editor, const QualitySetting& quality, float dt)
    {
        if (!Running() || glfwGetWindowAttrib(window, GLFW_ICONIFIED))
            return;
        int width, height, w, h;
        glfwGetFramebufferSize(window, &width, &height);
        glfwGetWindowSize(window, &w, &h);
        if (!width || !height || !w || !h)
            return;

        const bool interactive = !paused && glfwGetWindowAttrib(window, GLFW_FOCUSED);
        bool changed = false;
        if (!interactive || glfwGetKey(window, GLFW_KEY_ESCAPE))
            Capture(false);
        if (interactive)
        {
            if (captureRequested && gameplay->HasLook())
                Capture(true);
            captureRequested = false;
            double mx, my;
            glfwGetCursorPos(window, &mx, &my);
            const auto sample=input.Sample(window,float(mx),float(my),float(mx-lastX),float(my-lastY));
            const auto delta=captured ? glm::vec2(sample.motion.x,sample.motion.y) : glm::vec2(0);
            lastX = mx;
            lastY = my;
            const auto held=[&](int key) {
                return key>=0 && size_t(key)<sample.keys.size() && sample.keys[key];
            };
            try { changed=gameplay->Update(dt,delta,held,false,&sample); }
            catch (const std::exception& e) { error=e.what(); Stop(editor); return; }
            catch (...) { error="Native component update failed"; Stop(editor); return; }
        }

        // VAOs belong to the editor GL context. Share only the finished texture.
        const auto size = quality.Resolution({width, height});
        const float aspect = float(width) / height;
        if (changed || size != renderedSize || aspect != renderedAspect || quality.shadowSize != renderedQuality)
        {
            auto* camera = world.Camera();
            if (camera)
                renderer.SetCamera(aspect, *camera);
            else
                renderer.SetView(aspect, cameraPosition, cameraYaw, cameraPitch);
            if (!renderer.BeginScene(size.x, size.y))
            {
                Stop(editor);
                return;
            }
            renderer.SetLights(world, quality.shadowSize);
            for (const auto& item : world.GetObjects())
            {
                // Keep a first-person camera clear of its own body. Retain its shadow.
                if (item.get() == camera)
                    continue;
                if (camera && item->player && camera->HasAncestor(item.get()))
                {
                    const auto eye = LocalPoint(item.get(), WorldPosition(*camera));
                    if (std::abs(eye.y) <= item->capsuleHeight * .5f &&
                        glm::length(glm::vec2(eye.x, eye.z)) <= item->capsuleRadius)
                        continue;
                }
                renderer.DrawObject(*item, false);
            }
            renderer.DrawTransparent();
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glFinish();
            renderedSize = size;
            renderedAspect = aspect;
            renderedQuality = quality.shadowSize;
        }

        auto* previous = ImGui::GetCurrentContext();
        glfwMakeContextCurrent(window);
        ImGui::SetCurrentContext(context);
        auto& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(float(w), float(h));
        io.DisplayFramebufferScale = ImVec2(float(width) / w, float(height) / h);
        io.DeltaTime = std::max(dt, 0.001f);
        double x, y;
        glfwGetCursorPos(window, &x, &y);
        const bool pointer = interactive && !captured;
        if (!pointer)
        {
            canvas.CancelPress();
            io.AddMouseButtonEvent(0, false);
        }
        io.AddMousePosEvent(pointer ? float(x) : -FLT_MAX, pointer ? float(y) : -FLT_MAX);
        ImGui_ImplOpenGL3_NewFrame();
        ImGui::NewFrame();
        auto& draw = *ImGui::GetBackgroundDrawList();
        draw.AddImage(static_cast<ImTextureID>(renderer.GetSceneTexture()), {0,0}, io.DisplaySize, {0,1}, {1,0});
        canvas.Layout(world, {0,0}, io.DisplaySize);
        if (pointer)
        {
            auto* target = canvas.Hit(io.MousePos);
            const bool clicked = ImGui::IsMouseClicked(0);
            canvas.Interact(target, nullptr, clicked);
            if (clicked && !target && gameplay->HasLook())
                captureRequested = true;
        }
        canvas.Draw(draw, nullptr, io.MousePos);
        ImGui::Render();
        glViewport(0, 0, width, height);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window);
        ImGui::SetCurrentContext(previous);
        glfwMakeContextCurrent(editor);
    }

private:
    void Capture(bool enable)
    {
        if (captured == enable)
            return;
        captured = enable;
        glfwSetInputMode(window, GLFW_CURSOR, enable ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
        glfwGetCursorPos(window, &lastX, &lastY);
    }

    GameInput input;
    bool captured = false, captureRequested = false;
    double lastX = 0, lastY = 0;
    GLFWwindow* window = nullptr;
    ImGuiContext* context = nullptr;
    bool paused = false;
    Scene world;
    std::unique_ptr<ScriptRuntime> scripts;
    std::unique_ptr<Gameplay> gameplay;
    CanvasEditor canvas;
    Renderer renderer;
    Vector3 cameraPosition;
    float cameraYaw = 0, cameraPitch = 0;
    glm::ivec2 renderedSize{};
    float renderedAspect = 0;
    int renderedQuality = 0;
};
