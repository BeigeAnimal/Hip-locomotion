cmake_minimum_required(VERSION 3.20)

set(IMGUI_DIR "${CMAKE_SOURCE_DIR}/third_party/imgui")

add_library(imgui_dx11 STATIC
    "${IMGUI_DIR}/imgui.cpp"
    "${IMGUI_DIR}/imgui_draw.cpp"
    "${IMGUI_DIR}/imgui_tables.cpp"
    "${IMGUI_DIR}/imgui_widgets.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_win32.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_dx11.cpp"
)

target_include_directories(imgui_dx11 PUBLIC
    "${IMGUI_DIR}"
    "${IMGUI_DIR}/backends"
)

target_link_libraries(imgui_dx11 PUBLIC d3d11 dxgi d3dcompiler)
target_compile_features(imgui_dx11 PUBLIC cxx_std_20)
if(MSVC)
    target_compile_definitions(imgui_dx11 PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

add_executable(HipLocomotionApp WIN32
    src/main.cpp
    src/TrackerManager.hpp
    src/TrackerManager.cpp
    src/LocomotionEngine.hpp
    src/LocomotionEngine.cpp
    src/DashboardOverlay.hpp
    src/DashboardOverlay.cpp
    src/DashboardUI.hpp
    src/DashboardUI.cpp
    resources/app.rc
)

target_include_directories(HipLocomotionApp PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${OPENVR_INCLUDE_DIR}"
)

target_link_libraries(HipLocomotionApp PRIVATE
    hiploco_common
    imgui_dx11
    "${OPENVR_LIB}"
    d3d11
    dxgi
    dwmapi
    shell32
    advapi32
)

target_compile_features(HipLocomotionApp PRIVATE cxx_std_20)
if(MSVC)
    target_compile_definitions(HipLocomotionApp PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
endif()

# Stage openvr_api.dll and app resources beside HipLocomotionApp.exe
add_custom_command(TARGET HipLocomotionApp POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy "${OPENVR_DLL}" "$<TARGET_FILE_DIR:HipLocomotionApp>/openvr_api.dll"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons" "$<TARGET_FILE_DIR:HipLocomotionApp>/resources/icons"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/resources/hiplocomotion.vrmanifest" "$<TARGET_FILE_DIR:HipLocomotionApp>/resources/hiplocomotion.vrmanifest"
    COMMENT "Staging HipLocomotionApp runtime resources and openvr_api.dll"
)
