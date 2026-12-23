function(amber_register_scene_module target source_directory)
    if(NOT TARGET "${target}")
        message(FATAL_ERROR "Cannot register a scene module for unknown target '${target}'.")
    endif()
    if(NOT ARGN)
        message(FATAL_ERROR "Scene module registration for '${target}' requires source files.")
    endif()

    set(scene_module_sources)
    foreach(source IN LISTS ARGN)
        if(IS_ABSOLUTE "${source}")
            list(APPEND scene_module_sources "${source}")
        else()
            list(APPEND scene_module_sources "${CMAKE_CURRENT_SOURCE_DIR}/${source}")
        endif()
    endforeach()

    target_sources("${target}" PRIVATE ${scene_module_sources})
    target_include_directories("${target}" PRIVATE
        "${CMAKE_SOURCE_DIR}/Engine"
        "${source_directory}"
    )
endfunction()

function(amber_configure_scene_export scene_type asset_directory scene_file)
    if(NOT TARGET dmesh_compiler)
        message(FATAL_ERROR "The dmesh_compiler target must exist before configuring scene export.")
    endif()
    if(TARGET export_scene)
        message(FATAL_ERROR "Only one default export_scene target can be configured per build.")
    endif()

    add_custom_target(export_scene
        COMMAND $<TARGET_FILE:dmesh_compiler>
            --export-assets
            "${scene_type}"
            "${asset_directory}"
        COMMAND $<TARGET_FILE:dmesh_compiler>
            --export-scene
            "${scene_type}"
            "${asset_directory}"
            "${scene_file}"
        DEPENDS dmesh_compiler
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        VERBATIM
    )
endfunction()
