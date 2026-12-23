add_executable(dmesh_compiler
    dmesh_compiler.cpp
    SceneCommands.cpp
)

target_link_libraries(dmesh_compiler PRIVATE Engine)

target_include_directories(dmesh_compiler PRIVATE
    ${CMAKE_SOURCE_DIR}/Engine
)

install(TARGETS dmesh_compiler
    RUNTIME DESTINATION Tools
)

add_executable(LevelEditor
    LevelEditor.cpp
    LevelEditorLayer.cpp
)

target_link_libraries(LevelEditor PRIVATE Engine)
if(WIN32)
    target_link_libraries(LevelEditor PRIVATE comdlg32)
endif()

target_include_directories(LevelEditor PRIVATE
    ${CMAKE_SOURCE_DIR}/Engine
)

install(TARGETS LevelEditor
    RUNTIME DESTINATION Tools
)
