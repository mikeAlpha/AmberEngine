set(THE_DEPTHS_SCENE_MODULE
    src/MineLevel.cpp
    src/MineLevelAssets.cpp
    src/MineLevelSceneModule.cpp
)

add_executable(TheDepths
    src/main.cpp
    src/SoundEngine.cpp
    ${THE_DEPTHS_SCENE_MODULE}
    src/CreatureAI.cpp
    src/DepthsLayer.cpp
)

amber_register_scene_module(dmesh_compiler "${CMAKE_CURRENT_SOURCE_DIR}/src"
    ${THE_DEPTHS_SCENE_MODULE}
)
amber_register_scene_module(LevelEditor "${CMAKE_CURRENT_SOURCE_DIR}/src"
    ${THE_DEPTHS_SCENE_MODULE}
)
amber_configure_scene_export(
    depths
    "${CMAKE_CURRENT_SOURCE_DIR}/assets"
    "${CMAKE_CURRENT_SOURCE_DIR}/scenes/the_depths.dscene"
)

target_link_libraries(TheDepths PRIVATE Engine)

if (WIN32)
    target_link_libraries(TheDepths PRIVATE winmm)
endif()

target_include_directories(TheDepths PRIVATE
    ${CMAKE_SOURCE_DIR}/Engine
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

add_compile_definitions(DEPTHS_ASSETS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets")

install(TARGETS TheDepths
    RUNTIME DESTINATION .
)
