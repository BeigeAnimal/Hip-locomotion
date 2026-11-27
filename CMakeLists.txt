cmake_minimum_required(VERSION 3.20)
if(POLICY CMP0141)
    cmake_policy(SET CMP0141 NEW)
    set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>")
endif()

project(HipLocomotionVR VERSION 2.1.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

# Unified output directory so staged driver/, openxr/, resources/, and executables stay cleanly organized
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

# Third-party SDK paths
set(OPENVR_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/openvr")
if(NOT EXISTS "${OPENVR_ROOT}/headers/openvr.h" OR NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/openxr/include/openxr/openxr.h" OR NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui/imgui.h" OR NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/minhook/include/MinHook.h")
    message(FATAL_ERROR "Missing third_party submodules. Clone with --recursive or run: git submodule update --init --recursive")
endif()
set(OPENVR_INCLUDE_DIR "${OPENVR_ROOT}/headers")
set(OPENVR_LIB "${OPENVR_ROOT}/lib/win64/openvr_api.lib")
set(OPENVR_DLL "${OPENVR_ROOT}/bin/win64/openvr_api.dll")

set(OPENXR_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/openxr/include")

add_library(nlohmann_json::nlohmann_json INTERFACE IMPORTED)
set_target_properties(nlohmann_json::nlohmann_json PROPERTIES
    INTERFACE_INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/third_party/json/single_include"
)

if(MSVC)
    add_compile_options(/W3 /permissive- /utf-8)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
endif()

add_subdirectory(common)
add_subdirectory(openvr_driver)
add_subdirectory(openxr_layer)
add_subdirectory(dashboard_app)
add_subdirectory(setup_helper)

option(HIPLOCO_BUILD_TESTS "Build automated unit and integration tests" ON)
if(HIPLOCO_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
