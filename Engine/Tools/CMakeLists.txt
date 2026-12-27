if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    add_executable(dmesh_compiler
        dmesh_compiler.cpp
        SceneCommands.cpp
    )

    target_link_libraries(dmesh_compiler PRIVATE Engine)

    install(TARGETS dmesh_compiler
        RUNTIME DESTINATION Engine/Tools
    )

    add_executable(LevelEditor
        EditorAssetLoader.cpp
        LevelEditor.cpp
        LevelEditorLayer.cpp
    )

    target_link_libraries(LevelEditor PRIVATE Engine)
    if(WIN32)
        target_link_libraries(LevelEditor PRIVATE comdlg32)
    endif()

    add_executable(EditorAssetLoaderTests EXCLUDE_FROM_ALL
        EditorAssetLoader.cpp
        tests/EditorAssetLoaderTests.cpp
    )
    target_link_libraries(EditorAssetLoaderTests PRIVATE Engine)

    add_executable(EditorTerrainStreamingTests EXCLUDE_FROM_ALL
        EditorAssetLoader.cpp
        LevelEditorLayer.cpp
        tests/EditorTerrainStreamingTests.cpp
    )
    target_link_libraries(EditorTerrainStreamingTests PRIVATE Engine)
    if(WIN32)
        target_link_libraries(EditorTerrainStreamingTests PRIVATE comdlg32)
    endif()

    install(TARGETS LevelEditor
        RUNTIME DESTINATION Engine/Tools
    )
endif()
