add_executable(dmesh_compiler dmesh_compiler.cpp)

target_link_libraries(dmesh_compiler PRIVATE Engine)

target_include_directories(dmesh_compiler PRIVATE
    ${CMAKE_SOURCE_DIR}/Engine
)

install(TARGETS dmesh_compiler
    RUNTIME DESTINATION Tools
)
