add_executable(TheDepths
    src/main.cpp
    src/SoundEngine.cpp
    src/MineLevel.cpp
    src/CreatureAI.cpp
    src/DepthsLayer.cpp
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
