add_executable(TheProtocolFPS
    src/main.cpp
    src/TheProtocolFPSLayer.cpp
    src/InputManager.cpp
    src/Inventory.cpp
    src/PlayerController.cpp
    src/UIHandler.cpp
    src/ProtocolAI.cpp
    src/ProtocolPerformance.cpp
    src/ProtocolSectors.cpp
    src/ProtocolTerrain.cpp
)

target_link_libraries(TheProtocolFPS PRIVATE Engine)
target_compile_definitions(TheProtocolFPS PRIVATE
    "AMBER_PROJECT_SOURCE_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}\""
    "$<$<CONFIG:Release>:AMBER_RELEASE_GAME>"
    "$<$<CONFIG:Debug>:AMBER_DEBUG_TOOLS>"
)

add_executable(ProtocolAssetGenerator EXCLUDE_FROM_ALL src/GeneratePrototypeAssets.cpp)
target_link_libraries(ProtocolAssetGenerator PRIVATE Engine)

add_executable(ProtocolAITests EXCLUDE_FROM_ALL src/ProtocolAI.cpp src/ProtocolTerrain.cpp tests/ProtocolAITests.cpp)
target_link_libraries(ProtocolAITests PRIVATE Engine)

add_executable(ProtocolSceneTests EXCLUDE_FROM_ALL src/ProtocolAI.cpp src/ProtocolTerrain.cpp tests/ProtocolSceneTests.cpp)
target_link_libraries(ProtocolSceneTests PRIVATE Engine)

add_executable(ProtocolTerrainTests EXCLUDE_FROM_ALL src/ProtocolAI.cpp src/ProtocolTerrain.cpp tests/ProtocolTerrainTests.cpp)
target_link_libraries(ProtocolTerrainTests PRIVATE Engine)

add_executable(ProtocolMountainTests EXCLUDE_FROM_ALL src/ProtocolAI.cpp src/ProtocolTerrain.cpp tests/ProtocolMountainTests.cpp)
target_link_libraries(ProtocolMountainTests PRIVATE Engine)

add_executable(ProtocolChunkTests EXCLUDE_FROM_ALL src/ProtocolAI.cpp src/ProtocolTerrain.cpp tests/ProtocolChunkTests.cpp)
target_link_libraries(ProtocolChunkTests PRIVATE Engine)

add_executable(ProtocolStreamingTests EXCLUDE_FROM_ALL tests/ProtocolStreamingTests.cpp)
target_link_libraries(ProtocolStreamingTests PRIVATE Engine)

add_executable(ProtocolSectorTests EXCLUDE_FROM_ALL
    src/ProtocolAI.cpp src/ProtocolTerrain.cpp src/ProtocolSectors.cpp tests/ProtocolSectorTests.cpp)
target_link_libraries(ProtocolSectorTests PRIVATE Engine)

add_executable(ProtocolPerformanceTests EXCLUDE_FROM_ALL
    src/ProtocolPerformance.cpp tests/ProtocolPerformanceTests.cpp)
target_link_libraries(ProtocolPerformanceTests PRIVATE Engine)

add_executable(ProtocolGameTests EXCLUDE_FROM_ALL
    src/ProtocolAI.cpp
    src/ProtocolPerformance.cpp
    src/ProtocolSectors.cpp
    src/ProtocolTerrain.cpp
    src/TheProtocolFPSLayer.cpp
    src/InputManager.cpp
    src/Inventory.cpp
    src/PlayerController.cpp
    src/UIHandler.cpp
    tests/ProtocolGameTests.cpp
)
target_link_libraries(ProtocolGameTests PRIVATE Engine)

install(TARGETS TheProtocolFPS RUNTIME DESTINATION .)
install(DIRECTORY assets/ DESTINATION Engine/assets)
install(DIRECTORY scenes/ DESTINATION Engine/scenes)
