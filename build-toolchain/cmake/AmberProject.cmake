cmake_minimum_required(VERSION 3.10)

get_filename_component(TOOLCHAIN_DIR "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
get_filename_component(ROOT "${TOOLCHAIN_DIR}/.." ABSOLUTE)
if(NOT DEFINED AMBER_PROJECT OR NOT AMBER_PROJECT MATCHES "^[A-Za-z][A-Za-z0-9_]*$")
    message(FATAL_ERROR "Project name must start with a letter and contain only letters, digits, or underscores.")
endif()
string(TOLOWER "${AMBER_PROJECT}" PROJECT_LOWER)
if(PROJECT_LOWER MATCHES "^(con|prn|aux|nul|com[1-9]|lpt[1-9]|all|clean|help|install|test|package|engine|tools|glfw|glad|leveleditor|dmesh_compiler|export_assets|export_scene|amber_project_assets)$" OR
   AMBER_PROJECT MATCHES "^(alignas|alignof|and|and_eq|asm|auto|bitand|bitor|bool|break|case|catch|char|char16_t|char32_t|class|compl|const|constexpr|const_cast|continue|decltype|default|delete|do|double|dynamic_cast|else|enum|explicit|export|extern|false|float|for|friend|goto|if|inline|int|long|mutable|namespace|new|noexcept|not|not_eq|nullptr|operator|or|or_eq|private|protected|public|register|reinterpret_cast|return|short|signed|sizeof|static|static_assert|static_cast|struct|switch|template|this|thread_local|throw|true|try|typedef|typeid|typename|union|unsigned|using|virtual|void|volatile|wchar_t|while|xor|xor_eq)$")
    message(FATAL_ERROR "Reserved project name: ${AMBER_PROJECT}")
endif()
string(TOLOWER "${AMBER_ACTION}" AMBER_ACTION)
set(PROJECT_DIR "${ROOT}/${AMBER_PROJECT}")

if(AMBER_ACTION STREQUAL "-p")
    if(EXISTS "${PROJECT_DIR}")
        message(FATAL_ERROR "Project path already exists; nothing was overwritten: ${PROJECT_DIR}")
    endif()
    file(MAKE_DIRECTORY "${PROJECT_DIR}/src" "${PROJECT_DIR}/assets" "${PROJECT_DIR}/scenes")
    configure_file("${CMAKE_CURRENT_LIST_DIR}/project-template/CMakeLists.txt.in"
                   "${PROJECT_DIR}/CMakeLists.txt" @ONLY)
    configure_file("${CMAKE_CURRENT_LIST_DIR}/project-template/main.cpp.in"
                   "${PROJECT_DIR}/src/main.cpp" @ONLY)
    configure_file("${CMAKE_CURRENT_LIST_DIR}/project-template/Layer.h.in"
                   "${PROJECT_DIR}/src/${AMBER_PROJECT}Layer.h" @ONLY)
    configure_file("${CMAKE_CURRENT_LIST_DIR}/project-template/Layer.cpp.in"
                   "${PROJECT_DIR}/src/${AMBER_PROJECT}Layer.cpp" @ONLY)
    configure_file("${CMAKE_CURRENT_LIST_DIR}/project-template/scene.dscene.in"
                   "${PROJECT_DIR}/scenes/${AMBER_PROJECT}.dscene" @ONLY)
    file(WRITE "${PROJECT_DIR}/assets/.gitkeep" "")
    message("Created project ${AMBER_PROJECT} in ${PROJECT_DIR}")
    return()
endif()

if(NOT AMBER_ACTION MATCHES "^-(d|r|l)$")
    message(FATAL_ERROR "Expected -p, -d, -r, or -l.")
endif()
if(NOT EXISTS "${PROJECT_DIR}/CMakeLists.txt" OR
   NOT IS_DIRECTORY "${PROJECT_DIR}/assets" OR
   NOT IS_DIRECTORY "${PROJECT_DIR}/scenes")
    message(FATAL_ERROR "Project '${AMBER_PROJECT}' needs CMakeLists.txt, assets/, and scenes/.")
endif()

set(BUILD_TYPE Debug)
if(AMBER_ACTION STREQUAL "-r")
    set(BUILD_TYPE Release)
endif()
set(BUILD_DIR "${TOOLCHAIN_DIR}/build/${AMBER_PROJECT}/${BUILD_TYPE}")
set(LOG_DIR "${TOOLCHAIN_DIR}/logs/${AMBER_PROJECT}")
set(BUILD_LOG "${LOG_DIR}/${BUILD_TYPE}.log")

if(NOT AMBER_ACTION STREQUAL "-l")
    if(DEFINED AMBER_OUTPUT_DIR AND NOT AMBER_OUTPUT_DIR STREQUAL "")
        get_filename_component(OUTPUT_DIR "${AMBER_OUTPUT_DIR}" ABSOLUTE
                               BASE_DIR "${CMAKE_CURRENT_BINARY_DIR}")
    else()
        set(OUTPUT_DIR "${PROJECT_DIR}")
    endif()
    string(TOLOWER "${BUILD_TYPE}" CONFIG_SUFFIX)
    set(PACKAGE_DIR "${OUTPUT_DIR}/${AMBER_PROJECT}-${CONFIG_SUFFIX}")
    get_filename_component(PACKAGE_CHECK "${PACKAGE_DIR}" REALPATH)
    foreach(data_dir assets scenes)
        get_filename_component(DATA_CHECK "${PROJECT_DIR}/${data_dir}" REALPATH)
        if(WIN32)
            string(TOLOWER "${DATA_CHECK}" DATA_CHECK)
            string(TOLOWER "${PACKAGE_CHECK}" PACKAGE_CHECK)
        endif()
        file(RELATIVE_PATH RELATIVE_OUTPUT "${DATA_CHECK}" "${PACKAGE_CHECK}")
        if(NOT IS_ABSOLUTE "${RELATIVE_OUTPUT}" AND
           NOT RELATIVE_OUTPUT MATCHES "^\\.\\.(/|$)")
            message(FATAL_ERROR "Output cannot be inside the project's ${data_dir} directory.")
        endif()
    endforeach()
endif()

set(MINGW_BIN "")
foreach(candidate "C:/mingw64/bin" "C:/MinGW/bin")
    if(EXISTS "${candidate}/gcc.exe" AND EXISTS "${candidate}/g++.exe" AND
       EXISTS "${candidate}/mingw32-make.exe" AND
       EXISTS "${candidate}/libgcc_s_seh-1.dll" AND
       EXISTS "${candidate}/libstdc++-6.dll" AND
       EXISTS "${candidate}/libwinpthread-1.dll")
        set(MINGW_BIN "${candidate}")
        break()
    endif()
endforeach()
if(NOT MINGW_BIN)
    message(FATAL_ERROR "A 64-bit MinGW-w64 toolchain and its runtime DLLs are required in C:/mingw64 or C:/MinGW.")
endif()
set(ENV{PATH} "${MINGW_BIN};$ENV{PATH}")

file(MAKE_DIRECTORY "${LOG_DIR}")
string(TIMESTAMP BUILD_TIMESTAMP "%Y-%m-%d %H:%M:%S")
file(APPEND "${BUILD_LOG}" "\n=== ${BUILD_TIMESTAMP} ${AMBER_ACTION} ${AMBER_PROJECT} ===\n")

function(run_checked step)
    file(APPEND "${BUILD_LOG}" "\n--- ${step} ---\nCommand: ${ARGN}\n")
    execute_process(COMMAND ${ARGN} WORKING_DIRECTORY "${ROOT}"
                    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
    file(APPEND "${BUILD_LOG}" "${output}")
    if(NOT result STREQUAL "0")
        file(APPEND "${BUILD_LOG}" "\n${step} failed (${result}).\n")
        message(FATAL_ERROR "${step} failed (${result}). See build log: ${BUILD_LOG}")
    endif()
endfunction()

message("Configuring ${AMBER_PROJECT} (${BUILD_TYPE})...")
run_checked("Configure" "${CMAKE_COMMAND}" -S "${TOOLCHAIN_DIR}" -B "${BUILD_DIR}" -G "MinGW Makefiles"
    "-DAMBER_PROJECT=${AMBER_PROJECT}"
    "-DCMAKE_C_COMPILER=${MINGW_BIN}/gcc.exe"
    "-DCMAKE_CXX_COMPILER=${MINGW_BIN}/g++.exe"
    "-DCMAKE_MAKE_PROGRAM=${MINGW_BIN}/mingw32-make.exe"
    "-DCMAKE_BUILD_TYPE=${BUILD_TYPE}")

if(AMBER_ACTION STREQUAL "-l")
    message("Building Level Editor...")
    run_checked("Build Level Editor" "${CMAKE_COMMAND}" --build "${BUILD_DIR}" --target LevelEditor --parallel 4)
    message("Build log: ${BUILD_LOG}")
    message("Launching Level Editor for ${AMBER_PROJECT}...")
    execute_process(COMMAND "${BUILD_DIR}/Engine/Tools/LevelEditor.exe" "${AMBER_PROJECT}"
                    WORKING_DIRECTORY "${ROOT}" RESULT_VARIABLE editor_result)
    if(NOT editor_result STREQUAL "0")
        message(FATAL_ERROR "Level Editor failed (${editor_result}). Build log: ${BUILD_LOG}")
    endif()
    return()
endif()

message("Building ${AMBER_PROJECT}...")
if(BUILD_TYPE STREQUAL "Debug")
    run_checked("Build" "${CMAKE_COMMAND}" --build "${BUILD_DIR}" --target
                "${AMBER_PROJECT}" LevelEditor dmesh_compiler amber_project_assets --parallel 4)
else()
    run_checked("Build" "${CMAKE_COMMAND}" --build "${BUILD_DIR}" --target "${AMBER_PROJECT}" --parallel 4)
endif()

message("Packaging ${AMBER_PROJECT}...")
run_checked("Install" "${CMAKE_COMMAND}" --install "${BUILD_DIR}" --prefix "${PACKAGE_DIR}")
foreach(dll libgcc_s_seh-1.dll libstdc++-6.dll libwinpthread-1.dll)
    run_checked("Copy ${dll}" "${CMAKE_COMMAND}" -E copy_if_different
                "${MINGW_BIN}/${dll}" "${PACKAGE_DIR}/${dll}")
    if(BUILD_TYPE STREQUAL "Debug")
        run_checked("Copy ${dll} for tools" "${CMAKE_COMMAND}" -E copy_if_different
                    "${MINGW_BIN}/${dll}" "${PACKAGE_DIR}/Engine/Tools/${dll}")
    endif()
endforeach()
message("${BUILD_TYPE} package: ${PACKAGE_DIR}")
message("Build log: ${BUILD_LOG}")
