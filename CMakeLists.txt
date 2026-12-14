
cmake_minimum_required(VERSION 3.20)

project(MyEngine LANGUAGES CXX)
if(POLICY CMP0144)
    cmake_policy(SET CMP0144 NEW)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(glfw3 CONFIG REQUIRED)
find_package(OpenGL REQUIRED)
find_package(GLEW REQUIRED)
find_package(assimp CONFIG REQUIRED)
if(NOT BULLET_ROOT AND EXISTS "${CMAKE_BINARY_DIR}/physics/ucrt64/include/bullet")
    set(BULLET_ROOT "${CMAKE_BINARY_DIR}/physics/ucrt64")
endif()
find_package(Bullet MODULE REQUIRED)

set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src/external/imgui")

set(GAMEPLAY_SOURCES
    src/engine/Model.cpp
    src/engine/Scene.cpp
    src/engine/Gameplay.cpp
    src/engine/PrimitiveMeshes.cpp
)
set(GAMEPLAY_LIBRARIES
    ${BULLET_DYNAMICS_LIBRARY} ${BULLET_COLLISION_LIBRARY} ${BULLET_MATH_LIBRARY}
    assimp::assimp OpenGL::GL GLEW::GLEW
)

add_executable(MyEngine
    src/main.cpp
    src/editor/TransformGizmo.cpp
    src/editor/ProjectPanel.cpp
    src/editor/CanvasEditor.cpp
    src/editor/ComponentInspector.cpp
    ${GAMEPLAY_SOURCES}
    src/engine/Renderer.cpp
    src/engine/ImageTexture.cpp

    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp

    ${IMGUI_DIR}/backends/imgui_impl_glfw.cpp
    ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp
)

target_include_directories(MyEngine PRIVATE
    ${BULLET_INCLUDE_DIRS}
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${IMGUI_DIR}"
    "${IMGUI_DIR}/backends"
)

target_compile_definitions(MyEngine PRIVATE ENGINE_ASSETS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Assets")

target_link_libraries(MyEngine PRIVATE ${GAMEPLAY_LIBRARIES} windowscodecs ole32 glfw)

add_executable(GameplayTests EXCLUDE_FROM_ALL tests/GameplayTests.cpp ${GAMEPLAY_SOURCES})
target_include_directories(GameplayTests PRIVATE src ${BULLET_INCLUDE_DIRS})
target_link_libraries(GameplayTests PRIVATE ${GAMEPLAY_LIBRARIES})

if(MINGW)
    get_filename_component(BULLET_LIB_DIR "${BULLET_DYNAMICS_LIBRARY}" DIRECTORY)
    foreach(lib BulletDynamics BulletCollision LinearMath)
        set(dll "${BULLET_LIB_DIR}/../bin/lib${lib}.dll")
        if(EXISTS "${dll}")
            foreach(target MyEngine GameplayTests)
                add_custom_command(TARGET ${target} POST_BUILD COMMAND ${CMAKE_COMMAND} -E
                    copy_if_different "${dll}" "$<TARGET_FILE_DIR:${target}>" VERBATIM)
            endforeach()
        endif()
    endforeach()
endif()
