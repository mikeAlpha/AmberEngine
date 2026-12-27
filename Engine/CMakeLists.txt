file(GLOB_RECURSE ENGINE_SOURCES
    Assets/*.cpp
    Core/*.cpp
    Platform/*.cpp
    Physics/*.cpp
    Renderer/*.cpp
    Scene/*.cpp
)

file(GLOB_RECURSE ENGINE_HEADERS
    Assets/*.h
    Core/*.h
    Platform/*.h
    Physics/*.h
    Renderer/*.h
    Scene/*.h
)

find_package(OpenGL REQUIRED)

set(IMGUI_DIR libs/imgui)
set(GLAD libs/glad)
set(GLM libs/glm)
set(GLFW libs/glfw)

set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
set(GLFW_LIBRARY_TYPE OBJECT CACHE STRING "" FORCE)

add_subdirectory(${GLFW})

find_package(Threads REQUIRED)

add_library(glad OBJECT
    ${GLAD}/src/glad.c
)
target_include_directories(glad PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/${GLAD}/include
)

add_library(Engine STATIC 
                ${ENGINE_SOURCES}
                $<TARGET_OBJECTS:glfw>
                $<TARGET_OBJECTS:glad>
                ${IMGUI_DIR}/imgui.cpp
                ${IMGUI_DIR}/imgui_demo.cpp
                ${IMGUI_DIR}/imgui_draw.cpp
                ${IMGUI_DIR}/imgui_tables.cpp
                ${IMGUI_DIR}/imgui_widgets.cpp
                ${IMGUI_DIR}/backends/imgui_impl_glfw.cpp
                ${IMGUI_DIR}/backends/imgui_impl_opengl2.cpp
                ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp
                ${ENGINE_HEADERS}
)

target_include_directories(Engine PUBLIC 
            ${CMAKE_CURRENT_SOURCE_DIR}
            ${IMGUI_DIR}
            ${IMGUI_DIR}/backends
            ${GLFW}
            ${GLFW}/include
            ${GLAD}/include
            ${GLM}
            ${GLM}/glm
)

get_target_property(GLFW_PRIVATE_LIBRARIES glfw LINK_LIBRARIES)

target_link_libraries(Engine
    PUBLIC
        Threads::Threads
        ${GLFW_PRIVATE_LIBRARIES}
        OpenGL::GL
)

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    install(TARGETS Engine
        ARCHIVE DESTINATION Engine
    )
endif()

add_subdirectory(Tools)
